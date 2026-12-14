#include "render/features/light_probe_shadow.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"

#include "interop/shadow.h"

#include <span>
#include <vector>

namespace ne::render::features
{
    light_probe_shadow_map::binding light_probe_shadow_map::add( render_graph& graph, const render_view& view, const scene_source& source,
                                                                  const std::optional<light_probe_bounds>& bounds, const light_probe_raster_settings& settings )
    {
        if( !bounds )
        {
            return {};
        }
        const light_probe_shadow_view projection = light_probe_shadow_projection( *bounds, view.light.direction, settings.shadow_margin, settings.shadow_resolution );
        const rg_persistent_texture map = graph.persistent_texture(
            "shadow", { .width = settings.shadow_resolution, .height = settings.shadow_resolution, .format = rhi::format::d32_float },
            rhi::texture_usage::depth_stencil | rhi::texture_usage::shader_resource );
        const bool stale = m_stale || !m_content.holds( map ) || projection.view_projection != m_view.view_projection;
        if( !stale )
        {
            return { map.texture, projection };
        }
        m_stale = false;
        m_view = projection;
        m_content.wrote( map );
        const lod_selection lod = lod_selection::from( view, view.parameters.get<lod_settings>().shadow_offset );
        const cull_view_desc cull{ math::extract_frustum( projection.view_projection ),
                                   { .required_flags = shader::instance_flag_static | shader::instance_flag_cast_shadows, .ignore_near_plane = true, .lod = lod } };
        const std::vector<indirect_draw_list> lists = source.indirect->add_cull_passes( graph, *source.scene, std::span( &cull, 1 ), "light_probes.shadow" );
        struct shadow_data
        {
            rg_texture map;
        };
        const shadow_data& data = graph.add_pass<shadow_data>(
            "light_probes.shadow", queue_type::graphics,
            [ & ]( rg_builder& builder, shadow_data& d ) {
                d.map = map.texture;
                builder.depth_target( d.map, { .load = rhi::load_op::clear } );
                source.indirect->read( builder, lists.front() );
            },
            [ casters = m_casters.draws(), frame = shader::shadow_frame{ projection.view_projection }, list = lists.front(),
              indirect = source.indirect ]( const shadow_data&, rg_context& context ) {
                if( list )
                {
                    casters.draw( context, *indirect, list, frame );
                }
            } );
        return { data.map, projection };
    }
}
