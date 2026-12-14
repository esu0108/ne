#include "ne/app/runtime_settings.h"

#include "ne/app/pipeline_file.h"
#include "ne/asset/asset_database.h"
#include "ne/core/file.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"

#include <format>

namespace ne::app
{
    namespace
    {
        result<asset::asset_database> load_database( const std::filesystem::path& assets_directory )
        {
            return asset::asset_database::load( assets_directory.empty() ? platform::executable_directory() / "assets" : assets_directory );
        }
    }

    result<asset::runtime_settings> read_runtime_settings( const asset::asset_database& database )
    {
        const asset::asset_entry* entry = database.find_by_source( asset::runtime_settings_file );
        if( entry == nullptr || entry->type != asset::runtime_settings_asset_type )
        {
            return make_error( std::format( "ランタイム設定のアセットがありません: {}", asset::runtime_settings_file ) );
        }
        const result<std::string> text = read_text_file( entry->path );
        if( !text )
        {
            return text.error();
        }
        auto parsed = asset::parse_runtime_settings( *text );
        if( !parsed )
        {
            return make_error( std::format( "{}: {}", asset::runtime_settings_file, parsed.error().message ) );
        }
        return parsed;
    }

    result<asset::runtime_settings> load_runtime_settings( const std::filesystem::path& assets_directory )
    {
        auto database = load_database( assets_directory );
        if( !database )
        {
            return database.error();
        }
        return read_runtime_settings( database.value() );
    }

    result<std::string> load_runtime_pipeline( const std::filesystem::path& assets_directory )
    {
        auto database = load_database( assets_directory );
        if( !database )
        {
            return database.error();
        }
        auto settings = read_runtime_settings( database.value() );
        if( !settings )
        {
            return settings.error();
        }
        if( !settings->pipeline.valid() )
        {
            return make_error( "ランタイム設定にレンダーパイプラインがありません" );
        }
        const asset::asset_entry* entry = database->find( settings->pipeline );
        if( entry == nullptr || entry->type != pipeline_asset_type )
        {
            return make_error( std::format( "ランタイム設定のレンダーパイプラインがありません: {}", settings->pipeline.to_string() ) );
        }
        return read_pipeline_file( entry->path );
    }
}
