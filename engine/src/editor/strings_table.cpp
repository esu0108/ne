#include "strings_table.h"

#include "edit_history.h"
#include "panel_helpers.h"

#include "ne/asset/extensions.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/core/language.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/string_table.h"

#include <algorithm>
#include <format>

namespace ne::editor
{
    namespace
    {
        constexpr char pending_separator = '\n';   // 状態の中の足しただけのキー(キーは改行を含まない)

        std::string tag_of( std::string_view language )
        {
            const std::vector<std::string> tags = language_fallbacks( language );
            return tags.empty() ? ascii_lower( language ) : tags.front();
        }

    }

    // --- 読む・書く ---

    void strings_table::load( const std::filesystem::path& folder, std::span<const std::string> languages )
    {
        std::vector<std::filesystem::path> found;
        std::error_code ec;
        for( const std::filesystem::directory_entry& e : std::filesystem::directory_iterator( folder, ec ) )
        {
            if( e.is_regular_file( ec ) && asset::lower_extension( e.path() ) == asset::extensions::strings )
            {
                found.push_back( e.path() );
            }
        }
        std::ranges::sort( found );

        m_files.clear();
        const auto add = [ & ]( std::string language ) {
            const std::string tag = tag_of( language );
            if( std::ranges::any_of( m_files, [ & ]( const language_file& f ) { return tag_of( f.language ) == tag; } ) )
            {
                return;
            }
            language_file f{ .language = std::move( language ), .path = {}, .text = {}, .saved = {}, .source = {} };
            const auto file = std::ranges::find_if( found, [ & ]( const std::filesystem::path& p ) { return tag_of( path_to_utf8( p.stem() ) ) == tag; } );
            f.path = file != found.end() ? *file : folder / utf8_to_path( f.language + std::string( asset::extensions::strings ) );
            f.saved = file != found.end() ? read_text_file( *file ).value_or( std::string() ) : std::string();
            f.text = f.saved;
            f.source = ntxt_source::parse( f.text );
            m_files.push_back( std::move( f ) );
        };
        for( const std::string& language : languages )
        {
            add( language );
        }
        for( const std::filesystem::path& p : found )
        {
            add( path_to_utf8( p.stem() ) );
        }
        reindex();
    }

    result<void> strings_table::save()
    {
        for( language_file& f : m_files )
        {
            if( !f.modified() )
            {
                continue;
            }
            std::error_code ec;
            std::filesystem::create_directories( f.path.parent_path(), ec );
            if( auto written = write_file_atomically( f.path, f.text ); !written )
            {
                return written;
            }
            f.saved = f.text;
        }
        return {};
    }

    bool strings_table::modified() const noexcept
    {
        return std::ranges::any_of( m_files, &language_file::modified );
    }

