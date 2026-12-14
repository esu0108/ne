// ne.debug_draw(output、ne.tonemap の後・ne.output の前): デバッグ描画の線(scene::debug_lines)を scene_color に重ねる。
// トーンマッピングの後なので、色は表示の線形の値のまま出る(露出・ブルームは掛からない)。
// 読むスロット: scene_color(この上に描く)、scene_depth(任意。あれば隠れる線を奥行きで比べる)
// 読むパラメータ: scene::debug_lines(app::run() が scene::debug_draw::take() で入れる。無いか空なら何もしない)
//
// 頂点はこのフレームの一時領域からバッファへコピー、頂点シェーダーが SV_VertexID で読んで、1 本を太さのある四角に広げる
// (端はアンチエイリアス。debug_draw.hlsl)。カメラはジッターの無いもの
// (TAA で線が揺れない)。隠れる線は深度テストを使わず、ピクセルシェーダーが scene_depth を読んで許し幅付きで比べる
// (scene_depth はジッター付きなので、面のすぐ上の線が点滅しないように。debug_draw.hlsl)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/log.h"
#include "ne/render/slots.h"
#include "ne/scene/debug_draw.h"

#include "interop/debug_draw.h"

#include <cstring>

namespace ne::render::features
{
    namespace
    {
        // 1 フレームの頂点の上限(一時領域を使い切らないように。超えた分は描かない)
        constexpr std::size_t max_vertices = 1u << 17;

        // 線の頂点 count 個(2 つで1本)を、1 本 6 頂点の三角形で描くときの頂点の数
        constexpr u32 triangle_vertices( u32 count ) noexcept { return count / 2 * shader::debug_vertices_per_line; }

        class debug_draw_feature final : public render_feature
        {
        public:
            debug_draw_feature( rhi::device& device, const graphics_shaders& lines )
                : m_lines( device, lines,
                           { .topology = rhi::primitive_topology::triangle_list,
                             .cull = rhi::cull_mode::none,
                             .blend = rhi::blend_mode::premultiplied_alpha,
                             .debug_name = "ne.debug_draw" } )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const scene::debug_lines* lines = view.parameters.find<scene::debug_lines>();
                if( lines == nullptr || lines->empty() )
                {
                    return;
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                const rg_texture_desc color_desc = graph.desc( color );
                rg_texture depth = blackboard.find( slots::scene_depth );
                if( depth && ( graph.desc( depth ).width != color_desc.width || graph.desc( depth ).height != color_desc.height ) )
                {
                    depth = {};   // 大きさが違えば比べられない(隠れる線も上に描く)
                }
                const rhi::pipeline_handle pipeline = m_lines.get( graph, color_desc.format );
                if( !pipeline )
                {
                    return;
                }

                packed_vertices packed = pack_vertices( *lines );
                const u32 total = static_cast<u32>( packed.bytes.size() / sizeof( scene::debug_vertex ) );
                const u32 tested_count = packed.tested;
                const u64 size = packed.bytes.size();   // bytes は実行のラムダへ移す(setup より先に作られる)

                struct upload_data
                {
                    rg_buffer vertices;
                };
                const upload_data& upload = graph.add_pass<upload_data>(
                    "debug_draw.upload", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.vertices = builder.write( builder.create_buffer( "debug_draw.vertices", { size } ), rg_access::copy_dest );
                    },
                    [ bytes = std::move( packed.bytes ) ]( const upload_data& d, rg_context& context ) {
                        context.commands().update_buffer( context.buffer( d.vertices ), 0, bytes );
                    } );

                // 奥行きで比べられなければ、隠れる線も重ねる線と一緒に描く
                const line_draw draws{ .pipeline = pipeline,
                                       .tested_count = depth ? tested_count : 0,
                                       .total = total };
                add_line_pass( graph, upload.vertices, color, depth, draws );
            }

