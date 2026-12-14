// ne.depth_of_field(post_process。ne.taa の後、ne.motion_blur の前に置く): 被写界深度(depth_of_field.hlsl)。
// - dof.setup: 半解像度の色と錯乱円の半径を作り、32x32 ピクセル(半解像度で 16x16)のタイルごとの最大・最小を求める
// - dof.neighbors: タイルの近傍 ±2 の最大・最小(ぼけが隣のタイルから届く分)
// - dof.gather: 半解像度で、近傍の最大の半径の円(か多角形)の上を輪で読み、奥のレイヤーと手前のレイヤーに分けて集める
// - dof.postfilter: 3x3 のテントで、読む点の間の隙間をならす
// - dof.composite: 全解像度で、くっきりした色・奥のレイヤー・手前のレイヤーを重ねる。出力が scene_color を置き換える
// ぼけの大きさはカメラのレンズ(view.parameters の camera_lens。app::run() が scene::camera から入れる)で決まる
// (render::circle_of_confusion)。この機能のパラメータは絞りの形と読み方だけ。
// レンズが無いとき、ぼけないレンズ(ピンホールなど)、半径が 1 ピクセルに届かないときは何もしない。
// 読むスロット: scene_color、scene_depth
// 書くスロット: scene_color

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/depth_of_field.h"
#include "ne/render/slots.h"

#include "interop/depth_of_field.h"

