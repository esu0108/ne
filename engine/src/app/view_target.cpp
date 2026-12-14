#include "ne/app/view_target.h"

#include "ne/core/log.h"

#include <algorithm>

#include <atomic>

namespace ne::app
{
    namespace
    {
        std::atomic<u64> g_next_view_id = 1;
    }

    view_target::view_target( rhi::device& device, std::string_view name )
        : m_device( device ), m_name( name ), m_id( g_next_view_id.fetch_add( 1, std::memory_order_relaxed ) )
    {
    }

    // フレームループが止まった後に壊す(描画スレッドはもう使わない。GPU の使用は device が待つ)
    view_target::~view_target()
    {
        for( const retired& r : m_retired )
        {
            m_device.destroy( r.texture );
        }
        if( m_texture )
        {
            m_device.destroy( m_texture );
        }
    }

    void view_target::retire( u64 frame ) noexcept
    {
        if( m_texture )
        {
            m_retired.push_back( { m_texture, frame } );
        }
        m_texture = {};
        m_bindless = 0;
        m_size = glm::uvec2( 0 );
    }

    void view_target::resize( glm::uvec2 extent, const frame_context& frame )
    {
        if( !frame.rendered.empty() )
        {
            m_rendered = frame.rendered.back().frame + 1;
        }
        // 退けたフレームまで描き終えたもの(その後のパケットは指さない。GPU の使用は device の破棄が待つ)
        std::erase_if( m_retired, [ this ]( const retired& r ) {
            if( r.frame >= m_rendered )
            {
                return false;
            }
            m_device.destroy( r.texture );
            return true;
        } );

        if( extent == m_size && ( m_texture || extent.x == 0 || extent.y == 0 ) )
        {
            return;
        }
        retire( frame.number );
        if( extent.x == 0 || extent.y == 0 )
        {
            return;
        }
        const rhi::texture_desc desc{ .width = extent.x,
                                      .height = extent.y,
                                      .texture_format = format,
                                      .usage = rhi::texture_usage::render_target | rhi::texture_usage::shader_resource,
                                      .debug_name = m_name };
        auto created = m_device.create_texture( desc );
        if( !created )
        {
            log_error( "ビューの描く先を作れません({}x{}): {}", extent.x, extent.y, created.error().message );
            return;
        }
        m_texture = created.value();
        m_bindless = m_device.bindless_index( m_texture );
        m_size = extent;
    }

    render::render_target view_target::target() const noexcept
    {
        if( !m_texture )
        {
            return {};
        }
        return { .texture = m_texture,
                 .width = m_size.x,
                 .height = m_size.y,
                 .format = format,
                 .state = rhi::device::texture_initial_state( { .width = m_size.x,
                                                                .height = m_size.y,
                                                                .texture_format = format,
                                                                .usage = rhi::texture_usage::render_target | rhi::texture_usage::shader_resource } ) };
    }
}
