#pragma once

// ui::markup: 要素の木を書いたファイル(.nui)を読み、document に要素を作る。見た目は .nss(クラス)に書き、.nui には構造と名前を書く。
//
//   <!-- コメント -->
//   <panel id="inventory" class="inventory">          知らない名前のタグは box と同じ(名前を先頭のクラスにする)
//     <box class="header">
//       <text class="title">インベントリ</text>         文字(空白と改行は1つの空白にまとめる。white-space: pre-line などなら残す。&lt; &gt; &amp; &quot; &#10;(改行))
//       <box id="close" class="control close">×</box>  box の中に直接書いた文字は、クラスの無い text の要素になる
//     </box>
//     <slot id="search" class="search-slot"/>          アプリが C++ のウィジェット(virtual_grid、canvas など)を置くコンテナ
//     <rich id="description"><b>説明</b></rich>       リッチテキスト(ne/ui/rich_text.h。中身をそのまま渡す。&#10; は改行)
//     <image id="coin" image="coin"/>                   画像(document::set_inline_image で登録した名前)
//     <image src="textures/coin.png"/>                  画像(assets/ からのパス。app::ui_images が読み込む)
//     <icon name="play" class="icon"/>                  線のアイコン(ne/ui/icons.h。大きさは .nss で、色は文字の色)
//     <box style="padding: 8px; gap: 4px"/>           その要素だけのスタイル(.nss の宣言と同じ書き方。CSS のインラインの style と同じく
//                                                       規則より強い: document::set_inline_style。transition・animation は書けない)
//     <box lang="zh-Hans"><text>简体中文</text></box>   言語(document::set_language。子孫の文字はその言語の字形のフォントで)
//     <box id="new" tooltip="@hud.new_hint"/>          ツールチップ(document::set_tooltip。乗ると出す: ui::tooltip。文字の要素に書くと
//                                                       当たり判定も付く。"@キー" は document_localizer が訳す)
//   </panel>
//
//   入力のウィジェット(ne/ui/widgets.h と同じもの。作って値をつなぐのは ui::markup_widgets。ゲームの画面の UI なら app::ui_screen::edit()):
//   <checkbox id="shadow" value="true">影を落とす</checkbox>
//   <slider id="volume" min="0" max="100" step="5"/>              key-step も書ける(意味は slider_options。number-field にも同じ 4 つを書ける)
//   <number-field id="speed" min="0" decimals="1" label="速さ"/>  integer(整数だけにする)も書ける
//   <text-field id="name" placeholder="名前" max-length="16"/>    multiline(複数行)も書ける
//   <progress-bar id="loading" value="0.5"/>
//   <dropdown id="mode"><option value="window">ウィンドウ</option><option value="full">全画面</option></dropdown>
//   <radio-group id="quality"><option>低い</option><option>高い</option></radio-group>
//   <tabs id="pages"><page label="画面">…</page><page label="音">…</page></tabs>
//
//   - value は最初の値(エディタのプレビューにも出る)。option・page の value は選んだときの値で、省くと並びの番号("0" から)
//   - class・style などはウィジェットの一番外の要素(.ne-slider など)に付く。option・page にも書ける(dropdown の option には効かない)
//   - text-field の枠の見た目は組み込みに無いので、クラスか style に書く(ほかは組み込みの見た目がある)
//   - option は dropdown・radio-group の中、page は tabs の中だけ(ほかの所では、知らない名前のタグ)
//
//   <stylesheet src="inventory.nss"/>                  使うスタイルシート(一番外にだけ。この .nui からの相対パス。markup::stylesheets()。
//                                                       読んで document に足すのは呼ぶ側。エディタのプレビューも同じものを当てる)
//   <template name="card">                             テンプレート(一番外にだけ書ける。instantiate_template で何個でも作る)
//     <image id="icon"/><text id="name" class="card-name"/>
//   </template>
//
// 属性は id、class、style、lang、tooltip、image・src(image だけ)、name(template と icon だけ)、src(stylesheet も)と、
// 上のウィジェットの属性。値は "…"、'…'、または空白までの文字。
// 書き間違いは「ファイル名:行: 理由」をログに出し、その要素(属性ならその属性)だけを飛ばす。
// id は作った単位(instantiate / instantiate_template の1回)の中で引く(同じ単位で同じ id を2回書くと書き間違い)。

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::ui
{
    class markup_widgets;

    enum class markup_kind : u8
    {
        box,     // ふつうの要素(知らない名前のタグも)
        text,    // 文字の要素
        rich,    // リッチテキストの要素
        image,   // 画像の要素
        slot,    // アプリがウィジェットを置くコンテナ(要素は box と同じ)
        icon,    // 線のアイコン(document::create_icon)
        widget,  // 入力のウィジェット(markup_element::widget)
        option,  // dropdown・radio-group の選択肢
        page,    // tabs のページ
    };

    enum class widget_type : u8
    {
        checkbox,
        slider,
        number_field,
        text_field,
        progress_bar,
        dropdown,
        radio_group,
        tabs,
    };

    // ウィジェットの設定(書いていない項目は、それぞれの options の既定のまま)
    struct markup_widget
    {
        widget_type type = widget_type::checkbox;
        std::optional<double> min;
        std::optional<double> max;
        std::optional<double> step;
        std::optional<double> key_step;
        std::optional<int> decimals;
        bool integer = false;
        bool multiline = false;
        u32 max_length = 0;
        std::string placeholder;
    };

    // タグの中に書けるもの(同じ名前でも、親で変わる: option は dropdown・radio-group の中でだけ文字)
    enum class markup_content : u8
    {
        elements,
        text,    // 閉じタグまでが文字
        parts,   // 決まったタグだけ(dropdown の option など)
        none,
    };
    // parent_tag の中に書いた tag の、中に書けるもの(一番外なら parent_tag は空)
    markup_content markup_content_of( std::string_view tag, std::string_view parent_tag ) noexcept;

    struct markup_element
    {
        markup_kind kind = markup_kind::box;
        std::string tag;       // 書いたタグの名前
        std::string id;
        std::string classes;   // 空白で区切ったクラス(知らない名前のタグなら、その名前が先頭)
        style_patch style;     // style 属性(document::set_inline_style で付ける)
        std::string text;      // text / rich / checkbox / option のときの中身(空白と改行の続きは 1 つの空白にしたもの)
        std::string raw_text;  // text / rich のときの、書いたままの中身(white-space が空白や改行を残すときに使う)
        std::string image;     // image の名前(document::set_inline_image で登録した名前)
        std::string source;    // image の src(assets/ からのパス。読み込んだ側が同じ名前で set_inline_image する)
        const std::string& image_name() const noexcept { return source.empty() ? image : source; }
        std::string icon;      // アイコンの名前(icon 属性)
        std::string language;  // 言語(lang 属性。BCP 47)
        std::string tooltip;   // ツールチップの文字(tooltip 属性)
        markup_widget widget;  // kind が widget のときの設定
        std::string label;     // number-field・page の見出し(label 属性)
        std::optional<std::string> value;   // ウィジェットの最初の値、option・page の値(value 属性)
        u32 line = 0;          // ファイルの中の行
        std::vector<u32> children;   // 子の要素(markup::elements() の番号)
    };

    // 作った要素(instantiate の1回分)。要素は document が持ち、ここは id から引く表だけを持つ
    class markup_instance
    {
    public:
        node find( std::string_view id ) const noexcept;   // id の要素(無ければ無効なハンドル)
        // 要素の番号(markup::elements())から作った要素、作った要素から番号(エディタの要素の木とプレビューを結ぶ)。
        // dropdown の選択肢の番号からは、dropdown の要素を返す
        node node_of( u32 element ) const noexcept;
        std::optional<u32> element_of( node n ) const noexcept;
        std::span<const node> roots() const noexcept { return m_roots; }
        node root() const noexcept { return m_roots.empty() ? node{} : m_roots.front(); }
        bool empty() const noexcept { return m_roots.empty(); }
        // 作った要素(一番外の要素とその子孫)を消す
        void destroy( document& doc );

    private:
        friend class markup;
        std::vector<node> m_roots;
        std::vector<std::pair<std::string, node>> m_ids;
        std::vector<std::pair<u32, node>> m_elements;   // 要素の番号と作った要素(作った順)
    };

    class markup
    {
    public:
        // 一番外の要素(テンプレートを除く)を parent の子として作る。ウィジェットは widgets に作る(無ければログに出し、空の要素にする)
        markup_instance instantiate( document& doc, node parent, markup_widgets* widgets = nullptr ) const;
        // テンプレートの中身を parent の子として作る(無い名前ならログに出して空)
        markup_instance instantiate_template( std::string_view name, document& doc, node parent, markup_widgets* widgets = nullptr ) const;
        bool has_template( std::string_view name ) const noexcept;

        std::span<const markup_element> elements() const noexcept { return m_elements; }
        std::span<const u32> roots() const noexcept { return m_roots; }
        std::span<const std::string> stylesheets() const noexcept { return m_stylesheets; }   // <stylesheet src> に書いたスタイルシートの並び
        bool empty() const noexcept { return m_roots.empty() && m_templates.empty(); }

    private:
        friend struct markup_parser;
        struct template_entry
        {
            std::string name;
            std::vector<u32> roots;
        };

        // made: もう作ってある要素(ウィジェットが作った選択肢・ページ)。属性と子だけを足す
        node create( u32 index, document& doc, node parent, markup_widgets* widgets, markup_instance& out, node made = {} ) const;
        node create_node( const markup_element& e, document& doc, node parent ) const;
        markup_instance create_all( std::span<const u32> root_list, document& doc, node parent, markup_widgets* widgets ) const;

        std::vector<markup_element> m_elements;
        std::vector<u32> m_roots;
        std::vector<template_entry> m_templates;
        std::vector<std::string> m_stylesheets;
    };

    // <stylesheet src> の書いてある所(元の文字の中の位置と長さ。引用符の中。エディタが書き換える)
    struct markup_stylesheet_link
    {
        std::string src;           // src に書いた値(&amp; などを戻したもの)
        std::size_t offset = 0;
        std::size_t length = 0;
    };

    struct markup_parse_result
    {
        ui::markup markup;
        std::vector<markup_stylesheet_link> stylesheet_links;   // スタイルシートの参照(markup.stylesheets() と同じ並び)
        u32 elements = 0;
        u32 errors = 0;
        std::vector<std::string> messages;   // 書き間違いのメッセージ(ログに出したものと同じ)
    };
    // 書き間違いをログにも出すか(messages にはいつも入れる。エディタがプロジェクトを調べるだけのときは出さない)
    enum class markup_log : u8
    {
        warnings,
        quiet,
    };
    markup_parse_result parse_markup( std::string_view text, std::string_view file_name = "<markup>", markup_log log = markup_log::warnings );

    // <stylesheet src> が指すファイルの名前: .nui の名前(アセットの元のファイルの名前など。区切りは '/')からの相対を解いたもの。
    // "ui/main.nui" と "main.nss" なら "ui/main.nss"、"../style/a.nss" なら "style/a.nss"
    std::string resolve_stylesheet( std::string_view markup_name, std::string_view src );
}
