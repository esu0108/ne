#include "ne/render/render_pipeline.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"

#include <algorithm>
#include <format>

namespace ne::render
{
    namespace
    {
        std::string parameter_names( parameter_list& list )
        {
            std::string names;
            for( const parameter& p : list.items() )
            {
                names += names.empty() ? "" : ", ";
                names += p.name();
            }
            return names.empty() ? "なし" : names;
        }
    }

    // =========================================================================
    // feature_registry
    // =========================================================================

    void feature_registry::add( std::string type, factory factory_fn, render_phase_set allowed )
    {
        for( item& i : m_items )
        {
            if( i.type == type )
            {
                i.create = std::move( factory_fn );
                i.phases = allowed;
                return;
            }
        }
        m_items.push_back( { std::move( type ), std::move( factory_fn ), allowed } );
    }

    void feature_registry::add( const feature_type& type )
    {
        NE_ASSERT( type.create );
        add( std::string( type.name ), type.create, type.phases );
    }

    bool feature_registry::contains( std::string_view type ) const noexcept
    {
        return std::any_of( m_items.begin(), m_items.end(), [ & ]( const item& i ) { return i.type == type; } );
    }

    result<std::unique_ptr<render_feature>> feature_registry::create( std::string_view type,
                                                                      const feature_context& context ) const
    {
        for( const item& i : m_items )
        {
            if( i.type == type )
            {
                auto created = i.create( context );
                if( !created )
                {
                    return make_error( std::format( "機能 {} を作成できません: {}", type, created.error().message ) );
                }
                return created;
            }
        }
        return make_error( std::format( "機能の種類 {} は登録されていません(feature_registry::add() で登録する。組み込みの機能は ne/render/builtin_features.h)", type ) );
    }

    std::vector<std::string> feature_registry::types() const
    {
        std::vector<std::string> names;
        for( const item& i : m_items )
        {
            names.push_back( i.type );
        }
        return names;
    }

    std::vector<feature_type_info> feature_registry::type_infos() const
    {
        std::vector<feature_type_info> infos;
        for( const item& i : m_items )
        {
            infos.push_back( { i.type, i.phases } );
        }
        return infos;
    }

    render_phase_set feature_registry::phases( std::string_view type ) const noexcept
    {
        const auto it = std::find_if( m_items.begin(), m_items.end(), [ & ]( const item& i ) { return i.type == type; } );
        return it != m_items.end() ? it->phases : render_phase_set::all();
    }

    // =========================================================================
    // render_pipeline
    // =========================================================================

    result<std::unique_ptr<render_pipeline>> render_pipeline::create( const render_pipeline_desc& pipeline_desc,
                                                                      const feature_registry& registry,
                                                                      const feature_context& context )
    {
        std::unique_ptr<render_pipeline> pipeline( new render_pipeline( registry, context ) );
        for( const render_pipeline_desc::entry& e : pipeline_desc.entries )
        {
            if( auto added = pipeline->add( e.phase, e.id, e.type ); !added )
            {
                return added.error();
            }
            for( const render_pipeline_desc::parameter_setting& p : e.parameters )
            {
                if( auto applied = pipeline->set_parameter( e.id, p.name, p.value ); !applied )
                {
                    return applied.error();
                }
            }
        }
        return pipeline;
    }

    result<void> render_pipeline::add( render_phase phase, std::string_view id, std::string_view type )
    {
        if( find_slot( id ) )
        {
            return make_error( std::format( "id {} の機能は既にあります", id ) );
        }
        auto feature = m_registry.create( type, m_context );
        if( !feature )
        {
            return feature.error();
        }
        warn_phase( phase, id, type );
        m_slots.push_back( { phase, std::string( id ), std::string( type ), std::move( feature ).value(), {} } );
        rebuild_desc();
        return {};
    }

    result<void> render_pipeline::replace( std::string_view id, std::string_view type )
    {
        slot* s = find_slot( id );
        if( !s )
        {
            return make_error( std::format( "id {} の機能はありません", id ) );
        }
        auto feature = m_registry.create( type, m_context );
        if( !feature )
        {
            return feature.error();
        }
        warn_phase( s->phase, id, type );
        s->type = type;
        s->feature = std::move( feature ).value();
        s->parameters.clear();
        rebuild_desc();
        return {};
    }

    void render_pipeline::warn_phase( render_phase phase, std::string_view id, std::string_view type ) const
    {
        if( !m_registry.phases( type ).contains( phase ) )
        {
            log_warning( "レンダーパイプライン: 機能 {}({})はフェーズ {} に置く種類ではありません(置けるフェーズに動かしてください)", id, type, to_string( phase ) );
        }
    }

    void render_pipeline::set( render_phase phase, std::string_view id, std::unique_ptr<render_feature> feature )
    {
        if( slot* s = find_slot( id ) )
        {
            *s = { phase, std::string( id ), std::string( code_type ), std::move( feature ), {} };
        }
        else
        {
            m_slots.push_back( { phase, std::string( id ), std::string( code_type ), std::move( feature ), {} } );
        }
        rebuild_desc();
    }

    bool render_pipeline::remove( std::string_view id )
    {
        const auto it = std::find_if( m_slots.begin(), m_slots.end(), [ & ]( const slot& s ) { return s.id == id; } );
        if( it == m_slots.end() )
        {
            return false;
        }
        m_slots.erase( it );
        rebuild_desc();
        return true;
    }

