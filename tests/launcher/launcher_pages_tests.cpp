// ランチャーのページ(tools/launcher): 新しいプロジェクトの確認と頼み(create_page.h)、出力とビルドの数え方・結果・左の帯の点
// (build_output.h)、プロジェクトの一覧の空のときの頼みと最近のもの・IDE のボタン・検索と並べ方(projects_page.h)、設定のカード(settings_page.h)。ランチャーは Windows でだけビルドするので、
// ページはランチャーの外枠を使わずに、同じ要素の木(launcher_view.h)の上で確認する

#include "build_output.h"
#include "create_page.h"
#include "ne/project/project.h"
#include "launcher_texts.h"
#include "launcher_view.h"
#include "projects_page.h"
#include "settings_page.h"
#include "support/pointer_input.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/ui_root.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1100.0f, 900.0f );

    class fake_icons final : public launcher::icon_source
    {
    public:
        ui::image_content get( const std::filesystem::path& path, bool* ok ) override
        {
            if( ok != nullptr )
            {
                *ok = path.empty() || path.extension() == ".png";   // png だけ読めることにする
            }
            return {};
        }
        void keep_only( std::span<const std::filesystem::path> paths ) override { kept.assign( paths.begin(), paths.end() ); }
        std::vector<std::filesystem::path> kept;
    };

    class fake_job final : public launcher::build_job
    {
    public:
        bool finished() const noexcept override { return done; }
        bool succeeded() const noexcept override { return ok; }
        void stop() override { stopped = true; }
        std::vector<std::string> take_output() override { return std::exchange( lines, {} ); }
        std::vector<std::string> lines;
        bool done = false;
        bool ok = false;
        bool stopped = false;
    };

    // ランチャーと同じ要素の木・見た目・入力の振り分け(ページだけを置く)
    struct launcher_fixture
    {
        launcher_fixture()
            : localizer( doc, texts ), popup_localizer( root.popup_document(), texts ), markup( ui::parse_markup( launcher::launcher_markup(), "launcher.nui" ).markup )
        {
            launcher::add_launcher_texts( texts );
            texts.set_language( "ja" );
            ui::parse_style_sheet( launcher::launcher_style(), sheet, "launcher.nss" );
            doc.add_style_sheet( sheet );
            root.add_style_sheet( sheet );
            layer = root.add_layer( doc, input, { .order = 0, .default_focus = true } );
            view = markup.instantiate( doc, doc.root() );
            localizer.apply( doc.root() );
        }

        launcher::page_context context() { return { .doc = doc, .input = input, .markup = markup, .view = view, .localizer = localizer, .texts = texts }; }

        void frame( const platform::input_state& raw = at( glm::vec2( -10.0f ) ) )
        {
            root.begin_frame( raw, {}, 0.016f );
            input.process( root.input( layer ), {}, 0.016f );
            if( pages )
            {
                pages();
            }
            localizer.refresh();
            doc.update( size, scale, 0.016f );
            root.end_frame( size, scale );
        }
        void click( ui::node n )
        {
            REQUIRE( n );
            const ui::rect r = doc.bounds( n );
            frame( click_at( ( r.min + r.max ) * 0.5f ) );
            frame();
        }
        void show_only( std::string_view id )   // そのページだけを見せる(ランチャーの show() と同じ)
        {
            for( const std::string_view v : { "projects-view", "create-view", "settings-view" } )
            {
                doc.toggle_class( view.find( v ), "hidden", v != id );
            }
            frame();
            frame();
        }

        ui::text_system text;
        editor::text_catalog texts;
        ui::style_sheet sheet;
        ui::font_library fonts;   // 字の幅を測るテストが足す(doc より長く生きる)
        ui::document doc{ text };
        ui::interaction input{ doc, { .gamepad_navigation = false } };
        ui::ui_root root{ text };
        ui::ui_layer layer = ui::no_layer;
        ui::document_localizer localizer;
        ui::document_localizer popup_localizer;
        ui::markup markup;
        ui::markup_instance view;
        fake_icons icons;
        launcher::settings_store store;   // 設定(file が空なら保存しない)
        temp_folder temp{ "launcher_pages" };
        const std::filesystem::path folder = temp.path();
        glm::vec2 size = viewport;   // ウィンドウの大きさ
        float scale = 1.0f;          // UI の倍率(DPI)
        std::function<void()> pages;   // ページの process() など(入力は interaction から読む)
    };
}

