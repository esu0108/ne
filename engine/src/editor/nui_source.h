#pragma once

// UI のファイル(.nui)を、書き戻せる形で読む(エディタ用。作るための読み方は ui::parse_markup())。
//
//   const nui_source src = nui_source::parse( text );   // elements は ui::markup::elements() と同じ順(作る順)
//   text = nui_set_attribute( text, src.elements[ 3 ], "class", "title big" );   // その属性の所だけ書き換える
//   text = nui_insert( text, src, { .parent = 2, .index = 0 }, "<box/>" );         // 字下げを合わせて足す
//
// - 要素(タグ・属性と、元の文字列の中の位置)、box の中に直接書いた文字(loose_text。markup ではクラスの無い text の要素)を持つ
// - コメント、<stylesheet>、</template> などは要素にしない。<template> の中の要素は in_template(その一番外は親が無く、roots でなく
//   templates[ 番号 ].roots に入る)。置く所(nui_place)は「親の要素」か「一番外」か「テンプレートの一番外」
// - 書き換えは変えた所だけ(コメントと字下げは残す)。足す・動かすときは、隣か親の行の字下げに合わせる
// - 書き間違いのあるファイルでは、番号が markup と合わないことがある(呼ぶ側は markup の書き間違いが無いときだけ直す)

#include "ne/core/types.h"
#include "ne/ui/markup.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct nui_attribute
    {
        std::string name;
        std::string value;     // 文字参照を戻したもの
        u32 begin = 0;         // 名前の始まり
        u32 end = 0;           // 値の後(引用符を含む)
        u32 value_begin = 0;   // 値の始まり(引用符の中)
        u32 value_end = 0;
    };

    struct nui_element
    {
        std::string tag;           // loose_text なら "text"
        bool loose_text = false;   // box の中に直接書いた文字(begin〜end がその文字。前後の空白を除く)
        ui::markup_content content = ui::markup_content::elements;   // 中に書けるもの
        std::vector<nui_attribute> attributes;
        u32 begin = 0;         // < の位置
        u32 open_end = 0;      // 開きタグの > の後
        u32 close_begin = 0;   // 閉じタグの < の位置(閉じなら open_end)
        u32 end = 0;           // 閉じタグの > の後(閉じなら open_end)
        bool self_closing = false;
        u32 line = 1;
        std::optional<u32> parent;
        std::vector<u32> children;
        bool in_template = false;
        std::optional<u32> template_index;   // テンプレートの中なら、その番号(nui_source::templates)

        const nui_attribute* attribute( std::string_view name ) const noexcept;
        bool raw_content() const noexcept { return !loose_text && content == ui::markup_content::text; }   // 中身は文字
        bool container() const noexcept;   // どんな子の要素も持てる(box・slot・page・知らない名前のタグ。dropdown などは決まった子だけなので違う)
    };

    // 要素を置く所: parent の子の index 番目。parent が無ければ一番外(in_template があれば、その番号のテンプレートの一番外)
    struct nui_place
    {
        std::optional<u32> parent;
        u32 index = 0;
        std::optional<u32> in_template;   // parent が無いときだけ見る
        friend bool operator==( const nui_place&, const nui_place& ) = default;
    };

    struct nui_template
    {
        std::string name;
        u32 line = 1;
        u32 open_end = 0;      // <template …> の > の後
        u32 close_begin = 0;   // </template> の < の位置
        std::vector<u32> roots;   // テンプレートの一番外の要素(親は無い)
    };

    struct nui_source
    {
        std::vector<nui_element> elements;   // ui::markup::elements() と同じ順
        std::vector<u32> roots;              // 一番外の要素(テンプレートの中を除く)
        std::vector<nui_template> templates; // 書いた順

        static nui_source parse( std::string_view text );
        u32 subtree_size( u32 element ) const noexcept;   // 子孫を含めた数(番号は element から続く)
        bool contains( u32 ancestor, u32 element ) const noexcept;   // element は ancestor か、その子孫
        // 親(無ければ一番外。in_template があればそのテンプレートの一番外)の子の並び
        std::span<const u32> siblings( std::optional<u32> parent, std::optional<u32> in_template = std::nullopt ) const noexcept;
        std::span<const u32> siblings( const nui_place& place ) const noexcept { return siblings( place.parent, place.in_template ); }
        nui_place place_of( u32 element ) const noexcept;   // 今ある所
        u32 index_in_parent( u32 element ) const noexcept { return place_of( element ).index; }
        const nui_template* template_of( u32 element ) const noexcept;   // テンプレートの中なら、そのテンプレート
    };

    std::string nui_escape_attribute( std::string_view value );   // & < > "
    std::string nui_escape_text( std::string_view value );        // & < >

    // 書き換えた文字列を返す(変えた所の外はそのまま)
    // 属性: 有れば値を替え、空なら消し、無ければ開きタグの最後に足す
    std::string nui_set_attribute( std::string_view text, const nui_element& element, std::string_view name, std::string_view value );
    // 文字: text・rich の中身(rich は書いたまま)か、loose_text。閉じの <text/> は <text>…</text> にする
    std::string nui_set_text( std::string_view text, const nui_element& element, std::string_view value );
    std::string nui_remove( std::string_view text, const nui_element& element );   // 行にこれだけなら行ごと
    // at に足す(snippet は 1 つの要素。字下げは合わせる)
    std::string nui_insert( std::string_view text, const nui_source& source, const nui_place& at, std::string_view snippet );
    // element を to へ(今の並びでの番号。element の子孫には入れられない)。
    // nui_move_target() は動かした後の置く所(動かした後の木で siblings( 親 )[ index ] が element)
    nui_place nui_move_target( const nui_source& source, u32 element, const nui_place& to );
    std::string nui_move( std::string_view text, const nui_source& source, u32 element, const nui_place& to );
    // すぐ後ろにコピーを足す(コピーの id は消す。同じ id を2回書くと書き間違いになる)
    std::string nui_duplicate( std::string_view text, const nui_source& source, u32 element );
    // 要素の文字(子孫ごと。行の頭にあれば字下げを外す。コピーする・切り取るとき)
    std::string nui_snippet( std::string_view text, const nui_element& element );
    // 貼る文字: 要素 1 つだけ(前後は空白だけ。テンプレート・<stylesheet> は無し)なら、into に有る id を消したもの。ほかは無し
    std::optional<std::string> nui_paste_snippet( std::string_view clip, const nui_source& into );
}
