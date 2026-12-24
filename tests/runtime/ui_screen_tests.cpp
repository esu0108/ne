// 画面の UI(engine/include/ne/app/ui_screen.h): .nui を読んで <stylesheet src> をアセットの一覧から引き、asset_reloader があれば読み直す

#include "ne/app/application.h"
#include "ne/app/asset_reloader.h"
#include "ne/app/input_focus.h"
#include "ne/app/ui_screen.h"
#include "ne/app/ui_strings.h"
#include "ne/ui/string_table.h"
#include "ne/ui/widgets.h"
#include "ne/job/job.h"
#include "ne/render/gpu_texture.h"
#include "ne/ui/render_feature.h"
#include "support/fake_rhi.h"
#include "support/pointer_input.h"
#include "support/ui_input.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <thread>

using namespace ne;

namespace
{
    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    std::string nui( std::string_view extra = {} )
    {
        return std::format( "<stylesheet src=\"../style/main.nss\"/>\n<panel id=\"hud\" class=\"hud\"><text id=\"title\">題</text>{}</panel>\n", extra );
    }
    std::string nss( int width ) { return std::format( ".hud {{ width: {}px; height: 50px; background: #ff0000; }}\n", width ); }

    // 変換済みのアセット(ui/main.nui と style/main.nss)と、元のファイルのフォルダ
    struct screen_assets
    {
        screen_assets()
        {
            write( cooked.path() / "1.nui", nui() );
            write( cooked.path() / "2.nss", nss( 320 ) );
            write( cooked.path() / "asset_manifest.txt", std::format( "{}\tui\t1.nui\tui/main.nui\n{}\tstyle\t2.nss\tstyle/main.nss\n",
                                                                       guid{ 0, 1 }.to_string(), guid{ 0, 2 }.to_string() ) );
            write( sources.path() / "ui" / "main.nui", nui() );
            write( sources.path() / "style" / "main.nss", nss( 200 ) );
            database = asset::asset_database::load( cooked.path() ).value();
        }

        test::temp_folder cooked;
        test::temp_folder sources;
        asset::asset_database database;
    };

    // エディタの source_reloader の代わり: 元のファイルを読ませ、知らせるのはテストが fire() で
    class fake_reloader final : public app::asset_reloader
    {
    public:
        explicit fake_reloader( std::filesystem::path root ) : m_root( std::move( root ) ) {}

        std::filesystem::path file_of( const asset::asset_entry& entry ) const override { return m_root / entry.source; }
        u64 watch( const asset::asset_entry& entry, changed_function changed ) override
        {
            m_watches[ m_next ] = { entry.source, std::move( changed ) };
            return m_next++;
        }
        void unwatch( u64 id ) noexcept override { m_watches.erase( id ); }

        void fire( std::string_view source )
        {
            for( auto& [ id, w ] : m_watches )
            {
                if( w.first == source )
                {
                    w.second();
                }
            }
        }
        std::size_t watching() const noexcept { return m_watches.size(); }

    private:
        std::filesystem::path m_root;
        std::map<u64, std::pair<std::string, changed_function>> m_watches;
        u64 m_next = 1;
    };

    float hud_width( app::ui_screen& screen )
    {
        screen.layout( glm::vec2( 800.0f, 600.0f ), 1.0f, 0.0f );
        return screen.doc().bounds( screen.find( "hud" ) ).width();
    }
}

TEST_CASE( "ui::resolve_stylesheet: .nui の名前からの相対を解く" )
{
    CHECK( ui::resolve_stylesheet( "ui/main.nui", "main.nss" ) == "ui/main.nss" );
    CHECK( ui::resolve_stylesheet( "ui/main.nui", "../style/a.nss" ) == "style/a.nss" );
    CHECK( ui::resolve_stylesheet( "main.nui", "./a.nss" ) == "a.nss" );
}

TEST_CASE( "ui_screen: asset_reloader が無ければ(実行ファイル)変換済みのファイルを読み、<stylesheet src> をアセットの一覧から引く" )
{
    screen_assets a;
    auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui" } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    CHECK( s.find( "title" ).valid() );
    CHECK( hud_width( s ) == doctest::Approx( 320.0f ) );   // 変換済みの .nss
    CHECK_FALSE( s.apply_reloads() );
    CHECK( !s.paint( 0 ).empty() );

    CHECK_FALSE( app::ui_screen::create( { .assets = a.database, .source = "ui/none.nui" } ) );
}

