// 照度のボリューム: SH L1 の射影と照度、テクセルと half の変換、レベルの数、ブリックの置き方と引き方、.nirvol の読み書きと CPU で読む値、
// ベイクするプローブのまとめ方と、物の中のプローブの埋め方

#include "ne/asset/irradiance_volume_file.h"
#include "ne/render/irradiance_volume.h"

#include "ne/interop/irradiance_volume.h"

#include <doctest/doctest.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ne;
using namespace ne::render;

namespace
{
    namespace ivf = asset::irradiance_volume_format;

    // 球の上にほぼ均等に並べた向き(フィボナッチ格子)
    std::vector<glm::vec3> sphere_directions( u32 count )
    {
        std::vector<glm::vec3> out;
        const float golden = glm::pi<float>() * ( 3.0f - std::sqrt( 5.0f ) );
        for( u32 i = 0; i < count; ++i )
        {
            const float y = 1.0f - 2.0f * ( static_cast<float>( i ) + 0.5f ) / static_cast<float>( count );
            const float r = std::sqrt( 1.0f - y * y );
            const float a = golden * static_cast<float>( i );
            out.push_back( glm::vec3( r * std::cos( a ), y, r * std::sin( a ) ) );
        }
        return out;
    }

    // 向きごとの放射輝度 radiance( 向き ) を射影する
    template <class F>
    shader::sh_l1::rgb project( F&& radiance )
    {
        const std::vector<glm::vec3> directions = sphere_directions( 4096 );
        const float weight = 4.0f * glm::pi<float>() / static_cast<float>( directions.size() );
        shader::sh_l1::rgb sh = shader::sh_l1::zero();
        for( const glm::vec3& d : directions )
        {
            sh = shader::sh_l1::add( sh, d, radiance( d ), weight );
        }
        return sh;
    }

    // 角に静的な物がある、32 × 8 × 32 m のボリューム(レベル 0 の間隔 8 m、一番細かい間隔 2 m で 3 レベル)
    irradiance_volume_layout corner_layout( u32 max_bricks = ivf::max_bricks )
    {
        const irradiance_volume_shape shape{ .size = glm::vec3( 32.0f, 8.0f, 32.0f ), .coarse_spacing = 8.0f, .fine_spacing = 2.0f, .surface_distance = 1.0f };
        const math::box wall{ .min = glm::vec3( -14.0f, -4.0f, -14.0f ), .max = glm::vec3( -12.0f, -3.0f, -12.0f ) };
        return place_irradiance_volume( shape, std::span( &wall, 1 ), max_bricks );
    }
}

TEST_CASE( "照度のボリューム: どの向きからも同じ放射輝度なら、照度 ÷ π はどの法線でもその値になる" )
{
    const glm::vec3 radiance( 1.0f, 0.5f, 0.25f );
    const shader::sh_l1::rgb sh = project( [ & ]( glm::vec3 ) { return radiance; } );
    for( const glm::vec3& n : { glm::vec3( 0, 1, 0 ), glm::vec3( 0, -1, 0 ), glm::vec3( 1, 0, 0 ), glm::normalize( glm::vec3( 1, -2, 3 ) ) } )
    {
        const glm::vec3 e = shader::sh_l1::irradiance( sh, n );
        CHECK( e.x == doctest::Approx( radiance.x ).epsilon( 0.01 ) );
        CHECK( e.y == doctest::Approx( radiance.y ).epsilon( 0.01 ) );
        CHECK( e.z == doctest::Approx( radiance.z ).epsilon( 0.01 ) );
    }
}

TEST_CASE( "照度のボリューム: 上からだけ来る光は、上向きの面ほど明るく、下向きでも負にならず、全方向の平均は線形の式と同じ" )
{
    const shader::sh_l1::rgb sh = project( []( glm::vec3 d ) { return d.y > 0.9f ? glm::vec3( 10.0f ) : glm::vec3( 0.0f ); } );
    const float up = shader::sh_l1::irradiance( sh, glm::vec3( 0, 1, 0 ) ).x;
    const float side = shader::sh_l1::irradiance( sh, glm::vec3( 1, 0, 0 ) ).x;
    const float down = shader::sh_l1::irradiance( sh, glm::vec3( 0, -1, 0 ) ).x;
    CHECK( up > side );
    CHECK( side > down );
    CHECK( down >= 0.0f );
    CHECK( sh.r.x * shader::sh_l1::basis0 - glm::length( glm::vec3( sh.r.w, sh.r.y, sh.r.z ) ) * shader::sh_l1::basis1 * shader::sh_l1::cosine_band1 <
           0.0f );   // 線形の式なら下向きは負になる光
    float sum = 0.0f;
    const std::vector<glm::vec3> normals = sphere_directions( 4096 );
    for( const glm::vec3& n : normals )
    {
        sum += shader::sh_l1::irradiance( sh, n ).x;
    }
    CHECK( sum / static_cast<float>( normals.size() ) == doctest::Approx( sh.r.x * shader::sh_l1::basis0 ).epsilon( 0.01 ) );
}

