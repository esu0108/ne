#pragma once

// ne が扱う言語とフォントの表(cmake/ne_languages.cmake から生成。言語やフォントを足すのはそちら)。
//
// - フォント: Noto Sans の系統。先頭は Noto Sans(ラテン・ギリシャ・キリル。いつも入れる)。CJK は漢字の字形が地域で違うので言語ごと。
//   エディタ(editor::ui_fonts)は全部を、ゲームのプロジェクト(ne_project)は対応する言語に要るものだけを持つ。
// - 言語: ゲームが対応できる言語と、その字を出すのに要るフォント。
//
// どこでも使える(OS・GPU によらない)。

#include "ne/core/types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne
{
    struct catalog_font
    {
        std::string_view key;    // 言語の表から引く名前("latin"、"ja"、"sc" …)
        std::string_view name;   // 見せる名前("Noto Sans JP")
        std::string_view file;   // 置くファイルの名前("NotoSansJP.ttf"。ライセンスは license_file_name())
        u64 bytes = 0;           // フォントのファイルの大きさ(バイト)
        std::span<const std::string_view> languages;   // 先に使う言語(BCP 47。font_library::add() に渡す。空ならどの言語でも)
    };

    struct catalog_language
    {
        std::string_view tag;            // 言語のタグ(BCP 47。"ja"、"zh-Hans")
        std::string_view native_name;    // その言語での名前("日本語"、"简体中文")
        std::string_view english_name;   // 英語での名前("Japanese"。一覧で探すときに使う)
        std::string_view font;           // 字を出すのに要るフォントの key(Noto Sans で足りるなら "latin")
    };

    std::span<const catalog_font> catalog_fonts() noexcept;           // 表のフォントの一覧(先頭は Noto Sans)
    std::span<const catalog_language> catalog_languages() noexcept;   // 表の言語の一覧(表の順)
    const catalog_font* find_catalog_font( std::string_view key ) noexcept;
    const catalog_language* find_catalog_language( std::string_view tag ) noexcept;   // タグの言語を探す(表のタグそのものと比べる。大文字・小文字は区別しない。無ければ nullptr)

    // ライセンスのファイルの名前("NotoSansJP.ttf" → "NotoSansJP.OFL.txt")
    std::string license_file_name( const catalog_font& font );

    // 言語の字を出すのに要るフォント(先頭は Noto Sans。同じフォントは 1 回。表の順)。知らないタグは飛ばす
    std::vector<const catalog_font*> fonts_for_languages( std::span<const std::string> tags );

    // OS の言語(BCP 47。"ja-JP"、"zh-TW")に合う表の言語。詳しいタグから探し、フォントの言語(zh-TW → 繁體中文)も見る。無ければ "en"
    std::string_view default_language( std::string_view os_language ) noexcept;

    // 探す: query(空白を除いた文字列)がタグ・その言語での名前・英語の名前のどれかに含まれる(英字は大文字・小文字を区別しない)。空なら true
    bool language_matches( const catalog_language& language, std::string_view query ) noexcept;
}
