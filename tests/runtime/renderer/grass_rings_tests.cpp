// 草の輪の決まり(engine/src/terrain/grass_rings.h)と、葉の形の式(shaders/interop/terrain.h の terrain_grass)
#include "terrain/grass_rings.h"

#include "interop/terrain.h"

#include <doctest/doctest.h>

#include <cmath>
#include <random>

using namespace ne;

namespace
{
    terrain::grass_look meadow()
    {
        terrain::grass_look g;
        g.width = 0.03f;
        g.spacing = 0.4f;
        g.blades = 14;
        g.radius = 16.0f;
        g.rings = 5;
        return g;
    }

    // 輪の葉の量: 葉の数 × 幅 × 形 ÷ 間隔²
    float amount_of( const terrain::grass_ring& r )
    {
        return float( r.blades ) * r.width * terrain::grass_leaf_shape( r.leaf_kind, r.segments ) / ( r.spacing * r.spacing );
    }
}

TEST_CASE( "草の輪: 外の輪ほど葉の形を簡単にし、株の頂点の数は輪 2 つで半分" )
{
    const std::vector<terrain::grass_ring> rings = terrain::make_grass_rings( meadow() );
    REQUIRE( rings.size() == 5 );
    // 節は 4 → 2、その先は葉の束
    CHECK( rings[ 0 ].leaf_kind == shader::terrain_grass_leaf_blade );
    CHECK( rings[ 0 ].segments == 4u );
    CHECK( rings[ 1 ].leaf_kind == shader::terrain_grass_leaf_blade );
    CHECK( rings[ 1 ].segments == 2u );
    for( std::size_t k = 2; k < rings.size(); ++k )
    {
        CHECK( rings[ k ].leaf_kind == shader::terrain_grass_leaf_bundle );
    }
    // 一番内側は設定のまま
    CHECK( rings[ 0 ].blades == 14u );
    CHECK( rings[ 0 ].width == doctest::Approx( 0.03f ) );
    CHECK( rings[ 0 ].inner_radius == 0.0f );
    for( std::size_t k = 0; k < rings.size(); ++k )
    {
        const float scale = float( 1u << k );
        CHECK( rings[ k ].spacing == doctest::Approx( 0.4f * scale ) );
        CHECK( rings[ k ].outer_radius == doctest::Approx( 16.0f * scale ) );
        // 株 1 つの頂点の数(葉の数を整数に丸める分だけずれる)
        const float vertices = float( rings[ k ].blades * shader::terrain_grass::leaf_vertices( rings[ k ].leaf_kind, rings[ k ].segments ) );
        const float expected = 14.0f * 21.0f / std::pow( scale, shader::terrain_grass_ring_blades_power );
        CHECK( vertices == doctest::Approx( expected ).epsilon( 0.06 ) );
        if( k > 0 )
        {
            CHECK( rings[ k ].inner_radius == doctest::Approx( rings[ k - 1 ].outer_radius ) );
        }
    }
}

TEST_CASE( "草の輪: 葉の量は輪 1 つごとに決まった割合で減り、輪の外の端で次の輪の量まで間引く" )
{
    const std::vector<terrain::grass_ring> rings = terrain::make_grass_rings( meadow() );
    const float step = std::pow( 2.0f, shader::terrain_grass_amount_power );
    for( std::size_t k = 0; k + 1 < rings.size(); ++k )
    {
        CHECK( amount_of( rings[ k + 1 ] ) / amount_of( rings[ k ] ) == doctest::Approx( step ).epsilon( 1e-3 ) );
        CHECK( rings[ k ].keep_end == doctest::Approx( step ) );
    }
    CHECK( rings.back().keep_end == 1.0f );   // 一番外は fade で消す
    CHECK( terrain::grass_ring_amount( 0 ) == 1.0f );
    CHECK( terrain::grass_ring_amount( 2 ) == doctest::Approx( step * step ) );
}

