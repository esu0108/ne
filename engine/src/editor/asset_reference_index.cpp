#include "asset_reference_index.h"

#include "watched_file.h"

#include "ne/platform/platform.h"

#include <string_view>

namespace ne::editor
{
    asset_reference_index::asset_reference_index( std::vector<std::filesystem::path> folders ) : m_folders( std::move( folders ) ) {}

    void asset_reference_index::refresh()
    {
        std::map<std::filesystem::path, entry> next;
        for( const std::filesystem::path& file : asset::code_files( m_folders ) )
        {
            const std::filesystem::file_time_type time = file_time( file );
            const auto known = m_entries.find( file );
            if( known != m_entries.end() && known->second.time == time )
            {
                next.emplace( file, std::move( known->second ) );
                continue;
            }
            entry fresh{ .time = time };
            if( const auto bytes = platform::read_file( file ) )
            {
                fresh.names = asset::find_asset_names( std::string_view( reinterpret_cast<const char*>( bytes->data() ), bytes->size() ) );
            }
            ++m_reads;
            next.emplace( file, std::move( fresh ) );
        }
        m_entries = std::move( next );   // 無くなったものは忘れる
    }

    std::vector<asset::asset_reference> asset_reference_index::references()
    {
        refresh();
        std::vector<asset::asset_reference> out;
        for( const auto& [ file, e ] : m_entries )
        {
            for( const asset::asset_name_in_text& found : e.names )
            {
                out.push_back( { .file = file, .line = found.line, .name = found.name } );
            }
        }
        return out;
    }
}
