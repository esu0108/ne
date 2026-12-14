// stb_image と stb_image_write の実装(static。このファイルだけ警告を出さない: tools/project/CMakeLists.txt)
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#if defined( _MSC_VER )
#pragma warning( push, 0 )
#endif
#include <stb_image.h>
#include <stb_image_write.h>
#if defined( _MSC_VER )
#pragma warning( pop )
#endif

#include "icon_codecs.h"

#include <climits>
#include <cstdlib>
#include <cstring>

namespace ne::project::detail
{
    namespace
    {
        bool fits( std::span<const std::byte> data )
        {
            return !data.empty() && data.size() <= static_cast<std::size_t>( INT_MAX );
        }
    }

    bool image_info( std::span<const std::byte> data, u32& width, u32& height )
    {
        if( !fits( data ) )
        {
            return false;
        }
        int w = 0;
        int h = 0;
        int channels = 0;
        if( !stbi_info_from_memory( reinterpret_cast<const stbi_uc*>( data.data() ), static_cast<int>( data.size() ), &w, &h, &channels ) ||
            w <= 0 || h <= 0 )
        {
            return false;
        }
        width = static_cast<u32>( w );
        height = static_cast<u32>( h );
        return true;
    }

    bool decode_rgba( std::span<const std::byte> data, u32& width, u32& height, std::vector<u8>& pixels )
    {
        if( !fits( data ) )
        {
            return false;
        }
        int w = 0;
        int h = 0;
        int channels = 0;
        stbi_uc* decoded =
            stbi_load_from_memory( reinterpret_cast<const stbi_uc*>( data.data() ), static_cast<int>( data.size() ), &w, &h, &channels, 4 );
        if( !decoded || w <= 0 || h <= 0 )
        {
            stbi_image_free( decoded );
            return false;
        }
        width = static_cast<u32>( w );
        height = static_cast<u32>( h );
        pixels.assign( decoded, decoded + static_cast<std::size_t>( width ) * height * 4 );
        stbi_image_free( decoded );
        return true;
    }

    std::vector<std::byte> encode_png( std::span<const u8> pixels, u32 width, u32 height )
    {
        int length = 0;
        unsigned char* png = stbi_write_png_to_mem( pixels.data(), static_cast<int>( width * 4 ), static_cast<int>( width ),
                                                    static_cast<int>( height ), 4, &length );
        std::vector<std::byte> out;
        if( png && length > 0 )
        {
            out.resize( static_cast<std::size_t>( length ) );
            std::memcpy( out.data(), png, out.size() );
        }
        STBIW_FREE( png );
        return out;
    }
}
