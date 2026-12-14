// 入力の割り当てのタブ(engine/src/editor/input_document.h・ninput_source.h)

#include "editor/editor_theme.h"
#include "editor/input_document.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "support/editor_host_fixture.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

using namespace ne;
using namespace ne::test;

namespace
{
    using test::read_text;

    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    constexpr std::string_view ninput = "# 割り当て\n"
                                        "quit      key.escape        # 終わる\n"
                                        "menu      key.tab\n"
                                        "menu      pad.start\n"
                                        "\n"
                                        "move      key.w +y\n"
                                        "move      pad.left_stick scale=0.5\n";

    struct input_fixture : editor_host_fixture
    {
        input_fixture() : editor_host_fixture( { .viewport = glm::vec2( 900.0f, 600.0f ) } )
        {
            gamepads = pads;
            game_gamepads = pads;
            write( file, ninput );
        }
        ~input_fixture() override { document.reset(); }
        editor::editor_document* current_tab() override { return document.get(); }

        editor::input_document& open()
        {
            document = std::make_unique<editor::input_document>( editor::input_document_desc{ .host = host, .panel = "doc.1", .file = file } );
            frame();
            frame();
            return *document;
        }

        platform::gamepad_states pads{};
        temp_folder folder{ "input_document" };
        std::filesystem::path file = folder / "game.ninput";
        std::unique_ptr<editor::input_document> document;
    };
}

TEST_CASE( "ninput_source: 行ごとにアクションと入力と修飾の位置を持つ。書き換えは変えた所だけ" )
{
    const std::string text( ninput );
    const editor::ninput_source src = editor::ninput_source::parse( text );
    REQUIRE( src.lines.size() == 5 );
    CHECK( src.actions() == std::vector<std::string>{ "quit", "menu", "move" } );
    CHECK( src.lines_of( "menu" ) == std::vector<u32>{ 1, 2 } );
    CHECK( src.lines[ 0 ].source == "key.escape" );
    CHECK( src.lines[ 3 ].direction == "+y" );
    CHECK( src.lines[ 4 ].scale == "0.5" );
    CHECK( src.lines[ 0 ].number == 2 );
    CHECK( src.lines[ 0 ].valid );

    // 入力だけ(コメントは残す)
    CHECK( editor::ninput_set_input( text, src.lines[ 0 ], "pad.back" ).find( "quit      pad.back        # 終わる\n" ) != std::string::npos );
    // 足す: 同じアクションの最後の行の後に、列を揃えて
    CHECK( editor::ninput_add( text, src, "menu", "pad.back" ).find( "menu      pad.start\nmenu      pad.back\n\n" ) != std::string::npos );
    CHECK( editor::ninput_add( text, src, "jump", "key.space" ).ends_with( "scale=0.5\njump      key.space\n" ) );
    // 名前を変える: 列を保つ
    const std::string renamed = editor::ninput_rename( text, src, "menu", "pause" );
    CHECK( renamed.find( "pause     key.tab\npause     pad.start\n" ) != std::string::npos );
    CHECK( editor::ninput_rename( text, src, "move", "a_very_long_name" ).find( "a_very_long_name key.w +y" ) != std::string::npos );
    // 消す
    CHECK( editor::ninput_remove_action( text, src, "menu" ).find( "menu" ) == std::string::npos );
    CHECK( editor::ninput_remove_line( text, src.lines[ 3 ] ).find( "\nmove      pad.left_stick" ) != std::string::npos );
    CHECK( editor::ninput_compose( "key.w", "+y", "2" ) == "key.w +y scale=2" );

    const editor::ninput_source broken = editor::ninput_source::parse( "a key.nope\nb\n" );
    REQUIRE( broken.lines.size() == 2 );
    CHECK_FALSE( broken.lines[ 0 ].valid );
    CHECK_FALSE( broken.lines[ 1 ].valid );
    CHECK( broken.lines[ 1 ].source.empty() );
}

TEST_CASE( "format_input_binding・first_pressed_input: 書き方に戻す・押した入力を見つける" )
{
    const platform::input_map_parse_result parsed = platform::parse_input_map( "a key.w +y\nb pad.left_trigger -\nc mouse.delta scale=0.5\nd key.f3\ne key.digit_4\n" );
    REQUIRE( parsed.bindings.size() == 5 );
    CHECK( platform::format_input_binding( parsed.bindings[ 0 ] ) == "key.w +y" );
    CHECK( platform::format_input_binding( parsed.bindings[ 1 ] ) == "pad.left_trigger -" );
    CHECK( platform::format_input_binding( parsed.bindings[ 2 ] ) == "mouse.delta scale=0.5" );
    CHECK( platform::format_input_binding( parsed.bindings[ 3 ] ) == "key.f3" );
    CHECK( platform::format_input_binding( parsed.bindings[ 4 ] ) == "key.digit_4" );

    platform::gamepad_states pads{};
    CHECK_FALSE( platform::first_pressed_input( {}, pads ).has_value() );
    CHECK( platform::format_input_binding( *platform::first_pressed_input( with_key( {}, platform::key::space ), pads ) ) == "key.space" );
    CHECK( platform::format_input_binding( *platform::first_pressed_input( click_at( glm::vec2( 1.0f ) ), pads ) ) == "mouse.left" );
    pads[ 2 ].connected = true;
    pads[ 2 ].right_stick = glm::vec2( 0.0f, -0.9f );
    CHECK( platform::format_input_binding( *platform::first_pressed_input( {}, pads ) ) == "pad.right_stick" );
    pads[ 2 ].right_stick = glm::vec2( 0.0f );
    pads[ 2 ].pressed_buttons = static_cast<u16>( platform::gamepad_button::y );
    CHECK( platform::format_input_binding( *platform::first_pressed_input( {}, pads ) ) == "pad.y" );
}