TEST_CASE_FIXTURE( launcher_fixture, "create_page: 名前・置く場所・空でないフォルダを確認、作るフォルダを見せ、ダイアログは頼みで返す" )
{
    launcher::create_page page( context(), root, popup_localizer, icons, { "en" } );
    pages = [ & ]() { page.process(); };
    show_only( "create-view" );

    page.use_default_parent( folder );
    CHECK( page.validate() );
    CHECK( page.new_folder() == folder / "my_game" );
    CHECK( doc.text( page.node( "preview" ) ).find( "my_game" ) != std::string::npos );

    page.name_field().set_text( "" );
    CHECK_FALSE( page.validate() );
    CHECK( doc.text( page.node( "name-error" ) ) == texts( "create.error_name_empty" ) );
    page.name_field().set_text( "bad name!" );
    CHECK_FALSE( page.validate() );
    CHECK( doc.text( page.node( "name-error" ) ) == texts( "create.error_name_chars" ) );
    page.name_field().set_text( "game" );
    std::filesystem::create_directories( folder / "game" );
    std::ofstream( folder / "game" / "x.txt" ) << "x";
    CHECK_FALSE( page.validate() );
    CHECK( doc.text( page.node( "name-error" ) ) == texts( "create.error_not_empty" ) );
    page.name_field().set_text( "game2" );
    CHECK( page.validate() );

    // 読めない画像は作れない。既定に戻すと作れる
    page.set_icon( "icon.bmp" );
    CHECK_FALSE( page.validate() );
    CHECK( doc.text( page.node( "icon-error" ) ) == texts( "create.icon_error" ) );
    page.set_icon( {} );
    CHECK( page.validate() );

    // 「選択…」は今の場所を付けた頼み。選んだ場所にすると、設定の既定で上書きしない
    frame();
    frame( click_at( ( doc.bounds( page.node( "choose" ) ).min + doc.bounds( page.node( "choose" ) ).max ) * 0.5f ) );
    REQUIRE( page.requests().size() == 1 );
    CHECK( ( page.requests()[ 0 ].action == launcher::create_action::choose_parent ) );
    CHECK( page.requests()[ 0 ].folder == folder );
    page.set_parent( folder / "other" );
    page.use_default_parent( folder );
    CHECK( page.new_folder() == folder / "other" / "game2" );
}

TEST_CASE_FIXTURE( launcher_fixture, "create_page: 追加モジュールは押すたびに選ぶ・外す。一緒に要るものは一緒に選び・外し、作るとプロジェクトに入る" )
{
    launcher::create_page page( context(), root, popup_localizer, icons, { "en" } );
    pages = [ & ]() { page.process(); };
    size = glm::vec2( 1200.0f, 2400.0f );   // ページ全体が見える(スクロールしないで押せる)
    auto font = ui::font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( font );
    fonts.add( "body", font.value() );
    doc.set_fonts( fonts );   // 字の幅を測る
    show_only( "create-view" );
    const auto selected = [ & ]( std::string_view id ) { return ( doc.state( page.node( std::format( "module-{}", id ) ) ) & ui::state_bit::selected ) != 0; };

    for( const project::module_option& option : project::module_options() )   // 表のどれにも選ぶ所とテキストがある
    {
        CAPTURE( option.id );
        CHECK( page.node( std::format( "module-{}", option.id ) ) );
        CHECK( texts.contains( "ja", std::format( "create.module_{}", option.id ) ) );
        CHECK( texts.contains( "en", std::format( "create.module_{}_hint", option.id ) ) );
        CHECK_FALSE( selected( option.id ) );
    }
    CHECK( page.modules().empty() );

    // 説明はカードの中に収まる(狭ければ折り返す。途中で切らない)
    for( const project::module_option& option : project::module_options() )
    {
        CAPTURE( option.id );
        const ui::node card = page.node( std::format( "module-{}", option.id ) );
        const ui::rect outer = doc.bounds( card );
        for( ui::node child = doc.first_child( card ); child; child = doc.next_sibling( child ) )
        {
            for( ui::node part = doc.first_child( child ); part; part = doc.next_sibling( part ) )
            {
                const ui::rect inner = doc.bounds( part );
                if( const ui::text_layout* layout = doc.text_layout_of( part ) )   // 字は要素の幅に収まる(はみ出して切られない)
                {
                    for( const ui::text_line& line : layout->lines() )
                    {
                        CHECK( line.width <= inner.width() + 0.5f );
                    }
                }
                CHECK( inner.max.x <= outer.max.x + 0.5f );
                CHECK( inner.max.y <= outer.max.y + 0.5f );
            }
        }
    }

    click( page.node( "module-nav" ) );   // 物理も選ぶ
    CHECK( page.modules() == std::vector<std::string>{ "physics", "nav" } );
    CHECK( selected( "physics" ) );
    CHECK( selected( "nav" ) );
    click( page.node( "module-animation" ) );
    CHECK( page.modules() == std::vector<std::string>{ "animation", "physics", "nav" } );   // 表の順
    click( page.node( "module-physics" ) );   // それを要るナビゲーションも外す
    CHECK( page.modules() == std::vector<std::string>{ "animation" } );
    CHECK_FALSE( selected( "nav" ) );
    click( page.node( "module-animation" ) );
    CHECK( page.modules().empty() );
    page.toggle_module( "unknown" );
    CHECK( page.modules().empty() );
}

