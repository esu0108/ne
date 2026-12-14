#include "asset_import.h"

#include "asset_files.h"
#include "asset_path.h"

#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/cook/model_folder.h"
#include "ne/core/utf8.h"

#include <format>
#include <optional>
#include <system_error>

namespace ne::editor
{
    namespace
    {
        ne::error failure( asset_file_error kind, std::string_view subject )
        {
            return make_error( std::string( subject ), static_cast<i32>( kind ) );
        }

        // モデル: cook::import_model() がフォルダごと作る
        result<imported_asset> import_model_file( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file )
        {
            auto model = cook::import_model( source_root, folder, file );
            if( !model )
            {
                return make_error( model.error().message );
            }
            imported_asset out;
            for( asset::asset_entry& entry : model->entries )
            {
                ( entry.source == model->model ? out.entry : out.created.emplace_back() ) = std::move( entry );
            }
            out.files = std::move( model->files );
            out.dependencies = std::move( model->used );
            out.warnings = std::move( model->warnings );
            return out;
        }
    }

    result<imported_asset> import_asset_file( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file )
    {
        const std::string file_name = path_to_utf8( file.filename() );
        if( source_root.empty() )
        {
            return failure( asset_file_error::no_source_root, file_name );
        }
        std::error_code ec;
        if( std::filesystem::is_directory( file, ec ) || !asset::is_source_file( file ) )
        {
            return failure( asset_file_error::unsupported, file_name );
        }
        if( !std::filesystem::is_regular_file( file, ec ) )
        {
            return failure( asset_file_error::missing, file_name );
        }
        if( asset::source_type_of( file ) == "model" )
        {
            return import_model_file( source_root, folder, file );
        }
        const std::filesystem::path dir = folder.empty() ? source_root : source_root / utf8_to_path( folder );
        const std::optional<std::string> name = free_file_name( dir, file.filename() );
        if( !name )
        {
            return failure( asset_file_error::exists, file_name );
        }

        const std::string source = asset_path::join( folder, *name );
        const std::filesystem::path to = source_root / utf8_to_path( source );
        std::filesystem::create_directories( to.parent_path(), ec );
        if( !std::filesystem::copy_file( file, to, ec ) )
        {
            return failure( asset_file_error::io, ec ? std::format( "{}({})", source, ec.message() ) : source );
        }
        // テクスチャは名前から用途を推測して書く(違えば右クリックの「用途」で変える)
        const std::pair<std::string_view, std::string_view> usage[] = { { "usage", asset::texture_format::usage_name( guess_texture_usage( file ) ) } };
        const bool texture = asset::source_type_of( file ) == "texture";
        auto entry = write_new_meta( to, source, texture ? meta_settings( usage ) : meta_settings() );
        if( !entry )
        {
            std::filesystem::remove( to, ec );
            return entry.error();
        }
        return imported_asset{ .entry = std::move( entry ).value(), .files = { source } };
    }
}