TEST_CASE( "ui_screen: asset_reloader があれば元のファイルを読む。.nss は見た目だけ、.nui は作り直して on_rebuild。書き間違いの .nui は前のまま" )
{
    screen_assets a;
    fake_reloader reloader( a.sources.path() );
    {
        auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui", .reloader = &reloader } );
        REQUIRE( screen );
        app::ui_screen& s = *screen.value();
        CHECK( reloader.watching() == 2 );
        CHECK( hud_width( s ) == doctest::Approx( 200.0f ) );   // 元の .nss
        int rebuilt = 0;
        s.on_rebuild( [ & ] { ++rebuilt; } );
        const ui::node title = s.find( "title" );

        // .nss: 要素はそのまま
        write( a.sources.path() / "style" / "main.nss", nss( 250 ) );
        reloader.fire( "style/main.nss" );
        CHECK_FALSE( s.apply_reloads() );
        CHECK( hud_width( s ) == doctest::Approx( 250.0f ) );
        CHECK( s.find( "title" ) == title );
        CHECK( rebuilt == 0 );

        // .nui: 作り直す
        write( a.sources.path() / "ui" / "main.nui", nui( "<text id=\"extra\">足した</text>" ) );
        reloader.fire( "ui/main.nui" );
        CHECK( s.apply_reloads() );
        CHECK( rebuilt == 1 );
        CHECK( s.find( "extra" ).valid() );
        CHECK( hud_width( s ) == doctest::Approx( 250.0f ) );
        CHECK( reloader.watching() == 2 );

        // 書き間違い: 前のまま
        write( a.sources.path() / "ui" / "main.nui", "<panel id=\"hud\"><text>閉じない" );
        reloader.fire( "ui/main.nui" );
        CHECK_FALSE( s.apply_reloads() );
        CHECK( rebuilt == 1 );
        CHECK( s.find( "extra" ).valid() );

        // <stylesheet> を外す
        write( a.sources.path() / "ui" / "main.nui", "<panel id=\"hud\" class=\"hud\"/>" );
        reloader.fire( "ui/main.nui" );
        CHECK( s.apply_reloads() );
        CHECK( reloader.watching() == 1 );   // .nss の監視は外れた
        CHECK( hud_width( s ) != doctest::Approx( 250.0f ) );   // 規則が無い
    }
    CHECK( reloader.watching() == 0 );   // 壊すと外す
}

TEST_CASE( "ui_screen: process() で入力を受けて clicked() で id を聞く。UI の上のポインタはゲームに渡らない。draw() は ui_overlay を入れ、extra で描き足す" )
{
    screen_assets a;
    auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui" } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    app::input_focus focus;
    app::frame_packet packet;
    bool game_pointer = true;
    const auto frame = [ & ]( const platform::input_state& input, bool add_extra = false ) {
        focus.begin_frame( input );
        app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        s.process( f );
        const bool clicked = s.clicked( "hud" );
        game_pointer = focus.pointer_free();
        if( add_extra )
        {
            s.draw( f, 1.0f, []( ui::draw_list& list ) { list.add_box( ui::rect{ glm::vec2( 700.0f ), glm::vec2( 710.0f ) }, { .fill = ui::color::rgba( 0xFFFFFFFF ) } ); } );
        }
        else
        {
            s.draw( f, 1.0f );
        }
        return clicked;
    };

    CHECK_FALSE( frame( test::at( glm::vec2( 600.0f, 500.0f ) ) ) );   // 1 フレーム目で並ぶ
    CHECK( game_pointer );   // 何も無い所はゲームへ
    REQUIRE( packet.parameters.get<ui::ui_overlay>().list != nullptr );
    const std::size_t drawn = packet.parameters.get<ui::ui_overlay>().list->primitives().size();

    const ui::rect hud = s.doc().bounds( s.find( "hud" ) );
    const glm::vec2 center = ( hud.min + hud.max ) * 0.5f;
    CHECK( frame( test::click_at( center ) ) );
    CHECK_FALSE( game_pointer );   // UI の上
    CHECK( s.hovered( "hud" ) );
    CHECK_FALSE( s.clicked( "none" ) );

    frame( test::at( glm::vec2( 600.0f, 500.0f ) ), true );
    CHECK( packet.parameters.get<ui::ui_overlay>().list->primitives().size() > drawn );   // 描き足した
}

