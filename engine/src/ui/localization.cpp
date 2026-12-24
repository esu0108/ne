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
        const entry* e = find( n, part::text );
        return e ? std::optional<std::string_view>( e->key ) : std::nullopt;
    }

    const document_localizer::entry* document_localizer::find( node n, part where ) const noexcept
    {
        const auto it = std::ranges::find_if( m_entries, [ & ]( const entry& e ) { return e.target == n && e.where == where; } );
        return it != m_entries.end() ? &*it : nullptr;
    }

    const std::string& document_localizer::written( node n, part where ) const noexcept
    {
        return where == part::text ? m_doc.text( n ) : m_doc.tooltip( n );
    }

    void document_localizer::replace( node n, part where, std::string_view text )
    {
        if( written( n, where ) == text )
        {
            return;
        }
        if( where == part::text )
        {
            m_doc.set_text( n, text );
        }
        else
        {
            m_doc.set_tooltip( n, text );
        }
    }

    void document_localizer::write( entry& e )
    {
        const std::optional<std::string_view> text = m_texts.find( e.key );
        e.found = text.has_value();
        replace( e.target, e.where, text ? std::string( *text ) : "@" + e.key );   // 無ければ書いたまま
    }

    std::optional<std::string_view> localized_key( std::string_view text ) noexcept
    {
        if( text.size() < 2 || text.front() != '@' || text[ 1 ] == '@' || text.find_first_of( " \n" ) != std::string_view::npos )
        {
            return std::nullopt;
        }
        return text.substr( 1 );
    }

    std::string localized_text( const text_lookup& texts, std::string_view written )
    {
        if( written.starts_with( "@@" ) )
        {
            return std::string( written.substr( 1 ) );
        }
        const std::optional<std::string_view> key = localized_key( written );
        return std::string( key ? texts.find( *key ).value_or( written ) : written );
    }

    void document_localizer::collect( node n )
    {
        if( m_doc.text_settings( n ) )
        {
            collect( n, part::text );
        }
        collect( n, part::tooltip );
        for( node c = m_doc.first_child( n ); c.valid(); c = m_doc.next_sibling( c ) )
        {
            collect( c );
        }
    }

    void document_localizer::collect( node n, part where )
    {
        const std::string text = written( n, where );
        if( !text.starts_with( '@' ) || find( n, where ) != nullptr )
        {
            return;
        }
        if( text.starts_with( "@@" ) )
        {
            replace( n, where, std::string_view( text ).substr( 1 ) );   // "@" そのもの
        }
        else if( const std::optional<std::string_view> key = localized_key( text ) )
        {
            entry e{ .target = n, .where = where, .key = std::string( *key ) };
            write( e );
            m_entries.push_back( std::move( e ) );
        }
    }
}
