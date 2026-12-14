// ベジェ曲線: CPU の計算(ne/ui/bezier.h)と、draw_list::add_bezier() / add_quadratic() の図形の詰め方。

#include "ne/ui/bezier.h"
#include "ne/ui/draw_list.h"

#include <doctest/doctest.h>

#include <bit>
#include <random>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    // 総当たり: 曲線を細かく分けた点で一番近い距離
    template <class Curve>
    float brute_distance( const Curve& c, glm::vec2 p, int samples = 20000 )
    {
        float best = 1e30f;
        for( int i = 0; i <= samples; ++i )
        {
            best = std::min( best, glm::distance( c.point( static_cast<float>( i ) / static_cast<float>( samples ) ), p ) );
        }
        return best;
    }

    const cubic_bezier s_curve{ { 20, 200 }, { 220, 200 }, { 80, 20 }, { 380, 40 } };
}

TEST_CASE( "bezier: 点・向き・囲む四角・長さ・部分" )
{
    const cubic_bezier c = s_curve;
    CHECK( c.point( 0.0f ) == c.p0 );
    CHECK( c.point( 1.0f ) == c.p3 );
    CHECK( glm::length( c.tangent( 0.0f ) - glm::vec2( 1, 0 ) ) < 1e-5f );

    // 囲む四角は、細かく分けた点をすべて含み、ちょうどの大きさ
    glm::vec2 lo( 1e9f ), hi( -1e9f );
    for( int i = 0; i <= 10000; ++i )
    {
        const glm::vec2 p = c.point( static_cast<float>( i ) / 10000.0f );
        lo = glm::min( lo, p );
        hi = glm::max( hi, p );
    }
    const rect b = c.bounds();
    CHECK( glm::length( b.min - lo ) < 0.05f );
    CHECK( glm::length( b.max - hi ) < 0.05f );

    // 長さ: 細かい折れ線の長さ
    float polyline = 0.0f;
    for( int i = 0; i < 10000; ++i )
    {
        polyline += glm::distance( c.point( static_cast<float>( i ) / 10000.0f ), c.point( static_cast<float>( i + 1 ) / 10000.0f ) );
    }
    CHECK( c.length() == doctest::Approx( polyline ).epsilon( 1e-3 ) );
    const quadratic_bezier q{ { 0, 0 }, { 50, 100 }, { 100, 0 } };
    float q_polyline = 0.0f;
    for( int i = 0; i < 10000; ++i )
    {
        q_polyline += glm::distance( q.point( static_cast<float>( i ) / 10000.0f ), q.point( static_cast<float>( i + 1 ) / 10000.0f ) );
    }
    CHECK( q.length() == doctest::Approx( q_polyline ).epsilon( 1e-3 ) );

    // 部分 [0.25, 0.75] の点は、元の曲線の [0.25, 0.75] の点
    const cubic_bezier part = c.part( 0.25f, 0.75f );
    for( int i = 0; i <= 8; ++i )
    {
        const float t = static_cast<float>( i ) / 8.0f;
        CHECK( glm::distance( part.point( t ), c.point( 0.25f + t * 0.5f ) ) < 1e-3f );
    }

    // 制御点が端と重なっていても向きが出る
    const cubic_bezier degenerate{ { 0, 0 }, { 0, 0 }, { 10, 10 }, { 20, 0 } };
    CHECK( glm::length( degenerate.tangent( 0.0f ) - glm::normalize( glm::vec2( 1, 1 ) ) ) < 1e-5f );
}

TEST_CASE( "bezier: closest_point は総当たりと一致する" )
{
    std::mt19937 rng( 7 );
    std::uniform_real_distribution<float> u( -50.0f, 450.0f );
    for( int i = 0; i < 300; ++i )
    {
        const cubic_bezier c{ { u( rng ), u( rng ) }, { u( rng ), u( rng ) }, { u( rng ), u( rng ) }, { u( rng ), u( rng ) } };
        const glm::vec2 p( u( rng ), u( rng ) );
        const bezier_hit hit = closest_point( c, p );
        CHECK( hit.distance == doctest::Approx( brute_distance( c, p ) ).epsilon( 1e-3 ).scale( 1.0 ) );
        CHECK( glm::distance( hit.point, c.point( hit.t ) ) < 1e-3f );
        const quadratic_bezier q{ c.p0, c.p1, c.p3 };
        CHECK( closest_point( q, p ).distance == doctest::Approx( brute_distance( q, p ) ).epsilon( 1e-3 ).scale( 1.0 ) );
    }
}

