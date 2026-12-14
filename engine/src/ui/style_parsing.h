#pragma once

// スタイルの文字列を読むウィジェット(src/ui だけが読む)。
// 値(数・長さ・色など)を読む関数は style_values.cpp、項目ごとに値を patch に書くのは style_declarations.cpp、
// スタイルシート(規則・変数・キーフレーム)を読むのは style_sheet_parser.cpp。

#include "ne/ui/style_sheet.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui::detail
{
    // --- 値(style_values.cpp)。どれも前後の空白は無視する。言葉・単位・関数の名前は大文字小文字を区別しない(CSS と同じ) ---
    std::string_view trim( std::string_view s ) noexcept;
    bool iequals( std::string_view a, std::string_view b ) noexcept;            // ASCII の大文字小文字を区別せずに比べる
    bool iends_with( std::string_view s, std::string_view suffix ) noexcept;
    bool istarts_with( std::string_view s, std::string_view prefix ) noexcept;
    std::string to_lower( std::string_view s );
    std::vector<std::string_view> split( std::string_view s, char separator );   // 括弧の外のカンマ・空白で分ける
    std::optional<float> parse_number( std::string_view s ) noexcept;
    std::optional<float> parse_pixels( std::string_view s ) noexcept;   // 数と単位(px は省略可。em・rem は current_font_lengths() の倍)
    std::optional<length> parse_length( std::string_view s ) noexcept;
    std::optional<float> parse_seconds( std::string_view s ) noexcept;
    std::optional<std::vector<std::string_view>> function_arguments( std::string_view s, std::string_view name );   // 関数の形 name( a, b, ... ) の引数
    std::optional<color> parse_color( std::string_view s ) noexcept;
    std::optional<easing> parse_easing( std::string_view s ) noexcept;
    std::optional<bool> parse_bool( std::string_view s ) noexcept;
    std::optional<float> parse_angle( std::string_view text );   // 12deg / 0.5turn / 1.2rad / 100grad。度で返す

    // --- 字の大きさに依る長さ(em・rem・font-size の %・line-height の長さ)の基準 ---
    // 規則を重ねるときに、style_patch が字の大きさに依る宣言を読み直す間だけ font_length_scope で置く(このスレッドだけ)。
    // 置いていなければ rem_pixels を基準に読み、読んだことを覚える(.nss を読むウィジェットが take_font_relative() で見て、宣言を残す)
    struct font_lengths
    {
        float em = rem_pixels;    // 1em(font-size の em・% なら親の字の大きさ、ほかは自分の字の大きさ)
        float rem = rem_pixels;   // 1rem(ルートの要素の字の大きさ)
    };
    class font_length_scope : non_copyable
    {
    public:
        explicit font_length_scope( const font_lengths& lengths ) noexcept;
        ~font_length_scope();

    private:
        const font_lengths* m_previous = nullptr;
        font_lengths m_lengths;
    };
    font_lengths current_font_lengths() noexcept;   // 置いていなければ既定(どちらも rem_pixels)。読んだマークを付ける
    bool take_font_relative() noexcept;   // 前に呼んでから、font_length_scope の外で字の大きさに依る値を読んだか(マークを消す)

    // CSS の 1〜4 個の値(上 右 下 左)。allow_auto なら auto も書ける(値は 0 で、マークを付ける)
    struct edges_value
    {
        edges values;
        edge_flags automatic;
    };
    std::optional<edges_value> parse_edges_with_auto( std::string_view s, bool allow_auto ) noexcept;
    std::optional<edges> parse_edges( std::string_view s ) noexcept;

    // トラックの並び。allow_repeat なら repeat( 数, … ) と repeat( auto-fill / auto-fit, … )(自動は1つだけ)も
    std::optional<grid_template> parse_grid_tracks( std::string_view value, bool allow_repeat );
    // grid-column / grid-row: 始まり [ / 終わり ](どちらも auto・線の番号・span n)
    std::optional<grid_placement> parse_grid_placement( std::string_view value );

    template <class Enum>
    struct keyword
    {
        std::string_view name;
        Enum value;
    };

    template <class Enum, std::size_t N>
    std::optional<Enum> parse_keyword( std::string_view s, const keyword<Enum> ( &table )[ N ] ) noexcept
    {
        s = trim( s );
        for( const keyword<Enum>& k : table )
        {
            if( iequals( k.name, s ) )
            {
                return k.value;
            }
        }
        return std::nullopt;
    }

    // --- 宣言(style_declarations.cpp) ---
    // 値の最後の !important を外す(あれば true。CSS と同じく ! と important の間の空白も可)
    bool strip_important( std::string_view& value ) noexcept;
    // 1 つの宣言(項目: 値)を patch に書く。読めれば true。知らせ(書き間違い・CSS では書けるが nss では対応していない物)を
    // messages に足す(読めても、一部が対応していなければ知らせる)
    bool apply_declaration( style_patch& patch, std::string_view name, std::string_view value, std::vector<std::string>& messages );
}
