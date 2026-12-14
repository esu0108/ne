#include "meta_store.h"

#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <format>
#include <system_error>

namespace ne::cook
{
    result<asset::meta_file> load_or_create_meta( const std::filesystem::path& source, std::string_view type,
                                           std::span<const std::pair<std::string_view, std::string_view>> defaults )
    {
        const std::filesystem::path path = asset::meta_path_for( source );
        std::error_code ec;

        asset::meta_file meta;
        bool dirty = false;

        if( std::filesystem::exists( path, ec ) )
        {
            auto parsed = asset::meta_file::load( path );
            if( !parsed )
            {
                return parsed.error();
            }
            meta = std::move( parsed ).value();
            if( meta.type() != type )
            {
                return make_error(
                    std::format( "{}: type が {} ではありません ({})", path_to_generic_utf8( path ), type, meta.type() ) );
            }
        }
        else
        {
            meta.set_id( guid::generate() );
            meta.set_type( std::string( type ) );
            dirty = true;
            log_info( "メタファイルを作成しました: {} (GUID {})", path_to_generic_utf8( path ), meta.id().to_string() );
        }

        for( const auto& [ key, value ] : defaults )
        {
            dirty |= meta.set_default( key, value );
        }

        if( dirty )
        {
            if( auto r = write_file_atomically( path, meta.serialize() ); !r )
            {
                return r.error();
            }
        }
        return meta;
    }
}
