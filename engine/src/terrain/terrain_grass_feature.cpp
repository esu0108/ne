// ne.terrain_grass(opaque: 草)。説明は ne/terrain/render_features.h、シェーダーは terrain_grass.hlsl

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/depth_pyramid.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "grass_rings.h"
#include "terrain_draw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <span>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // -----------------------------------------------------------------------------------------
        // ne.terrain_grass: カメラの周りの輪ごとに草を GBuffer に描き足す(terrain_grass.hlsl)
        // -----------------------------------------------------------------------------------------
        class terrain_grass_feature_impl final : public render_feature
        {
        public:
            terrain_grass_feature_impl( rhi::unique_pipeline cull, rhi::unique_pipeline gbuffer, rhi::unique_handle<rhi::command_signature_handle> signature,
                                        depth_pyramid pyramid )
                : m_cull( std::move( cull ) ), m_gbuffer( std::move( gbuffer ) ), m_signature( std::move( signature ) ), m_pyramid( std::move( pyramid ) )
            {
            }

            // occlusion: 先に描いた深度(デプスプリパスの木と地形)に隠れた株を捨てる(既定でオン。切れば画面の外だけ捨てる)
            void parameters( parameter_list& list ) override { list.add( "occlusion", m_occlusion ); }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                if( source == nullptr || !source->grass.enabled || source->grass.rings == 0 || source->grass.spacing <= 0.0f )
                {
                    return;
                }
                const slot_targets targets = find_targets( graph, blackboard, "ne.terrain_grass" );
                if( !targets )
                {
                    return;
                }
                gpu_terrain& gpu = *source->terrain;
                std::vector<shader::terrain_grass_frame> rings = make_rings( *source, view );
                u32 clump_count = 0;   // 選んだ株のバッファの大きさ(輪ごとに格子の点の数だけ)
                for( u32 i = 0; i < rings.size(); ++i )
                {
                    rings[ i ].ring = i;
                    rings[ i ].first_clump = clump_count;
                    clump_count += rings[ i ].grid_count * rings[ i ].grid_count;
                }
                const ground_inputs ground{ .heights = gpu.import( graph ),
                                            .cells = gpu.has_cells() ? gpu.import_cells( graph ) : rg_buffer{},
                                            .cover = gpu.import_cover( graph, 0 ),
                                            .cover1 = gpu.import_cover( graph, 1 ),
                                            .more_covers = import_frame_covers( graph, gpu ),
                                            .water = import_water( graph, *source ) };
                const shader::terrain_draw_constants constants = draw_constants( gpu, 0 );

                // 1. 引数(輪ごとの間接描画。インスタンスの数は 0 から数える)
                struct arguments_data
                {
                    rg_buffer arguments;
                };
                std::vector<rhi::indirect_draw> initial;
                for( const shader::terrain_grass_frame& ring : rings )
                {
                    initial.push_back( { .vertex_count = shader::terrain_grass::leaf_vertices( ring.leaf_kind, ring.segments ) * ring.blades } );
                }
                const rg_buffer arguments = graph
                                                .add_pass<arguments_data>(
                                                    "gpu.grass_arguments", queue_type::graphics,
                                                    [ & ]( rg_builder& builder, arguments_data& d ) {
                                                        d.arguments = builder.write( builder.create_buffer( "gpu.grass_arguments", { sizeof( rhi::indirect_draw ) * initial.size() } ),
                                                                                     rg_access::copy_dest );
                                                    },
                                                    [ initial ]( const arguments_data& d, rg_context& context ) {
                                                        context.commands().update_buffer( context.buffer( d.arguments ), 0, std::as_bytes( std::span( initial ) ) );
                                                    } )
                                                .arguments;

                // 2. 隠れているかを調べる深度(セルの一番奥)。プリパスの後の scene_depth
                const rg_texture pyramid = m_occlusion ? m_pyramid.add( graph, targets.depth, "gpu.grass_occlusion", depth_pyramid::keep::farthest ) : rg_texture{};

                // 3. カリング: 株ごとに 1 回だけ判定し、画面の外と隠れた株を捨てて詰めて書く
                struct cull_data
                {
                    ground_reads ground;
                    rg_texture pyramid;
                    rg_buffer clumps;
                    rg_buffer arguments;
                };
                const cull_data& culled = graph.add_pass<cull_data>(
                    "gpu.grass_cull", queue_type::graphics,
                    [ & ]( rg_builder& builder, cull_data& d ) {
                        d.ground = read_ground( builder, ground );
                        if( pyramid )
                        {
                            d.pyramid = builder.read( pyramid );
                        }
                        d.clumps = builder.write( builder.create_buffer( "gpu.grass_clumps", { u64( std::max( clump_count, 1u ) ) * sizeof( shader::terrain_grass_clump ) } ) );
                        d.arguments = builder.write( arguments );
                    },
                    [ pipeline = m_cull.get(), rings, constants ]( const cull_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bind_ground( constants, d.ground, context ) );
                        const rhi::buffer_handle uavs[] = { context.buffer( d.clumps ), context.buffer( d.arguments ) };
                        commands.set_unordered_access( uavs );
                        for( shader::terrain_grass_frame ring : rings )
                        {
                            bind_ring( ring, d.ground, context );
                            ring.pyramid = d.pyramid ? context.bindless( d.pyramid ) : shader::invalid_index;
                            commands.set_constant_buffer( ring );
                            commands.dispatch( rhi::group_count( ring.grid_count * ring.grid_count, shader::terrain_grass_cull_group ) );
                        }
                    } );

                // 4. 選んだ株だけを描く(輪ごとの間接描画)
                struct draw_data
                {
                    ground_reads ground;
                    rg_buffer clumps;
                    rg_buffer arguments;
                };
                graph.add_pass<draw_data>(
                    "gpu.grass", queue_type::graphics,
                    [ & ]( rg_builder& builder, draw_data& d ) {
                        d.ground = read_ground( builder, ground );
                        d.clumps = builder.read( culled.clumps );
                        d.arguments = builder.read( culled.arguments, rg_access::indirect_argument );
                        for( const rg_texture target : targets.colors )
                        {
                            builder.color_target( target, rhi::load_op::load );
                        }
                        builder.depth_target( targets.depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = m_gbuffer.get(), signature = m_signature.get(), rings, constants ]( const draw_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bind_ground( constants, d.ground, context ) );
                        for( shader::terrain_grass_frame ring : rings )
                        {
                            bind_ring( ring, d.ground, context );
                            ring.clumps = context.bindless( d.clumps );
                            commands.set_constant_buffer( ring );
                            commands.execute_indirect( signature, 1, context.buffer( d.arguments ), u64( ring.ring ) * sizeof( rhi::indirect_draw ) );
                        }
                    } );
                publish_targets( blackboard, targets );
            }

        private:
            // 草の生やし方が読む地形のバッファ
            struct ground_inputs
            {
                rg_buffer heights;
                rg_buffer cells;
                rg_buffer cover;    // 茂みだけにする
                rg_buffer cover1;   // 生やさない(grass_look::bare)
                frame_covers more_covers;
                water_flow_buffers water;   // 水の中に生やさない(計算の水から)
            };
            using ground_reads = ground_inputs;

            static ground_reads read_ground( rg_builder& builder, const ground_inputs& in )
            {
                ground_reads d;
                d.heights = builder.read( in.heights );
                if( in.cells )
                {
                    d.cells = builder.read( in.cells );
                }
                if( in.cover )
                {
                    d.cover = builder.read( in.cover );
                }
                if( in.cover1 )
                {
                    d.cover1 = builder.read( in.cover1 );
                }
                d.more_covers = read_frame_covers( builder, in.more_covers );
                d.water = in.water;
                read_water( builder, in.water );
                return d;
            }

            static shader::terrain_draw_constants bind_ground( shader::terrain_draw_constants bound, const ground_reads& d, rg_context& context )
            {
                bound.heights = context.bindless( d.heights );
                bound.cells = d.cells ? context.bindless( d.cells ) : shader::invalid_index;
                bound.cover = d.cover ? context.bindless( d.cover ) : shader::invalid_index;
                bound.cover1 = d.cover1 ? context.bindless( d.cover1 ) : shader::invalid_index;
                return bound;
            }

            static void bind_ring( shader::terrain_grass_frame& ring, const ground_reads& d, rg_context& context )
            {
                bind_water( ring.terrain, d.water, context );
                bind_frame_covers( ring.terrain, d.more_covers, context );
            }

            static std::vector<shader::terrain_grass_frame> make_rings( const terrain_view& source, const render_view& view )
            {
                const grass_look& g = source.grass;
                const glm::vec2 center( view.camera.position.x, view.camera.position.z );
                const std::vector<grass_ring> rules = make_grass_rings( g );
                const float max_radius = rules.empty() ? 0.0f : rules.back().outer_radius;
                shader::terrain_grass_frame base{};
                base.terrain = make_frame( source, view, glm::mat4( 1.0f ), 0u );
                base.center = center;
                base.fade_radius = max_radius * std::clamp( g.fade, 0.0f, 1.0f );
                base.max_radius = max_radius;
                base.strand_pitch = 2.0f * g.width;   // 葉の束の葉は、近くの葉の 2 倍の幅
                std::vector<shader::terrain_grass_frame> rings;
                for( const grass_ring& rule : rules )
                {
                    shader::terrain_grass_frame ring = base;
                    ring.leaf_kind = rule.leaf_kind;
                    ring.segments = rule.segments;
                    ring.blades = rule.blades;
                    ring.spacing = rule.spacing;
                    ring.width = rule.width;
                    ring.inner_radius = rule.inner_radius;
                    ring.outer_radius = rule.outer_radius;
                    ring.keep_end = rule.keep_end;
                    ring.clump_scale = rule.clump_scale;
                    // 格子は輪の外の半径(境目を重ねる分も)を覆う正方形(間隔の倍数の角から)
                    const float reach = ring.outer_radius * ( 1.0f + shader::terrain_grass_ring_overlap );
                    ring.grid_origin = glm::floor( ( center - reach ) / ring.spacing ) * ring.spacing;
                    const glm::vec2 extent = center + reach - ring.grid_origin;
                    ring.grid_count = static_cast<u32>( std::ceil( std::max( extent.x, extent.y ) / ring.spacing ) ) + 1u;
                    rings.push_back( ring );
                }
                return rings;
            }

            rhi::unique_pipeline m_cull;
            rhi::unique_pipeline m_gbuffer;
            rhi::unique_handle<rhi::command_signature_handle> m_signature;   // 間接描画(indirect_draw)
            depth_pyramid m_pyramid;
            bool m_occlusion = true;
        };

        result<std::unique_ptr<render_feature>> create_terrain_grass( const feature_context& context )
        {
            auto cull = context.create_compute_pipeline( "ne.terrain_grass_cull.cs" );
            if( !cull )
            {
                return cull.error();
            }
            rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                              .cull = rhi::cull_mode::none,   // 草は裏からも見える
                                              .depth_test = true,
                                              .depth_write = true,
                                              .debug_name = "ne.terrain_grass" };
            std::ranges::copy( gbuffer_formats, desc.render_target_formats.begin() );
            auto gbuffer = context.create_graphics_pipeline( "ne.terrain_grass.vs", "ne.terrain_grass.ps", desc );
            if( !gbuffer )
            {
                return gbuffer.error();
            }
            const rhi::indirect_argument arguments[] = { { rhi::indirect_argument_type::draw } };
            rhi::command_signature_desc signature_desc;
            signature_desc.arguments = arguments;
            signature_desc.stride = sizeof( rhi::indirect_draw );
            signature_desc.debug_name = "ne.terrain_grass.signature";
            auto signature = rhi::adopt( context.device, context.device.create_command_signature( signature_desc ) );
            if( !signature )
            {
                return signature.error();
            }
            auto pyramid = depth_pyramid::create( context );
            if( !pyramid )
            {
                return pyramid.error();
            }
            return std::make_unique<terrain_grass_feature_impl>( std::move( cull ).value(), std::move( gbuffer ).value(), std::move( signature ).value(),
                                                                 std::move( pyramid ).value() );
        }
    }

    const render::feature_type terrain_grass_feature{ "ne.terrain_grass", &create_terrain_grass, { render::render_phase::opaque } };
}
