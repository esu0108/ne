// テクスチャの変換(texture_builder): BC7 / BC5 に圧縮した mip 0 を展開し、元の画像との PSNR を確認する

#include "texture_builder.h"

#include "ne/asset/texture_file.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <bc7decomp.h>
#include <rgbcx.h>
#include <stb_image.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>

using namespace ne;
namespace tf = ne::asset::texture_format;

namespace
{
    const std::filesystem::path bottle = std::filesystem::path( NE_TEST_ASSETS ) / "models/water_bottle";

    using test::read_file;

    struct image
    {
        std::unique_ptr<stbi_uc, decltype( &stbi_image_free )> pixels{ nullptr, &stbi_image_free };
        int width = 0;
        int height = 0;

        explicit image( std::span<const std::byte> file )
        {
            int channels = 0;
            pixels.reset( stbi_load_from_memory( reinterpret_cast<const stbi_uc*>( file.data() ), static_cast<int>( file.size() ), &width,
                                                 &height, &channels, 4 ) );
        }
        const stbi_uc* at( int x, int y ) const { return pixels.get() + ( y * width + x ) * 4; }
    };

    // mip 0 を展開して、元の画像と比べた PSNR(dB)。channels 個のチャンネルを比べる
    double psnr( const asset::texture_file_view& texture, tf::usage usage, const image& source, const image* occlusion )
    {
        const std::span<const std::byte> blocks = texture.mip_bytes( 0 );
        const tf::mip_entry& mip = texture.mip( 0 );
        const int channels = usage == tf::usage::normal ? 2 : 3;
        double squared_error = 0.0;
        long samples = 0;
        for( u32 by = 0; by < mip.rows; ++by )
        {
            for( u32 bx = 0; bx < mip.row_pitch / 16; ++bx )
            {
                unsigned char decoded[ 16 * 4 ] = {};
                const void* block = blocks.data() + by * mip.row_pitch + bx * 16;
                if( usage == tf::usage::normal )
                {
                    rgbcx::unpack_bc5( block, decoded, 0, 1, 4 );
                }
                else
                {
                    bc7decomp::unpack_bc7( block, reinterpret_cast<bc7decomp::color_rgba*>( decoded ) );
                }
                for( int i = 0; i < 16; ++i )
                {
                    const int x = static_cast<int>( bx ) * 4 + i % 4;
                    const int y = static_cast<int>( by ) * 4 + i / 4;
                    for( int c = 0; c < channels; ++c )
                    {
                        // ORM の R は AO の画像から
                        const int reference = usage == tf::usage::orm && c == 0 ? occlusion->at( x, y )[ 0 ] : source.at( x, y )[ c ];
                        const double d = decoded[ i * 4 + c ] - reference;
                        squared_error += d * d;
                        ++samples;
                    }
                }
            }
        }
        return 10.0 * std::log10( 255.0 * 255.0 / ( squared_error / static_cast<double>( samples ) ) );
    }
}

TEST_CASE( "色・法線・ORM・自己発光を圧縮しても、元の画像に近い" )
{
    struct test_case
    {
        tf::usage usage;
        const char* file;
        const char* second_file;
        tf::pixel_format format;
    };
    const test_case cases[] = {
        { tf::usage::base_color, "WaterBottle_baseColor.png", nullptr, tf::pixel_format::bc7_srgb },
        { tf::usage::normal, "WaterBottle_normal.png", nullptr, tf::pixel_format::bc5 },
        // AO は ORM と同じ画像の R に入っている
        { tf::usage::orm, "WaterBottle_occlusionRoughnessMetallic.png", "WaterBottle_occlusionRoughnessMetallic.png", tf::pixel_format::bc7 },
        { tf::usage::emissive, "WaterBottle_emissive.png", nullptr, tf::pixel_format::bc7_srgb },
    };
    for( const test_case& c : cases )
    {
        CAPTURE( c.file );
        const std::vector<std::byte> file = read_file( bottle / c.file );
        const std::vector<std::byte> second = c.second_file ? read_file( bottle / c.second_file ) : std::vector<std::byte>{};
        cook::texture_build_info info;
        const auto built = cook::build_texture_file( c.usage, file, second, guid{ 1, 2 }, &info );
        REQUIRE_MESSAGE( built, ( built ? std::string() : built.error().message ) );

        const auto texture = asset::texture_file_view::open( built.value() );
        REQUIRE( texture );
        CHECK( texture->header().format == c.format );
        CHECK( texture->mip_count() == info.mip_count );
        CHECK( info.mip_count == 12 );   // 2048 → 1

        const image source( file );
        const image occlusion( second );
        const double quality = psnr( *texture, c.usage, source, c.second_file ? &occlusion : nullptr );
        MESSAGE( c.file << ": PSNR " << quality << " dB" );
        CHECK( quality > 35.0 );
    }
}
