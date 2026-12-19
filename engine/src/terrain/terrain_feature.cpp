// ne.terrain(opaque: GBuffer に描き足す)と ne.terrain_shadows(after_opaque: カスケードに深度)。説明は ne/terrain/render_features.h、シェーダーは terrain.hlsl(共通は terrain_common.hlsli)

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
        // ne.terrain: GBuffer に描き足す
        // -----------------------------------------------------------------------------------------
        class terrain_gbuffer_feature final : public render_feature
        {
        public:
            explicit terrain_gbuffer_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override { list.add( "show_lod", m_show_lod ); }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                if( source == nullptr )
                {
                    return;
                }
                const slot_targets targets = find_targets( graph, blackboard, "ne.terrain" );
                if( !targets )
                {
                    return;   // GBuffer が無い(forward で描くパイプライン)
                }

                gpu_terrain& gpu = *source->terrain;
                const terrain_layers layers = layers_of( *source );
                m_nodes.clear();
                const terrain_layer_draws draws = select_layers( layers, source->lod, view, false, nullptr, m_nodes );
                if( m_nodes.empty() )
                {
                    return;
                }

                const terrain_layer_buffers layer_buffers = import_layers( graph, layers, layer_extra::covers );
                const rg_buffer nodes = upload_nodes( graph, m_nodes, "gpu.nodes" );
                const rg_buffer cells = gpu.has_cells() ? gpu.import_cells( graph ) : rg_buffer{};
                const rg_buffer cover = gpu.import_cover( graph, 0 );
                const rg_buffer cover1 = gpu.import_cover( graph, 1 );
                const rg_buffer cover2 = gpu.import_cover( graph, 2 );
                const water_flow_buffers water = import_water( graph, *source );   // 水辺の色(計算の水から)
                struct pass_data
                {
                    terrain_layer_buffers layers;
                    rg_buffer nodes;
                    rg_buffer cells;    // マスの塗り(本体の地形だけ。無ければ無効)
                    rg_buffer cover;    // マスの覆い 0・1・2(本体の地形だけ。無ければ無効)
                    rg_buffer cover1;
                    rg_buffer cover2;
                    water_flow_buffers water;
                };
                graph.add_pass<pass_data>(
                    "gpu.gbuffer", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.layers = read_layers( builder, layer_buffers, layers.count );
                        d.nodes = builder.read( nodes );
                        if( cells )
                        {
                            d.cells = builder.read( cells );
                        }
                        if( cover )
                        {
                            d.cover = builder.read( cover );
                        }
                        if( cover1 )
                        {
                            d.cover1 = builder.read( cover1 );
                        }
                        if( cover2 )
                        {
                            d.cover2 = builder.read( cover2 );
                        }
                        d.water = water;
                        read_water( builder, water );
                        for( const rg_texture target : targets.colors )
                        {
                            builder.color_target( target, rhi::load_op::load );
                        }
                        builder.depth_target( targets.depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = m_pipeline.get(), frame = make_frame( *source, view, glm::mat4( 1.0f ), m_show_lod ), layers, draws,
                      skirt = source->skirt_slope ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        for( u32 i = 0; i < draws.count; ++i )
                        {
                            const terrain_layer_draw& draw = draws.draws[ i ];
                            shader::terrain_draw_constants bound = draw_constants( *layers.layers[ draw.id ].terrain, draw.first_node );
                            bound.heights = context.bindless( d.layers.heights[ draw.id ] );
                            bound.nodes = context.bindless( d.nodes );
                            shader::terrain_frame bound_frame = frame;
                            set_layer( bound_frame, layers, draw.id, d.layers, skirt, context );
                            if( draw.id == 0 )   // マスの塗り・覆い 1・2・水の計算は本体の地形だけ
                            {
                                bound.cells = d.cells ? context.bindless( d.cells ) : shader::invalid_index;
                                bound.cover = d.cover ? context.bindless( d.cover ) : shader::invalid_index;
                                bound.cover1 = d.cover1 ? context.bindless( d.cover1 ) : shader::invalid_index;
                                bound_frame.cover2 = d.cover2 ? context.bindless( d.cover2 ) : shader::invalid_index;
                                bind_water( bound_frame, d.water, context );
                            }
                            else if( d.layers.covers[ draw.id ] )   // 遠景の層は覆い 0 だけ(森の色)
                            {
                                bound.cover = context.bindless( d.layers.covers[ draw.id ] );
                            }
                            commands.set_constants( bound );
                            commands.set_constant_buffer( bound_frame );
                            commands.draw( shader::terrain_patch_vertices, draw.node_count );
                        }
                    } );

                publish_targets( blackboard, targets );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            std::vector<lod_node> m_nodes;
            bool m_show_lod = false;
        };

        // -----------------------------------------------------------------------------------------
        // ne.terrain_shadows: 平行光源のカスケードに描き足す
        // -----------------------------------------------------------------------------------------
        class terrain_shadows_feature_impl final : public render_feature
        {
        public:
            terrain_shadows_feature_impl( rhi::device& device, graphics_shaders shaders ) : m_device( device ), m_shaders( std::move( shaders ) ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                const directional_shadow_views* views = blackboard.find( slots::directional_shadow_views );
                const rg_texture map = blackboard.find( slots::directional_shadow );
                if( source == nullptr || views == nullptr || !map )
                {
                    return;
                }
                const rhi::pipeline_handle pipeline = update_pipeline( graph, *views );
                if( !pipeline )
                {
                    return;
                }

                // カスケードごとに選ぶ(LOD はメインのカメラの位置で選ぶ。影と地形の形を合わせる)
                gpu_terrain& gpu = *source->terrain;
                m_nodes.clear();
                std::array<u32, max_shadow_cascades + 1> first{};
                for( u32 i = 0; i < views->set.count; ++i )
                {
                    first[ i ] = static_cast<u32>( m_nodes.size() );
                    math::frustum frustum = math::extract_frustum( views->set.cascades[ i ].view_projection );
                    frustum.planes[ 4 ] = { 0.0f, 0.0f, 0.0f, 1.0f };   // 光源の手前の物も影を落とす(深度クリップなしで押し込む)
                    gpu.tree().select( { .lod_position = view.camera.position, .frustum = frustum, .settings = source->lod }, m_nodes );
                }
                first[ views->set.count ] = static_cast<u32>( m_nodes.size() );
                if( m_nodes.empty() )
                {
                    return;
                }

                const rg_buffer heights = gpu.import( graph );
                const rg_buffer nodes = upload_nodes( graph, m_nodes, "gpu.shadow_nodes" );
                struct pass_data
                {
                    rg_buffer heights;
                    rg_buffer nodes;
                };
                for( u32 i = 0; i < views->set.count; ++i )
                {
                    const u32 count = first[ i + 1 ] - first[ i ];
                    if( count == 0 )
                    {
                        continue;
                    }
                    graph.add_pass<pass_data>(
                        std::format( "gpu.shadow{}", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& d ) {
                            d.heights = builder.read( heights );
                            d.nodes = builder.read( nodes );
                            builder.depth_target( map, { .load = rhi::load_op::load, .array_slice = i } );
                        },
                        [ pipeline, frame = make_frame( *source, view, views->set.cascades[ i ].view_projection, false ),
                          constants = draw_constants( gpu, first[ i ] ), count ]( const pass_data& d, rg_context& context ) {
                            rhi::command_context& commands = context.commands();
                            commands.set_pipeline( pipeline );
                            shader::terrain_draw_constants bound = constants;
                            bound.heights = context.bindless( d.heights );
                            bound.nodes = context.bindless( d.nodes );
                            commands.set_constants( bound );
                            commands.set_constant_buffer( frame );
                            commands.draw( shader::terrain_patch_vertices, count );
                        } );
                }
                blackboard.set( slots::directional_shadow, map );
            }

        private:
            // 深度バイアスは ne.directional_shadows と同じにする(変わったら作り直す)
            rhi::pipeline_handle update_pipeline( render_graph& graph, const directional_shadow_views& views )
            {
                if( m_pipeline && m_depth_bias == views.depth_bias && m_slope_scaled_depth_bias == views.slope_scaled_depth_bias )
                {
                    return m_pipeline.get();
                }
                auto created = m_shaders.create_pipeline( m_device, { .depth_format = rhi::format::d32_float,
                                                                      .cull = rhi::cull_mode::none,   // 山の縁から光が漏れないように裏も描く
                                                                      .depth_test = true,
                                                                      .depth_write = true,
                                                                      .depth_clip = false,
                                                                      .depth_bias = views.depth_bias,
                                                                      .slope_scaled_depth_bias = views.slope_scaled_depth_bias,
                                                                      .debug_name = "ne.terrain_shadows" } );
                if( !created )
                {
                    graph.error( created.error().message );
                    return {};
                }
                m_pipeline = std::move( created ).value();
                m_depth_bias = views.depth_bias;
                m_slope_scaled_depth_bias = views.slope_scaled_depth_bias;
                return m_pipeline.get();
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            rhi::unique_pipeline m_pipeline;
            i32 m_depth_bias = 0;
            float m_slope_scaled_depth_bias = 0.0f;
            std::vector<lod_node> m_nodes;
        };

        result<std::unique_ptr<render_feature>> create_terrain( const feature_context& context )
        {
            rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                              .cull = rhi::cull_mode::back,
                                              .depth_test = true,
                                              .depth_write = true,
                                              .debug_name = "ne.terrain" };
            std::ranges::copy( gbuffer_formats, desc.render_target_formats.begin() );
            auto pipeline = context.create_graphics_pipeline( "ne.terrain_gbuffer.vs", "ne.terrain_gbuffer.ps", desc );
            if( !pipeline )
            {
                return pipeline.error();
            }
            return std::make_unique<terrain_gbuffer_feature>( std::move( pipeline ).value() );
        }

        result<std::unique_ptr<render_feature>> create_terrain_shadows( const feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.terrain_shadow.vs" );
            if( !shaders )
            {
                return shaders.error();
            }
            return std::make_unique<terrain_shadows_feature_impl>( context.device, std::move( shaders ).value() );
        }
    }

    const render::feature_type terrain_feature{ "ne.terrain", &create_terrain, { render::render_phase::opaque } };
    const render::feature_type terrain_shadows_feature{ "ne.terrain_shadows", &create_terrain_shadows, { render::render_phase::after_opaque } };
}