#include <algorithm>
#include <optional>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format layer_format = rhi::format::r16g16b16a16_float;
        // 全解像度のピクセルで、ぼけの半径の上限(近傍のタイルが届く範囲)
        constexpr float radius_limit = 2.0f * static_cast<float>( shader::dof_tile_size * shader::dof_neighbor_reach );

        // 5 つのパスが共有する大きさと定数(番号はパスの中で設定する)
        struct dof_layout
        {
            rg_texture_desc color_desc;   // 全解像度(出力)
            rg_texture_desc half_desc;    // 半解像度の色とレイヤー
            rg_texture_desc tile_desc;    // タイル
            shader::dof_constants constants;
            shader::dof_frame frame;

            static dof_layout of( const rg_texture_desc& color_target, const shader::dof_frame& frame_constants ) noexcept
            {
                const u32 half_width = ( color_target.width + 1 ) / 2;
                const u32 half_height = ( color_target.height + 1 ) / 2;
                const u32 tiles_x = rhi::group_count( half_width, shader::dof_tile_size );
                const u32 tiles_y = rhi::group_count( half_height, shader::dof_tile_size );
                return {
                    .color_desc = color_target,
                    .half_desc = { .width = half_width, .height = half_height, .format = layer_format },
                    .tile_desc = { .width = tiles_x, .height = tiles_y, .format = layer_format },
                    .constants = { .color = shader::invalid_index,
                                   .depth = shader::invalid_index,
                                   .half_color = shader::invalid_index,
                                   .tiles = shader::invalid_index,
                                   .neighbors = shader::invalid_index,
                                   .far_layer = shader::invalid_index,
                                   .near_layer = shader::invalid_index,
                                   .width = color_target.width,
                                   .height = color_target.height,
                                   .half_width = half_width,
                                   .half_height = half_height,
                                   .tiles_x = tiles_x,
                                   .tiles_y = tiles_y },
                    .frame = frame_constants,
                };
            }
        };

        struct setup_data
        {
            rg_texture color;
            rg_texture depth;
            rg_texture half;
            rg_texture tiles;
        };

        struct neighbors_data
        {
            rg_texture tiles;
            rg_texture neighbors;
        };

        // 集める・ならすパスの出力(奥のレイヤーと手前のレイヤー)と入力
        struct layers_data
        {
            rg_texture in_a;        // gather: 半解像度の色、postfilter: 奥のレイヤー
            rg_texture in_b;        // postfilter: 手前のレイヤー
            rg_texture neighbors;
            rg_texture far_layer;
            rg_texture near_layer;
        };

        struct composite_data
        {
            rg_texture color;
            rg_texture half;
            rg_texture neighbors;
            rg_texture far_layer;
            rg_texture near_layer;
            rg_texture output;
        };

        struct depth_of_field_pipelines
        {
            rhi::unique_pipeline setup;        // dof.setup
            rhi::unique_pipeline neighbors;    // dof.neighbors
            rhi::unique_pipeline gather;       // dof.gather
            rhi::unique_pipeline postfilter;   // dof.postfilter
            rhi::unique_pipeline composite;    // dof.composite
        };

        class depth_of_field_feature final : public render_feature
        {
        public:
            explicit depth_of_field_feature( depth_of_field_pipelines pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "blades", m_blades, 0u, 16u );                        // 絞りの羽根の数。3 未満なら円
                list.add( "blade_rotation", m_blade_rotation, 0.0f, 360.0f );   // 度
                list.add( "max_radius", m_max_radius, 1.0f, radius_limit );     // 全解像度のピクセル
                list.add( "rings", m_rings, 2u, 6u );                           // 集めるときの輪の数(輪 k に 8k 個)
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                const camera_lens* lens = view.parameters.find<camera_lens>();
                if( !color || !depth || !lens )
                {
                    return;
                }
                rg_texture_desc color_desc = graph.desc( color );
                color_desc.clear_color = {};
                const std::optional<shader::dof_frame> frame = make_frame( *lens, view.camera, color_desc.height );
                if( !frame )
                {
                    return;
                }
                const dof_layout layout = dof_layout::of( color_desc, *frame );
                const setup_data& setup = add_setup( graph, layout, color, depth );
                const rg_texture neighbors = add_neighbors( graph, layout, setup.tiles );
                const layers_data& gathered = add_gather( graph, layout, setup.half, neighbors );
                const layers_data& filtered = add_postfilter( graph, layout, gathered, neighbors );
                blackboard.set( slots::scene_color, add_composite( graph, layout, color, setup.half, neighbors, filtered ) );
            }

        private:

            const setup_data& add_setup( render_graph& graph, const dof_layout& layout, rg_texture color, rg_texture depth ) const
            {
                return graph.add_pass<setup_data>(
                    "dof.setup", queue_type::graphics,
                    [ & ]( rg_builder& builder, setup_data& d ) {
                        d.color = builder.read( color );
                        d.depth = builder.read( depth );
                        d.half = builder.write( builder.create_texture( "dof.half", layout.half_desc ) );
                        d.tiles = builder.write( builder.create_texture( "dof.tiles", layout.tile_desc ) );
                    },
                    [ pipeline_state = m_pipelines.setup.get(), constants = layout.constants, frame = layout.frame ]( const setup_data& d, rg_context& context ) {
                        shader::dof_constants c = constants;
                        c.color = context.bindless( d.color );
                        c.depth = context.bindless( d.depth );
                        rhi::command_context& commands = bind_compute( context, pipeline_state, c, { context.uav( d.half ), context.uav( d.tiles ) } );
                        commands.set_constant_buffer( frame );
                        commands.dispatch( c.tiles_x, c.tiles_y );
                    } );
            }

            rg_texture add_neighbors( render_graph& graph, const dof_layout& layout, rg_texture tiles ) const
            {
                return graph
                    .add_pass<neighbors_data>(
                        "dof.neighbors", queue_type::graphics,
                        [ & ]( rg_builder& builder, neighbors_data& d ) {
                            d.tiles = builder.read( tiles );
                            d.neighbors = builder.write( builder.create_texture( "dof.neighbors", layout.tile_desc ) );
                        },
                        [ pipeline_state = m_pipelines.neighbors.get(), constants = layout.constants ]( const neighbors_data& d, rg_context& context ) {
                            shader::dof_constants c = constants;
                            c.tiles = context.bindless( d.tiles );
                            rhi::command_context& commands = bind_compute( context, pipeline_state, c, { context.uav( d.neighbors ) } );
                            dispatch_pixels( commands, c.tiles_x, c.tiles_y, shader::dof_group_size );
                        } )
                    .neighbors;
            }

            const layers_data& add_gather( render_graph& graph, const dof_layout& layout, rg_texture half, rg_texture neighbors ) const
            {
                return graph.add_pass<layers_data>(
                    "dof.gather", queue_type::graphics,
                    [ & ]( rg_builder& builder, layers_data& d ) {
                        d.in_a = builder.read( half );
                        d.neighbors = builder.read( neighbors );
                        d.far_layer = builder.write( builder.create_texture( "dof.far", layout.half_desc ) );
                        d.near_layer = builder.write( builder.create_texture( "dof.near", layout.half_desc ) );
                    },
                    [ pipeline_state = m_pipelines.gather.get(), constants = layout.constants, frame = layout.frame ]( const layers_data& d, rg_context& context ) {
                        shader::dof_constants c = constants;
                        c.half_color = context.bindless( d.in_a );
                        c.neighbors = context.bindless( d.neighbors );
                        rhi::command_context& commands =
                            bind_compute( context, pipeline_state, c, { context.uav( d.far_layer ), context.uav( d.near_layer ) } );
                        commands.set_constant_buffer( frame );
                        dispatch_pixels( commands, c.half_width, c.half_height, shader::dof_group_size );
                    } );
            }

            const layers_data& add_postfilter( render_graph& graph, const dof_layout& layout, const layers_data& gathered, rg_texture neighbors ) const
            {
                return graph.add_pass<layers_data>(
                    "dof.postfilter", queue_type::graphics,
                    [ & ]( rg_builder& builder, layers_data& d ) {
                        d.in_a = builder.read( gathered.far_layer );
                        d.in_b = builder.read( gathered.near_layer );
                        d.neighbors = builder.read( neighbors );
                        d.far_layer = builder.write( builder.create_texture( "dof.far_filtered", layout.half_desc ) );
                        d.near_layer = builder.write( builder.create_texture( "dof.near_filtered", layout.half_desc ) );
                    },
                    [ pipeline_state = m_pipelines.postfilter.get(), constants = layout.constants ]( const layers_data& d, rg_context& context ) {
                        shader::dof_constants c = constants;
                        c.far_layer = context.bindless( d.in_a );
                        c.near_layer = context.bindless( d.in_b );
                        c.neighbors = context.bindless( d.neighbors );
                        rhi::command_context& commands =
                            bind_compute( context, pipeline_state, c, { context.uav( d.far_layer ), context.uav( d.near_layer ) } );
                        dispatch_pixels( commands, c.half_width, c.half_height, shader::dof_group_size );
                    } );
            }

            rg_texture add_composite( render_graph& graph, const dof_layout& layout, rg_texture color, rg_texture half, rg_texture neighbors,
                                      const layers_data& filtered ) const
            {
                return graph
                    .add_pass<composite_data>(
                        "dof.composite", queue_type::graphics,
                        [ & ]( rg_builder& builder, composite_data& d ) {
                            d.color = builder.read( color );
                            d.half = builder.read( half );
                            d.neighbors = builder.read( neighbors );
                            d.far_layer = builder.read( filtered.far_layer );
                            d.near_layer = builder.read( filtered.near_layer );
                            d.output = builder.write( builder.create_texture( "dof.color", layout.color_desc ) );
                        },
                        [ pipeline_state = m_pipelines.composite.get(), constants = layout.constants ]( const composite_data& d, rg_context& context ) {
                            shader::dof_constants c = constants;
                            c.color = context.bindless( d.color );
                            c.half_color = context.bindless( d.half );
                            c.neighbors = context.bindless( d.neighbors );
                            c.far_layer = context.bindless( d.far_layer );
                            c.near_layer = context.bindless( d.near_layer );
                            rhi::command_context& commands = bind_compute( context, pipeline_state, c, { context.uav( d.output ) } );
                            dispatch_pixels( commands, c.width, c.height, shader::dof_group_size );
                        } )
                    .output;
            }

            // レンズと出力の高さから、シェーダーに渡す値を求める。ぼけが 1 ピクセルに届かなければ無し
            std::optional<shader::dof_frame> make_frame( const camera_lens& lens, const render_camera& camera, u32 height ) const
            {
                const std::optional<circle_of_confusion> coc = circle_of_confusion::of( lens, camera, height );
                const float max_radius = std::min( m_max_radius, radius_limit );
                if( !coc || std::min( coc->largest_radius(), max_radius ) < 1.0f )
                {
                    return std::nullopt;
                }
                return shader::dof_frame{
                    .coc_scale = coc->scale,
                    .focus_ratio = coc->focus_ratio,
                    .max_radius = max_radius,
                    .rings = m_rings,
                    .blades = m_blades,
                    .blade_rotation = glm::radians( m_blade_rotation ),
                    .pad0 = 0.0f,
                    .pad1 = 0.0f,
                };
            }

            depth_of_field_pipelines m_pipelines;
            u32 m_blades = 6;
            float m_blade_rotation = 0.0f;
            float m_max_radius = 32.0f;
            u32 m_rings = 4;
        };
    }

    static feature_result create_depth_of_field( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.dof_setup.cs", "ne.dof_neighbors.cs", "ne.dof_gather.cs",
                                                   "ne.dof_postfilter.cs", "ne.dof_composite.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ setup_cs, neighbors_cs, gather_cs, postfilter_cs, composite_cs ] = *pipelines;
        return std::make_unique<depth_of_field_feature>( depth_of_field_pipelines{ .setup = std::move( setup_cs ),
                                                                                   .neighbors = std::move( neighbors_cs ),
                                                                                   .gather = std::move( gather_cs ),
                                                                                   .postfilter = std::move( postfilter_cs ),
                                                                                   .composite = std::move( composite_cs ) } );
    }
}

namespace ne::render
{
    const feature_type builtin::depth_of_field{ "ne.depth_of_field", &features::create_depth_of_field, { render_phase::post_process } };
}