TEST_CASE( "照度のボリューム: テクセルと half への変換は戻る" )
{
    shader::sh_l1::rgb sh;
    sh.r = glm::vec4( 1.0f, 0.25f, -0.5f, 0.125f );
    sh.g = glm::vec4( 2.0f, -0.25f, 0.5f, 0.75f );
    sh.b = glm::vec4( 3.0f, 0.375f, 0.625f, -1.0f );
    const shader::irradiance_texels t = shader::irradiance_texels_of( sh );
    const shader::sh_l1::rgb back = shader::irradiance_sh_of( t.t0, t.t1, t.t2 );
    CHECK( back.r == sh.r );
    CHECK( back.g == sh.g );
    CHECK( back.b == sh.b );
    const shader::sh_l1::rgb unpacked = unpack_irradiance_probe( pack_irradiance_probe( sh ) );
    CHECK( unpacked.r == sh.r );   // half で表せる値
    CHECK( unpacked.b == sh.b );
}

TEST_CASE( "照度のボリューム: レベルの数は間隔の比の log2 を丸めて 1 を足したもの(1〜上限)" )
{
    CHECK( irradiance_volume_levels( 8.0f, 1.0f ) == 4 );
    CHECK( irradiance_volume_levels( 8.0f, 8.0f ) == 1 );
    CHECK( irradiance_volume_levels( 8.0f, 16.0f ) == 1 );
    CHECK( irradiance_volume_levels( 8.0f, 3.0f ) == 2 );
    CHECK( irradiance_volume_levels( 8.0f, 0.01f ) == ivf::max_levels );
}

TEST_CASE( "照度のボリューム: 静的な物の近くのブリックだけを細かくし、ボリュームの外の子は値を持たない" )
{
    const irradiance_volume_layout layout = corner_layout();
    CHECK( layout.levels == 3 );
    CHECK( layout.top_counts == glm::uvec3( 1 ) );
    // レベル 0(32 m)を 8 つ(16 m)に分け、高さ 8 m に入る下の 4 つだけが値を持つ。角の 1 つをさらに 8 つ(8 m)に分け、下の 4 つ
    CHECK( layout.bricks.size() == 3 + 4 );
    CHECK( layout.nodes.size() == 2 * 8 );

    const auto near_wall = layout.find( glm::vec3( -13.0f, -3.5f, -13.0f ) );
    REQUIRE( near_wall );
    CHECK( layout.bricks[ near_wall->brick ].level == 2 );
    const auto far_corner = layout.find( glm::vec3( 15.0f, 3.0f, 15.0f ) );
    REQUIRE( far_corner );
    CHECK( layout.bricks[ far_corner->brick ].level == 1 );
    CHECK_FALSE( layout.find( glm::vec3( 0.0f, 5.0f, 0.0f ) ) );   // ボリュームの外

    // 引いた位置は、ブリックの角 + プローブの単位の位置 × 間隔
    const glm::vec3 p( 3.0f, -1.0f, -7.0f );
    const auto found = layout.find( p );
    REQUIRE( found );
    const glm::vec3 back = layout.brick_origin( found->brick ) + found->position * layout.spacing( layout.bricks[ found->brick ].level );
    CHECK( back.x == doctest::Approx( p.x ) );
    CHECK( back.y == doctest::Approx( p.y ) );
    CHECK( back.z == doctest::Approx( p.z ) );
    CHECK( layout.probe_position( found->brick, shader::irradiance_probe_index( glm::uvec3( 4 ) ) ) ==
           layout.brick_origin( found->brick ) + glm::vec3( 4.0f * layout.spacing( layout.bricks[ found->brick ].level ) ) );
}

TEST_CASE( "照度のボリューム: ブリックが上限を超えるなら、そこから細かくしない" )
{
    const irradiance_volume_layout layout = corner_layout( 4 );
    CHECK( layout.bricks.size() == 1 );
    CHECK( layout.nodes.empty() );
    REQUIRE( layout.find( glm::vec3( -13.0f, -3.5f, -13.0f ) ) );
}

