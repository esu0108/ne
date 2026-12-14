#include "texture_builder.h"

#include "ne/core/image.h"

#include <bc7enc.h>
#include <rgbcx.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <thread>

namespace ne::cook
{
    namespace tf = asset::texture_format;

    namespace
    {
        using image_rgba8 = image::rgba8;
        using image_f = image::rgba32f;   // 色は線形、法線は -1〜1 の xyz

        result<image_rgba8> decode( std::span<const std::byte> bytes )
        {
            int w = 0;
            int h = 0;
            int channels = 0;
            stbi_uc* data = stbi_load_from_memory( reinterpret_cast<const stbi_uc*>( bytes.data() ), static_cast<int>( bytes.size() ),
                                                   &w, &h, &channels, 4 );
            if( !data )
            {
                return make_error( std::format( "画像を読み込めません: {}", stbi_failure_reason() ) );
            }
            image_rgba8 decoded;
            decoded.width = static_cast<u32>( w );
            decoded.height = static_cast<u32>( h );
            decoded.pixels.assign( data, data + static_cast<std::size_t>( w ) * h * 4 );
            stbi_image_free( data );
            return decoded;
        }

        bool is_color( tf::usage usage ) noexcept
        {
            return usage == tf::usage::base_color || usage == tf::usage::emissive;
        }

        // 8bit → 浮動小数(用途に合わせた空間。法線は -1〜1 にして正規化する)
        image_f to_float( const image_rgba8& source, tf::usage usage )
        {
            image_f out = image::to_float( source, is_color( usage ) ? image::encoding::srgb : image::encoding::linear );
            if( usage == tf::usage::normal )
            {
                for( std::size_t i = 0; i < out.pixels.size(); i += 4 )
                {
                    float* n = &out.pixels[ i ];
                    n[ 0 ] = n[ 0 ] * 2.0f - 1.0f;
                    n[ 1 ] = n[ 1 ] * 2.0f - 1.0f;
                    n[ 2 ] = n[ 2 ] * 2.0f - 1.0f;
                    const float length = std::sqrt( n[ 0 ] * n[ 0 ] + n[ 1 ] * n[ 1 ] + n[ 2 ] * n[ 2 ] );
                    if( length > 1e-6f )
                    {
                        n[ 0 ] /= length;
                        n[ 1 ] /= length;
                        n[ 2 ] /= length;
                    }
                    else
                    {
                        n[ 0 ] = 0.0f;
                        n[ 1 ] = 0.0f;
                        n[ 2 ] = 1.0f;
                    }
                }
            }
            return out;
        }

        // 次の mip(2×2 の平均)。法線は正規化し直す
        image_f downsample( const image_f& source, tf::usage usage )
        {
            image_f out = image::half_size( source );
            if( usage == tf::usage::normal )
            {
                for( std::size_t i = 0; i < out.pixels.size(); i += 4 )
                {
                    float* n = &out.pixels[ i ];
                    const float length = std::sqrt( n[ 0 ] * n[ 0 ] + n[ 1 ] * n[ 1 ] + n[ 2 ] * n[ 2 ] );
                    if( length > 1e-6f )
                    {
                        n[ 0 ] /= length;
                        n[ 1 ] /= length;
                        n[ 2 ] /= length;
                    }
                }
            }
            return out;
        }

        // 浮動小数 → 8bit(圧縮の入力)
        std::vector<u8> to_rgba8( const image_f& source, tf::usage usage )
        {
            if( usage == tf::usage::normal )
            {
                image_f encoded = source;
                for( std::size_t i = 0; i < encoded.pixels.size(); i += 4 )
                {
                    for( std::size_t c = 0; c < 3; ++c )
                    {
                        encoded.pixels[ i + c ] = encoded.pixels[ i + c ] * 0.5f + 0.5f;
                    }
                }
                return image::to_rgba8( encoded, image::encoding::linear ).pixels;
            }
            return image::to_rgba8( source, is_color( usage ) ? image::encoding::srgb : image::encoding::linear ).pixels;
        }

        void init_encoders()
        {
            static std::once_flag once;
            std::call_once( once, [] {
                bc7enc_compress_block_init();
                rgbcx::init();
            } );
        }
    }

