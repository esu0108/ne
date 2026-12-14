#pragma once

// 「キー = 値」の行の並びを読む(.nmeta・.nmat・.ntxt・設定・プロジェクトのファイル)。
//
//   for( const key_value::line& l : key_value::lines( text ) )
//   {
//       if( !l.has_equal ) { /* '=' の無い行(エラーにするか飛ばすかは読む側) */ continue; }
//       if( l.key == "guid" ) { ... l.value ... }
//   }
//
// - 行は LF で分ける(CRLF の CR は空白)。先頭の BOM は飛ばす
// - 空の行と、# から始まる行(コメント)は渡さない
// - key と value は最初の '=' の前と後(前後のスペース・タブ・CR を除く)。値の中の '=' はそのまま

#include "ne/core/ascii.h"
#include "ne/core/types.h"

#include <iterator>
#include <string_view>

namespace ne::key_value
{
    struct line
    {
        u32 number = 0;           // 行の番号(1 から)
        std::string_view text;    // 行の中身(前後の空白を除いたもの)
        std::string_view key;     // キー('=' の前。'=' が無ければ空)
        std::string_view value;   // 値('=' の後。'=' が無ければ空)
        bool has_equal = false;
    };

    class lines
    {
    public:
        explicit lines( std::string_view text ) noexcept : m_text( text.starts_with( "\xEF\xBB\xBF" ) ? text.substr( 3 ) : text ) {}

        class iterator
        {
        public:
            using value_type = line;
            using difference_type = std::ptrdiff_t;

            iterator() noexcept = default;
            explicit iterator( std::string_view rest ) noexcept : m_rest( rest ), m_more( true ) { advance(); }

            const line& operator*() const noexcept { return m_line; }
            const line* operator->() const noexcept { return &m_line; }
            iterator& operator++() noexcept
            {
                advance();
                return *this;
            }
            iterator operator++( int ) noexcept
            {
                iterator before = *this;
                advance();
                return before;
            }
            friend bool operator==( const iterator& it, std::default_sentinel_t ) noexcept { return !it.m_more; }

        private:
            void advance() noexcept
            {
                while( !m_rest.empty() )
                {
                    ++m_number;
                    const std::size_t end = m_rest.find( '\n' );
                    const std::string_view row = ascii::trim_line( m_rest.substr( 0, end ) );
                    m_rest = end == std::string_view::npos ? std::string_view() : m_rest.substr( end + 1 );
                    if( row.empty() || row.front() == '#' )
                    {
                        continue;
                    }
                    const std::size_t equal = row.find( '=' );
                    m_line = { .number = m_number, .text = row, .has_equal = equal != std::string_view::npos };
                    if( m_line.has_equal )
                    {
                        m_line.key = ascii::trim_line( row.substr( 0, equal ) );
                        m_line.value = ascii::trim_line( row.substr( equal + 1 ) );
                    }
                    return;
                }
                m_more = false;
            }

            std::string_view m_rest;
            line m_line;
            u32 m_number = 0;
            bool m_more = false;
        };

        iterator begin() const noexcept { return iterator( m_text ); }
        std::default_sentinel_t end() const noexcept { return {}; }

    private:
        std::string_view m_text;
    };
}