TEST_CASE( "bezier: 2次曲線のつながりは誤差 tolerance の中、折れ線も" )
{
    for( const float tolerance : { 0.5f, 0.1f, 0.02f } )
    {
        const u32 count = quadratic_count( s_curve, tolerance );
        std::vector<quadratic_bezier> pieces( count );
        to_quadratics( s_curve, count, pieces );
        CHECK( pieces.front().p0 == s_curve.p0 );
        CHECK( glm::distance( pieces.back().p2, s_curve.p3 ) < 1e-3f );
        float worst = 0.0f;
        for( u32 i = 0; i < count; ++i )
        {
            if( i > 0 )
            {
                CHECK( glm::distance( pieces[ i ].p0, pieces[ i - 1 ].p2 ) < 1e-3f );   // つながっている
            }
            for( int k = 0; k <= 50; ++k )
            {
                const float t = ( static_cast<float>( i ) + static_cast<float>( k ) / 50.0f ) / static_cast<float>( count );
                worst = std::max( worst, glm::distance( pieces[ i ].point( static_cast<float>( k ) / 50.0f ), s_curve.point( t ) ) );
            }
        }
        CHECK( worst <= tolerance );
    }
    CHECK( quadratic_count( s_curve, 0.1f ) < quadratic_count( s_curve, 0.01f ) );
    CHECK( quadratic_count( cubic_bezier{ { 0, 0 }, { 10, 0 }, { 20, 0 }, { 30, 0 } }, 0.1f ) == 1 );   // まっすぐ

    std::vector<glm::vec2> points;
    flatten( s_curve, 0.25f, points );
    CHECK( points.front() == s_curve.p0 );
    CHECK( glm::distance( points.back(), s_curve.p3 ) < 1e-3f );
    for( std::size_t i = 0; i + 1 < points.size(); ++i )
    {
        const glm::vec2 mid = ( points[ i ] + points[ i + 1 ] ) * 0.5f;
        CHECK( closest_point( s_curve, mid ).distance <= 0.25f );
    }

    // ノードエディタの線: 両端で横向き
    const cubic_bezier wire = horizontal_wire( { 0, 0 }, { 300, 100 } );
    CHECK( glm::length( wire.tangent( 0.0f ) - glm::vec2( 1, 0 ) ) < 1e-5f );
    CHECK( glm::length( wire.tangent( 1.0f ) - glm::vec2( 1, 0 ) ) < 1e-5f );
    CHECK( horizontal_wire( { 0, 0 }, { 10, 0 } ).p1.x == 40.0f );   // 近いときは min_reach
}

TEST_CASE( "draw_list::add_bezier: 2次曲線1本が図形1つ、端の形・つなぎ目・色・点線の模様・切り抜き・変形" )
{
    draw_list list;
    list.add_bezier( s_curve.p0, s_curve.p1, s_curve.p2, s_curve.p3,
                     { .stroke = color::rgb( 0xFF0000 ), .stroke_end = color::rgb( 0x0000FF ), .width = 6.0f, .cap = line_cap::round, .dash = 8.0f,
                       .gap = 4.0f, .dash_offset = 3.0f } );
    const auto prims = list.primitives();
    const u32 expected = quadratic_count( s_curve, 0.1f );
    REQUIRE( prims.size() == expected );
    float phase = 3.0f;
    for( std::size_t i = 0; i < prims.size(); ++i )
    {
        const shader::ui_primitive& p = prims[ i ];
        CHECK( p.kind == shader::ui_kind_bezier );
        CHECK( p.border_width == 3.0f );
        const u32 start_cap = p.texture & 0xFF;
        const u32 end_cap = ( p.texture >> 8 ) & 0xFF;
        CHECK( start_cap == ( i == 0 ? shader::ui_cap_round : shader::ui_cap_joint ) );
        CHECK( end_cap == ( i + 1 == prims.size() ? shader::ui_cap_round : shader::ui_cap_joint ) );
        CHECK( ( p.texture >> 16 ) == shader::ui_cap_round );   // 点線の端
        CHECK( p.radii.z == 8.0f );
        CHECK( p.radii.w == 4.0f );
        CHECK( std::bit_cast<float>( p.color2 ) == doctest::Approx( phase ) );   // 模様の位置は続く
        const quadratic_bezier q{ { p.extra.x, p.extra.y }, { p.radii.x, p.radii.y }, { p.extra.z, p.extra.w } };
        CHECK( std::bit_cast<float>( p.reserved ) == doctest::Approx( q.length() ) );
        phase += q.length();
        // 四角は制御点を囲み、太さの半分だけ広い
        CHECK( p.rect.x <= std::min( { q.p0.x, q.p1.x, q.p2.x } ) - 3.0f + 1e-3f );
        CHECK( p.rect.w >= std::max( { q.p0.y, q.p1.y, q.p2.y } ) + 3.0f - 1e-3f );
    }
    CHECK( prims.front().color == color::rgb( 0xFF0000 ).packed() );   // 始点の色から
    CHECK( prims.back().border_color == color::rgb( 0x0000FF ).packed() );   // 終点の色へ
    CHECK( prims.front().border_color == prims[ 1 ].color );   // つなぎ目で色が続く

    // 2次曲線: 3次曲線にして描く(まっすぐなら1本)
    list.clear();
    list.add_quadratic( { 0, 0 }, { 50, 0 }, { 100, 0 }, { .width = 2.0f } );
    CHECK( list.primitives().size() == 1 );

    // 切り抜きの外は描かない。変形は制御点と太さに掛かる
    list.clear();
    list.push_clip( rect::from_size( glm::vec2( 1000 ), glm::vec2( 10 ) ) );
    list.add_bezier( s_curve.p0, s_curve.p1, s_curve.p2, s_curve.p3, { .width = 2.0f } );
    list.pop_clip();
    CHECK( list.empty() );
    CHECK( list.culled_count() >= 1 );
    list.push_transform( transform_2d::scaling( glm::vec2( 2.0f ), glm::vec2( 10, 0 ) ) );
    list.add_bezier( { 0, 0 }, { 10, 0 }, { 20, 0 }, { 30, 0 }, { .width = 2.0f } );
    list.pop_transform();
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].extra == glm::vec4( 10, 0, 70, 0 ) );
    CHECK( list.primitives()[ 0 ].border_width == 2.0f );

    // 細い線は 1 ピクセルにして薄くする(線分と同じ)
    list.clear();
    list.add_bezier( { 0, 0 }, { 10, 0 }, { 20, 0 }, { 30, 0 }, { .stroke = color::white(), .width = 0.5f } );
    CHECK( list.primitives()[ 0 ].border_width == 0.5f );
    CHECK( ( list.primitives()[ 0 ].color >> 24 ) == 128 );
}
