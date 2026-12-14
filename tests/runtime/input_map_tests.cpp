// 入力の割り当て(engine/include/ne/platform/input_map.h・ne/app/game_input.h)

#include "ne/app/application.h"
#include "ne/app/game_input.h"
#include "ne/app/input_focus.h"
#include "ne/asset/runtime_settings_file.h"
#include "ne/platform/input_map.h"
#include "support/pointer_input.h"
#include "support/test_assets.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <map>

using namespace ne;

namespace
{
    platform::input_state keys( std::initializer_list<platform::key> down, std::initializer_list<platform::key> pressed = {} )
    {
        platform::input_state s;
        for( const platform::key k : down )
        {
            s.keys_down.set( static_cast<u8>( k ) );
        }
        for( const platform::key k : pressed )
        {
            s.keys_down.set( static_cast<u8>( k ) );
            s.keys_pressed.set( static_cast<u8>( k ) );
        }
        return s;
    }

    constexpr std::string_view map = R"(# 割り当て
jump   key.space
jump   pad.a          # ゲームパッドでも
move   key.w   +y
move   key.s   -y
move   key.a   -x
move   key.d   +x
move   pad.left_stick
look   mouse.delta scale=0.5
zoom   pad.right_trigger
zoom   pad.left_trigger -
fire   mouse.left
)";
}

TEST_CASE( "parse_input_map: 1 行に 1 つ。書き間違いは「ファイル:行」で知らせ、その行だけ飛ばす" )
{
    const platform::input_map_parse_result parsed = platform::parse_input_map( map, "game.ninput" );
    CHECK( parsed.errors == 0 );
    REQUIRE( parsed.bindings.size() == 11 );
    CHECK( parsed.bindings[ 0 ].action == "jump" );
    CHECK( parsed.bindings[ 0 ].kind == platform::input_kind::key );
    CHECK( parsed.bindings[ 0 ].code == static_cast<u16>( platform::key::space ) );
    CHECK( parsed.bindings[ 2 ].component == 1 );
    CHECK( parsed.bindings[ 3 ].sign == -1.0f );
    CHECK( parsed.bindings[ 7 ].scale == 0.5f );
    CHECK( parsed.bindings[ 9 ].sign == -1.0f );

    const platform::input_map_parse_result broken = platform::parse_input_map( "a key.nope\nb pad.a ??\nc\nok key.f12\nd key.digit_7\n", "x.ninput" );
    CHECK( broken.errors == 3 );
    REQUIRE( broken.messages.size() == 3 );
    CHECK( broken.messages[ 0 ].starts_with( "x.ninput:1:" ) );
    CHECK( broken.messages[ 2 ].starts_with( "x.ninput:3:" ) );
    REQUIRE( broken.bindings.size() == 2 );
    CHECK( broken.bindings[ 0 ].code == static_cast<u16>( platform::key::f12 ) );
    CHECK( broken.bindings[ 1 ].code == static_cast<u16>( '7' ) );
}

TEST_CASE( "input_actions: 押した・離した・押している。軸はキー・スティックを -1〜1(2 軸は長さ 1 まで)に収め、マウスはそのまま足す" )
{
    platform::input_actions a;
    a.set_bindings( platform::parse_input_map( map ).bindings );
    platform::gamepad_states pads{};

    a.update( keys( {}, { platform::key::space } ), pads );
    CHECK( a.pressed( "jump" ) );
    CHECK( a.down( "jump" ) );
    a.update( keys( { platform::key::space } ), pads );
    CHECK_FALSE( a.pressed( "jump" ) );
    CHECK( a.down( "jump" ) );
    a.update( {}, pads );
    CHECK( a.released( "jump" ) );
    CHECK_FALSE( a.down( "jump" ) );

    // 斜めは長さ 1、スティックと足しても 1 まで
    a.update( keys( { platform::key::w, platform::key::d } ), pads );
    CHECK( glm::length( a.axis2( "move" ) ) == doctest::Approx( 1.0f ) );
    CHECK( a.axis2( "move" ).x == doctest::Approx( 0.70710678f ) );
    pads[ 0 ].connected = true;
    pads[ 0 ].left_stick = glm::vec2( -0.4f, 0.0f );
    a.update( keys( { platform::key::a } ), pads );
    CHECK( a.axis2( "move" ).x == doctest::Approx( -1.0f ) );
    pads[ 0 ].left_stick = glm::vec2( 0.0f );

    // マウスは収めない
    platform::input_state moved;
    moved.mouse_delta = glm::vec2( 10.0f, -4.0f );
    a.update( moved, pads );
    CHECK( a.axis2( "look" ) == glm::vec2( 5.0f, -2.0f ) );

    // トリガーは 1 つの軸。大きく引けばボタンとしても押している
    pads[ 0 ].right_trigger = 0.8f;
    pads[ 0 ].left_trigger = 0.2f;
    a.update( {}, pads );
    CHECK( a.axis( "zoom" ) == doctest::Approx( 0.6f ) );
    CHECK( a.down( "zoom" ) );
    CHECK( a.pressed( "zoom" ) );

    // ゲームパッドのボタン。番号を決めるとその 1 台だけ
    pads[ 0 ].right_trigger = pads[ 0 ].left_trigger = 0.0f;
    pads[ 1 ].connected = true;
    pads[ 1 ].buttons = pads[ 1 ].pressed_buttons = static_cast<u16>( platform::gamepad_button::a );
    a.update( {}, pads );
    CHECK( a.pressed( "jump" ) );
    a.set_gamepad( 0 );
    a.update( {}, pads );
    CHECK_FALSE( a.down( "jump" ) );

    // コードから足す・知らない名前
    CHECK( a.bind( "fire", "pad.right_shoulder" ) );
    CHECK_FALSE( a.bind( "fire", "pad.nope" ) );
    CHECK_FALSE( a.down( "unknown" ) );
    CHECK( a.axis2( "unknown" ) == glm::vec2( 0.0f ) );
}

