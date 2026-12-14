// CPU の画像(ne/core/image.h): 色の空間、大きさの変更、mip、正方形
#include "ne/core/image.h"

#include <doctest/doctest.h>

#include <initializer_list>

using namespace ne;

namespace
{
    image::rgba8 solid( u32 width, u32 height, std::initializer_list<u8> rgba )
    {
        image::rgba8 out{ .width = width, .height = height };
        for( u32 i = 0; i < width * height; ++i )
        {
            out.pixels.insert( out.pixels.end(), rgba );
        }
        return out;
    }
}

TEST_CASE( "image: sRGB と線形は行き来できる" )
{
    for( int i = 0; i < 256; ++i )
    {
        const float value = static_cast<float>( i ) / 255.0f;
        CHECK( image::linear_to_srgb( image::srgb_to_linear( value ) ) == doctest::Approx( value ).epsilon( 1e-4 ) );
    }
    CHECK( image::srgb_to_linear( 0.5f ) == doctest::Approx( 0.2140 ).epsilon( 1e-3 ) );
    const image::rgba8 gray = solid( 1, 1, { 128, 128, 128, 255 } );
    CHECK( image::to_rgba8( image::to_float( gray, image::encoding::srgb ), image::encoding::srgb ).pixels == gray.pixels );
    CHECK( image::to_float( gray, image::encoding::linear ).pixels[ 0 ] == doctest::Approx( 128.0 / 255.0 ) );
}

TEST_CASE( "image: 同じ色は広げても縮めても同じ色" )
{
    const image::rgba8 red = solid( 100, 60, { 255, 0, 0, 255 } );
    for( const u32 size : { 1u, 7u, 64u, 300u } )
    {
        CAPTURE( size );
        const image::rgba8 scaled = image::color_resize( red, size, size );
        REQUIRE( scaled.width == size );
        REQUIRE( scaled.height == size );
        for( u32 y = 0; y < size; ++y )
        {
            for( u32 x = 0; x < size; ++x )
            {
                REQUIRE( scaled.at( x, y )[ 0 ] == 255 );
                REQUIRE( scaled.at( x, y )[ 3 ] == 255 );
            }
        }
    }
    CHECK( image::resize( image::to_float( red, image::encoding::srgb ), 0, 4 ).empty() );
}

TEST_CASE( "image: 色は線形の空間で、不透明度を掛けて混ぜる" )
{
    // 黒と白の平均は、sRGB の値の平均(128)ではなく線形の 0.5(sRGB で約 188)
    image::rgba8 checker = solid( 2, 1, { 0, 0, 0, 255 } );
    checker.at( 1, 0 )[ 0 ] = checker.at( 1, 0 )[ 1 ] = checker.at( 1, 0 )[ 2 ] = 255;
    const image::rgba8 gray = image::color_resize( checker, 1, 1 );
    CHECK( gray.pixels[ 0 ] >= 186 );
    CHECK( gray.pixels[ 0 ] <= 190 );

    // 透明の画素の色は混ざらない(黒ずまない)。不透明度は半分
    image::rgba8 edge = solid( 2, 1, { 0, 0, 0, 0 } );
    edge.at( 0, 0 )[ 0 ] = 255;
    edge.at( 0, 0 )[ 3 ] = 255;
    const image::rgba8 merged = image::color_resize( edge, 1, 1 );
    CHECK( merged.pixels[ 0 ] == 255 );
    CHECK( merged.pixels[ 3 ] == 128 );
}

TEST_CASE( "image: 縮めるときは間の画素も平均に入る" )
{
    // 縦縞(白 1 列、黒 3 列)を 1/4 にすると、どの画素も同じ灰色(双線形のように縞を拾ったり飛ばしたりしない)
    image::rgba32f stripes{ .width = 64, .height = 1 };
    for( u32 x = 0; x < stripes.width; ++x )
    {
        const float value = x % 4 == 0 ? 1.0f : 0.0f;
        stripes.pixels.insert( stripes.pixels.end(), { value, value, value, 1.0f } );
    }
    const image::rgba32f reduced = image::resize( stripes, 16, 1 );
    for( u32 x = 1; x + 1 < reduced.width; ++x )   // 端は片側の画素が無い
    {
        CHECK( reduced.at( x, 0 )[ 0 ] == doctest::Approx( 0.25 ).epsilon( 0.05 ) );
    }
}

TEST_CASE( "image: half_size と color_mips" )
{
    image::rgba32f odd{ .width = 3, .height = 1, .pixels = { 0, 0, 0, 1, 1, 1, 1, 1, 0.5f, 0.5f, 0.5f, 1 } };
    const image::rgba32f half = image::half_size( odd );
    CHECK( half.width == 1 );
    CHECK( half.height == 1 );
    CHECK( half.pixels[ 0 ] == doctest::Approx( 0.5 ) );

    const std::vector<image::rgba8> mips = image::color_mips( solid( 5, 3, { 10, 20, 30, 255 } ) );
    REQUIRE( mips.size() == 3 );   // 5x3, 2x1, 1x1
    CHECK( mips[ 1 ].width == 2 );
    CHECK( mips[ 1 ].height == 1 );
    CHECK( mips[ 2 ].width == 1 );
    CHECK( mips[ 2 ].pixels == std::vector<u8>{ 10, 20, 30, 255 } );
    CHECK( image::color_mips( {} ).empty() );
}

TEST_CASE( "image: pad_to_square" )
{
    const image::rgba8 tall = solid( 2, 6, { 1, 2, 3, 255 } );
    const image::rgba8 square = image::pad_to_square( tall );
    CHECK( square.width == 6 );
    CHECK( square.height == 6 );
    CHECK( square.at( 0, 0 )[ 3 ] == 0 );
    CHECK( square.at( 2, 0 )[ 3 ] == 255 );   // 真ん中の 2 列(2 と 3)が絵
    CHECK( square.at( 3, 5 )[ 3 ] == 255 );
    CHECK( square.at( 4, 5 )[ 3 ] == 0 );
    CHECK( image::pad_to_square( square ).pixels == square.pixels );
}
