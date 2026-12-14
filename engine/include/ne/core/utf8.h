#pragma once

// UTF-8 の変換。ne の文字列は UTF-8(std::string)。OS の API に渡すときだけ wide にする。
//
// - utf8_to_utf16 / utf16_to_utf8: UTF-8 と UTF-16
// - utf8_to_wide / wide_to_utf8: UTF-8 と wchar_t の文字列(Windows では UTF-16、それ以外では UTF-32)
// - path_to_utf8 / path_to_generic_utf8 / utf8_to_path: std::filesystem::path と UTF-8。
//   path の std::string での出し入れ(string()・path(std::string))は Windows では ANSI になるので、使わずにこちらを使う
//
// 正しくない並びは U+FFFD にする。UTF-8 では、Unicode の勧める置き換え方(正しく始まった並びの、壊れたところまでで 1 つ)。
// どの OS でも同じ実装なので、結果も同じ。

#include <filesystem>
#include <string>
#include <string_view>

namespace ne
{
    std::u16string utf8_to_utf16( std::string_view utf8 );
    std::string utf16_to_utf8( std::u16string_view utf16 );

    std::wstring utf8_to_wide( std::string_view utf8 );
    std::string wide_to_utf8( std::wstring_view wide );

    std::string path_to_utf8( const std::filesystem::path& path );           // path を UTF-8 の文字列にする(区切りは OS のもの。Windows では \)
    std::string path_to_generic_utf8( const std::filesystem::path& path );   // path を UTF-8 の文字列にする(区切りは /)
    std::filesystem::path utf8_to_path( std::string_view utf8 );
}
