// ne.terrain_water(after_lighting: 水面)。説明は ne/terrain/render_features.h、シェーダーは terrain_water.hlsl・terrain_water_copy.hlsl

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "terrain_draw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <span>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // -----------------------------------------------------------------------------------------
        // ne.terrain_water: 水面(ライティングの後)
        // -----------------------------------------------------------------------------------------
        // ne.terrain_water の debug(調べるための表示。interop の terrain_water_debug_* の順)
        enum class water_debug : u32
        {
            off,
            normal,
            depth,
            below,
            reflection,
            flow,
        };
        constexpr std::string_view water_debug_names[] = { "off", "normal", "depth", "below", "reflection", "flow" };

        class terrain_water_feature_impl final : public render_feature
        {
        public:
            void parameters( parameter_list& list ) override { list.add( "debug", m_debug, water_debug_names ); }

            terrain_water_feature_impl( rhi::device& device, graphics_shaders shaders, rhi::unique_pipeline copy )
                : m_device( device ), m_shaders( std::move( shaders ) ), m_copy( std::move( copy ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                if( source == nullptr )
                {
                    return;
                }
                const rg_texture color = blackboard.find( slots::scene_color );
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rg_texture_desc color_desc = graph.desc( color );
                rg_texture motion = blackboard.find( slots::motion_vectors );
                if( motion && ( graph.desc( motion ).width != color_desc.width || graph.desc( motion ).height != color_desc.height ) )
                {
                    motion = {};
                }

                gpu_terrain& gpu = *source->terrain;
                gpu_shallow_water* simulation = source->simulation.system;
                m_nodes.clear();
                const terrain_layers layers = layers_of( *source );
                const terrain_layer_draws draws =
                    select_layers( layers, source->lod, view, true, simulation != nullptr ? &simulation->node_mask( gpu.tree() ) : nullptr, m_nodes );
                if( m_nodes.empty() )
                {
                    return;
                }
                const pipeline_entry* pipelines = pipeline_for( graph, color_desc.format, static_cast<bool>( motion ) );
                if( pipelines == nullptr )
                {
                    return;
                }

                const terrain_layer_buffers layer_buffers = import_layers( graph, layers, layer_extra::flows );
                const rg_buffer nodes = upload_nodes( graph, m_nodes, "gpu.water_nodes" );
                const water_flow_buffers flow = import_water( graph, *source );

                // 水を描く前の色をコピーする(水の下の景色として読む)
                struct copy_data
                {
                    rg_texture source;
                    rg_texture background;
                };
                const copy_data& copied = graph.add_pass<copy_data>(
                    "gpu.water_background", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.source = builder.read( color );
                        d.background = builder.write( builder.create_texture(
                            "gpu.water_background", { .width = color_desc.width, .height = color_desc.height, .format = color_desc.format } ) );
                    },
                    [ pipeline = m_copy.get() ]( const copy_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.background );
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants(
                            shader::terrain_water_copy_constants{ .source = context.bindless( d.source ), .width = size.width, .height = size.height, .padding = 0 } );
                        const rhi::unordered_access_view uavs[] = { context.uav( d.background ) };
                        commands.set_unordered_access( uavs );
                        commands.dispatch( rhi::group_count( size.width, shader::terrain_water_copy_group ),
                                           rhi::group_count( size.height, shader::terrain_water_copy_group ) );
                    } );

                struct water_data
                {
                    rg_texture background;
                    terrain_layer_buffers layers;
                    rg_buffer nodes;
                    water_flow_buffers flow;
                };
                graph.add_pass<water_data>(
                    "gpu.water", queue_type::graphics,
                    [ & ]( rg_builder& builder, water_data& d ) {
                        d.background = builder.read( copied.background );
                        d.layers = read_layers( builder, layer_buffers, layers.count );
                        d.nodes = builder.read( nodes );
                        d.flow = flow;
                        read_water( builder, flow );
                        builder.color_target( color, rhi::load_op::load );
                        if( motion )
                        {
                            builder.color_target( motion, rhi::load_op::load );
                        }
                        builder.depth_target( depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = pipelines->pipeline.get(), frame = make_water_frame( *source, view, static_cast<u32>( m_debug ) ), layers, draws,
                      skirt = source->skirt_slope ]( const water_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        for( u32 i = 0; i < draws.count; ++i )
                        {
                            const terrain_layer_draw& draw = draws.draws[ i ];
                            shader::terrain_draw_constants bound = draw_constants( *layers.layers[ draw.id ].terrain, draw.first_node );
                            bound.heights = context.bindless( d.layers.heights[ draw.id ] );
                            bound.nodes = context.bindless( d.nodes );
                            shader::terrain_water_frame bound_frame = frame;
                            bound_frame.background = context.bindless( d.background );
                            set_layer( bound_frame.terrain, layers, draw.id, d.layers, skirt, context );
                            if( draw.id == 0 && d.flow )   // 水の計算は本体の地形だけ(遠景は生成の水面)
                            {
                                bind_water( bound_frame.terrain, d.flow, context );
                            }
                            if( d.layers.flows[ draw.id ] )   // 遠景の層の流れの速さ(生成の川から)
                            {
                                bound_frame.layer_flow = context.bindless( d.layers.flows[ draw.id ] );
                            }
                            commands.set_constants( bound );
                            commands.set_constant_buffer( bound_frame );
                            commands.draw( shader::terrain_patch_vertices, draw.node_count );
                        }
                    } );

                blackboard.set( slots::scene_color, color );
                blackboard.set( slots::scene_depth, depth );
                if( motion )
                {
                    blackboard.set( slots::motion_vectors, motion );
                }
            }

        private:
            static shader::terrain_water_frame make_water_frame( const terrain_view& source, const render_view& view, u32 debug )
            {
                shader::terrain_water_frame frame{};
                frame.terrain = make_frame( source, view, glm::mat4( 1.0f ), false );
                frame.environment = environment_light_of( view );
                frame.sun_direction = -glm::normalize( view.light.direction );
                frame.time = view.time;
                frame.sun_illuminance = view.light.illuminance;
                frame.background = shader::invalid_index;
                frame.absorption = source.water.absorption;
                frame.roughness = source.water.roughness;
                frame.scattering = source.water.scattering;
                frame.wave_height = source.water.wave_height;
                frame.wave_length = std::max( source.water.wave_length, 0.1f );
                frame.wave_speed = source.water.wave_speed;
                frame.refraction = source.water.refraction;
                frame.foam_color = source.water.foam_color;
                frame.rapids = std::clamp( source.water.rapids, 0.0f, 1.0f );
                frame.debug = debug;
                frame.layer_flow = shader::invalid_index;
                frame.foam_power_start = std::max( source.water.foam_power_start, 0.0f );
                frame.foam_power_end = std::max( source.water.foam_power_end, frame.foam_power_start + 1e-3f );
                frame.foam_manning = std::max( source.water.foam_manning, 0.0f );
                return frame;
            }

            struct pipeline_entry
            {
                rhi::format color;
                bool motion;
                rhi::unique_pipeline pipeline;
            };

            // scene_color の形式と、モーションベクトルを書くかごとに作る
            const pipeline_entry* pipeline_for( render_graph& graph, rhi::format color_format, bool motion )
            {
                for( const pipeline_entry& entry : m_pipelines )
                {
                    if( entry.color == color_format && entry.motion == motion )
                    {
                        return &entry;
                    }
                }
                rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                                  .cull = rhi::cull_mode::none,   // 水の中から見上げても見える
                                                  .depth_test = true,
                                                  .depth_write = true,
                                                  .debug_name = "ne.terrain_water" };
                desc.render_target_formats[ 0 ] = color_format;
                if( motion )
                {
                    desc.render_target_formats[ 1 ] = rhi::format::r16g16_float;
                }
                auto created = m_shaders.create_pipeline( m_device, desc );
                if( !created )
                {
                    graph.error( created.error().message );
                    return nullptr;
                }
                return &m_pipelines.emplace_back( pipeline_entry{ color_format, motion, std::move( created ).value() } );
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            rhi::unique_pipeline m_copy;
            std::deque<pipeline_entry> m_pipelines;   // 要素のアドレスを渡すので、増やしても動かない入れ物
            std::vector<lod_node> m_nodes;
            water_debug m_debug = water_debug::off;
        };

        result<std::unique_ptr<render::render_feature>> create_terrain_water( const render::feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.terrain_water.vs", "ne.terrain_water.ps" );
            if( !shaders )
            {
                return shaders.error();
            }
            auto copy = context.create_compute_pipeline( "ne.terrain_water_copy.cs" );
            if( !copy )
            {
                return copy.error();
            }
            return std::make_unique<terrain_water_feature_impl>( context.device, std::move( shaders ).value(), std::move( copy ).value() );
        }
    }

    const render::feature_type terrain_water_feature{ "ne.terrain_water", &create_terrain_water, { render::render_phase::after_lighting } };
}
