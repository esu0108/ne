// ui::draw_list: 命令を GPU の形(shader::ui_primitive)に詰める規則と、切り抜き。

#include "ne/interop/ui_shapes.h"
#include "ne/ui/draw_list.h"

#include <doctest/doctest.h>

using namespace ne;
using namespace ne::ui;

namespace
{
    rect box_at( float x, float y, float w, float h )
    {
        return rect::from_size( glm::vec2( x, y ), glm::vec2( w, h ) );
    }
}

TEST_CASE( "color は CSS の 16 進数と同じで、r を最下位バイトに詰める" )
{
    constexpr color c = color::rgba( 0x11223344 );
    CHECK( c == color{ 0x11, 0x22, 0x33, 0x44 } );
    CHECK( c.packed() == 0x44332211u );
    CHECK( color::rgb( 0xFF8000 ).packed() == 0xFF0080FFu );
    CHECK( color::white().with_alpha( 0.5f ).a == 128 );
}

TEST_CASE( "fit_radii は辺に収まらない半径を、CSS と同じく全体を同じ割合で縮める" )
{
    CHECK( fit_radii( corner_radii::all( 10.0f ), glm::vec2( 100.0f, 50.0f ) ) == corner_radii::all( 10.0f ) );
    // 高さ 40 に上下 30 + 30 は入らない → 40 / 60 倍
    const corner_radii fitted = fit_radii( corner_radii::all( 30.0f ), glm::vec2( 200.0f, 40.0f ) );
    CHECK( fitted.top_left == doctest::Approx( 20.0f ) );
    CHECK( fitted.bottom_right == doctest::Approx( 20.0f ) );
    CHECK( fit_radii( { -5.0f, 0.0f, 0.0f, 0.0f }, glm::vec2( 10.0f ) ).top_left == 0.0f );
}

TEST_CASE( "add_box は四角・角・色・枠線をそのまま詰め、透明なものは省く" )
{
    draw_list list;
    list.add_box( box_at( 10, 20, 100, 40 ), { .fill = color::rgb( 0x336699 ), .radius = { 1, 2, 3, 4 },
                                               .border = border_style::all( 2.0f, color::rgb( 0xFFFFFF ) ) } );
    list.add_box( box_at( 0, 0, 10, 10 ), { .fill = color::transparent() } );                       // 何も描かない
    list.add_box( box_at( 0, 0, 10, 10 ), { .fill = color::rgb( 0x000000 ), .border = border_style::all( 3.0f, color::transparent() ) } );   // 枠線は透明なので無し

    REQUIRE( list.primitives().size() == 2 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.rect == glm::vec4( 10, 20, 110, 60 ) );
    CHECK( p.radii == glm::vec4( 1, 2, 3, 4 ) );
    CHECK( p.color == color::rgb( 0x336699 ).packed() );
    CHECK( p.border_color == 0xFFFFFFFFu );
    CHECK( p.border_width == 2.0f );
    CHECK( p.kind == shader::ui_kind_box );
    CHECK( p.clip == 0 );
    CHECK( list.primitives()[ 1 ].border_width == 0.0f );
    CHECK( list.culled_count() == 1 );
}

TEST_CASE( "グラデーションの始点と終点は、CSS の角度の向きに四角の角を通る長さ" )
{
    draw_list list;
    const color a = color::rgb( 0xFF0000 );
    const color b = color::rgb( 0x0000FF );
    list.add_box( box_at( 0, 0, 200, 100 ), { .gradient = gradient_style::linear( a, b, 180.0f ) } );   // 上から下
    list.add_box( box_at( 0, 0, 200, 100 ), { .gradient = gradient_style::linear( a, b, 90.0f ) } );    // 左から右
    list.add_box( box_at( 0, 0, 100, 100 ), { .gradient = gradient_style::linear( a, b, 45.0f ) } );    // 左下から右上

    const auto near = []( const glm::vec4& v, const glm::vec4& expected ) {
        return glm::all( glm::lessThan( glm::abs( v - expected ), glm::vec4( 1e-3f ) ) );
    };
    REQUIRE( list.primitives().size() == 3 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_gradient );
    CHECK( ( list.primitives()[ 0 ].color2 & shader::ui_gradient_count_mask ) == 2 );
    REQUIRE( list.gradient_stops().size() == 6 );
    CHECK( list.primitives()[ 1 ].texture == 2 );
    CHECK( list.gradient_stops()[ 0 ].color == a.packed() );
    CHECK( list.gradient_stops()[ 1 ].color == b.packed() );
    CHECK( list.gradient_stops()[ 0 ].position == 0.0f );
    CHECK( list.gradient_stops()[ 1 ].position == 1.0f );
    CHECK( near( list.primitives()[ 0 ].extra, glm::vec4( 100, 0, 100, 100 ) ) );
    CHECK( near( list.primitives()[ 1 ].extra, glm::vec4( 0, 50, 200, 50 ) ) );
    CHECK( near( list.primitives()[ 2 ].extra, glm::vec4( 0, 100, 100, 0 ) ) );
}

