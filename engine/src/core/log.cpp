#include "ne/core/log.h"
#include "ne/core/assert.h"
#include "ne/core/utf8.h"

#if defined( _WIN32 )
#include <windows.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace ne
{
    namespace
    {
        std::mutex g_log_mutex;

        struct subscriber
        {
            unsigned long long id;
            log_subscription::listener fn;
        };
        // g_log_mutex で守る
        std::vector<subscriber>& subscribers()
        {
            static std::vector<subscriber> list;
            return list;
        }
        unsigned long long g_next_subscriber = 1;

        const char* level_name( log_level level ) noexcept
        {
            switch( level )
            {
            case log_level::trace: return "trace";
            case log_level::info: return "info";
            case log_level::warning: return "warning";
            case log_level::error: return "error";
            }
            return "unknown";
        }
    }

    void write_log( log_level level, std::string_view message )
    {
        std::string line;
        line.reserve( message.size() + 16 );
        line += '[';
        line += level_name( level );
        line += "] ";
        line += message;
        line += '\n';

        const std::lock_guard lock( g_log_mutex );
#if defined( _WIN32 )
        OutputDebugStringW( utf8_to_wide( line ).c_str() );
#endif
        std::fwrite( line.data(), 1, line.size(), stderr );
        for( const subscriber& s : subscribers() )
        {
            s.fn( level, message );
        }
    }

    log_subscription::log_subscription( listener fn )
    {
        const std::lock_guard lock( g_log_mutex );
        m_id = g_next_subscriber++;
        subscribers().push_back( { m_id, std::move( fn ) } );
    }

    log_subscription::~log_subscription()
    {
        const std::lock_guard lock( g_log_mutex );
        std::erase_if( subscribers(), [ this ]( const subscriber& s ) { return s.id == m_id; } );
    }

    namespace detail
    {
        void assert_failed( const char* expression, const char* file, int line )
        {
            fatal_error( std::format( "assert 失敗: {} ({}:{})", expression, file, line ).c_str() );
        }

        void fatal_error( const char* message )
        {
            write_log( log_level::error, message );
#if defined( _WIN32 )
            if( IsDebuggerPresent() )
            {
                __debugbreak();
            }
#endif
            std::abort();
        }
    }
}
