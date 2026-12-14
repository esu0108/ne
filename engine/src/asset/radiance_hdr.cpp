#include "ne/asset/radiance_hdr.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>

namespace ne::asset
{
    namespace
    {
        // RGBE の 1 画素
        std::array<u8, 4> rgbe( glm::vec3 c ) noexcept
        {
            for( int i = 0; i < 3; ++i )
            {
                c[ i ] = std::isfinite( c[ i ] ) ? std::max( c[ i ], 0.0f ) : 0.0f;
            }
            const float v = std::max( c.r, std::max( c.g, c.b ) );
            if( v < 1e-32f )
            {
                return { 0, 0, 0, 0 };
            }
            int exponent = 0;
            const float mantissa = std::frexp( v, &exponent ) * 256.0f / v;
            return { static_cast<u8>( c.r * mantissa ), static_cast<u8>( c.g * mantissa ), static_cast<u8>( c.b * mantissa ),
                     static_cast<u8>( std::clamp( exponent + 128, 0, 255 ) ) };
        }
    }

    std::vector<std::byte> write_radiance_hdr( u32 width, u32 height, std::span<const glm::vec3> radiance )
    {
        NE_ASSERT( radiance.size() >= std::size_t{ width } * height );
        if( radiance.size() < std::size_t{ width } * height )
        {
            return {};   // 画素が足りない(読み外さない)
        }
        const std::string header = std::format( "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {} +X {}\n", height, width );
        std::vector<std::byte> out;
        out.reserve( header.size() + radiance.size() * 4 + height * 8 );
        for( const char c : header )
        {
            out.push_back( static_cast<std::byte>( c ) );
        }
        const auto put = [ & ]( u8 value ) { out.push_back( static_cast<std::byte>( value ) ); };
        const bool rle = width >= 8 && width <= 0x7fff;
        std::vector<std::array<u8, 4>> line( width );
        for( u32 y = 0; y < height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                line[ x ] = rgbe( radiance[ std::size_t{ y } * width + x ] );
            }
            if( !rle )
            {
                for( const std::array<u8, 4>& pixel : line )
                {
                    for( const u8 value : pixel )
                    {
                        put( value );
                    }
                }
                continue;
            }
            // 新しい RLE の行: 2, 2, 幅の上下の 8 ビット。その後に成分ごとに、そのまま並べる塊(1〜128 個)を続ける
            put( 2 );
            put( 2 );
            put( static_cast<u8>( width >> 8 ) );
            put( static_cast<u8>( width & 0xff ) );
            for( std::size_t component = 0; component < 4; ++component )
            {
                for( u32 x = 0; x < width; )
                {
                    const u32 count = std::min( width - x, 128u );
                    put( static_cast<u8>( count ) );
                    for( u32 i = 0; i < count; ++i )
                    {
                        put( line[ x + i ][ component ] );
                    }
                    x += count;
                }
            }
        }
        return out;
    }
}
