#pragma once

// 文字の表のファイル(.ntxt)を、書き戻せる形で読む(エディタ用。ゲームの読み方は ui::parse_strings())。
//
//   const ntxt_source src = ntxt_source::parse( text );
//   src.find( "menu.start" )->value;                 // 文字(\n は改行に戻したもの)
//   text = ntxt_set( text, src, "menu.start", "はじめる" );   // その行の文字だけ書き換える。無ければ足す
//
// - 行ごとに、キーと文字の位置を持つ。コメントだけの行と空の行は持たない(書き換えても残す)
// - 足す行は、同じ組(最後の . の前)のキーの最後の行の後。無ければファイルの最後。改行はファイルに合わせる(\r\n か \n)

#include "ne/core/types.h"

#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // 行の書き間違い(テキストは見せる側が作る)
    enum class ntxt_problem : u8
    {
        none,
        not_key_value,   // キー = 文字 の形でない(= が無い・キーに使えない字)
        duplicate,       // 前の行と同じキー(後の行を使う)
    };

    struct ntxt_line
    {
        u32 number = 1;         // ファイルの行
        u32 begin = 0;          // 行の始まり
        u32 end = 0;            // 行の終わり(改行の前)
        u32 value_begin = 0;    // 文字(= の後の空白の後。書き間違いの行は end)
        u32 value_end = 0;      // 後ろの空白の前
        std::string key;
        std::string value;      // \n・\\ を戻したもの
        bool valid = true;      // キー = 文字 の形
        ntxt_problem problem = ntxt_problem::none;
    };

    struct ntxt_source
    {
        std::vector<ntxt_line> lines;

        static ntxt_source parse( std::string_view text );
        const ntxt_line* find( std::string_view key ) const noexcept;   // 最後の行(同じキーは後が勝つ)
        std::vector<std::string> keys() const;                          // 初めて出た順
        std::size_t problem_count() const noexcept;                     // 書き間違い・同じキーの行
    };

    // 文字を替える(無ければ足す)。value は改行を含む文字のまま(書くときに \n にする)
    std::string ntxt_set( std::string_view text, const ntxt_source& source, std::string_view key, std::string_view value );
    std::string ntxt_remove( std::string_view text, const ntxt_source& source, std::string_view key );   // そのキーの行を全部
    std::string ntxt_rename( std::string_view text, const ntxt_source& source, std::string_view from, std::string_view to );
}
