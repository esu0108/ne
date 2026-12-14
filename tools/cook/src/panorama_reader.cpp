#include "panorama_reader.h"

#include <stb_image.h>
#include <tinyexr.h>

#include <cstdlib>
#include <format>
#include <limits>

namespace ne::cook
{
    namespace
    {
        result<panorama_image> read_hdr( std::span<const std::byte> bytes )
        {
            int width = 0;
            int height = 0;
            int channels = 0;
            float* data = stbi_loadf_from_memory( reinterpret_cast<const stbi_uc*>( bytes.data() ), static_cast<int>( bytes.size() ), &width, &height,
                                                  &channels, 3 );
            if( !data )
            {
                return make_error( std::format( "HDR の画像を読み込めません: {}", stbi_failure_reason() ) );
            }
            panorama_image out{ .width = static_cast<u32>( width ), .height = static_cast<u32>( height ) };
            out.rgb.assign( data, data + std::size_t{ out.width } * out.height * 3 );
            stbi_image_free( data );
            return out;
        }

        result<panorama_image> read_exr( std::span<const std::byte> bytes )
        {
            float* rgba = nullptr;
            int width = 0;
            int height = 0;
            const char* message = nullptr;
            if( LoadEXRFromMemory( &rgba, &width, &height, reinterpret_cast<const unsigned char*>( bytes.data() ), bytes.size(), &message ) != TINYEXR_SUCCESS )
            {
                const std::string text = message ? message : "不明なエラー";
                FreeEXRErrorMessage( message );
                return make_error( std::format( "EXR の画像を読み込めません: {}", text ) );
            }
            panorama_image out{ .width = static_cast<u32>( width ), .height = static_cast<u32>( height ) };
            const std::size_t count = std::size_t{ out.width } * out.height;
            out.rgb.resize( count * 3 );
            for( std::size_t i = 0; i < count; ++i )
            {
                out.rgb[ i * 3 + 0 ] = rgba[ i * 4 + 0 ];
                out.rgb[ i * 3 + 1 ] = rgba[ i * 4 + 1 ];
                out.rgb[ i * 3 + 2 ] = rgba[ i * 4 + 2 ];
            }
            std::free( rgba );
            return out;
        }
    }

    result<panorama_image> read_panorama( std::span<const std::byte> bytes, std::string_view ext )
    {
        if( bytes.size() > static_cast<std::size_t>( std::numeric_limits<int>::max() ) )
        {
            return make_error( "画像が大きすぎます" );
        }
        if( ext == ".hdr" )
        {
            return read_hdr( bytes );
        }
        if( ext == ".exr" )
        {
            return read_exr( bytes );
        }
        return make_error( std::format( "パノラマの形式ではありません: {}", ext ) );
    }
}
