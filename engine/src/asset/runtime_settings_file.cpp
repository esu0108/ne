#include "ne/asset/runtime_settings_file.h"

#include "ne/core/key_value.h"

#include <algorithm>
#include <format>

namespace ne::asset
{
    namespace
    {
        // GUID のキー(書く順)
        struct guid_key
        {
            std::string_view name;
            guid runtime_settings::*member;
        };
        constexpr guid_key guid_keys[] = { { "pipeline", &runtime_settings::pipeline }, { "input", &runtime_settings::input } };
    }

    result<runtime_settings> parse_runtime_settings( std::string_view text )
    {
        runtime_settings settings;
        for( const key_value::line& l : key_value::lines( text ) )
        {
            if( !l.has_equal )
            {
                return make_error( std::format( "{} 行目に '=' がありません", l.number ) );
            }
            const guid_key* key = std::ranges::find( guid_keys, l.key, &guid_key::name );
            if( key == std::ranges::end( guid_keys ) )
            {
                return make_error( std::format( "{} 行目: 知らないキーです({})", l.number, l.key ) );
            }
            const std::optional<guid> id = guid::parse( l.value );
            if( !id )
            {
                return make_error( std::format( "{} 行目の {}: GUID ではありません", l.number, l.key ) );
            }
            settings.*( key->member ) = *id;
        }
        return settings;
    }

    std::string serialize_runtime_settings( const runtime_settings& settings )
    {
        std::string out = "# ne runtime settings\n";
        for( const guid_key& key : guid_keys )
        {
            if( const guid& id = settings.*( key.member ); id.valid() )
            {
                out += std::format( "{} = {}\n", key.name, id.to_string() );
            }
        }
        return out;
    }
}
