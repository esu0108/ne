#pragma once

// スタイルシートのファイル(.nss)を、書き戻せる形で読む(エディタ用。描くための読み方は ui::parse_style_sheet())。
//
//   const nss_source src = nss_source::parse( text );
//   for( const nss_rule& r : src.rules ) { r.selector … r.declarations[ i ].name / value … }
//   text = nss_set_value( text, src.rules[ 0 ].declarations[ 1 ], "12px" );   // その値の所だけ差し替える
//   src.update( before, text );   // 変えた後に読み直す(1 つの規則の中だけ変えたなら、その規則だけ)
//
// - 規則(セレクター { 宣言; … })、変数($名前: 値;)を、元の文字列の中の位置と一緒に持つ。@keyframes などの @ の塊は飛ばす
// - コメント(/* */ と //)は読まないが、書き戻しでは残す(変えた所の外は 1 文字も変えない)
// - 宣言の値は書いたまま($変数も)。expand() で変数を置き換えた値

#include "ne/core/types.h"

#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct nss_declaration
    {
        std::string name;
        std::string value;    // 前後の空白を除いたもの
        u32 begin = 0;        // 名前の始まり
        u32 value_begin = 0;  // 値の始まり
        u32 value_end = 0;    // 値の終わり(; と前の空白を含まない)
        u32 end = 0;          // ; の後(無ければ値の終わり)
        u32 line = 1;

        friend bool operator==( const nss_declaration&, const nss_declaration& ) = default;
    };

    struct nss_rule
    {
        std::string selector;   // 書いたまま(, で区切った複数のこともある。前後の空白を除く)
        u32 selector_begin = 0;
        u32 open = 0;    // { の位置
        u32 close = 0;   // } の位置
        u32 line = 1;
        std::vector<nss_declaration> declarations;

        std::vector<std::string> selectors() const;   // , で区切ったもの
        friend bool operator==( const nss_rule&, const nss_rule& ) = default;
    };

    struct nss_variable
    {
        std::string name;    // $ を除く
        std::string value;

        friend bool operator==( const nss_variable&, const nss_variable& ) = default;
    };

    struct nss_source
    {
        std::vector<nss_rule> rules;
        std::vector<nss_variable> variables;

        static nss_source parse( std::string_view text );
        // before(今の中身を読んだ文字)を after に変えた後に読み直す。変えた所が 1 つの規則の { } の中に収まり、
        // 規則の区切り({ } とコメントの範囲)が変わらなければ、その規則の宣言だけ読み直して後ろの位置と行をずらす(true)。
        // そうでなければ全体を読む(false)。どちらでも parse( after ) と同じ結果
        bool update( std::string_view before, std::string_view after );
        std::string expand( std::string_view value ) const;   // $名前 を変数の値に(後に書いた変数を先に見る)

        friend bool operator==( const nss_source&, const nss_source& ) = default;
    };

    // 書き換えた文字列を返す(変えた所の外はそのまま)
    std::string nss_set_value( std::string_view text, const nss_declaration& declaration, std::string_view value );
    std::string nss_set_selector( std::string_view text, const nss_rule& rule, std::string_view selector );
    std::string nss_add_declaration( std::string_view text, const nss_rule& rule, std::string_view name, std::string_view value );
    std::string nss_remove_declaration( std::string_view text, const nss_declaration& declaration );
    std::string nss_add_rule( std::string_view text, std::string_view selector );   // 最後に空の規則を足す
    std::string nss_remove_rule( std::string_view text, const nss_rule& rule );
    // property を value にする: その名前の宣言が有れば最後のものを替え、無ければ最後に足す(短い書き方より後なので勝つ)
    std::string nss_set_property( std::string_view text, const nss_rule& rule, std::string_view property, std::string_view value );

    // .nui の style 属性(宣言を ; で並べたもの。位置は style の文字の中)
    std::vector<nss_declaration> nss_style_declarations( std::string_view style );
    std::string nss_style_set_property( std::string_view style, std::string_view property, std::string_view value );   // 同じ決まり
}
