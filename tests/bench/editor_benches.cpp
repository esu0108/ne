// エディタの計測(1 回 = 1 フレーム。UI の更新と描画の命令の作成まで。文字は本物のフォント):
// - 外枠(editor_shell)にシーンのタブ(ヒエラルキーとインスペクタ)、アセットのパネル(2000 個)を載せた何もしないフレーム、
//   選ぶエンティティを替えたフレーム、ドッキングの境界線をドラッグしている間のフレーム
// - .nss のタブ(規則 40)で値のフィールドに 1 文字打ったフレームと、値を決めた(Enter)フレーム
// - ローカライズのタブ(キー 500 × 3 言語)の何もしないフレーム

#include "bench.h"
#include "bench_fonts.h"

#include "support/editor_host_fixture.h"
#include "support/pointer_input.h"
#include "support/temp_folder.h"
#include "support/ui_input.h"

#include "editor/assets_panel.h"
#include "editor/editor_shell.h"
#include "editor/editor_workspaces.h"
#include "editor/nss_document.h"
#include "editor/scene_tab.h"
#include "editor/strings_document.h"
#include "editor/strings_drafts.h"
#include "ne/asset/asset_database.h"
#include "ne/editor/editor_texts.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/draw_list.h"

#include <doctest/doctest.h>   // 準備の確認(REQUIRE。bench.cpp)

