#include "ne/core/file.h"
#include "ne/project/icon.h"

#include "ne/core/utf8.h"

#include "icon_codecs.h"

#include <cstring>
#include <format>
#include <utility>

namespace ne::project
{
    namespace
    {
        constexpr u8 png_signature[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };

        u32 read_u16( std::span<const std::byte> data, std::size_t at )
        {
            return static_cast<u32>( data[ at ] ) | ( static_cast<u32>( data[ at + 1 ] ) << 8 );
        }

        u32 read_u32( std::span<const std::byte> data, std::size_t at )
        {
            return read_u16( data, at ) | ( read_u16( data, at + 2 ) << 16 );
        }

        void write_u16( std::vector<std::byte>& out, u32 value )
        {
            out.push_back( static_cast<std::byte>( value & 0xFFu ) );
            out.push_back( static_cast<std::byte>( ( value >> 8 ) & 0xFFu ) );
        }

        void write_u32( std::vector<std::byte>& out, u32 value )
        {
            write_u16( out, value & 0xFFFFu );
            write_u16( out, value >> 16 );
        }

        bool is_ico( std::span<const std::byte> data )
        {
            return data.size() >= 6 && read_u16( data, 0 ) == 0 && read_u16( data, 2 ) == 1;
        }

        bool is_png( std::span<const std::byte> data )
        {
            return data.size() >= sizeof( png_signature ) && std::memcmp( data.data(), png_signature, sizeof( png_signature ) ) == 0;
        }

        result<image::rgba8> decode_stb( std::span<const std::byte> data, const messages& texts )
        {
            u32 width = 0;
            u32 height = 0;
            if( !detail::image_info( data, width, height ) )
            {
                return make_error( texts.format( message_id::image_unreadable ) );
            }
            if( width > max_icon_source_size || height > max_icon_source_size )
            {
                return make_error( texts.format( message_id::image_too_large, width, height, max_icon_source_size ) );
            }
            image::rgba8 decoded;
            if( !detail::decode_rgba( data, decoded.width, decoded.height, decoded.pixels ) )
            {
                return make_error( texts.format( message_id::image_decode_failed ) );
            }
            return decoded;
        }

        // .ico の BMP の項目(BITMAPINFOHEADER。32bit か 24bit。高さは XOR と AND のマスクの 2 倍。下の行から)
        result<image::rgba8> decode_ico_bitmap( std::span<const std::byte> data, const messages& texts )
        {
            if( data.size() < 40 || read_u32( data, 0 ) < 40 )
            {
                return make_error( texts.format( message_id::ico_header_broken ) );
            }
            const u32 header = read_u32( data, 0 );
            const i32 width = static_cast<i32>( read_u32( data, 4 ) );
            const i32 height = static_cast<i32>( read_u32( data, 8 ) ) / 2;
            const u32 bits = read_u16( data, 14 );
            const u32 compression = read_u32( data, 16 );
            if( width <= 0 || height <= 0 || width > 1024 || height > 1024 || compression != 0 || ( bits != 32 && bits != 24 ) )
            {
                return make_error( texts.format( message_id::ico_format_unsupported, bits ) );
            }
            const std::size_t w = static_cast<std::size_t>( width );
            const std::size_t h = static_cast<std::size_t>( height );
            const std::size_t color_stride = ( w * ( bits / 8 ) + 3 ) & ~std::size_t( 3 );
            const std::size_t mask_stride = ( ( w + 31 ) / 32 ) * 4;
            const std::size_t color_offset = header;
            const std::size_t mask_offset = color_offset + color_stride * h;
            const bool has_mask = data.size() >= mask_offset + mask_stride * h;
            if( data.size() < mask_offset )
            {
                return make_error( texts.format( message_id::ico_data_short ) );
            }
            image::rgba8 decoded{ .width = static_cast<u32>( w ), .height = static_cast<u32>( h ) };
            decoded.pixels.resize( w * h * 4 );
            bool any_alpha = false;
            for( std::size_t y = 0; y < h; ++y )
            {
                const std::size_t row = color_offset + ( h - 1 - y ) * color_stride;
                for( std::size_t x = 0; x < w; ++x )
                {
                    const std::size_t s = row + x * ( bits / 8 );
                    u8* d = &decoded.pixels[ ( y * w + x ) * 4 ];
                    d[ 0 ] = static_cast<u8>( data[ s + 2 ] );
                    d[ 1 ] = static_cast<u8>( data[ s + 1 ] );
                    d[ 2 ] = static_cast<u8>( data[ s ] );
                    d[ 3 ] = bits == 32 ? static_cast<u8>( data[ s + 3 ] ) : u8( 255 );
                    any_alpha = any_alpha || ( bits == 32 && d[ 3 ] != 0 );
                }
            }
            // 不透明度を持たない(24bit か、32bit で全部 0)なら AND のマスク(1 が透明)
            if( ( bits == 24 || !any_alpha ) && has_mask )
            {
                for( std::size_t y = 0; y < h; ++y )
                {
                    const std::size_t row = mask_offset + ( h - 1 - y ) * mask_stride;
                    for( std::size_t x = 0; x < w; ++x )
                    {
                        const bool transparent = ( ( static_cast<u32>( data[ row + x / 8 ] ) >> ( 7 - x % 8 ) ) & 1u ) != 0;
                        decoded.pixels[ ( y * w + x ) * 4 + 3 ] = transparent ? u8( 0 ) : u8( 255 );
                    }
                }
            }
            else if( !any_alpha )
            {
                for( std::size_t i = 0; i < w * h; ++i )
                {
                    decoded.pixels[ i * 4 + 3 ] = 255;
                }
            }
            return decoded;
        }

