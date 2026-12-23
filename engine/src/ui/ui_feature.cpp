// ne.ui(after_output): ui::ui_overlay(ui::draw_list)を final_output に重ねる。
//
// - 図形・切り抜き・変形・辺ごとの枠線の表は、フレームごとの upload ヒープのバッファに書き、頂点シェーダーがそこから直接読む
//   (図形1つを読むのは4頂点だけなので、GPU 専用のバッファへコピーしない)。バッファは同時に実行中のフレームの数だけ持ち、
//   足りなければ大きく作り直す(古いバッファの解放は GPU の使用が終わるまで遅れる)。グラフの列の表も同じバッファの続きに書く。
// - 字の輪郭のデータ(ui::glyph_atlas)は、ピクセルシェーダーが何度も読むので GPU 専用のバッファにコピーして持ち続ける。
//   増えた分だけを upload ヒープ経由でコピーする(パス "ui.glyphs")。足りなければ2倍で作り直し、全体をコピー直す。
// - 図形すべてをインスタンス描画1回で描く(テクスチャはバインドレスなので画像が変わっても分けない)。
//   後ろをぼかす図形(draw_list::add_backdrop())があるときだけ、その前で描くのを区切り、そこまでに描いた画面をぼかして続きを描く
//   (src/ui/ui_backdrop.h)。バックバッファも、sRGB の変換をしない SRV で直接読む。
// - sRGB の値のまま混ぜる: 書く先が sRGB の形式のバックバッファなら、sRGB の変換をしないビュー(raw_view)で書く。
//   ほかの sRGB の形式(エディタのゲームのパネルのテクスチャなど)には、シェーダーで線形に直した色を書く(linear_output)。
// - HDR10 のとき(output_mode::hdr10): final_output ではなく、透明でクリアした ui_overlay(RGBA8)に同じ値で描き、
//   スロット ui_overlay に置く。compose のフェーズの ne.compose がシーンと合わせる。
// - 3D 空間の板(ui::world_ui_panels)は、画面の UI より前のパス "ui.world" で、遠い板から順に板ごとに1回の
//   インスタンス描画で描く。図形の四角の角を板の行列(ジッターの無いカメラ)でクリップ空間へ移す。物の陰は
//   scene_depth を SRV で読んでピクセルシェーダーで比べる(深度のターゲットは使わず、深度は書かない)。
// 読むスロット: final_output、scene_depth(任意。3D 空間の板があるとき)、scene_color(任意。HDR10 で後ろをぼかすとき)
// 書くスロット: ui_overlay(HDR10 のとき)

#include "ne/ui/render_feature.h"

#include "ne/render/render_feature.h"
#include "ne/render/render_graph.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/slots.h"
#include "ne/interop/ui_shapes.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/text.h"
#include "ui/ui_backdrop.h"

#include "interop/ui_backdrop.h"