TEST_CASE_FIXTURE( launcher_fixture, "build_output: ビルドの出力を数え、進み具合と結果を出す。ほかのページで終われば左の帯に点を残す" )
{
    launcher::build_output output( context(), []( std::string_view ) { return true; } );
    auto fake = std::make_unique<fake_job>();
    fake_job& running = *fake;
    output.start( std::move( fake ), "game(Debug)" );
    running.lines = { "[1/4] Building CXX object a.cpp", "a.cpp(3): warning C4100: unused", "b.cpp(9): error C2065: undeclared" };
    output.update( 0.016f );
    output.refresh();
    CHECK( output.building() );
    CHECK( output.warnings() == 1 );
    CHECK( output.errors() == 1 );
    CHECK( doc.text( output.node( "status" ) ) == texts.format( "status.building", "game(Debug)" ) );
    CHECK( doc.text( output.node( "progress-label" ) ) == "1 / 4" );
    CHECK_FALSE( doc.has_class( output.node( "stop" ), "hidden" ) );

    output.set_visible( false );   // ほかのページへ
    running.lines = { "FAILED: build" };
    running.done = true;
    output.update( 0.016f );
    output.refresh();
    CHECK_FALSE( output.building() );
    CHECK( output.result_unseen() );
    CHECK( ( output.log().last()->kind == launcher::log_kind::error ) );
    CHECK( doc.text( output.node( "status" ) ) == texts.format( "status.failed", "FAILED: build" ) );
    CHECK_FALSE( doc.has_class( output.node( "nav-status" ), "hidden" ) );
    CHECK( doc.has_class( output.node( "nav-status" ), "failed" ) );
    output.set_visible( true );    // 一覧で見た
    output.refresh();
    CHECK_FALSE( output.result_unseen() );
    CHECK( doc.has_class( output.node( "nav-status" ), "hidden" ) );

    // 次のビルドで数え直す
    output.start( std::make_unique<fake_job>(), "game(Release)" );
    CHECK( output.warnings() == 0 );
    CHECK( output.errors() == 0 );
}

TEST_CASE_FIXTURE( launcher_fixture, "build_output: 止める・件数で絞り込む・コピー・消す" )
{
    std::string copied;
    launcher::build_output output( context(), [ & ]( std::string_view lines ) {
        copied = std::string( lines );
        return true;
    } );
    pages = [ & ]() {
        output.process();
        output.refresh();
    };
    auto fake = std::make_unique<fake_job>();
    fake_job& running = *fake;
    output.start( std::move( fake ), "game(Debug)" );
    running.lines = { "a.cpp(3): warning C4100: unused", "ok line" };
    output.update( 0.016f );
    show_only( "projects-view" );

    click( output.node( "stop" ) );
    CHECK( running.stopped );
    click( output.node( "warning-filter" ) );
    CHECK( ( output.log().filter() == launcher::log_filter::warnings ) );
    CHECK( output.log().visible_count() == 1 );
    click( output.node( "copy-log" ) );
    CHECK( copied == "a.cpp(3): warning C4100: unused" );
    CHECK( doc.text( output.node( "copy-label" ) ) == texts( "output.copied" ) );
    click( output.node( "warning-filter" ) );   // もう一度で全部
    CHECK( output.log().visible_count() == 2 );
    click( output.node( "clear-log" ) );
    CHECK( output.log().empty() );
    CHECK( output.warnings() == 0 );
}

