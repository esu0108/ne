// 後ろをぼかす(backdrop-filter): nss の読み方とトランジション、描く命令、区切り方とぼかしの大きさの決め方、
// 影を落とす四角の中には影を描かないこと。描くパスの並びは renderer/ui_feature_tests.cpp

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "ui/ui_backdrop.h"

#include "interop/ui_backdrop.h"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    using doctest::Approx;

    rect box( float x, float y, float w, float h ) { return rect::from_size( glm::vec2( x, y ), glm::vec2( w, h ) ); }

    const backdrop_style blur_8{ .blur = 8.0f };
    const glm::uvec2 screen( 800u, 600u );

    std::vector<u32> group_starts( const draw_list& list )
    {
        std::vector<u32> out;
        for( const backdrop_group& g : plan_backdrops( list, screen ).groups )
        {
            out.push_back( g.primitive );
        }
        return out;
    }
}

TEST_CASE( "backdrop-filter: 関数を並べて読み、書き間違いと対応していない関数を分けて知らせる" )
{
    text_system text;
    document doc( text );
    style_sheet sheet;
    doc.set_style_sheet( &sheet );
    style_parse_result last;
    const auto read = [ & ]( std::string_view value ) {
        sheet.clear();
        const node n = doc.create( doc.root(), "x" );
        last = parse_style_sheet( ".x { backdrop-filter: " + std::string( value ) + "; }", sheet, "backdrop.nss" );
        doc.update( glm::vec2( 400.0f ), 1.0f );
        return doc.visual( n ).backdrop;
    };
    CHECK( read( "blur( 12px )" ) == backdrop_style{ .blur = 12.0f } );
    CHECK( read( "blur(4px) brightness(80%) saturate(1.5)" ) == backdrop_style{ 4.0f, 0.8f, 1.5f } );
    CHECK( read( "grayscale()" ) == backdrop_style{ .saturation = 0.0f } );
    CHECK( read( "blur()" ) == backdrop_style{} );
    CHECK( read( "none" ) == backdrop_style{} );
    CHECK( last.messages.empty() );
    CHECK( read( "blur(3px) blur(4px)" ).blur == Approx( 5.0f ) );
    for( const char* wrong : { "blur( -1px )", "blur( 10% )", "blur( 1px, 2px )", "8px", "brightness( -1 )", "sharpen( 2 )" } )
    {
        CAPTURE( wrong );
        CHECK( read( wrong ) == backdrop_style{} );
        CHECK( last.errors + last.unsupported == 1 );
    }
    CHECK( read( "contrast( 2 )" ) == backdrop_style{} );
    CHECK( last.unsupported == 1 );
}

