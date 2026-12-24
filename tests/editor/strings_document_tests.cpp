// ローカライズのタブ(engine/src/editor/strings_document.h・ntxt_source.h・strings_drafts.h)

#include "editor/editor_theme.h"
#include "editor/ntxt_source.h"
#include "editor/panel_helpers.h"
#include "editor/strings_cell_editor.h"
#include "editor/strings_document.h"
#include "editor/strings_drafts.h"
#include "editor/strings_table.h"
#include "editor/strings_usage.h"
#include "editor/ui_layout_document.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "ne/job/job.h"
#include "support/editor_host_fixture.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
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

    std::vector<std::string> keys_of( const editor::strings_table& t ) { return { t.keys().begin(), t.keys().end() }; }

    std::vector<std::string> languages_of( const editor::strings_table& t )
    {
        std::vector<std::string> out;
        for( const editor::strings_table::language_file& f : t.files() )
        {
            out.push_back( f.language );
        }
        return out;
    }

    constexpr std::string_view en = "# HUD\n"
                                     "hud.start = Start\n"
                                     "hud.quit  = Quit\n"
                                     "\n"
                                     "menu.title = Title\\nSecond line\n";
    constexpr std::string_view ja = "hud.start = はじめる\n"
                                    "menu.title = タイトル\n";

    // 元のアセットのフォルダ(project)の strings に en・ja の表。使っている所は project と project/src から探す
    struct strings_fixture : editor_host_fixture
    {
        strings_fixture()
            : editor_host_fixture( { .viewport = glm::vec2( 900.0f, 600.0f ),
                                     .interaction = { .keyboard_navigation = false, .gamepad_navigation = false } } )   // エディタと同じ
        {
            write( folder / "en.ntxt", en );
            write( folder / "ja.ntxt", ja );
        }
        ~strings_fixture() override { document.reset(); }

        editor::strings_document& open( std::vector<std::string> languages = { "en", "ja", "ko" } )
        {
            document = std::make_unique<editor::strings_document>(
                editor::strings_document_desc{ .host = host, .panel = "doc.1", .folder = folder, .languages = std::move( languages ), .drafts = &drafts,
                                               .usage = &usage } );
            frame();
            frame();
            return *document;
        }

        editor::editor_document* current_tab() override { return document.get(); }

        // タブ(開いていれば)の後に on_frame
        void process_tab( const editor::editor_frame& f ) override
        {
            editor_host_fixture::process_tab( f );
            if( on_frame )   // タブを通さないテスト(表示・入力フィールドだけ)
            {
                on_frame( f );
            }
        }

        void click_cell( const editor::strings_cell& at_cell )
        {
            const ui::node n = document->view().cell( at_cell );
            REQUIRE( n.valid() );
            frame( click_at( center( n ) ) );
            frame();
        }

        // 入力フィールドに書き替える(Enter は呼ぶ側)
        void retype( ui::text_field& field, std::string_view typed )
        {
            field.select_all();
            frame( typed.empty() ? with_key( at( glm::vec2( -10.0f ) ), platform::key::backspace ) : with_text( at( glm::vec2( -10.0f ) ), std::string( typed ) ) );
        }

        void key( platform::key k, bool shift = false )
        {
            platform::input_state s = with_key( at( glm::vec2( -10.0f ) ), k );
            if( shift )
            {
                for( platform::text_event& e : s.text_events )
                {
                    e.shift = true;
                }
            }
            frame( s );
            frame();
        }

        editor::strings_drafts drafts;
        temp_folder project{ "strings_document" };
        std::filesystem::path folder = project / "strings";
        editor::strings_usage usage{ project.path(), { project / "src" } };
        std::unique_ptr<editor::strings_document> document;
        std::function<void( const editor::editor_frame& )> on_frame;
    };
}