        result<image::rgba8> decode_ico( std::span<const std::byte> data, u32 preferred, const messages& texts )
        {
            const u32 count = read_u16( data, 4 );
            if( count == 0 || data.size() < 6 + static_cast<std::size_t>( count ) * 16 )
            {
                return make_error( texts.format( message_id::ico_directory_broken ) );
            }
            // 選ぶ項目: preferred 以上で一番小さいもの。無ければ一番大きいもの
            std::size_t chosen = count;
            u32 chosen_size = 0;
            bool chosen_large_enough = false;
            for( u32 i = 0; i < count; ++i )
            {
                const std::size_t entry = 6 + static_cast<std::size_t>( i ) * 16;
                const u32 width = static_cast<u32>( data[ entry ] );
                const u32 size = width == 0 ? 256u : width;
                const u32 bytes = read_u32( data, entry + 8 );
                const u32 offset = read_u32( data, entry + 12 );
                if( bytes == 0 || static_cast<std::size_t>( offset ) + bytes > data.size() )
                {
                    continue;
                }
                const bool large_enough = preferred != 0 && size >= preferred;
                const bool better = chosen == count ||
                                    ( large_enough && ( !chosen_large_enough || size < chosen_size ) ) ||
                                    ( !large_enough && !chosen_large_enough && size > chosen_size );
                if( better )
                {
                    chosen = i;
                    chosen_size = size;
                    chosen_large_enough = large_enough;
                }
            }
            if( chosen == count )
            {
                return make_error( texts.format( message_id::ico_no_image ) );
            }
            const std::size_t entry = 6 + chosen * 16;
            const std::span<const std::byte> entry_data = data.subspan( read_u32( data, entry + 12 ), read_u32( data, entry + 8 ) );
            return is_png( entry_data ) ? decode_stb( entry_data, texts ) : decode_ico_bitmap( entry_data, texts );
        }

