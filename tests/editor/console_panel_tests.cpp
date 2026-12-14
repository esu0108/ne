// エディタのログ(engine/src/editor/log_buffer.h)とコンソールのパネル(console_panel.h)、ログの購読(ne/core/log.h)

#include "editor/console_panel.h"
#include "editor/editor_shell.h"
#include "editor/log_buffer.h"
#include "ne/editor/editor_texts.h"
#include "support/pointer_input.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <format>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 800.0f );

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    struct console_fixture
    {
        console_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            panel = std::make_unique<editor::console_panel>( editor::console_context{ .doc = shell->doc(),
                                                                                      .input = shell->input(),
                                                                                      .content = shell->panel_content( editor::panels::console ),
                                                                                      .texts = texts,
                                                                                      .log = log,
                                                                                      .clipboard = &clipboard } );
            frame();
        }
        ~console_fixture()
        {
            panel.reset();
            shell.reset();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
            shell->end_frame( viewport, 1.0f, {} );
        }
        void settle()
        {
            frame();
            frame();
        }
        void click( ui::node n )
        {
            frame( click_at( center( shell->doc().bounds( n ) ) ) );
            settle();
        }
        std::vector<std::string> texts_shown() const
        {
            std::vector<std::string> out;
            for( const u64 serial : panel->visible() )
            {
                out.push_back( log.find( serial )->text );
            }
            return out;
        }

        ui::text_system text;
        editor::text_catalog texts;
        editor::log_buffer log{ 100, false };
        fake_clipboard clipboard;
        std::unique_ptr<editor::editor_shell> shell;
        editor::selection selected;   // パネルは使わない(editor_frame に要る)
        std::unique_ptr<editor::console_panel> panel;
    };
}

TEST_CASE( "log_subscription: 生きている間だけ、どのスレッドのログも受け取る" )
{
    std::vector<std::string> got;
    {
        log_subscription sub( [ & ]( log_level level, std::string_view text ) {
            if( text.starts_with( "購読のテスト" ) )
            {
                got.push_back( std::format( "{}:{}", static_cast<int>( level ), text ) );
            }
        } );
        log_warning( "購読のテスト {}", 1 );
        std::thread worker( [] {
            for( int i = 0; i < 100; ++i )
            {
                log_info( "購読のテスト 別のスレッド" );
            }
        } );
        worker.join();
    }
    log_error( "購読のテスト 外した後" );
    REQUIRE( got.size() == 101 );
    CHECK( got.front() == "2:購読のテスト 1" );
}

TEST_CASE( "log_buffer: 続けて同じものはまとめ、上限を超えたら前から捨て、種類ごとに数える" )
{
    editor::log_buffer log( 3, false );
    log.push( log_level::info, "a" );
    log.push( log_level::info, "a" );
    log.push( log_level::warning, "a" );   // 種類が違えばまとめない
    editor::log_changes c = log.update();
    CHECK( c.added == 2 );
    CHECK_FALSE( c.merged );
    REQUIRE( log.entries().size() == 2 );
    CHECK( log.entries()[ 0 ].count == 2 );
    CHECK( log.total( log_level::info ) == 2 );
    CHECK( log.total( log_level::warning ) == 1 );
    CHECK( log.entries()[ 0 ].time.size() == 8 );   // 12:34:56

    log.push( log_level::warning, "a" );   // 前からあった最後にまとめる
    c = log.update();
    CHECK( c.merged );
    CHECK( c.added == 0 );
    CHECK( log.entries().back().count == 2 );

    log.push( log_level::error, "b" );
    log.push( log_level::trace, "c" );
    c = log.update();
    CHECK( c.added == 2 );
    CHECK( c.removed == 1 );   // 上限 3
    CHECK( log.first_serial() == 1 );
    CHECK( log.total( log_level::info ) == 1 );   // trace は info に数える。捨てた "a"×2 は引く
    CHECK( log.total( log_level::error ) == 1 );
    CHECK( log.find( 0 ) == nullptr );
    CHECK( log.find( 1 )->text == "a" );

    log.clear();
    c = log.update();
    CHECK( c.cleared );
    CHECK( log.entries().empty() );
    CHECK( log.first_serial() == 4 );
    CHECK( log.total( log_level::warning ) == 0 );
}