TEST_CASE_FIXTURE( launcher_fixture, "projects_page: 空なら案内の 2 つのボタンを頼みで返し、開けないフォルダは最近のものに残してもカードにしない" )
{
    launcher::projects_page page( context(), store, icons, folder / "recent_projects.txt" );
    pages = [ & ]() { page.process( false ); };
    show_only( "projects-view" );
    CHECK( page.card_count() == 0 );
    CHECK_FALSE( doc.has_class( view.find( "empty" ), "hidden" ) );
    CHECK( doc.has_class( view.find( "projects-tools" ), "hidden" ) );   // 検索フィールドは出さない

    click( view.find( "empty-create" ) );
    std::vector<launcher::projects_action> seen;
    pages = [ & ]() {
        page.process( false );
        for( const launcher::projects_request& r : page.requests() )
        {
            seen.push_back( r.action );
        }
    };
    click( view.find( "empty-create" ) );
    click( view.find( "empty-open" ) );
    CHECK( seen == std::vector{ launcher::projects_action::create, launcher::projects_action::open_existing } );

    page.remember( folder / "missing" );
    CHECK( page.recent() == std::vector{ folder / "missing" } );
    CHECK( page.card_count() == 0 );
    CHECK( page.icons_changed() );
    CHECK( page.icons_in_use().empty() );

    // 読み直しても同じ(ファイルに残した)
    launcher::projects_page again( context(), store, icons, folder / "recent_projects.txt" );
    CHECK( again.recent() == std::vector{ folder / "missing" } );
}

TEST_CASE_FIXTURE( launcher_fixture, "projects_page: IDE のボタンは設定のコードエディタの名前を出し、ビルド中でも押せて頼みを返す。ボタンはカードに収まる" )
{
    const std::filesystem::path game = folder / "game";
    std::filesystem::create_directories( game );
    std::ofstream( game / project::project_file_name ) << "name = game\nengine_version = 0.0.0\nlanguages = ja\n";
    launcher::projects_page page( context(), store, icons, {} );
    page.remember( game );
    REQUIRE( page.card_count() == 1 );

    editor::user_settings& settings = store.values;
    std::vector<launcher::projects_request> seen;
    pages = [ & ]() {
        page.process( true );   // ビルド中
        seen.insert( seen.end(), page.requests().begin(), page.requests().end() );
        page.refresh( true );
    };
    show_only( "projects-view" );
    const ui::node label = page.card_button( 0, "ide-label" );
    CHECK( doc.text( label ) == texts.format( "card.ide", "Visual Studio" ) );
    settings.ide = editor::code_editor::vscode;
    frame();
    CHECK( doc.text( label ) == texts.format( "card.ide", "VS Code" ) );
    // ボタンはカードに収まる(狭くすると折り返す。ボタンは縮めない)
    const auto fits = [ & ] {
        const ui::rect card = doc.bounds( page.card_button( 0, "card" ) );
        for( const std::string_view id : { "run", "editor", "build", "ide", "remove" } )
        {
            const ui::rect button = doc.bounds( page.card_button( 0, id ) );
            if( button.max.x > card.max.x || button.max.y > card.max.y )
            {
                return false;
            }
        }
        return true;
    };
    CHECK( fits() );
    const float wide = doc.bounds( page.card_button( 0, "ide" ) ).max.x - doc.bounds( page.card_button( 0, "ide" ) ).min.x;
    size = { 560.0f, 900.0f };
    frame();
    frame();
    CHECK( fits() );
    CHECK( doc.bounds( page.card_button( 0, "remove" ) ).min.y > doc.bounds( page.card_button( 0, "run" ) ).max.y );   // 次の行へ
    CHECK( doc.bounds( page.card_button( 0, "ide" ) ).max.x - doc.bounds( page.card_button( 0, "ide" ) ).min.x == doctest::Approx( wide ) );
    size = viewport;
    frame();

    click( page.card_button( 0, "ide" ) );
    REQUIRE( seen.size() == 1 );
    CHECK( seen.front().action == launcher::projects_action::open_in_ide );
    CHECK( seen.front().project->folder == game );
    CHECK( launcher::to_ide( settings.ide ) == project::ide::vscode );
}

