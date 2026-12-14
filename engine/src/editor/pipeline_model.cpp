#include "pipeline_model.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ne::editor
{
    pipeline_model::pipeline_model( render::render_pipeline_desc pipeline_desc ) : m_desc( std::move( pipeline_desc ) ) { sort(); }

    result<void> pipeline_model::load( std::string_view source )
    {
        auto parsed = render::render_pipeline_desc::parse( source );
        if( !parsed )
        {
            return parsed.error();
        }
        m_desc = std::move( parsed ).value();
        sort();
        return {};
    }

    const pipeline_model::entry* pipeline_model::find( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_desc.entries, id, &entry::id );
        return it != m_desc.entries.end() ? &*it : nullptr;
    }

    pipeline_model::entry* pipeline_model::find_mutable( std::string_view id ) noexcept
    {
        const auto it = std::ranges::find( m_desc.entries, id, &entry::id );
        return it != m_desc.entries.end() ? &*it : nullptr;
    }

    std::vector<const pipeline_model::entry*> pipeline_model::in_phase( render::render_phase phase ) const
    {
        std::vector<const entry*> out;
        for( const entry& e : m_desc.entries )
        {
            if( e.phase == phase )
            {
                out.push_back( &e );
            }
        }
        return out;
    }

    void pipeline_model::sort()
    {
        std::ranges::stable_sort( m_desc.entries, {}, &entry::phase );
    }

    bool pipeline_model::valid_id( std::string_view id ) noexcept
    {
        return !id.empty() && !is_editor_feature_id( id ) && std::ranges::all_of( id, []( char c ) { return ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '_'; } );
    }

    std::string pipeline_model::unique_id( std::string_view type ) const
    {
        std::string_view base = type.substr( type.find_last_of( '.' ) == std::string_view::npos ? 0 : type.find_last_of( '.' ) + 1 );
        std::string stem;
        for( const char c : base )
        {
            const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c;
            stem += ( ( lower >= 'a' && lower <= 'z' ) || ( lower >= '0' && lower <= '9' ) ) ? lower : '_';
        }
        if( stem.empty() )
        {
            stem = "feature";
        }
        if( !find( stem ) && valid_id( stem ) )
        {
            return stem;
        }
        for( u32 n = 2;; ++n )
        {
            std::string candidate = std::format( "{}_{}", stem, n );
            if( !find( candidate ) )
            {
                return candidate;
            }
        }
    }

    result<std::string> pipeline_model::add( render::render_phase phase, std::string_view type, std::string_view id )
    {
        if( type.empty() )
        {
            return make_error( "機能の種類がありません" );
        }
        std::string chosen = id.empty() ? unique_id( type ) : std::string( id );
        if( !valid_id( chosen ) )
        {
            return make_error( std::format( "id {} は使えません(英小文字・数字・_ だけ。editor_ で始めない)", chosen ) );
        }
        if( find( chosen ) )
        {
            return make_error( std::format( "id {} はもうあります", chosen ) );
        }
        // フェーズの最後(次のフェーズの最初の前)
        const auto at = std::ranges::find_if( m_desc.entries, [ & ]( const entry& e ) { return e.phase > phase; } );
        m_desc.entries.insert( at, entry{ .phase = phase, .id = chosen, .type = std::string( type ) } );
        return chosen;
    }

    bool pipeline_model::remove( std::string_view id )
    {
        return std::erase_if( m_desc.entries, [ & ]( const entry& e ) { return e.id == id; } ) > 0;
    }

    bool pipeline_model::move( std::string_view id, render::render_phase phase, std::optional<std::string_view> before )
    {
        // id と before は定義の中を指すかもしれないので、並べ替える前にコピーする
        const std::string target( id );
        const std::optional<std::string> anchor = before ? std::optional<std::string>( *before ) : std::nullopt;
        const auto from = std::ranges::find( m_desc.entries, target, &entry::id );
        if( from == m_desc.entries.end() || ( anchor && *anchor == target ) )
        {
            return false;
        }
        const std::string text_before = m_desc.to_text();
        entry moving = std::move( *from );
        m_desc.entries.erase( from );
        moving.phase = phase;
        auto at = anchor ? std::ranges::find_if( m_desc.entries, [ & ]( const entry& e ) { return e.id == *anchor && e.phase == phase; } )
                         : m_desc.entries.end();
        if( at == m_desc.entries.end() )
        {
            at = std::ranges::find_if( m_desc.entries, [ & ]( const entry& e ) { return e.phase > phase; } );   // フェーズの最後
        }
        m_desc.entries.insert( at, std::move( moving ) );
        return m_desc.to_text() != text_before;
    }

    bool pipeline_model::move_up( std::string_view id )
    {
        const entry* e = find( id );
        if( e == nullptr )
        {
            return false;
        }
        const std::vector<const entry*> entries = in_phase( e->phase );
        const auto it = std::ranges::find( entries, e );
        return it != entries.begin() && move( id, e->phase, std::string_view( ( *( it - 1 ) )->id ) );
    }

    bool pipeline_model::move_down( std::string_view id )
    {
        const entry* e = find( id );
        if( e == nullptr )
        {
            return false;
        }
        const std::vector<const entry*> entries = in_phase( e->phase );
        const auto it = std::ranges::find( entries, e );
        if( it == entries.end() || it + 1 == entries.end() )
        {
            return false;
        }
        // 次の次の前へ(無ければフェーズの最後)
        const std::optional<std::string_view> before = it + 2 != entries.end() ? std::optional<std::string_view>( ( *( it + 2 ) )->id ) : std::nullopt;
        return move( id, e->phase, before );
    }

    result<void> pipeline_model::rename( std::string_view id, std::string_view new_id )
    {
        entry* e = find_mutable( id );
        if( e == nullptr )
        {
            return make_error( std::format( "id {} はありません", id ) );
        }
        if( id == new_id )
        {
            return {};
        }
        if( !valid_id( new_id ) )
        {
            return make_error( std::format( "id {} は使えません(英小文字・数字・_ だけ。editor_ で始めない)", new_id ) );
        }
        if( find( new_id ) )
        {
            return make_error( std::format( "id {} はもうあります", new_id ) );
        }
        e->id = std::string( new_id );
        return {};
    }

    result<void> pipeline_model::replace( std::string_view id, std::string_view type )
    {
        entry* e = find_mutable( id );
        if( e == nullptr )
        {
            return make_error( std::format( "id {} はありません", id ) );
        }
        if( type.empty() )
        {
            return make_error( "機能の種類がありません" );
        }
        if( e->type != type )
        {
            e->type = std::string( type );
            e->parameters.clear();   // 種類が違えばパラメータも違う
        }
        return {};
    }

    bool pipeline_model::set_parameter( std::string_view id, std::string_view name, std::string_view value )
    {
        entry* e = find_mutable( id );
        if( e == nullptr || name.empty() || value.empty() )
        {
            return false;
        }
        for( render::render_pipeline_desc::parameter_setting& p : e->parameters )
        {
            if( p.name == name )
            {
                if( p.value == value )
                {
                    return false;
                }
                p.value = std::string( value );
                return true;
            }
        }
        e->parameters.push_back( { std::string( name ), std::string( value ) } );
        return true;
    }

    bool pipeline_model::reset_parameter( std::string_view id, std::string_view name )
    {
        entry* e = find_mutable( id );
        return e != nullptr && std::erase_if( e->parameters, [ & ]( const render::render_pipeline_desc::parameter_setting& p ) { return p.name == name; } ) > 0;
    }

    std::optional<std::string> pipeline_model::parameter( std::string_view id, std::string_view name ) const
    {
        if( const entry* e = find( id ) )
        {
            for( const render::render_pipeline_desc::parameter_setting& p : e->parameters )
            {
                if( p.name == name )
                {
                    return p.value;
                }
            }
        }
        return std::nullopt;
    }
}
