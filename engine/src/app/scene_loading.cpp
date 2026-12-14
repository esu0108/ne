#include "ne/app/scene_loading.h"

#include "ne/asset/asset_database.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"

#include <format>
#include <string>

namespace ne::app
{
    result<scene_load> load_scene( runtime& rt, std::string_view source )
    {
        const asset::asset_entry* entry = rt.assets().find_by_source( source );
        if( entry == nullptr )
        {
            return scene_load::missing;
        }
        auto bytes = platform::read_file( entry->path );
        if( !bytes )
        {
            return bytes.error();
        }
        const std::string text( reinterpret_cast<const char*>( bytes.value().data() ), bytes.value().size() );
        auto loaded = scene::load_scene( text, rt.scene().registry(), rt.components() );
        if( !loaded )
        {
            return make_error( std::format( "シーン {} を読めません: {}", source, loaded.error().message ) );
        }
        for( const std::string& warning : loaded.value().warnings )
        {
            log_warning( "シーン {}: {}", source, warning );
        }
        return scene_load::loaded;
    }
}
