// ne.ui(画面の UI と 3D 空間の板、字の輪郭)と HDR10 の ne.compose

#include "renderer_fixture.h"

#include "support/read_file.h"

#include "ne/app/view_target.h"

#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"
#include "ne/ui/text.h"

#include <glm/gtc/matrix_access.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: UI を出力の後に1回のインスタンス描画で、sRGB の変換をしないビューで重ねる" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    ui::draw_list list;

    // 空なら何も描かない
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.count( "draw 4" ) == 0 );

    list.add_shadow( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 100, 40 ) ), { .blur = 8.0f } );
    list.add_box( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 100, 40 ) ),
                  { .fill = ui::color::rgb( 0x2050A0 ), .radius = ui::corner_radii::all( 6.0f ) } );
    list.push_clip( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 50 ) ), ui::corner_radii::all( 8.0f ) );
    list.add_box( ui::rect::from_size( glm::vec2( 30 ), glm::vec2( 40 ) ), { .fill = ui::color::white() } );
    list.pop_clip();
    for( int frame = 0; frame < 3; ++frame )   // upload のバッファを交互に使う
    {
        render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
        INFO( fake.dump() );
        CHECK( fake.has( "draw 4 x 3" ) );
        CHECK( fake.has( "begin BB(load)(raw)" ) );   // 偽のスワップチェーンは sRGB の形式
        // 出力変換(draw 3)の後に描く
        CHECK( fake.find( "draw 3" ) < fake.find( "draw 4 x 3" ) );
    }

    // 図形と切り抜きの表は upload ヒープのバッファに書かれている
    bool found = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.ui.upload" )
        {
            shader::ui_primitive first;
            std::memcpy( &first, buffer.data.data(), sizeof( first ) );
            if( first.kind == shader::ui_kind_shadow )
            {
                found = true;
            }
        }
    }
    CHECK( found );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: 後ろをぼかす図形の前で区切り、そこまでのバックバッファを読んでぼかしてから続きを描く" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\ncompose compose ne.compose\n" );
    ui::draw_list list;
    const ui::box_style white{ .fill = ui::color::white() };
    list.add_box( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 300, 20 ) ), white );
    list.add_box( ui::rect::from_size( glm::vec2( 0, 30 ), glm::vec2( 300, 20 ) ), white );
    list.add_backdrop( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 100, 40 ) ), { .blur = 8.0f } );   // 1/4 に縮める
    list.add_box( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 100, 40 ) ), white );
    list.add_backdrop( ui::rect::from_size( glm::vec2( 150, 10 ), glm::vec2( 100, 40 ) ), { .brightness = 0.5f } );   // ぼかさない
    list.add_box( ui::rect::from_size( glm::vec2( 150, 10 ), glm::vec2( 100, 40 ) ), white );
    list.add_box( ui::rect::from_size( glm::vec2( 160, 10 ), glm::vec2( 10, 10 ) ), white );
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    INFO( fake.dump() );
    CHECK( fake.has( "barrier BB rt->srv" ) );
    CHECK( fake.has( "barrier BB srv->rt" ) );
    CHECK( fake.has( "draw 4 x 3" ) );
    CHECK( fake.count( "begin BB(load)(raw)" ) == 2 );
    CHECK( fake.count( "draw 4 x 2" ) == 2 );   // 前の 2 つ、1 枚目の窓
    // 2 つの窓は 1 回の区切りで: 縮小 2 つ(25x10 と 100x40)、ぼかし(横・縦)は 1 つ目だけ
    CHECK( fake.find( "draw 4 x 2" ) < fake.find( "barrier BB rt->srv" ) );
    CHECK( fake.count( "dispatch 4 2 1" ) == 3 );
    CHECK( fake.count( "dispatch 13 5 1" ) == 1 );
    CHECK( fake.find( "dispatch 13 5 1" ) < fake.find( "draw 4 x 3" ) );
    CHECK( fake.errors.empty() );

    // HDR10: バックバッファは読まず、シーンと ui_overlay から
    rhi::swap_chain::impl& chain = swap_chain->internal();
    chain.hdr = true;
    chain.view_format = rhi::format::r10g10b10a2_unorm;
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    INFO( fake.dump() );
    CHECK_FALSE( fake.has( "barrier BB rt->srv" ) );
    CHECK( fake.count( "dispatch 4 2 1" ) == 3 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( renderer_fixture, "HDR10: UI は透明な ui_overlay に描き、ne.compose がシーンと合わせてバックバッファに書く" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\ncompose compose ne.compose\n" );
    ui::draw_list list;
    list.add_box( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 100, 40 ) ), { .fill = ui::color::white() } );

    // SDR: ne.compose は何もしない
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.count( "draw 3" ) == 1 );
    CHECK( fake.has( "begin BB(load)(raw)" ) );

    rhi::swap_chain::impl& chain = swap_chain->internal();
    chain.hdr = true;
    chain.view_format = rhi::format::r10g10b10a2_unorm;
    for( int frame = 0; frame < 2; ++frame )
    {
        render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
        INFO( fake.dump() );
        CHECK( fake.count( "draw 3" ) == 1 );   // ne.output は書かず、ne.compose だけ
        CHECK_FALSE( fake.has( "begin BB(load)" ) );   // UI はバックバッファに直接描かない
        const auto ui_draw = fake.find( "draw 4" );
        const auto compose = fake.find( "begin BB(discard)" );
        CHECK( ui_draw < compose );
        CHECK( compose < fake.find( "draw 3" ) );
    }

    // UI が無くても合成する(シーンだけ)
    render( *pipeline );
    CHECK( fake.count( "draw 3" ) == 1 );
    CHECK( fake.count( "draw 4" ) == 0 );

    // compose のフェーズが無いパイプラインでは描かない
    const auto missing = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    render_view view;
    view.parameters.set( scene_source{ &gpu, indirect.get() } );
    CHECK_FALSE( frame_renderer.render( *swap_chain, *missing, view ) );
}

