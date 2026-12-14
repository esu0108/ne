#include "watched_file.h"

#include <system_error>
#include <utility>

namespace ne::editor
{
    std::filesystem::file_time_type file_time( const std::filesystem::path& file )
    {
        std::error_code ec;
        const std::filesystem::file_time_type time = std::filesystem::last_write_time( file, ec );
        return ec ? std::filesystem::file_time_type{} : time;
    }

    watched_file::watched_file( std::filesystem::path file ) : m_path( std::move( file ) ), m_time( file_time( m_path ) ) {}

    bool watched_file::refresh()
    {
        const std::filesystem::file_time_type now = file_time( m_path );
        if( now == m_time )
        {
            return false;
        }
        m_time = now;
        return true;
    }

    bool poll_timer::due( float delta_time, float interval )
    {
        m_elapsed += delta_time;
        if( m_elapsed < interval )
        {
            return false;
        }
        m_elapsed = 0.0f;
        return true;
    }
}
