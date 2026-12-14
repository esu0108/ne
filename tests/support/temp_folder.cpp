#include "support/temp_folder.h"

#include "ne/core/types.h"

#include <atomic>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <system_error>

namespace ne::test
{
    temp_folder::temp_folder( std::string_view tag )
    {
        // プロセスごとの乱数と、プロセスの中の通し番号
        static const u32 process_tag = std::random_device{}();
        static std::atomic<u32> counter = 0;
        m_path = std::filesystem::temp_directory_path() / std::format( "ne_{}_{:08x}_{}", tag, process_tag, counter++ );
        remove_folder( m_path );
        std::filesystem::create_directories( m_path );
    }

    temp_folder::~temp_folder() { remove_folder( m_path ); }

    void temp_folder::write( std::string_view file_name, std::span<const std::byte> data ) const
    {
        std::ofstream file( m_path / file_name, std::ios::binary );
        file.write( reinterpret_cast<const char*>( data.data() ), static_cast<std::streamsize>( data.size() ) );
    }

    bool remove_folder( const std::filesystem::path& path ) noexcept
    {
        std::error_code ec;
        std::filesystem::remove_all( path, ec );
        return !ec;
    }
}
