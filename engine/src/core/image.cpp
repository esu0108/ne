#include "ne/core/image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace ne::image
{
    namespace
    {
        // 片方の軸の重み。出力の i 番目は、入力の first[ i ] から count[ i ] 個に weights を掛けた和
        struct axis_weights
        {
            std::vector<u32> first;
            std::vector<u32> count;
            std::vector<float> weights;   // 出力の 1 つごとに stride 個(後ろは 0)
            u32 stride = 0;
        };

        axis_weights make_weights( u32 source, u32 target )
        {
            const float ratio = static_cast<float>( source ) / static_cast<float>( target );
            const float radius = std::max( 1.0f, ratio );   // 縮めるときは倍率だけ広げる
            axis_weights out;
            out.stride = static_cast<u32>( std::ceil( radius * 2.0f ) ) + 1;
            out.first.resize( target );
            out.count.resize( target );
            out.weights.assign( static_cast<std::size_t>( target ) * out.stride, 0.0f );
            for( u32 i = 0; i < target; ++i )
            {
                const float center = ( static_cast<float>( i ) + 0.5f ) * ratio - 0.5f;   // 入力の画素の位置で
                const i32 begin = std::max( 0, static_cast<i32>( std::ceil( center - radius ) ) );
                const i32 end = std::min( static_cast<i32>( source ) - 1, static_cast<i32>( std::floor( center + radius ) ) );
                float* w = &out.weights[ static_cast<std::size_t>( i ) * out.stride ];
                float total = 0.0f;
                u32 n = 0;
                for( i32 j = begin; j <= end && n < out.stride; ++j, ++n )
                {
                    w[ n ] = std::max( 0.0f, 1.0f - std::abs( static_cast<float>( j ) - center ) / radius );
                    total += w[ n ];
                }
                if( total <= 0.0f )   // 端で重みが無い(倍率の境目の丸め): 一番近い画素を使う
                {
                    out.first[ i ] = static_cast<u32>( std::clamp( static_cast<i32>( std::lround( center ) ), 0, static_cast<i32>( source ) - 1 ) );
                    out.count[ i ] = 1;
                    w[ 0 ] = 1.0f;
                    continue;
                }
                out.first[ i ] = static_cast<u32>( begin );
                out.count[ i ] = n;
                for( u32 k = 0; k < n; ++k )
                {
                    w[ k ] /= total;
                }
            }
            return out;
        }
    }

    float srgb_to_linear( float value ) noexcept
    {
        return value <= 0.04045f ? value / 12.92f : std::pow( ( value + 0.055f ) / 1.055f, 2.4f );
    }

    float linear_to_srgb( float value ) noexcept
    {
        value = std::clamp( value, 0.0f, 1.0f );
        return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow( value, 1.0f / 2.4f ) - 0.055f;
    }

    rgba32f to_float( const rgba8& pixels, encoding rgb )
    {
        std::array<float, 256> table;
        for( std::size_t i = 0; i < table.size(); ++i )
        {
            const float value = static_cast<float>( i ) / 255.0f;
            table[ i ] = rgb == encoding::srgb ? srgb_to_linear( value ) : value;
        }
        rgba32f out{ .width = pixels.width, .height = pixels.height };
        out.pixels.resize( pixels.pixels.size() );
        for( std::size_t i = 0; i < pixels.pixels.size(); i += 4 )
        {
            out.pixels[ i + 0 ] = table[ pixels.pixels[ i + 0 ] ];
            out.pixels[ i + 1 ] = table[ pixels.pixels[ i + 1 ] ];
            out.pixels[ i + 2 ] = table[ pixels.pixels[ i + 2 ] ];
            out.pixels[ i + 3 ] = static_cast<float>( pixels.pixels[ i + 3 ] ) / 255.0f;
        }
        return out;
    }

    rgba8 to_rgba8( const rgba32f& pixels, encoding rgb )
    {
        const auto quantize = []( float value ) { return static_cast<u8>( std::lround( std::clamp( value, 0.0f, 1.0f ) * 255.0f ) ); };
        rgba8 out{ .width = pixels.width, .height = pixels.height };
        out.pixels.resize( pixels.pixels.size() );
        for( std::size_t i = 0; i < pixels.pixels.size(); i += 4 )
        {
            for( std::size_t c = 0; c < 3; ++c )
            {
                const float value = pixels.pixels[ i + c ];
                out.pixels[ i + c ] = quantize( rgb == encoding::srgb ? linear_to_srgb( value ) : value );
            }
            out.pixels[ i + 3 ] = quantize( pixels.pixels[ i + 3 ] );
        }
        return out;
    }

    void premultiply( rgba32f& pixels ) noexcept
    {
        for( std::size_t i = 0; i < pixels.pixels.size(); i += 4 )
        {
            const float a = pixels.pixels[ i + 3 ];
            pixels.pixels[ i + 0 ] *= a;
            pixels.pixels[ i + 1 ] *= a;
            pixels.pixels[ i + 2 ] *= a;
        }
    }

    void unpremultiply( rgba32f& pixels ) noexcept
    {
        for( std::size_t i = 0; i < pixels.pixels.size(); i += 4 )
        {
            const float a = pixels.pixels[ i + 3 ];
            const float scale = a > 0.0f ? 1.0f / a : 0.0f;
            pixels.pixels[ i + 0 ] *= scale;
            pixels.pixels[ i + 1 ] *= scale;
            pixels.pixels[ i + 2 ] *= scale;
        }
    }

    rgba32f resize( const rgba32f& pixels, u32 width, u32 height )
    {
        if( pixels.empty() || width == 0 || height == 0 )
        {
            return {};
        }
        if( pixels.width == width && pixels.height == height )
        {
            return pixels;
        }
        // 横、縦の順に
        const axis_weights horizontal = make_weights( pixels.width, width );
        const axis_weights vertical = make_weights( pixels.height, height );
        rgba32f middle{ .width = width, .height = pixels.height };
        middle.pixels.assign( static_cast<std::size_t>( width ) * pixels.height * 4, 0.0f );
        for( u32 y = 0; y < pixels.height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                float* d = middle.at( x, y );
                const float* w = &horizontal.weights[ static_cast<std::size_t>( x ) * horizontal.stride ];
                for( u32 k = 0; k < horizontal.count[ x ]; ++k )
                {
                    const float* s = pixels.at( horizontal.first[ x ] + k, y );
                    for( std::size_t c = 0; c < 4; ++c )
                    {
                        d[ c ] += s[ c ] * w[ k ];
                    }
                }
            }
        }
        rgba32f out{ .width = width, .height = height };
        out.pixels.assign( static_cast<std::size_t>( width ) * height * 4, 0.0f );
        for( u32 y = 0; y < height; ++y )
        {
            const float* w = &vertical.weights[ static_cast<std::size_t>( y ) * vertical.stride ];
            for( u32 x = 0; x < width; ++x )
            {
                float* d = out.at( x, y );
                for( u32 k = 0; k < vertical.count[ y ]; ++k )
                {
                    const float* s = middle.at( x, vertical.first[ y ] + k );
                    for( std::size_t c = 0; c < 4; ++c )
                    {
                        d[ c ] += s[ c ] * w[ k ];
                    }
                }
            }
        }
        return out;
    }

    rgba32f half_size( const rgba32f& pixels )
    {
        if( pixels.empty() )
        {
            return {};
        }
        rgba32f out{ .width = std::max( pixels.width / 2, 1u ), .height = std::max( pixels.height / 2, 1u ) };
        out.pixels.resize( static_cast<std::size_t>( out.width ) * out.height * 4 );
        for( u32 y = 0; y < out.height; ++y )
        {
            const u32 y0 = std::min( y * 2, pixels.height - 1 );
            const u32 y1 = std::min( y * 2 + 1, pixels.height - 1 );
            for( u32 x = 0; x < out.width; ++x )
            {
                const u32 x0 = std::min( x * 2, pixels.width - 1 );
                const u32 x1 = std::min( x * 2 + 1, pixels.width - 1 );
                float* d = out.at( x, y );
                for( std::size_t c = 0; c < 4; ++c )
                {
                    d[ c ] = ( pixels.at( x0, y0 )[ c ] + pixels.at( x1, y0 )[ c ] + pixels.at( x0, y1 )[ c ] + pixels.at( x1, y1 )[ c ] ) * 0.25f;
                }
            }
        }
        return out;
    }

    rgba8 pad_to_square( const rgba8& pixels )
    {
        if( pixels.width == pixels.height )
        {
            return pixels;
        }
        const u32 size = std::max( pixels.width, pixels.height );
        rgba8 out{ .width = size, .height = size };
        out.pixels.assign( static_cast<std::size_t>( size ) * size * 4, 0 );
        const u32 left = ( size - pixels.width ) / 2;
        const u32 top = ( size - pixels.height ) / 2;
        for( u32 y = 0; y < pixels.height; ++y )
        {
            std::memcpy( out.at( left, top + y ), pixels.at( 0, y ), static_cast<std::size_t>( pixels.width ) * 4 );
        }
        return out;
    }

    rgba8 color_resize( const rgba8& pixels, u32 width, u32 height )
    {
        if( pixels.width == width && pixels.height == height )
        {
            return pixels;
        }
        rgba32f linear = to_float( pixels, encoding::srgb );
        premultiply( linear );
        rgba32f scaled = resize( linear, width, height );
        unpremultiply( scaled );
        return to_rgba8( scaled, encoding::srgb );
    }

    std::vector<rgba8> color_mips( const rgba8& pixels )
    {
        std::vector<rgba8> mips;
        if( pixels.empty() )
        {
            return mips;
        }
        mips.push_back( pixels );
        rgba32f level = to_float( pixels, encoding::srgb );
        premultiply( level );
        while( level.width > 1 || level.height > 1 )
        {
            level = half_size( level );
            rgba32f straight = level;
            unpremultiply( straight );
            mips.push_back( to_rgba8( straight, encoding::srgb ) );
        }
        return mips;
    }
}
