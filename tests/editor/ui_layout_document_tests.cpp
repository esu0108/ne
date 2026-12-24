// UI のファイル(.nui)を開いて見る(engine/src/editor/ui_layout_document.h・ui_preview.h)

#include "editor/editor_theme.h"
#include "editor/nss_document.h"
#include "editor/nss_rule_view.h"
#include "editor/strings_document.h"
#include "editor/strings_drafts.h"
#include "editor/ui_layout_document.h"
#include "ne/app/standard_pipeline.h"
#include "ne/asset/asset_database.h"
#include "ne/editor/editor_texts.h"
#include "ne/render/render_pipeline.h"
#include "ne/editor/selection.h"
#include "ne/core/utf8.h"
#include "support/editor_host_fixture.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    using test::read_text;

    std::string replace_name( std::string text, std::string_view name )
    {
        for( std::size_t at = text.find( "{{name}}" ); at != std::string::npos; at = text.find( "{{name}}", at + name.size() ) )
        {
            text.replace( at, 8, name );
        }
        return text;
    }

    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    constexpr std::string_view nui = R"(<stylesheet src="style/test.nss"/>
<panel id="panel" class="panel">
  <box id="header" class="header"><text class="title">題</text></box>
  <slot id="search" class="search"/>
</panel>
)";
    constexpr std::string_view nss = ".panel { width: 400px; height: 300px; flex-direction: column; }\n"
                                     ".header { height: 60px; }\n"
                                     ".search { height: 40px; }\n";

    // 元ファイルが動いたことを対象に知らせる(document_manager::files_moved() と同じ順)
    void follow( editor::editor_document& document, const std::filesystem::path& root, const editor::asset_moves& moves )
    {
        const std::string before = editor::asset_path::of_file( root, document.file() );
        document.references_moved( root, moves );
        if( const std::string after = editor::asset_path::after( moves, before ); after != before )
        {
            document.file_moved( root / utf8_to_path( after ) );
        }
    }

    struct layout_fixture : editor_host_fixture
    {
        layout_fixture()
            : editor_host_fixture( { .viewport = glm::vec2( 1200.0f, 700.0f ),
                                     .interaction = { .keyboard_navigation = false, .gamepad_navigation = false } } )   // エディタと同じ
        {
            write( file, nui );
            write( folder / "style" / "test.nss", nss );
        }
        ~layout_fixture() override
        {
            document.reset();
            style.reset();
        }

        editor::ui_layout_document& open()
        {
            document = std::make_unique<editor::ui_layout_document>( editor::ui_layout_document_desc{ .host = host, .panel = "doc.1", .file = file, .sources = sources } );
            current = document.get();
            frame();
            frame();
            return *document;
        }

        editor::nss_document& open_style()
        {
            style = std::make_unique<editor::nss_document>( editor::nss_document_desc{ .host = host, .panel = "doc.2", .file = folder / "style" / "test.nss" } );
            current = style.get();
            frame();
            frame();
            return *style;
        }

        editor::editor_document* current_tab() override { return current; }

        // キーを押す(control: Ctrl を押しながら)
        void key( platform::key k, bool control = false )
        {
            platform::input_state s = with_key( at( glm::vec2( -10.0f ) ), k );
            s.text_events.back().control = control;
            frame( s );
            frame();
        }

        bool shows( ui::node n, std::string_view wanted ) const { return shows_text( doc, n, wanted ); }

        // 選んだ要素のつまみを from から units(プレビューの論理ピクセル)だけ引いて離す(cancel なら離す前に Esc)
        void drag_handle( glm::vec2 from, glm::vec2 units, std::optional<platform::key> modifier = std::nullopt, bool cancel = false )
        {
            const glm::vec2 to = from + units * document->preview().host_pixels_per_unit();
            const auto with = [ & ]( platform::input_state s ) {
                if( modifier )
                {
                    s.keys_down.set( static_cast<u8>( *modifier ) );
                }
                return s;
            };
            frame( with( press_at( from ) ) );
            frame( with( held_at( from + ( to - from ) * 0.5f ) ) );
            frame( with( held_at( to ) ) );
            if( cancel )
            {
                frame( with_key( with( held_at( to ) ), platform::key::escape ) );
            }
            frame( with( release_at( to ) ) );
            frame();
        }

        temp_folder temp{ "ui_layout_document" };
        const std::filesystem::path folder = temp.path();
        std::filesystem::path file = folder / "test.nui";
        editor::ui_preview_sources sources;   // open() の前に変えるとプレビューが使う(言語と文字の表など)
        std::unique_ptr<editor::ui_layout_document> document;
        std::unique_ptr<editor::nss_document> style;
        editor::editor_document* current = nullptr;
    };
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 要素の木と、<stylesheet> を当てたプレビュー。木で選ぶとプレビューも、プレビューで押すと木も" )
{
    editor::ui_layout_document& d = open();
    const ui::markup& m = d.preview().markup();
    REQUIRE( m.elements().size() == 4 );   // panel・header・text・slot
    CHECK( d.preview().messages().empty() );
    for( u32 i = 0; i < 4; ++i )
    {
        CHECK( d.tree().row( i ).valid() );
    }
    // .nss が当たっている(プレビューの document の中の大きさ)
    const ui::node panel = d.preview().node_of( 0 );
    REQUIRE( panel.valid() );
    CHECK( d.preview().preview().bounds( panel ).width() == doctest::Approx( 400.0f ) );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).height() == doctest::Approx( 60.0f ) );

    // 木で選ぶ
    frame( click_at( center( d.tree().row( 3 ) ) ) );
    CHECK( d.selected() == 3u );
    CHECK( doc.has_class( d.tree().row( 3 ), "ul-selected" ) );

    // プレビューで押す: header の真ん中(プレビューの点 → エディタの点)
    const ui::rect header = d.preview().preview().bounds( d.preview().node_of( 1 ) );
    const glm::vec2 at_header = d.preview().to_host().apply( ( header.min + header.max ) * 0.5f + glm::vec2( 150.0f, 0.0f ) );
    frame( click_at( at_header ) );
    CHECK( d.selected() == 1u );
    CHECK( doc.has_class( d.tree().row( 1 ), "ul-selected" ) );
    CHECK_FALSE( doc.has_class( d.tree().row( 3 ), "ul-selected" ) );
    CHECK( d.status().find( "4" ) != std::string::npos );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 解像度・倍率・言語はメニューで選ぶ。外で書き換えたら読み直し、書き間違いを出す" )
{
    editor::ui_layout_document& d = open();
    frame( click_at( center( d.resolution_button() ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 3 ) );   // 1280 × 720
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    CHECK( d.preview().settings().resolution == glm::uvec2( 1280, 720 ) );
    CHECK( shows( d.resolution_button(), "1280 × 720" ) );

    // 選んだ要素は同じ番号なら残す
    frame( click_at( center( d.tree().row( 2 ) ) ) );
    REQUIRE( d.selected() == 2u );
    write( folder / "style" / "test.nss", ".panel { width: 500px; }\n.header { colr: red; }\n" );
    std::filesystem::last_write_time( folder / "style" / "test.nss", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );   // 0.5 秒ごとに見る
    frame();
    CHECK( d.preview().preview().bounds( d.preview().node_of( 0 ) ).width() == doctest::Approx( 500.0f ) );
    REQUIRE( d.preview().messages().size() == 1 );   // 知らない項目 colr
    CHECK( d.selected() == 2u );
    CHECK( doc.has_class( d.tree().row( 2 ), "ul-selected" ) );
}

TEST_CASE( "ui_layout_document: スタイルシートに知らない項目や書き間違いが無い" )
{
    for( const std::string_view text : { editor::ui_layout_document::style_text(), editor::nui_tree_view::style_text(), editor::nui_inspector::style_text(), editor::nss_rule_view::style_text(),
                                           editor::nss_document::style_text() } )
    {
        ui::style_sheet sheet;
        const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( text ), sheet, "test.nss" );
        CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
        CHECK( parsed.messages.empty() );
    }
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: インスペクタで合う規則の値を直すと、.nss の変えた所だけ書き換えてすぐ効く。元に戻せ、保存で書く" )
{
    editor::ui_layout_document& d = open();
    CHECK( d.inspector().rule_view_count() == 0 );
    frame( click_at( center( d.tree().row( 1 ) ) ) );   // header
    frame();
    REQUIRE( d.inspector().rule_view_count() == 1 );
    CHECK( d.inspector().shown_rule( 0 ).selector == ".header" );
    CHECK( std::string( doc.text( d.inspector().computed_text() ) ).starts_with( "400 × 60 px" ) );

    // 値を直す
    REQUIRE( d.inspector().rule_view( 0 ).value_field( 0 ) != nullptr );
    type( *d.inspector().rule_view( 0 ).value_field( 0 ), "80px" );
    frame();
    CHECK( d.modified() );
    CHECK( d.preview().sheets()[ 0 ].text == ".panel { width: 400px; height: 300px; flex-direction: column; }\n"
                                              ".header { height: 80px; }\n"
                                              ".search { height: 40px; }\n" );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).height() == doctest::Approx( 80.0f ) );
    CHECK( read_text( folder / "style" / "test.nss" ) == nss );   // まだ書いていない

    // 宣言を足す
    REQUIRE( d.inspector().rule_view_count() == 1 );
    type( d.inspector().rule_view( 0 ).new_name(), "width", false );
    type( d.inspector().rule_view( 0 ).new_value(), "200px" );
    frame();
    CHECK( d.preview().sheets()[ 0 ].text.find( ".header { height: 80px; width: 200px; }\n" ) != std::string::npos );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).width() == doctest::Approx( 200.0f ) );

    // 元に戻す
    REQUIRE( d.history().can_undo() );
    d.history().undo();
    frame();
    CHECK( d.preview().sheets()[ 0 ].text.find( ".header { height: 80px; }\n" ) != std::string::npos );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).width() == doctest::Approx( 400.0f ) );

    // 消す
    REQUIRE( d.inspector().rule_view_count() == 1 );
    frame( click_at( center( d.inspector().rule_view( 0 ).remove_button( 0 ) ) ) );
    frame();
    CHECK( d.preview().sheets()[ 0 ].text.find( ".header { }\n" ) != std::string::npos );

    // 保存
    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( folder / "style" / "test.nss" ) == d.preview().sheets()[ 0 ].text );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );   // 自分で書いたものは読み直さない
    CHECK_FALSE( d.modified() );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: インスペクタは強い規則を先に、上書きされた宣言にマーク" )
{
    write( folder / "style" / "test.nss", std::string( nss ) + ".panel .header { height: 70px; }\n" );
    editor::ui_layout_document& d = open();
    d.select( 1 );
    frame();
    REQUIRE( d.inspector().rule_view_count() == 2 );
    CHECK( d.inspector().shown_rule( 0 ).selector == ".panel .header" );
    CHECK( d.inspector().shown_rule( 1 ).selector == ".header" );
    CHECK( doc.has_class( d.inspector().rule_view( 1 ).row( 0 ), "nr-overridden" ) );
    CHECK_FALSE( doc.has_class( d.inspector().rule_view( 0 ).row( 0 ), "nr-overridden" ) );
}

