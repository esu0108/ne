#include "ne/core/file.h"
#include "ne/editor/user_settings.h"

#include "ne/core/key_value.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>

namespace ne::editor
{
    namespace
    {
        // 表の大きさなら true
        bool parse_scale( std::string_view text, float& out ) noexcept
        {
            float value = 0.0f;
            const auto [ end, error ] = std::from_chars( text.data(), text.data() + text.size(), value );
            if( error != std::errc() || end != text.data() + text.size() )
            {
                return false;
            }
            const auto found = std::ranges::find_if( ui_scales, [ value ]( float s ) { return std::abs( s - value ) < 0.001f; } );
            if( found == ui_scales.end() )
            {
                return false;
            }
            out = *found;
            return true;
        }
    }

    std::filesystem::path user_settings_path()
    {
        const std::filesystem::path data = platform::user_data_directory();
        return data.empty() ? std::filesystem::path() : data / "settings.txt";
    }

    user_settings load_user_settings( const std::filesystem::path& file )
    {
        user_settings settings;
        const result<std::string> text = read_text_file( file );
        if( !text )
        {
            return settings;
        }
        for( const key_value::line& l : key_value::lines( *text ) )
        {
            if( !l.has_equal )
            {
                continue;
            }
            const std::string_view key = l.key;
            const std::string_view value = l.value;
            bool valid = true;
            if( key == "language" )
            {
                settings.language = std::string( value );
            }
            else if( key == "ui_scale" )
            {
                valid = parse_scale( value, settings.ui_scale );
            }
            else if( key == "project_folder" )
            {
                settings.project_folder = utf8_to_path( value );
                settings.project_folder.make_preferred();
            }
            else if( key == "assets_view" )
            {
                valid = value == "tree" || value == "icons";
                settings.assets_icons = value == "icons";
            }
            else if( key == "code_editor" )
            {
                valid = value == "visual_studio" || value == "vscode";
                settings.ide = value == "vscode" ? code_editor::vscode : code_editor::visual_studio;
            }
            else if( key == "preview_volume" )
            {
                float v = 1.0f;
                const auto [ end, ec ] = std::from_chars( value.data(), value.data() + value.size(), v );
                valid = ec == std::errc() && end == value.data() + value.size() && v >= 0.0f && v <= 1.0f;
                settings.preview_volume = valid ? v : 1.0f;
            }
            else if( key == "preview_muted" )
            {
                valid = value == "true" || value == "false";
                settings.preview_muted = value == "true";
            }
            else if( key == "project_order" )
            {
                valid = value == "recent" || value == "name";
                settings.order = value == "name" ? project_order::name : project_order::recent;
            }
            else
            {
                settings.unknown.emplace_back( key, value );
            }
            if( !valid )
            {
                log_warning( "設定の {} が読めません: \"{}\"({})。既定の値にします", key, value, path_to_utf8( file ) );
            }
        }
        return settings;
    }

    result<void> save_user_settings( const std::filesystem::path& file, const user_settings& settings )
    {
        std::error_code ec;
        std::filesystem::create_directories( file.parent_path(), ec );
        std::string text = "# ne のツール(ランチャーとエディタ)の設定。ランチャーの「設定」で変える\n";
        text += std::format( "language = {}\n", settings.language );
        text += std::format( "ui_scale = {}\n", settings.ui_scale );
        text += std::format( "project_folder = {}\n", path_to_generic_utf8( settings.project_folder ) );
        text += std::format( "assets_view = {}\n", settings.assets_icons ? "icons" : "tree" );
        text += std::format( "code_editor = {}\n", settings.ide == code_editor::vscode ? "vscode" : "visual_studio" );
        text += std::format( "project_order = {}\n", settings.order == project_order::name ? "name" : "recent" );
        text += std::format( "preview_volume = {}\n", settings.preview_volume );
        text += std::format( "preview_muted = {}\n", settings.preview_muted ? "true" : "false" );
        for( const auto& [ key, value ] : settings.unknown )
        {
            text += std::format( "{} = {}\n", key, value );
        }
        std::ofstream out( file, std::ios::binary | std::ios::trunc );
        out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
        if( !out )
        {
            return make_error( std::format( "設定を書けません: {}", path_to_utf8( file ) ) );
        }
        return {};
    }

    void update_user_settings( const std::function<void( user_settings& )>& change )
    {
        const std::filesystem::path file = user_settings_path();
        if( file.empty() )
        {
            return;
        }
        user_settings settings = load_user_settings( file );
        change( settings );
        if( auto written = save_user_settings( file, settings ); !written )
        {
            log_warning( "設定を書けません: {}", written.error().message );
        }
    }

    std::string effective_language( const user_settings& settings, std::string_view os_language )
    {
        return settings.language.empty() ? std::string( os_language ) : settings.language;
    }
}
