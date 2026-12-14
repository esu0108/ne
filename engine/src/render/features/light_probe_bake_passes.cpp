#include "render/features/light_probe_bake_passes.h"

#include "render/features/bake_lighting.h"
#include "render/features/common.h"
#include "render/features/lighting_common.h"

#include "ne/render/environment.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/scene_raytracing.h"

#include "interop/light_probes.h"
#include "ne/interop/light_probes.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <vector>

namespace ne::render::features
{
    namespace
    {
    // 面の射影(eye から。キャプチャでは eye = 0 で、プローブからの相対の位置をコピーする)
    glm::mat4 face_view_projection( glm::vec3 eye, u32 face )
    {
        const glm::vec3 forward = shader::light_probe_face_forward( face );
        const glm::vec3 up = shader::light_probe_face_up( face );
        return math::perspective_reversed_z( glm::half_pi<float>(), 1.0f, shader::light_probe_capture_near ) * glm::lookAt( eye, eye + forward, up );
    }

    // カリングの錐台: プローブはずれ(max_offset まで)だけ動いているので、錐台の頂点を前の向きの逆へ 2.5 × max_offset 下げる
    // (90 度の錐台は、頂点を下げた錐台の中に収まる)
    math::frustum cull_frustum( const light_probe_update& update, u32 face )
    {
        const glm::vec3 eye = update.position - shader::light_probe_face_forward( face ) * ( update.max_offset * 2.5f );
        return math::extract_frustum( face_view_projection( eye, face ) );
    }

    // 更新ごとの entry( 更新 ) を 4 つずつ詰める(シェーダーの probe_entry() が読む)
    template <std::size_t N, class Entry>
    void pack_probes( std::span<const light_probe_update> updates, shader::uint4 ( &out )[ N ], Entry entry )
    {
        for( std::size_t i = 0; i < updates.size(); ++i )
        {
            out[ i / 4 ][ static_cast<int>( i % 4 ) ] = entry( updates[ i ] );
        }
    }

    // 射影の更新: プローブの番号と、再配置のマーク
    u32 project_entry( const light_probe_update& u ) noexcept
    {
        return u.probe | ( u.relocate ? shader::light_probe_relocate_bit : 0u );
    }

    // 射影のフレームの定数
    shader::light_probe_project_frame make_project_frame( const render_view& view, std::span<const light_probe_update> updates )
    {
        shader::light_probe_project_frame frame = {};
        frame.environment = make_environment_light( view );
        pack_probes( updates, frame.probes, project_entry );
        for( std::size_t i = 0; i < updates.size(); ++i )
        {
            const light_probe_update& u = updates[ i ];
            frame.cells[ i ] = glm::vec4( u.min_front, u.max_offset, u.max_distance, u.blend );
        }
        return frame;
    }