TEST_CASE_FIXTURE( layout_fixture, "nss_document: 規則の一覧で選び、セレクター・値を直し、規則を足す・消す。元に戻せ、保存で書く" )
{
    editor::nss_document& d = open_style();
    REQUIRE( d.source().rules.size() == 3 );
    CHECK( d.selected() == 0u );
    CHECK( d.messages().empty() );
    REQUIRE( d.rule_view() != nullptr );

    frame( click_at( center( d.rule_row( 1 ) ) ) );
    frame();
    CHECK( d.selected() == 1u );
    CHECK( doc.has_class( d.rule_row( 1 ), "nd-selected" ) );

    // 値
    type( *d.rule_view()->value_field( 0 ), "64px" );
    frame();
    CHECK( d.text().find( ".header { height: 64px; }\n" ) != std::string::npos );
    CHECK( d.modified() );

    // セレクター
    REQUIRE( d.selector_field() != nullptr );
    type( *d.selector_field(), ".top" );
    frame();
    CHECK( d.text().find( ".top { height: 64px; }\n" ) != std::string::npos );

    // 規則を足す
    type( d.new_rule(), ".footer" );
    frame();
    REQUIRE( d.source().rules.size() == 4 );
    CHECK( d.selected() == 3u );
    CHECK( d.text().ends_with( ".footer { }\n" ) );

    // 消す
    frame( click_at( center( d.remove_rule_button( 0 ) ) ) );
    frame();
    REQUIRE( d.source().rules.size() == 3 );
    CHECK( d.source().rules[ 0 ].selector == ".top" );

    // 元に戻す(消したのを戻す)
    d.history().undo();
    frame();
    CHECK( d.source().rules.size() == 4 );

    // 読めない宣言
    type( d.new_rule(), ".bad" );
    frame();
    type( d.rule_view()->new_name(), "colr", false );
    type( d.rule_view()->new_value(), "red" );
    frame();
    frame( at( glm::vec2( -10.0f ) ), 0.5f );   // 規則の中の変更の知らせは、変えるのが止まってから全体を読んで作る
    CHECK( d.messages().size() == 1 );
    CHECK( doc.has_class( d.rule_view()->row( 0 ), "nr-invalid" ) );

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( folder / "style" / "test.nss" ) == d.text() );

    // 外で書き換えたら読み直す
    write( folder / "style" / "test.nss", ".a { }\n" );
    std::filesystem::last_write_time( folder / "style" / "test.nss", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK( d.source().rules.size() == 1 );
    CHECK_FALSE( d.history().can_undo() );
}

