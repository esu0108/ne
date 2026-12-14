#include "ne/ui/localization.h"

#include <algorithm>

namespace ne::ui
{
    void document_localizer::apply( node root )
    {
        std::erase_if( m_entries, [ this ]( const entry& e ) { return !m_doc.alive( e.target ); } );
        m_version = m_texts.version();
        collect( root );
    }

    void document_localizer::refresh()
    {
        if( m_version == m_texts.version() )
        {
            return;
        }
        m_version = m_texts.version();
        std::erase_if( m_entries, [ this ]( const entry& e ) { return !m_doc.alive( e.target ); } );
        for( entry& e : m_entries )
        {
            write( e );
        }
    }

    std::vector<std::pair<node, std::string>> document_localizer::missing() const
    {
        std::vector<std::pair<node, std::string>> out;
        for( const entry& e : m_entries )
        {
            if( !e.found && m_doc.alive( e.target ) )
            {
                out.emplace_back( e.target, e.key );
            }
        }
        return out;
    }

    std::optional<std::string_view> document_localizer::key_of( node n ) const noexcept
    {
        const auto it = std::ranges::find( m_entries, n, &entry::target );
        return it != m_entries.end() ? std::optional<std::string_view>( it->key ) : std::nullopt;
    }

    void document_localizer::write( entry& e )
    {
        const std::optional<std::string_view> text = m_texts.find( e.key );
        e.found = text.has_value();
        const std::string shown = text ? std::string( *text ) : "@" + e.key;   // 無ければ書いたまま
        if( m_doc.text( e.target ) != shown )
        {
            m_doc.set_text( e.target, shown );
        }
    }

    std::optional<std::string_view> localized_key( std::string_view text ) noexcept
    {
        if( text.size() < 2 || text.front() != '@' || text[ 1 ] == '@' || text.find_first_of( " \n" ) != std::string_view::npos )
        {
            return std::nullopt;
        }
        return text.substr( 1 );
    }

    void document_localizer::collect( node n )
    {
        if( m_doc.text_settings( n ) && std::ranges::find( m_entries, n, &entry::target ) == m_entries.end() )
        {
            const std::string& text = m_doc.text( n );
            if( text.starts_with( "@@" ) )
            {
                m_doc.set_text( n, text.substr( 1 ) );   // "@" そのもの
            }
            else if( const std::optional<std::string_view> key = localized_key( text ) )
            {
                entry e{ .target = n, .key = std::string( *key ) };
                write( e );
                m_entries.push_back( std::move( e ) );
            }
        }
        for( node c = m_doc.first_child( n ); c.valid(); c = m_doc.next_sibling( c ) )
        {
            collect( c );
        }
    }
}
