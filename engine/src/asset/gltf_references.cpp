#include "ne/asset/gltf_references.h"

#include <yyjson.h>

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace ne::asset
{
    namespace
    {
        struct doc_deleter
        {
            void operator()( yyjson_doc* doc ) const noexcept { yyjson_doc_free( doc ); }
            void operator()( yyjson_mut_doc* doc ) const noexcept { yyjson_mut_doc_free( doc ); }
        };

        // 相対パスを URI に(英数字と -._~/ 以外を %XX に)
        std::string percent_encode( std::string_view path )
        {
            static constexpr char digits[] = "0123456789ABCDEF";
            std::string out;
            for( const char c : path )
            {
                const auto u = static_cast<unsigned char>( c );
                const bool plain = ( u >= 'a' && u <= 'z' ) || ( u >= 'A' && u <= 'Z' ) || ( u >= '0' && u <= '9' ) ||
                                   std::string_view( "-._~/" ).find( c ) != std::string_view::npos;
                if( plain )
                {
                    out += c;
                }
                else
                {
                    out += '%';
                    out += digits[ u >> 4 ];
                    out += digits[ u & 15 ];
                }
            }
            return out;
        }

        int hex_digit( char c ) noexcept
        {
            if( c >= '0' && c <= '9' )
            {
                return c - '0';
            }
            if( c >= 'a' && c <= 'f' )
            {
                return c - 'a' + 10;
            }
            if( c >= 'A' && c <= 'F' )
            {
                return c - 'A' + 10;
            }
            return -1;
        }

        // URI の %XX を戻す(壊れた % はそのまま)
        std::string percent_decode( std::string_view text )
        {
            std::string out;
            out.reserve( text.size() );
            for( std::size_t i = 0; i < text.size(); ++i )
            {
                if( text[ i ] == '%' && i + 2 < text.size() )
                {
                    const int high = hex_digit( text[ i + 1 ] );
                    const int low = hex_digit( text[ i + 2 ] );
                    if( high >= 0 && low >= 0 )
                    {
                        out += static_cast<char>( high * 16 + low );
                        i += 2;
                        continue;
                    }
                }
                out += text[ i ];
            }
            return out;
        }

        // lists の配列の要素の URI を out に足す
        void collect_uris( std::string_view json, std::span<const char* const> lists, std::vector<std::string>& out )
        {
            const std::unique_ptr<yyjson_doc, doc_deleter> doc( yyjson_read( json.data(), json.size(), 0 ) );
            yyjson_val* root = doc ? yyjson_doc_get_root( doc.get() ) : nullptr;
            if( !yyjson_is_obj( root ) )
            {
                return;
            }
            for( const char* list : lists )
            {
                yyjson_val* items = yyjson_obj_get( root, list );
                std::size_t index = 0;
                std::size_t count = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach( items, index, count, item )
                {
                    yyjson_val* uri = yyjson_obj_get( item, "uri" );
                    if( !yyjson_is_str( uri ) )
                    {
                        continue;   // bufferView から読む画像・.glb の中のもの
                    }
                    const std::string_view text( yyjson_get_str( uri ), yyjson_get_len( uri ) );
                    if( text.starts_with( "data:" ) )
                    {
                        continue;
                    }
                    std::string path = percent_decode( text );
                    if( std::ranges::find( out, path ) == out.end() )
                    {
                        out.push_back( std::move( path ) );
                    }
                }
            }
        }
    }

    std::vector<std::string> gltf_dependencies( std::string_view json )
    {
        static constexpr const char* lists[] = { "buffers", "images" };
        std::vector<std::string> out;
        collect_uris( json, lists, out );
        return out;
    }

    std::vector<std::string> gltf_images( std::string_view json )
    {
        static constexpr const char* lists[] = { "images" };
        std::vector<std::string> out;
        collect_uris( json, lists, out );
        return out;
    }

    std::vector<std::string> gltf_buffers( std::string_view json )
    {
        static constexpr const char* lists[] = { "buffers" };
        std::vector<std::string> out;
        collect_uris( json, lists, out );
        return out;
    }

    bool is_inside_relative( std::string_view path ) noexcept
    {
        if( path.empty() || path.front() == '/' || path.find_first_of( ":\\" ) != std::string_view::npos )
        {
            return false;
        }
        std::size_t start = 0;
        while( start <= path.size() )
        {
            const std::size_t end = std::min( path.find( '/', start ), path.size() );
            const std::string_view segment = path.substr( start, end - start );
            if( segment.empty() || segment == "." || segment == ".." )
            {
                return false;
            }
            start = end + 1;
        }
        return true;
    }

    std::optional<std::string> set_gltf_image_uris( std::string_view json, std::span<const std::string> uris )
    {
        const std::unique_ptr<yyjson_doc, doc_deleter> doc( yyjson_read( json.data(), json.size(), 0 ) );
        if( !doc || !yyjson_is_obj( yyjson_doc_get_root( doc.get() ) ) )
        {
            return std::nullopt;
        }
        const std::unique_ptr<yyjson_mut_doc, doc_deleter> edit( yyjson_doc_mut_copy( doc.get(), nullptr ) );
        if( !edit )
        {
            return std::nullopt;
        }
        yyjson_mut_val* images = yyjson_mut_obj_get( yyjson_mut_doc_get_root( edit.get() ), "images" );
        for( std::size_t i = 0; i < uris.size(); ++i )
        {
            yyjson_mut_val* image_json = yyjson_mut_arr_get( images, i );
            if( uris[ i ].empty() || !yyjson_mut_is_obj( image_json ) )
            {
                continue;
            }
            yyjson_mut_obj_remove_key( image_json, "bufferView" );
            yyjson_mut_obj_remove_key( image_json, "mimeType" );
            yyjson_mut_obj_remove_key( image_json, "uri" );
            yyjson_mut_obj_add_strcpy( edit.get(), image_json, "uri", percent_encode( uris[ i ] ).c_str() );
        }
        std::size_t length = 0;
        char* written = yyjson_mut_write( edit.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, &length );
        if( written == nullptr )
        {
            return std::nullopt;
        }
        std::string out( written, length );
        std::free( written );
        out += '\n';
        return out;
    }
}
