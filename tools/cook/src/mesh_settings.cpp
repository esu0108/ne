#include "ne/cook/mesh_settings.h"

#include "model_importer.h"


#include <algorithm>
#include <cmath>
#include <format>

namespace ne::cook
{
    std::string_view lightmap_uv_text( lightmap_uv_mode mode ) noexcept
    {
        switch( mode )
        {
        case lightmap_uv_mode::automatic:
            return "auto";
        case lightmap_uv_mode::source:
            return "source";
        case lightmap_uv_mode::none:
            break;
        }
        return "none";
    }

    result<mesh_settings> read_mesh_settings( const asset::meta_file& meta )
    {
        mesh_settings settings;
        settings.optimize = meta.get_bool( "optimize", true );
        const float lods = meta.get_float( "lod_count", 4.0f );
        settings.lod_count = static_cast<u32>( std::clamp( std::round( lods ), static_cast<float>( min_lod_count ), static_cast<float>( max_lod_count ) ) );
        settings.lod_reduction = std::clamp( meta.get_float( "lod_reduction", 0.5f ), min_lod_reduction, max_lod_reduction );
        const std::string_view uv = meta.get( "lightmap_uv" );
        if( uv == "auto" )
        {
            settings.lightmap_uv = lightmap_uv_mode::automatic;
        }
        else if( uv == "source" )
        {
            settings.lightmap_uv = lightmap_uv_mode::source;
        }
        else if( !uv.empty() && uv != "none" )
        {
            return make_error( std::format( "lightmap_uv の値 \"{}\" が分かりません(none・auto・source)", uv ) );
        }
        const float resolution = meta.get_float( "lightmap_resolution", 256.0f );
        settings.lightmap_resolution = static_cast<u32>( std::clamp( std::round( resolution ), static_cast<float>( min_lightmap_resolution ),
                                                                     static_cast<float>( max_lightmap_resolution ) ) );
        return settings;
    }

    void write_mesh_settings( asset::meta_file& meta, const mesh_settings& settings, asset::meta_keys keys )
    {
        const bool all = keys == asset::meta_keys::all;
        meta.set( "optimize", settings.optimize ? "true" : "false" );
        meta.set( "lod_count", std::to_string( settings.lod_count ) );
        meta.set( "lod_reduction", std::format( "{}", settings.lod_reduction ) );
        const bool lightmap = settings.lightmap_uv != lightmap_uv_mode::none;
        if( all || lightmap || !meta.get( "lightmap_uv" ).empty() )
        {
            meta.set( "lightmap_uv", lightmap_uv_text( settings.lightmap_uv ) );
        }
        if( all || lightmap || !meta.get( "lightmap_resolution" ).empty() )
        {
            meta.set( "lightmap_resolution", std::to_string( settings.lightmap_resolution ) );
        }
    }

    result<model_probe> probe_model( const std::filesystem::path& source )
    {
        auto model = import_model( source, {} );
        if( !model )
        {
            return model.error();
        }
        return model_probe{ .second_uv = !model->mesh.lightmap_uvs.empty(), .skinned = model->mesh.skin_info.has_value() };
    }
}