TEST_CASE( "log_buffer: 作ったら write_log() を受け取る" )
{
    editor::log_buffer log;
    log_warning( "log_buffer のテスト" );
    log.update();
    REQUIRE_FALSE( log.entries().empty() );
    CHECK( log.entries().back().text == "log_buffer のテスト" );
    CHECK( log.entries().back().level == log_level::warning );
}

TEST_CASE_FIXTURE( console_fixture, "console_panel: 届いたログを並べ、種類の切り替えと検索で絞り、数を出す" )
{
    log.push( log_level::info, "読み込みました: Box" );
    log.push( log_level::warning, "テクスチャが見つかりません" );
    log.push( log_level::error, "シェーダーをコンパイルできません\n詳しい内容" );
    log.push( log_level::info, "読み込みました: Floor" );
    settle();
    CHECK( texts_shown().size() == 4 );
    CHECK( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( panel->chip( log_level::error ) ) ) ) == "1" );
    CHECK( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( panel->chip( log_level::info ) ) ) ) == "2" );

    click( panel->chip( log_level::info ) );   // 情報を隠す
    CHECK_FALSE( panel->shown( log_level::info ) );
    CHECK( shell->doc().has_class( panel->chip( log_level::info ), "off" ) );
    CHECK( texts_shown() == std::vector<std::string>{ "テクスチャが見つかりません", "シェーダーをコンパイルできません\n詳しい内容" } );
    click( panel->chip( log_level::info ) );

    click( panel->search().box() );
    platform::input_state typed = at( glm::vec2( -10.0f ) );
    typed.text_events.push_back( { .type = platform::text_event::kind::text, .text = "BOX" } );   // 英字は大文字と小文字を区別しない
    frame( typed );
    settle();
    CHECK( texts_shown() == std::vector<std::string>{ "読み込みました: Box" } );
    platform::input_state back = at( glm::vec2( -10.0f ) );
    for( int i = 0; i < 3; ++i )
    {
        back.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = platform::key::backspace } );
    }
    back.text_events.push_back( { .type = platform::text_event::kind::text, .text = "読み込み" } );
    frame( back );
    settle();
    CHECK( texts_shown() == std::vector<std::string>{ "読み込みました: Box", "読み込みました: Floor" } );
    CHECK( panel->typing() );

    panel->show_only( log_level::error );   // ステータスバーの数を押した
    settle();
    CHECK( texts_shown() == std::vector<std::string>{ "シェーダーをコンパイルできません\n詳しい内容" } );
    CHECK( panel->search().text().empty() );
}

TEST_CASE_FIXTURE( console_fixture, "console_panel: 選ぶと全文を出し、Ctrl+C とコピーのボタンでコピー、クリアで空にする" )
{
    log.push( log_level::info, "一つ目" );
    log.push( log_level::error, "二つ目\n二行目" );
    log.push( log_level::error, "二つ目\n二行目" );
    settle();
    CHECK( shell->doc().has_class( panel->detail(), "console-hidden" ) );
    const ui::node row = panel->list().node_of( 1 );
    REQUIRE( row.valid() );
    frame( click_at( center( shell->doc().bounds( row ) ) ) );
    settle();
    REQUIRE( panel->selected() );
    CHECK( *panel->selected() == panel->visible()[ 1 ] );
    CHECK_FALSE( shell->doc().has_class( panel->detail(), "console-hidden" ) );
    const std::string details = std::string( shell->doc().text( panel->detail_text() ) );
    CHECK( details.find( "[error] 二つ目\n二行目 (×2)" ) != std::string::npos );
    CHECK( panel->active() );

    platform::input_state ctrl_c = at( glm::vec2( -10.0f ) );
    ctrl_c.keys_down.set( static_cast<u8>( platform::key::control ) );
    ctrl_c.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = platform::key::c, .control = true } );
    frame( ctrl_c );
    CHECK( clipboard.value == details );

    click( panel->copy_button() );
    CHECK( clipboard.value == panel->visible_text() );
    CHECK( clipboard.value.find( "[info] 一つ目\n" ) != std::string::npos );

    click( panel->play_toggle() );
    CHECK( panel->clear_on_play() );
    CHECK( shell->doc().has_class( panel->play_toggle(), "on" ) );

    click( panel->clear_button() );
    CHECK( panel->visible().empty() );
    CHECK_FALSE( panel->selected() );
    CHECK( shell->doc().has_class( panel->detail(), "console-hidden" ) );
    CHECK( log.total( log_level::error ) == 0 );
}

