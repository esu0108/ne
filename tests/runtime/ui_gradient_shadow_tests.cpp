// グラデーションと影の描く命令: 形と色の位置の決め方(CSS と同じ)、シェーダーと同じ計算(ne/interop/ui_gradient.h)、
// 内側の影の四角と穴、影を描く順、影の並びのトランジション

#include "ne/interop/ui_gradient.h"
#include "ne/interop/ui_shapes.h"
#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"

#include <doctest/doctest.h>

#include <bit>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    namespace gradient = shader::gradient;
    using doctest::Approx;

    const color red = color::rgb( 0xff0000 );
    const color blue = color::rgb( 0x0000ff );

    rect box( float w, float h ) { return rect::from_size( glm::vec2( 0.0f ), glm::vec2( w, h ) ); }

    void check_vec4( const glm::vec4& a, const glm::vec4& b )
    {
        CHECK( a.x == Approx( b.x ) );
        CHECK( a.y == Approx( b.y ) );
        CHECK( a.z == Approx( b.z ) );
        CHECK( a.w == Approx( b.w ) );
    }

    // g で塗った四角の命令
    shader::ui_primitive geometry( const gradient_style& g, const rect& bounds )
    {
        draw_list list;
        list.add_box( bounds, { .gradient = g } );
        REQUIRE( list.primitives().size() == 1 );
        REQUIRE( list.primitives()[ 0 ].kind == shader::ui_kind_gradient );
        return list.primitives()[ 0 ];
    }

    std::vector<float> positions( const gradient_style& g, const rect& bounds )
    {
        draw_list list;
        list.add_box( bounds, { .gradient = g } );
        std::vector<float> out;
        for( const shader::ui_gradient_stop& s : list.gradient_stops() )
        {
            out.push_back( s.position );
        }
        return out;
    }

    void check_positions( const std::vector<float>& a, const std::vector<float>& b )
    {
        REQUIRE( a.size() == b.size() );
        for( std::size_t i = 0; i < a.size(); ++i )
        {
            CHECK( a[ i ] == Approx( b[ i ] ) );
        }
    }
}

TEST_CASE( "グラデーションの色の位置: 省いた所は等分、戻る位置は前の色に揃える、ピクセルは線の長さに対する割合" )
{
    gradient_style g;
    g.angle = 90.0f;
    g.stops = { { red, {} }, { blue, {} }, { red, {} }, { blue, {} } };
    check_positions( positions( g, box( 200, 50 ) ), { 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f } );

    g.stops = { { red, offset_length( 20.0f ) }, { blue, {} }, { red, offset_length::percent( 50.0f ) }, { blue, offset_length::percent( 30.0f ) }, { red, {} } };
    check_positions( positions( g, box( 200, 50 ) ), { 0.1f, 0.3f, 0.5f, 0.5f, 1.0f } );

    // 円のピクセルは横の半径に対する割合
    g.kind = gradient_style::shape::radial;
    g.size = gradient_style::extent::closest_side;
    g.stops = { { red, {} }, { blue, offset_length( 10.0f ) } };
    check_positions( positions( g, box( 200, 50 ) ), { 0.0f, 0.1f } );
}