TEST_CASE( "backdrop-filter: トランジションで動き、自分の影と背景より先に、枠線を含む四角と角の丸みで描く" )
{
    text_system text;
    document doc( text );
    style_sheet sheet;
    REQUIRE( parse_style_sheet( R"nss(
        .a { width: 100px; height: 50px; border-radius: 6px; background: #ffffff80; box-shadow: 0 2px 4px #000; transition: backdrop-filter 1s linear; }
        .a.on { backdrop-filter: blur( 10px ) brightness( 0.5 ); }
    )nss", sheet, "backdrop.nss" ).messages.empty() );
    doc.set_style_sheet( &sheet );
    const node n = doc.create( doc.root(), "a" );
    const auto step = [ & ]( float seconds ) { doc.update( glm::vec2( 400.0f ), 2.0f, seconds ); };
    draw_list list;
    step( 0.0f );
    doc.paint( list );
    CHECK( list.primitives().size() == 2 );   // 何も変えないなら足さない

    doc.add_class( n, "on" );
    step( 0.0f );
    step( 0.5f );
    CHECK( doc.visual( n ).backdrop.blur == Approx( 5.0f ) );
    CHECK( doc.visual( n ).backdrop.brightness == Approx( 0.75f ) );
    doc.edit_visual( n ).opacity = 0.5f;
    step( 1.0f );
    list.clear();
    doc.paint( list );
    REQUIRE( list.primitives().size() == 3 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_backdrop );
    CHECK( list.primitives()[ 1 ].kind == shader::ui_kind_shadow );
    CHECK( p.rect == list.primitives()[ 2 ].rect );
    CHECK( p.radii == glm::vec4( 12.0f ) );
    CHECK( p.extra.x == Approx( 20.0f ) );   // 物理ピクセル
    CHECK( p.extra.y == Approx( 0.5f ) );
    CHECK( ( p.color >> 24 ) == 128 );
}

TEST_CASE( "後ろのぼかし: 変形の倍率はぼかしにも掛かり、範囲は変形と切り抜きの後のもの" )
{
    draw_list list;
    list.push_transform( transform_2d::around( glm::vec2( 100.0f ), glm::vec2( 2.0f ), glm::vec2( 0.0f ), 90.0f ) );
    list.add_backdrop( box( 80, 95, 40, 10 ), blur_8 );
    list.pop_transform();
    list.push_clip( box( 300, 0, 50, 50 ) );
    list.add_backdrop( box( 320, 10, 100, 20 ), blur_8 );
    list.pop_clip();
    const auto p = list.primitives();
    REQUIRE( p.size() == 2 );
    CHECK( p[ 0 ].extra.x == Approx( 16.0f ) );
    const rect turned = list.bounds_of( p[ 0 ] );
    CHECK( turned.min.x == Approx( 90.0f ) );
    CHECK( turned.max.y == Approx( 140.0f ) );
    CHECK( list.bounds_of( p[ 1 ] ) == box( 320, 10, 30, 20 ) );
}

TEST_CASE( "後ろのぼかしの区切り: 間に描いたものと重ならなければ、まとめて 1 回でぼかす" )
{
    const box_style white{ .fill = color::white() };
    draw_list list;
    CHECK( plan_backdrops( list, screen ).groups.empty() );
    list.add_box( box( 0, 0, 800, 600 ), white );
    // 並んだ窓: それぞれの中身は、ほかの窓に重ならない
    list.add_backdrop( box( 10, 10, 100, 100 ), blur_8 );
    list.add_box( box( 10, 10, 100, 100 ), white );
    list.add_backdrop( box( 110, 10, 100, 100 ), blur_8 );
    list.add_box( box( 110, 10, 100, 100 ), white );
    CHECK( group_starts( list ) == std::vector<u32>{ 1 } );
    CHECK( plan_backdrops( list, screen ).groups[ 0 ].region_count == 2 );
    // 前の窓に重なる窓: そこまでを描いてからぼかす
    list.add_backdrop( box( 50, 50, 100, 100 ), blur_8 );
    list.add_box( box( 400, 400, 10, 10 ), white );
    list.add_backdrop( box( 300, 50, 100, 100 ), blur_8 );
    CHECK( group_starts( list ) == std::vector<u32>{ 1, 5 } );
    // 画面の外は入れない
    list.add_backdrop( box( 900, 50, 100, 100 ), blur_8 );
    CHECK( plan_backdrops( list, screen ).regions.size() == 4 );
}

TEST_CASE( "後ろのぼかしの大きさ: 縮めた後の σ は 3 ピクセルまで。縮小と拡大のぼけを足すと元の σ になる" )
{
    for( const float sigma : { 0.5f, 2.9f, 3.0f, 8.0f, 23.0f, 60.0f, 180.0f } )
    {
        CAPTURE( sigma );
        draw_list list;
        list.add_backdrop( box( 10.5f, 20.0f, 200.0f, 101.0f ), { .blur = sigma } );
        const backdrop_plan plan = plan_backdrops( list, screen );
        REQUIRE( plan.regions.size() == 1 );
        const backdrop_region& r = plan.regions[ 0 ];
        CHECK( r.origin == glm::uvec2( 10, 20 ) );
        CHECK( r.size == glm::uvec2( 201, 101 ) );
        CHECK( std::has_single_bit( r.reduction ) );
        CHECK( r.sigma < 3.0f );
        const float w = static_cast<float>( r.reduction );
        const float spread = r.reduction > 1 ? w * w * ( 1.0f / 12.0f + 1.0f / 6.0f ) : 0.0f;
        CHECK( std::sqrt( r.sigma * r.sigma * w * w + spread ) == Approx( sigma ) );
        CHECK( r.texels().x == ( 201 + r.reduction - 1 ) / r.reduction );
    }
    draw_list list;
    list.add_backdrop( box( 0, 0, 10, 10 ), { .brightness = 0.5f } );
    CHECK( plan_backdrops( list, screen ).regions[ 0 ].sigma == 0.0f );   // ぼかさず、色だけ変える
}

TEST_CASE( "後ろのぼかし: 範囲の外の位置は端で折り返す" )
{
    CHECK( shader::ui_backdrop_mirror( 3.5f, 10.0f ) == Approx( 3.5f ) );
    CHECK( shader::ui_backdrop_mirror( -2.0f, 10.0f ) == Approx( 2.0f ) );
    CHECK( shader::ui_backdrop_mirror( 12.0f, 10.0f ) == Approx( 8.0f ) );
    CHECK( shader::ui_backdrop_mirror( 23.0f, 10.0f ) == Approx( 3.0f ) );   // 2 回折り返す
    CHECK( shader::ui_backdrop_mirror( 0.1f, 10.0f ) == Approx( 0.5f ) );
    CHECK( shader::ui_backdrop_mirror( 5.0f, 1.0f ) == Approx( 0.5f ) );
}

TEST_CASE( "外側の影: 影を落とす四角を持ち、その中には描かない" )
{
    draw_list list;
    list.add_shadow( box( 10, 20, 100, 60 ), { .offset = glm::vec2( 0, 4 ), .blur = 8.0f, .spread = 3.0f, .radius = corner_radii::all( 5.0f ) } );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.rect == glm::vec4( 10, 20, 110, 80 ) );
    CHECK( p.radii == glm::vec4( 5.0f ) );
    CHECK( list.bounds_of( p ) == box( 7, 21, 106, 66 ).expanded( 12.0f ) );
}