    result<void> render_pipeline::set_parameter( std::string_view id, std::string_view name, std::string_view value )
    {
        slot* s = find_slot( id );
        if( !s )
        {
            return make_error( std::format( "id {} の機能はありません", id ) );
        }
        parameter_list list;
        s->feature->parameters( list );
        parameter* target = list.find( name );
        if( !target )
        {
            return make_error(
                std::format( "[{}] {} にパラメータ {} はありません(あるもの: {})", id, s->type, name, parameter_names( list ) ) );
        }
        if( auto applied = target->set_text( value ); !applied )
        {
            return make_error( std::format( "[{}] {}", id, applied.error().message ) );
        }
        s->feature->parameters_changed();   // 値から作るもの(パイプラインなど)を作り直す

        // 定義には正規化した値で残す(同じ名前は上書き)
        const auto existing = std::find_if( s->parameters.begin(), s->parameters.end(),
                                            [ & ]( const render_pipeline_desc::parameter_setting& p ) { return p.name == name; } );
        if( existing != s->parameters.end() )
        {
            existing->value = target->to_text();
        }
        else
        {
            s->parameters.push_back( { std::string( name ), target->to_text() } );
        }
        rebuild_desc();
        return {};
    }

    parameter_list render_pipeline::parameters( std::string_view id )
    {
        parameter_list list;
        if( slot* s = find_slot( id ) )
        {
            s->feature->parameters( list );
        }
        return list;
    }

    std::vector<feature_info> render_pipeline::describe()
    {
        std::vector<feature_info> out;
        out.reserve( m_slots.size() );
        for( const slot& e : m_slots )   // コードで差し込んだ機能も(種類は code_type)
        {
            feature_info info{ .phase = e.phase, .id = e.id, .type = e.type };
            const parameter_list list = parameters( e.id );
            for( const parameter& p : list.items() )
            {
                feature_parameter_info item{ .name = std::string( p.name() ),
                                             .type = p.type(),
                                             .min = p.min(),
                                             .max = p.max(),
                                             .value = p.to_text() };
                for( const std::string_view c : p.choices() )
                {
                    item.choices.emplace_back( c );
                }
                item.set = std::ranges::any_of( e.parameters, [ & ]( const render_pipeline_desc::parameter_setting& s ) { return s.name == p.name(); } );
                info.parameters.push_back( std::move( item ) );
            }
            out.push_back( std::move( info ) );
        }
        return out;
    }

    render_feature* render_pipeline::find( std::string_view id ) noexcept
    {
        slot* s = find_slot( id );
        return s ? s->feature.get() : nullptr;
    }

    render_pipeline::slot* render_pipeline::find_slot( std::string_view id ) noexcept
    {
        const auto it = std::find_if( m_slots.begin(), m_slots.end(), [ & ]( const slot& s ) { return s.id == id; } );
        return it != m_slots.end() ? &*it : nullptr;
    }

    void render_pipeline::rebuild_desc()
    {
        // フェーズの順に並べる(同じフェーズの中は追加した順)
        std::stable_sort( m_slots.begin(), m_slots.end(), []( const slot& a, const slot& b ) { return a.phase < b.phase; } );
        m_desc.entries.clear();
        for( const slot& s : m_slots )
        {
            if( s.type != code_type )   // コードで差し込んだ機能は定義に載せない(to_text() → parse で作り直せる定義にする)
            {
                m_desc.entries.push_back( { s.phase, s.id, s.type, s.parameters } );
            }
        }
    }

    void render_pipeline::prepare_view( render_view& view )
    {
        for( slot& s : m_slots )
        {
            s.feature->prepare_view( view );
        }
    }

    bool render_pipeline::has_type( std::string_view type ) const noexcept
    {
        return std::ranges::any_of( m_slots, [ & ]( const slot& s ) { return s.type == type; } );
    }

    bool render_pipeline::has_phase( render_phase phase ) const noexcept
    {
        for( const slot& s : m_slots )
        {
            if( s.phase == phase )
            {
                return true;
            }
        }
        return false;
    }

    void render_pipeline::build( render_graph& graph, rg_blackboard& blackboard, const render_view& view )
    {
        bool depth_built = false;
        for( slot& s : m_slots )
        {
            if( s.phase == render_phase::opaque && !depth_built )
            {
                // デプスプリパス: opaque の機能の深度を、opaque のどの build() よりも前に描く(render_feature::build_depth())
                for( slot& opaque : m_slots )
                {
                    if( opaque.phase == render_phase::opaque )
                    {
                        graph.set_scope( opaque.id );
                        opaque.feature->build_depth( graph, blackboard, view );
                    }
                }
                depth_built = true;
            }
            graph.set_scope( s.id );
            s.feature->build( graph, blackboard, view );
        }
        graph.set_scope( {} );
    }

    void render_pipeline::publish( view_outputs& outputs )
    {
        for( slot& s : m_slots )
        {
            s.feature->publish( outputs );
        }
    }

    void render_pipeline::publish_frame( view_outputs& outputs )
    {
        for( slot& s : m_slots )
        {
            s.feature->publish_frame( outputs );
        }
    }

    bool render_pipeline::waiting() const
    {
        return std::ranges::any_of( m_slots, []( const slot& s ) { return s.feature->waiting(); } );
    }
}