#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::bench
{
    namespace
    {
        constexpr glm::vec2 window_size( 1600.0f, 900.0f );
        constexpr float delta_time = 1.0f / 60.0f;
        const platform::input_state idle_input = test::at( glm::vec2( -10.0f ) );

        void write_file( const std::filesystem::path& path, std::string_view text )
        {
            std::filesystem::create_directories( path.parent_path() );
            std::ofstream out( path, std::ios::binary | std::ios::trunc );
            out << text;
        }

        // ルートの直下に count 個のアセット(テクスチャ・メッシュ・マテリアルを順に)のインデックス
        asset::asset_database make_assets( const test::temp_folder& folder, u32 count )
        {
            constexpr std::string_view types[] = { "texture", "mesh", "material" };
            constexpr std::string_view file_extensions[] = { "png", "glb", "nmat" };
            std::string manifest;
            for( u32 i = 0; i < count; ++i )
            {
                manifest += std::format( "{}\t{}\tasset_{:04}.bin\tasset_{:04}.{}\n", guid{ 9, i + 1 }.to_string(), types[ i % 3 ], i, i,
                                         file_extensions[ i % 3 ] );
            }
            folder.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
            auto loaded = asset::asset_database::load( folder.path() );
            REQUIRE( loaded );
            return std::move( loaded ).value();
        }

        // n か子孫で、クラス name を持つ最初の要素
        ui::node find_class( const ui::document& doc, ui::node n, std::string_view name )
        {
            if( doc.has_class( n, name ) )
            {
                return n;
            }
            for( ui::node c = doc.first_child( n ); c.valid(); c = doc.next_sibling( c ) )
            {
                if( const ui::node found = find_class( doc, c, name ); found.valid() )
                {
                    return found;
                }
            }
            return {};
        }

        // エディタの外枠と、シーンのタブ・アセットのパネル(editor_app と同じ順で 1 フレームを動かす)
        struct shell_scene
        {
            struct options
            {
                u32 groups = 0;      // シーンの親のエンティティ(それぞれ子が 10)。0 ならシーンのタブを作らない
                u32 assets = 0;      // 0 ならアセットのパネルを作らない
            };

            explicit shell_scene( const options& o ) : database( make_assets( folder, o.assets ) )
            {
                editor::add_editor_texts( texts );
                texts.set_language( "ja" );
                shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
                shell->set_fonts( bench_fonts() );
                host.emplace( editor::document_host{ .doc = shell->doc(), .input = shell->input(), .root = shell->root(), .texts = texts, .clipboard = &clipboard } );
                if( o.groups > 0 )
                {
                    build_scene( o.groups );
                    tab = std::make_unique<editor::scene_tab>( editor::scene_tab_desc{ .host = *host,
                                                                                        .outline = shell->panel_content( editor::panels::hierarchy ),
                                                                                        .properties = shell->panel_content( editor::panels::inspector ),
                                                                                        .registry = registry,
                                                                                        .components = components,
                                                                                        .selected = selected,
                                                                                        .panels = { std::string( editor::panels::scene ) } } );
                    REQUIRE( tab->open( {} ) );
                    selected.select( entities[ 1 ] );
                }
                if( o.assets > 0 )
                {
                    panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                            .input = shell->input(),
                                                                                            .root = shell->root(),
                                                                                            .content = shell->panel_content( editor::panels::assets ),
                                                                                            .texts = texts,
                                                                                            .assets = &database,
                                                                                            .clipboard = &clipboard } );
                    frame();
                    shell->show_panel( editor::panels::assets );
                }
                for( int i = 0; i < 4; ++i )
                {
                    frame();
                }
            }
            ~shell_scene()
            {
                panel.reset();
                tab.reset();
                shell.reset();
            }

            double laid_out() const { return shell->doc().statistics().laid_out; }

            void build_scene( u32 groups )
            {
                scene::register_components( components );
                for( u32 g = 0; g < groups; ++g )
                {
                    const entt::entity parent = registry.create();
                    registry.emplace<scene::entity_name>( parent, std::format( "グループ {}", g ) );
                    registry.emplace<scene::transform>( parent );
                    entities.push_back( parent );
                    for( u32 c = 0; c < 10; ++c )
                    {
                        const entt::entity child = registry.create();
                        registry.emplace<scene::entity_name>( child, std::format( "物 {}-{}", g, c ) );
                        scene::transform t;
                        t.position = glm::vec3( static_cast<float>( c ), 0.0f, static_cast<float>( g ) );
                        registry.emplace<scene::transform>( child, t );
                        REQUIRE( scene::set_parent( registry, child, parent, false ) );
                        entities.push_back( child );
                    }
                }
            }

            void frame( const platform::input_state& raw = idle_input )
            {
                shell->begin_frame( raw, delta_time );
                const editor::editor_frame f{ .raw = raw, .input = shell->layer_input(), .delta_time = delta_time, .selected = selected };
                if( tab )
                {
                    tab->process( f );
                    tab->update( delta_time );
                    tab->history().update( tab->interacting() );
                }
                if( panel )
                {
                    panel->process( f );
                }
                shell->end_frame( window_size, 1.0f, {} );
                commands.clear();
                shell->paint( commands );
                shell->paint_overlay( commands );
            }

            test::temp_folder folder{ "bench_editor" };
            asset::asset_database database;
            ui::text_system text;
            editor::text_catalog texts;
            test::fake_clipboard clipboard;
            std::unique_ptr<editor::editor_shell> shell;
            editor::selection selected;
            scene::component_registry components;
            entt::registry registry;
            std::vector<entt::entity> entities;
            std::optional<editor::document_host> host;   // shell を作ってから
            std::unique_ptr<editor::scene_tab> tab;
            std::unique_ptr<editor::assets_panel> panel;
            ui::draw_list commands;
        };

        void scene_idle( state& s )
        {
            shell_scene fixture( { .groups = 100 } );
            s.measure( [ & ] {
                fixture.frame();
                s.count( "laid_out", fixture.laid_out() );
            } );
        }

        // 選ぶエンティティを交互に替える(インスペクタを作り直す)
        void scene_select( state& s )
        {
            shell_scene fixture( { .groups = 100 } );
            s.measure( [ & ] {
                fixture.selected.select( fixture.entities[ s.index() % 2 == 0 ? 2 : 3 ] );
                fixture.frame();
                s.count( "laid_out", fixture.laid_out() );
            } );
        }

        void assets_idle( state& s )
        {
            shell_scene fixture( { .assets = 2000 } );
            s.measure( [ & ] {
                fixture.frame();
                s.count( "laid_out", fixture.laid_out() );
                s.count( "rows", static_cast<double>( fixture.panel->rows().size() ) );
            } );
        }

        // ドッキングの境界線(最初のもの)を押したまま、左右に動かす
        void splitter_drag( state& s )
        {
            shell_scene fixture( { .groups = 100, .assets = 2000 } );
            const ui::node splitter = find_class( fixture.shell->doc(), fixture.shell->dock().root(), "dock-splitter" );
            REQUIRE( splitter.valid() );
            const glm::vec2 grab = test::ui_fixture::center( fixture.shell->doc(), splitter );
            fixture.frame( test::press_at( grab ) );
            s.measure( [ & ] {
                const float offset = s.index() % 2 == 0 ? 30.0f : -30.0f;
                fixture.frame( test::held_at( grab + glm::vec2( offset ) ) );
                s.count( "laid_out", fixture.laid_out() );
            } );
            fixture.frame( test::release_at( grab ) );
        }

        // タブ 1 つを editor_host_fixture で動かす
        struct single_tab final : test::editor_host_fixture
        {
            single_tab()
                : editor_host_fixture( { .viewport = window_size, .interaction = { .keyboard_navigation = false, .gamepad_navigation = false } } )
            {
                doc.set_fonts( bench_fonts() );
            }
            ~single_tab() override { tab.reset(); }

            void open( std::unique_ptr<editor::editor_document> opened )
            {
                tab = std::move( opened );
                frame();
                frame();
            }
            // 1 フレームと描画の命令
            void paint_frame( const platform::input_state& raw = idle_input )
            {
                frame( raw, delta_time );
                commands.clear();
                doc.paint( commands );
            }

            editor::editor_document* current_tab() override { return tab.get(); }

            test::temp_folder folder{ "bench_tab" };
            std::unique_ptr<editor::editor_document> tab;
            ui::draw_list commands;
        };

        std::string nss_text()
        {
            std::string out;
            for( int i = 0; i < 40; ++i )
            {
                out += std::format( ".rule{} {{ width: {}px; background: #30{:02x}60; padding: 4px 8px; }}\n", i, 100 + i, i * 5 );
            }
            return out;
        }

        // .nss のタブを開き、選んだ規則の最初の値のフィールドにフォーカスを置く
        editor::nss_document& open_nss( single_tab& t )
        {
            const std::filesystem::path file = t.folder / "style" / "bench.nss";
            write_file( file, nss_text() );
            auto opened = std::make_unique<editor::nss_document>( editor::nss_document_desc{ .host = t.host, .panel = "doc.1", .file = file } );
            editor::nss_document& d = *opened;
            t.open( std::move( opened ) );
            d.select( 10 );
            t.paint_frame();
            REQUIRE( d.rule_view() != nullptr );
            return d;
        }

        // 値のフィールドに 1 文字打つ(交互に打つ・消す。まだ決めない)
        void nss_type_char( state& s )
        {
            single_tab t;
            editor::nss_document& d = open_nss( t );
            ui::text_field& field = *d.rule_view()->value_field( 0 );
            t.paint_frame( test::click_at( t.center( field.box() ) ) );
            t.paint_frame();
            REQUIRE( field.focused() );
            s.measure( [ & ] {
                t.paint_frame( s.index() % 2 == 0 ? test::with_text( idle_input, "0" ) : test::with_key( idle_input, platform::key::backspace ) );
                s.count( "laid_out", t.doc.statistics().laid_out );
            } );
        }

        // 値を書き替えて Enter で決めたフレーム(文字を書き換え、一覧と右の列を作り直す)
        void nss_commit( state& s )
        {
            single_tab t;
            editor::nss_document& d = open_nss( t );
            s.measure(
                [ & ] {   // フィールドを押して全部を選び、次の値を打っておく(数えない)
                    ui::text_field& field = *d.rule_view()->value_field( 0 );
                    t.paint_frame( test::click_at( t.center( field.box() ) ) );
                    field.select_all();
                    t.paint_frame( test::with_text( idle_input, s.index() % 2 == 0 ? "64px" : "65px" ) );
                },
                [ & ] {
                    t.paint_frame( test::with_key( idle_input, platform::key::enter ) );
                    s.count( "laid_out", t.doc.statistics().laid_out );
                    s.count( "text_bytes", static_cast<double>( d.text().size() ) );
                } );
            REQUIRE( ( d.text().find( "64px" ) != std::string::npos || d.text().find( "65px" ) != std::string::npos ) );   // 決めた値が文字に入った
        }

        void strings_idle( state& s )
        {
            single_tab t;
            constexpr std::string_view languages[] = { "en", "ja", "ko" };
            for( const std::string_view language : languages )
            {
                std::string table;
                for( int i = 0; i < 500; ++i )
                {
                    table += std::format( "screen{}.item{} = {} のテキスト {}\n", i / 20, i, language, i );
                }
                write_file( t.folder / "strings" / std::format( "{}.ntxt", language ), table );
            }
            editor::strings_drafts drafts;
            t.open( std::make_unique<editor::strings_document>( editor::strings_document_desc{
                .host = t.host, .panel = "doc.1", .folder = t.folder / "strings", .languages = { "en", "ja", "ko" }, .drafts = &drafts } ) );
            s.measure( [ & ] {
                t.paint_frame();
                s.count( "laid_out", t.doc.statistics().laid_out );
            } );
            t.tab.reset();   // drafts より先に
        }

        const registrar registered[] = {
            { "editor/scene_idle", scene_idle },
            { "editor/scene_select", scene_select },
            { "editor/assets_2000_idle", assets_idle },
            { "editor/splitter_drag", splitter_drag },
            { "editor/nss_type_char", nss_type_char },
            { "editor/nss_commit", nss_commit },
            { "editor/strings_idle", strings_idle },
        };
    }
}