TEST_CASE( "グラデーションの形: 角へ向けると隣の 2 つの角が真ん中の色になる。円と楕円の大きさ。円すいの始まり" )
{
    using extent = gradient_style::extent;
    gradient_style g = gradient_style::linear( red, blue );
    g.corner = glm::vec2( 1.0f, -1.0f );   // 右上へ
    const glm::vec4 line = geometry( g, box( 300, 100 ) ).extra;
    CHECK( gradient::parameter( gradient::shape_linear, glm::vec2( 0, 100 ), line ).x == Approx( 0.0f ) );
    CHECK( gradient::parameter( gradient::shape_linear, glm::vec2( 300, 0 ), line ).x == Approx( 1.0f ) );
    CHECK( gradient::parameter( gradient::shape_linear, glm::vec2( 0, 0 ), line ).x == Approx( 0.5f ) );
    CHECK( gradient::parameter( gradient::shape_linear, glm::vec2( 300, 100 ), line ).x == Approx( 0.5f ) );

    g = gradient_style::radial( red, blue );
    g.center = { offset_length::percent( 25.0f ), offset_length( 40.0f ) };   // (75, 40)
    const auto ellipse = [ & ]( extent e ) {
        g.size = e;
        return geometry( g, box( 300, 100 ) ).extra;
    };
    check_vec4( ellipse( extent::closest_side ), glm::vec4( 75, 40, 75, 40 ) );
    check_vec4( ellipse( extent::farthest_side ), glm::vec4( 75, 40, 225, 60 ) );
    CHECK( gradient::parameter( gradient::shape_radial, glm::vec2( 300, 100 ), ellipse( extent::farthest_corner ) ).x == Approx( 1.0f ) );
    CHECK( gradient::parameter( gradient::shape_radial, glm::vec2( 0, 0 ), ellipse( extent::closest_corner ) ).x == Approx( 1.0f ) );
    g.circle = true;
    check_vec4( ellipse( extent::closest_side ), glm::vec4( 75, 40, 40, 40 ) );
    check_vec4( ellipse( extent::farthest_side ), glm::vec4( 75, 40, 225, 225 ) );
    CHECK( ellipse( extent::farthest_corner ).z == Approx( glm::length( glm::vec2( 225, 60 ) ) ) );

    g.kind = gradient_style::shape::conic;
    g.center = { offset_length( 50.0f ), offset_length( 50.0f ) };
    g.angle = -270.0f;   // 右から始める
    const glm::vec4 cone = geometry( g, box( 100, 100 ) ).extra;
    CHECK( gradient::parameter( gradient::shape_conic, glm::vec2( 90, 50.01f ), cone ).x == Approx( 0.0f ).epsilon( 0.001 ) );
    CHECK( gradient::parameter( gradient::shape_conic, glm::vec2( 50, 90 ), cone ).x == Approx( 0.25f ) );   // 時計回りなので下
    CHECK( gradient::parameter( gradient::shape_conic, glm::vec2( 50, 10 ), cone ).x == Approx( 0.75f ) );
}

TEST_CASE( "グラデーションの混ぜ方: 1 ピクセル分の幅は値の変わり方と合い、急な境目はその幅で混ぜる" )
{
    const glm::vec4 shapes[] = { glm::vec4( 0, 0, 80, 60 ), glm::vec4( 50, 40, 70, 30 ), glm::vec4( 50, 40, 0.2f, 0 ) };
    for( u32 shape = 0; shape < 3; ++shape )
    {
        CAPTURE( shape );
        const glm::vec2 p( 71.0f, 63.0f );
        const auto at = [ & ]( glm::vec2 q ) { return gradient::parameter( shape, q, shapes[ shape ] ).x; };
        const glm::vec2 slope( at( p + glm::vec2( 0.5f, 0 ) ) - at( p - glm::vec2( 0.5f, 0 ) ), at( p + glm::vec2( 0, 0.5f ) ) - at( p - glm::vec2( 0, 0.5f ) ) );
        CHECK( gradient::parameter( shape, p, shapes[ shape ] ).y == Approx( glm::length( slope ) ).epsilon( 0.01 ) );
    }
    CHECK( gradient::blend( 0.25f, 0.0f, 1.0f, 0.01f ) == Approx( 0.25f ) );
    CHECK( gradient::blend( 0.5f, 0.5f, 0.5f, 0.02f ) == Approx( 0.5f ) );   // 同じ位置の 2 色
    CHECK( gradient::blend( 0.49f, 0.5f, 0.5f, 0.02f ) == Approx( 0.0f ) );
    CHECK( gradient::blend( 0.51f, 0.5f, 0.5f, 0.02f ) == Approx( 1.0f ) );
    CHECK( gradient::wrap( 0.75f, 0.1f, 0.3f ) == Approx( 0.15f ) );
    CHECK( gradient::wrap( -0.05f, 0.1f, 0.3f ) == Approx( 0.25f ) );
}

