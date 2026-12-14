#include "build_log.h"

#include <algorithm>

namespace launcher
{
    bool build_log::shown( std::size_t sequence, log_kind kind ) const noexcept
    {
        switch( m_filter )
        {
        case log_filter::all: return true;
        case log_filter::warnings: return sequence >= m_build_start && kind == log_kind::warning;
        case log_filter::errors: return sequence >= m_build_start && kind == log_kind::error;
        }
        return true;
    }

    void build_log::rebuild()
    {
        m_visible.clear();
        if( m_filter == log_filter::all )
        {
            return;
        }
        for( std::size_t i = 0; i < m_lines.size(); ++i )
        {
            if( shown( m_first + i, m_lines[ i ].kind ) )
            {
                m_visible.push_back( m_first + i );
            }
        }
    }

    list_change build_log::push( std::string text, log_kind kind )
    {
        list_change change;
        const std::size_t sequence = m_first + m_lines.size();
        m_lines.push_back( { .text = std::move( text ), .kind = kind } );
        if( m_filter == log_filter::all )
        {
            change.appended = 1;
        }
        else if( shown( sequence, kind ) )
        {
            m_visible.push_back( sequence );
            change.appended = 1;
        }

        if( m_lines.size() > m_max_lines )
        {
            const std::size_t extra = m_lines.size() - m_max_lines;
            m_lines.erase( m_lines.begin(), m_lines.begin() + static_cast<std::ptrdiff_t>( extra ) );
            m_first += extra;
            if( m_filter == log_filter::all )
            {
                change.removed_front = static_cast<ne::u32>( extra );
            }
            else
            {
                const auto kept = std::ranges::lower_bound( m_visible, m_first );
                change.removed_front = static_cast<ne::u32>( kept - m_visible.begin() );
                m_visible.erase( m_visible.begin(), kept );
            }
        }
        return change;
    }

    list_change build_log::set_last_kind( log_kind kind )
    {
        list_change change;
        if( m_lines.empty() )
        {
            return change;
        }
        const std::size_t sequence = m_first + m_lines.size() - 1;
        const bool was = shown( sequence, m_lines.back().kind );
        m_lines.back().kind = kind;
        const bool now = shown( sequence, kind );
        if( was && now )
        {
            change.refreshed = visible_count() - 1;
        }
        else if( now )
        {
            m_visible.push_back( sequence );
            change.appended = 1;
        }
        else if( was )
        {
            m_visible.pop_back();
            change.reset = true;   // 後ろから 1 つ減る(滅多にない)
        }
        return change;
    }

    list_change build_log::clear()
    {
        m_first += m_lines.size();
        m_lines.clear();
        m_build_start = m_first;
        m_filter = log_filter::all;
        m_visible.clear();
        return { .reset = true };
    }

    list_change build_log::begin_build()
    {
        m_build_start = m_first + m_lines.size();
        return set_filter( log_filter::all );
    }

    list_change build_log::set_filter( log_filter next )
    {
        if( next == m_filter )
        {
            return {};
        }
        m_filter = next;
        rebuild();
        return { .reset = true };
    }

    ne::u32 build_log::visible_count() const noexcept
    {
        return static_cast<ne::u32>( m_filter == log_filter::all ? m_lines.size() : m_visible.size() );
    }

    const log_line& build_log::visible( ne::u32 index ) const
    {
        return m_filter == log_filter::all ? m_lines[ index ] : m_lines[ m_visible[ index ] - m_first ];
    }

    std::string build_log::visible_text() const
    {
        std::string text;
        const ne::u32 count = visible_count();
        for( ne::u32 i = 0; i < count; ++i )
        {
            if( i > 0 )
            {
                text += "\r\n";
            }
            text += visible( i ).text;
        }
        return text;
    }
}