TEST_CASE_FIXTURE( input_fixture, "input_document: アクションを選び、割り当てを直す・足す・押して割り当てる・消す。元に戻せ、保存で書く" )
{
    editor::input_document& d = open();
    CHECK( d.actions() == std::vector<std::string>{ "quit", "menu", "move" } );
    CHECK( d.selected() == "quit" );
    frame( click_at( center( d.action_row( "menu" ) ) ) );
    frame();
    CHECK( d.selected() == "menu" );
    REQUIRE( d.binding_count() == 2 );
    CHECK( d.binding_source( 1 ).text() == "pad.start" );

    // 入力のフィールドを直す
    type( d.binding_source( 1 ), "pad.back" );
    frame();
    CHECK( d.text().find( "menu      pad.back\n" ) != std::string::npos );
    CHECK( d.modified() );

    // 書いて足す
    REQUIRE( d.add_field() != nullptr );
    type( *d.add_field(), "mouse.right" );
    frame();
    CHECK( d.text().find( "menu      pad.back\nmenu      mouse.right\n" ) != std::string::npos );

    // 押して割り当てる
    REQUIRE( d.binding_count() == 3 );
    frame( click_at( center( d.capture_button() ) ) );
    CHECK( d.capturing() );
    CHECK( d.typing() );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::f5 ) );
    frame();
    CHECK_FALSE( d.capturing() );
    CHECK( d.text().find( "menu      key.f5\n" ) != std::string::npos );
    // Esc でやめる
    frame( click_at( center( d.capture_button() ) ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    frame();
    CHECK_FALSE( d.capturing() );
    CHECK( d.text().find( "key.escape" ) == d.text().rfind( "key.escape" ) );   // quit の 1 つだけ

    // 向き: メニュー
    REQUIRE( d.binding_count() == 4 );
    frame( click_at( center( d.binding_direction( 0 ) ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 5 ) );   // "-"
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    frame();
    CHECK( d.text().find( "menu      key.tab -\n" ) != std::string::npos );

    // × で外す
    frame( click_at( center( d.binding_remove( 3 ) ) ) );
    frame();
    CHECK( d.text().find( "key.f5" ) == std::string::npos );

    // 元に戻す・保存
    d.history().undo();
    frame();
    CHECK( d.text().find( "key.f5" ) != std::string::npos );
    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( file ) == d.text() );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK_FALSE( d.modified() );
}

TEST_CASE_FIXTURE( input_fixture, "input_document: アクションを足す・名前を変える・消す。今の値はゲームに渡した入力から。外で書き換えたら読み直す" )
{
    editor::input_document& d = open();
    // 足す: 割り当てを足すまではファイルに書かない
    type( d.new_action(), "jump" );
    frame();
    CHECK( d.selected() == "jump" );
    CHECK( d.actions().back() == "jump" );
    CHECK( d.text() == ninput );
    d.add_binding( "key.space" );
    frame();
    CHECK( d.text().ends_with( "jump      key.space\n" ) );

    // 名前を変える(フィールド)
    REQUIRE( d.name_field() != nullptr );
    type( *d.name_field(), "leap" );
    frame();
    CHECK( d.selected() == "leap" );
    CHECK( d.text().ends_with( "leap      key.space\n" ) );

    // 今の値
    d.select( "move" );
    frame();
    CHECK( std::string( doc.text( d.live_text() ) ) == std::string( texts( "input.live_idle" ) ) );
    platform::input_state played;
    played.keys_down.set( static_cast<u8>( platform::key::w ) );
    game_input = &played;
    frame();
    frame();
    CHECK( std::string( doc.text( d.live_text() ) ).find( "(0.00, 1.00)" ) != std::string::npos );
    game_input = nullptr;

    // 右クリックで消す
    frame( right_click_at( center( d.action_row( "menu" ) ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::rect item = d.menu().doc().bounds( d.menu().row( 0, 1 ) );
    frame( click_at( ( item.min + item.max ) * 0.5f ) );
    frame();
    CHECK( d.text().find( "menu" ) == std::string::npos );
    CHECK( d.actions() == std::vector<std::string>{ "quit", "move", "leap" } );

    // 読めない行
    d.select( "quit" );
    frame();
    type( d.binding_source( 0 ), "key.nope" );
    frame();
    CHECK( doc.has_class( d.binding_row( 0 ), "in-invalid" ) );
    CHECK( d.status() == texts.format( "input.status", 3, 4, 1 ) );   // quit・move・leap、4 行、読めない 1 行

    // 外で書き換えたら読み直す(保存してから)
    REQUIRE( d.save() );
    write( file, "a key.a\n" );
    std::filesystem::last_write_time( file, std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK( d.actions() == std::vector<std::string>{ "a" } );
}

TEST_CASE( "input_document: スタイルシートに書き間違いが無い" )
{
    ui::style_sheet sheet;
    const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( editor::input_document::style_text() ), sheet, "test.nss" );
    CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
}