    // 1 つの mip をブロック圧縮する(ブロックの行を複数のスレッドで分ける)
    std::vector<std::byte> encode_blocks( std::span<const u8> rgba, u32 width, u32 height, tf::pixel_format format )
    {
        init_encoders();
        const u32 blocks_x = ( width + 3 ) / 4;
        const u32 blocks_y = ( height + 3 ) / 4;
        std::vector<std::byte> out( static_cast<std::size_t>( blocks_x ) * blocks_y * 16 );

        bc7enc_compress_block_params params;
        bc7enc_compress_block_params_init( &params );   // 知覚的な重み(sRGB の色向け)
        if( format == tf::pixel_format::bc7 )
        {
            bc7enc_compress_block_params_init_linear_weights( &params );
        }

        std::atomic<u32> next_row = 0;
        const auto work = [ & ] {
            u8 block[ 16 * 4 ];
            for( u32 by = next_row++; by < blocks_y; by = next_row++ )
            {
                for( u32 bx = 0; bx < blocks_x; ++bx )
                {
                    // 4×4 のピクセルを集める(端は繰り返す)
                    for( u32 py = 0; py < 4; ++py )
                    {
                        const u32 y = std::min( by * 4 + py, height - 1 );
                        for( u32 px = 0; px < 4; ++px )
                        {
                            const u32 x = std::min( bx * 4 + px, width - 1 );
                            std::memcpy( &block[ ( py * 4 + px ) * 4 ], &rgba[ ( static_cast<std::size_t>( y ) * width + x ) * 4 ], 4 );
                        }
                    }
                    void* dst = &out[ ( static_cast<std::size_t>( by ) * blocks_x + bx ) * 16 ];
                    if( format == tf::pixel_format::bc5 )
                    {
                        rgbcx::encode_bc5_hq( dst, block, 0, 1, 4 );
                    }
                    else
                    {
                        bc7enc_compress_block( dst, block, &params );
                    }
                }
            }
        };
        const u32 thread_count = std::clamp( std::thread::hardware_concurrency(), 1u, 32u );
        if( thread_count == 1 || blocks_y < 4 )
        {
            work();
        }
        else
        {
            std::vector<std::thread> threads;
            for( u32 i = 0; i < thread_count; ++i )
            {
                threads.emplace_back( work );
            }
            for( std::thread& t : threads )
            {
                t.join();
            }
        }
        return out;
    }

    namespace
    {
        template <class T>
        void append( std::vector<std::byte>& out, const T& value )
        {
            const auto* p = reinterpret_cast<const std::byte*>( &value );
            out.insert( out.end(), p, p + sizeof( T ) );
        }

        // 空なら空の画像
        result<image_f> decode_optional( std::span<const std::byte> bytes, tf::usage usage )
        {
            if( bytes.empty() )
            {
                return image_f{};
            }
            auto decoded = decode( bytes );
            if( !decoded )
            {
                return decoded.error();
            }
            return to_float( decoded.value(), usage );
        }

        // ORM: R = 遮蔽(2 枚目)、G・B = 粗さ・金属(1 枚目)。無い方は 1。遮蔽は1枚目の大きさに合わせる
        result<image_f> load_orm( std::span<const std::byte> metallic_roughness_bytes, std::span<const std::byte> occlusion_bytes )
        {
            auto metallic_roughness = decode_optional( metallic_roughness_bytes, tf::usage::orm );
            if( !metallic_roughness )
            {
                return metallic_roughness.error();
            }
            auto occlusion = decode_optional( occlusion_bytes, tf::usage::orm );
            if( !occlusion )
            {
                return occlusion.error();
            }
            const image_f& mr = *metallic_roughness;
            image_f ao = std::move( occlusion ).value();
            if( mr.pixels.empty() && ao.pixels.empty() )
            {
                return make_error( "ORM の画像がありません" );
            }
            image_f level;
            level.width = mr.pixels.empty() ? ao.width : mr.width;
            level.height = mr.pixels.empty() ? ao.height : mr.height;
            if( !ao.pixels.empty() )
            {
                ao = image::resize( ao, level.width, level.height );
            }
            level.pixels.resize( static_cast<std::size_t>( level.width ) * level.height * 4 );
            for( std::size_t i = 0; i < level.pixels.size(); i += 4 )
            {
                level.pixels[ i + 0 ] = ao.pixels.empty() ? 1.0f : ao.pixels[ i + 0 ];
                level.pixels[ i + 1 ] = mr.pixels.empty() ? 1.0f : mr.pixels[ i + 1 ];
                level.pixels[ i + 2 ] = mr.pixels.empty() ? 1.0f : mr.pixels[ i + 2 ];
                level.pixels[ i + 3 ] = 1.0f;
            }
            return level;
        }