TEST_CASE_FIXTURE( console_fixture, "console_panel: 上限で古い行が捨てられても並びを合わせ、まとめた数を出し直す" )
{
    for( int i = 0; i < 150; ++i )
    {
        log.push( log_level::info, std::format( "行 {}", i ) );
    }
    settle();
    CHECK( panel->visible().size() == 100 );
    CHECK( panel->list().count() == 100 );
    CHECK( log.find( panel->visible().front() )->text == "行 50" );
    CHECK( panel->list().at_bottom() );   // 一番下を見ている

    log.push( log_level::info, "行 149" );   // まとめる
    settle();
    const ui::node last = panel->list().node_of( 99 );
    REQUIRE( last.valid() );
    const ui::node repeat = shell->doc().next_sibling( shell->doc().next_sibling(
        shell->doc().next_sibling( shell->doc().next_sibling( shell->doc().next_sibling( shell->doc().first_child( last ) ) ) ) ) );
    CHECK_FALSE( shell->doc().has_class( repeat, "console-hidden" ) );
    CHECK( shell->doc().text( repeat ) == "×2" );

    for( int i = 0; i < 10; ++i )
    {
        log.push( log_level::warning, std::format( "警告 {}", i ) );
    }
    settle();
    CHECK( panel->list().count() == 100 );
    CHECK( log.find( panel->visible().front() )->text == "行 60" );
    CHECK( log.find( panel->visible().back() )->text == "警告 9" );
}

TEST_CASE( "editor_shell: 警告とエラーの数をステータスバーに出し、押すと show_log" )
{
    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    texts.set_language( "ja" );
    editor::editor_shell shell( text, texts, std::filesystem::path() );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell.begin_frame( input, 0.016f );
        shell.end_frame( viewport, 1.0f, {} );
    };
    frame( at( glm::vec2( -10.0f ) ) );
    CHECK( shell.doc().has_class( shell.status_errors(), "status-hidden" ) );
    shell.set_log_counts( 2, 3 );
    frame( at( glm::vec2( -10.0f ) ) );
    frame( at( glm::vec2( -10.0f ) ) );
    CHECK_FALSE( shell.doc().has_class( shell.status_errors(), "status-hidden" ) );
    CHECK( shell.doc().text( shell.doc().next_sibling( shell.doc().first_child( shell.status_errors() ) ) ) == "3" );
    frame( click_at( center( shell.doc().bounds( shell.status_errors() ) ) ) );
    REQUIRE( shell.commands().size() == 1 );
    CHECK( shell.commands()[ 0 ].command == editor::editor_command::show_log );
    CHECK( shell.commands()[ 0 ].log == log_level::error );
}

TEST_CASE( "console_panel: スタイルシートに知らない項目が無い" )
{
    editor::log_buffer seen;   // 作る間のログを受け取る
    {
        ui::text_system text;
        editor::text_catalog texts;
        editor::add_editor_texts( texts );
        editor::editor_shell shell( text, texts, std::filesystem::path() );
        editor::log_buffer log( 10, false );
        editor::console_panel panel( { .doc = shell.doc(),
                                       .input = shell.input(),
                                       .content = shell.panel_content( editor::panels::console ),
                                       .texts = texts,
                                       .log = log } );
    }
    seen.update();
    for( const editor::log_entry& e : seen.entries() )
    {
        CHECK_MESSAGE( e.text.find( "スタイルシート" ) == std::string::npos, e.text );
    }
}
