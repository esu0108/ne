#pragma once

// リッチテキスト: タグを埋め込んだ文字列を、文字列と範囲ごとのスタイルに分ける(document::set_rich_text が使う)。
//
//   <b>太字</b>           太さ 700(<w=600> で値を指定。1〜1000)
//   <i>斜体</i>           斜体(フォントに斜体が無ければ字を傾ける)
//   <color=#f80>色</color> 字の色(.nss と同じ書き方)
//   <size=1.5>大</size>    字の大きさに掛ける(入れ子なら掛け合わせる)
//   <font=title>…</font>   フォントの系統(font_library の名前。知らない系統なら要素の系統)
//   <u>下線</u> <s>取り消し線</s>
//   <span class=fire>…</span>   .nss の規則でスタイルを決める(class="a b" で複数)
//   <img=coin>             文の中の画像(document::set_inline_image で登録した名前。閉じない。<img=coin/> とも書ける)
//
// 閉じタグは一番近い同じ名前のタグを閉じる(間の閉じていないタグも閉じる)。最後まで閉じなければ文字列の終わりで閉じる。
// < を文字として書くには <<。読めないタグはログに出し、そのまま文字として残す。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/ui/draw_list.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // 範囲のスタイル(書いたものだけ値を持つ)
    struct rich_text_format
    {
        float scale = 1.0f;                  // <size> で決めた字の大きさの倍率(入れ子は掛け合わせる)
        std::optional<float> weight;         // <b> / <w> で決めた太さ
        std::optional<bool> italic;          // <i> で決めた斜体
        std::optional<color> fill;           // <color> で決めた色
        std::optional<bool> underline;       // <u> で決めた下線
        std::optional<bool> strikeout;       // <s> で決めた取り消し線
        std::vector<u32> classes;            // <span class> で決めたクラス(class_id)
        std::string image;                   // <img> の画像の名前(範囲は U+FFFC の 1 字)
        std::string family;                  // <font> で決めたフォントの系統

        bool empty() const noexcept
        {
            return scale == 1.0f && !weight && !italic && !fill && !underline && !strikeout && classes.empty() && image.empty() && family.empty();
        }
        friend bool operator==( const rich_text_format&, const rich_text_format& ) = default;
    };

    struct rich_text_span
    {
        u32 first = 0;   // text のバイトの範囲(範囲どうしは重ならず、順に並ぶ)
        u32 end = 0;
        rich_text_format format;
        friend bool operator==( const rich_text_span&, const rich_text_span& ) = default;
    };

    struct rich_text
    {
        std::string text;                     // タグを除いた文字列
        std::vector<rich_text_span> spans;    // 範囲ごとのスタイル(スタイルの無い所は範囲を持たない)
        u32 errors = 0;                       // 読めなかったタグの数(ログに出したもの)
        friend bool operator==( const rich_text& a, const rich_text& b ) noexcept { return a.text == b.text && a.spans == b.spans; }
    };

    // リッチテキストのタグを読む(name はログに出す名前)
    rich_text parse_rich_text( std::string_view markup, std::string_view name = "<rich text>" );

    // 文の中の画像の字(U+FFFC)
    inline constexpr std::string_view object_replacement_character = "\xEF\xBF\xBC";
}
