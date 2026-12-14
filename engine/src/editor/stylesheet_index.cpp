#include "stylesheet_index.h"

#include "watched_file.h"

#include "ne/asset/extensions.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/markup.h"

#include <algorithm>

namespace ne::editor
{
    stylesheet_index::stylesheet_index( std::filesystem::path source_root ) : m_root( std::move( source_root ) ) {}

    stylesheet_index::entry stylesheet_index::read( std::string_view markup )
    {
        const std::filesystem::path path = m_root / utf8_to_path( markup );
        entry out{ .time = file_time( path ) };
        const auto bytes = platform::read_file( path );
        ++m_reads;
        if( !bytes )
        {
            return out;
        }
        const std::string_view text( reinterpret_cast<const char*>( bytes->data() ), bytes->size() );
        if( text.find( "<stylesheet" ) == std::string_view::npos )
        {
            return out;
        }
        for( const ui::markup_stylesheet_link& link : ui::parse_markup( text, markup ).stylesheet_links )
        {
            out.targets.push_back( ui::resolve_stylesheet( markup, link.src ) );
        }
        return out;
    }

    void stylesheet_index::refresh()
    {
        std::map<std::string, entry, std::less<>> next;
        std::error_code ec;
        for( const auto& item : std::filesystem::recursive_directory_iterator( m_root, ec ) )
        {
            if( !item.is_regular_file() || item.path().extension() != asset::extensions::ui )
            {
                continue;
            }
            std::string markup = path_to_generic_utf8( item.path().lexically_relative( m_root ) );
            const auto known = m_entries.find( markup );
            if( known != m_entries.end() && known->second.time == file_time( item.path() ) )
            {
                next.emplace( std::move( markup ), std::move( known->second ) );
            }
            else
            {
                entry fresh = read( markup );
                next.emplace( std::move( markup ), std::move( fresh ) );
            }
        }
        m_entries = std::move( next );   // 無くなったものは忘れる
    }

    void stylesheet_index::moved( const asset_moves& moves )
    {
        std::map<std::string, entry, std::less<>> next;
        for( auto& [ markup, e ] : m_entries )
        {
            next.emplace( asset_path::after( moves, markup ), std::move( e ) );   // 指す先は動く前の名前のまま(直すときに比べる)
        }
        m_entries = std::move( next );
    }

    std::vector<std::string> stylesheet_index::referencing( const asset_moves& moves )
    {
        refresh();
        const auto moved_from = [ & ]( std::string_view name ) {
            return std::ranges::any_of( moves, [ & ]( const auto& m ) { return m.first == name; } );
        };
        const auto moved_to = [ & ]( std::string_view name ) {
            return std::ranges::any_of( moves, [ & ]( const auto& m ) { return m.second == name; } );
        };
        std::vector<std::string> out;
        for( const auto& [ markup, e ] : m_entries )
        {
            if( moved_to( markup ) || std::ranges::any_of( e.targets, moved_from ) )
            {
                out.push_back( markup );
            }
        }
        return out;
    }

    void stylesheet_index::update( std::string_view markup )
    {
        m_entries.insert_or_assign( std::string( markup ), read( markup ) );
    }
}