        // 最初の段(ブロック圧縮のため大きさは 4 の倍数にそろえる)
        result<image_f> load_level0( tf::usage usage, std::span<const std::byte> image_bytes, std::span<const std::byte> image2_bytes )
        {
            result<image_f> level = usage == tf::usage::orm ? load_orm( image_bytes, image2_bytes ) : decode_optional( image_bytes, usage );
            if( !level )
            {
                return level.error();
            }
            if( level->pixels.empty() )
            {
                return make_error( "画像を読み込めません: 空のデータです" );
            }
            if( level->width % 4 != 0 || level->height % 4 != 0 )
            {
                return image::resize( *level, ( level->width + 3 ) / 4 * 4, ( level->height + 3 ) / 4 * 4 );
            }
            return level;
        }

        struct encoded_mips
        {
            std::vector<tf::mip_entry> entries;
            std::vector<std::vector<std::byte>> data;
        };

        // 1×1 か max_mips 段まで縮小しながら圧縮する
        encoded_mips encode_mips( image_f level, tf::usage usage, tf::pixel_format format )
        {
            encoded_mips mips;
            while( true )
            {
                tf::mip_entry entry = {};
                entry.width = level.width;
                entry.height = level.height;
                entry.row_pitch = ( level.width + 3 ) / 4 * tf::block_bytes( format );
                entry.rows = ( level.height + 3 ) / 4;
                entry.size = static_cast<u64>( entry.row_pitch ) * entry.rows;
                mips.data.push_back( encode_blocks( to_rgba8( level, usage ), level.width, level.height, format ) );
                mips.entries.push_back( entry );
                if( ( level.width == 1 && level.height == 1 ) || mips.entries.size() == tf::max_mips )
                {
                    return mips;
                }
                level = downsample( level, usage );
            }
        }

        // ヘッダー、mip の目次、data_alignment にそろえた各 mip の中身
        std::vector<std::byte> write_file( const tf::file_header& header, encoded_mips& mips )
        {
            u64 offset = sizeof( tf::file_header ) + mips.entries.size() * sizeof( tf::mip_entry );
            for( tf::mip_entry& entry : mips.entries )
            {
                offset = ( offset + tf::data_alignment - 1 ) / tf::data_alignment * tf::data_alignment;
                entry.offset = offset;
                offset += entry.size;
            }
            std::vector<std::byte> out;
            append( out, header );
            for( const tf::mip_entry& entry : mips.entries )
            {
                append( out, entry );
            }
            for( std::size_t i = 0; i < mips.entries.size(); ++i )
            {
                out.resize( static_cast<std::size_t>( mips.entries[ i ].offset ), std::byte{ 0 } );
                out.insert( out.end(), mips.data[ i ].begin(), mips.data[ i ].end() );
            }
            return out;
        }
    }

    result<std::vector<std::byte>> build_texture_file( tf::usage usage, std::span<const std::byte> image_bytes,
                                                       std::span<const std::byte> image2_bytes, const guid& id,
                                                       texture_build_info* info )
    {
        init_encoders();
        auto level = load_level0( usage, image_bytes, image2_bytes );
        if( !level )
        {
            return level.error();
        }
        const tf::pixel_format format = usage == tf::usage::normal ? tf::pixel_format::bc5
                                        : usage == tf::usage::orm  ? tf::pixel_format::bc7
                                                                   : tf::pixel_format::bc7_srgb;
        encoded_mips mips = encode_mips( std::move( level ).value(), usage, format );

        tf::file_header header = {};
        header.magic = tf::magic;
        header.version = tf::version;
        header.asset_guid = id;
        header.format = format;
        header.width = mips.entries[ 0 ].width;
        header.height = mips.entries[ 0 ].height;
        header.mip_count = static_cast<u32>( mips.entries.size() );
        header.texture_usage = usage;
        if( info )
        {
            *info = { .width = header.width, .height = header.height, .mip_count = header.mip_count, .format = format };
        }
        return write_file( header, mips );
    }
}