TEST_CASE( "グラデーションの命令: 色の数・形・繰り返し。1 色は単色、同じ位置だけなら繰り返さない、見えなければ足さない" )
{
    gradient_style g = gradient_style::radial( red, blue );
    g.repeating = true;
    const u32 bits = geometry( g, box( 10, 10 ) ).color2;
    CHECK( ( bits & shader::ui_gradient_count_mask ) == 2 );
    CHECK( ( ( bits >> shader::ui_gradient_shape_shift ) & 0xFFu ) == gradient::shape_radial );
    CHECK( ( bits & shader::ui_gradient_repeats ) != 0 );
    g.stops = { { red, offset_length( 5.0f ) }, { blue, offset_length( 5.0f ) } };
    CHECK( ( geometry( g, box( 10, 10 ) ).color2 & shader::ui_gradient_repeats ) == 0 );

    draw_list list;
    g.stops = { { red, {} } };
    list.add_box( box( 10, 10 ), { .gradient = g } );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_box );
    CHECK( list.primitives()[ 0 ].color == red.packed() );
    list.add_box( box( 10, 10 ), { .gradient = gradient_style::linear( color::transparent(), color::transparent() ) } );
    CHECK( list.primitives().size() == 1 );
}

TEST_CASE( "内側の影: 四角の中だけに、ずらして縮めた穴の外を塗る。穴が無くなれば全体" )
{
    draw_list list;
    list.add_shadow( box( 100, 60 ), { .shadow = red, .offset = glm::vec2( 3, 4 ), .blur = 8.0f, .spread = 5.0f, .radius = corner_radii::all( 9.0f ), .inset = true } );
    REQUIRE( list.primitives().size() == 1 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_inset_shadow );
    CHECK( p.rect == glm::vec4( 0, 0, 100, 60 ) );
    const shader::ui_shadow shadow = shader::ui_shadow_of( p );
    CHECK( shadow.sigma == 4.0f );
    const shader::ui_shadow_shape hole = shader::ui_shape_of( shadow, true );
    CHECK( hole.rect == glm::vec4( 8, 9, 98, 59 ) );
    CHECK( hole.radii == glm::vec4( 4.0f ) );

    list.clear();
    list.add_shadow( box( 100, 60 ), { .shadow = red, .spread = 40.0f, .inset = true } );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( shader::ui_shape_of( shader::ui_shadow_of( list.primitives()[ 0 ] ), true ).rect.z < -1000.0f );   // 穴は届かない所にある
}

TEST_CASE( "外側の影: 角の半径より大きく縮めても、くり抜く四角の角は元の丸みのまま。描く範囲は縮めた形とぼかしの広がり" )
{
    draw_list list;
    list.add_shadow( box( 100, 60 ), { .shadow = red, .offset = glm::vec2( 0, 8 ), .blur = 16.0f, .spread = -12.0f, .radius = corner_radii::all( 10.0f ) } );
    REQUIRE( list.primitives().size() == 1 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_shadow );
    const shader::ui_shadow shadow = shader::ui_shadow_of( p );
    CHECK( shadow.box == glm::vec4( 0, 0, 100, 60 ) );
    CHECK( shadow.radii == glm::vec4( 10.0f ) );
    const shader::ui_shadow_shape shape = shader::ui_shape_of( shadow, false );
    CHECK( shape.rect == glm::vec4( 12, 20, 88, 56 ) );
    CHECK( shape.radii == glm::vec4( 0.0f ) );
    CHECK( list.bounds_of( p ) == rect{ { -12, -4 }, { 112, 80 } } );

    list.clear();
    list.add_shadow( box( 100, 60 ), { .shadow = red, .blur = 16.0f, .spread = -30.0f } );
    CHECK( list.primitives().empty() );   // 形が無くなるほど縮めた影は無い
}