TEST_CASE( "game_input: 割り当てをアセットから読み、UI が取った入力はアクションに入らない。asset_reloader があれば読み直す" )
{
    test::temp_folder cooked;
    test::temp_folder sources;
    const auto write = []( const std::filesystem::path& p, std::string_view text ) {
        std::filesystem::create_directories( p.parent_path() );
        std::ofstream( p, std::ios::binary ) << text;
    };
    write( cooked.path() / "1.ninput", "jump key.space\n" );
    write( cooked.path() / "asset_manifest.txt", std::format( "{}\tinput\t1.ninput\tinput/game.ninput\n", guid{ 0, 1 }.to_string() ) );
    write( sources.path() / "input" / "game.ninput", "jump key.enter\n" );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    struct taking_layer
    {
        bool keyboard = false;
        bool wants_pointer() const noexcept { return false; }
        bool wants_keyboard() const noexcept { return keyboard; }
        platform::cursor_shape cursor() const noexcept { return platform::cursor_shape::arrow; }
        std::optional<ui::rect> text_input_area() const noexcept { return std::nullopt; }
        bool committed_composition() const noexcept { return false; }
    };

    app::input_focus focus;
    app::frame_packet packet;
    taking_layer layer;
    const auto frame = [ & ]( app::game_input& in, const platform::input_state& input ) {
        focus.begin_frame( input );
        focus.add( layer );
        app::frame_context f{ .input = input, .focus = focus, .packet = packet };
        in.update( f );
    };

    // 実行ファイル(asset_reloader なし): 変換済みのファイル
    auto plain = app::game_input::create( { .assets = database, .source = "input/game.ninput" } );
    REQUIRE( plain );
    frame( *plain.value(), keys( {}, { platform::key::space } ) );
    CHECK( plain.value()->pressed( "jump" ) );
    layer.keyboard = true;   // UI がキーを取っている
    frame( *plain.value(), keys( {}, { platform::key::space } ) );
    CHECK_FALSE( plain.value()->down( "jump" ) );
    layer.keyboard = false;
    CHECK_FALSE( app::game_input::create( { .assets = database, .source = "input/none.ninput" } ) );

    // asset_reloader あり: 元のファイルを読み、知らされたら読み直す
    struct fake_reloader final : app::asset_reloader
    {
        std::filesystem::path root;
        std::map<u64, changed_function> watches;
        std::filesystem::path file_of( const asset::asset_entry& e ) const override { return root / e.source; }
        u64 watch( const asset::asset_entry&, changed_function changed ) override
        {
            watches[ watches.size() + 1 ] = std::move( changed );
            return watches.size();
        }
        void unwatch( u64 id ) noexcept override { watches.erase( id ); }
    } reloader;
    reloader.root = sources.path();
    auto live = app::game_input::create( { .assets = database, .source = "input/game.ninput", .reloader = &reloader } );
    REQUIRE( live );
    frame( *live.value(), keys( {}, { platform::key::enter } ) );
    CHECK( live.value()->pressed( "jump" ) );
    write( sources.path() / "input" / "game.ninput", "jump key.j\nbad key.nope\n" );
    for( auto& [ id, changed ] : reloader.watches )
    {
        changed();
    }
    frame( *live.value(), keys( {}, { platform::key::j } ) );
    CHECK( live.value()->pressed( "jump" ) );
    CHECK( live.value()->messages().size() == 1 );
    live.value().reset();
    CHECK( reloader.watches.empty() );
}

TEST_CASE( "game_input: runtime_input_source はランタイム設定の input の元のファイル。設定・割り当てが無ければ失敗" )
{
    test::temp_folder cooked;
    const auto write = []( const std::filesystem::path& p, std::string_view text ) {
        std::filesystem::create_directories( p.parent_path() );
        std::ofstream( p, std::ios::binary ) << text;
    };
    const auto load = [ & ]( std::string_view settings ) {
        write( cooked.path() / "2.nrs", settings );
        return asset::asset_database::load( cooked.path() ).value();
    };
    const guid input_id{ 0, 1 };
    write( cooked.path() / "1.ninput", "jump key.space\n" );
    write( cooked.path() / "asset_manifest.txt", std::format( "{}\tinput\t1.ninput\tinput/game.ninput\n{}\truntime_settings\t2.nrs\truntime.nrs\n",
                                                              input_id.to_string(), guid{ 0, 2 }.to_string() ) );

    const asset::asset_database database = load( asset::serialize_runtime_settings( { .input = input_id } ) );
    auto source = app::runtime_input_source( database );
    REQUIRE( source );
    CHECK( *source == "input/game.ninput" );
    auto input = app::game_input::create( { .assets = database, .source = *source } );
    REQUIRE( input );
    input.value()->actions().update( keys( {}, { platform::key::space } ), {} );
    CHECK( input.value()->pressed( "jump" ) );

    // 設定に無い・指す先が無い・入力の割り当てではない
    CHECK_FALSE( app::runtime_input_source( load( asset::serialize_runtime_settings( {} ) ) ) );
    CHECK_FALSE( app::runtime_input_source( load( asset::serialize_runtime_settings( { .input = guid{ 0, 9 } } ) ) ) );
    CHECK_FALSE( app::runtime_input_source( load( asset::serialize_runtime_settings( { .input = guid{ 0, 2 } } ) ) ) );
}
