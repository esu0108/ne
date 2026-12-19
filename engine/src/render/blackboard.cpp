#include "ne/render/blackboard.h"

#include <format>

namespace ne::render
{
    namespace
    {
        const char* format_name( rhi::format format ) noexcept
        {
            switch( format )
            {
            case rhi::format::unknown: return "unknown";
            case rhi::format::r8g8b8a8_unorm: return "r8g8b8a8_unorm";
            case rhi::format::r8g8b8a8_unorm_srgb: return "r8g8b8a8_unorm_srgb";
            case rhi::format::b8g8r8a8_unorm: return "b8g8r8a8_unorm";
            case rhi::format::b8g8r8a8_unorm_srgb: return "b8g8r8a8_unorm_srgb";
            case rhi::format::r10g10b10a2_unorm: return "r10g10b10a2_unorm";
            case rhi::format::r16g16b16a16_float: return "r16g16b16a16_float";
            case rhi::format::r11g11b10_float: return "r11g11b10_float";
            case rhi::format::r8_unorm: return "r8_unorm";
            case rhi::format::r16_float: return "r16_float";
            case rhi::format::r16g16_float: return "r16g16_float";
            case rhi::format::bc5_unorm: return "bc5_unorm";
            case rhi::format::bc7_unorm: return "bc7_unorm";
            case rhi::format::bc7_unorm_srgb: return "bc7_unorm_srgb";
            case rhi::format::bc6h_ufloat: return "bc6h_ufloat";
            case rhi::format::r32_float: return "r32_float";
            case rhi::format::d32_float: return "d32_float";
            }
            return "?";
        }
    }

    const rg_blackboard::entry* rg_blackboard::entry_of( std::string_view name ) const noexcept
    {
        for( const entry& e : m_entries )
        {
            if( e.name == name )
            {
                return &e;
            }
        }
        return nullptr;
    }

    rg_blackboard::entry& rg_blackboard::upsert( std::string_view name )
    {
        for( entry& e : m_entries )
        {
            if( e.name == name )
            {
                return e;
            }
        }
        m_entries.push_back( { m_graph.arena().join( { name } ), {}, {}, {}, {} } );
        return m_entries.back();
    }

    void rg_blackboard::set_value( std::string_view name, const void* key, std::shared_ptr<const void> value )
    {
        for( value_entry& e : m_values )
        {
            if( e.name == name )
            {
                e.key = key;
                e.value = std::move( value );
                return;
            }
        }
        m_values.push_back( { std::string( name ), key, std::move( value ) } );
    }

    const void* rg_blackboard::find_value( std::string_view name, const void* key ) const noexcept
    {
        for( const value_entry& e : m_values )
        {
            if( e.name == name )
            {
                return e.key == key ? e.value.get() : nullptr;
            }
        }
        return nullptr;
    }

    void rg_blackboard::set( const rg_slot<rg_texture>& slot, rg_texture texture )
    {
        if( !texture )
        {
            m_graph.error( std::format( "スロット {} に無効なテクスチャを書こうとしました", slot.name ) );
            return;
        }
        const rhi::format format = m_graph.desc( texture ).format;
        if( !slot.accepts( format ) )
        {
            m_graph.error( std::format( "スロット {} の形式は {}{}{} のはずですが、{} が書かれました", slot.name,
                                        format_name( slot.formats[ 0 ] ),
                                        slot.formats[ 1 ] != rhi::format::unknown ? " か " : "",
                                        slot.formats[ 1 ] != rhi::format::unknown ? format_name( slot.formats[ 1 ] ) : "",
                                        format_name( format ) ) );
            return;
        }
        entry& e = upsert( slot.name );
        e.texture = texture;
        e.writer = m_graph.scope();
    }

    void rg_blackboard::set( const rg_slot<rg_buffer>& slot, rg_buffer buffer )
    {
        if( !buffer )
        {
            m_graph.error( std::format( "スロット {} に無効なバッファを書こうとしました", slot.name ) );
            return;
        }
        entry& e = upsert( slot.name );
        e.buffer = buffer;
        e.writer = m_graph.scope();
    }

    void rg_blackboard::set( const rg_slot<rg_acceleration_structure>& slot, rg_acceleration_structure structure )
    {
        if( !structure )
        {
            m_graph.error( std::format( "スロット {} に無効な加速構造を書こうとしました", slot.name ) );
            return;
        }
        entry& e = upsert( slot.name );
        e.acceleration_structure = structure;
        e.writer = m_graph.scope();
    }

    rg_texture rg_blackboard::get( const rg_slot<rg_texture>& slot )
    {
        if( const rg_texture texture = find( slot ) )
        {
            return texture;
        }
        if( !slot.optional )
        {
            m_graph.error( std::format( "必須のスロット {} を書くフィーチャーがありません", slot.name ) );
            return {};
        }

        // 任意のスロット: 既定値で塗った 1x1 のテクスチャを作る(同じフレームの2回目以降は使い回す)
        struct default_data
        {
            rg_texture texture;
        };
        const std::string_view scope = m_graph.scope();   // アリーナにあるので set_scope() の後も有効
        m_graph.set_scope( "ne.blackboard" );
        const rhi::format format = slot.formats[ 0 ] != rhi::format::unknown ? slot.formats[ 0 ] : rhi::format::r8g8b8a8_unorm;
        const std::array<float, 4> value = slot.default_value;
        const std::string_view name = m_graph.arena().join( { "default.", slot.name } );
        const default_data& data = m_graph.add_pass<default_data>(
            name, queue_type::graphics,
            [ & ]( rg_builder& builder, default_data& d ) {
                d.texture = builder.create_texture( name, { 1, 1, format, value, 0.0f } );
                builder.color_target( d.texture, rhi::load_op::clear, value );
            },
            []( const default_data&, rg_context& ) {} );
        m_graph.set_scope( scope );

        entry& e = upsert( slot.name );
        e.texture = data.texture;
        e.writer = "ne.blackboard(既定値)";
        return data.texture;
    }

    rg_buffer rg_blackboard::get( const rg_slot<rg_buffer>& slot )
    {
        if( const rg_buffer buffer = find( slot ) )
        {
            return buffer;
        }
        if( !slot.optional )
        {
            m_graph.error( std::format( "必須のスロット {} を書くフィーチャーがありません", slot.name ) );
        }
        return {};
    }

    rg_acceleration_structure rg_blackboard::get( const rg_slot<rg_acceleration_structure>& slot )
    {
        if( const rg_acceleration_structure structure = find( slot ) )
        {
            return structure;
        }
        if( !slot.optional )
        {
            m_graph.error( std::format( "必須のスロット {} を書くフィーチャーがありません", slot.name ) );
        }
        return {};
    }

    rg_texture rg_blackboard::find( const rg_slot<rg_texture>& slot ) const noexcept
    {
        const entry* e = entry_of( slot.name );
        return e ? e->texture : rg_texture{};
    }

    rg_buffer rg_blackboard::find( const rg_slot<rg_buffer>& slot ) const noexcept
    {
        const entry* e = entry_of( slot.name );
        return e ? e->buffer : rg_buffer{};
    }

    rg_acceleration_structure rg_blackboard::find( const rg_slot<rg_acceleration_structure>& slot ) const noexcept
    {
        const entry* e = entry_of( slot.name );
        return e ? e->acceleration_structure : rg_acceleration_structure{};
    }
}