TEST_CASE( "影は offset だけずらして spread だけ広げ、σ = blur / 2。角の半径も spread だけ大きくする" )
{
    draw_list list;
    list.add_shadow( box_at( 100, 100, 50, 50 ),
                     { .shadow = color::rgba( 0x00000080 ), .offset = glm::vec2( 0, 4 ), .blur = 12.0f, .spread = 2.0f,
                       .radius = { 8.0f, 8.0f, 0.0f, 0.0f } } );
    REQUIRE( list.primitives().size() == 1 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_shadow );
    const shader::ui_shadow shadow = shader::ui_shadow_of( p );
    const shader::ui_shadow_shape shape = shader::ui_shape_of( shadow, false );
    CHECK( shape.rect == glm::vec4( 98, 102, 152, 156 ) );
    CHECK( shape.radii == glm::vec4( 10, 10, 0, 0 ) );   // 半径 0 の角は尖ったまま
    CHECK( shadow.sigma == 6.0f );
}

TEST_CASE( "画像は UV と番号を詰め、無効な番号は省く" )
{
    draw_list list;
    list.add_image( box_at( 0, 0, 64, 64 ), 7, { .tint = color::rgb( 0x808080 ), .uv = { glm::vec2( 0.5f, 0 ), glm::vec2( 1, 0.5f ) } } );
    list.add_image( box_at( 0, 0, 64, 64 ), shader::invalid_index );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_image );
    CHECK( list.primitives()[ 0 ].texture == 7 );
    CHECK( list.primitives()[ 0 ].extra == glm::vec4( 0.5f, 0, 1, 0.5f ) );
}

TEST_CASE( "切り抜き: 外に出る図形は省き、内側に収まる図形は切り抜かず、端にかかる図形だけ切り抜きの番号を持つ" )
{
    draw_list list;
    REQUIRE( list.clips().size() == 1 );   // 0 番は切り抜きなし
    list.push_clip( box_at( 0, 0, 100, 100 ), corner_radii::all( 10.0f ) );
    list.add_box( box_at( 200, 200, 10, 10 ), { .fill = color::white() } );   // 外: 省く
    list.add_box( box_at( 40, 40, 20, 20 ), { .fill = color::white() } );     // 内側(角の丸みの分より内): 切り抜かない
    list.add_box( box_at( -5, -5, 20, 20 ), { .fill = color::white() } );     // 角にかかる: 切り抜く
    list.pop_clip();
    list.add_box( box_at( 200, 200, 10, 10 ), { .fill = color::white() } );   // 切り抜きの外へ戻った

    REQUIRE( list.primitives().size() == 3 );
    CHECK( list.culled_count() == 1 );
    CHECK( list.primitives()[ 0 ].clip == 0 );
    CHECK( list.primitives()[ 1 ].clip == 1 );
    CHECK( list.primitives()[ 2 ].clip == 0 );
    REQUIRE( list.clips().size() == 2 );
    CHECK( list.clips()[ 1 ].rect == glm::vec4( 0, 0, 100, 100 ) );
    CHECK( list.clips()[ 1 ].radii == glm::vec4( 10 ) );
    CHECK( list.clip_depth() == 0 );
}