    // 射影の記録(1 グループが 1 プローブ)
    void dispatch_project( rg_context& context, rhi::pipeline_handle pipeline, const shader::light_probe_project_constants& constants,
                           const shader::light_probe_project_frame& frame, rg_buffer probes, u32 count )
    {
        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( probes ) } );
        commands.set_constant_buffer( frame );
        commands.dispatch( count );
    }
    }

    rg_buffer light_probe_bake_passes::add_raster( render_graph& graph, const render_view& view, const scene_source& source,
                                                   std::span<const light_probe_update> updates, rg_buffer index, rg_buffer probes,
                                                   const raster_inputs& in ) const
    {
        const capture_targets targets = add_capture( graph, view, source, updates, index, probes, in );
        return add_capture_project( graph, view, updates, targets, probes, in.face_size );
    }

    rg_buffer light_probe_bake_passes::add_traced( render_graph& graph, const render_view& view, const scene_source& source,
                                                   std::span<const light_probe_update> updates, rg_buffer index, rg_buffer probes,
                                                   const ray_inputs& in ) const
    {
        NE_ASSERT( can_trace() && in.tlas );
        const rg_buffer traced = add_trace( graph, view, source, updates, index, probes, in );
        return add_rays_project( graph, view, updates, traced, probes );
    }

    light_probe_bake_passes::capture_targets light_probe_bake_passes::add_capture( render_graph& graph, const render_view& view, const scene_source& source,
                                                                                    std::span<const light_probe_update> updates, rg_buffer index, rg_buffer probes,
                                                                                    const raster_inputs& in ) const
    {
        const u32 face_size = in.face_size;
        // 6 面 × 更新の数をまとめて 1 回でカリングする(静的な物だけ。LOD はプローブの位置から選ぶ)。
        // 描く面の射影は向きだけ(位置はシェーダーがプローブからの相対にする)
        const lod_selection base_lod = lod_selection::from( view );
        std::vector<cull_view_desc> views;
        std::vector<shader::light_probe_capture_frame> frames;
        shader::light_probe_capture_frame base = {};
        base.lighting = make_bake_lighting( view );
        base.shadow_view_projection = in.shadow.view.view_projection;
        base.shadow_normal_offset = in.shadow.view.texel_size * 1.5f;
        base.shadow_texel = in.shadow.map ? 1.0f / static_cast<float>( graph.desc( in.shadow.map ).width ) : 0.0f;
        for( const light_probe_update& update : updates )
        {
            for( u32 face = 0; face < 6; ++face )
            {
                lod_selection lod = base_lod;
                lod.camera = update.position;
                views.push_back( { cull_frustum( update, face ), { .required_flags = shader::instance_flag_static, .lod = lod } } );
                shader::light_probe_capture_frame& frame = frames.emplace_back( base );
                frame.view_projection = face_view_projection( glm::vec3( 0.0f ), face );
                frame.probe_position = update.position;
                frame.probe = update.probe;
            }
        }
        const std::vector<indirect_draw_list> lists = source.indirect->add_cull_passes( graph, *source.scene, views, "light_probes" );
        const u32 rows = static_cast<u32>( updates.size() );
        struct capture_data
        {
            capture_targets targets;
            rg_buffer probes;
            rg_buffer index;
            rg_texture shadow_map;
        };
        const capture_data& data = graph.add_pass<capture_data>(
            "light_probes.capture", queue_type::graphics,
            [ & ]( rg_builder& builder, capture_data& d ) {
                d.targets.color = builder.create_texture( "light_probes.color", { .width = 6 * face_size, .height = rows * face_size, .format = capture_format } );
                d.targets.depth = builder.create_texture( "light_probes.depth", { .width = 6 * face_size, .height = rows * face_size, .format = rhi::format::d32_float } );
                builder.color_target( d.targets.color, rhi::load_op::clear );
                builder.depth_target( d.targets.depth, { .load = rhi::load_op::clear } );
                d.probes = builder.read( probes );
                d.index = builder.read( index );
                if( in.shadow.map )
                {
                    d.shadow_map = builder.read( in.shadow.map );
                }
                source.indirect->read( builder, lists.front() );   // 視点ごとの一覧はバッファを共有する
            },
            [ pipeline = m_capture.get(), frames = std::move( frames ), lists, face_size, indirect = source.indirect ]( const capture_data& d, rg_context& context ) {
                if( !lists.front() )
                {
                    return;   // 静的な物が無い(すべて空)
                }
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                for( std::size_t i = 0; i < frames.size(); ++i )
                {
                    shader::light_probe_capture_frame frame = frames[ i ];
                    frame.lighting.light_probes = context.bindless( d.probes );
                    frame.lighting.light_probe_index = context.bindless( d.index );
                    frame.shadow_map = d.shadow_map ? context.bindless( d.shadow_map ) : shader::invalid_index;
                    const u32 face = static_cast<u32>( i % 6 );
                    const u32 row = static_cast<u32>( i / 6 );
                    commands.set_viewport( { face * face_size, row * face_size, face_size, face_size } );
                    commands.set_constant_buffer( frame );
                    indirect->draw( context, lists[ i ] );
                }
            } );
        return data.targets;
    }

    rg_buffer light_probe_bake_passes::add_trace( render_graph& graph, const render_view& view, const scene_source& source,
                                                  std::span<const light_probe_update> updates, rg_buffer index, rg_buffer probes, const ray_inputs& in ) const
    {
        shader::light_probe_trace_frame frame = {};
        frame.lighting = make_bake_lighting( view );
        pack_probes( updates, frame.probes, []( const light_probe_update& u ) { return u.probe; } );
        for( std::size_t i = 0; i < updates.size(); ++i )
        {
            frame.positions[ i ] = glm::vec4( updates[ i ].position, updates[ i ].max_distance );
        }
        const u32 count = static_cast<u32>( updates.size() );
        struct trace_data
        {
            rg_raytracing_scene scene;
            rg_buffer probes;
            rg_buffer index;
            rg_buffer traced;
        };
        const trace_data& data = graph.add_pass<trace_data>(
            "light_probes.trace", queue_type::graphics,
            [ & ]( rg_builder& builder, trace_data& d ) {
                d.scene = rg_raytracing_scene::read( builder, graph, *source.scene, in.tlas );
                d.probes = builder.read( probes );
                d.index = builder.read( index );
                d.traced = builder.write( builder.create_buffer( "light_probes.traced", { u64{ count } * shader::light_probe_traced_stride } ) );
            },
            [ pipeline = m_trace.get(), frame, count, rays = in.rays_per_block, seed = in.frame ]( const trace_data& d, rg_context& context ) {
                shader::light_probe_trace_frame bound = frame;
                bound.lighting.light_probes = context.bindless( d.probes );
                bound.lighting.light_probe_index = context.bindless( d.index );
                const shader::light_probe_trace_constants constants{
                    .scene = d.scene.bind( context ), .rays_per_block = rays, .frame = seed };
                rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.traced ) } );
                commands.set_constant_buffer( bound );
                commands.dispatch( count );
            } );
        return data.traced;
    }

    rg_buffer light_probe_bake_passes::add_capture_project( render_graph& graph, const render_view& view, std::span<const light_probe_update> updates,
                                                            const capture_targets& targets, rg_buffer probes, u32 face_size ) const
    {
        struct project_data
        {
            rg_texture color;
            rg_texture depth;
            rg_buffer probes;
        };
        const project_data& data = graph.add_pass<project_data>(
            "light_probes.project", queue_type::graphics,
            [ & ]( rg_builder& builder, project_data& d ) {
                d.color = builder.read( targets.color );
                d.depth = builder.read( targets.depth );
                d.probes = builder.write( probes );
                builder.side_effect();
            },
            [ pipeline = m_project.get(), frame = make_project_frame( view, updates ), face_size,
              count = static_cast<u32>( updates.size() ) ]( const project_data& d, rg_context& context ) {
                dispatch_project( context, pipeline,
                                  { .color_atlas = context.bindless( d.color ),
                                    .depth_atlas = context.bindless( d.depth ),
                                    .face_size = face_size,
                                    .traced = shader::invalid_index },
                                  frame, d.probes, count );
            } );
        return data.probes;
    }

    rg_buffer light_probe_bake_passes::add_rays_project( render_graph& graph, const render_view& view, std::span<const light_probe_update> updates,
                                                         rg_buffer traced, rg_buffer probes ) const
    {
        struct project_data
        {
            rg_buffer traced;
            rg_buffer probes;
        };
        const project_data& data = graph.add_pass<project_data>(
            "light_probes.project", queue_type::graphics,
            [ & ]( rg_builder& builder, project_data& d ) {
                d.traced = builder.read( traced );
                d.probes = builder.write( probes );
                builder.side_effect();
            },
            [ pipeline = m_project_rays.get(), frame = make_project_frame( view, updates ),
              count = static_cast<u32>( updates.size() ) ]( const project_data& d, rg_context& context ) {
                dispatch_project( context, pipeline,
                                  { .color_atlas = shader::invalid_index,
                                    .depth_atlas = shader::invalid_index,
                                    .face_size = 0,
                                    .traced = context.bindless( d.traced ) },
                                  frame, d.probes, count );
            } );
        return data.probes;
    }
}
