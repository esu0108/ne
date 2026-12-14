#include "strings_drafts.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        std::filesystem::path normal( const std::filesystem::path& p )
        {
            std::filesystem::path n = p.lexically_normal();
            return n.has_filename() || !n.has_parent_path() ? n : n.parent_path();   // 最後の / を外す
        }
    }

    void strings_drafts::set( const std::filesystem::path& file, std::string text )
    {
        const std::filesystem::path key = normal( file );
        const auto found = std::ranges::find( m_texts, key, &std::pair<std::filesystem::path, std::string>::first );
        if( found == m_texts.end() )
        {
            m_texts.emplace_back( key, std::move( text ) );
        }
        else if( found->second != text )
        {
            found->second = std::move( text );
        }
        else
        {
            return;
        }
        ++m_version;
    }

    void strings_drafts::erase( const std::filesystem::path& file )
    {
        if( std::erase_if( m_texts, [ key = normal( file ) ]( const auto& t ) { return t.first == key; } ) > 0 )
        {
            ++m_version;
        }
    }

    const std::string* strings_drafts::find( const std::filesystem::path& file ) const noexcept
    {
        const auto found = std::ranges::find( m_texts, normal( file ), &std::pair<std::filesystem::path, std::string>::first );
        return found == m_texts.end() ? nullptr : &found->second;
    }

    std::vector<std::filesystem::path> strings_drafts::files_in( const std::filesystem::path& folder ) const
    {
        const std::filesystem::path key = normal( folder );
        std::vector<std::filesystem::path> out;
        for( const auto& [ path, text ] : m_texts )
        {
            if( path.parent_path() == key )
            {
                out.push_back( path );
            }
        }
        std::ranges::sort( out );
        return out;
    }
}
