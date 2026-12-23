// レンダーグラフのパスの側のツール: rg_context(実行の関数が実体を引く)と rg_builder(準備の関数がアクセスを宣言する)。
// グラフ本体は render_graph.cpp

#include "render/render_graph_impl.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace ne::render
{
    // =========================================================================
    // rg_context
    // =========================================================================

    rhi::texture_handle rg_context::texture( rg_texture graph_texture ) const noexcept
    {
        return m_graph.m_impl->valid( render_graph::impl::resource_kind::texture, graph_texture.index ) ? m_graph.m_impl->m_resources[ graph_texture.index ].texture
                                                                                     : rhi::texture_handle{};
    }

    rhi::buffer_handle rg_context::buffer( rg_buffer graph_buffer ) const noexcept
    {
        return m_graph.m_impl->valid( render_graph::impl::resource_kind::buffer, graph_buffer.index ) ? m_graph.m_impl->m_resources[ graph_buffer.index ].buffer
                                                                                   : rhi::buffer_handle{};
    }

    rhi::acceleration_structure_handle rg_context::acceleration_structure( rg_acceleration_structure structure ) const noexcept
    {
        return m_graph.m_impl->valid( render_graph::impl::resource_kind::acceleration_structure, structure.index )
                   ? m_graph.m_impl->m_resources[ structure.index ].acceleration_structure
                   : rhi::acceleration_structure_handle{};
    }

    u32 rg_context::bindless( rg_texture graph_texture ) const noexcept
    {
        const bool known = m_graph.m_impl->valid( render_graph::impl::resource_kind::texture, graph_texture.index );
        if( const rhi::swap_chain* back_buffer = known ? m_graph.m_impl->m_resources[ graph_texture.index ].back_buffer : nullptr )
        {
            return back_buffer->bindless_index();
        }
        const rhi::texture_handle handle = this->texture( graph_texture );
        return handle ? m_device.bindless_index( handle ) : rhi::invalid_bindless_index;
    }

    const rg_texture_desc& rg_context::desc( rg_texture graph_texture ) const
    {
        return m_graph.desc( graph_texture );
    }

    const rg_buffer_desc& rg_context::desc( rg_buffer graph_buffer ) const
    {
        return m_graph.desc( graph_buffer );
    }

    rhi::unordered_access_view rg_context::uav( rg_texture graph_texture, u32 mip ) const noexcept
    {
        return rhi::unordered_access_view::of( this->texture( graph_texture ), mip );
    }

    rhi::unordered_access_view rg_context::uav( rg_buffer graph_buffer ) const noexcept
    {
        return rhi::unordered_access_view::of( this->buffer( graph_buffer ) );
    }

    u32 rg_context::bindless( rg_buffer graph_buffer ) const noexcept
    {
        const rhi::buffer_handle handle = this->buffer( graph_buffer );
        return handle ? m_device.bindless_index( handle ) : rhi::invalid_bindless_index;
    }

    u32 rg_context::bindless( rg_acceleration_structure structure ) const noexcept
    {
        const rhi::acceleration_structure_handle handle = acceleration_structure( structure );
        return handle ? m_device.bindless_index( handle ) : rhi::invalid_bindless_index;
    }

    // =========================================================================
    // rg_builder
    // =========================================================================

    rg_texture rg_builder::create_texture( std::string_view name, const rg_texture_desc& texture_desc )
    {
        if( texture_desc.width == 0 || texture_desc.height == 0 || texture_desc.format == rhi::format::unknown )
        {
            m_graph.error( std::format( "テクスチャ {} の定義が不正です(サイズ 0 か形式が未指定)", name ) );
        }
        render_graph::impl::resource_node node;
        node.kind = render_graph::impl::resource_kind::texture;
        node.name = m_graph.arena().join( { name } );
        node.texture_desc = texture_desc;
        return { m_graph.m_impl->add_resource( std::move( node ) ) };
    }

    rg_buffer rg_builder::create_buffer( std::string_view name, const rg_buffer_desc& buffer_desc )
    {
        if( buffer_desc.size == 0 || buffer_desc.size % 4 != 0 )
        {
            m_graph.error( std::format( "バッファ {} のサイズが不正です(0 か 4 の倍数でない)", name ) );
        }
        render_graph::impl::resource_node node;
        node.kind = render_graph::impl::resource_kind::buffer;
        node.name = m_graph.arena().join( { name } );
        node.buffer_desc = buffer_desc;
        return { m_graph.m_impl->add_resource( std::move( node ) ) };
    }

    rg_texture rg_builder::read( rg_texture texture, rg_access access )
    {
        if( is_write( access ) )
        {
            m_graph.error( std::format( "read() に書き込みのアクセス {} が指定されました", detail::access_name( access ) ) );
        }
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::texture, texture.index, access );
        return texture;
    }

    rg_texture rg_builder::write( rg_texture texture, rg_access access )
    {
        if( !is_write( access ) )
        {
            m_graph.error( std::format( "write() に読み取りのアクセス {} が指定されました", detail::access_name( access ) ) );
        }
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::texture, texture.index, access );
        return texture;
    }

    rg_buffer rg_builder::read( rg_buffer buffer, rg_access access )
    {
        if( is_write( access ) )
        {
            m_graph.error( std::format( "read() に書き込みのアクセス {} が指定されました", detail::access_name( access ) ) );
        }
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::buffer, buffer.index, access );
        return buffer;
    }

    rg_buffer rg_builder::write( rg_buffer buffer, rg_access access )
    {
        if( !is_write( access ) )
        {
            m_graph.error( std::format( "write() に読み取りのアクセス {} が指定されました", detail::access_name( access ) ) );
        }
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::buffer, buffer.index, access );
        return buffer;
    }

    rg_acceleration_structure rg_builder::read( rg_acceleration_structure structure )
    {
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::acceleration_structure, structure.index,
                                       rg_access::acceleration_structure_read );
        return structure;
    }

    rg_acceleration_structure rg_builder::write( rg_acceleration_structure structure )
    {
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::acceleration_structure, structure.index,
                                       rg_access::acceleration_structure_build );
        return structure;
    }

    void rg_builder::color_target( rg_texture texture, rhi::load_op load, const std::array<float, 4>& clear_color )
    {
        color_target( texture, rg_color_target{ .load = load, .clear_color = clear_color } );
    }

    void rg_builder::color_target( rg_texture texture, const rg_color_target& target )
    {
        render_graph::impl::pass_node& pass = m_graph.m_impl->m_passes[ m_pass ];
        if( pass.color_count >= pass.colors.size() )
        {
            m_graph.error( "色のターゲットが多すぎます" );
            return;
        }
        if( target.raw_view && ( !m_graph.m_impl->valid( render_graph::impl::resource_kind::texture, texture.index ) ||
                                 !m_graph.m_impl->m_resources[ texture.index ].back_buffer ) )
        {
            m_graph.error( "raw_view はバックバッファだけで使えます" );
            return;
        }
        pass.colors[ pass.color_count++ ] = { .texture = texture.index, .load = target.load, .clear_color = target.clear_color,
                                              .raw_view = target.raw_view };
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::texture, texture.index, rg_access::render_target );
    }

    void rg_builder::depth_target( rg_texture texture, const rg_depth_target& target )
    {
        render_graph::impl::pass_node& pass = m_graph.m_impl->m_passes[ m_pass ];
        if( pass.has_depth )
        {
            m_graph.error( "深度のターゲットは1つだけです" );
            return;
        }
        if( target.read_only && target.load != rhi::load_op::load )
        {
            m_graph.error( "読み取り専用の深度ターゲットは load_op::load にしてください" );
        }
        if( target.array_slice >= std::max( m_graph.desc( texture ).array_size, 1u ) )
        {
            m_graph.error( "深度のターゲットのスライスが配列の範囲外です" );
        }
        pass.has_depth = true;
        pass.depth = { texture.index, target.load, {}, target.clear_depth, target.read_only, target.array_slice };
        m_graph.m_impl->record_access( m_pass, render_graph::impl::resource_kind::texture, texture.index,
                               target.read_only ? rg_access::depth_read : rg_access::depth_write );
    }

    void rg_builder::side_effect() noexcept
    {
        m_graph.m_impl->m_passes[ m_pass ].side_effect = true;
    }

    const rg_texture_desc& rg_builder::desc( rg_texture texture ) const
    {
        return m_graph.desc( texture );
    }

    const rg_buffer_desc& rg_builder::desc( rg_buffer buffer ) const
    {
        return m_graph.desc( buffer );
    }
}
