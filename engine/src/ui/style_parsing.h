#pragma once

// スタイルの文字列を読む関数(src/ui だけが読む)。
// 値(数・長さ・色など)を読むのは style_values.cpp、宣言(項目: 値)を patch に書くのは style_declarations.cpp
// (項目ごとの読み方は style_layout / background / box / text / motion_declarations.cpp)、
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
    std::optional<float> parse_pixels( std::string_view s ) noexcept;   // 数と単位(px は省略可。em・rem・vw・vh・vmin・vmax は current_length_bases() の倍)
    std::optional<length> parse_length( std::string_view s ) noexcept;   // auto・長さ・割合
    std::optional<length> parse_size( std::string_view s ) noexcept;     // parse_length() と、fit-content・min-content・max-content
    std::optional<offset_length> parse_offset( std::string_view s ) noexcept;   // 長さか割合
    // 式 calc()・min()・max()・clamp() の値。数・長さ・割合を読む上の関数が、値がこの形なら使う。
    // 割合は 1 次式(割合 + ピクセル)を下限・上限に収めた形だけ(割合を含むものどうしの min・max は読めない)
    struct math_value
    {
        length value;
        bool number = false;   // 単位の無い数
    };
    bool is_math( std::string_view s ) noexcept;   // calc( … ) などの形
    std::optional<math_value> parse_math( std::string_view s ) noexcept;
    std::optional<float> parse_seconds( std::string_view s ) noexcept;
    std::optional<std::vector<std::string_view>> function_arguments( std::string_view s, std::string_view name );   // 関数の形 name( a, b, ... ) の引数
    std::string unquote( std::string_view s );                       // 前後の空白と、囲む引用符を外す
    std::optional<std::string> parse_url( std::string_view s );      // url( パス )・url( "パス" ) のパス(空なら読めない)
    std::optional<color> parse_color( std::string_view s ) noexcept;
    std::optional<easing> parse_easing( std::string_view s ) noexcept;
    std::optional<float> parse_fraction( std::string_view s ) noexcept;   // 0〜1 の数か割合
    std::optional<bool> parse_bool( std::string_view s ) noexcept;
    std::optional<float> parse_angle( std::string_view text );   // 12deg / 0.5turn / 1.2rad / 100grad。度で返す

    // --- 字の大きさに依る長さ(em・rem・font-size の %・line-height の長さ)と、画面の大きさに依る長さ(vw・vh など)の基準 ---
    // 規則を重ねるときに、style_patch がこれらの宣言を読み直す間だけ length_base_scope で置く(このスレッドだけ)。
    // 置いていなければ rem_pixels を基準に読み、読んだことを覚える(apply_declaration() が take_context_relative() で見て、宣言を残す)
    struct length_bases
    {
        float em = rem_pixels;    // 1em(font-size の em・% なら親の字の大きさ、ほかは自分の字の大きさ)
        float rem = rem_pixels;   // 1rem(ルートの要素の字の大きさ)
        glm::vec2 viewport = glm::vec2( 0.0f );   // 画面の大きさ(論理ピクセル)。1vw = 幅の 1/100
    };
    class length_base_scope : non_copyable
    {
    public:
        explicit length_base_scope( const length_bases& lengths ) noexcept;
        ~length_base_scope();

    private:
        const length_bases* m_previous = nullptr;
        length_bases m_lengths;
    };
    // 今の基準。置いていなければ既定。読んだマークを付ける(viewport は画面の大きさを読むとき)
    length_bases current_length_bases( bool viewport = false ) noexcept;
    struct context_use
    {
        bool any = false;
        bool viewport = false;
    };
    context_use take_context_relative() noexcept;   // 前に呼んでから、length_base_scope の外で基準に依る値を読んだか(マークを消す)

    // CSS の 1〜4 個の値(上 右 下 左)の、個数 count のときに各辺が使う番号
    struct edge_indices
    {
        std::size_t left = 0;
        std::size_t top = 0;
        std::size_t right = 0;
        std::size_t bottom = 0;
        static constexpr edge_indices of( std::size_t count ) noexcept
        {
            const std::size_t across = count >= 2 ? 1 : 0;
            return { .left = count == 4 ? 3 : across, .top = 0, .right = across, .bottom = count >= 3 ? 2u : 0u };
        }
    };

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

    // CSS では書けるが nss では対応していない物の知らせ(style_diagnosis.cpp)
    std::string unsupported( std::string_view what );

    // --- 宣言(style_declarations.cpp) ---
    // 値の最後の !important を外す(あれば true。CSS と同じく ! と important の間の空白も可)
    bool strip_important( std::string_view& value ) noexcept;
    // 1 つの宣言(項目: 値)を patch に書く。読めれば true。知らせ(書き間違い・CSS では書けるが nss では対応していない物)を
    // messages に足す(読めても、一部が対応していなければ知らせる)
    bool apply_declaration( style_patch& patch, std::string_view name, std::string_view value, std::vector<std::string>& messages );
}
