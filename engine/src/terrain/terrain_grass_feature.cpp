// ne.terrain_grass(opaque: 草)。説明は ne/terrain/render_features.h、シェーダーは terrain_grass.hlsl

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
        // ne.terrain_grass: カメラの周りの輪ごとに草を GBuffer に描き足す(terrain_grass.hlsl)
        // -----------------------------------------------------------------------------------------
        class terrain_grass_feature_impl final : public render_feature
        {
        public:
            explicit terrain_grass_feature_impl( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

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
                const rg_buffer heights = gpu.import( graph );
                const rg_buffer cells = gpu.has_cells() ? gpu.import_cells( graph ) : rg_buffer{};
                const rg_buffer cover = gpu.import_cover( graph, 0 );    // 茂みだけにする
                const rg_buffer cover1 = gpu.import_cover( graph, 1 );   // 生やさない(grass_look::cover1_bare)
                const water_flow_buffers water = import_water( graph, *source );   // 水の中に生やさない(計算の水から)
                struct pass_data
                {
                    rg_buffer heights;
                    rg_buffer cells;
                    rg_buffer cover;
                    rg_buffer cover1;
                    water_flow_buffers water;
                };
                graph.add_pass<pass_data>(
                    "gpu.grass", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.heights = builder.read( heights );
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
                        d.water = water;
                        read_water( builder, water );
                        for( const rg_texture target : targets.colors )
                        {
                            builder.color_target( target, rhi::load_op::load );
                        }
                        builder.depth_target( targets.depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = m_pipeline.get(), rings = std::move( rings ), constants = draw_constants( gpu, 0 ) ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        shader::terrain_draw_constants bound = constants;
                        bound.heights = context.bindless( d.heights );
                        bound.cells = d.cells ? context.bindless( d.cells ) : shader::invalid_index;
                        bound.cover = d.cover ? context.bindless( d.cover ) : shader::invalid_index;
                        bound.cover1 = d.cover1 ? context.bindless( d.cover1 ) : shader::invalid_index;
                        commands.set_constants( bound );
                        for( shader::terrain_grass_frame ring : rings )
                        {
                            bind_water( ring.terrain, d.water, context );
                            commands.set_constant_buffer( ring );
                            commands.draw( shader::terrain_grass_blade_vertices * ring.blades, ring.grid_count * ring.grid_count );
                        }
                    } );
                publish_targets( blackboard, targets );
            }

        private:
            // 輪ごとの定数: 輪 k は間隔 spacing × 2^k、範囲 [ radius × 2^( k − 1 ), radius × 2^k )(k = 0 は真ん中から)、株の葉は blades / 2^( k / 2 )。
            // 格子は間隔の倍数にそろえる(カメラが動いても草は動かない)。幅は間隔と葉の数に合わせて広げる(外ほど疎らで太い)。
            // 輪の外側の半分で株を間引き、外の端で次の輪の草の量にそろえる(keep_end。輪の境目が段に見えない)
            static std::vector<shader::terrain_grass_frame> make_rings( const terrain_view& source, const render_view& view )
            {
                const grass_look& g = source.grass;
                const glm::vec2 center( view.camera.position.x, view.camera.position.z );
                const u32 count = std::min( g.rings, 8u );
                const float max_radius = g.radius * float( 1u << ( count - 1 ) );
                shader::terrain_grass_frame base{};
                base.terrain = make_frame( source, view, glm::mat4( 1.0f ), false );
                base.center = center;
                base.fade_radius = max_radius * std::clamp( g.fade, 0.0f, 1.0f );
                base.max_radius = max_radius;
                std::vector<shader::terrain_grass_frame> rings;
                for( u32 k = 0; k < count; ++k )
                {
                    shader::terrain_grass_frame ring = base;
                    const float scale = float( 1u << k );
                    ring.spacing = g.spacing * scale;
                    // 外の輪ほど株を疎らに(間隔 2 倍)、葉を少なくし(輪 2 つで半分。1 まで)、その分だけ葉を太くする
                    ring.blades = std::max( u32( std::round( float( std::max( g.blades, 1u ) ) / std::sqrt( scale ) ) ), 1u );
                    const float fewer = float( std::max( g.blades, 1u ) ) / float( ring.blades );
                    ring.width = g.width * std::pow( scale * fewer, 0.75f );
                    ring.clump_scale = scale;
                    ring.inner_radius = k == 0 ? 0.0f : g.radius * scale * 0.5f;
                    ring.outer_radius = g.radius * scale;
                    // 格子は輪の外の半径(境目を重ねる分も)を覆う正方形(間隔の倍数の角から)
                    const float reach = ring.outer_radius * ( 1.0f + shader::terrain_grass_ring_overlap );
                    ring.grid_origin = glm::floor( ( center - reach ) / ring.spacing ) * ring.spacing;
                    const glm::vec2 extent = center + reach - ring.grid_origin;
                    ring.grid_count = static_cast<u32>( std::ceil( std::max( extent.x, extent.y ) / ring.spacing ) ) + 1u;
                    rings.push_back( ring );
                }
                // 輪の草の量(株の密度 × 葉の数 × 幅)。外の端で次の輪の量まで間引く(一番外は fade で消すので間引かない)
                const auto amount = []( const shader::terrain_grass_frame& r ) { return float( r.blades ) * r.width / ( r.spacing * r.spacing ); };
                for( std::size_t k = 0; k < rings.size(); ++k )
                {
                    rings[ k ].keep_end = k + 1 < rings.size() ? std::clamp( amount( rings[ k + 1 ] ) / amount( rings[ k ] ), 0.0f, 1.0f ) : 1.0f;
                }
                return rings;
            }

            rhi::unique_pipeline m_pipeline;
        };

        result<std::unique_ptr<render_feature>> create_terrain_grass( const feature_context& context )
        {
            rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                              .cull = rhi::cull_mode::none,   // 草は裏からも見える
                                              .depth_test = true,
                                              .depth_write = true,
                                              .debug_name = "ne.terrain_grass" };
            std::ranges::copy( gbuffer_formats, desc.render_target_formats.begin() );
            auto pipeline = context.create_graphics_pipeline( "ne.terrain_grass.vs", "ne.terrain_grass.ps", desc );
            if( !pipeline )
            {
                return pipeline.error();
            }
            return std::make_unique<terrain_grass_feature_impl>( std::move( pipeline ).value() );
        }
    }

    const render::feature_type terrain_grass_feature{ "ne.terrain_grass", &create_terrain_grass, { render::render_phase::opaque } };
}