TEST_CASE( "照度のボリューム: .nirvol を書いて読むと同じ値になり、CPU で読む照度はプローブの値。参照が範囲の外なら読まない" )
{
    irradiance_volume_data data;
    data.id = guid{ 3, 9 };
    data.layout = corner_layout();
    const glm::vec3 radiance( 1.0f, 0.5f, 0.25f );
    const ivf::probe probe = pack_irradiance_probe( project( [ & ]( glm::vec3 ) { return radiance; } ) );
    data.probes.assign( data.layout.bricks.size() * ivf::brick_probe_count, probe );

    const std::vector<std::byte> file = write_irradiance_volume( data );
    auto loaded = irradiance_volume_data::load( file, data.id );
    REQUIRE( loaded );
    CHECK( loaded->layout.levels == data.layout.levels );
    CHECK( loaded->layout.top == data.layout.top );
    CHECK( loaded->layout.nodes == data.layout.nodes );
    CHECK( loaded->layout.bricks.size() == data.layout.bricks.size() );
    CHECK( loaded->probes.size() == data.probes.size() );
    const std::optional<glm::vec3> e = loaded->sample( glm::vec3( -13.0f, -3.5f, -13.0f ), glm::vec3( 0.0f, 0.0f, 1.0f ) );
    REQUIRE( e );
    CHECK( e->x == doctest::Approx( radiance.x ).epsilon( 0.01 ) );
    CHECK( e->z == doctest::Approx( radiance.z ).epsilon( 0.01 ) );
    CHECK_FALSE( loaded->sample( glm::vec3( 0.0f, 5.0f, 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ) );

    CHECK_FALSE( irradiance_volume_data::load( file, guid{ 1, 1 } ) );   // GUID が違う

    data.layout.top[ 0 ] = ivf::entry_node | 99u;
    CHECK_FALSE( irradiance_volume_data::load( write_irradiance_volume( data ), data.id ) );
}

TEST_CASE( "照度のボリューム: ベイクするプローブは、ブリックの縁で重なるものを 1 つにまとめる" )
{
    const irradiance_volume_layout layout = corner_layout();
    const glm::mat4 world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 100.0f, 0.0f, 0.0f ) );
    const irradiance_probe_set set = irradiance_probe_set_of( layout, world );
    REQUIRE( set.of_probe.size() == layout.bricks.size() * ivf::brick_probe_count );
    CHECK( set.positions.size() < set.of_probe.size() );
    for( u32 brick = 0; brick < layout.bricks.size(); ++brick )
    {
        for( u32 probe = 0; probe < ivf::brick_probe_count; ++probe )
        {
            const glm::vec3 expected = layout.probe_position( brick, probe ) + glm::vec3( 100.0f, 0.0f, 0.0f );
            const glm::vec3 actual = set.positions[ set.of_probe[ brick * ivf::brick_probe_count + probe ] ];
            REQUIRE( glm::length( actual - expected ) < 1e-3f );
        }
    }
}