TEST_CASE( "入れ子の切り抜きは外側の矩形と重ね、重ならなければ以後の命令をすべて省く" )
{
    draw_list list;
    list.push_clip( box_at( 0, 0, 100, 100 ) );
    list.push_clip( box_at( 50, 50, 100, 100 ), corner_radii::all( 4.0f ) );
    list.add_box( box_at( 90, 90, 30, 30 ), { .fill = color::white() } );
    REQUIRE( list.clips().size() == 3 );
    CHECK( list.clips()[ 2 ].rect == glm::vec4( 50, 50, 150, 150 ) );   // 角の丸みは自分の四角に付く
    CHECK( list.clips()[ 2 ].bounds == glm::vec4( 50, 50, 100, 100 ) ); // 外側と重ねた範囲
    CHECK( list.primitives()[ 0 ].clip == 2 );
    list.pop_clip();
    list.pop_clip();

    list.push_clip( box_at( 0, 0, 10, 10 ) );
    list.push_clip( box_at( 20, 20, 10, 10 ) );   // 重ならない
    list.add_box( box_at( 0, 0, 100, 100 ), { .fill = color::white() } );
    CHECK( list.primitives().size() == 1 );
    CHECK( list.culled_count() == 1 );
}

TEST_CASE( "clear() は命令と切り抜きを空にし、0 番の切り抜きを残す" )
{
    draw_list list;
    list.push_clip( box_at( 0, 0, 10, 10 ) );
    list.add_box( box_at( 0, 0, 5, 5 ), { .fill = color::white() } );
    list.clear();
    CHECK( list.empty() );
    CHECK( list.clips().size() == 1 );
    CHECK( list.clip_depth() == 0 );
    CHECK( list.culled_count() == 0 );
}

TEST_CASE( "add_box の枠線: 4 辺同じなら図形だけ。辺ごとに違えば表に足して番号を付け、見えない辺は太さ 0 にそろえる" )
{
    draw_list list;
    const color red = color::rgb( 0xFF0000 );
    const color blue = color::rgb( 0x0000FF );
    list.add_box( box_at( 0, 0, 10, 10 ), { .fill = red, .border = border_style::all( 1.0f, blue ) } );
    border_style sides;
    sides.top = { 2.0f, red };
    sides.left = { 3.0f, blue };
    sides.bottom = { 5.0f, color::transparent() };   // 透明: 描かない
    list.add_box( box_at( 0, 0, 10, 10 ), { .border = sides } );
    border_style hidden;
    hidden.top = { 0.0f, red };
    list.add_box( box_at( 0, 0, 10, 10 ), { .border = hidden } );   // 塗りも見える辺も無い: 省く
    list.add_image( box_at( 0, 0, 10, 10 ), 7u, { .border = sides } );

    REQUIRE( list.primitives().size() == 3 );
    CHECK( list.primitives()[ 0 ].reserved == 0u );
    CHECK( list.primitives()[ 0 ].border_width == 1.0f );
    const shader::ui_primitive& p = list.primitives()[ 1 ];
    CHECK( p.border_width == 0.0f );
    REQUIRE( p.reserved == 1u );
    REQUIRE( list.borders().size() == 3 );   // 0 番は使わない
    const shader::ui_border& b = list.borders()[ 1 ];
    CHECK( b.widths == glm::vec4( 2.0f, 0.0f, 0.0f, 3.0f ) );   // 上 右 下 左
    CHECK( b.colors.x == red.packed() );
    CHECK( b.colors.w == blue.packed() );
    CHECK( b.colors.z == 0u );
    CHECK( list.primitives()[ 2 ].reserved == 2u );
    CHECK( list.culled_count() == 1 );

    const u64 before = list.content_hash();
    list.clear();
    list.add_box( box_at( 0, 0, 10, 10 ), { .fill = red, .border = border_style::all( 1.0f, blue ) } );
    border_style other = sides;
    other.left.fill = red;
    list.add_box( box_at( 0, 0, 10, 10 ), { .border = other } );
    list.add_image( box_at( 0, 0, 10, 10 ), 7u, { .border = sides } );
    CHECK( list.content_hash() != before );   // 表の中身もハッシュに入る
    CHECK( list.borders().size() == 3 );
}