TEST_CASE( "ntxt_source: キーと文字の位置を持ち、変えた所だけ書き換える(コメント・空の行は残す)" )
{
    const std::string text( en );
    const editor::ntxt_source src = editor::ntxt_source::parse( text );
    REQUIRE( src.lines.size() == 3 );
    CHECK( src.keys() == std::vector<std::string>{ "hud.start", "hud.quit", "menu.title" } );
    REQUIRE( src.find( "menu.title" ) != nullptr );
    CHECK( src.find( "menu.title" )->value == "Title\nSecond line" );
    CHECK( src.find( "menu.title" )->number == 5 );
    CHECK( src.problem_count() == 0 );

    // 替える: 文字だけ(桁揃えは残す)。改行は \n
    CHECK( editor::ntxt_set( text, src, "hud.quit", "Exit\nnow" ) == "# HUD\nhud.start = Start\nhud.quit  = Exit\\nnow\n\nmenu.title = Title\\nSecond line\n" );
    // 足す: 同じ組の最後の行の後、無ければ最後
    CHECK( editor::ntxt_set( text, src, "hud.pause", "Pause" ) == "# HUD\nhud.start = Start\nhud.quit  = Quit\nhud.pause = Pause\n\nmenu.title = Title\\nSecond line\n" );
    CHECK( editor::ntxt_set( text, src, "credits", "C:\\" ) == std::string( en ) + "credits = C:\\\\\n" );
    // 消す・名前を変える
    CHECK( editor::ntxt_remove( text, src, "hud.quit" ) == "# HUD\nhud.start = Start\n\nmenu.title = Title\\nSecond line\n" );
    CHECK( editor::ntxt_rename( text, src, "hud.quit", "hud.exit" ) == "# HUD\nhud.start = Start\nhud.exit  = Quit\n\nmenu.title = Title\\nSecond line\n" );

    // 改行が \r\n のファイル・終わりに改行が無い・= の後に何も無い
    const std::string crlf = "a.x = 1\r\na.y =";
    const editor::ntxt_source c = editor::ntxt_source::parse( crlf );
    REQUIRE( c.find( "a.y" ) != nullptr );
    CHECK( c.find( "a.y" )->value.empty() );
    CHECK( editor::ntxt_set( crlf, c, "a.y", "2" ) == "a.x = 1\r\na.y = 2" );
    CHECK( editor::ntxt_set( crlf, c, "a.z", "3" ) == "a.x = 1\r\na.y =\r\na.z = 3" );
    CHECK( editor::ntxt_set( crlf, c, "b", "4" ) == "a.x = 1\r\na.y =\r\nb = 4\r\n" );

    // 書き間違い・同じキー(後が勝つ)
    const editor::ntxt_source bad = editor::ntxt_source::parse( "\xEF\xBB\xBFk = 1\nno equal\nk = 2\nbad key! = 3\n" );
    CHECK( bad.problem_count() == 3 );
    CHECK( bad.lines[ 1 ].problem == editor::ntxt_problem::not_key_value );
    CHECK( bad.lines[ 2 ].problem == editor::ntxt_problem::duplicate );
    CHECK( bad.lines[ 2 ].number == 3 );
    REQUIRE( bad.find( "k" ) != nullptr );
    CHECK( bad.find( "k" )->value == "2" );
    CHECK( bad.keys() == std::vector<std::string>{ "k" } );
    CHECK( editor::ntxt_remove( "k = 1\nx = 0\nk = 2\n", editor::ntxt_source::parse( "k = 1\nx = 0\nk = 2\n" ), "k" ) == "x = 0\n" );
}

TEST_CASE( "strings_drafts: パスを揃えて覚え、変わるたびに version が増える" )
{
    editor::strings_drafts drafts;
    const std::filesystem::path folder = std::filesystem::path( "a" ) / "strings";
    drafts.set( folder / "." / "ja.ntxt", "x = 1\n" );
    CHECK( drafts.version() == 1 );
    drafts.set( folder / "ja.ntxt", "x = 1\n" );   // 同じ
    CHECK( drafts.version() == 1 );
    REQUIRE( drafts.find( folder / "ja.ntxt" ) != nullptr );
    CHECK( *drafts.find( folder / "ja.ntxt" ) == "x = 1\n" );
    CHECK( drafts.files_in( folder / "" ) == std::vector<std::filesystem::path>{ folder / "ja.ntxt" } );
    drafts.erase( folder / "ja.ntxt" );
    CHECK( drafts.version() == 2 );
    CHECK( drafts.find( folder / "ja.ntxt" ) == nullptr );
    CHECK( editor::strings_folder_of( folder / "ja.ntxt" ) == folder );
    CHECK( editor::strings_folder_of( folder ) == folder );
}

