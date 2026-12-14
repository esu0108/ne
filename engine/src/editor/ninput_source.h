#pragma once

// 入力の割り当てのファイル(.ninput)を、書き戻せる形で読む(エディタ用。ゲームの読み方は platform::parse_input_map())。
//
//   const ninput_source src = ninput_source::parse( text );
//   for( const std::string& a : src.actions() ) { for( u32 i : src.lines_of( a ) ) { src.lines[ i ].source … } }
//   text = ninput_set_input( text, src.lines[ 2 ], "key.w +y" );   // その行の入力と修飾だけ書き換える
//
// - 行ごとに、アクションの名前と、入力と修飾(コメントの前まで)の位置を持つ。コメントだけの行と空の行は持たない
// - 書き換えは変えた所だけ(コメントと桁揃えは残す)。足す行は、そのアクションの最後の行の後に、入力の列を揃えて置く

#include "ne/core/types.h"

#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct ninput_line
    {
        u32 number = 1;         // ファイルの行
        u32 begin = 0;          // 行の始まり
        u32 end = 0;            // 行の終わり(改行の前)
        u32 action_begin = 0;
        u32 action_end = 0;
        u32 input_begin = 0;    // 入力と修飾(無ければ action_end)
        u32 input_end = 0;      // コメントと後ろの空白の前
        std::string action;
        std::string source;      // "key.w"
        std::string direction;   // "+x" "-x" "+y" "-y" "-" か空
        std::string scale;       // "2" か空
        bool valid = true;       // platform::parse_input_map() で読める
        std::string message;     // 読めない理由
    };

    struct ninput_source
    {
        std::vector<ninput_line> lines;

        static ninput_source parse( std::string_view text );
        std::vector<std::string> actions() const;            // 初めて出た順
        std::vector<u32> lines_of( std::string_view action ) const;
    };

    // 入力と修飾の書き方("key.w +y scale=2")
    std::string ninput_compose( std::string_view source, std::string_view direction, std::string_view scale );

    std::string ninput_set_input( std::string_view text, const ninput_line& line, std::string_view input );
    std::string ninput_remove_line( std::string_view text, const ninput_line& line );
    // action の最後の行の後に足す(無ければファイルの最後)
    std::string ninput_add( std::string_view text, const ninput_source& source, std::string_view action, std::string_view input );
    std::string ninput_rename( std::string_view text, const ninput_source& source, std::string_view from, std::string_view to );
    std::string ninput_remove_action( std::string_view text, const ninput_source& source, std::string_view action );
}