TEST_CASE_FIXTURE( launcher_fixture, "projects_page: 検索フィールドで名前とパスを絞り込み(大文字と小文字は区別しない)、並べ方は設定に合わせ、選ぶと設定を変えて保存する" )
{
    launcher::projects_page page( context(), store, icons, {} );
    for( const char* name : { "zeta", "Alpha", "beta_game" } )   // 最後に足したものが先頭(最近使った順)
    {
        std::filesystem::create_directories( folder / name );
        std::ofstream( folder / name / project::project_file_name ) << "name = " << name << "\nengine_version = 0.0.0\n";
        page.remember( folder / name );
    }
    store.file = folder / "settings.txt";
    editor::user_settings& settings = store.values;
    pages = [ & ]() {
        page.process( false );
        page.refresh( false );
    };
    show_only( "projects-view" );
    CHECK_FALSE( doc.has_class( view.find( "projects-tools" ), "hidden" ) );
    CHECK( page.shown_names() == std::vector<std::string>{ "beta_game", "Alpha", "zeta" } );
    // 並べ方の選択肢は縮めず 1 行(検索フィールドと同じ高さ)。狭くしても同じ。字の幅を測るので字形を入れる(倍率 1.25 の画面で)
    auto font = ui::font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( font.has_value() );
    fonts.add( "body", font.value() );
    doc.set_fonts( fonts );
    scale = 1.25f;
    for( const float width : { 1100.0f, 640.0f } )
    {
        size = { width, 900.0f };
        frame();
        frame();
        const ui::rect field = doc.bounds( page.search().box() );
        const ui::rect order = doc.bounds( view.find( "order-choices" ) );
        CHECK( order.max.y - order.min.y == doctest::Approx( field.max.y - field.min.y ) );
        for( ui::node choice = doc.first_child( view.find( "order-choices" ) ); choice.valid(); choice = doc.next_sibling( choice ) )
        {
            const ui::rect label = doc.bounds( doc.first_child( choice ) );
            CHECK( label.max.y - label.min.y < 30.0f * scale );   // 1 行(12px の字の行の高さは 20px。折り返せば 40px 以上)
        }
    }
    size = viewport;
    scale = 1.0f;

    settings.order = editor::project_order::name;
    frame();
    CHECK( page.shown_names() == std::vector<std::string>{ "Alpha", "beta_game", "zeta" } );
    CHECK( doc.bounds( page.card_button( 0, "card" ) ).min.y < doc.bounds( page.card_button( 2, "card" ) ).min.y );   // m_cards は最近使った順: 0 = beta_game, 2 = zeta

    // 打つと絞り込む
    click( page.search().box() );
    const auto type = [ & ]( std::string typed ) {
        platform::input_state in = at( glm::vec2( -10.0f ) );
        in.text_events.push_back( { .type = platform::text_event::kind::text, .text = std::move( typed ) } );
        frame( in );
        frame();
    };
    type( "A" );   // 大文字でも alpha と beta_game と zeta(パスの "ne_launcher_pages_tests" にも a がある)を探す
    CHECK( page.shown_names().size() == 3 );
    type( "lph" );
    CHECK( page.shown_names() == std::vector<std::string>{ "Alpha" } );
    CHECK( doc.has_class( page.card_button( 0, "card" ), "hidden" ) );   // beta_game は隠す
    CHECK( doc.has_class( view.find( "no-match" ), "hidden" ) );
    type( "x" );
    CHECK( page.shown_names().empty() );
    CHECK_FALSE( doc.has_class( view.find( "no-match" ), "hidden" ) );
    CHECK( doc.text( view.find( "no-match" ) ) == texts.format( "projects.no_match", "Alphx" ) );

    // 並べ方を押すと設定を変えて保存する
    const ui::node choices = view.find( "order-choices" );
    click( doc.first_child( choices ) );
    CHECK( settings.order == editor::project_order::recent );
    CHECK( editor::load_user_settings( store.file ).order == editor::project_order::recent );
    CHECK( page.shown_names().empty() );   // 検索(Alphx)はそのまま

    CHECK( launcher::matches_search( { .folder = "C:/games/Space", .name = "x" }, "  space " ) );   // 前後の空白は無視、パスも見る
    CHECK_FALSE( launcher::matches_search( { .folder = "C:/games/x", .name = "x" }, "y" ) );
}

