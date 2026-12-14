// ne.motion_blur(post_process。ne.taa の後、ne.bloom の前に置く): タイルを使ったモーションブラー(motion_blur.hlsl)。
// - motion_blur.tiles: ピクセルごとの動きと深度をまとめて書き、32x32 ピクセルのタイルごとの最大の動き・最小の長さを求める
// - motion_blur.neighbors: タイルの近傍 3x3 の最大の動き(ぼかしが隣のタイルから届く分)
// - motion_blur.gather: 近傍の最大の動きに沿って読む。止まっている所はコピーするだけ、動きの長さがそろっている所は平均、
//   それ以外は前後関係で重みを付ける
// ぼかしの長さは「このフレームと前のフレームの位置の差 × shutter」(shutter = 露光の時間 ÷ フレームの時間。0.5 は 180 度の
// シャッター)。半径は max_radius(タイルの大きさ 32 ピクセルまで)で切る。shutter が 0 のときと、最初のフレーム・
// renderer::reset_history() の後(前のフレームの位置が無い)は何もしない。
// 読むスロット: scene_color、scene_depth、motion_vectors(任意。無ければ・背景はカメラの動きを深度から求める)
// 書くスロット: scene_color

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/math.h"
#include "ne/render/slots.h"

#include "interop/motion_blur.h"

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format velocity_format = rhi::format::r16g16b16a16_float;

        // 3 つのパスが共有する大きさと定数
        struct blur_layout
        {
            rg_texture_desc color_desc;
            rg_texture_desc velocity_desc;
            rg_texture_desc tile_desc;
            shader::motion_blur_constants constants;
        };

        struct tiles_data
        {
            rg_texture depth;
            rg_texture motion;
            rg_texture velocity;
            rg_texture tiles;
        };

        struct neighbors_data
        {
            rg_texture tiles;
            rg_texture neighbors;
        };

        struct gather_data
        {
            rg_texture color;
            rg_texture velocity;
            rg_texture neighbors;
            rg_texture output;
        };

        struct motion_blur_pipelines
        {
            rhi::unique_pipeline tiles;       // motion_blur.tiles
            rhi::unique_pipeline neighbors;   // motion_blur.neighbors
            rhi::unique_pipeline gather;      // motion_blur.gather
        };

        class motion_blur_feature final : public render_feature
        {
        public:
            explicit motion_blur_feature( motion_blur_pipelines pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "shutter", m_shutter, 0.0f, 1.0f );
                list.add( "samples", m_samples, 2u, 32u );
                list.add( "max_radius", m_max_radius, 1.0f, static_cast<float>( shader::motion_blur_tile_size ) );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                const rg_texture motion = blackboard.find( slots::motion_vectors );
                if( !color || !depth || m_shutter <= 0.0f || view.history_reset )
                {
                    return;
                }
                const blur_layout layout = make_layout( graph.desc( color ) );
                const tiles_data& tiles = add_tiles( graph, layout, depth, motion );
                const rg_texture neighbors = add_neighbors( graph, layout, tiles.tiles );
                blackboard.set( slots::scene_color, add_gather( graph, layout, color, tiles.velocity, neighbors ) );
            }

        private:
            blur_layout make_layout( rg_texture_desc color_desc ) const
            {
                color_desc.clear_color = {};
                const u32 tiles_x = rhi::group_count( color_desc.width, shader::motion_blur_tile_size );
                const u32 tiles_y = rhi::group_count( color_desc.height, shader::motion_blur_tile_size );
                return {
                    .color_desc = color_desc,
                    .velocity_desc = { .width = color_desc.width, .height = color_desc.height, .format = velocity_format },
                    .tile_desc = { .width = tiles_x, .height = tiles_y, .format = velocity_format },
                    .constants = { .color = shader::invalid_index,   // 番号はパスの中で設定する
                                   .depth = shader::invalid_index,
                                   .motion = shader::invalid_index,
                                   .velocity = shader::invalid_index,
                                   .tiles = shader::invalid_index,
                                   .neighbors = shader::invalid_index,
                                   .width = color_desc.width,
                                   .height = color_desc.height,
                                   .tiles_x = tiles_x,
                                   .tiles_y = tiles_y,
                                   .samples = ( m_samples + 1 ) & ~1u,   // 中心の両側に同じ数
                                   .scale = m_shutter,
                                   .max_radius = m_max_radius },
                };
            }

            const tiles_data& add_tiles( render_graph& graph, const blur_layout& layout, rg_texture depth, rg_texture motion ) const
            {
                return graph.add_pass<tiles_data>(
                    "motion_blur.tiles", queue_type::graphics,
                    [ & ]( rg_builder& builder, tiles_data& d ) {
                        d.depth = builder.read( depth );
                        d.motion = motion ? builder.read( motion ) : rg_texture{};
                        d.velocity = builder.write( builder.create_texture( "motion_blur.velocity", layout.velocity_desc ) );
                        d.tiles = builder.write( builder.create_texture( "motion_blur.tiles", layout.tile_desc ) );
                    },
                    [ pipeline = m_pipelines.tiles.get(), constants = layout.constants ]( const tiles_data& d, rg_context& context ) {
                        shader::motion_blur_constants c = constants;
                        c.depth = context.bindless( d.depth );
                        c.motion = d.motion ? context.bindless( d.motion ) : shader::invalid_index;
                        rhi::command_context& commands = bind_compute( context, pipeline, c, { context.uav( d.velocity ), context.uav( d.tiles ) } );
                        commands.dispatch( c.tiles_x, c.tiles_y );
                    } );
            }

            rg_texture add_neighbors( render_graph& graph, const blur_layout& layout, rg_texture tiles ) const
            {
                return graph
                    .add_pass<neighbors_data>(
                        "motion_blur.neighbors", queue_type::graphics,
                        [ & ]( rg_builder& builder, neighbors_data& d ) {
                            d.tiles = builder.read( tiles );
                            d.neighbors = builder.write( builder.create_texture( "motion_blur.neighbors", layout.tile_desc ) );
                        },
                        [ pipeline = m_pipelines.neighbors.get(), constants = layout.constants ]( const neighbors_data& d, rg_context& context ) {
                            shader::motion_blur_constants c = constants;
                            c.tiles = context.bindless( d.tiles );
                            rhi::command_context& commands = bind_compute( context, pipeline, c, { context.uav( d.neighbors ) } );
                            dispatch_pixels( commands, c.tiles_x, c.tiles_y, shader::motion_blur_group_size );
                        } )
                    .neighbors;
            }

            rg_texture add_gather( render_graph& graph, const blur_layout& layout, rg_texture color, rg_texture velocity, rg_texture neighbors ) const
            {
                return graph
                    .add_pass<gather_data>(
                        "motion_blur.gather", queue_type::graphics,
                        [ & ]( rg_builder& builder, gather_data& d ) {
                            d.color = builder.read( color );
                            d.velocity = builder.read( velocity );
                            d.neighbors = builder.read( neighbors );
                            d.output = builder.write( builder.create_texture( "motion_blur.color", layout.color_desc ) );
                        },
                        [ pipeline = m_pipelines.gather.get(), constants = layout.constants ]( const gather_data& d, rg_context& context ) {
                            shader::motion_blur_constants c = constants;
                            c.color = context.bindless( d.color );
                            c.velocity = context.bindless( d.velocity );
                            c.neighbors = context.bindless( d.neighbors );
                            rhi::command_context& commands = bind_compute( context, pipeline, c, { context.uav( d.output ) } );
                            dispatch_pixels( commands, c.width, c.height, shader::motion_blur_group_size );
                        } )
                    .output;
            }

            motion_blur_pipelines m_pipelines;
            float m_shutter = 0.5f;
            u32 m_samples = 8;
            float m_max_radius = static_cast<float>( shader::motion_blur_tile_size );
        };
    }

    static feature_result create_motion_blur( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.motion_blur_tiles.cs", "ne.motion_blur_neighbors.cs", "ne.motion_blur_gather.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ tiles_cs, neighbors_cs, gather_cs ] = *pipelines;
        return std::make_unique<motion_blur_feature>(
            motion_blur_pipelines{ .tiles = std::move( tiles_cs ), .neighbors = std::move( neighbors_cs ), .gather = std::move( gather_cs ) } );
    }
}

namespace ne::render
{
    const feature_type builtin::motion_blur{ "ne.motion_blur", &features::create_motion_blur, { render_phase::post_process } };
}