TEST_CASE( "影の並び: 前のものほど手前に描く。外側は背景の下、内側は背景の上で枠線の内側" )
{
    text_system text;
    document doc( text );
    const node n = doc.create( doc.root() );
    layout_style& l = doc.edit_layout( n );
    l.width = length::px( 100.0f );
    l.height = length::px( 50.0f );
    visual_style& v = doc.edit_visual( n );
    v.background.fill = color::white();
    v.background.radius = corner_radii::all( 6.0f );
    v.background.border = border_style::all( 2.0f, color::rgb( 0x111111 ) );
    v.shadows = { { .shadow = color::rgb( 1 ), .inset = true }, { .shadow = color::rgb( 2 ) }, { .shadow = color::rgb( 3 ), .inset = true }, { .shadow = color::rgb( 4 ) } };
    doc.update( glm::vec2( 400.0f ), 2.0f );
    draw_list list;
    doc.paint( list );
    const auto p = list.primitives();
    REQUIRE( p.size() == 5 );
    CHECK( p[ 0 ].color == color::rgb( 4 ).packed() );
    CHECK( p[ 1 ].color == color::rgb( 2 ).packed() );
    CHECK( p[ 2 ].kind == shader::ui_kind_box );
    CHECK( p[ 3 ].color == color::rgb( 3 ).packed() );
    CHECK( p[ 4 ].color == color::rgb( 1 ).packed() );
    const glm::vec4 inner = p[ 2 ].rect + glm::vec4( 4.0f, 4.0f, -4.0f, -4.0f );
    CHECK( p[ 4 ].rect == inner );
    CHECK( p[ 4 ].radii == glm::vec4( 8.0f ) );
}

TEST_CASE( "影の並びのトランジション: 足りない影は透明から現れる。内側と外側の組はすぐに変わる" )
{
    text_system text;
    document doc( text );
    style_sheet sheet;
    REQUIRE( parse_style_sheet( R"nss(
        .a { box-shadow: 0 2px 4px #000000; transition: box-shadow 1s linear; }
        .a.more { box-shadow: 0 6px 4px #000000, 0 0 10px #ff0000; }
        .a.inside { box-shadow: inset 0 6px 4px #000000; }
    )nss", sheet, "shadow.nss" ).messages.empty() );
    doc.set_style_sheet( &sheet );
    const node n = doc.create( doc.root(), "a" );
    doc.edit_layout( n ).width = length::px( 40.0f );
    doc.edit_layout( n ).height = length::px( 40.0f );
    const auto step = [ & ]( float seconds ) { doc.update( glm::vec2( 400.0f ), 1.0f, seconds ); };
    step( 0.0f );
    doc.add_class( n, "more" );
    step( 0.0f );
    step( 0.5f );
    const std::vector<shadow_style> middle = doc.visual( n ).shadows;
    REQUIRE( middle.size() == 2 );
    CHECK( middle[ 0 ].offset.y == Approx( 4.0f ) );
    CHECK( middle[ 1 ].blur == Approx( 10.0f ) );
    CHECK( middle[ 1 ].shadow.a == 128 );
    step( 1.0f );
    CHECK( doc.visual( n ).shadows[ 1 ].shadow == red );

    doc.remove_class( n, "more" );
    step( 0.0f );
    step( 0.5f );
    CHECK( doc.visual( n ).shadows.size() == 2 );
    step( 1.0f );
    CHECK( doc.visual( n ).shadows.size() == 1 );

    doc.add_class( n, "inside" );
    step( 0.0f );
    step( 0.1f );
    REQUIRE( doc.visual( n ).shadows.size() == 1 );
    CHECK( doc.visual( n ).shadows[ 0 ].inset );
    CHECK( doc.visual( n ).shadows[ 0 ].offset.y == Approx( 6.0f ) );
}
