// GPU の環境のベイクの結果(Windows・D3D12。本物の GPU を使う。GPU を使えなければ何もしない):
// 一様なパノラマ、上が明るいパノラマ、BC6H の誤差、BRDF の表と engine/data/brdf_lut.bin

#include "gpu_device.h"
#include "ne/asset/brdf_lut_format.h"
#include "ne/asset/environment_format.h"
#include "ne/cook/gpu_environment_baker.h"
#include "ne/interop/sh.h"
#include "ne/platform/platform.h"
#include "ne/rhi/device.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#define BCDEC_IMPLEMENTATION
#if defined( _MSC_VER )
#pragma warning( push, 0 )
#endif
#include <bcdec.h>
#if defined( _MSC_VER )
#pragma warning( pop )
#endif

#include <glm/glm.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

using namespace ne;

namespace
{
    namespace ef = asset::environment_format;

    using test::gpu;

    std::unique_ptr<cook::environment_baker> make_baker()
    {
        rhi::device* device = gpu();
        REQUIRE( device != nullptr );   // 無ければ main が組ごと飛ばす
        std::unique_ptr<cook::environment_baker> baker = cook::make_gpu_environment_baker( platform::executable_directory() / "shaders", cook::make_frame_runner( *device ) );
        REQUIRE( baker != nullptr );
        return baker;
    }

    // 上半分が top、下半分が bottom のパノラマ
    cook::panorama_image two_tone( u32 width, u32 height, glm::vec3 top, glm::vec3 bottom )
    {
        cook::panorama_image out{ .width = width, .height = height };
        for( u32 y = 0; y < height; ++y )
        {
            const glm::vec3 c = y < height / 2 ? top : bottom;
            for( u32 x = 0; x < width; ++x )
            {
                out.rgb.insert( out.rgb.end(), { c.r, c.g, c.b } );
            }
        }
        return out;
    }

    // 面 face・mip の BC6H を展開する(rgb、行を詰めて)
    std::vector<glm::vec3> decode( const cook::baked_environment& baked, u32 face, u32 mip )
    {
        u64 offset = 0;
        u64 face_bytes = 0;
        for( u32 m = 0; m < baked.mip_count; ++m )
        {
            const u64 size = ef::layout_of( baked.face_size, m ).size();
            offset += m < mip ? size : 0;
            face_bytes += size;
        }
        const std::byte* blocks = baked.cube.data() + face * face_bytes + offset;
        const u32 size = std::max( baked.face_size >> mip, 1u );
        const u32 count = ( size + 3 ) / 4;
        std::vector<glm::vec3> out( std::size_t{ count } * 4 * count * 4 );
        for( u32 by = 0; by < count; ++by )
        {
            for( u32 bx = 0; bx < count; ++bx )
            {
                float texels[ 16 * 3 ];
                bcdec_bc6h_float( blocks + ( by * count + bx ) * 16, texels, 4 * 3, 0 );
                for( u32 i = 0; i < 16; ++i )
                {
                    out[ ( by * 4 + i / 4 ) * count * 4 + bx * 4 + i % 4 ] = { texels[ i * 3 ], texels[ i * 3 + 1 ], texels[ i * 3 + 2 ] };
                }
            }
        }
        return out;
    }

    float sh_at( const cook::baked_environment& baked, glm::vec3 n, int channel )
    {
        const shader::sh9_basis basis = shader::sh9_basis_at( n );
        float sum = 0.0f;
        for( u32 i = 0; i < shader::sh9_count; ++i )
        {
            sum += baked.sh[ i ][ channel ] * basis.value[ i ];
        }
        return sum;
    }
}