TEST_CASE( "strings_table: 言語の順・索引・足しただけのキー。元に戻すの状態は文字と足しただけのキー" )
{
    const temp_folder temp( "strings_table" );
    const std::filesystem::path& folder = temp.path();
    write( folder / "en.ntxt", en );
    write( folder / "JA-jp.ntxt", "hud.start = はじめる\nbroken\n" );
    write( folder / "fr.ntxt", "hud.start = Commencer\n" );
    editor::strings_table t;
    t.load( folder, std::vector<std::string>{ "en", "ja-JP", "ko" } );
    CHECK( languages_of( t ) == std::vector<std::string>{ "en", "ja-JP", "ko", "fr" } );   // ゲームの言語、ほかのファイル
    CHECK( t.files()[ 1 ].path == folder / "JA-jp.ntxt" );                                // 言語タグとして比べる
    CHECK( t.find_language( "ja-jp" ) == std::optional<std::size_t>( 1 ) );
    CHECK( keys_of( t ) == std::vector<std::string>{ "hud.start", "hud.quit", "menu.title" } );
    CHECK( t.value( 1, "hud.start" ) == "はじめる" );
    CHECK( t.missing_count( 1 ) == 2 );
    CHECK( t.missing_count( 2 ) == 3 );
    CHECK( t.missing_total() == 2 + 3 + 2 );
    CHECK( t.problem_count() == 1 );
    CHECK( t.missing_somewhere( "hud.start" ) );   // ko に無い

    // 足しただけのキー: 並びの最後、訳を書くと外れる。最後の訳を消すと戻る
    const std::string before = t.state();
    CHECK( t.add_key( "hud.pause" ) );
    CHECK_FALSE( t.add_key( "hud.pause" ) );
    CHECK_FALSE( t.add_key( "bad key" ) );
    CHECK( t.pending( "hud.pause" ) );
    CHECK( t.missing_count( 0 ) == 1 );
    const std::string added = t.state();
    CHECK( t.set_value( 2, "hud.pause", "일시정지" ) );
    CHECK_FALSE( t.pending( "hud.pause" ) );
    CHECK( t.set_value( 2, "hud.pause", "" ) );
    CHECK( t.pending( "hud.pause" ) );
    CHECK( t.contains( "hud.pause" ) );

    // 元に戻す: 足しただけのキーも戻る(最初の訳を書いたのを戻すと、足しただけのキーに)
    t.restore( added );
    CHECK( t.pending( "hud.pause" ) );
    t.restore( before );
    CHECK_FALSE( t.contains( "hud.pause" ) );
    t.restore( "wrong" );   // 言語の並びが違う: 何もしない
    CHECK( keys_of( t ) == std::vector<std::string>{ "hud.start", "hud.quit", "menu.title" } );
    CHECK_FALSE( t.modified() );

    // 名前を変える・複製・消す(全部の言語)
    CHECK( t.rename_key( "hud.start", "hud.begin" ) );
    CHECK( t.value( 3, "hud.begin" ) == "Commencer" );
    CHECK_FALSE( t.rename_key( "hud.begin", "hud.quit" ) );
    CHECK( t.duplicate_key( "hud.begin" ) == std::optional<std::string>( "hud.begin_2" ) );
    CHECK( t.value( 1, "hud.begin_2" ) == "はじめる" );
    CHECK( t.remove_key( "hud.begin_2" ) );
    CHECK_FALSE( t.contains( "hud.begin_2" ) );
    CHECK( t.modified() );
    REQUIRE( t.save() );
    CHECK_FALSE( t.modified() );
    CHECK( read_text( folder / "fr.ntxt" ) == "hud.begin = Commencer\n" );
    CHECK_FALSE( std::filesystem::exists( folder / "ko.ntxt" ) );
}

TEST_CASE_FIXTURE( strings_fixture, "strings_document: 言語の所を押して直す。Enter で下へ、Tab で右へ、Esc でやめる。空にすると訳を消す" )
{
    editor::strings_document& d = open();
    CHECK( d.title() == texts( "localization.title" ) );
    CHECK( languages_of( d.table() ) == std::vector<std::string>{ "en", "ja", "ko" } );   // ko はファイルが無い
    CHECK( keys_of( d.table() ) == std::vector<std::string>{ "hud.start", "hud.quit", "menu.title" } );
    CHECK( d.table().missing_count( 0 ) == 0 );
    CHECK( d.table().missing_count( 1 ) == 1 );   // hud.quit
    CHECK( d.table().missing_count( 2 ) == 3 );
    CHECK( doc.has_class( d.view().cell( { "hud.quit", 1 } ), "lz-missing" ) );
    CHECK( d.status() == texts.format( "localization.status", 3, 3, 4, 0, 0 ) );

    // ja の hud.quit を押して書く → Enter で決めて下の行(menu.title)を直し始める
    click_cell( { "hud.quit", 1 } );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.quit", 1 } );
    REQUIRE( d.editor() != nullptr );
    CHECK( d.typing() );
    retype( *d.editor(), "やめる" );
    key( platform::key::enter );
    CHECK( d.table().value( 1, "hud.quit" ) == "やめる" );
    CHECK( d.table().files()[ 1 ].text == "hud.start = はじめる\nhud.quit = やめる\nmenu.title = タイトル\n" );
    CHECK_FALSE( doc.has_class( d.view().cell( { "hud.quit", 1 } ), "lz-missing" ) );
    REQUIRE( d.view().editing() == editor::strings_cell{ "menu.title", 1 } );
    CHECK( d.modified() );
    CHECK( d.history().undo_name() == texts.format( "undo.strings_set", "hud.quit" ) );
    // 保存していない文字は drafts に
    REQUIRE( drafts.find( folder / "ja.ntxt" ) != nullptr );
    CHECK( *drafts.find( folder / "ja.ntxt" ) == d.table().files()[ 1 ].text );
    CHECK( drafts.find( folder / "en.ntxt" ) == nullptr );

    // 改行は \n と書く。Tab で決めて右(ko)へ
    retype( *d.editor(), "題\\n二行目" );
    key( platform::key::tab );
    CHECK( d.table().value( 1, "menu.title" ) == "題\n二行目" );
    REQUIRE( d.view().editing() == editor::strings_cell{ "menu.title", 2 } );
    // Esc でやめる(書いたものは捨てる)
    retype( *d.editor(), "제목" );
    key( platform::key::escape );
    CHECK_FALSE( d.view().editing() );
    CHECK_FALSE( d.table().value( 2, "menu.title" ) );
    CHECK( d.view().selected() == editor::strings_cell{ "menu.title", 2 } );

    // 外を押すと決める
    click_cell( { "hud.start", 2 } );
    retype( *d.editor(), "시작" );
    click_cell( { "hud.start", 0 } );   // en の所を押す → ko を決めて en を直し始める
    CHECK( d.table().value( 2, "hud.start" ) == "시작" );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.start", 0 } );
    key( platform::key::escape );

    // 空にすると訳を消す(キーは残る)
    click_cell( { "hud.quit", 0 } );
    retype( *d.editor(), "" );
    key( platform::key::enter );
    key( platform::key::escape );
    CHECK_FALSE( d.table().value( 0, "hud.quit" ) );
    CHECK( d.table().files()[ 0 ].text.find( "hud.quit" ) == std::string::npos );
    CHECK( d.table().files()[ 0 ].text.find( "# HUD\n" ) == 0 );

    // 元に戻す(言語をまたいで 1 つずつ)
    d.history().undo();
    frame();
    CHECK( d.table().value( 0, "hud.quit" ) == "Quit" );
    d.history().undo();
    d.history().undo();
    d.history().undo();
    frame();
    CHECK_FALSE( d.table().value( 1, "hud.quit" ) );
    CHECK_FALSE( d.modified() );
    CHECK( drafts.find( folder / "ja.ntxt" ) == nullptr );
    d.history().redo();
    frame();
    CHECK( d.table().value( 1, "hud.quit" ) == "やめる" );

    // 保存: 変えたファイルだけ書く
    const std::string en_before = read_text( folder / "en.ntxt" );
    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( folder / "ja.ntxt" ) == d.table().files()[ 1 ].text );
    CHECK( read_text( folder / "en.ntxt" ) == en_before );
    CHECK_FALSE( std::filesystem::exists( folder / "ko.ntxt" ) );
    CHECK( drafts.find( folder / "ja.ntxt" ) == nullptr );
}

