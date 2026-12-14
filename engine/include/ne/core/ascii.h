#pragma once

// ASCII の空白と、前後の空白を除く関数(設定ファイル・定義ファイル・マークアップを読むところで使う)。
// 改行に意味がある所があるので、空白の範囲で 3 つに分ける:
//
//   | 関数                         | 空白とみなすもの            | 使う所                                         |
//   | is_blank / trim_blanks       | スペース・タブ              | 行の中の文(改行は文の一部。リッチテキスト)    |
//   | is_line_space / trim_line    | スペース・タブ・CR          | 行ごとの定義(LF は行の区切り。CRLF の CR は空白) |
//   | is_space / trim              | スペース・タブ・CR・LF      | ファイル全体・改行を区切りに使わない形式       |
//
// Unicode の空白(全角スペースなど)は空白にしない。

#include <string_view>

namespace ne::ascii
{
    constexpr bool is_blank( char c ) noexcept { return c == ' ' || c == '\t'; }
    constexpr bool is_line_space( char c ) noexcept { return is_blank( c ) || c == '\r'; }
    constexpr bool is_space( char c ) noexcept { return is_line_space( c ) || c == '\n'; }

    namespace detail
    {
        template <bool ( *Space )( char ) noexcept>
        constexpr std::string_view trim_with( std::string_view s ) noexcept
        {
            while( !s.empty() && Space( s.front() ) )
            {
                s.remove_prefix( 1 );
            }
            while( !s.empty() && Space( s.back() ) )
            {
                s.remove_suffix( 1 );
            }
            return s;
        }
    }

    constexpr std::string_view trim_blanks( std::string_view s ) noexcept { return detail::trim_with<is_blank>( s ); }
    constexpr std::string_view trim_line( std::string_view s ) noexcept { return detail::trim_with<is_line_space>( s ); }
    constexpr std::string_view trim( std::string_view s ) noexcept { return detail::trim_with<is_space>( s ); }
}