TEST_CASE( "草の輪: 葉 1 枚の形は、節ごとの台形と先の三角形の面積" )
{
    // 節 1 つ = 三角形、節を増やすと 1 − taper × t² の下の面積(1 − taper ÷ 3)に近づく
    CHECK( terrain::grass_leaf_shape( shader::terrain_grass_leaf_blade, 1 ) == doctest::Approx( 0.5f ) );
    CHECK( terrain::grass_leaf_shape( shader::terrain_grass_leaf_blade, 4 ) == doctest::Approx( 0.7f ) );
    CHECK( terrain::grass_leaf_shape( shader::terrain_grass_leaf_blade, 64 ) == doctest::Approx( 1.0f - shader::terrain_grass_blade_taper / 3.0f ).epsilon( 0.01 ) );
    CHECK( shader::terrain_grass::leaf_vertices( shader::terrain_grass_leaf_blade, 4 ) == 21u );
    CHECK( shader::terrain_grass::leaf_vertices( shader::terrain_grass_leaf_blade, 2 ) == 9u );
    CHECK( shader::terrain_grass::leaf_vertices( shader::terrain_grass_leaf_bundle, 1 ) == 3u );
}

TEST_CASE( "草の輪: 葉の束の中の葉は、根元で隣とつながり、幅がほぼ一定で、先で細る" )
{
    using shader::terrain_grass::strand_cover;
    CHECK( strand_cover( 0.1f, 1.0f ) == 1.0f );                                                       // 根元の近くは持ち分をすべて覆う
    CHECK( strand_cover( 1.0f, 1.0f ) == 0.0f );                                                       // 先は幅 0
    CHECK( strand_cover( 0.9f, 0.8f ) == 0.0f );                                                       // 葉の長さより先には無い
    // 実際の幅 = 割合 × along。細り始める前は、持ち分の幅の fill 倍で一定
    CHECK( strand_cover( 0.9f, 2.0f ) * 0.9f == doctest::Approx( shader::terrain_grass_strand_fill ) );
    CHECK( strand_cover( 1.0f, 2.0f ) * 1.0f == doctest::Approx( shader::terrain_grass_strand_fill ) );
    // 1 ピクセルの 2 倍の持ち分なら、葉は 1 ピクセルより太い(細すぎて描かれない、ということが無い)
    CHECK( strand_cover( 0.6f, 1.0f ) * 0.6f * 2.0f > 1.0f );
}

TEST_CASE( "草の輪: 葉の束が覆う面積は、切り抜きの決まりを乱数で当てた割合と合う" )
{
    // terrain_grass.hlsl の grass_strand() と同じ手順: 三角形の中の点を選び、持ち分の中の位置が葉の中かを見る
    std::mt19937 random( 7 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );
    const float count = 5.0f;
    int inside = 0;
    const int tries = 400000;
    for( int i = 0; i < tries; ++i )
    {
        const float along = unit( random ), across_in_card = unit( random );   // 幅 × 長さの四角の中の点
        const float direction_unit = ( across_in_card - 0.5f ) / std::max( along, 1e-3f ) + 0.5f;
        if( direction_unit < 0.0f || direction_unit > 1.0f )
        {
            continue;   // 三角形の外
        }
        const float direction = direction_unit * count;
        const float index = std::min( std::floor( direction ), count - 1.0f );
        const float top = std::lerp( shader::terrain_grass_strand_top_min, 1.0f, unit( random ) );
        const float center = 0.5f + ( unit( random ) - 0.5f ) * shader::terrain_grass_strand_wander;
        inside += std::abs( direction - index - center ) < 0.5f * shader::terrain_grass::strand_cover( along, top ) ? 1 : 0;
    }
    const float measured = float( inside ) / float( tries );
    CHECK( terrain::grass_leaf_shape( shader::terrain_grass_leaf_bundle, 1 ) == doctest::Approx( measured ).epsilon( 0.02 ) );
    CHECK( measured < 0.5f );   // 三角形より小さい
    CHECK( measured > 0.2f );
}
