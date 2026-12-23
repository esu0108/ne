#include "ne/asset/source_types.h"

#include "ne/asset/extensions.h"
#include "ne/core/utf8.h"

#include <algorithm>

namespace ne::asset
{
    std::span<const source_type> source_types() noexcept
    {
        static constexpr source_type types[] = {
            { ".gltf", "model" },         { ".glb", "model" },         { ".fbx", "model" },
            { ".wav", "sound" },          { ".flac", "sound" },        { ".mp3", "sound" },       { ".ogg", "sound" },
            { ".ttf", "font" },           { ".otf", "font" },          { ".ttc", "font" },        { ".otc", "font" },
            { ".hdr", "environment" },    { ".exr", "environment" },
            { ".png", "texture" },        { ".jpg", "texture" },       { ".jpeg", "texture" },    { ".tga", "texture" },     { ".bmp", "texture" },
            { extensions::ui, "ui" },
            { extensions::style, "style" },
            { extensions::scene, "scene" },
            { extensions::ddgi, "ddgi" },
            { extensions::render_pipeline, "render_pipeline" },
            { extensions::runtime_settings, "runtime_settings" },
            { extensions::input, "input" },
            { extensions::material, "material" },
            { extensions::strings, "strings" },
            { extensions::navmesh, "navmesh" },
            { extensions::lightmaps, "lightmaps" },
            { extensions::irradiance_volume, "irradiance_volume" },
        };
        return types;
    }

    std::string lower_extension( const std::filesystem::path& path )
    {
        std::string ext = path_to_utf8( path.extension() );
        std::ranges::transform( ext, ext.begin(), []( char c ) { return c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c; } );
        return ext;
    }

    std::optional<std::string_view> source_type_of( const std::filesystem::path& path )
    {
        const std::string ext = lower_extension( path );
        const auto found = std::ranges::find( source_types(), std::string_view( ext ), &source_type::extension );
        return found != source_types().end() ? std::optional( found->type ) : std::nullopt;
    }

    bool is_source_file( const std::filesystem::path& path )
    {
        return source_type_of( path ).has_value();
    }
}
