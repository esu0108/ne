#include "log_buffer.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <utility>

namespace ne::editor
{
    log_buffer::log_buffer( std::size_t limit, bool subscribe ) : m_limit( std::max<std::size_t>( limit, 1 ) )
    {
        if( subscribe )
        {
            m_subscription.emplace( [ this ]( log_level level, std::string_view text ) { push( level, text ); } );
        }
    }

    log_buffer::~log_buffer()
    {
        m_subscription.reset();   // これより後は push() が来ない
    }

    std::string log_buffer::current_time()
    {
        const std::time_t now = std::chrono::system_clock::to_time_t( std::chrono::system_clock::now() );
        std::tm local{};
#if defined( _WIN32 )
        localtime_s( &local, &now );
#else
        localtime_r( &now, &local );
#endif
        return std::format( "{:02}:{:02}:{:02}", local.tm_hour, local.tm_min, local.tm_sec );
    }

    std::size_t log_buffer::slot( log_level level ) noexcept
    {
        switch( level )
        {
        case log_level::warning: return 1;
        case log_level::error: return 2;
        case log_level::trace:
        case log_level::info: break;
        }
        return 0;
    }

    void log_buffer::push( log_level level, std::string_view text )
    {
        pending p{ .level = level, .text = std::string( text ), .time = current_time() };
        const std::lock_guard lock( m_mutex );
        m_pending.push_back( std::move( p ) );
    }

    void log_buffer::clear()
    {
        m_first += m_entries.size();
        m_entries.clear();
        m_totals = {};
        m_cleared = true;
    }

    log_changes log_buffer::update()
    {
        std::vector<pending> arrived;
        {
            const std::lock_guard lock( m_mutex );
            arrived.swap( m_pending );
        }
        log_changes changes;
        changes.cleared = std::exchange( m_cleared, false );
        const std::size_t before = m_entries.size();
        for( pending& p : arrived )
        {
            ++m_totals[ slot( p.level ) ];
            if( !m_entries.empty() && m_entries.back().level == p.level && m_entries.back().text == p.text )
            {
                log_entry& last = m_entries.back();
                ++last.count;
                last.time = std::move( p.time );
                changes.merged = changes.merged || m_entries.size() == before;   // 前からあった項目に
                continue;
            }
            m_entries.push_back( { .level = p.level, .text = std::move( p.text ), .time = std::move( p.time ) } );
            ++changes.added;
        }
        while( m_entries.size() > m_limit )
        {
            m_totals[ slot( m_entries.front().level ) ] -= m_entries.front().count;
            m_entries.pop_front();
            ++m_first;
            ++changes.removed;
        }
        return changes;
    }

    const log_entry* log_buffer::find( u64 serial ) const noexcept
    {
        return serial >= m_first && serial < end_serial() ? &m_entries[ static_cast<std::size_t>( serial - m_first ) ] : nullptr;
    }

    u64 log_buffer::total( log_level level ) const noexcept
    {
        return m_totals[ slot( level ) ];
    }
}