        private:
            struct line_draw
            {
                rhi::pipeline_handle pipeline;
                u32 tested_count = 0;   // 先頭からこの数を奥行きと比べる
                u32 total = 0;
            };

            // 線を target に描く。先頭の tested_count 個は depth(シェーダーで読む)と比べ、残りはそのまま重ねる
            static void add_line_pass( render_graph& graph, rg_buffer vertices, rg_texture target, rg_texture depth, const line_draw& draws )
            {
                struct draw_data
                {
                    rg_buffer vertices;
                    rg_texture depth;
                };
                graph.add_pass<draw_data>(
                    "debug_draw.lines", queue_type::graphics,
                    [ & ]( rg_builder& builder, draw_data& d ) {
                        d.vertices = builder.read( vertices );
                        if( depth && draws.tested_count > 0 )
                        {
                            d.depth = builder.read( depth );
                        }
                        builder.color_target( target, rhi::load_op::load );
                    },
                    [ draws ]( const draw_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( draws.pipeline );
                        const u32 vertex_buffer = context.bindless( d.vertices );
                        if( draws.tested_count > 0 )
                        {
                            commands.set_constants( shader::debug_draw_constants{ .vertices = vertex_buffer,
                                                                                  .depth = context.bindless( d.depth ),
                                                                                  .first_line = 0 } );
                            commands.draw( triangle_vertices( draws.tested_count ) );
                        }
                        if( draws.total > draws.tested_count )
                        {
                            commands.set_constants( shader::debug_draw_constants{ .vertices = vertex_buffer,
                                                                                  .depth = shader::invalid_index,
                                                                                  .first_line = draws.tested_count / 2 } );
                            commands.draw( triangle_vertices( draws.total - draws.tested_count ) );
                        }
                    } );
            }

            struct packed_vertices
            {
                std::vector<std::byte> bytes;
                u32 tested = 0;   // 先頭の隠れる線の頂点の数
            };

            // 隠れる線、重ねる線の順に続けて並べる(合わせて max_vertices まで。線の途中で切らない)。
            // 上限を超えたら重ねる線(ギズモなど。少ない)を先に取り、隠れる線を減らす
            packed_vertices pack_vertices( const scene::debug_lines& lines )
            {
                const std::size_t total = lines.depth_tested.size() + lines.overlay.size();
                if( total > max_vertices && !m_warned_limit )
                {
                    log_warning( "デバッグ描画の頂点が {} 個あります。1フレームに描くのは {} 個までです", total, max_vertices );
                    m_warned_limit = true;
                }
                const std::size_t overlay = std::min( lines.overlay.size(), max_vertices ) & ~std::size_t( 1 );
                const std::size_t tested = std::min( lines.depth_tested.size(), max_vertices - overlay ) & ~std::size_t( 1 );
                std::vector<std::byte> bytes( ( tested + overlay ) * sizeof( scene::debug_vertex ) );
                if( tested > 0 )
                {
                    std::memcpy( bytes.data(), lines.depth_tested.data(), tested * sizeof( scene::debug_vertex ) );
                }
                if( overlay > 0 )
                {
                    std::memcpy( bytes.data() + tested * sizeof( scene::debug_vertex ), lines.overlay.data(), overlay * sizeof( scene::debug_vertex ) );
                }
                return { std::move( bytes ), static_cast<u32>( tested ) };
            }

            format_pipelines m_lines;
            bool m_warned_limit = false;
        };
    }

    static feature_result create_debug_draw( const feature_context& context )
    {
        auto lines = context.load_graphics_shaders( "ne.debug_draw.vs", "ne.debug_draw.ps" );
        if( !lines )
        {
            return lines.error();
        }
        return std::make_unique<debug_draw_feature>( context.device, lines.value() );
    }
}

namespace ne::render
{
    const feature_type builtin::debug_draw{ "ne.debug_draw", &features::create_debug_draw, { render_phase::output } };
}