TEST_CASE_FIXTURE( strings_fixture, "strings_document: キーを足す・名前を変える・複製・消す。絞り込み・未訳だけ。無い言語のファイルは保存で作る" )
{
    editor::strings_document& d = open();

    // キーを書いて Enter で足す → 最初の言語を直し始める(訳を書くまではファイルに書かない)
    frame( click_at( center( d.new_key().box() ) ) );
    retype( d.new_key(), "hud.pause" );
    key( platform::key::enter );
    CHECK( keys_of( d.table() ).back() == "hud.pause" );
    CHECK( d.table().files()[ 0 ].text.find( "hud.pause" ) == std::string::npos );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.pause", 0 } );
    CHECK( d.new_key().text().empty() );
    retype( *d.editor(), "Pause" );
    key( platform::key::tab );
    retype( *d.editor(), "일시정지" );
    key( platform::key::escape );   // ja はやめる
    CHECK( d.table().files()[ 0 ].text == "# HUD\nhud.start = Start\nhud.quit  = Quit\nhud.pause = Pause\n\nmenu.title = Title\\nSecond line\n" );
    REQUIRE( d.view().editing() == std::nullopt );
    CHECK_FALSE( d.add_key( "bad key" ) );

    // 名前を変える(全部の言語の行。キーの所で F2)
    click_cell( { "hud.start", std::nullopt } );   // キーの所は押すと選ぶ(表がキーを受ける)
    CHECK( d.view().selected() == editor::strings_cell{ "hud.start", std::nullopt } );
    key( platform::key::f2 );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.start", std::nullopt } );
    retype( *d.editor(), "hud.begin" );
    key( platform::key::enter );
    frame();
    CHECK( d.table().value( 0, "hud.begin" ) == "Start" );
    CHECK( d.table().value( 1, "hud.begin" ) == "はじめる" );
    CHECK_FALSE( d.table().value( 0, "hud.start" ) );
    CHECK( d.view().selected() == editor::strings_cell{ "hud.begin", std::nullopt } );
    CHECK_FALSE( d.rename_key( "hud.begin", "hud.quit" ) );   // もうある

    // 右クリックのメニュー: 複製
    frame( right_click_at( center( d.view().cell( { "menu.title", std::nullopt } ) ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    frame( click_at( menu_row_center( d.menu(), menu_row_labeled( d.menu(), 0, texts( "localization.duplicate" ) ) ) ) );
    frame();
    CHECK( d.table().value( 0, "menu.title_2" ) == "Title\nSecond line" );
    CHECK( d.table().value( 1, "menu.title_2" ) == "タイトル" );

    // ↓ と Delete: キーの所ならキーを消す
    click_cell( { "menu.title", std::nullopt } );
    key( platform::key::down );
    CHECK( d.view().selected() == editor::strings_cell{ "menu.title_2", std::nullopt } );
    key( platform::key::delete_key );
    CHECK_FALSE( d.table().value( 0, "menu.title_2" ) );
    const std::vector<std::string> after = keys_of( d.table() );
    CHECK( std::ranges::find( after, "menu.title_2" ) == after.end() );

    // 絞り込み(キーと文字)・未訳だけ
    d.set_filter( "TITLE" );
    frame();
    CHECK( d.view().shown_keys() == std::vector<std::string>{ "menu.title" } );
    d.set_filter( "はじめ" );
    frame();
    CHECK( d.view().shown_keys() == std::vector<std::string>{ "hud.begin" } );
    d.set_filter( "" );
    frame( click_at( center( d.view().filter_button( editor::strings_filter::untranslated ) ) ) );
    frame();
    CHECK( d.view().filter_on( editor::strings_filter::untranslated ) );
    CHECK( d.view().shown_keys().size() == 4 );   // ko は全部が未訳
    d.view().set_filter_on( editor::strings_filter::untranslated, false );

    // 保存: 無い言語(ko)のファイルを作る
    d.set_value( 2, "hud.begin", "시작" );
    REQUIRE( d.save() );
    CHECK( read_text( folder / "ko.ntxt" ) == "hud.begin = 시작\n" );

    // 外で書き換えた・足したファイルを読み直す(直していない間)
    write( folder / "fr.ntxt", "hud.begin = Commencer\n" );
    std::filesystem::last_write_time( folder / "fr.ntxt", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK( languages_of( d.table() ) == std::vector<std::string>{ "en", "ja", "ko", "fr" } );
    CHECK( d.table().value( 3, "hud.begin" ) == "Commencer" );
}

TEST_CASE_FIXTURE( strings_fixture, "strings_document: reveal はその言語の列とキーの所を選び、キーがあれば直し始める(無ければ足す)" )
{
    editor::strings_document& d = open();
    d.reveal( folder / "ja.ntxt", "" );
    CHECK( d.view().selected() == editor::strings_cell{ "hud.start", 1 } );
    CHECK_FALSE( d.view().editing() );

    d.set_filter( "start" );
    frame();
    d.reveal( folder / "ko.ntxt", "menu.title" );   // 絞り込みを外して見せる
    frame();
    CHECK( d.filter().text().empty() );
    REQUIRE( d.view().editing() == editor::strings_cell{ "menu.title", 2 } );

    d.reveal( folder / "ja.ntxt", "hud.new" );
    frame();
    CHECK( keys_of( d.table() ).back() == "hud.new" );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.new", 1 } );
    retype( *d.editor(), "新しい" );
    key( platform::key::enter );
    CHECK( d.table().files()[ 1 ].text == "hud.start = はじめる\nhud.new = 新しい\nmenu.title = タイトル\n" );
}

TEST_CASE( "strings_table_view: スタイルシート(ローカライズのタブ全体)に書き間違いが無い" )
{
    ui::style_sheet sheet;
    const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( editor::strings_table_view::style_text() ), sheet, "test.nss" );
    CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
}

TEST_CASE( "strings_table: プレースホルダーを頼りの言語と比べる(無い・余分・書き間違い)" )
{
    const temp_folder temp( "strings_placeholder" );
    const std::filesystem::path& folder = temp.path();
    write( folder / "en.ntxt", "hello = Hi {name}, {count} new\nbad = Oops {x\nplain = Plain\n" );
    write( folder / "ja.ntxt", "hello = こんにちは {name} {extra}\nbad = おっと\nplain = そのまま {{}}\n" );
    editor::strings_table t;
    t.load( folder, std::vector<std::string>{ "en", "ja" } );
    CHECK( t.has_placeholder_issue( 0, "bad" ) );   // 閉じていない {
    CHECK_FALSE( t.has_placeholder_issue( 0, "hello" ) );
    CHECK( t.has_placeholder_issue( 1, "hello" ) );
    CHECK_FALSE( t.has_placeholder_issue( 1, "plain" ) );   // {{}} はそのもの
    CHECK( t.placeholder_issue_keys( 0 ) == 1 );
    CHECK( t.placeholder_issue_keys( 1 ) == 1 );
    CHECK( t.placeholder_issue_keys() == 2 );   // hello と bad(言語をまたいで 1 つ)
    using kind = editor::strings_table::placeholder_issue::kind;
    std::vector<std::string> found;
    for( const editor::strings_table::placeholder_issue& i : t.placeholder_issues() )
    {
        found.push_back( std::format( "{}:{}:{}:{}", i.language, i.key, static_cast<int>( i.what ), i.name ) );
    }
    CHECK( found == std::vector<std::string>{ std::format( "1:hello:{}:count", static_cast<int>( kind::missing ) ),
                                              std::format( "1:hello:{}:extra", static_cast<int>( kind::extra ) ),
                                              std::format( "0:bad:{}:", static_cast<int>( kind::error ) ) } );
    CHECK( t.placeholder_issues().back().error.what == ui::placeholder_error::kind::unclosed );
    CHECK( t.set_value( 1, "hello", "こんにちは {name}、{count} 件" ) );
    CHECK_FALSE( t.has_placeholder_issue( 1, "hello" ) );
}

TEST_CASE( "strings_usage: .nui の \"@キー\" と C++ の text( \"キー\" ) / format( \"キー\" を集め、変わったファイルだけ読み直す" )
{
    CHECK( editor::markup_string_keys( "<panel>\n  <text>@hud.start</text>\n  <text>@@at</text>\n  <text>@two words</text>\n  <text>@hud.quit</text>\n</panel>\n" ) ==
           std::vector<std::pair<std::string, u32>>{ { "hud.start", 2 }, { "hud.quit", 5 } } );
    // ウィジェットの見出し・プレースホルダー・選択肢のキーも
    CHECK( editor::markup_string_keys( "<number-field label=\"@speed\"/>\n<text-field placeholder=\"@name\"/>\n<dropdown><option>@low</option></dropdown>\n" ) ==
           std::vector<std::pair<std::string, u32>>{ { "speed", 1 }, { "name", 2 }, { "low", 3 } } );
    // ツールチップのキーも数える(文字の後)
    CHECK( editor::markup_string_keys( "<box tooltip=\"@hud.hint\"/>\n<text tooltip=\"@hud.more\">@hud.start</text>\n<box tooltip=\"plain\"/>\n" ) ==
           std::vector<std::pair<std::string, u32>>{ { "hud.hint", 1 }, { "hud.start", 2 }, { "hud.more", 2 } } );
    CHECK( editor::code_string_keys( "a = s.text( \"hud.a\" );\ndoc.set_text( n, \"no.no\" );\nb = s.format(\"hud.b\", {} );\nc = text( name );\nd = s.text( \"bad key\" );\ne = std::format( \"plain\" );\nf = text( \"free.call\" );\ng = p->text( \"hud.c\" );\n" ) ==
           std::vector<std::pair<std::string, u32>>{ { "hud.a", 1 }, { "hud.b", 3 }, { "hud.c", 8 } } );

    const temp_folder temp( "strings_usage" );
    const std::filesystem::path& root = temp.path();
    write( root / "assets" / "ui" / "main.nui", "<panel><text>@hud.start</text></panel>\n" );
    write( root / "src" / "game.cpp", "auto t = strings.text( \"hud.start\" );\n" );
    editor::strings_usage usage( root / "assets", { root / "src" } );
    CHECK( usage.refresh() );
    CHECK_FALSE( usage.refresh() );   // 変わっていない
    REQUIRE( usage.uses( "hud.start" ).size() == 2 );
    CHECK( usage.uses( "hud.start" )[ 0 ].file.filename() == "main.nui" );
    CHECK( usage.uses( "hud.start" )[ 1 ] == editor::string_key_use{ root / "src" / "game.cpp", 1 } );
    CHECK( usage.keys() == std::vector<std::string>{ "hud.start" } );

    const u64 version = usage.version();
    write( root / "assets" / "ui" / "main.nui", "<panel><text>@hud.quit</text></panel>\n" );
    std::filesystem::last_write_time( root / "assets" / "ui" / "main.nui", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    CHECK( usage.refresh() );
    CHECK( usage.version() == version + 1 );
    CHECK( usage.keys() == std::vector<std::string>{ "hud.quit", "hud.start" } );
    CHECK( usage.uses( "hud.start" ).size() == 1 );
    CHECK( remove_folder( root / "src" ) );
    CHECK( usage.refresh() );   // 消えたファイル
    CHECK_FALSE( usage.used( "hud.start" ) );
}

TEST_CASE( "strings_usage: 調べるのはジョブ。結果は receive() で取り込み、調べている間の頼みはまとめる" )
{
    const temp_folder temp( "strings_usage_jobs" );
    const std::filesystem::path& root = temp.path();
    write( root / "assets" / "ui" / "main.nui", "<panel><text>@hud.start</text></panel>\n" );
    write( root / "src" / "game.cpp", "auto t = strings.text( \"hud.quit\" );\n" );
    const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    editor::strings_usage usage( root / "assets", { root / "src" }, jobs.get() );
    CHECK_FALSE( usage.receive() );   // 頼んでいない
    usage.request();
    CHECK( usage.scanning() );
    usage.request();   // 調べている途中: まとめる
    usage.wait();
    CHECK_FALSE( usage.used( "hud.start" ) );   // 取り込むまでは前のまま
    CHECK( usage.receive() );
    CHECK_FALSE( usage.scanning() );
    CHECK( usage.keys() == std::vector<std::string>{ "hud.quit", "hud.start" } );
    const u64 version = usage.version();

    usage.request();   // 変わっていない
    usage.wait();
    CHECK_FALSE( usage.receive() );
    CHECK( usage.version() == version );

    write( root / "assets" / "ui" / "second.nui", "<panel><text>@menu.title</text></panel>\n" );   // 足した
    CHECK( usage.refresh() );
    CHECK( usage.used( "menu.title" ) );
    CHECK( usage.uses( "hud.start" ).size() == 1 );   // 読まなかったファイルの分も残る
    CHECK( remove_folder( root / "src" ) );
    usage.request();   // 頼んだまま壊しても待つ
    CHECK( usage.refresh() );
    CHECK_FALSE( usage.used( "hud.quit" ) );
    usage.request();
}

TEST_CASE_FIXTURE( strings_fixture, "strings_document: 使っている数・未使用・表に無いキー(訳を書くと入る)。切り替え。使っている所の .nui を開く。食い違いの枠" )
{
    write( project / "ui" / "main.nui", "<panel>\n  <text>@hud.start</text>\n  <text>@hud.new</text>\n</panel>\n" );
    write( project / "src" / "game.cpp", "s.text( \"menu.title\" );\ndoc.set_text( n, \"hud.quit\" );\ns.format( \"hud.start\", {} );\n" );
    write( folder / "ja.ntxt", "hud.start = はじめる {who}\nmenu.title = タイトル\n" );
    editor::strings_document& d = open( { "en", "ja" } );
    CHECK( usage.uses( "hud.start" ).size() == 2 );
    CHECK( d.view().shown_keys() == std::vector<std::string>{ "hud.new", "hud.start", "hud.quit", "menu.title" } );   // 表に無いキーが上
    CHECK( doc.has_class( d.view().cell( { "hud.quit", std::nullopt } ), "lz-unused" ) );   // set_text は数えない
    CHECK_FALSE( doc.has_class( d.view().cell( { "hud.start", std::nullopt } ), "lz-unused" ) );
    CHECK( shows_text( doc, d.view().cell( { "hud.start", std::nullopt } ), "2" ) );
    CHECK( doc.has_class( doc.parent( d.view().cell( { "hud.new", std::nullopt } ) ), "lz-unlisted" ) );
    CHECK( doc.has_class( d.view().cell( { "hud.start", 1 } ), "lz-issue" ) );   // {who} は en に無い
    CHECK( d.status() == texts.format( "localization.status", 3, 2, 1, 1, 0 ) );

    // 切り替え(押したもののどれか)
    d.view().set_filter_on( editor::strings_filter::unlisted, true );
    frame();
    CHECK( d.view().shown_keys() == std::vector<std::string>{ "hud.new" } );
    d.view().set_filter_on( editor::strings_filter::unused, true );
    frame();
    CHECK( d.view().shown_keys() == std::vector<std::string>{ "hud.new", "hud.quit" } );
    d.view().set_filter_on( editor::strings_filter::unlisted, false );
    d.view().set_filter_on( editor::strings_filter::unused, false );
    frame();

    // 表に無いキーに訳を書くと表に入る
    click_cell( { "hud.new", 1 } );
    REQUIRE( d.view().editing() == editor::strings_cell{ "hud.new", 1 } );
    retype( *d.editor(), "新しい" );
    key( platform::key::escape );
    CHECK_FALSE( d.table().contains( "hud.new" ) );
    click_cell( { "hud.new", 1 } );
    retype( *d.editor(), "新しい" );
    key( platform::key::tab );
    key( platform::key::escape );
    frame();
    CHECK( d.table().value( 1, "hud.new" ) == "新しい" );
    CHECK_FALSE( doc.has_class( doc.parent( d.view().cell( { "hud.new", std::nullopt } ) ), "lz-unlisted" ) );

    // 右クリック → 使っている所 → main.nui(UI レイアウトで開く)
    frame( right_click_at( center( d.view().cell( { "hud.start", std::nullopt } ) ) ) );
    REQUIRE( d.menu().is_open() );
    frame();
    frame();
    const ui::node sub = menu_row_labeled( d.menu(), 0, texts( "localization.uses" ) );
    REQUIRE( sub.valid() );
    const glm::vec2 sub_point = menu_row_center( d.menu(), sub );
    frame( click_at( sub_point ) );
    frame( at( sub_point ) );
    frame( at( sub_point ) );
    const ui::node item = menu_row_labeled( d.menu(), 1, "main.nui:2" );
    REQUIRE( item.valid() );
    frame( click_at( menu_row_center( d.menu(), item ) ) );
    frame();
    const std::optional<editor::document_link> link = d.take_link();
    REQUIRE( link );
    CHECK( link->asset_type == editor::ui_asset_type );
    CHECK( link->file == project / "ui" / "main.nui" );

    // .nui を書き換えると見直す(2 秒ごと)
    write( project / "ui" / "main.nui", "<panel><text>@hud.quit</text></panel>\n" );
    std::filesystem::last_write_time( project / "ui" / "main.nui", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 2.1f );
    frame();
    CHECK_FALSE( doc.has_class( d.view().cell( { "hud.quit", std::nullopt } ), "lz-unused" ) );
    CHECK( doc.has_class( d.view().cell( { "hud.new", std::nullopt } ), "lz-unused" ) );
}

TEST_CASE_FIXTURE( strings_fixture, "strings_table_view: 切り替えはどれかに当たる行。並びが同じなら所は作り直さない。入力フィールドの置き場。理由の帯はエディタの言葉" )
{
    write( folder / "ja.ntxt", "hud.start = はじめる {who}\nmenu.title = タイトル\nbroken\n" );
    write( project / "ui" / "main.nui", "<panel><text>@hud.start</text><text>@hud.new</text></panel>\n" );
    usage.refresh();
    editor::strings_table table;
    table.load( folder, std::vector<std::string>{ "en", "ja" } );
    const ui::node box = doc.create( view, editor::column_layout() );
    const ui::node bar = doc.create( box, editor::row_layout( 36.0f ) );
    editor::strings_table_view v( { .doc = doc, .texts = texts, .box = box, .bar = bar, .table = table, .usage = &usage } );
    v.reload();
    on_frame = [ & ]( const editor::editor_frame& ) { v.update(); };
    frame();
    using filter = editor::strings_filter;
    CHECK( v.shown_keys() == std::vector<std::string>{ "hud.new", "hud.start", "hud.quit", "menu.title" } );
    v.set_filter_on( filter::unlisted, true );
    v.set_filter_on( filter::unused, true );
    CHECK( v.shown_keys() == std::vector<std::string>{ "hud.new", "hud.quit", "menu.title" } );   // どれかに当たる
    v.clear_filters();
    v.set_text_filter( "タイトル" );
    CHECK( v.shown_keys() == std::vector<std::string>{ "menu.title" } );
    v.set_text_filter( "" );
    frame();

    // 理由の帯: 行の書き間違いと食い違い(エディタの言葉)
    CHECK( shows_text( doc, box, std::format( "ja.ntxt:3: {}", texts( "localization.problem_not_key_value" ) ) ) );
    CHECK( shows_text( doc, box, std::format( "ja: hud.start: {}", texts.format( "localization.issue_extra", "who", "en" ) ) ) );

    // 並びが同じ: 所の要素はそのまま、文字とマークだけ
    const ui::node quit_ja = v.cell( { "hud.quit", 1 } );
    CHECK( doc.has_class( quit_ja, "lz-missing" ) );
    REQUIRE( table.set_value( 1, "hud.quit", "やめる" ) );
    v.refresh();
    frame();
    CHECK( v.cell( { "hud.quit", 1 } ) == quit_ja );
    CHECK_FALSE( doc.has_class( quit_ja, "lz-missing" ) );
    CHECK( shows_text( doc, quit_ja, "やめる" ) );

    // 入力フィールドの置き場: 空けた所は refresh でも触らず、作り直しも待つ
    const ui::node place = v.begin_editing( { "menu.title", 1 } );
    REQUIRE( place.valid() );
    CHECK_FALSE( doc.first_child( place ).valid() );
    CHECK( v.selected() == editor::strings_cell{ "menu.title", 1 } );
    REQUIRE( table.add_key( "hud.extra" ) );   // 並びが変わる
    v.refresh();
    frame();
    CHECK( v.cell( { "menu.title", 1 } ) == place );   // 入力フィールドの間は作り直さない
    v.end_editing();
    CHECK( shows_text( doc, place, "タイトル" ) );
    frame();
    CHECK( v.cell( { "hud.extra", std::nullopt } ).valid() );   // 終わると作り直す
    CHECK( v.neighbor( { "menu.title", 1 }, editor::strings_move::down ) == editor::strings_cell{ "hud.extra", 1 } );
    CHECK( v.neighbor( { "menu.title", 0 }, editor::strings_move::previous ) == editor::strings_cell{ "menu.title", std::nullopt } );
    CHECK_FALSE( v.neighbor( { "menu.title", 1 }, editor::strings_move::next ) );
    on_frame = {};
}

TEST_CASE_FIXTURE( strings_fixture, "strings_cell_editor: Enter は決めて下へ、Tab は右・左、Esc はやめる、外を押すと決める。元と同じなら typed は無し" )
{
    const ui::node place = doc.create( view, editor::row_layout( 26.0f ) );
    editor::strings_cell_editor e( doc, input, &clipboard );
    std::optional<editor::strings_cell_editor::finished> done;
    on_frame = [ & ]( const editor::editor_frame& f ) {
        if( auto r = e.process( f ) )
        {
            done = std::move( r );
        }
    };
    const auto reopen = [ & ]( editor::strings_cell at, std::string shown ) {
        done.reset();
        e.open( place, at, std::move( shown ) );
        frame();
    };

    reopen( { "k", 1 }, "old" );
    REQUIRE( e.active() );
    CHECK( e.focused() );
    retype( *e.field(), "new" );
    key( platform::key::enter );
    REQUIRE( done );
    CHECK_FALSE( e.active() );
    CHECK( done->at == editor::strings_cell{ "k", 1 } );
    CHECK( done->typed == std::optional<std::string>( "new" ) );
    CHECK( done->then == std::optional<editor::strings_move>( editor::strings_move::down ) );

    reopen( { "k", std::nullopt }, "k" );   // キーの所の Enter は動かない
    key( platform::key::enter );
    REQUIRE( done );
    CHECK_FALSE( done->typed );   // 元と同じ
    CHECK_FALSE( done->then );

    reopen( { "k", 1 }, "old" );
    retype( *e.field(), "x" );
    key( platform::key::tab, true );
    REQUIRE( done );
    CHECK( done->then == std::optional<editor::strings_move>( editor::strings_move::previous ) );

    reopen( { "k", 1 }, "old" );
    retype( *e.field(), "x" );
    key( platform::key::escape );
    REQUIRE( done );
    CHECK_FALSE( done->typed );

    reopen( { "k", 1 }, "old" );
    retype( *e.field(), "y" );
    frame( click_at( glm::vec2( 800.0f, 500.0f ) ) );   // 外
    frame();
    REQUIRE( done );
    CHECK( done->outside );
    CHECK( done->typed == std::optional<std::string>( "y" ) );

    reopen( { "k", 1 }, "old" );
    retype( *e.field(), "z" );
    const std::optional<editor::strings_cell_editor::finished> closed = e.close( true );
    REQUIRE( closed );
    CHECK( closed->typed == std::optional<std::string>( "z" ) );
    CHECK_FALSE( e.close( true ) );
    on_frame = {};
}