        // .ico の BMP の項目(32bit。AND のマスクは不透明度から作る)
        void append_bitmap( std::vector<std::byte>& out, const image::rgba8& source )
        {
            const u32 size = source.width;
            write_u32( out, 40 );
            write_u32( out, size );
            write_u32( out, size * 2 );
            write_u16( out, 1 );
            write_u16( out, 32 );
            for( int i = 0; i < 6; ++i )
            {
                write_u32( out, 0 );
            }
            for( u32 y = size; y-- > 0; )
            {
                for( u32 x = 0; x < size; ++x )
                {
                    const u8* p = &source.pixels[ ( static_cast<std::size_t>( y ) * size + x ) * 4 ];
                    out.push_back( static_cast<std::byte>( p[ 2 ] ) );
                    out.push_back( static_cast<std::byte>( p[ 1 ] ) );
                    out.push_back( static_cast<std::byte>( p[ 0 ] ) );
                    out.push_back( static_cast<std::byte>( p[ 3 ] ) );
                }
            }
            const u32 mask_stride = ( ( size + 31 ) / 32 ) * 4;
            for( u32 y = size; y-- > 0; )
            {
                std::vector<u8> row( mask_stride, 0 );
                for( u32 x = 0; x < size; ++x )
                {
                    if( source.pixels[ ( static_cast<std::size_t>( y ) * size + x ) * 4 + 3 ] == 0 )
                    {
                        row[ x / 8 ] = static_cast<u8>( row[ x / 8 ] | ( 0x80u >> ( x % 8 ) ) );
                    }
                }
                for( const u8 b : row )
                {
                    out.push_back( static_cast<std::byte>( b ) );
                }
            }
        }
    }

    result<image::rgba8> decode_image( std::span<const std::byte> data, u32 preferred, const messages& texts )
    {
        if( is_ico( data ) && !is_png( data ) )
        {
            return decode_ico( data, preferred, texts );
        }
        return decode_stb( data, texts );
    }

    result<image::rgba8> load_image( const std::filesystem::path& path, u32 preferred, const messages& texts )
    {
        const result<std::vector<std::byte>> bytes = read_binary_file( path );
        if( !bytes )
        {
            return make_error( texts.format( message_id::image_open_failed, path_to_utf8( path ) ) );
        }
        auto decoded = decode_image( *bytes, preferred, texts );
        if( !decoded )
        {
            return make_error( texts.format( message_id::image_error_in_file, decoded.error().message, path_to_utf8( path ) ) );
        }
        return decoded;
    }

    result<std::vector<std::byte>> encode_icon( const image::rgba8& source, const messages& texts )
    {
        if( source.empty() || source.pixels.size() != static_cast<std::size_t>( source.width ) * source.height * 4 )
        {
            return make_error( texts.format( message_id::icon_image_empty ) );
        }
        const image::rgba8 square = image::pad_to_square( source );
        std::vector<std::vector<std::byte>> entries;
        for( const u32 size : icon_sizes )
        {
            const image::rgba8 scaled = image::color_resize( square, size, size );
            std::vector<std::byte> entry;
            if( size >= 256 )
            {
                entry = detail::encode_png( scaled.pixels, size, size );
                if( entry.empty() )
                {
                    return make_error( texts.format( message_id::icon_png_failed ) );
                }
            }
            else
            {
                append_bitmap( entry, scaled );
            }
            entries.push_back( std::move( entry ) );
        }
        std::vector<std::byte> out;
        write_u16( out, 0 );
        write_u16( out, 1 );
        write_u16( out, static_cast<u32>( entries.size() ) );
        u32 offset = static_cast<u32>( 6 + entries.size() * 16 );
        for( std::size_t i = 0; i < entries.size(); ++i )
        {
            const u32 size = icon_sizes[ i ];
            out.push_back( static_cast<std::byte>( size % 256 ) );   // 256 は 0
            out.push_back( static_cast<std::byte>( size % 256 ) );
            out.push_back( std::byte{ 0 } );                         // 色の数(パレット無し)
            out.push_back( std::byte{ 0 } );
            write_u16( out, 1 );                                     // 面
            write_u16( out, 32 );                                    // bit
            write_u32( out, static_cast<u32>( entries[ i ].size() ) );
            write_u32( out, offset );
            offset += static_cast<u32>( entries[ i ].size() );
        }
        for( const std::vector<std::byte>& entry : entries )
        {
            out.insert( out.end(), entry.begin(), entry.end() );
        }
        return out;
    }
}
