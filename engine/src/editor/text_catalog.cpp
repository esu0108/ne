#include "ne/editor/text_catalog.h"

#include "ne/core/assert.h"
#include "ne/core/language.h"
#include "ne/core/log.h"

#include <algorithm>
#include <unordered_set>

namespace ne::editor
{
    namespace
    {
        std::string normalized( std::string_view language )
        {
            const std::vector<std::string> tags = language_fallbacks( language );
            return tags.empty() ? std::string() : tags.front();
        }
    }

    void text_catalog::add( std::string_view language_name, std::span<const text_entry> entries )
    {
        const std::string tag = normalized( language_name );
        auto found = std::ranges::find( m_tables, tag, &table::tag );
        if( found == m_tables.end() )
        {
            m_tables.push_back( { .language = std::string( language_name ), .tag = tag, .texts = {}, .order = {} } );
            found = m_tables.end() - 1;
        }
        std::unordered_set<std::string_view> seen;   // 1 回の add() の中の重複は書き間違い(後のものが黙って勝つ)
        for( const text_entry& e : entries )
        {
            if( !seen.insert( e.key ).second )
            {
                log_error( "テキストのキーが重なっています: {} ({})", e.key, language_name );
                NE_ASSERT_FAIL( "duplicate text key" );
            }
            if( found->texts.insert_or_assign( e.key, e.text ).second )
            {
                found->order.push_back( e.key );
            }
        }
        set_language( std::string( m_requested ) );   // 求められている言語の表が足されたかもしれないので選び直す
    }

    void text_catalog::set_language( std::string_view language_name )
    {
        m_requested = std::string( language_name );
        const table* chosen = nullptr;
        for( const std::string& tag : language_fallbacks( language_name ) )
        {
            if( ( chosen = find_table( tag ) ) != nullptr )
            {
                break;
            }
        }
        if( !chosen )
        {
            chosen = find_table( fallback_language );
        }
        m_current = chosen;
        m_language = chosen ? chosen->language : std::string();
        ++m_version;
    }

    std::vector<std::string_view> text_catalog::languages() const
    {
        std::vector<std::string_view> out;
        for( const table& t : m_tables )
        {
            out.push_back( t.language );
        }
        return out;
    }

    std::string_view text_catalog::text( std::string_view key ) const noexcept
    {
        return find( key ).value_or( key );
    }

    std::optional<std::string_view> text_catalog::find( std::string_view key ) const
    {
        if( m_current )
        {
            if( const auto it = m_current->texts.find( key ); it != m_current->texts.end() )
            {
                return it->second;
            }
        }
        if( const table* fallback = find_table( fallback_language ); fallback && fallback != m_current )
        {
            if( const auto it = fallback->texts.find( key ); it != fallback->texts.end() )
            {
                return it->second;
            }
        }
        return std::nullopt;
    }

    bool text_catalog::contains( std::string_view tag, std::string_view key ) const noexcept
    {
        const table* t = find_table( normalized( tag ) );
        return t && t->texts.contains( key );
    }

    std::span<const std::string_view> text_catalog::keys( std::string_view tag ) const noexcept
    {
        const table* t = find_table( normalized( tag ) );
        return t ? std::span<const std::string_view>( t->order ) : std::span<const std::string_view>();
    }

    const text_catalog::table* text_catalog::find_table( std::string_view tag ) const noexcept
    {
        const auto found = std::ranges::find( m_tables, tag, &table::tag );
        return found == m_tables.end() ? nullptr : &*found;
    }
}
