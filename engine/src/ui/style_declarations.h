#pragma once

// 宣言(項目: 値)を読む表の部品(style_*_declarations.cpp と style_declarations.cpp だけが読む)。
// 項目は話題ごとのファイルに分け、それぞれが「値を読んで patch に書く」関数の表を 1 つ持つ。
// 項目を増やすときは、その話題のファイルに関数と表の行を足す

#include "ui/style_parsing.h"

#include <array>
#include <span>

namespace ne::ui::detail
{
    // 読めたが一部が使えない・読めなかった理由の知らせ(項目の名前は apply_declaration が前に付ける)
    using style_notes = std::vector<std::string>;

    // 項目の値を読んで patch に書く関数。読めなければ false を返し、patch は変えない。
    // 読めたが一部を使わない・読めなかった理由は notes に足す
    using apply_fn = bool ( * )( style_patch&, std::string_view, style_notes& );

    struct property_parser
    {
        std::string_view name;
        apply_fn apply;
        std::string_view initial;   // 既定の値(読める値。initial / unset で戻す項目を、これを読んで求める)
        style_value_kind kind = style_value_kind::other;   // エディタの入力の助け(style_properties())
        std::span<const std::string_view> keywords;         // kind が keyword のとき
    };

    // --- 話題ごとの表 ---
    std::span<const property_parser> layout_parsers() noexcept;
    std::span<const property_parser> background_parsers() noexcept;
    std::span<const property_parser> box_parsers() noexcept;
    std::span<const property_parser> text_parsers() noexcept;
    std::span<const property_parser> motion_parsers() noexcept;
    const property_parser* find_parser( std::string_view name ) noexcept;   // どの表にも無ければ nullptr
    style_patch initial_patch( const property_parser& parser );                // 既定の値を書いたもの
    style_property_set written_properties( const property_parser& parser );    // 宣言が書く項目(省略形ならその全部)

    // --- 知らせ(style_diagnosis.cpp。unsupported() は style_parsing.h) ---
    bool css_property( std::string_view name ) noexcept;       // CSS の(nss に無い)項目か
    std::string unknown_property( std::string_view name );     // 知らない項目の知らせ(CSS の項目なら対応していないと分けて書く)
    // 読めなかった値の、CSS では書けるが nss では対応していない理由(無ければ書き間違い)
    std::optional<std::string> diagnose_value( std::string_view name, std::string_view value );

    // --- いくつかの話題で使う値(style_declarations.cpp) ---
    std::optional<float> position_keyword( std::string_view s, bool vertical ) noexcept;   // 位置の言葉(縦なら top / center / bottom)を割合(0〜1)に
    // 画像の位置: 1〜2 個(横 縦。長さ・割合・言葉)。1 個なら、もう一方は真ん中。言葉だけなら縦を先に書いてもよい(CSS と同じ)
    std::optional<offset_2d> parse_position( std::vector<std::string_view> parts, style_notes& notes );

    // --- 表に並べる関数を作るテンプレート ---

    // 読む関数 parse の結果を setter で書く
    template <auto parse, auto setter>
    bool assign( style_patch& patch, std::string_view value, style_notes& )
    {
        if( const auto v = parse( value ) )
        {
            ( patch.*setter )( *v );
            return true;
        }
        return false;
    }

    // キーワードの表 table で読んで setter で書く
    template <const auto& table, auto setter>
    bool assign_keyword( style_patch& patch, std::string_view value, style_notes& )
    {
        if( const auto v = parse_keyword( value, table ) )
        {
            ( patch.*setter )( *v );
            return true;
        }
        return false;
    }

    // 画像の位置を setter で書く
    template <auto setter>
    bool apply_position( style_patch& patch, std::string_view value, style_notes& notes )
    {
        const auto position = parse_position( split( value, ' ' ), notes );
        if( !position )
        {
            return false;
        }
        ( patch.*setter )( *position );
        return true;
    }

    // 書いた並びの名前(エディタの選択肢。同じ意味の別名も入る)
    template <const auto& Keywords>
    constexpr auto make_keyword_names() noexcept
    {
        std::array<std::string_view, std::size( Keywords )> names{};
        for( std::size_t i = 0; i < names.size(); ++i )
        {
            names[ i ] = Keywords[ i ].name;
        }
        return names;
    }

    template <const auto& Keywords>
    inline constexpr auto keyword_names = make_keyword_names<Keywords>();

    inline constexpr std::string_view bool_names[] = { "true", "false" };
}