    std::optional<std::size_t> strings_table::find_language( std::string_view language ) const
    {
        const std::string tag = tag_of( language );
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            if( tag_of( m_files[ i ].language ) == tag )
            {
                return i;
            }
        }
        return std::nullopt;
    }

    // --- 索引 ---

    void strings_table::reindex()
    {
        m_keys.clear();
        m_key_index.clear();
        m_lines.assign( m_files.size(), {} );
        m_problems = 0;
        const auto add_key_index = [ this ]( const std::string& key ) {
            if( m_key_index.try_emplace( key, m_keys.size() ).second )
            {
                m_keys.push_back( key );
            }
        };
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            const std::vector<ntxt_line>& lines = m_files[ i ].source.lines;
            for( std::size_t l = 0; l < lines.size(); ++l )
            {
                if( lines[ l ].problem != ntxt_problem::none )
                {
                    ++m_problems;
                }
                if( lines[ l ].valid )
                {
                    m_lines[ i ].insert_or_assign( lines[ l ].key, l );   // 同じキーは後が勝つ
                    add_key_index( lines[ l ].key );
                }
            }
        }
        std::erase_if( m_pending, [ this ]( const std::string& k ) { return m_key_index.contains( k ); } );
        for( const std::string& k : m_pending )
        {
            add_key_index( k );
        }
        m_missing.clear();
        for( const key_lines& l : m_lines )
        {
            m_missing.push_back( m_keys.size() - l.size() );
        }
        find_placeholder_issues();
    }

    // 訳の {名前} を頼りの言語(最初の言語)と比べる
    void strings_table::find_placeholder_issues()
    {
        m_issues.clear();
        m_issue_keys.assign( m_files.size(), {} );
        m_issue_key_total = 0;
        const auto issue = [ this ]( placeholder_issue found ) {
            m_issue_keys[ found.language ].try_emplace( found.key, m_issues.size() );
            m_issues.push_back( std::move( found ) );
        };
        using kind = placeholder_issue::kind;
        for( const std::string& key : m_keys )
        {
            const std::size_t before = m_issues.size();
            const std::optional<std::string_view> base_text = value( 0, key );
            const ui::placeholder_scan base = base_text ? ui::placeholders_of( *base_text ) : ui::placeholder_scan{};
            for( std::size_t i = 0; i < m_files.size(); ++i )
            {
                const std::optional<std::string_view> text = value( i, key );
                if( !text )
                {
                    continue;
                }
                const ui::placeholder_scan scan = i == 0 ? base : ui::placeholders_of( *text );
                for( const ui::placeholder_error& e : scan.errors )
                {
                    issue( { .language = i, .key = key, .what = kind::error, .name = e.name, .error = e } );
                }
                if( i == 0 || !base_text )
                {
                    continue;
                }
                for( const std::string& name : base.names )
                {
                    if( !std::ranges::binary_search( scan.names, name ) )
                    {
                        issue( { .language = i, .key = key, .what = kind::missing, .name = name, .error = {} } );
                    }
                }
                for( const std::string& name : scan.names )
                {
                    if( !std::ranges::binary_search( base.names, name ) )
                    {
                        issue( { .language = i, .key = key, .what = kind::extra, .name = name, .error = {} } );
                    }
                }
            }
            if( m_issues.size() > before )
            {
                ++m_issue_key_total;
            }
        }
    }

    bool strings_table::has_placeholder_issue( std::size_t language, std::string_view key ) const
    {
        return language < m_issue_keys.size() && m_issue_keys[ language ].find( key ) != m_issue_keys[ language ].end();
    }

    std::size_t strings_table::placeholder_issue_keys( std::size_t language ) const noexcept
    {
        return language < m_issue_keys.size() ? m_issue_keys[ language ].size() : 0;
    }

    bool strings_table::contains( std::string_view key ) const { return m_key_index.find( key ) != m_key_index.end(); }

    bool strings_table::pending( std::string_view key ) const { return std::ranges::find( m_pending, key ) != m_pending.end(); }

    std::optional<std::string_view> strings_table::value( std::size_t language, std::string_view key ) const
    {
        if( language >= m_lines.size() )
        {
            return std::nullopt;
        }
        const auto found = m_lines[ language ].find( key );
        return found == m_lines[ language ].end() ? std::nullopt : std::optional<std::string_view>( m_files[ language ].source.lines[ found->second ].value );
    }

    std::size_t strings_table::missing_count( std::size_t language ) const noexcept
    {
        return language < m_missing.size() ? m_missing[ language ] : 0;
    }

    std::size_t strings_table::missing_total() const noexcept
    {
        std::size_t total = 0;
        for( const std::size_t m : m_missing )
        {
            total += m;
        }
        return total;
    }

    bool strings_table::missing_somewhere( std::string_view key ) const
    {
        return std::ranges::any_of( m_lines, [ & ]( const key_lines& l ) { return l.find( key ) == l.end(); } );
    }

    // --- 直す ---

    void strings_table::set_text( std::size_t language, std::string text )
    {
        language_file& f = m_files[ language ];
        f.text = std::move( text );
        f.source = ntxt_source::parse( f.text );
    }

    bool strings_table::set_value( std::size_t language, std::string_view key, std::string_view cell )
    {
        if( language >= m_files.size() || !ui::is_string_key( key ) )
        {
            return false;
        }
        const std::optional<std::string_view> now = this->value( language, key );
        if( cell.empty() ? !now : now == cell )
        {
            return false;
        }
        const language_file& f = m_files[ language ];
        const bool listed = contains( key );
        set_text( language, cell.empty() ? ntxt_remove( f.text, f.source, key ) : ntxt_set( f.text, f.source, key, cell ) );
        reindex();
        if( listed && !contains( key ) )   // 最後の訳を消しても、キーは表に残す
        {
            m_pending.emplace_back( key );
            reindex();
        }
        return true;
    }

    bool strings_table::add_key( std::string_view key )
    {
        if( !ui::is_string_key( key ) || contains( key ) )
        {
            return false;
        }
        m_pending.emplace_back( key );
        reindex();
        return true;
    }

    bool strings_table::rename_key( std::string_view from, std::string_view to )
    {
        if( from == to || !ui::is_string_key( to ) || contains( to ) || !contains( from ) )
        {
            return false;
        }
        if( const auto p = std::ranges::find( m_pending, from ); p != m_pending.end() )
        {
            *p = std::string( to );
        }
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            set_text( i, ntxt_rename( m_files[ i ].text, m_files[ i ].source, from, to ) );
        }
        reindex();
        return true;
    }

    std::optional<std::string> strings_table::duplicate_key( std::string_view key )
    {
        if( !contains( key ) )
        {
            return std::nullopt;
        }
        std::string copy;
        for( u32 n = 2; copy.empty() || contains( copy ); ++n )
        {
            copy = std::format( "{}_{}", key, n );
        }
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            if( const std::optional<std::string_view> v = value( i, key ) )
            {
                const std::string text = ntxt_set( m_files[ i ].text, m_files[ i ].source, copy, *v );   // v は書き換える前に使う
                set_text( i, text );
            }
        }
        m_pending.push_back( copy );   // 訳が 1 つも無ければ足しただけのキー(あれば reindex() が外す)
        reindex();
        return copy;
    }

    bool strings_table::remove_key( std::string_view key )
    {
        if( !contains( key ) )
        {
            return false;
        }
        std::erase( m_pending, key );
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            set_text( i, ntxt_remove( m_files[ i ].text, m_files[ i ].source, key ) );
        }
        reindex();
        return true;
    }

    // --- 元に戻す ---

    // 言語ごとの文字、足しただけのキー(改行で区切る)
    std::string strings_table::state() const
    {
        std::string pending_text;
        for( const std::string& k : m_pending )
        {
            if( !pending_text.empty() )
            {
                pending_text += pending_separator;
            }
            pending_text += k;
        }
        std::vector<std::string_view> parts;
        for( const language_file& f : m_files )
        {
            parts.push_back( f.text );
        }
        parts.push_back( pending_text );
        return join_states( parts );
    }

    void strings_table::restore( std::string_view state_text )
    {
        const std::vector<std::string_view> parts = split_states( state_text );
        if( parts.size() != m_files.size() + 1 )
        {
            return;   // 言語の並びが違う(読み直した)
        }
        for( std::size_t i = 0; i < m_files.size(); ++i )
        {
            if( parts[ i ] != m_files[ i ].text )
            {
                set_text( i, std::string( parts[ i ] ) );
            }
        }
        m_pending.clear();
        for( std::string_view rest = parts.back(); !rest.empty(); )
        {
            const std::size_t end = std::min( rest.find( pending_separator ), rest.size() );
            m_pending.emplace_back( rest.substr( 0, end ) );
            rest.remove_prefix( std::min( end + 1, rest.size() ) );
        }
        reindex();
    }
}
