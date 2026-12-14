// CPU で作る環境光(ne/render/environment_bake.h): パノラマ → プリフィルタしたキューブマップ(半精度)と照度 ÷ π の SH

#include "ne/interop/sampling.h"
#include "ne/render/environment_bake.h"

#include <doctest/doctest.h>

#include <glm/gtc/packing.hpp>

#include <numbers>

using namespace ne;
using namespace ne::render;

namespace
{
    environment_panorama make_panorama( u32 width, u32 height, glm::vec3 ( *radiance )( const glm::vec3& ) )
    {
        environment_panorama p{ width, height, {} };
        for( u32 y = 0; y < height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                const glm::vec2 uv( ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( width ), ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( height ) );
                p.radiance.push_back( radiance( shader::sampling::panorama_direction( uv ) ) );
            }
        }
        return p;
    }

    glm::vec3 texel_at( const baked_environment& e, u32 face, u32 mip, u32 x, u32 y )
    {
        const u32 size = std::max( e.face_size >> mip, 1u );
        const std::size_t i = baked_texel_offset( e, face, mip ) + ( std::size_t{ y } * size + x ) * 4;
        return { glm::unpackHalf1x16( e.texels[ i ] ), glm::unpackHalf1x16( e.texels[ i + 1 ] ), glm::unpackHalf1x16( e.texels[ i + 2 ] ) };
    }

    glm::vec3 evaluate( const baked_environment& e, const glm::vec3& n )
    {
        const shader::sh9_basis basis = shader::sh9_basis_at( n );
        glm::vec3 sum( 0.0f );
        for( u32 k = 0; k < shader::sh9_count; ++k )
        {
            sum += e.irradiance_sh[ k ] * basis.value[ k ];
        }
        return sum;
    }
}

TEST_CASE( "sampling: パノラマの uv と向きは行き来でき、上の行が真上、u = 0.5 が −Z。キューブの面の画素の向きと立体角" )
{
    namespace sampling = shader::sampling;
    for( const glm::vec3 d : { glm::vec3( 0.3f, 0.5f, -0.8f ), glm::vec3( -0.6f, -0.2f, 0.7f ), glm::vec3( 0.9f, 0.1f, 0.1f ) } )
    {
        const glm::vec3 n = glm::normalize( d );
        const glm::vec3 back = sampling::panorama_direction( sampling::panorama_uv( n ) );
        CHECK( glm::length( back - n ) < 1e-5f );
    }
    CHECK( sampling::panorama_direction( { 0.5f, 0.0f } ).y == doctest::Approx( 1.0f ) );
    CHECK( glm::length( sampling::panorama_direction( { 0.5f, 0.5f } ) - glm::vec3( 0.0f, 0.0f, -1.0f ) ) < 1e-5f );

    // +Z の面(D3D)の中心は ne の −Z。全部の画素の立体角を足すと 4π
    CHECK( glm::length( sampling::cube_texel_at( 4, 7, 7, 16 ).direction - glm::normalize( glm::vec3( 1.0f / 16.0f * -1.0f, 1.0f / 16.0f, -1.0f ) ) ) < 1e-5f );
    float total = 0.0f;
    for( u32 face = 0; face < 6; ++face )
    {
        for( u32 y = 0; y < 16; ++y )
        {
            for( u32 x = 0; x < 16; ++x )
            {
                total += sampling::cube_texel_at( face, x, y, 16 ).solid_angle;
            }
        }
    }
    CHECK( total == doctest::Approx( 4.0f * std::numbers::pi_v<float> ).epsilon( 0.01 ) );

    // 余弦の向きは法線の側。GGX の見本は α が小さいほど法線に寄る
    const glm::vec3 n = glm::normalize( glm::vec3( 0.2f, 0.9f, -0.3f ) );
    for( u32 i = 0; i < 16; ++i )
    {
        CHECK( glm::dot( sampling::cosine_direction( n, sampling::hammersley( i, 16 ) ), n ) > 0.0f );
    }
    CHECK( sampling::sample_ggx( { 0.3f, 0.5f }, 0.1f ).z > sampling::sample_ggx( { 0.3f, 0.5f }, 0.8f ).z );
    CHECK( sampling::hammersley( 1, 4 ) == glm::vec2( 0.375f, 0.5f ) );
}

TEST_CASE( "environment_bake: 一様な空はどの面・どの mip も同じ放射輝度で、SH の照度 ÷ π もその値" )
{
    const environment_panorama sky = make_panorama( 64, 32, []( const glm::vec3& ) { return glm::vec3( 1.0f, 2.0f, 4.0f ); } );
    const baked_environment e = bake_environment( sky, { .face_size = 16, .sample_count = 32 } );
    CHECK( e.face_size == 16 );
    CHECK( e.mip_count == 5 );   // 16, 8, 4, 2, 1
    CHECK( e.texels.size() == 6u * ( 256u + 64u + 16u + 4u + 1u ) * 4u );
    for( u32 face = 0; face < 6; ++face )
    {
        for( u32 mip = 0; mip < e.mip_count; ++mip )
        {
            CAPTURE( face );
            CAPTURE( mip );
            const glm::vec3 c = texel_at( e, face, mip, 0, 0 );
            CHECK( c.r == doctest::Approx( 1.0f ).epsilon( 0.01 ) );
            CHECK( c.b == doctest::Approx( 4.0f ).epsilon( 0.01 ) );
        }
    }
    for( const glm::vec3 n : { glm::vec3( 0, 1, 0 ), glm::vec3( 1, 0, 0 ), glm::vec3( 0, 0, -1 ) } )
    {
        const glm::vec3 irradiance = evaluate( e, n );
        CHECK( irradiance.r == doctest::Approx( 1.0f ).epsilon( 0.01 ) );
        CHECK( irradiance.b == doctest::Approx( 4.0f ).epsilon( 0.01 ) );
    }
}

TEST_CASE( "environment_bake: 上半分だけ明るい空は、+Y の面が明るく −Y の面が暗い。粗い mip ほどぼけ、SH は上向きで約 1、下向きで約 0" )
{
    const environment_panorama sky = make_panorama( 128, 64, []( const glm::vec3& d ) { return glm::vec3( d.y > 0.0f ? 1.0f : 0.0f ); } );
    const baked_environment e = bake_environment( sky, { .face_size = 16, .sample_count = 64 } );
    CHECK( texel_at( e, 2, 0, 8, 8 ).r == doctest::Approx( 1.0f ).epsilon( 0.01 ) );   // +Y
    CHECK( texel_at( e, 3, 0, 8, 8 ).r < 0.01f );                                       // −Y
    // +X の面の上の端は明るく、下の端は暗い(D3D の面の t は下)
    CHECK( texel_at( e, 0, 0, 8, 0 ).r > 0.9f );
    CHECK( texel_at( e, 0, 0, 8, 15 ).r < 0.1f );
    // 地平線のすぐ上は、粗い mip ほど下の暗さが混ざる
    const float sharp = texel_at( e, 0, 1, 4, 3 ).r;
    const float rough = texel_at( e, 0, 3, 1, 0 ).r;
    CHECK( rough < sharp );
    CHECK( evaluate( e, glm::vec3( 0, 1, 0 ) ).r == doctest::Approx( 1.0f ).epsilon( 0.05 ) );
    CHECK( evaluate( e, glm::vec3( 0, -1, 0 ) ).r == doctest::Approx( 0.0f ).epsilon( 0.06 ) );
    CHECK( evaluate( e, glm::vec3( 1, 0, 0 ) ).r == doctest::Approx( 0.5f ).epsilon( 0.05 ) );
}