TEST_CASE( "照度のボリューム: 物の中のプローブは使わず、隣の使えるプローブの値で埋める。全部が物の中なら 0" )
{
    const irradiance_volume_layout layout = corner_layout();
    const irradiance_probe_set set = irradiance_probe_set_of( layout, glm::mat4( 1.0f ) );
    const glm::vec3 radiance( 1.0f, 0.5f, 0.25f );
    const shader::sh_l1::rgb good = project( [ & ]( glm::vec3 ) { return radiance; } );
    const shader::sh_l1::rgb bad = project( []( glm::vec3 ) { return glm::vec3( 100.0f ); } );
    std::vector<shader::sh_l1::rgb> sh( set.positions.size() );
    std::vector<float> back( set.positions.size() );
    for( std::size_t i = 0; i < set.positions.size(); ++i )
    {
        const bool inside = set.positions[ i ].y < -3.5f;   // 床の高さのプローブは物の中
        sh[ i ] = inside ? bad : good;
        back[ i ] = inside ? 0.8f : 0.0f;
    }
    const irradiance_volume_data data = finish_irradiance_volume( layout, glm::mat4( 1.0f ), set, sh, back, 0.25f );
    REQUIRE( data.probes.size() == set.of_probe.size() );
    const std::optional<glm::vec3> floor = data.sample( glm::vec3( 10.0f, -4.0f, 10.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    REQUIRE( floor );
    CHECK( floor->x == doctest::Approx( radiance.x ).epsilon( 0.01 ) );

    std::fill( back.begin(), back.end(), 1.0f );
    const irradiance_volume_data empty = finish_irradiance_volume( layout, glm::mat4( 1.0f ), set, sh, back, 0.25f );
    const std::optional<glm::vec3> none = empty.sample( glm::vec3( 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    REQUIRE( none );
    CHECK( none->x == 0.0f );
}

TEST_CASE( "照度のボリューム: アトラスはブリックを 25 × 5 テクセルで横に並べ、z の面を横に置く。参照の表はレベル 0 の後にノード" )
{
    CHECK( irradiance_atlas_layout_of( 1 ).width == 25 );
    CHECK( irradiance_atlas_layout_of( 1 ).height == 5 );
    const irradiance_atlas_layout wide = irradiance_atlas_layout_of( shader::irradiance_atlas_max_row_bricks + 1 );
    CHECK( wide.row_bricks == shader::irradiance_atlas_max_row_bricks );
    CHECK( wide.height == 10 );

    irradiance_volume_data data;
    data.layout = corner_layout();
    data.probes.resize( data.layout.bricks.size() * ivf::brick_probe_count );
    for( std::size_t i = 0; i < data.probes.size(); ++i )
    {
        for( u32 v = 0; v < 12; ++v )
        {
            data.probes[ i ].values[ v ] = static_cast<u16>( i * 12 + v );
        }
    }
    const irradiance_atlas_layout atlas = irradiance_atlas_layout_of( static_cast<u32>( data.layout.bricks.size() ) );
    const std::array<std::vector<u16>, 3> texels = irradiance_atlas_texels( data, atlas );
    // ブリック 2 のプローブ ( 1, 3, 4 ) は、アトラスの ( 2 × 25 + 4 × 5 + 1, 3 )
    const std::size_t probe = 2 * ivf::brick_probe_count + shader::irradiance_probe_index( glm::uvec3( 1, 3, 4 ) );
    const std::size_t texel = ( std::size_t( 3 ) * atlas.width + 2 * 25 + 4 * 5 + 1 ) * 4;
    for( u32 plane = 0; plane < 3; ++plane )
    {
        for( u32 c = 0; c < 4; ++c )
        {
            CHECK( texels[ plane ][ texel + c ] == data.probes[ probe ].values[ plane * 4 + c ] );
        }
    }

    const std::vector<u32> tree = irradiance_tree_of( data.layout );
    CHECK( tree.size() == data.layout.top.size() + data.layout.nodes.size() );
    CHECK( tree[ data.layout.top.size() ] == data.layout.nodes[ 0 ] );
    const std::vector<u32> bricks = irradiance_bricks_of( data.layout );
    REQUIRE( bricks.size() == data.layout.bricks.size() * 4 );
    CHECK( bricks[ 4 + 3 ] == data.layout.bricks[ 1 ].level );
}

TEST_CASE( "照度のボリューム: 値を作るたびに serial が変わり、コピーは同じ serial。ずらしと端の幅は間隔と大きさから決まる" )
{
    const irradiance_volume_data first;
    const irradiance_volume_data second;
    const irradiance_volume_data copy = first;
    CHECK( first.serial != second.serial );
    CHECK( copy.serial == first.serial );

    const irradiance_volume_layout layout = place_irradiance_volume( { .size = glm::vec3( 64.0f, 8.0f, 64.0f ), .coarse_spacing = 8.0f, .fine_spacing = 1.0f }, {} );
    CHECK( layout.normal_bias() == doctest::Approx( 0.25f ) );   // 一番細かい間隔 1 の 1/4
    CHECK( layout.fade_width() == doctest::Approx( 2.0f ) );     // 一番短い辺 8 の 1/4(レベル 0 の間隔の半分 4 より短い)
}

TEST_CASE( "照度のボリューム: ベイクしたときと同じかは、配置・大きさ・レベル 0 の間隔・レベルの数を配置と同じ決まりで比べる" )
{
    const irradiance_volume_shape shape{ .world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 3.0f, 0.0f, 0.0f ) ),
                                         .size = glm::vec3( 16.0f, 8.0f, 16.0f ), .coarse_spacing = 8.0f, .fine_spacing = 2.0f };
    irradiance_volume_data data;
    data.world = shape.world;
    data.layout = place_irradiance_volume( shape, {} );
    CHECK( irradiance_volume_matches( shape, data ) );

    irradiance_volume_shape flipped = shape;
    flipped.size.x = -16.0f;   // 配置は大きさの絶対値を使う
    CHECK( irradiance_volume_matches( flipped, data ) );
    irradiance_volume_shape rounded = shape;
    rounded.fine_spacing = 2.2f;   // レベルの数は同じ(3)
    CHECK( irradiance_volume_matches( rounded, data ) );

    irradiance_volume_shape moved = shape;
    moved.world = glm::mat4( 1.0f );
    CHECK_FALSE( irradiance_volume_matches( moved, data ) );
    irradiance_volume_shape bigger = shape;
    bigger.size.y = 9.0f;
    CHECK_FALSE( irradiance_volume_matches( bigger, data ) );
    irradiance_volume_shape finer = shape;
    finer.fine_spacing = 1.0f;   // レベルが 1 つ増える
    CHECK_FALSE( irradiance_volume_matches( finer, data ) );
}