TEST_CASE_FIXTURE( layout_fixture, "新しいプロジェクトの雛形: assets/ui/main.nui と main.nss は書き間違いが無く開ける。pipelines/game.nrp は標準のパイプラインと同じ" )
{
    const std::filesystem::path assets = std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tools/project/templates/game/assets";
    write( folder / "ui" / "main.nui", replace_name( read_text( assets / "ui" / "main.nui" ), "hello" ) );
    write( folder / "ui" / "main.nss", replace_name( read_text( assets / "ui" / "main.nss" ), "hello" ) );
    file = folder / "ui" / "main.nui";
    editor::ui_layout_document& d = open();
    CHECK_MESSAGE( d.preview().messages().empty(), ( d.preview().messages().empty() ? std::string() : d.preview().messages().front() ) );
    REQUIRE( d.preview().markup().stylesheets().size() == 1 );
    const ui::node title = d.preview().node_of( 1 );
    REQUIRE( title.valid() );
    CHECK( std::string( d.preview().preview().text( title ) ) == "hello" );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 0 ) ).width() == doctest::Approx( 320.0f ) );   // main.nss が当たっている

    const auto nrp = render::render_pipeline_desc::parse( read_text( assets / "pipelines" / "game.nrp" ) );
    REQUIRE( nrp );
    const auto standard = render::render_pipeline_desc::parse( app::standard_pipeline );
    REQUIRE( standard );
    CHECK( nrp.value().to_text() == standard.value().to_text() );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: インスペクタで id・class・文字を直すと .nui の変えた所だけ書き換える。元に戻せ、保存で .nui を書く" )
{
    editor::ui_layout_document& d = open();
    d.select( 1 );   // header
    frame();
    REQUIRE( d.inspector().field( "id" ) != nullptr );
    CHECK( d.inspector().field( "id" )->text() == "header" );
    CHECK( d.inspector().field( "text" ) == nullptr );   // box の文字は子の要素
    type( *d.inspector().field( "id" ), "top" );
    frame();
    CHECK( d.preview().markup_text().find( "<box id=\"top\" class=\"header\">" ) != std::string::npos );
    CHECK( d.selected() == 1u );
    CHECK( shows( d.tree().row( 1 ), "#top" ) );
    CHECK( d.modified() );
    REQUIRE( d.inspector().field( "tooltip" ) != nullptr );
    CHECK( d.inspector().field( "tooltip" )->text().empty() );
    type( *d.inspector().field( "tooltip" ), "見出しの説明" );
    frame();
    CHECK( d.preview().markup_text().find( "<box id=\"top\" class=\"header\" tooltip=\"見出しの説明\">" ) != std::string::npos );

    d.select( 2 );   // text
    frame();
    REQUIRE( d.inspector().field( "text" ) != nullptr );
    type( *d.inspector().field( "text" ), "見出し" );
    frame();
    CHECK( d.preview().markup_text().find( "<text class=\"title\">見出し</text>" ) != std::string::npos );

    d.history().undo();
    frame();
    CHECK( d.preview().markup_text().find( "<text class=\"title\">題</text>" ) != std::string::npos );
    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( file ) == d.preview().markup_text() );
    CHECK( read_text( file ).find( "id=\"top\"" ) != std::string::npos );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 右クリックで子を足す・複製・消す、ドラッグで並べ替える。書き間違いのある .nui は直せない" )
{
    editor::ui_layout_document& d = open();
    // 右クリックのメニュー: 子を足す(text)
    frame( right_click_at( center( d.tree().row( 0 ) ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 1 ) );
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    frame();
    REQUIRE( d.preview().markup().elements().size() == 5 );
    CHECK( d.preview().markup().elements()[ 4 ].tag == "text" );
    CHECK( d.selected() == 4u );
    CHECK( d.preview().markup_text().find( "  <slot id=\"search\" class=\"search\"/>\n  <text>" ) != std::string::npos );

    d.duplicate( 1 );
    frame();
    REQUIRE( d.preview().markup().elements().size() == 7 );
    CHECK( d.selected() == 3u );   // コピー(header の子孫の後)
    CHECK( d.preview().markup().elements()[ 3 ].id.empty() );
    CHECK( d.preview().messages().empty() );

    d.remove( 3 );
    frame();
    CHECK( d.preview().markup().elements().size() == 5 );
    CHECK( d.selected() == 0u );   // 親

    // ドラッグ: slot(3)を header(1)の上 1/4 へ → header の前
    const ui::rect from = doc.bounds( d.tree().row( 3 ) );
    const ui::rect to = doc.bounds( d.tree().row( 1 ) );
    const glm::vec2 start = ( from.min + from.max ) * 0.5f;
    const glm::vec2 end( ( to.min.x + to.max.x ) * 0.5f, to.min.y + to.height() * 0.1f );
    frame( press_at( start ) );
    frame( held_at( start + glm::vec2( 0.0f, -10.0f ) ) );
    frame( held_at( end ) );
    CHECK( doc.has_class( d.tree().row( 1 ), "ul-drop-before" ) );
    frame( release_at( end ) );
    frame();
    const ui::markup& m = d.preview().markup();
    REQUIRE( m.elements().size() == 5 );
    CHECK( m.elements()[ 1 ].tag == "slot" );
    CHECK( d.selected() == 1u );
    CHECK( m.elements()[ 0 ].children.size() == 3 );

    // 元に戻すは 1 つずつ
    d.history().undo();
    frame();
    CHECK( d.preview().markup().elements()[ 1 ].id == "header" );

    // 書き間違い: 直せない
    write( file, "<panel><box></panel>" );
    d.revert();
    frame();
    CHECK_FALSE( d.preview().editable() );
    const std::string before = d.preview().markup_text();
    d.add_child( 0, "box" );
    CHECK( d.preview().markup_text() == before );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 状態のメニューで選んだ要素に :hover などを付けて見る。合う規則も変わる" )
{
    write( folder / "style" / "test.nss", std::string( nss ) + ".header:hover { height: 90px; }\n" );
    editor::ui_layout_document& d = open();
    d.select( 1 );
    frame();
    REQUIRE( d.inspector().rule_view_count() == 1 );
    frame( click_at( center( d.state_button() ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 1 ) );   // :hover
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    frame();
    frame();
    CHECK( d.preview().forced_state() == ui::state_bit::hover );
    CHECK( ( d.preview().preview().state( d.preview().node_of( 1 ) ) & ui::state_bit::hover ) != 0 );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).height() == doctest::Approx( 90.0f ) );
    CHECK( d.inspector().rule_view_count() == 2 );
    CHECK( shows( d.state_button(), ":hover" ) );
    CHECK( doc.has_class( d.state_button(), "ul-on" ) );

    d.select( 2 );   // ほかの要素へ: 前の要素から外す
    frame();
    CHECK( ( d.preview().preview().state( d.preview().node_of( 1 ) ) & ui::state_bit::hover ) == 0 );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 元ファイルが動くと付いていく。<stylesheet src>・書き換えたシート・元に戻すの状態も新しい名前に" )
{
    editor::ui_layout_document& d = open();
    CHECK( d.can_move_file() );
    frame( click_at( center( d.tree().row( 1 ) ) ) );   // header
    frame();
    REQUIRE( d.inspector().rule_view_count() == 1 );
    REQUIRE( d.inspector().rule_view( 0 ).value_field( 0 ) != nullptr );
    type( *d.inspector().rule_view( 0 ).value_field( 0 ), "80px" );
    frame();
    REQUIRE( d.modified() );

    // .nss を動かす(アセットのパネルと同じ: ファイルを動かし、開いている対象に知らせる)
    auto moved = editor::relocate_asset_file( folder, "style/test.nss", "themes/test.nss" );
    REQUIRE( moved );
    CHECK( read_text( file ).starts_with( "<stylesheet src=\"themes/test.nss\"/>" ) );   // ファイルは asset_files が直した
    follow( d, folder, moved.value().moves );
    frame();
    CHECK( d.preview().markup_text().starts_with( "<stylesheet src=\"themes/test.nss\"/>" ) );
    REQUIRE( d.preview().sheets().size() == 1 );
    CHECK( d.preview().sheets()[ 0 ].path == ( folder / "themes" / "test.nss" ).lexically_normal() );
    CHECK( d.preview().sheets()[ 0 ].text.find( ".header { height: 80px; }" ) != std::string::npos );   // 書き換えは残る
    CHECK( d.modified() );
    CHECK( d.preview().preview().bounds( d.preview().node_of( 1 ) ).height() == doctest::Approx( 80.0f ) );

    // 元に戻しても古い名前には戻らない
    d.history().undo();
    frame();
    CHECK( d.preview().markup_text().starts_with( "<stylesheet src=\"themes/test.nss\"/>" ) );
    CHECK( d.preview().sheets()[ 0 ].text.find( ".header { height: 60px; }" ) != std::string::npos );
    CHECK_FALSE( d.modified() );

    // .nui を動かす: ファイルと題が替わり、src は新しい置き場からの相対に
    auto again = editor::relocate_asset_file( folder, "test.nui", "screens/test.nui" );
    REQUIRE( again );
    follow( d, folder, again.value().moves );
    frame();
    CHECK( d.file() == folder / "screens" / "test.nui" );
    CHECK( d.title() == "test.nui" );
    CHECK( d.preview().markup_text().starts_with( "<stylesheet src=\"../themes/test.nss\"/>" ) );
    CHECK_FALSE( d.modified() );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );   // 外の変化として読み直さない(読み直しても同じ)
    CHECK( d.preview().sheets()[ 0 ].path == ( folder / "themes" / "test.nss" ).lexically_normal() );   // 正規化して持つ
    CHECK( d.preview().messages().empty() );
}

TEST_CASE_FIXTURE( layout_fixture, "nss_document: 元ファイルが動くと付いていき、保存は新しい場所に書く" )
{
    editor::nss_document& d = open_style();
    auto moved = editor::relocate_asset_file( folder, "style/test.nss", "themes/a.nss" );
    REQUIRE( moved );
    follow( d, folder, moved.value().moves );
    CHECK( d.file() == folder / "themes" / "a.nss" );
    CHECK( d.title() == "a.nss" );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK_FALSE( d.modified() );
}

TEST_CASE( "nss_rule_view: 数の増減(最初の数・単位・止める所)、色の HSV と書き方、項目の名前の候補" )
{
    const editor::scrub_rule px = editor::scrub_rule_of( "height", ui::style_value_kind::length );
    CHECK( editor::scrub_value( "12px", 5.0f, px ) == "17px" );
    CHECK( editor::scrub_value( "10px 20px", -15.0f, px ) == "0px 20px" );   // 最初の数だけ。0 で止める
    CHECK( editor::scrub_value( "auto", 4.0f, px ) == "4px" );                // 数が無ければ 0 から
    CHECK( editor::scrub_value( "50%", 2.4f, px ) == "52%" );                 // 単位はそのまま
    CHECK( editor::scrub_value( "4px", -10.0f, editor::scrub_rule_of( "margin-left", ui::style_value_kind::length ) ) == "-6px" );   // 負にもなる
    CHECK( editor::scrub_value( "translate(10px, 2px)", 3.0f, px ) == "translate(13px, 2px)" );
    const editor::scrub_rule opacity = editor::scrub_rule_of( "opacity", ui::style_value_kind::number );
    CHECK( editor::scrub_value( "0.5", 30.0f, opacity ) == "0.8" );
    CHECK( editor::scrub_value( "0.5", 300.0f, opacity ) == "1" );            // 1 で止める
    CHECK( editor::scrub_value( "400", 7.0f, editor::scrub_rule_of( "font-weight", ui::style_value_kind::number ) ) == "470" );
    CHECK( editor::scrub_value( "$space-2", 3.0f, px ) == "3px" );            // 変数の名前の中の数は数にしない

    // 色の計算は色のウィジェットと同じもの(sRGB の 8bit と線形を行き来しても同じ値)
    CHECK( editor::to_ui_color( editor::from_ui_color( ui::color::rgba( 0xff800080 ) ) ) == ui::color::rgba( 0xff800080 ) );
    CHECK( editor::to_ui_color( editor::from_ui_color( ui::color::rgb( 0x4c8dff ) ) ) == ui::color::rgb( 0x4c8dff ) );
    CHECK( editor::format_color( ui::color::rgb( 0x4c8dff ) ) == "#4c8dff" );
    CHECK( editor::format_color( ui::color::rgba( 0xff800080 ) ) == "#ff800080" );

    const std::vector<std::string_view> align = editor::property_suggestions( "ALI", 10 );
    REQUIRE( align.size() >= 3 );
    CHECK( align[ 0 ].starts_with( "align-" ) );   // 前から合うものが先
    CHECK( std::ranges::find( align, "text-align" ) != align.end() );
    CHECK( editor::property_suggestions( "width", 10 ) == std::vector<std::string_view>{ "min-width", "max-width", "border-image-width", "border-width", "border-top-width",
                                                                                         "border-right-width", "border-bottom-width", "border-left-width" } );   // そのものは入れない
    CHECK( editor::property_suggestions( "", 10 ).empty() );
}

TEST_CASE( "ui::style_properties: 項目はどれも読め、決まった言葉の項目の言葉はどれも読める" )
{
    REQUIRE( ui::style_properties().size() > 50 );
    for( const ui::style_property_info& p : ui::style_properties() )
    {
        CAPTURE( p.name );
        ui::style_patch patch;
        const std::vector<std::string> errors = ui::parse_style_declarations( std::string( p.name ) + ": ?", patch );
        CHECK( ( errors.empty() || errors[ 0 ].find( "知らない項目" ) == std::string::npos ) );   // 知っている項目(font-family は何でも読める)
        if( p.kind == ui::style_value_kind::keyword )
        {
            REQUIRE_FALSE( p.keywords.empty() );
            for( const std::string_view k : p.keywords )
            {
                CAPTURE( k );
                CHECK( ui::parse_style_declarations( std::string( p.name ) + ": " + std::string( k ), patch ).empty() );
            }
        }
    }
    REQUIRE( ui::find_style_property( "opacity" ) != nullptr );
    CHECK( ui::find_style_property( "opacity" )->kind == ui::style_value_kind::number );
    CHECK( ui::find_style_property( "color" )->kind == ui::style_value_kind::color );
    CHECK( ui::find_style_property( "padding-left" )->kind == ui::style_value_kind::length );
    CHECK( ui::find_style_property( "nope" ) == nullptr );
}

TEST_CASE_FIXTURE( layout_fixture, "nss_rule_view: 名前をドラッグして数を増減(元に戻すは 1 つ)、▾ で決まった言葉を選ぶ、名前の候補、色見本からピッカーで色を選ぶ。ピッカーは ×・外を押す・Esc・色見本で閉じる" )
{
    editor::nss_document& d = open_style();
    frame( click_at( center( d.rule_row( 1 ) ) ) );   // .header { height: 60px; }
    frame();
    REQUIRE( d.rule_view() != nullptr );

    // 名前をドラッグ: 右へ 30 で +30px(10 で 70px、30 で 90px)。途中は live(作り直さない)、離して決める
    const glm::vec2 from = center( d.rule_view()->name_label( 0 ) );
    frame( press_at( from ) );
    frame( held_at( from + glm::vec2( 10.0f, 0.0f ) ) );
    CHECK( d.text().find( ".header { height: 70px; }" ) != std::string::npos );
    CHECK( d.interacting() );
    frame( held_at( from + glm::vec2( 30.0f, 0.0f ) ) );
    CHECK( d.text().find( ".header { height: 90px; }" ) != std::string::npos );
    frame( release_at( from + glm::vec2( 30.0f, 0.0f ) ) );
    frame();
    CHECK_FALSE( d.interacting() );
    REQUIRE( d.rule_view()->value_field( 0 ) != nullptr );
    CHECK( d.rule_view()->value_field( 0 )->text() == "90px" );
    d.history().undo();   // 1 回で元に
    frame();
    CHECK( d.text().find( ".header { height: 60px; }" ) != std::string::npos );

    // ▾: flex-direction の選択肢から row
    frame( click_at( center( d.rule_row( 0 ) ) ) );
    frame();
    REQUIRE( d.rule_view()->choices_button( 2 ).valid() );   // .panel の 3 つ目 flex-direction
    CHECK_FALSE( d.rule_view()->choices_button( 0 ).valid() );   // width は言葉の項目ではない
    frame( click_at( center( d.rule_view()->choices_button( 2 ) ) ) );
    frame();
    const auto values = d.rule_view()->choice_values();
    const auto row = std::ranges::find( values, "row" );
    REQUIRE( row != values.end() );
    frame( click_at( center( d.rule_view()->choice_chips()[ static_cast<std::size_t>( row - values.begin() ) ] ) ) );
    frame();
    CHECK( d.text().find( "flex-direction: row;" ) != std::string::npos );
    CHECK( d.rule_view()->choice_chips().empty() );   // 選んだら閉じる

    // 名前の候補: "backg" → background-color を押すと名前に入り、値を打って足す
    type( d.rule_view()->new_name(), "backg", false );
    frame();
    const auto names = d.rule_view()->choice_values();
    const auto bg = std::ranges::find( names, "background-color" );
    REQUIRE( bg != names.end() );
    frame( click_at( center( d.rule_view()->choice_chips()[ static_cast<std::size_t>( bg - names.begin() ) ] ) ) );
    frame();
    CHECK( d.rule_view()->new_name().text() == "background-color" );
    type( d.rule_view()->new_value(), "#ff0000" );
    frame();
    CHECK( d.text().find( "background-color: #ff0000;" ) != std::string::npos );

    // 色見本 → 色を選ぶポップアップ(エディタの色のフィールドと同じウィジェット)。四角の真ん中(彩度・明るさ 0.5)で #804040。ドラッグの間は live
    REQUIRE( d.rule_view()->swatch( 3 ).valid() );
    frame( click_at( center( d.rule_view()->swatch( 3 ) ) ) );
    frame();
    REQUIRE( d.rule_view()->picker_open() );
    editor::color_picker* picker = &d.rule_view()->picker();
    const ui::node panel_before = picker->panel();
    const glm::vec2 middle = center( picker->doc(), picker->plane() );
    frame( press_at( middle ) );
    CHECK( d.rule_view()->dragging() );
    frame( held_at( middle ) );
    frame( release_at( middle ) );
    frame();
    CHECK( d.text().find( "background-color: #804040;" ) != std::string::npos );
    REQUIRE( d.rule_view()->picker_open() );   // 決めた後も開いたまま(規則のフィールドを作り直しても色見本を追う)
    CHECK( d.rule_view()->picker().panel() == panel_before );   // 閉じて開き直していない
    CHECK( doc.has_class( d.rule_view()->swatch( 3 ), "nr-swatch-open" ) );   // 開いている色見本にマーク

    // 16 進を打つ
    picker = &d.rule_view()->picker();
    ui::text_field& hex = *picker->hex_field();
    frame( click_at( center( picker->doc(), hex.box() ) ) );
    hex.select_all();
    frame( with_text( at( glm::vec2( -10.0f ) ), "#00ff00" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    frame();
    CHECK( d.text().find( "background-color: #00ff00;" ) != std::string::npos );

    const auto reopen = [ & ] {
        frame( click_at( center( d.rule_view()->swatch( 3 ) ) ) );
        frame();
        REQUIRE( d.rule_view()->picker_open() );
    };
    // 閉じ方: Esc
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    frame();
    if( d.rule_view()->picker_open() )   // 16 進のフィールドにいたら 1 回目の Esc はフィールドから出る
    {
        frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
        frame();
    }
    CHECK_FALSE( d.rule_view()->picker_open() );
    CHECK_FALSE( doc.has_class( d.rule_view()->swatch( 3 ), "nr-swatch-open" ) );
    // 外を押す: 閉じて、押した値のフィールドにもフォーカスが行く
    reopen();
    frame( click_at( center( d.rule_view()->value_field( 0 )->box() ) ) );
    frame();
    CHECK_FALSE( d.rule_view()->picker_open() );
    CHECK( d.rule_view()->value_field( 0 )->focused() );
    // 色見本をもう一度押す: 閉じる(離したクリックで開き直さない)
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );   // 入力フィールドから出る
    reopen();
    frame( click_at( center( d.rule_view()->swatch( 3 ) ) ) );
    frame();
    CHECK_FALSE( d.rule_view()->picker_open() );
    // 中(色相の帯)を押しても閉じない
    reopen();
    frame( click_at( center( d.rule_view()->picker().doc(), d.rule_view()->picker().hue_bar() ) ) );
    frame();
    CHECK( d.rule_view()->picker_open() );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: ウィジェットの帯をドラッグして木・プレビューに落とすとそこに足す。押すと選んだ要素の子(子を持てなければ後ろ、無ければ一番外の最後)" )
{
    editor::ui_layout_document& d = open();
    for( const editor::nui_part& part : editor::nui_parts )
    {
        CHECK( d.tree().part( part.name ).valid() );
    }
    const auto drag_part = [ & ]( std::string_view part, glm::vec2 end, std::string_view marked_class = {}, ui::node marked = {} ) {
        const glm::vec2 start = center( d.tree().part( part ) );
        frame( press_at( start ) );
        frame( held_at( start + glm::vec2( 0.0f, 10.0f ) ) );
        frame( held_at( end ) );
        if( marked.valid() )
        {
            CHECK( doc.has_class( marked, std::string( marked_class ) ) );
        }
        frame( release_at( end ) );
        frame();
    };

    // 木: slot(3)の行の下半分 → slot の後ろ
    const ui::rect slot_row = doc.bounds( d.tree().row( 3 ) );
    drag_part( "button", glm::vec2( center( d.tree().row( 3 ) ).x, slot_row.max.y - 2.0f ), "ul-drop-after", d.tree().row( 3 ) );
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.elements().size() == 6 );   // button とその text
        CHECK( m.elements()[ 4 ].classes == "button" );
        CHECK( m.elements()[ 5 ].text == texts( "ui_layout.new_button" ) );
        CHECK( m.elements()[ 0 ].children.size() == 3 );
        CHECK( d.selected() == 4u );
    }

    // プレビュー: header の上 → header の子の最後
    const ui::rect header = d.preview().preview().bounds( d.preview().node_of( 1 ) );
    drag_part( "image", d.preview().to_host().apply( ( header.min + header.max ) * 0.5f + glm::vec2( 150.0f, 0.0f ) ), "ul-drop-inside", d.tree().row( 1 ) );
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.elements().size() == 7 );
        CHECK( m.elements()[ 3 ].kind == ui::markup_kind::image );
        CHECK( m.elements()[ 1 ].children.size() == 2 );
        CHECK( d.selected() == 3u );
    }

    // 押す: 選んだ image(子を持てない)→ 後ろ
    frame( click_at( center( d.tree().part( "row" ) ) ) );
    frame();
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.elements().size() == 8 );
        CHECK( m.elements()[ 4 ].style.has( ui::style_property::direction ) );
        CHECK( m.elements()[ 1 ].children.size() == 3 );
        CHECK( d.selected() == 4u );
    }
    // 押す: 選んだ row(子を持てる)→ 子
    frame( click_at( center( d.tree().part( "text" ) ) ) );
    frame();
    CHECK( d.preview().markup().elements()[ 4 ].children.size() == 1 );
    CHECK( d.selected() == 5u );
    // 選んでいない → 一番外の最後
    d.select( std::nullopt );
    frame( click_at( center( d.tree().part( "panel" ) ) ) );
    frame();
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.roots().size() == 2 );
        CHECK( d.selected() == m.roots()[ 1 ] );
        CHECK( m.elements()[ m.roots()[ 1 ] ].classes == "panel" );
    }
    CHECK( d.preview().messages().empty() );

    // 元に戻すは 1 つずつ
    d.history().undo();
    frame();
    CHECK( d.preview().markup().roots().size() == 1 );

    // 書き間違いのある .nui: 帯は使えない
    write( file, "<panel><box></panel>" );
    d.revert();
    frame();
    CHECK( doc.has_class( d.tree().palette(), "ul-disabled" ) );
    const std::string before = d.preview().markup_text();
    frame( click_at( center( d.tree().part( "box" ) ) ) );
    frame();
    CHECK( d.preview().markup_text() == before );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: アセットのパネルからテクスチャを落とすと、<image> の上なら src を替え、ほかなら <image src> を足す。テクスチャでなければ何もしない" )
{
    editor::ui_layout_document& d = open();
    const asset::asset_entry coin{ .id = guid{ 0, 10 }, .type = "texture", .source = "textures/coin.png" };
    const asset::asset_entry gem{ .id = guid{ 0, 11 }, .type = "texture", .source = "textures/gem & 1.png" };
    const asset::asset_entry mesh{ .id = guid{ 0, 12 }, .type = "mesh", .source = "models/box.gltf" };
    const auto drop = [ & ]( const asset::asset_entry& entry, glm::vec2 point ) {
        dragging = &entry;
        frame( held_at( point ) );
        frame( release_at( point ) );
        dragging = nullptr;
        frame();
    };

    // 持って header の行の真ん中にいる間はマーク、外へ出ると消える
    dragging = &coin;
    frame( held_at( center( d.tree().row( 1 ) ) ) );
    CHECK( doc.has_class( d.tree().row( 1 ), "ul-drop-inside" ) );
    frame( held_at( glm::vec2( -10.0f ) ) );
    CHECK_FALSE( doc.has_class( d.tree().row( 1 ), "ul-drop-inside" ) );
    dragging = nullptr;

    drop( coin, center( d.tree().row( 1 ) ) );
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.elements().size() == 5 );
        CHECK( m.elements()[ 3 ].kind == ui::markup_kind::image );
        CHECK( m.elements()[ 3 ].source == "textures/coin.png" );
        CHECK( m.elements()[ 1 ].children.size() == 2 );
        CHECK( d.selected() == 3u );
    }

    // その <image> の行に別のテクスチャ: src を替える(マークは真ん中)
    dragging = &gem;
    frame( held_at( center( d.tree().row( 3 ) ) ) );
    CHECK( doc.has_class( d.tree().row( 3 ), "ul-drop-inside" ) );
    dragging = nullptr;
    drop( gem, center( d.tree().row( 3 ) ) );
    CHECK( d.preview().markup().elements().size() == 5 );
    CHECK( d.preview().markup().elements()[ 3 ].source == "textures/gem & 1.png" );
    CHECK( d.preview().markup_text().find( "src=\"textures/gem &amp; 1.png\"" ) != std::string::npos );
    CHECK( d.preview().messages().empty() );

    // テクスチャでないもの: 何もしない
    const std::string before = d.preview().markup_text();
    drop( mesh, center( d.tree().row( 0 ) ) );
    CHECK( d.preview().markup_text() == before );

    d.history().undo();
    frame();
    CHECK( d.preview().markup().elements()[ 3 ].source == "textures/coin.png" );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 木のキー。↑↓←→ で選び、Delete・Ctrl+D・Ctrl+C / X / V・F2。左の列かプレビューを最後に押したときだけ" )
{
    editor::ui_layout_document& d = open();
    frame( click_at( center( d.tree().row( 1 ) ) ) );
    REQUIRE( d.selected() == 1u );
    CHECK( d.tree().active() );
    key( platform::key::down );
    CHECK( d.selected() == 2u );
    key( platform::key::up );
    CHECK( d.selected() == 1u );
    key( platform::key::right );
    CHECK( d.selected() == 2u );
    key( platform::key::left );
    CHECK( d.selected() == 1u );

    // コピーして header に貼る: 子の最後。header の id はもう有るので消す
    key( platform::key::c, true );
    CHECK( clipboard.value == "<box id=\"header\" class=\"header\"><text class=\"title\">題</text></box>" );
    key( platform::key::v, true );
    {
        const ui::markup& m = d.preview().markup();
        REQUIRE( m.elements().size() == 6 );
        CHECK( m.elements()[ 3 ].id.empty() );
        CHECK( m.elements()[ 3 ].classes == "header" );
        CHECK( m.elements()[ 1 ].children.size() == 2 );
        CHECK( d.selected() == 3u );
        CHECK( d.preview().messages().empty() );
    }
    key( platform::key::d, true );
    CHECK( d.preview().markup().elements().size() == 8 );
    CHECK( d.selected() == 5u );
    key( platform::key::delete_key );
    CHECK( d.preview().markup().elements().size() == 6 );
    CHECK( d.selected() == 1u );   // 親

    // 切り取って貼る: id はもう無いので残す
    REQUIRE( d.preview().markup().elements().size() == 6 );
    frame( click_at( center( d.tree().row( 5 ) ) ) );
    REQUIRE( d.preview().markup().elements()[ 5 ].id == "search" );
    key( platform::key::x, true );
    CHECK( d.preview().markup().elements().size() == 5 );
    CHECK( d.selected() == 0u );
    key( platform::key::v, true );
    CHECK( d.preview().markup().elements().size() == 6 );
    CHECK( d.preview().markup().elements()[ 5 ].id == "search" );

    // 要素 1 つでないものは貼らない
    const std::string before = d.preview().markup_text();
    for( const std::string_view clip : { "hello", "<box/><box/>", "<stylesheet src=\"a.nss\"/>", "<template name=\"t\"><box/></template>" } )
    {
        clipboard.value = std::string( clip );
        key( platform::key::v, true );
        CHECK( d.preview().markup_text() == before );
    }

    // F2: id のフィールドへ
    key( platform::key::f2 );
    REQUIRE( d.inspector().field( "id" ) != nullptr );
    CHECK( d.inspector().field( "id" )->focused() );
    // 打っている間はキーを木に渡さない(Delete はフィールドの文字を消す)
    key( platform::key::delete_key );
    CHECK( d.preview().markup_text() == before );
    CHECK( d.inspector().field( "id" )->text().empty() );
    key( platform::key::escape );

    // ほか(インスペクタ)を押した後は効かない
    frame( click_at( glm::vec2( 1150.0f, 650.0f ) ) );   // フィールドを決めて作り直すフレームでも数える
    CHECK_FALSE( d.tree().active() );
    const std::string after = d.preview().markup_text();
    key( platform::key::delete_key );
    CHECK( d.preview().markup_text() == after );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: テンプレートも木に出し、選ぶとプレビューはそのテンプレート。中に足す・複製する・外へ動かせる" )
{
    write( file, R"(<stylesheet src="style/test.nss"/>
<panel id="panel" class="panel"><box id="items"/></panel>
<template name="card">
  <box class="card"><text id="name">名前</text></box>
</template>
)" );
    editor::ui_layout_document& d = open();
    REQUIRE( d.preview().markup_source().templates.size() == 1 );
    CHECK( d.preview().markup_source().templates[ 0 ].name == "card" );
    CHECK( d.preview().markup_source().template_of( 3 ) == &d.preview().markup_source().templates[ 0 ] );
    CHECK( d.preview().markup_source().template_of( 1 ) == nullptr );
    REQUIRE( d.tree().row( 2 ).valid() );
    REQUIRE( d.tree().row( 3 ).valid() );

    frame( click_at( center( d.tree().row( 2 ) ) ) );
    CHECK( d.selected() == 2u );
    CHECK( d.preview().shown_template() == "card" );
    CHECK( d.preview().node_of( 3 ).valid() );
    CHECK_FALSE( d.preview().node_of( 0 ).valid() );

    // 中に足す: 選んだ card の子
    frame( click_at( center( d.tree().part( "image" ) ) ) );
    frame();
    REQUIRE( d.preview().markup().elements().size() == 5 );
    CHECK( d.selected() == 4u );
    CHECK( d.preview().markup_source().template_of( 4 ) != nullptr );
    CHECK( d.preview().shown_template() == "card" );

    // 一番外も複製・動かせる(テンプレートの中に)
    frame( click_at( center( d.tree().row( 2 ) ) ) );
    key( platform::key::d, true );
    REQUIRE( d.preview().markup_source().templates[ 0 ].roots.size() == 2 );
    CHECK( d.selected() == d.preview().markup_source().templates[ 0 ].roots[ 1 ] );
    CHECK( d.preview().shown_template() == "card" );
    d.history().undo();
    frame();
    REQUIRE( d.preview().markup().elements().size() == 5 );

    // 中の要素は外へ動かせる: name を items の子へ
    CHECK( d.move( 3, { .parent = 1u, .index = 0 } ) );
    frame();
    {
        const editor::nui_source& source = d.preview().markup_source();
        REQUIRE( source.elements.size() == 5 );
        CHECK( source.elements[ 2 ].tag == "text" );
        CHECK( source.elements[ 2 ].parent == 1u );
        CHECK( source.template_of( 2 ) == nullptr );
        CHECK( d.selected() == 2u );
        CHECK( d.preview().shown_template().empty() );
        CHECK( d.preview().messages().empty() );
    }
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 見た目。帯は見出し 2 つとアイコン付きのタイル、木の行はアイコン・入れ子の線・id の札、プレビューは解像度と大きさの札・乗った要素" )
{
    editor::ui_layout_document& d = open();
    CHECK( shows( d.tree().palette(), std::string( texts( "ui_layout.elements" ) ) ) );
    CHECK( shows( d.tree().palette(), std::string( texts( "ui_layout.presets" ) ) ) );
    const ui::node chip = d.tree().part( "button" );
    REQUIRE( chip.valid() );
    // ウィジェットは左に縦に並び、木はその右
    const ui::rect box_chip = doc.bounds( d.tree().part( "box" ) );
    const ui::rect text_chip = doc.bounds( d.tree().part( "text" ) );
    CHECK( text_chip.min.x == box_chip.min.x );
    CHECK( text_chip.min.y > box_chip.max.y - 1.0f );
    CHECK( doc.bounds( chip ).min.y > text_chip.max.y );
    CHECK( doc.bounds( d.tree().palette() ).max.x <= doc.bounds( d.tree().row( 0 ) ).min.x );
    CHECK( doc.has_class( doc.first_child( chip ), "ul-part-icon" ) );
    CHECK( doc.has_class( d.tree().row( 3 ), "ul-kind-slot" ) );
    CHECK( doc.has_class( d.tree().row( 2 ), "ul-kind-text" ) );
    CHECK( doc.has_class( doc.first_child( d.tree().row( 2 ) ), "ul-guide" ) );   // 深さ 2
    CHECK( doc.has_class( doc.next_sibling( doc.first_child( d.tree().row( 2 ) ) ), "ul-guide" ) );
    CHECK( shows( d.tree().row( 1 ), "#header" ) );
    CHECK( shows( d.preview().canvas(), "1920 × 1080  ·  ×1.00" ) );

    frame( click_at( center( d.tree().row( 1 ) ) ) );
    frame();
    CHECK( shows( d.preview().canvas(), "400 × 60" ) );   // 選んだ header の大きさ(.panel の幅・.header の高さ)

    // ウィジェットを持つと、カーソルの横に名前の札
    const glm::vec2 start = center( chip );
    frame( press_at( start ) );
    frame( held_at( start + glm::vec2( 0.0f, 12.0f ) ) );
    frame( held_at( start + glm::vec2( 0.0f, 40.0f ) ) );
    CHECK( shows( doc.root(), "button" ) );
    frame( release_at( glm::vec2( -10.0f ) ) );
    frame();

    // プレビューの上: 乗っている要素
    const ui::rect search = d.preview().preview().bounds( d.preview().node_of( 3 ) );
    frame( at( d.preview().to_host().apply( ( search.min + search.max ) * 0.5f ) ) );
    CHECK( d.preview().hovered() == 3u );
    frame( at( glm::vec2( -10.0f ) ) );
    CHECK_FALSE( d.preview().hovered() );

    ui::style_sheet sheet;
    CHECK( ui::parse_style_sheet( editor::themed( editor::ui_preview::style_text() ), sheet, "test.nss" ).errors == 0 );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: プレビューのつまみを引いて大きさ・余白を変える。書く先は今決めている規則か style 属性。Shift で 8px ごと、Esc で戻す" )
{
    editor::ui_layout_document& d = open();
    frame( click_at( center( d.tree().row( 1 ) ) ) );   // header(.header { height: 60px })
    frame();
    REQUIRE( d.selected() == 1u );
    const auto sheet = [ & ] { return d.preview().sheets()[ 0 ].text; };
    REQUIRE( d.preview().selected_frame() );
    const ui::rect r = *d.preview().selected_frame();
    const glm::vec2 bottom( ( r.min.x + r.max.x ) * 0.5f, r.max.y );
    const glm::vec2 right( r.max.x, ( r.min.y + r.max.y ) * 0.5f );

    // 下の辺: .header の height を書き換える(規則が決めている)
    drag_handle( bottom, glm::vec2( 0.0f, 20.0f ) );
    CHECK( sheet().find( ".header { height: 80px; }" ) != std::string::npos );
    CHECK( d.selected() == 1u );
    CHECK( d.preview().markup_text() == nui );
    d.history().undo();
    frame();
    CHECK( sheet().find( ".header { height: 60px; }" ) != std::string::npos );

    // 引いている間: 大きさの札に書く先、プレビューにだけ効く
    const glm::vec2 lower = bottom + glm::vec2( 0.0f, 5.0f ) * d.preview().host_pixels_per_unit();
    frame( press_at( bottom ) );
    frame( held_at( lower ) );
    frame( held_at( lower ) );
    CHECK( shows( d.preview().canvas(), "400 × 65  →  .header" ) );
    CHECK( d.interacting() );
    CHECK( sheet().find( ".header { height: 65px; }" ) != std::string::npos );
    frame( release_at( bottom ) );
    frame();
    CHECK_FALSE( d.interacting() );
    CHECK( sheet().find( ".header { height: 60px; }" ) != std::string::npos );   // 元の所で離した

    // Ctrl: margin-right(どこにも無い → style 属性に足す)
    drag_handle( right, glm::vec2( 6.0f, 0.0f ), platform::key::control );
    CHECK( d.preview().markup_text().find( "style=\"margin-right: 6px;\"" ) != std::string::npos );
    d.history().undo();
    frame();

    // 右の辺: 幅を決める規則は無い → style 属性(今の大きさ 400 から)
    drag_handle( right, glm::vec2( -100.0f, 0.0f ) );
    CHECK( d.preview().markup_text().find( "<box id=\"header\" class=\"header\" style=\"width: 300px;\">" ) != std::string::npos );
    // もう一度: 今度は style 属性が決めているので、そこを替える(Shift: 313 → 8 の倍数)
    {
        const ui::rect again = *d.preview().selected_frame();
        drag_handle( glm::vec2( again.max.x, ( again.min.y + again.max.y ) * 0.5f ), glm::vec2( 13.0f, 0.0f ), platform::key::shift );
    }
    CHECK( d.preview().markup_text().find( "style=\"width: 312px;\"" ) != std::string::npos );

    // Alt: padding-bottom(style 属性に足す)
    {
        const ui::rect again = *d.preview().selected_frame();
        drag_handle( glm::vec2( ( again.min.x + again.max.x ) * 0.5f, again.max.y ), glm::vec2( 0.0f, 10.0f ), platform::key::alt );
    }
    CHECK( d.preview().markup_text().find( "style=\"width: 312px; padding-bottom: 10px;\"" ) != std::string::npos );
    CHECK( d.preview().messages().empty() );

    // Esc: 引く前に戻し、元に戻すも増えない
    const std::string before_markup = d.preview().markup_text();
    const std::string before_sheet = sheet();
    {
        const ui::rect again = *d.preview().selected_frame();
        drag_handle( glm::vec2( ( again.min.x + again.max.x ) * 0.5f, again.max.y ), glm::vec2( 0.0f, 30.0f ), std::nullopt, true );
    }
    CHECK( d.preview().markup_text() == before_markup );
    CHECK( sheet() == before_sheet );
    d.history().undo();   // 戻るのは padding の 1 つだけ
    frame();
    CHECK( d.preview().markup_text().find( "style=\"width: 312px;\"" ) != std::string::npos );

    // 書き間違いのある .nui: つまみは無い
    write( file, "<panel class=\"panel\"><box></panel>" );
    d.revert();
    frame();
    frame( click_at( center( d.tree().row( 0 ) ) ) );
    frame();
    const std::string broken = d.preview().markup_text();
    if( const std::optional<ui::rect> f = d.preview().selected_frame() )
    {
        drag_handle( glm::vec2( f->max.x, ( f->min.y + f->max.y ) * 0.5f ), glm::vec2( -50.0f, 0.0f ) );
    }
    CHECK( d.preview().markup_text() == broken );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: position: absolute の要素は左・上の辺と角で位置も変え、枠の中を引くと動かす(right 基準なら right を)。動かさずに離せば選ぶ" )
{
    write( folder / "style" / "test.nss", ".panel { width: 400px; height: 300px; }\n"
                                          ".badge { position: absolute; left: 10px; top: 20px; width: 200px; height: 150px; }\n"
                                          ".dot { margin: 60px; width: 40px; height: 40px; }\n"
                                          ".corner { position: absolute; right: 10px; bottom: 10px; width: 100px; height: 100px; }\n" );
    write( file, "<stylesheet src=\"style/test.nss\"/>\n<panel class=\"panel\">\n  <box class=\"badge\"><box class=\"dot\"/></box>\n  <box class=\"corner\"/>\n</panel>\n" );
    editor::ui_layout_document& d = open();
    const auto sheet = [ & ] { return d.preview().sheets()[ 0 ].text; };
    frame( click_at( center( d.tree().row( 1 ) ) ) );
    frame();
    REQUIRE( d.selected() == 1u );

    // 左の辺: 幅を足して left を引く(どちらも .badge が決めている)
    ui::rect r = *d.preview().selected_frame();
    drag_handle( glm::vec2( r.min.x, ( r.min.y + r.max.y ) * 0.5f ), glm::vec2( -10.0f, 0.0f ) );
    CHECK( sheet().find( "left: 0px;" ) != std::string::npos );
    CHECK( sheet().find( "width: 210px;" ) != std::string::npos );
    d.history().undo();
    frame();

    // 左上の角
    r = *d.preview().selected_frame();
    drag_handle( r.min, glm::vec2( 4.0f, 6.0f ) );
    CHECK( sheet().find( "left: 14px; top: 26px; width: 196px; height: 144px;" ) != std::string::npos );
    d.history().undo();
    frame();

    // 枠の中を引くと動かす(.dot の上でも)
    r = *d.preview().selected_frame();
    const glm::vec2 inside( r.min.x + ( r.max.x - r.min.x ) * 0.2f, r.max.y - ( r.max.y - r.min.y ) * 0.2f );   // .dot の外
    drag_handle( inside, glm::vec2( 30.0f, 40.0f ) );
    CHECK( sheet().find( "left: 40px; top: 60px; width: 200px; height: 150px;" ) != std::string::npos );
    CHECK( d.selected() == 1u );
    d.history().undo();
    frame();

    // 動かさずに離す: 選ぶクリック(中の .dot)、文字は変わらない
    const std::string before = sheet();
    const ui::rect dot = d.preview().preview().bounds( d.preview().node_of( 2 ) );
    frame( click_at( d.preview().to_host().apply( ( dot.min + dot.max ) * 0.5f ) ) );
    frame();
    CHECK( d.selected() == 2u );
    CHECK( sheet() == before );

    // right・bottom 基準の要素: 動かすと right・bottom を変える
    frame( click_at( center( d.tree().row( 3 ) ) ) );
    frame();
    REQUIRE( d.selected() == 3u );
    r = *d.preview().selected_frame();
    drag_handle( ( r.min + r.max ) * 0.5f, glm::vec2( -30.0f, -20.0f ) );
    CHECK( sheet().find( "right: 40px; bottom: 30px;" ) != std::string::npos );
    // 並ぶ要素(panel)には左・上のつまみは無い
    frame( click_at( center( d.tree().row( 0 ) ) ) );
    frame();
    r = *d.preview().selected_frame();
    const std::string flow = d.preview().markup_text() + sheet();
    drag_handle( glm::vec2( r.min.x, ( r.min.y + r.max.y ) * 0.5f ), glm::vec2( -10.0f, 0.0f ) );
    CHECK( d.preview().markup_text() + sheet() == flow );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 割合で置いた要素は、動かすと今の位置(親の枠線の内側から)の px になる" )
{
    write( folder / "style" / "test.nss", ".panel { width: 400px; height: 300px; border: 5px #fff; }\n"
                                          ".badge { position: absolute; left: 50%; top: 10%; width: 100px; height: 80px; }\n" );
    write( file, "<stylesheet src=\"style/test.nss\"/>\n<panel class=\"panel\">\n  <box class=\"badge\"/>\n</panel>\n" );
    editor::ui_layout_document& d = open();
    frame( click_at( center( d.tree().row( 1 ) ) ) );
    frame();
    REQUIRE( d.selected() == 1u );
    const ui::rect r = *d.preview().selected_frame();
    drag_handle( ( r.min + r.max ) * 0.5f, glm::vec2( 10.0f, 20.0f ) );
    CHECK( d.preview().sheets()[ 0 ].text.find( "left: 205px; top: 49px;" ) != std::string::npos );   // 390 x 50% + 10、290 x 10% + 20
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: font-family の値の候補は .nss の @font-face で名乗った系統" )
{
    write( folder / "style" / "test.nss", "@font-face { font-family: title; src: \"fonts/Title.ttf\"; }\n"
                                          ".panel { width: 400px; height: 300px; font-family: body; }\n" );
    write( file, "<stylesheet src=\"style/test.nss\"/>\n<panel class=\"panel\"/>\n" );
    editor::ui_layout_document& d = open();
    frame( click_at( center( d.tree().row( 0 ) ) ) );
    frame();
    REQUIRE( d.inspector().rule_view_count() == 1 );
    editor::nss_rule_view& rules = d.inspector().rule_view( 0 );
    REQUIRE( rules.choices_button( 2 ).valid() );   // width・height・font-family の 3 つ目
    frame( click_at( center( rules.choices_button( 2 ) ) ) );
    frame();
    CHECK( std::vector<std::string>( rules.choice_values().begin(), rules.choice_values().end() ) == std::vector<std::string>{ "title" } );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: \"@キー\" をゲームの言語の表(.ntxt)で訳す。言語のメニューはゲームの言語。訳の無いキーにマーク、インスペクタに言語ごとの訳。表は外で直すと読み直す" )
{
    write( folder / "strings" / "en.ntxt", "title = Title\nonly_en = English only\n" );
    write( folder / "strings" / "ja.ntxt", "title = 題\n" );
    write( file, "<stylesheet src=\"style/test.nss\"/>\n<panel class=\"panel\">\n  <text>@title</text>\n  <text>@only_en</text>\n  <text>@nope</text>\n</panel>\n" );
    sources.languages = { "en", "ja" };
    sources.strings_folder = folder / "strings";
    editor::ui_layout_document& d = open();
    const auto shown = [ & ]( u32 element ) { return std::string( d.preview().preview().text( d.preview().node_of( element ) ) ); };
    CHECK( shown( 1 ) == "Title" );   // 言語が空: ゲームの最初の言語
    CHECK( shown( 3 ) == "@nope" );
    REQUIRE( d.preview().missing_keys().size() == 1 );
    CHECK( d.preview().missing_keys()[ 0 ] == std::pair<u32, std::string>{ 3, "nope" } );
    CHECK( doc.has_class( d.tree().row( 3 ), "ul-missing" ) );
    CHECK_FALSE( doc.has_class( d.tree().row( 1 ), "ul-missing" ) );
    CHECK( shows( view, texts.format( "ui_layout.missing_keys", 1, "nope" ) ) );

    // 言語のメニュー: 既定・en・ja
    frame( click_at( center( d.language_button() ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 2 ) );   // ja
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    frame();
    CHECK( d.preview().settings().language == "ja" );
    CHECK( shown( 1 ) == "題" );
    CHECK( shown( 2 ) == "English only" );   // ja に無い: 頼りの言語

    // インスペクタ: 言語ごとの訳(無いものは「なし」にマーク)
    frame( click_at( center( d.tree().row( 2 ) ) ) );
    frame();
    CHECK( shows( view, "only_en" ) );
    CHECK( shows( view, "English only" ) );
    CHECK( shows( view, std::string( texts( "ui_layout.no_translation" ) ) ) );

    // 表を外で直す: 読み直す
    write( folder / "strings" / "ja.ntxt", "title = 題\nonly_en = 英語だけ\nnope = あり\n" );
    std::filesystem::last_write_time( folder / "strings" / "ja.ntxt", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    frame();
    CHECK( shown( 2 ) == "英語だけ" );
    CHECK( shown( 3 ) == "あり" );
    CHECK( d.preview().missing_keys().empty() );
    CHECK_FALSE( doc.has_class( d.tree().row( 3 ), "ul-missing" ) );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: 訳の無いキーの帯・翻訳のカードの行を押すとローカライズのタブで開く。保存していない表の文字でも訳す" )
{
    write( folder / "strings" / "en.ntxt", "title = Title\n" );
    write( folder / "strings" / "ja.ntxt", "title = 題\n" );
    write( file, "<stylesheet src=\"style/test.nss\"/>\n<panel class=\"panel\">\n  <text>@title</text>\n  <text>@nope</text>\n</panel>\n" );
    editor::strings_drafts drafts;
    sources.languages = { "en", "ja" };
    sources.strings_folder = folder / "strings";
    sources.drafts = &drafts;
    editor::ui_layout_document& d = open();
    const auto shown = [ & ]( u32 element ) { return std::string( d.preview().preview().text( d.preview().node_of( element ) ) ); };
    CHECK_FALSE( d.take_link() );

    // 木の下の帯: 最初の訳の無いキーを、プレビューの言語で
    frame( click_at( center( d.tree().message() ) ) );
    frame();
    std::optional<editor::document_link> link = d.take_link();
    REQUIRE( link );
    CHECK( link->asset_type == editor::strings_asset_type );
    CHECK( link->file == folder / "strings" / "en.ntxt" );
    CHECK( link->anchor == "nope" );

    // インスペクタの翻訳のカード: 押した言語
    frame( click_at( center( d.tree().row( 1 ) ) ) );
    frame();
    REQUIRE( d.inspector().translation_row( "ja" ).valid() );
    frame( click_at( center( d.inspector().translation_row( "ja" ) ) ) );
    frame();
    link = d.take_link();
    REQUIRE( link );
    CHECK( link->file == folder / "strings" / "ja.ntxt" );
    CHECK( link->anchor == "title" );
    CHECK_FALSE( d.take_link() );

    // 保存していない文字(ローカライズのタブ)ですぐ訳す。インスペクタも作り直す
    editor::ui_preview_settings ja = d.preview().settings();
    ja.language = "ja";
    d.preview().set_settings( ja );
    frame();
    CHECK( shown( 1 ) == "題" );
    drafts.set( folder / "strings" / "ja.ntxt", "title = 下書き\nnope = あり\n" );
    frame();
    frame();
    CHECK( shown( 1 ) == "下書き" );
    CHECK( shown( 2 ) == "あり" );
    CHECK( shows( view, "下書き" ) );
    drafts.erase( folder / "strings" / "ja.ntxt" );
    frame();
    CHECK( shown( 1 ) == "題" );
}

TEST_CASE_FIXTURE( layout_fixture, "nss_document: 色の $変数は色を選ぶポップアップの名前付きの色。押すと $名前 を書く" )
{
    write( folder / "style" / "test.nss", "$brand: #ff8000;\n$gap: 8px;\n.header { background-color: #000000; }\n" );
    editor::nss_document& d = open_style();
    REQUIRE( d.rule_view() != nullptr );
    REQUIRE( d.rule_view()->swatch( 0 ).valid() );
    frame( click_at( center( d.rule_view()->swatch( 0 ) ) ) );
    frame();
    REQUIRE( d.rule_view()->picker_open() );
    editor::color_picker& picker = d.rule_view()->picker();
    REQUIRE( picker.name_chip( 0 ).valid() );
    CHECK_FALSE( picker.name_chip( 1 ).valid() );   // 色でない変数は出さない
    frame( click_at( center( picker.doc(), picker.name_chip( 0 ) ) ) );
    frame();
    CHECK( d.text().find( ".header { background-color: $brand; }" ) != std::string::npos );
}

TEST_CASE_FIXTURE( layout_fixture, "ui_layout_document: ウィジェットを帯から足すとプレビューに出る。tabs のページの中を選ぶと、そのページを見せる" )
{
    editor::ui_layout_document& d = open();
    for( const editor::nui_part& part : editor::nui_parts )
    {
        if( part.group == editor::nui_part_group::widget )
        {
            REQUIRE( d.add_child( 0, part.name ) );
            CHECK( d.preview().messages().empty() );
            CHECK( d.preview().markup().elements()[ *d.selected() ].kind == ui::markup_kind::widget );
            CHECK( d.preview().node_of( *d.selected() ).valid() );
        }
    }
    frame();

    d.preview().set_markup_text( "<tabs><page label=\"a\"><text>1</text></page><page label=\"b\"><text>2</text></page></tabs>" );
    const auto shown = [ & ]( u32 page ) { return d.preview().preview().has_class( d.preview().node_of( page ), "selected" ); };
    d.preview().select( 4u );
    CHECK( shown( 3 ) );
    CHECK_FALSE( shown( 1 ) );
    d.preview().select( 1u );
    CHECK( shown( 1 ) );
}