#include <glm/gtc/matrix_access.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace ne::ui
{
    namespace
    {
        using namespace ne::render;

        constexpr u64 min_upload_size = 64 * 1024;
        constexpr u64 min_glyph_buffer_size = 1 << 20;

        constexpr u64 align16( u64 v ) noexcept
        {
            return ( v + 15 ) & ~u64( 15 );
        }

        // 3D 空間の板をクリップ空間へ移す行列と、滑らかにする幅。視錐台の外なら nullopt
        std::optional<shader::ui_panel> make_world_ui_panel( const glm::mat4& view_projection, const world_ui_panel& panel, glm::vec2 viewport )
        {
            const glm::mat4 to_clip = view_projection * panel.world;
            const glm::vec2 corners[] = { { 0.0f, 0.0f }, { panel.size.x, 0.0f }, { panel.size.x, panel.size.y }, { 0.0f, panel.size.y } };
            glm::vec4 clip[ 4 ];
            for( int i = 0; i < 4; ++i )
            {
                clip[ i ] = to_clip * glm::vec4( corners[ i ], 0.0f, 1.0f );
            }
            // 4 つの角がすべて同じ面の外なら見えない(reversed-Z、遠方無限: 近平面は z <= w)
            const auto all_outside = [ & ]( auto&& outside ) {
                for( const glm::vec4& c : clip )
                {
                    if( !outside( c ) )
                    {
                        return false;
                    }
                }
                return true;
            };
            if( all_outside( []( const glm::vec4& c ) { return c.x < -c.w; } ) || all_outside( []( const glm::vec4& c ) { return c.x > c.w; } ) ||
                all_outside( []( const glm::vec4& c ) { return c.y < -c.w; } ) || all_outside( []( const glm::vec4& c ) { return c.y > c.w; } ) ||
                all_outside( []( const glm::vec4& c ) { return c.z > c.w; } ) )
            {
                return std::nullopt;
            }

            // 画面の 1 ピクセルが板の何ピクセルか(辺ごとの、板の長さ ÷ 画面の長さの最大。カメラの後ろの角を含む辺は使わない)
            float margin = 1.0f;
            for( int i = 0; i < 4; ++i )
            {
                const glm::vec4& a = clip[ i ];
                const glm::vec4& b = clip[ ( i + 1 ) % 4 ];
                if( a.w <= 1e-6f || b.w <= 1e-6f )
                {
                    continue;
                }
                const glm::vec2 screen = ( glm::vec2( a ) / a.w - glm::vec2( b ) / b.w ) * 0.5f * viewport;
                const float length = glm::length( screen );
                const float edge = ( i % 2 == 0 ) ? panel.size.x : panel.size.y;
                if( length > 1e-6f )
                {
                    margin = std::max( margin, edge / length );
                }
            }

            shader::ui_panel record{};
            record.to_clip_x = glm::row( to_clip, 0 );
            record.to_clip_y = glm::row( to_clip, 1 );
            record.to_clip_z = glm::row( to_clip, 2 );
            record.to_clip_w = glm::row( to_clip, 3 );
            record.margin = std::min( std::ceil( margin ), 64.0f );
            record.depth_mode = static_cast<u32>( panel.depth );
            record.occluded_opacity = std::clamp( panel.occluded_opacity, 0.0f, 1.0f );
            record.reserved = 0;
            return record;
        }

        class ui_feature final : public render_feature
        {
        public:
            ui_feature( rhi::device& device, graphics_shaders shaders, backdrop_blur blur )
                : m_device( device ), m_shaders( std::move( shaders ) ), m_blur( std::move( blur ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const ui::draw_list* const screen_list = view.parameters.get<ui_overlay>().list;
                const std::span<const world_ui_panel> panel_list = view.parameters.get<world_ui_panels>().panels;
                const bool screen = screen_list && !screen_list->empty();
                if( ( !screen && panel_list.empty() ) || view.width == 0 || view.height == 0 )
                {
                    return;
                }
                const std::optional<draw_target> target = prepare_target( graph, blackboard, view, screen ? screen_list : nullptr );
                if( !target )
                {
                    return;
                }
                if( !panel_list.empty() )
                {
                    add_world_pass( graph, view, *target, matching_depth( graph, blackboard, target->texture ) );
                }
                if( screen )
                {
                    add_screen_passes( graph, view, *target, *screen_list );
                }
            }

        private:
            // UI のパスが共通に使う、書く先・パイプライン・字の輪郭のデータ
            struct draw_target
            {
                rg_texture texture;
                rg_color_target color;
                rhi::pipeline_handle pipeline;
                bool linear_output = false;               // shader::ui_constants::linear_output
                const ui::glyph_atlas* atlas = nullptr;   // 1 つのビューの UI は同じ glyph_atlas を使う
                rg_buffer glyphs;
                u32 glyph_bindless = rhi::invalid_bindless_index;
                backdrop_source behind;                   // 後ろをぼかすときに読む画面
            };

            std::optional<draw_target> prepare_target( render_graph& graph, rg_blackboard& blackboard, const render_view& view,
                                                       const ui::draw_list* screen_list )
            {
                const rg_texture output = blackboard.get( slots::final_output );
                if( !output )
                {
                    return std::nullopt;
                }
                const bool overlay = view.parameters.get<output_settings>().mode == output_mode::hdr10;
                draw_target target;
                target.texture = overlay ? add_overlay( graph, blackboard, graph.desc( output ) ) : output;
                const rhi::format format = graph.desc( target.texture ).format;
                const rhi::format raw_format = rhi::without_srgb( format );
                // sRGB の形式: バックバッファなら変換しないビューで sRGB の値のまま混ぜる。そうでなければ(エディタのゲームのパネルの
                // テクスチャなど)sRGB の RTV に、シェーダーで線形に直した色を書く
                const bool raw = raw_format != format && graph.is_back_buffer( target.texture );
                target.linear_output = raw_format != format && !raw;
                target.color = { .load = rhi::load_op::load, .raw_view = raw };
                target.behind = overlay ? hdr_backdrop( blackboard, view, target.texture )
                                        : backdrop_source{ .color = target.texture,
                                                           .encoding = target.linear_output ? shader::ui_backdrop_linear : shader::ui_backdrop_encoded };
                target.behind.size = glm::uvec2( graph.desc( target.texture ).width, graph.desc( target.texture ).height );
                target.pipeline = pipeline_for( graph, raw ? raw_format : format );
                if( !target.pipeline )
                {
                    return std::nullopt;
                }
                target.atlas = find_atlas( screen_list, view.parameters.get<world_ui_panels>().panels );
                if( target.atlas )
                {
                    target.glyphs = sync_glyphs( graph, *target.atlas );
                    if( !target.glyphs )
                    {
                        return std::nullopt;
                    }
                    target.glyph_bindless = m_device.bindless_index( m_glyphs.buffer.get() );
                }
                return target;
            }

            // HDR10: 後ろの画面は、トーンマッピングの後の scene_color に ui_overlay を重ねたもの(ne.compose と同じ混ぜ方)。
            // ぼかした色は ui_overlay に描くので、UI の白より明るい所は UI の白になる
            static backdrop_source hdr_backdrop( rg_blackboard& blackboard, const render_view& view, rg_texture overlay )
            {
                const output_settings output = view.parameters.get<output_settings>();
                const float paper_white = std::max( output.paper_white, 1.0f );
                return { .color = blackboard.find( slots::scene_color ),
                         .overlay = overlay,
                         .encoding = shader::ui_backdrop_hdr,
                         .scale = paper_white / std::max( output.ui_white, 1.0f ),
                         .maximum = std::max( output.peak, paper_white ) / paper_white };
            }

            static const ui::glyph_atlas* find_atlas( const ui::draw_list* screen_list, std::span<const world_ui_panel> panel_list ) noexcept
            {
                if( screen_list && screen_list->atlas() )
                {
                    return screen_list->atlas();
                }
                for( const world_ui_panel& panel : panel_list )
                {
                    if( panel.list && panel.list->atlas() )
                    {
                        return panel.list->atlas();
                    }
                }
                return nullptr;
            }

            // 物の陰は scene_depth と比べる(出力と同じ大きさのときだけ)
            static rg_texture matching_depth( render_graph& graph, rg_blackboard& blackboard, rg_texture target )
            {
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !depth )
                {
                    return {};
                }
                const rg_texture_desc& a = graph.desc( depth );
                const rg_texture_desc& b = graph.desc( target );
                return a.width == b.width && a.height == b.height ? depth : rg_texture{};
            }

            // 図形の番号の範囲 [first, last) の描画 1 回。後ろをぼかす図形から始まるなら、backdrop はそのぼかしたテクスチャ
            struct draw_range
            {
                u32 first = 0;
                u32 last = 0;
                rg_texture backdrop;
            };

            // 画面の UI。後ろをぼかす図形が無ければ、パスも描画も 1 回
            void add_screen_passes( render_graph& graph, const render_view& view, const draw_target& target, const ui::draw_list& list )
            {
                const backdrop_plan plan = plan_backdrops( list, target.behind.size );
                const auto upload = upload_list( graph, list, 0, plan.regions );
                if( !upload )
                {
                    return;
                }
                shader::ui_constants constants = make_constants( *upload, target.glyph_bindless );
                constants.linear_output = target.linear_output ? 1u : 0u;
                constants.pixel_to_ndc = glm::vec2( 2.0f / static_cast<float>( view.width ), -2.0f / static_cast<float>( view.height ) );

                const u32 count = static_cast<u32>( list.primitives().size() );
                const u32 first_group = plan.groups.empty() ? count : plan.groups.front().primitive;
                if( first_group > 0 )
                {
                    add_draw_pass( graph, target, constants, { { .first = 0, .last = first_group, .backdrop = {} } } );
                }
                for( std::size_t g = 0; g < plan.groups.size(); ++g )
                {
                    const auto regions = std::span( plan.regions ).subspan( plan.groups[ g ].first_region, plan.groups[ g ].region_count );
                    const std::vector<rg_texture> blurred = m_blur.add_passes( graph, target.behind, regions );
                    const u32 end = g + 1 < plan.groups.size() ? plan.groups[ g + 1 ].primitive : count;
                    std::vector<draw_range> ranges;
                    for( std::size_t i = 0; i < regions.size(); ++i )
                    {
                        ranges.push_back( { .first = regions[ i ].primitive, .last = i + 1 < regions.size() ? regions[ i + 1 ].primitive : end, .backdrop = blurred[ i ] } );
                    }
                    add_draw_pass( graph, target, constants, std::move( ranges ) );
                }
            }

            void add_draw_pass( render_graph& graph, const draw_target& target, const shader::ui_constants& constants, std::vector<draw_range> ranges )
            {
                struct pass_data
                {
                    std::vector<draw_range> ranges;
                };
                graph.add_pass<pass_data>(
                    "ui", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        if( target.glyphs )
                        {
                            builder.read( target.glyphs );
                        }
                        for( const draw_range& range : ranges )
                        {
                            if( range.backdrop )
                            {
                                builder.read( range.backdrop );
                            }
                        }
                        builder.color_target( target.texture, target.color );
                        d.ranges = std::move( ranges );
                    },
                    [ pipeline = target.pipeline, constants ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        for( const draw_range& range : d.ranges )
                        {
                            shader::ui_constants c = constants;
                            c.primitive_offset += range.first * static_cast<u32>( sizeof( shader::ui_primitive ) );   // SV_InstanceID は 0 から
                            c.backdrop = range.backdrop ? context.bindless( range.backdrop ) : shader::invalid_index;
                            commands.set_constants( c );
                            commands.draw( 4, range.last - range.first );
                        }
                    } );
            }

            // HDR10: UI を描く透明な RGBA8 を作り、スロット ui_overlay に置く
            static rg_texture add_overlay( render_graph& graph, rg_blackboard& blackboard, const rg_texture_desc output )
            {
                struct pass_data
                {
                    rg_texture overlay;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "ui.clear", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.overlay = builder.create_texture( "ui_overlay", { .width = output.width, .height = output.height, .format = rhi::format::r8g8b8a8_unorm } );
                        builder.color_target( d.overlay, rhi::load_op::clear );
                    },
                    []( const pass_data&, rg_context& ) {} );
                blackboard.set( slots::ui_overlay, data.overlay );
                return data.overlay;
            }

            struct allocation
            {
                std::byte* data = nullptr;
                rhi::buffer_handle buffer;
                u32 bindless = rhi::invalid_bindless_index;
                u64 offset = 0;
            };

            // draw_list 1 つ分を upload ヒープに書いた場所
            struct uploaded_list
            {
                u32 buffer = rhi::invalid_bindless_index;
                std::array<u64, ui::draw_table_count> tables{};   // 表ごとの先頭(バッファの中のバイト)
                u64 extra = 0;                                    // 続きに取った領域(板の ui_panel)
                std::byte* extra_data = nullptr;

                u32 operator[]( ui::draw_table t ) const noexcept { return static_cast<u32>( tables[ static_cast<std::size_t>( t ) ] ); }
            };

            // draw_list のすべての表(と、続きに extra_size バイト)を upload ヒープに書く。
            // regions は後ろをぼかす図形の範囲(図形に書き足す)
            std::optional<uploaded_list> upload_list( render_graph& graph, const ui::draw_list& list, u64 extra_size = 0, std::span<const backdrop_region> regions = {} )
            {
                const auto tables = list.tables();
                std::array<u64, ui::draw_table_count> offsets{};
                u64 end = 0;
                for( std::size_t t = 0; t < tables.size(); ++t )
                {
                    offsets[ t ] = end;
                    end = align16( end + tables[ t ].size() );
                }
                const auto upload = allocate( graph, end + extra_size );
                if( !upload )
                {
                    return std::nullopt;
                }
                uploaded_list out{ .buffer = upload->bindless, .extra = upload->offset + end, .extra_data = upload->data + end };
                for( std::size_t t = 0; t < tables.size(); ++t )
                {
                    out.tables[ t ] = upload->offset + offsets[ t ];
                    if( !tables[ t ].empty() )
                    {
                        std::memcpy( upload->data + offsets[ t ], tables[ t ].data(), tables[ t ].size() );
                    }
                }
                std::byte* primitives = upload->data + offsets[ static_cast<std::size_t>( ui::draw_table::primitives ) ];
                for( const backdrop_region& region : regions )
                {
                    shader::ui_primitive p = list.primitives()[ region.primitive ];
                    shader::ui_backdrop backdrop = shader::ui_backdrop_of( p );
                    backdrop.scale = 1.0f / static_cast<float>( region.reduction );
                    backdrop.origin = region.origin;
                    backdrop.texels = region.texels();
                    p = shader::ui_pack_backdrop( p, backdrop );
                    std::memcpy( primitives + region.primitive * sizeof( p ), &p, sizeof( p ) );
                }
                return out;
            }

            static shader::ui_constants make_constants( const uploaded_list& u, u32 glyphs )
            {
                return { .buffer = u.buffer,
                         .primitive_offset = u[ ui::draw_table::primitives ],
                         .clip_offset = u[ ui::draw_table::clips ],
                         .glyphs = glyphs,
                         .pixel_to_ndc = glm::vec2( 0.0f ),
                         .plot_offset = u[ ui::draw_table::plot_columns ],
                         .panel = shader::ui_no_panel,
                         .depth = shader::invalid_index,
                         .transform_offset = u[ ui::draw_table::transforms ],
                         .linear_output = 0,
                         .border_offset = u[ ui::draw_table::borders ],
                         .gradient_offset = u[ ui::draw_table::gradient_stops ],
                         .backdrop = shader::invalid_index,
                         .reserved0 = 0,
                         .reserved1 = 0 };
            }

            struct visible_panel
            {
                const world_ui_panel* panel;
                shader::ui_panel record;
                float distance;
            };

            struct world_draw
            {
                shader::ui_constants constants;
                u32 count;
            };

            // 視錐台の中の板を、遠い順に並べる
            std::vector<visible_panel> collect_visible_panels( render_graph& graph, const render_view& view, const ui::glyph_atlas* atlas )
            {
                const std::span<const world_ui_panel> panel_list = view.parameters.get<world_ui_panels>().panels;
                const glm::vec2 viewport( static_cast<float>( view.width ), static_cast<float>( view.height ) );
                std::vector<visible_panel> visible;
                visible.reserve( panel_list.size() );
                for( const world_ui_panel& panel : panel_list )
                {
                    if( !panel.list || panel.list->empty() || panel.size.x <= 0.0f || panel.size.y <= 0.0f )
                    {
                        continue;
                    }
                    if( panel.list->atlas() && panel.list->atlas() != atlas )
                    {
                        if( !m_warned_atlas )
                        {
                            graph.error( "ne.ui: 1つのビューの UI は同じ glyph_atlas(text_system)で作ってください" );
                            m_warned_atlas = true;
                        }
                        continue;
                    }
                    const std::optional<shader::ui_panel> record = make_world_ui_panel( view.camera.unjittered_view_projection, panel, viewport );
                    if( !record )
                    {
                        continue;   // 視錐台の外
                    }
                    const glm::vec3 center = glm::vec3( panel.world * glm::vec4( panel.size * 0.5f, 0.0f, 1.0f ) );
                    visible.push_back( { &panel, *record, glm::length( center - view.camera.position ) } );
                }
                std::stable_sort( visible.begin(), visible.end(), []( const visible_panel& a, const visible_panel& b ) { return a.distance > b.distance; } );
                return visible;
            }

            // 板ごとに図形と板の行列(ui_panel)を upload ヒープに書く
            std::optional<std::vector<world_draw>> upload_panels( render_graph& graph, std::span<const visible_panel> visible, u32 glyph_bindless )
            {
                std::vector<world_draw> draws;
                draws.reserve( visible.size() );
                for( const visible_panel& v : visible )
                {
                    const auto upload = upload_list( graph, *v.panel->list, sizeof( shader::ui_panel ) );
                    if( !upload )
                    {
                        return std::nullopt;
                    }
                    std::memcpy( upload->extra_data, &v.record, sizeof( v.record ) );
                    shader::ui_constants constants = make_constants( *upload, glyph_bindless );
                    constants.panel = static_cast<u32>( upload->extra );
                    draws.push_back( { constants, static_cast<u32>( v.panel->list->primitives().size() ) } );
                }
                return draws;
            }

            // 3D 空間の板: 視錐台の外を捨て、遠い板から順に、板ごとに1回のインスタンス描画で描く
            void add_world_pass( render_graph& graph, const render_view& view, const draw_target& target, rg_texture depth )
            {
                const std::vector<visible_panel> visible = collect_visible_panels( graph, view, target.atlas );
                if( visible.empty() )
                {
                    return;
                }
                std::optional<std::vector<world_draw>> draws = upload_panels( graph, visible, target.glyph_bindless );
                if( !draws )
                {
                    return;
                }
                struct pass_data
                {
                    rg_texture depth;
                };
                graph.add_pass<pass_data>(
                    "ui.world", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        if( target.glyphs )
                        {
                            builder.read( target.glyphs );
                        }
                        if( depth )
                        {
                            d.depth = builder.read( depth );
                        }
                        builder.color_target( target.texture, target.color );
                    },
                    [ pipeline = target.pipeline, linear = target.linear_output, draws = std::move( *draws ) ]( const pass_data& d, rg_context& context ) {
                        const u32 depth_index = d.depth ? context.bindless( d.depth ) : shader::invalid_index;
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        for( const world_draw& draw : draws )
                        {
                            shader::ui_constants constants = draw.constants;
                            constants.depth = depth_index;
                            constants.linear_output = linear ? 1u : 0u;
                            commands.set_constants( constants );
                            commands.draw( 4, draw.count );
                        }
                    } );
            }

            // このフレームの upload ヒープのバッファ。同じフレームに複数のビューを描くと、続きに書く
            struct upload_slot
            {
                rhi::unique_buffer buffer;
                std::byte* mapped = nullptr;
                u64 capacity = 0;
                u64 used = 0;
                u64 frame = ~0ull;
                // このフレームに大きく作り直す前のバッファ(このフレームの前の書き込み・コピーするパスが指している)。
                // 次にこの番号のフレームを使うとき(GPU の使用が終わった後)に捨てる
                std::vector<rhi::unique_buffer> retired;
            };

            // GPU に置いた字の輪郭のデータ
            struct glyph_buffer
            {
                rhi::unique_buffer buffer;
                u64 capacity = 0;
                u64 uploaded = 0;     // コピー終えた大きさ(バイト)
                u64 atlas_id = 0;     // コピーしている glyph_atlas
            };

            // このフレームの upload ヒープから size バイトを取る(16 バイト境界)
            std::optional<allocation> allocate( render_graph& graph, u64 size )
            {
                const u64 frame = m_device.frame_number();
                upload_slot& slot = m_slots[ frame % rhi::frames_in_flight ];
                if( slot.frame != frame )
                {
                    slot.frame = frame;
                    slot.used = 0;
                    slot.retired.clear();
                }
                const u64 offset = align16( slot.used );
                if( offset + size > slot.capacity )
                {
                    // 作り直す。古いバッファはこのフレームの前の書き込み・コピーするパスが指しているので、retired に残す
                    const u64 capacity = std::max( min_upload_size, align16( std::max( size, slot.capacity ) * 3 / 2 ) );
                    auto created = rhi::adopt( m_device, m_device.create_buffer( { .size = capacity,
                                                                                    .usage = rhi::buffer_usage::shader_resource,
                                                                                    .memory = rhi::memory_type::upload,
                                                                                    .debug_name = "ne.ui.upload" } ) );
                    if( !created )
                    {
                        graph.error( created.error().message );
                        return std::nullopt;
                    }
                    if( slot.buffer )
                    {
                        slot.retired.push_back( std::move( slot.buffer ) );   // すぐに捨てると、前に取った領域の番号が無効になる
                    }
                    slot.buffer = std::move( created ).value();
                    slot.mapped = m_device.mapped_data( slot.buffer.get() );
                    slot.capacity = capacity;
                    slot.used = 0;
                    return allocate( graph, size );
                }
                slot.used = offset + size;
                return allocation{ .data = slot.mapped + offset,
                                   .buffer = slot.buffer.get(),
                                   .bindless = m_device.bindless_index( slot.buffer.get() ),
                                   .offset = offset };
            }

            // 字の輪郭のデータの増えた分を GPU へコピー、グラフに取り込んだバッファを返す
            rg_buffer sync_glyphs( render_graph& graph, const ui::glyph_atlas& atlas )
            {
                const u64 size = atlas.size();   // この時点までに書かれた分(draw_list の字はすべてこれより前を指す)
                if( m_glyphs.atlas_id != atlas.instance_id() )
                {
                    m_glyphs.atlas_id = atlas.instance_id();
                    m_glyphs.uploaded = 0;
                }
                if( !m_glyphs.buffer || size > m_glyphs.capacity )
                {
                    const u64 capacity = std::max( min_glyph_buffer_size, std::bit_ceil( std::max<u64>( size, 1 ) ) );
                    auto created = rhi::adopt( m_device, m_device.create_buffer( { .size = capacity,
                                                                                    .usage = rhi::buffer_usage::shader_resource,
                                                                                    .memory = rhi::memory_type::gpu,
                                                                                    .debug_name = "ne.ui.glyphs" } ) );
                    if( !created )
                    {
                        graph.error( created.error().message );
                        return {};
                    }
                    m_glyphs.buffer = std::move( created ).value();
                    m_glyphs.capacity = capacity;
                    m_glyphs.uploaded = 0;
                }

                rg_buffer imported = graph.import_buffer( "ne.ui.glyphs", m_glyphs.buffer.get() );
                if( size <= m_glyphs.uploaded )
                {
                    return imported;
                }

                const u64 begin = m_glyphs.uploaded;
                const u64 length = size - begin;
                const auto upload = allocate( graph, length );
                if( !upload )
                {
                    return {};
                }
                atlas.copy( begin, std::span( upload->data, static_cast<std::size_t>( length ) ) );
                m_glyphs.uploaded = size;

                struct pass_data
                {
                    rg_buffer glyphs;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "ui.glyphs", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) { d.glyphs = builder.write( imported, rg_access::copy_dest ); },
                    [ source = upload->buffer, source_offset = upload->offset, begin, length ]( const pass_data& d, rg_context& context ) {
                        context.commands().copy_buffer( context.buffer( d.glyphs ), begin, source, source_offset, length );
                    } );
                return data.glyphs;
            }

            // 出力の形式ごとにパイプラインを作る
            rhi::pipeline_handle pipeline_for( render_graph& graph, rhi::format format )
            {
                for( const auto& [ f, pipeline ] : m_pipelines )
                {
                    if( f == format )
                    {
                        return pipeline.get();
                    }
                }
                auto created = m_shaders.create_pipeline( m_device, { .render_target_formats = { format },
                                                                      .topology = rhi::primitive_topology::triangle_strip,
                                                                      .cull = rhi::cull_mode::none,
                                                                      .blend = rhi::blend_mode::premultiplied_alpha,
                                                                      .debug_name = "ne.ui" } );
                if( !created )
                {
                    graph.error( created.error().message );
                    return {};
                }
                return m_pipelines.emplace_back( format, std::move( created ).value() ).second.get();
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            backdrop_blur m_blur;
            std::vector<std::pair<rhi::format, rhi::unique_pipeline>> m_pipelines;
            std::array<upload_slot, rhi::frames_in_flight> m_slots;
            glyph_buffer m_glyphs;
            bool m_warned_atlas = false;
        };
    }

    namespace
    {
        result<std::unique_ptr<render::render_feature>> create_ui_feature( const render::feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.ui.vs", "ne.ui.ps" );
            if( !shaders )
            {
                return shaders.error();
            }
            auto blur = backdrop_blur::create( context );
            if( !blur )
            {
                return blur.error();
            }
            return std::make_unique<ui_feature>( context.device, std::move( shaders ).value(), std::move( blur ).value() );
        }
    }

    const render::feature_type feature{ "ne.ui", &create_ui_feature, { render::render_phase::after_output } };
}