TEST_CASE( "ui_screen: set_navigation() でキー・ゲームパッドで選ぶ。選んでいる間はキーとゲームパッドを取り、Enter・A で押す。Esc は cancelled()" )
{
    screen_assets a;
    write( a.cooked.path() / "1.nui", "<stylesheet src=\"../style/main.nss\"/>\n<panel id=\"hud\" class=\"hud\"><box id=\"left\" class=\"b\"/><box id=\"right\" class=\"b\"/></panel>\n" );
    write( a.cooked.path() / "2.nss", ".hud { flex-direction: row; gap: 10px; } .b { width: 40px; height: 40px; focusable: true; }\n" );
    auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui" } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    app::input_focus focus;
    app::frame_packet packet;
    platform::gamepad_states pads{};
    const auto frame = [ & ]( const platform::input_state& input ) {
        focus.begin_frame( input, pads );
        app::frame_context f{ .delta_time = 0.016f, .input = input, .gamepads = pads, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        s.process( f );
        const bool any = s.clicked( "left" ) || s.clicked( "right" );
        s.draw( f, 1.0f );
        return any;
    };
    const auto key = []( platform::key k ) { return test::with_key( test::at( glm::vec2( 700.0f ) ), k ); };

    frame( test::at( glm::vec2( 700.0f ) ) );
    // 切ってある間: 矢印キーはゲームへ
    frame( key( platform::key::right ) );
    CHECK_FALSE( s.focus().valid() );
    CHECK( focus.keyboard_free() );
    CHECK( focus.gamepad_free() );

    s.set_navigation( true, "left" );
    CHECK( s.focused( "left" ) );
    frame( test::at( glm::vec2( 700.0f ) ) );
    CHECK_FALSE( focus.keyboard_free() );
    CHECK_FALSE( focus.gamepad_free() );
    CHECK( ( s.doc().state( s.find( "left" ) ) & ui::state_bit::focus_visible ) != 0 );
    frame( key( platform::key::right ) );
    CHECK( s.focused( "right" ) );
    CHECK( frame( key( platform::key::enter ) ) );   // 決定はクリックとして届く

    // ゲームパッド: 十字キーで戻り、A で押す
    pads[ 0 ].connected = true;
    pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = static_cast<u16>( platform::gamepad_button::dpad_left );
    frame( test::at( glm::vec2( 700.0f ) ) );
    CHECK( s.focused( "left" ) );
    pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = static_cast<u16>( platform::gamepad_button::a );
    CHECK( frame( test::at( glm::vec2( 700.0f ) ) ) );   // 押したとき
    pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = 0;

    // Esc: cancelled()。切るとフォーカスも外れる
    frame( key( platform::key::escape ) );
    CHECK( s.cancelled() );
    s.set_navigation( false );
    frame( test::at( glm::vec2( 700.0f ) ) );
    CHECK_FALSE( s.focus().valid() );
    CHECK( focus.keyboard_free() );

    // 選んでいる間にマウスで何も無い所を押すと、フォーカスが外れて選ぶのをやめる(キーはゲームへ)
    s.set_navigation( true, "left" );
    frame( test::at( glm::vec2( 700.0f ) ) );
    CHECK_FALSE( focus.keyboard_free() );
    frame( test::click_at( glm::vec2( 700.0f, 500.0f ) ) );
    CHECK_FALSE( s.navigation() );
    CHECK_FALSE( s.focus().valid() );
    CHECK( focus.keyboard_free() );
    CHECK( focus.gamepad_free() );
    // 何も選んでいない所から始めた(first が無い)ときは、まだフォーカスが無くても続ける
    s.set_navigation( true );
    frame( test::at( glm::vec2( 700.0f ) ) );
    CHECK( s.navigation() );
    s.set_navigation( false );
}

TEST_CASE( "ui_screen: <image src> はアセットのテクスチャを読み、読み終わった process() で絵が付く(大きさはテクスチャ)。アセットに無い src は場所だけ" )
{
    const auto jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    const std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::asset_folder folder;
    const guid texture_id{ 0, 10 };
    folder.add_texture( texture_id );
    const std::string text = std::format( R"(<box><image id="coin" src="test/{}.ntex"/><image id="none" src="nope.png"/></box>)", texture_id.to_string() );
    folder.add( guid{ 0, 1 }, "ui", "1.nui", std::as_bytes( std::span( text ) ) );
    folder.finish();
    const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
    render::texture_assets textures( *device, database, *jobs );
    {
        auto screen = app::ui_screen::create( { .assets = database, .source = "test/1.nui", .textures = &textures } );
        REQUIRE( screen );
        app::ui_screen& s = *screen.value();
        app::input_focus focus;
        app::frame_packet packet;
        const auto frame = [ & ] {
            const platform::input_state input = test::at( glm::vec2( -10.0f ) );
            focus.begin_frame( input );
            app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
            s.process( f );
            s.draw( f, 1.0f );
        };
        frame();
        CHECK( s.doc().bounds( s.find( "coin" ) ).height() == 0.0f );   // まだ読んでいる
        do
        {
            textures.update();
            std::this_thread::yield();
        } while( textures.loading_count() > 0 );
        textures.update();
        frame();
        frame();
        CHECK( s.doc().bounds( s.find( "coin" ) ).size() == glm::vec2( 4.0f ) );
        CHECK( s.doc().find_inline_image( "nope.png" ) == nullptr );
        REQUIRE( s.doc().find_inline_image( std::format( "test/{}.ntex", texture_id.to_string() ) ) != nullptr );
        CHECK( s.doc().find_inline_image( std::format( "test/{}.ntex", texture_id.to_string() ) )->texture == textures.load( texture_id ).get()->bindless );
    }
}

TEST_CASE( "ui_screen: .nss と style 属性の url() のテクスチャも読み、読み終わった process() で背景に描く" )
{
    const auto jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    const std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::asset_folder folder;
    const guid paper{ 0, 10 };
    const guid frame_image{ 0, 11 };
    folder.add_texture( paper );
    folder.add_texture( frame_image );
    const std::string style = std::format( ".panel {{ width: 40px; height: 40px; background: url( test/{}.ntex ); }} .none {{ background: url( nope.png ); }}", paper.to_string() );
    const std::string text = std::format( R"(<stylesheet src="2.nss"/><panel><box style="width: 20px; height: 20px; border: 2px #fff; border-image: url( test/{}.ntex ) 1"/></panel>)",
                                          frame_image.to_string() );
    folder.add( guid{ 0, 1 }, "ui", "1.nui", std::as_bytes( std::span( text ) ) );
    folder.add( guid{ 0, 2 }, "style", "2.nss", std::as_bytes( std::span( style ) ) );
    folder.finish();
    const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
    render::texture_assets textures( *device, database, *jobs );
    {
        auto screen = app::ui_screen::create( { .assets = database, .source = "test/1.nui", .textures = &textures } );
        REQUIRE( screen );
        app::ui_screen& s = *screen.value();
        app::input_focus focus;
        app::frame_packet packet;
        const auto kinds = [ & ] {
            const platform::input_state input = test::at( glm::vec2( -10.0f ) );
            focus.begin_frame( input );
            app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
            s.process( f );
            s.draw( f, 1.0f );
            std::vector<u32> out;
            ui::draw_list list;
            s.doc().paint( list );
            for( const shader::ui_primitive& p : list.primitives() )
            {
                out.push_back( p.kind );
            }
            return out;
        };
        CHECK( kinds() == std::vector<u32>{ shader::ui_kind_box } );   // まだ読んでいる: 枠線だけ
        do
        {
            textures.update();
            std::this_thread::yield();
        } while( textures.loading_count() > 0 );
        textures.update();
        CHECK( kinds() == std::vector<u32>{ shader::ui_kind_image, shader::ui_kind_nine_slice } );
        CHECK( s.doc().find_inline_image( "nope.png" ) == nullptr );
    }
}

TEST_CASE( "ui::string_table: .ntxt を読む(コメント・\\n・BOM・書き間違い)。今の言語 → 頼りの言語 → 無し。言語は詳しいタグから合わせる" )
{
    ui::string_table strings;
    const u64 v0 = strings.version();
    const std::vector<std::string> messages = strings.load( "en", "\xEF\xBB\xBF# comment\nmenu.start = Start\nlines = a\\nb\nhello = Hi, {name}\nbroken line\n= nokey\nmenu.start = Begin\n",
                                                            "en.ntxt" );
    CHECK( messages.size() == 3 );   // = が無い・キーが無い・同じキー
    CHECK( messages[ 0 ].starts_with( "en.ntxt:5:" ) );
    strings.load( "ja", "menu.start = はじめる\n", "ja.ntxt" );
    strings.set_fallback( "en" );
    strings.set_language( "ja-JP" );
    CHECK( strings.version() > v0 );
    CHECK( strings.language() == "ja" );
    CHECK( strings.find( "menu.start" ) == "はじめる" );
    CHECK( strings.find( "lines" ) == "a\nb" );            // 頼りの言語
    CHECK( strings.find( "hello" ) == "Hi, {name}" );      // {name} はそのまま
    CHECK_FALSE( strings.find( "nope" ) );
    CHECK( strings.find_in( "en", "menu.start" ) == "Begin" );   // 同じキーは後が勝つ
    CHECK_FALSE( strings.find_in( "ja", "lines" ) );
    strings.set_language( "fr" );   // 表が無い: 頼りの言語
    CHECK( strings.language() == "en" );
    CHECK( strings.find( "menu.start" ) == "Begin" );
    CHECK( strings.languages() == std::vector<std::string>{ "en", "ja" } );
    strings.remove( "en" );
    CHECK_FALSE( strings.find( "menu.start" ) );
}

TEST_CASE( "ui::document_localizer: \"@キー\" を訳し、表が変わると書き直す。無いキーは書いたまま(missing)、\"@@\" は @ そのもの" )
{
    ui::text_system text;
    ui::document doc( text );
    ui::string_table strings;
    strings.load( "en", "a = Apple\n", "en.ntxt" );
    strings.load( "ja", "a = りんご\n", "ja.ntxt" );
    strings.set_language( "en" );
    const ui::node box = doc.create( doc.root(), "" );
    const ui::node a = doc.create_text( box, "@a" );
    const ui::node b = doc.create_text( box, "@b" );
    const ui::node at = doc.create_text( box, "@@mail" );
    const ui::node plain = doc.create_text( box, "@ not a key" );
    ui::document_localizer localizer( doc, strings );
    localizer.apply( box );
    CHECK( doc.text( a ) == "Apple" );
    CHECK( doc.text( b ) == "@b" );
    CHECK( doc.text( at ) == "@mail" );
    CHECK( doc.text( plain ) == "@ not a key" );
    CHECK( localizer.size() == 2 );
    CHECK( localizer.key_of( a ) == "a" );
    REQUIRE( localizer.missing().size() == 1 );
    CHECK( localizer.missing()[ 0 ].second == "b" );

    strings.set_language( "ja" );
    localizer.refresh();
    CHECK( doc.text( a ) == "りんご" );
    strings.load( "ja", "a = りんご\nb = バナナ\n", "ja.ntxt" );   // 読み直した
    localizer.refresh();
    CHECK( doc.text( b ) == "バナナ" );
    CHECK( localizer.missing().empty() );
}

TEST_CASE( "app::ui_strings と ui_screen: assets/strings/<言語>.ntxt を読み、\"@キー\" を訳す。言語を替えると process() で書き直し、読み直しにも付いていく" )
{
    test::temp_folder cooked;
    test::temp_folder sources;
    const std::string markup = "<panel id=\"hud\"><text id=\"start\">@menu.start</text><text id=\"quit\">@menu.quit</text></panel>\n";
    write( cooked.path() / "1.nui", markup );
    write( cooked.path() / "2.ntxt", "menu.start = Start\nmenu.quit = Quit\n" );
    write( cooked.path() / "3.ntxt", "menu.start = はじめる\n" );
    write( cooked.path() / "asset_manifest.txt",
           std::format( "{}\tui\t1.nui\tui/main.nui\n{}\tstrings\t2.ntxt\tstrings/en.ntxt\n{}\tstrings\t3.ntxt\tstrings/ja.ntxt\n", guid{ 0, 1 }.to_string(),
                        guid{ 0, 2 }.to_string(), guid{ 0, 3 }.to_string() ) );
    write( sources.path() / "ui" / "main.nui", markup );
    write( sources.path() / "strings" / "en.ntxt", "menu.start = Start\nmenu.quit = Quit\n" );
    write( sources.path() / "strings" / "ja.ntxt", "menu.start = はじめる\n" );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();
    fake_reloader reloader( sources.path() );
    const std::string_view languages[] = { "en", "ja", "fr" };   // fr の表は無い(ログだけ)
    app::ui_strings strings( database, &reloader, languages );
    CHECK( strings.language() == "en" );
    CHECK( strings.text( "menu.quit" ) == "Quit" );
    CHECK( strings.text( "nope" ) == "@nope" );

    auto screen = app::ui_screen::create( { .assets = database, .source = "ui/main.nui", .reloader = &reloader, .strings = &strings.table() } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    CHECK( s.doc().text( s.find( "start" ) ) == "Start" );
    app::input_focus focus;
    app::frame_packet packet;
    const auto frame = [ & ] {
        const platform::input_state input = test::at( glm::vec2( -10.0f ) );
        focus.begin_frame( input );
        app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        strings.update();
        s.process( f );
    };
    strings.set_language( "ja" );
    frame();
    CHECK( s.doc().text( s.find( "start" ) ) == "はじめる" );
    CHECK( s.doc().text( s.find( "quit" ) ) == "Quit" );   // ja に無い: 頼りの言語(最初の en)

    // .ntxt を書き換えた(エディタからプレイしている)
    write( sources.path() / "strings" / "ja.ntxt", "menu.start = はじめる\nmenu.quit = やめる\n" );
    reloader.fire( "strings/ja.ntxt" );
    frame();
    CHECK( s.doc().text( s.find( "quit" ) ) == "やめる" );

    // .nui を作り直しても訳す
    reloader.fire( "ui/main.nui" );
    frame();
    CHECK( s.doc().text( s.find( "start" ) ) == "はじめる" );

    // 後から作った要素
    const ui::node extra = s.doc().create_text( s.find( "hud" ), "@menu.quit" );
    s.localize( extra );
    CHECK( s.doc().text( extra ) == "やめる" );
}

TEST_CASE( "ui::format_string: {名前} を値に替える。{{ }} はそのもの、値の無い名前・閉じていない { はそのまま。placeholders_of は名前と書き間違い" )
{
    const ui::string_arg args[] = { { "name", "太郎" }, { "count", "3" } };
    CHECK( ui::format_string( "{name} さん、{count} 件", args ) == "太郎 さん、3 件" );
    CHECK( ui::format_string( "{{name}} は {name}", args ) == "{name} は 太郎" );
    CHECK( ui::format_string( "{nope} と {name", args ) == "{nope} と {name" );
    CHECK( ui::format_string( "a}}b", {} ) == "a}b" );

    const ui::placeholder_scan ok = ui::placeholders_of( "{name} {count} {name} {{x}}" );
    CHECK( ok.names == std::vector<std::string>{ "count", "name" } );
    CHECK( ok.errors.empty() );
    using error = ui::placeholder_error;
    CHECK( ui::placeholders_of( "{name" ).errors == std::vector<error>{ { error::kind::unclosed, {} } } );
    CHECK( ui::placeholders_of( "{} {a b} x}" ).errors ==
           std::vector<error>{ { error::kind::empty, {} }, { error::kind::bad_name, "a b" }, { error::kind::stray_close, {} } } );
    CHECK( ui::describe( { error::kind::bad_name, "a b" } ) == "使えない名前 {a b}" );

    // "@キー" の決まり(ローカライズとエディタのキー集め)
    CHECK( ui::localized_key( "@menu.start" ) == "menu.start" );
    CHECK_FALSE( ui::localized_key( "@@menu" ) );
    CHECK_FALSE( ui::localized_key( "@two words" ) );
    CHECK_FALSE( ui::localized_key( "@" ) );
    CHECK_FALSE( ui::localized_key( "plain" ) );
}

TEST_CASE( "app::ui_strings::format: 今の言語の文の {名前} を埋める" )
{
    test::temp_folder cooked;
    test::temp_folder sources;
    write( cooked.path() / "1.ntxt", "hud.score = {points} points\n" );
    write( cooked.path() / "asset_manifest.txt", std::format( "{}\tstrings\t1.ntxt\tstrings/en.ntxt\n", guid{ 0, 1 }.to_string() ) );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();
    const std::string_view languages[] = { "en" };
    app::ui_strings strings( database, nullptr, languages );
    CHECK( strings.format( "hud.score", { { "points", "120" } } ) == "120 points" );
    CHECK( strings.format( "nope", { { "points", "1" } } ) == "@nope" );
}

TEST_CASE( "ui_screen: .nui の tooltip を、乗ってしばらくすると出す。作り直しても残らず、また出せる" )
{
    screen_assets files;
    const std::string button = "<box id=\"b\" style=\"width: 100px; height: 40px\" tooltip=\"説明\"/>";
    write( files.sources.path() / "ui" / "main.nui", nui( button ) );
    fake_reloader reloader( files.sources.path() );
    auto made = app::ui_screen::create( { .assets = files.database, .source = "ui/main.nui", .reloader = &reloader } );
    REQUIRE( made.has_value() );
    app::ui_screen& screen = **made;
    const auto shown = [ & ]( ui::node n ) { return screen.doc().has_class( n, "ne-tooltip" ); };
    const auto count = [ & ] {
        int found = 0;
        for( ui::node n = screen.doc().first_child( screen.doc().root() ); n.valid(); n = screen.doc().next_sibling( n ) )
        {
            found += shown( n ) ? 1 : 0;
        }
        return found;
    };
    const auto frame = [ & ]( float seconds ) {
        screen.layout( glm::vec2( 800.0f, 600.0f ), 1.0f, seconds );
        const ui::rect r = screen.doc().bounds( screen.find( "b" ) );
        const platform::input_state input = test::at( ( r.min + r.max ) * 0.5f );
        app::input_focus focus;
        focus.begin_frame( input, {} );
        app::frame_packet packet;
        app::frame_context f{ .delta_time = seconds, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        screen.process( f );
    };
    frame( 0.0f );
    CHECK( count() == 0 );
    frame( 0.6f );
    CHECK( count() == 1 );

    write( files.sources.path() / "ui" / "main.nui", nui( button + "<box/>" ) );
    reloader.fire( "ui/main.nui" );
    frame( 0.0f );
    CHECK( count() == 0 );
    frame( 0.0f );
    frame( 0.6f );
    CHECK( count() == 1 );
}

TEST_CASE( "ui_screen: dropdown を popups() に出す。開いている間はゲームにも後ろの画面にも入力を渡さず、Esc はメニューだけを閉じる" )
{
    screen_assets a;
    auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui" } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    ui::dropdown quality( s.doc(), s.input(), s.popups(), s.find( "hud" ), { "低い", "高い" } );
    app::input_focus focus;
    app::frame_packet packet;
    std::size_t drawn = 0;
    const auto frame = [ & ]( const platform::input_state& input ) {
        focus.begin_frame( input );
        app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        s.process( f );
        quality.process();
        s.draw( f, 1.0f );
        drawn = packet.parameters.get<ui::ui_overlay>().list->primitives().size();
    };
    const glm::vec2 outside( 700.0f, 500.0f );
    const auto key = [ & ]( platform::key k ) { return test::with_key( test::at( outside ), k ); };
    frame( test::at( outside ) );
    CHECK( focus.pointer_free() );
    CHECK( focus.keyboard_free() );
    const std::size_t closed = drawn;

    const auto center = [ & ] {
        const ui::rect r = s.doc().bounds( quality.box() );
        return ( r.min + r.max ) * 0.5f;
    };
    frame( test::click_at( center() ) );
    REQUIRE( quality.menu().is_open() );
    frame( test::at( outside ) );
    CHECK( drawn > closed );   // 開く動きが始まると、画面の UI の手前に描く
    CHECK_FALSE( focus.pointer_free() );
    CHECK_FALSE( focus.keyboard_free() );
    CHECK_FALSE( focus.gamepad_free() );
    CHECK_FALSE( s.hovered( "hud" ) );

    // 行を押すと選んで閉じる
    frame( test::click_at( test::menu_row_center( quality.menu(), quality.menu().row( 0, 1 ) ) ) );
    CHECK( quality.changed() );
    CHECK( quality.selected() == 1 );
    frame( test::at( outside ) );
    CHECK( focus.pointer_free() );
    CHECK( focus.keyboard_free() );

    // キーで開き、Esc で閉じても、画面の戻る操作にはならない
    s.set_navigation( true );
    s.input().set_focus( quality.box(), ui::input_source::keyboard );
    frame( test::at( outside ) );
    frame( key( platform::key::enter ) );
    REQUIRE( quality.menu().is_open() );
    CHECK( quality.menu().active( 0 ) == 1 );
    frame( test::at( outside ) );
    frame( key( platform::key::escape ) );
    CHECK_FALSE( quality.menu().is_open() );
    CHECK_FALSE( s.cancelled() );
    CHECK( s.input().focused( quality.box() ) );
    frame( test::at( outside ) );
    frame( key( platform::key::escape ) );
    CHECK( s.cancelled() );
}

TEST_CASE( "ui_screen: .nui に書いたウィジェットを edit で変数とつなぐ。要素を作り直してもつながったままで、テンプレートからも作れる" )
{
    screen_assets a;
    const auto page = []( std::string_view volume ) {
        return nui( std::format( "<slider id=\"volume\" max=\"100\" step=\"10\" {}/><dropdown id=\"mode\"><option>@off</option><option>@on</option></dropdown>", volume ) ) +
               "<template name=\"row\"><checkbox id=\"use\">@on</checkbox></template>\n";
    };
    write( a.sources.path() / "ui" / "main.nui", page( "" ) );
    fake_reloader reloader( a.sources.path() );
    ui::string_table strings;
    strings.load( "ja", "off = 切\non = 入\n" );
    strings.load( "en", "off = Off\non = On\n" );
    strings.set_language( "ja" );
    auto screen = app::ui_screen::create( { .assets = a.database, .source = "ui/main.nui", .reloader = &reloader, .strings = &strings, .navigation = true } );
    REQUIRE( screen );
    app::ui_screen& s = *screen.value();
    app::input_focus focus;
    app::frame_packet packet;
    int volume = 30;
    bool mode = false;
    const auto frame = [ & ]( const platform::input_state& input ) {
        focus.begin_frame( input );
        app::frame_context f{ .delta_time = 0.016f, .input = input, .focus = focus, .packet = packet, .viewport = glm::vec2( 800.0f, 600.0f ) };
        s.process( f );
        const bool changed = s.edit( "volume", volume );
        s.draw( f, 1.0f );
        return changed;
    };
    const platform::input_state none = test::at( glm::vec2( 700.0f, 500.0f ) );
    const auto volume_shown = [ & ] { return s.widgets().find<ui::slider>( s.find( "volume" ) )->value(); };
    CHECK_FALSE( frame( none ) );
    CHECK( volume_shown() == 30.0 );
    s.input().set_focus( s.find( "volume" ), ui::input_source::keyboard );
    CHECK( frame( test::with_key( none, platform::key::right ) ) );
    CHECK( volume == 40 );

    // 言語を変えると選択肢も
    const auto items = [ & ] { return s.widgets().find<ui::dropdown>( s.find( "mode" ) )->items(); };
    CHECK( items() == std::vector<std::string>{ "切", "入" } );
    strings.set_language( "en" );
    frame( none );
    CHECK( items() == std::vector<std::string>{ "Off", "On" } );

    // テンプレートから作ったものは、要素でつなぐ
    const ui::markup_instance row = s.instantiate_template( "row", s.doc().root() );
    mode = true;
    CHECK_FALSE( s.edit( row.find( "use" ), mode ) );
    CHECK( s.widgets().find<ui::checkbox>( row.find( "use" ) )->checked() );
    frame( none );

    // 開いたメニューがあるまま作り直しても、値はつながっている
    const ui::rect box = s.doc().bounds( s.find( "mode" ) );
    frame( test::click_at( ( box.min + box.max ) * 0.5f ) );
    CHECK( s.popups().popup_open() );
    write( a.sources.path() / "ui" / "main.nui", page( "value=\"0\"" ) );
    reloader.fire( "ui/main.nui" );
    CHECK_FALSE( frame( none ) );
    CHECK_FALSE( s.popups().popup_open() );
    CHECK( volume == 40 );
    CHECK( volume_shown() == 40.0 );
    CHECK( items() == std::vector<std::string>{ "Off", "On" } );
}
