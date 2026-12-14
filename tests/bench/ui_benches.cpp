// UI の計測(ui::document): 要素の多い画面でのホバーの移動・何も変わらないフレーム・作り直し、長い文字の折り返し幅の変更。
// 1 回 = スタイルの計算 → 配置(update)→ 描画の命令の作成(paint)。文字は本物のフォント(bench_fonts)で並べる

#include "bench.h"
#include "bench_fonts.h"

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"

#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace ne::bench
{
    namespace
    {
        // 使う規則と、この画面では合わない規則(実際のシートと同じく、ほかの画面の規則も並ぶ)。合わせて 40 ほど
        constexpr std::string_view sheet_text = R"(
.screen { flex-direction: column; width: 100%; height: 100%; background: #181818; }
.toolbar { flex-direction: row; gap: 4px; padding: 4px; background: #202020; }
.button { padding: 4px 8px; border-radius: 4px; background: #303030; transition: background 0.1s ease-out; }
.button:hover { background: #404040; }
.button:pressed { background: #505050; }
.button .label { font-size: 13px; color: #e0e0e0; }
.list { flex-direction: column; overflow: scroll; flex-grow: 1; padding: 2px; }
.row { flex-direction: row; align-items: center; gap: 6px; height: 22px; padding: 0px 6px; border-radius: 3px; transition: background 0.08s ease-out; }
.list > .row.even { background: #ffffff06; }
.row:hover { background: #ffffff14; }
.row:selected { background: #3060a0; }
.row:selected:hover { background: #3870b0; }
.icon { width: 16px; height: 16px; border-radius: 3px; background: #6080c0; }
.row:hover .icon { background: #80a0e0; }
.label { flex-grow: 1; font-size: 13px; color: #c8c8c8; white-space: nowrap; }
.row:hover .label { color: #ffffff; }
.value { font-size: 12px; color: #909090; white-space: nowrap; }
.row:hover .value { color: #b0b0b0; }
.badge { width: 8px; height: 8px; border-radius: 4px; background: #40c040; }
.badge.warn { background: #e0a030; }
.row:selected .badge { border: 1px #ffffff; }
.card { padding: 12px; border-radius: 8px; background: #262626; box-shadow: 0px 2px 6px #00000080; }
.card:hover { background: #2c2c2c; }
.card .title { font-size: 16px; color: #ffffff; }
.card .body { font-size: 13px; color: #b0b0b0; }
.dialog { position: absolute; padding: 16px; background: #202020; border: 1px #404040; }
.dialog .buttons { flex-direction: row; justify-content: end; gap: 8px; }
.menu { flex-direction: column; padding: 4px 0px; background: #252525; }
.menu .item { padding: 4px 16px; }
.menu .item:hover { background: #3060a0; }
.menu .item:disabled .label { color: #606060; }
.tabs { flex-direction: row; }
.tab { padding: 4px 12px; color: #a0a0a0; }
.tab:selected { color: #ffffff; border-bottom: 2px #3080ff; }
.tab:hover { background: #ffffff0c; }
.field { padding: 2px 6px; border: 1px #404040; border-radius: 3px; }
.field:focus { border-color: #3080ff; }
.field:invalid { border-color: #e04040; }
.tooltip { padding: 4px 8px; background: #000000e0; font-size: 12px; }
.scroll-hint { opacity: 0.5; }
)";

        constexpr u32 toolbar_buttons = 10;
        constexpr u32 row_count = 395;   // 1 行 5 要素。ツールバーなどと合わせて約 2000 要素

        // 要素の多い画面: ツールバーと、行の並び(アイコン・名前・値・マーク)
        struct list_screen
        {
            list_screen()
            {
                parse_style_sheet( sheet_text, sheet, "bench.nss" );
                doc.set_fonts( bench_fonts() );
                doc.add_style_sheet( sheet );
                const ui::node screen = doc.create( doc.root(), "screen" );
                const ui::node toolbar = doc.create( screen, "toolbar" );
                for( u32 i = 0; i < toolbar_buttons; ++i )
                {
                    const ui::node button = doc.create( toolbar, "button" );
                    doc.set_classes( doc.create_text( button, std::format( "ボタン {}", i ) ), "label" );
                }
                list = doc.create( screen, "list" );
                build_rows();
                // ポインタは list の上にある(先祖の hover は動かしても変わらない)
                doc.set_state( screen, ui::state_bit::hover, true );
                doc.set_state( list, ui::state_bit::hover, true );
                doc.set_state( rows[ 3 ], ui::state_bit::selected, true );
                frame();
            }

            void build_rows()
            {
                rows.clear();
                for( u32 i = 0; i < row_count; ++i )
                {
                    const ui::node row = doc.create( list, i % 2 == 0 ? "row even" : "row" );
                    doc.create( row, "icon" );
                    doc.set_classes( doc.create_text( row, std::format( "アセット_{:04} の名前", i ) ), "label" );
                    doc.set_classes( doc.create_text( row, std::format( "{} KB", ( i * 37 ) % 900 + 12 ) ), "value" );
                    doc.create( row, i % 7 == 0 ? "badge warn" : "badge" );
                    rows.push_back( row );
                }
            }

            // 1 フレーム: スタイル・配置・描画の命令
            void frame()
            {
                doc.update( viewport, 1.0f, 1.0f / 60.0f );
                commands.clear();
                doc.paint( commands );
            }

            const glm::vec2 viewport = glm::vec2( 1280.0f, 9000.0f );   // 行がすべて見える高さ(描く量を毎回同じにする)
            ui::style_sheet sheet;
            ui::text_system text;
            ui::document doc{ text };
            ui::draw_list commands;
            ui::node list;
            std::vector<ui::node> rows;
        };

        // ポインタが隣の行へ動く(前の行の hover を外し、次の行に付ける)
        void hover_move( state& s )
        {
            list_screen screen;
            s.measure( [ & ] {
                const bool forward = s.index() % 2 == 0;
                screen.doc.set_state( screen.rows[ forward ? 100 : 101 ], ui::state_bit::hover, false );
                screen.doc.set_state( screen.rows[ forward ? 101 : 100 ], ui::state_bit::hover, true );
                screen.frame();
                s.count( "laid_out", screen.doc.statistics().laid_out );
                s.count( "nodes", screen.doc.statistics().nodes );
            } );
        }

        // 何も変わらないフレーム(毎フレームの決まった重さ)
        void idle( state& s )
        {
            list_screen screen;
            s.measure( [ & ] {
                screen.frame();
                s.count( "laid_out", screen.doc.statistics().laid_out );
            } );
        }

        // 行をすべて消して作り直す(一覧の中身が替わった)
        void rebuild( state& s )
        {
            list_screen screen;
            s.measure( [ & ] {
                for( const ui::node row : screen.rows )
                {
                    screen.doc.destroy( row );
                }
                screen.build_rows();
                screen.frame();
                s.count( "laid_out", screen.doc.statistics().laid_out );
                s.count( "text_layouts", screen.doc.statistics().text_layouts );
                s.count( "restyled", screen.doc.statistics().restyled );
            } );
        }

        // 長い文字(日本語と英語。約 6000 字)のコンテナの幅を変えて、折り返しを並べ直す
        void wrap_long_text( state& s )
        {
            ui::text_system text;
            ui::document doc( text );
            doc.set_fonts( bench_fonts() );
            doc.edit_layout( doc.root() ).align_items = ui::align::start;
            ui::layout_style column;
            column.width = ui::length::px( 480.0f );
            const ui::node box = doc.create( doc.root(), column );
            std::string paragraph;
            for( int i = 0; i < 120; ++i )
            {
                paragraph += std::format( "第{}節 レンダーグラフはパスの宣言から依存を求め、バリアを置く。The quick brown fox jumps over the lazy dog. ", i );
            }
            doc.create_text( box, paragraph, { .size = 14.0f } );
            doc.update( glm::vec2( 1280.0f, 720.0f ) );
            s.measure( [ & ] {
                doc.edit_layout( box ).width = ui::length::px( s.index() % 2 == 0 ? 520.0f : 480.0f );
                doc.update( glm::vec2( 1280.0f, 720.0f ) );
                s.count( "text_layouts", doc.statistics().text_layouts );
            } );
        }

        const registrar registered[] = {
            { "ui/hover_move_2000", hover_move },
            { "ui/idle_2000", idle },
            { "ui/rebuild_2000", rebuild },
            { "ui/wrap_long_text", wrap_long_text },
        };
    }
}
