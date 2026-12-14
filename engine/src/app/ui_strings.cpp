#include "ne/app/ui_strings.h"

#include "ne/app/runtime.h"
#include "ne/app/ui_fonts.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <format>

namespace ne::app
{
    ui_strings::ui_strings( const asset::asset_database& assets, asset_reloader* reloader, std::span<const std::string_view> languages, ui_fonts* fonts )
        : m_reloader( reloader ), m_fonts( fonts )
    {
        if( !languages.empty() )
        {
            m_table.set_fallback( languages.front() );
        }
        for( const std::string_view tag : languages )
        {
            const std::string source = source_of( tag );
            const asset::asset_entry* entry = assets.find_by_source( source );
            if( entry == nullptr )
            {
                log_warning( "UI の文字の表 {} がアセットにありません", source );
                continue;
            }
            auto f = std::make_unique<file>();
            f->language = std::string( tag );
            f->entry = entry;
            read( *f );
            if( m_reloader != nullptr )
            {
                f->watch = asset_watch( *m_reloader, *entry, [ target = f.get() ] { target->dirty = true; } );
            }
            m_files.push_back( std::move( f ) );
        }
        if( !languages.empty() )
        {
            set_language( languages.front() );
        }
    }

    ui_strings::ui_strings( runtime& rt, std::span<const std::string_view> languages, ui_fonts* fonts )
        : ui_strings( rt.assets(), rt.reloader(), languages, fonts )
    {
    }

    ui_strings::~ui_strings() = default;

    std::string ui_strings::source_of( std::string_view tag ) { return std::format( "strings/{}.ntxt", tag ); }

    void ui_strings::read( file& f )
    {
        const std::filesystem::path path = asset_file( m_reloader, *f.entry );
        const result<std::string> content = read_text_file( path );
        if( !content )
        {
            log_warning( "UI の文字の表 {} を読めません", path_to_generic_utf8( path ) );
            return;
        }
        for( const std::string& message : m_table.load( f.language, *content, f.entry->source ) )
        {
            log_warning( "{}", message );
        }
    }

    void ui_strings::set_language( std::string_view tag )
    {
        m_language = std::string( tag );
        m_table.set_language( tag );
        if( m_fonts != nullptr )
        {
            m_fonts->set_language( tag );
        }
    }

    std::string ui_strings::text( std::string_view key ) const
    {
        const std::optional<std::string_view> found = m_table.find( key );
        return found ? std::string( *found ) : "@" + std::string( key );
    }

    std::string ui_strings::format( std::string_view key, std::initializer_list<ui::string_arg> args ) const
    {
        return ui::format_string( text( key ), std::span<const ui::string_arg>( args.begin(), args.size() ) );
    }

    void ui_strings::update()
    {
        for( const std::unique_ptr<file>& f : m_files )
        {
            if( f->dirty )
            {
                f->dirty = false;
                read( *f );
            }
        }
    }
}
