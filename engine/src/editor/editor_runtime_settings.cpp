#include "editor_runtime_settings.h"

#include "ne/app/pipeline_file.h"
#include "ne/asset/meta_file.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <format>

namespace ne::editor
{
    editor_runtime_settings::editor_runtime_settings( std::filesystem::path source_root, const asset_services& assets, const text_catalog& texts )
        : m_source_root( std::move( source_root ) ),
          m_file( m_source_root.empty() ? std::filesystem::path() : m_source_root / utf8_to_path( asset::runtime_settings_file ) ),
          m_assets( assets ),
          m_texts( texts )
    {
        reload();
    }

    void editor_runtime_settings::connected() { ++m_revision; }

    std::filesystem::path editor_runtime_settings::pipeline_file() const
    {
        const asset::asset_entry* entry = m_assets.find_or_null( m_settings.pipeline );
        return entry != nullptr && !m_source_root.empty() ? m_source_root / utf8_to_path( entry->source ) : std::filesystem::path();
    }

    std::optional<guid> editor_runtime_settings::pipeline_id( const std::filesystem::path& pipeline )
    {
        if( pipeline.empty() )
        {
            return std::nullopt;
        }
        const auto meta = asset::meta_file::load( asset::meta_path_for( pipeline ) );
        return meta && meta->id().valid() ? std::optional( meta->id() ) : std::nullopt;
    }

    result<void> editor_runtime_settings::use_pipeline( const std::filesystem::path& pipeline )
    {
        const std::optional<guid> id = pipeline_id( pipeline );
        if( !id )
        {
            return make_error( m_texts.format( "pipeline.use_no_meta", path_to_utf8( pipeline.filename() ) ) );
        }
        if( *id == m_settings.pipeline )
        {
            return {};
        }
        asset::runtime_settings next = m_settings;
        next.pipeline = *id;
        if( !m_assets.write || !m_assets.write( asset::runtime_settings_file, asset::serialize_runtime_settings( next ),
                                            m_texts.format( "pipeline.undo_use", path_to_utf8( pipeline.filename() ) ) ) )
        {
            return make_error( m_texts.format( "pipeline.use_failed", asset::runtime_settings_file ) );
        }
        m_settings = next;
        ++m_revision;
        return {};
    }

    void editor_runtime_settings::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        if( std::ranges::any_of( cooked, []( const asset::asset_entry& e ) { return e.source == asset::runtime_settings_file; } ) )
        {
            reload();   // 書いた・元に戻した・外で書き換えた
        }
    }

    void editor_runtime_settings::reload()
    {
        if( m_file.empty() )
        {
            return;
        }
        asset::runtime_settings next;
        if( const result<std::string> text = read_text_file( m_file ) )
        {
            auto parsed = asset::parse_runtime_settings( *text );
            if( !parsed )
            {
                log_warning( "{}: {}", asset::runtime_settings_file, parsed.error().message );
                return;   // 前の値のまま
            }
            next = parsed.value();
        }
        if( next != m_settings )
        {
            m_settings = next;
            ++m_revision;
        }
    }

    bool apply_runtime_pipeline( const editor_runtime_settings& settings, pipeline_preview& preview )
    {
        const std::filesystem::path file = settings.pipeline_file();
        if( file.empty() )
        {
            return false;   // 引けない: 今のまま(ゲームの runtime_desc::pipeline)
        }
        auto text = app::read_pipeline_file( file );
        if( !text )
        {
            log_warning( "{}", text.error().message );
            return false;
        }
        preview.set_base( text.value() );
        return true;
    }
}