TEST_CASE( "resolve_output: 0 の値はモニターの値で埋め、最大は紙の白より暗くしない" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    std::unique_ptr<rhi::swap_chain> chain = device->create_swap_chain( { .width = 8, .height = 8 } ).value();
    output_settings output;
    resolve_output( output, *chain );   // モニターが分からない
    CHECK( output.mode == output_mode::sdr );
    CHECK( output.paper_white == doctest::Approx( 200.0f ) );
    CHECK( output.ui_white == doctest::Approx( 200.0f ) );
    CHECK( output.peak == doctest::Approx( 1000.0f ) );

    chain->internal().hdr = true;
    chain->internal().display = { .hdr = true, .max_luminance = 600.0f, .sdr_white = 240.0f };
    output = { .ui_white = 300.0f };
    resolve_output( output, *chain );
    CHECK( output.mode == output_mode::hdr10 );
    CHECK( output.paper_white == doctest::Approx( 240.0f ) );
    CHECK( output.ui_white == doctest::Approx( 300.0f ) );
    CHECK( output.peak == doctest::Approx( 600.0f ) );

    output = { .paper_white = 800.0f };
    resolve_output( output, *chain );
    CHECK( output.peak == doctest::Approx( 800.0f ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: 3D 空間の板は画面の UI より前に、遠い板から板ごとに描き、視錐台の外は描かない" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    ui::draw_list near_list;
    near_list.add_box( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 100, 50 ) ), { .fill = ui::color::white() } );
    near_list.add_box( ui::rect::from_size( glm::vec2( 10 ), glm::vec2( 20, 20 ) ), { .fill = ui::color::white() } );
    ui::draw_list far_list;
    far_list.add_box( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 100, 50 ) ), { .fill = ui::color::white() } );
    ui::draw_list behind_list = far_list;
    ui::draw_list screen;
    for( int i = 0; i < 3; ++i )
    {
        screen.add_box( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 8 ) ), { .fill = ui::color::white() } );
    }
    // 板の座標(ピクセル)→ ワールド: 1 ピクセル 1cm、y は下
    const auto placed = []( glm::vec3 origin ) {
        glm::mat4 m( 1.0f );
        m[ 0 ] = glm::vec4( 0.01f, 0.0f, 0.0f, 0.0f );
        m[ 1 ] = glm::vec4( 0.0f, -0.01f, 0.0f, 0.0f );
        m[ 3 ] = glm::vec4( origin, 1.0f );
        return m;
    };
    const ui::world_ui_panel panel_list[] = {
        { .list = &near_list, .world = placed( glm::vec3( -0.5f, 3.0f, 5.0f ) ), .size = glm::vec2( 100, 50 ) },
        { .list = &behind_list, .world = placed( glm::vec3( 0.0f, 5.0f, 20.0f ) ), .size = glm::vec2( 100, 50 ) },   // カメラの後ろ
        { .list = &far_list, .world = placed( glm::vec3( 0.5f, 3.0f, -5.0f ) ), .size = glm::vec2( 100, 50 ), .depth = ui::world_ui_depth::fade,
          .occluded_opacity = 0.5f },
    };
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &screen, panel_list );
    INFO( fake.dump() );
    CHECK( fake.count( "draw 4" ) == 3 );   // 板 2 枚と画面の UI
    const std::size_t far_draw = fake.find( "draw 4" );   // インスタンス 1 つ
    const std::size_t near_draw = fake.find( "draw 4 x 2" );
    const std::size_t screen_draw = fake.find( "draw 4 x 3" );
    CHECK( far_draw < near_draw );      // 遠い板から
    CHECK( near_draw < screen_draw );   // 画面の UI は最後
    CHECK( fake.find( "draw 3" ) < far_draw );   // 出力変換の後

    // 板の表(ui_panel)は図形の表の続きにあり、行列はジッターの無いカメラ × 板の行列
    const render_camera camera = render_camera::from( glm::lookAt( glm::vec3( 0, 5, 10 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ),
                                                      math::perspective_reversed_z( glm::radians( 50.0f ), 16.0f / 9.0f, 0.1f ) );
    const glm::mat4 expected = camera.unjittered_view_projection * panel_list[ 2 ].world;
    bool found = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name != "ne.ui.upload" )
        {
            continue;
        }
        for( std::size_t offset = 0; offset + sizeof( shader::ui_panel ) <= buffer.data.size(); offset += 16 )
        {
            shader::ui_panel record;
            std::memcpy( &record, buffer.data.data() + offset, sizeof( record ) );
            if( record.depth_mode == shader::ui_depth_fade && record.occluded_opacity == 0.5f &&
                glm::length( record.to_clip_w - glm::row( expected, 3 ) ) < 1e-4f && glm::length( record.to_clip_x - glm::row( expected, 0 ) ) < 1e-4f )
            {
                found = true;
                CHECK( record.margin >= 1.0f );
            }
        }
    }
    CHECK( found );

    // 板だけでも描く
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, nullptr, panel_list );
    CHECK( fake.count( "draw 4" ) == 2 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: draw_list の表を draw_table の順に続けて(どれも 16 バイト境界から)書く" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    ui::draw_list list;
    std::vector<float> samples( 1000 );
    for( std::size_t i = 0; i < samples.size(); ++i )
    {
        samples[ i ] = std::sin( static_cast<float>( i ) * 0.05f );
    }
    list.add_plot( ui::rect::from_size( glm::vec2( 0 ), glm::vec2( 64, 32 ) ), samples, { .mode = ui::plot_mode::columns } );
    REQUIRE( list.plot_columns().size() == 64 );
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.count( "draw 4" ) == 1 );   // 図形1つ

    u64 size = 0;
    for( const std::span<const std::byte> table : list.tables() )
    {
        size = ( size + table.size() + 15 ) / 16 * 16;
    }
    bool found = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name != "ne.ui.upload" || buffer.data.size() < size )
        {
            continue;
        }
        bool same = true;
        u64 offset = 0;
        for( const std::span<const std::byte> table : list.tables() )
        {
            same = same && std::ranges::equal( std::span( buffer.data ).subspan( offset, table.size() ), table );
            offset = ( offset + table.size() + 15 ) / 16 * 16;
        }
        found |= same;
    }
    CHECK( found );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: 図形が増えると upload のバッファを大きく作り直す" )
{
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    ui::draw_list list;
    for( int i = 0; i < 5000; ++i )   // 80 バイト × 5000 = 400KB(最初の 64KB を超える)
    {
        list.add_box( ui::rect::from_size( glm::vec2( static_cast<float>( i % 300 ), static_cast<float>( i / 300 ) ), glm::vec2( 4 ) ),
                      { .fill = ui::color::white() } );
    }
    for( int frame = 0; frame < 3; ++frame )
    {
        render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
        CHECK( fake.has( "draw 4 x 5000" ) );
    }
    u64 largest = 0;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.ui.upload" )
        {
            largest = std::max( largest, buffer.size );
        }
    }
    CHECK( largest >= 5000 * sizeof( shader::ui_primitive ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: 字の輪郭のデータは GPU 専用のバッファに、増えた分だけコピーする" )
{
    const std::filesystem::path path = std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf";
    std::vector<std::byte> file = test::read_file( path );
    auto font = ui::font::from_font_file( std::move( file ) );
    REQUIRE( font.has_value() );
    const ui::font* fonts[] = { &font.value() };
    ui::text_system text;

    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    const auto glyph_bytes = [ & ] {
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name == "ne.ui.glyphs" )
            {
                return buffer.data;
            }
        }
        return std::vector<std::byte>{};
    };

    ui::draw_list list;
    list.add_text( glm::vec2( 10.0f ), text.layout( "ab", fonts, { .size = 24.0f } ), ui::text_style{} );
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    INFO( fake.dump() );
    CHECK( fake.count( "copy " ) == 1 );
    CHECK( fake.has( "draw 4 x 2" ) );
    std::vector<std::byte> expected( static_cast<std::size_t>( text.atlas().size() ) );
    text.atlas().copy( 0, expected );
    std::vector<std::byte> uploaded = glyph_bytes();
    REQUIRE( uploaded.size() >= expected.size() );
    CHECK( std::memcmp( uploaded.data(), expected.data(), expected.size() ) == 0 );

    // 新しい字が無ければコピーしない
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.count( "copy " ) == 0 );

    // 新しい字(c)の分だけコピーする
    const u64 before = text.atlas().size();
    list.clear();
    list.add_text( glm::vec2( 10.0f ), text.layout( "abc", fonts, { .size = 24.0f } ), ui::text_style{} );
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.count( "copy " ) == 1 );
    CHECK( fake.log[ fake.find_prefix( "copy " ) ].ends_with( std::format( " {}", text.atlas().size() - before ) ) );
    uploaded = glyph_bytes();
    expected.resize( static_cast<std::size_t>( text.atlas().size() ) );
    text.atlas().copy( 0, expected );
    CHECK( std::memcmp( uploaded.data(), expected.data(), expected.size() ) == 0 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: 字をコピーした後に upload のバッファを作り直しても、コピーするパスは前のバッファを読める" )
{
    // 字の輪郭のデータをコピーする領域を先に取り、そのあと図形の表で upload のバッファが足りなくなって作り直す
    const std::filesystem::path path = std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf";
    std::vector<std::byte> file = test::read_file( path );
    auto font = ui::font::from_font_file( std::move( file ) );
    REQUIRE( font.has_value() );
    const ui::font* fonts[] = { &font.value() };
    ui::text_system text;
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    ui::draw_list list;
    list.add_text( glm::vec2( 10.0f ), text.layout( "abc", fonts, { .size = 24.0f } ), ui::text_style{} );
    for( int i = 0; i < 5000; ++i )   // 400KB(最初の 64KB を超える)
    {
        list.add_box( ui::rect::from_size( glm::vec2( static_cast<float>( i % 300 ), 40.0f ), glm::vec2( 4 ) ), { .fill = ui::color::white() } );
    }
    for( int frame = 0; frame < 3; ++frame )
    {
        render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );   // 偽の rhi のエラー(無効なハンドル)が無いこと
    }
    CHECK( fake.has( "draw 4 x 5003" ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.ui: テクスチャ(sRGB)の描く先には、変換しないビューを使わず、線形に直した色を sRGB の RTV に書く" )
{
    // エディタのゲームのパネル: ゲームの UI が、オフスクリーンのビューに重なる
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "after_output ui ne.ui\n" );
    app::view_target target( *device, "game_view" );
    platform::input_state input;
    app::input_focus focus;
    app::frame_packet packet;
    target.resize( { 64, 48 }, app::frame_context{ .input = input, .focus = focus, .packet = packet } );
    REQUIRE( target.valid() );
    ui::draw_list list;
    list.add_box( ui::rect::from_size( glm::vec2( 4 ), glm::vec2( 20, 10 ) ), { .fill = ui::color::white() } );
    render_view view;
    view.camera = render_camera::from( glm::lookAt( glm::vec3( 0, 5, 10 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ),
                                       math::perspective_reversed_z( glm::radians( 50.0f ), 64.0f / 48.0f, 0.1f ) );
    view.delta_time = 1.0f / 60.0f;
    view.parameters.set( ui::ui_overlay{ &list } );
    gpu.apply( scene.extract_changes() );
    view.parameters.set( scene_source{ &gpu, indirect.get() } );
    fake.log.clear();
    rhi::command_context& commands = device->begin_frame();
    const result<void> drawn = frame_renderer.draw( commands, target.target(), *pipeline, view );
    device->end_frame();
    REQUIRE_MESSAGE( drawn, ( drawn ? std::string() : drawn.error().message ) );
    INFO( fake.dump() );
    CHECK( fake.has( "draw 4" ) );            // 図形 1 つ
    CHECK_FALSE( fake.has( "(raw)" ) );       // 変換しないビューを使わない(使うとグラフの構築に失敗する)
    const auto ui_constants = [ & ] {
        const auto found = fake.last_constants.find( "ne.ui" );
        REQUIRE( found != fake.last_constants.end() );
        REQUIRE( found->second.size() * 4 >= sizeof( shader::ui_constants ) );
        shader::ui_constants c{};
        std::memcpy( &c, found->second.data(), sizeof( c ) );
        return c;
    };
    CHECK( ui_constants().linear_output == 1u );

    // バックバッファ: 変換しないビュー、線形に直さない
    render( *pipeline, glm::vec3( 0, 5, 10 ), nullptr, &list );
    CHECK( fake.has( "begin BB(load)(raw)" ) );
    CHECK( ui_constants().linear_output == 0u );
}