TEST_CASE_FIXTURE( launcher_fixture, "settings_page: カードに収まり、IDE を探した結果を出し、選ぶと保存して行にマークを少し出す" )
{
    auto font = ui::font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( font.has_value() );
    fonts.add( "body", font.value() );
    doc.set_fonts( fonts );

    const std::filesystem::path file = folder / "settings.txt";
    store.file = file;
    editor::user_settings& settings = store.values;
    std::vector<std::filesystem::path> asked;
    launcher::settings_page page( context(), store, [ & ]( std::string_view, const std::filesystem::path& ) -> std::optional<std::filesystem::path> {
        asked.push_back( folder );
        return folder / "games";
    } );
    pages = [ & ]() { page.process(); };
    show_only( "settings-view" );
    const ui::node vs = view.find( "ide-visual-studio" );
    const ui::node code = view.find( "ide-vscode" );
    CHECK( ( doc.state( vs ) & ui::state_bit::selected ) != 0 );
    CHECK( ( doc.state( code ) & ui::state_bit::selected ) == 0 );

    // 探し終えるまで「探しています…」、終われば見つかったか(Windows でなければ見つからない)
    for( int i = 0; i < 500 && !page.ides_found(); ++i )
    {
        std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
        frame();
    }
    REQUIRE( page.ides_found() );
    frame();
#if !defined( _WIN32 )
    CHECK( doc.text( view.find( "ide-vscode-status" ) ) == texts( "settings.ide_missing" ) );
    CHECK( doc.has_class( view.find( "ide-vscode-status" ), "missing" ) );
#endif

    // 選ぶと保存し、その行にマークを出して、しばらくすると消す
    click( code );
    CHECK( settings.ide == editor::code_editor::vscode );
    CHECK( editor::load_user_settings( file ).ide == editor::code_editor::vscode );
    CHECK( ( doc.state( code ) & ui::state_bit::selected ) != 0 );
    CHECK( doc.has_class( view.find( "saved-ide" ), "shown" ) );
    CHECK_FALSE( doc.has_class( view.find( "saved-scale" ), "shown" ) );
    for( int i = 0; i < 90; ++i )
    {
        frame();
    }
    CHECK_FALSE( doc.has_class( view.find( "saved-ide" ), "shown" ) );

    click( view.find( "folder-choose" ) );
    CHECK( asked.size() == 1 );
    CHECK( settings.project_folder == folder / "games" );
    CHECK( doc.has_class( view.find( "saved-folder" ), "shown" ) );

    // 狭くしても、選択肢と IDE の選択肢はカードに収まる(倍率 1.25)
    scale = 1.25f;
    for( const float width : { 1100.0f, 720.0f } )
    {
        size = { width, 900.0f };
        frame();
        frame();
        for( const std::string_view id : { "language-choices", "scale-choices", "ide-visual-studio", "ide-vscode", "folder-choose" } )
        {
            CAPTURE( id );
            CAPTURE( width );
            ui::node owner = view.find( id );
            while( owner.valid() && !doc.has_class( owner, "settings-card" ) )
            {
                owner = doc.parent( owner );
            }
            REQUIRE( owner.valid() );
            const ui::rect card = doc.bounds( owner );
            const ui::rect r = doc.bounds( view.find( id ) );
            CHECK( r.max.x <= card.max.x + 0.5f );
            CHECK( r.min.x >= card.min.x - 0.5f );
        }
        CHECK( doc.bounds( vs ).max.x <= doc.bounds( code ).min.x );   // 横に並ぶ
    }
    size = viewport;
    scale = 1.0f;
}

TEST_CASE_FIXTURE( launcher_fixture, "launcher_view: ページは出てきたとき(アニメーションをやり直したとき)少し下から浮かび上がり、0.22 秒で終わる" )
{
    // スタイルの読み間違いが無い(page-in の @keyframes も)
    ui::style_sheet parsed;
    CHECK( ui::parse_style_sheet( launcher::launcher_style(), parsed, "launcher.nss" ).errors == 0 );

    show_only( "settings-view" );
    const ui::node page = view.find( "settings-view" );
    for( int i = 0; i < 30; ++i )   // 作ったときに始まったものを終わらせる
    {
        frame();
    }
    CHECK( doc.animation_finished( page ) );

    doc.restart_animations( page );   // ランチャーの show() が、切り替えて出てきたページにする
    frame();
    frame();
    CHECK_FALSE( doc.animation_finished( page ) );
    CHECK( doc.animating() );
    for( int i = 0; i < 20; ++i )   // 0.016 秒 × 20 > 0.22 秒
    {
        frame();
    }
    CHECK( doc.animation_finished( page ) );
}
