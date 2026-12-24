#include "strings_usage.h"

#include "watched_file.h"

#include "ne/asset/asset_references.h"
#include "ne/asset/extensions.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/platform/platform.h"
#include "ne/ui/localization.h"
#include "ne/ui/markup.h"
#include "ne/ui/string_table.h"

#include <algorithm>
#include <functional>

namespace ne::editor
{
    namespace
    {
        // メンバーの呼び方(.text( / ->text()の前の所か
        bool member_call_at( std::string_view text, std::size_t at ) noexcept
        {
            return ( at >= 1 && text[ at - 1 ] == '.' ) || ( at >= 2 && text[ at - 1 ] == '>' && text[ at - 2 ] == '-' );
        }

    }

    std::vector<std::pair<std::string, u32>> markup_string_keys( std::string_view text )
    {
        std::vector<std::pair<std::string, u32>> out;
        const ui::markup_parse_result parsed = ui::parse_markup( text, "<strings_usage>", ui::markup_log::quiet );   // 書き間違いはプレビューが出す
        for( const ui::markup_element& e : parsed.markup.elements() )
        {
            for( const std::string& written : { std::cref( e.text ), std::cref( e.tooltip ), std::cref( e.label ), std::cref( e.widget.placeholder ) } )
            {
                if( const std::optional<std::string_view> key = ui::localized_key( written ) )
                {
                    out.emplace_back( std::string( *key ), e.line );
                }
            }
        }
        return out;
    }

    std::vector<std::pair<std::string, u32>> code_string_keys( std::string_view text )
    {
        std::vector<std::pair<std::string, u32>> out;
        for( const std::string_view call : { std::string_view( "text(" ), std::string_view( "format(" ) } )
        {
            u32 line = 1;
            std::size_t counted = 0;   // line を数え終えた位置
            for( std::size_t at = text.find( call ); at != std::string_view::npos; at = text.find( call, at + call.size() ) )
            {
                if( !member_call_at( text, at ) )   // set_text( や std::format( は数えない
                {
                    continue;
                }
                std::size_t quote = at + call.size();
                while( quote < text.size() && ( text[ quote ] == ' ' || text[ quote ] == '\t' ) )
                {
                    ++quote;
                }
                if( quote >= text.size() || text[ quote ] != '"' )
                {
                    continue;
                }
                const std::size_t close = text.find( '"', quote + 1 );
                if( close == std::string_view::npos )
                {
                    break;
                }
                const std::string_view key = text.substr( quote + 1, close - quote - 1 );
                if( !ui::is_string_key( key ) )
                {
                    continue;
                }
                line += static_cast<u32>( std::count( text.begin() + static_cast<std::ptrdiff_t>( counted ), text.begin() + static_cast<std::ptrdiff_t>( at ), '\n' ) );
                counted = at;
                out.emplace_back( std::string( key ), line );
            }
        }
        std::ranges::stable_sort( out, {}, &std::pair<std::string, u32>::second );
        return out;
    }

    struct strings_usage::scan_task final : job::task
    {
        // 入力(頼んだときにコピーする)
        std::filesystem::path assets;
        std::vector<std::filesystem::path> code_folders;
        std::map<std::filesystem::path, std::filesystem::file_time_type> known;   // 読んである時刻
        // 結果
        std::vector<std::filesystem::path> files;           // 今あるファイル
        std::map<std::filesystem::path, entry> read;        // 新しい・時刻が変わったので読んだもの

        void execute( job::range, u32 ) override
        {
            files = asset::code_files( code_folders );
            std::error_code ec;
            if( !assets.empty() && std::filesystem::is_directory( assets, ec ) )
            {
                for( auto it = std::filesystem::recursive_directory_iterator( assets, ec ); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment( ec ) )
                {
                    if( it->is_regular_file( ec ) && asset::lower_extension( it->path() ) == asset::extensions::ui )
                    {
                        files.push_back( it->path() );
                    }
                }
            }
            for( const std::filesystem::path& file : files )
            {
                const std::filesystem::file_time_type time = file_time( file );
                if( const auto old = known.find( file ); old != known.end() && old->second == time )
                {
                    continue;
                }
                const std::string text = read_text_file( file ).value_or( std::string() );
                read.insert_or_assign( file, entry{ .time = time, .keys = asset::lower_extension( file ) == asset::extensions::ui ? markup_string_keys( text ) : code_string_keys( text ) } );
            }
        }
    };

    strings_usage::strings_usage( std::filesystem::path assets, std::vector<std::filesystem::path> code_folders, job::scheduler* jobs )
        : m_assets( std::move( assets ) ), m_code_folders( std::move( code_folders ) ), m_jobs( jobs )
    {
    }

    strings_usage::~strings_usage() { wait(); }

    void strings_usage::request()
    {
        if( m_scan )
        {
            return;
        }
        m_scan = std::make_unique<scan_task>();
        m_scan->assets = m_assets;
        m_scan->code_folders = m_code_folders;
        for( const auto& [ file, e ] : m_entries )
        {
            m_scan->known.emplace( file, e.time );
        }
        if( m_jobs == nullptr )
        {
            m_scan->execute( {}, 0 );
            return;
        }
        m_jobs->submit( *m_scan );
    }

    void strings_usage::wait()
    {
        if( m_scan && m_jobs != nullptr )
        {
            m_jobs->wait( *m_scan );
        }
    }

    bool strings_usage::receive()
    {
        if( !m_scan || ( m_jobs != nullptr && !m_scan->done() ) )
        {
            return false;
        }
        const std::unique_ptr<scan_task> scan = std::move( m_scan );
        // 読んだものと、時刻が同じで読まなかったもの(頼んでから m_entries は変わっていない)
        std::map<std::filesystem::path, entry> next;
        for( const std::filesystem::path& file : scan->files )
        {
            if( const auto read = scan->read.find( file ); read != scan->read.end() )
            {
                next.try_emplace( file, std::move( read->second ) );
            }
            else if( const auto old = m_entries.find( file ); old != m_entries.end() )
            {
                next.try_emplace( file, std::move( old->second ) );
            }
        }
        const bool changed = !scan->read.empty() || next.size() != m_entries.size();   // 変わった・新しい・消えたファイル
        m_entries = std::move( next );
        if( changed )
        {
            rebuild();
            ++m_version;
        }
        return changed;
    }

    bool strings_usage::refresh()
    {
        wait();
        const bool earlier = receive();   // 前に頼んだもの
        request();
        wait();
        const bool now = receive();
        return earlier || now;
    }

    void strings_usage::rebuild()
    {
        m_uses.clear();
        for( const auto& [ file, e ] : m_entries )   // ファイルの名前の順
        {
            for( const auto& [ key, line ] : e.keys )
            {
                m_uses[ key ].push_back( { file, line } );
            }
        }
    }

    bool strings_usage::used( std::string_view key ) const { return m_uses.find( key ) != m_uses.end(); }

    std::span<const string_key_use> strings_usage::uses( std::string_view key ) const
    {
        const auto found = m_uses.find( key );
        return found == m_uses.end() ? std::span<const string_key_use>() : std::span<const string_key_use>( found->second );
    }

    std::vector<std::string> strings_usage::keys() const
    {
        std::vector<std::string> out;
        for( const auto& [ key, uses_of_key ] : m_uses )
        {
            out.push_back( key );
        }
        std::ranges::sort( out );
        return out;
    }
}
