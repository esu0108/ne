#pragma once

// 要素に合うスタイルシートの規則を、勝つ順に並べる(UI レイアウトのインスペクタ)。
//
//   const auto rules = match_style_rules( preview_doc, node, sources );   // sources[ i ] は document に足した順の .nss
//   rules[ 0 ] が一番強い。declarations[ k ].overridden なら、より強い規則(か同じ規則の後の宣言)が同じ項目を全部書いている
//
// - 勝つ順は document と同じ: 詳しさ(クラスと状態の数)の大きい順、同じなら後に足した(後のファイルの後の)規則
// - , で区切ったセレクターは、合うもののうち一番詳しいもの
// - 上書きはスタイルの項目で比べる(padding は padding-left なども書く)。値の $変数は置き換えてから読む。読めない宣言は invalid
// - transition・animation は名前で比べる

#include "nss_source.h"

#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"

#include <span>
#include <string>
#include <vector>

namespace ne::editor
{
    struct matched_declaration
    {
        u32 index = 0;   // nss_rule::declarations の番号
        bool overridden = false;
        bool invalid = false;
    };

    struct matched_rule
    {
        u32 sheet = 0;   // sources の番号
        u32 rule = 0;    // nss_source::rules の番号
        std::string selector;   // 合ったセレクター
        u32 specificity = 0;
        std::vector<matched_declaration> declarations;
    };

    // 規則の宣言を調べる(後の宣言から。state はより強い規則が書いた項目で、これの分を足す)。
    // 規則 1 つだけなら state は空で、同じ規則の後の宣言に上書きされたものと読めないものが分かる
    struct cascade_state
    {
        ui::style_property_set covered;
        std::vector<std::string> named;   // transition・animation
    };
    std::vector<matched_declaration> check_declarations( const nss_source& source, const nss_rule& rule, cascade_state& state );

    std::vector<matched_rule> match_style_rules( const ui::document& doc, ui::node n, std::span<const nss_source* const> sources, ui::state_flags extra = 0 );
}