TEST_CASE( "GPU の環境のベイク: 一様なパノラマは全部の面・mip が同じ値で、照度 ÷ π も同じ値" * doctest::test_suite( test::gpu_suite ) )
{
    const auto baker = make_baker();
    const glm::vec3 color( 0.5f, 1.0f, 2.0f );
    auto baked = baker->bake( two_tone( 512, 256, color, color ), { .face_size = 64, .sample_count = 64 } );
    REQUIRE_MESSAGE( baked.has_value(), ( baked ? std::string() : baked.error().message ) );
    REQUIRE( baked->mip_count == 5 );
    for( u32 face = 0; face < ef::face_count; ++face )
    {
        for( u32 mip = 0; mip < baked->mip_count; ++mip )
        {
            for( const glm::vec3 texel : decode( baked.value(), face, mip ) )
            {
                CHECK( texel.r == doctest::Approx( color.r ).epsilon( 0.03 ) );
                CHECK( texel.b == doctest::Approx( color.b ).epsilon( 0.03 ) );
            }
        }
    }
    for( const glm::vec3 n : { glm::vec3( 0, 1, 0 ), glm::vec3( 1, 0, 0 ), glm::normalize( glm::vec3( -1, -2, 3 ) ) } )
    {
        CHECK( sh_at( baked.value(), n, 0 ) == doctest::Approx( color.r ).epsilon( 0.01 ) );
        CHECK( sh_at( baked.value(), n, 2 ) == doctest::Approx( color.b ).epsilon( 0.01 ) );
    }
}

TEST_CASE( "GPU の環境のベイク: 上が明るいパノラマは +Y の面が明るく、粗いほど混ざる。照度は上向きが大きい" * doctest::test_suite( test::gpu_suite ) )
{
    const auto baker = make_baker();
    auto baked = baker->bake( two_tone( 512, 256, glm::vec3( 4.0f ), glm::vec3( 0.25f ) ), { .face_size = 32, .sample_count = 256 } );
    REQUIRE( baked.has_value() );
    const auto center = [ & ]( u32 face, u32 mip ) {
        const u32 size = std::max( baked->face_size >> mip, 1u );
        const u32 padded = ( size + 3 ) / 4 * 4;
        return decode( baked.value(), face, mip )[ ( size / 2 ) * padded + size / 2 ].g;
    };
    CHECK( center( 2, 0 ) == doctest::Approx( 4.0f ).epsilon( 0.05 ) );    // +Y
    CHECK( center( 3, 0 ) == doctest::Approx( 0.25f ).epsilon( 0.05 ) );   // -Y
    const u32 last = baked->mip_count - 1;
    CHECK( center( 2, last ) < center( 2, 0 ) );
    CHECK( center( 3, last ) > center( 3, 0 ) );
    // 照度 ÷ π: 真上は ( 4 + 0.25 ) ÷ 2 より明るく、真下は暗い。横はちょうど半分ずつ
    CHECK( sh_at( baked.value(), glm::vec3( 0, 1, 0 ), 1 ) > 3.0f );
    CHECK( sh_at( baked.value(), glm::vec3( 0, -1, 0 ), 1 ) < 1.3f );
    CHECK( sh_at( baked.value(), glm::vec3( 0, 0, -1 ), 1 ) == doctest::Approx( 2.125f ).epsilon( 0.03 ) );
}

TEST_CASE( "GPU の環境のベイク: BRDF の表は engine/data/brdf_lut.bin と同じ" * doctest::test_suite( test::gpu_suite ) )
{
    const auto baker = make_baker();
    auto table = baker->bake_brdf_lut();
    REQUIRE( table.has_value() );
    const std::vector<std::byte> committed = test::read_file( NE_TEST_BRDF_LUT );
    REQUIRE( committed.size() == asset::brdf_lut_format::file_size );
    float worst = 0.0f;
    for( std::size_t i = 0; i < committed.size() / 2; ++i )
    {
        u16 a = 0;
        u16 b = 0;
        std::memcpy( &a, table->data() + i * 2, 2 );
        std::memcpy( &b, committed.data() + i * 2, 2 );
        worst = std::max( worst, std::abs( glm::unpackHalf1x16( a ) - glm::unpackHalf1x16( b ) ) );
    }
    CHECK( worst < 2e-3f );
    // n·v = 1、粗さ 0 の近くは ( 1, 0 )
    u16 corner = 0;
    std::memcpy( &corner, table->data() + ( asset::brdf_lut_format::size - 1 ) * 4, 2 );
    CHECK( glm::unpackHalf1x16( corner ) == doctest::Approx( 1.0f ).epsilon( 0.01 ) );
}
