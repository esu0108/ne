// 環境マップの撮影(ne/render/environment_capture.h): 面のカメラ、6 面 → パノラマ。Radiance HDR の書き出し(ne/asset/radiance_hdr.h)

#include "ne/asset/radiance_hdr.h"
#include "ne/core/math.h"
#include "ne/interop/sampling.h"
#include "ne/render/environment_capture.h"

#include <doctest/doctest.h>

#include <limits>
#include <numbers>
#include <string>

using namespace ne;
using namespace ne::render;
namespace sampling = ne::shader::sampling;

TEST_CASE( "cube_face_view: 面の画素の向きにある点は、その面のビュー(縦の画角 90°)でその画素に写る" )
{
    const glm::vec3 eye( 1.0f, 2.0f, -3.0f );
    const glm::mat4 projection = math::perspective_reversed_z( std::numbers::pi_v<float> * 0.5f, 1.0f, 0.1f );
    constexpr u32 size = 8;
    for( u32 face = 0; face < cube_face_count; ++face )
    {
        const glm::mat4 view = cube_face_view( face, eye );
        CHECK( glm::determinant( glm::mat3( view ) ) == doctest::Approx( 1.0f ) );   // 右手系のまま(鏡に映さない)
        for( const glm::uvec2 texel : { glm::uvec2( 0, 0 ), glm::uvec2( 6, 1 ), glm::uvec2( 3, 7 ) } )
        {
            CAPTURE( face );
            CAPTURE( texel.x );
            CAPTURE( texel.y );
            const glm::vec3 point = eye + sampling::cube_texel_at( face, texel.x, texel.y, size ).direction * 5.0f;
            const glm::vec4 clip = projection * view * glm::vec4( point, 1.0f );
            const glm::vec2 ndc = glm::vec2( clip ) / clip.w;
            CHECK( ( ndc.x * 0.5f + 0.5f ) * size == doctest::Approx( texel.x + 0.5f ).epsilon( 1e-3 ) );
            CHECK( ( 0.5f - ndc.y * 0.5f ) * size == doctest::Approx( texel.y + 0.5f ).epsilon( 1e-3 ) );
        }
    }
}

TEST_CASE( "sampling::cube_coordinate_of: 面の画素の向きから、その面と位置に戻る" )
{
    constexpr u32 size = 16;
    for( u32 face = 0; face < cube_face_count; ++face )
    {
        for( const glm::uvec2 texel : { glm::uvec2( 0, 0 ), glm::uvec2( 15, 2 ), glm::uvec2( 7, 9 ) } )
        {
            const sampling::cube_coordinate at = sampling::cube_coordinate_of( sampling::cube_texel_at( face, texel.x, texel.y, size ).direction * 3.0f );
            CHECK( at.face == face );
            CHECK( at.s == doctest::Approx( ( texel.x + 0.5f ) / size * 2.0f - 1.0f ) );
            CHECK( at.t == doctest::Approx( ( texel.y + 0.5f ) / size * 2.0f - 1.0f ) );
        }
    }
}

TEST_CASE( "cube_to_panorama: 面の画素の向きで決まる値は、パノラマでもその向きの値になる(面の大きさは面ごとに違ってよい)" )
{
    const auto value = []( const glm::vec3& d ) { return d * 0.5f + 0.5f; };
    std::array<environment_capture_face, cube_face_count> faces;
    for( u32 face = 0; face < cube_face_count; ++face )
    {
        const u32 size = face % 2 == 0 ? 32 : 48;   // 描く大きさが面の大きさと違っても
        faces[ face ] = { .request = 1, .face = face, .width = size, .height = size, .radiance = {} };
        for( u32 y = 0; y < size; ++y )
        {
            for( u32 x = 0; x < size; ++x )
            {
                faces[ face ].radiance.push_back( value( sampling::cube_texel_at( face, x, y, size ).direction ) );
            }
        }
    }
    const environment_panorama panorama = cube_to_panorama( faces, 64, 32 );
    REQUIRE( panorama.width == 64 );
    REQUIRE( panorama.radiance.size() == 64u * 32u );
    float worst = 0.0f;
    for( u32 y = 0; y < panorama.height; ++y )
    {
        for( u32 x = 0; x < panorama.width; ++x )
        {
            const glm::vec3 d = sampling::panorama_direction( { ( x + 0.5f ) / 64.0f, ( y + 0.5f ) / 32.0f } );
            worst = std::max( worst, glm::length( panorama.radiance[ y * 64 + x ] - value( d ) ) );
        }
    }
    CHECK( worst < 0.05f );

    faces[ 2 ].radiance.clear();   // 届いていない面は 0
    faces[ 2 ].width = 0;
    const environment_panorama missing = cube_to_panorama( faces, 8, 4 );
    CHECK( missing.radiance[ 4 ] == glm::vec3( 0.0f ) );   // 上の行(+Y の面)
}

TEST_CASE( "asset::write_radiance_hdr: 見出しの後に、幅 8 以上なら行ごとに RLE の形、狭ければそのまま。負・NaN は 0" )
{
    std::vector<glm::vec3> wide( 32, glm::vec3( 1.0f ) );
    wide[ 1 ] = glm::vec3( -1.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f );
    const std::vector<std::byte> bytes = asset::write_radiance_hdr( 16, 2, wide );
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 16\n";
    REQUIRE( bytes.size() == header.size() + 2 * ( 4 + 4 * ( 1 + 16 ) ) );
    CHECK( std::string( reinterpret_cast<const char*>( bytes.data() ), header.size() ) == header );
    const auto at = [ & ]( std::size_t i ) { return static_cast<u8>( bytes[ header.size() + i ] ); };
    CHECK( at( 0 ) == 2 );
    CHECK( at( 1 ) == 2 );
    CHECK( at( 2 ) == 0 );
    CHECK( at( 3 ) == 16 );
    CHECK( at( 4 ) == 16 );    // R の塊(16 個)
    CHECK( at( 5 ) == 128 );   // 1.0 = 128 × 2^(129 − 136)
    CHECK( at( 6 ) == 0 );     // 負は 0
    const std::size_t exponent = 4 + 3 * 17;   // E の塊
    CHECK( at( exponent + 1 ) == 129 );
    CHECK( at( exponent + 2 ) == 0 );   // 0 の画素は指数も 0

    const std::vector<glm::vec3> narrow( 4, glm::vec3( 1.0f ) );
    CHECK( asset::write_radiance_hdr( 4, 1, narrow ).size() == std::string( "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 4\n" ).size() + 16 );
}
