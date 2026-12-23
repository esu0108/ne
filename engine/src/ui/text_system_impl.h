#pragma once

// ui::text_system の中身(src/ui だけが読む)。
// 字の形(グリフのキャッシュ、GPU の輪郭、距離の表)と作成は text_system.cpp、文字列を並べる段は text_layout.cpp。

#include "ne/ui/text.h"

#include "ui/harfbuzz.h"

#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::ui
{
    namespace detail
    {
        struct codepoint
        {
            char32_t value = 0;
            u32 byte = 0;     // 元の文字列のバイトの位置
            u32 length = 0;   // バイト数
        };

        struct glyph_key
        {
            guid font;
            u32 glyph = 0;
            u16 variant = 0;   // font_variant_key()(0 ならフォントのまま)
            friend bool operator==( const glyph_key&, const glyph_key& ) = default;
        };

        struct glyph_key_hash
        {
            std::size_t operator()( const glyph_key& k ) const noexcept
            {
                return std::hash<guid>{}( k.font ) ^ ( ( static_cast<std::size_t>( k.glyph ) | ( static_cast<std::size_t>( k.variant ) << 32 ) ) * 0x9E3779B97F4A7C15ull );
            }
        };

        struct cached_glyph
        {
            u32 data = 0;
            hb_glyph_extents_t extents{};
            bool empty = true;   // 輪郭が無い(空白など)
            // 輪郭からの距離の表(初めて distance_field で使ったときに作る)
            bool field_built = false;
            u32 field = shader::invalid_index;
            u32 field_width = 0;
            u32 field_height = 0;
            glm::vec4 field_em = glm::vec4( 0.0f );   // 表の範囲(フォントの単位。x0, y_top, x1, y_bottom)
        };

        // 並べた字1つ(折り返す前)。文の中の物(text_span::object)も1つの字として並べる
        struct shaped_glyph
        {
            u32 font = 0;           // fonts の番号
            u32 glyph = 0;
            u32 cluster = 0;        // バイトの位置
            float advance = 0.0f;   // ピクセル
            glm::vec2 offset = glm::vec2( 0.0f );
            float size = 0.0f;      // 字の大きさ(ピクセル / em)
            u16 variant = 0;        // font_variant_key()
            float spacing = 0.0f;   // advance のうち、字の間に足した分(letter_spacing。行の終わりでは数えない)
            hb_font_t* hb = nullptr;
            u32 style = 0;          // text_span::style
            u32 object = no_object; // 物なら text_options::spans の番号
            bool break_before = false;
            bool space = false;

            static constexpr u32 no_object = std::numeric_limits<u32>::max();
            bool is_object() const noexcept { return object != no_object; }
        };
    }

    // シェーピングの結果と、それを使い回す条件(文字列・フォント・大きさ・太さ・斜体・字の間・範囲のスタイル。折り返しの幅と揃えは含まない)
    struct shaped_text::data
    {
        // 条件
        bool valid = false;
        std::string text;
        struct used_font
        {
            const font* f = nullptr;
            guid id;   // 同じ場所に別のフォントが作られたときに使い回さない
        };
        std::vector<used_font> fonts;   // layout_context::fonts(渡した並びと範囲のフォント)
        u32 base_font_count = 0;
        float size = 0.0f;
        float weight = 0.0f;
        bool italic = false;
        float letter_spacing = 0.0f;
        std::vector<text_span> spans;     // fonts は下の span_fonts を指す
        std::vector<const font*> span_fonts;

        // 結果(段落ごとに続けて並べる)
        struct paragraph
        {
            u32 first_glyph = 0;
            u32 end_glyph = 0;
            u32 first_byte = 0;
            u32 end_byte = 0;
        };
        std::vector<detail::shaped_glyph> glyphs;
        std::vector<paragraph> paragraphs;

        // 条件が同じか(text_system::impl::layout_context と layout() に渡した文字列)
        bool matches( std::string_view utf8, std::span<const font* const> all_fonts, u32 base_count, const text_options& options, float glyph_size ) const noexcept;
        void assign( std::string_view utf8, std::span<const font* const> all_fonts, u32 base_count, const text_options& options, float glyph_size );
    };

    struct text_system::impl
    {
        harfbuzz::unique_buffer buffer{ hb_buffer_create() };
        harfbuzz::unique_gpu_draw encoder{ hb_gpu_draw_create_or_fail() };
        std::unordered_map<detail::glyph_key, detail::cached_glyph, detail::glyph_key_hash> cache;

        // layout() の作業用(領域を使い回す)
        std::vector<detail::codepoint> codepoints;
        std::vector<u32> codepoint_font;
        std::vector<u32> codepoint_span;   // text_options::spans の番号 + 1(0 なら範囲の外)
        std::vector<bool> break_before;
        std::span<const detail::shaped_glyph> shaped;   // 並べている段落の字(shaped_text::data::glyphs の一部)
        std::vector<detail::shaped_glyph> truncated;    // 終わりを「…」にした行の字
        shaped_text scratch;                             // shaped_text を渡さない layout() のもの(続けて同じ文字なら使い回す)
        std::vector<u32> byte_to_codepoint;
        // このフォントとこの太さ・斜体の HarfBuzz のフォント(layout() ごとに作り直す。数は少ないので順に探す)
        struct font_variant
        {
            u32 font = 0;
            float weight = 0.0f;
            bool italic = false;
            u16 key = 0;
            hb_font_t* hb = nullptr;
        };
        std::vector<font_variant> font_variants;

        // layout() の段(text_layout.cpp)
        struct layout_context;
        struct line_sink;
        struct line_span;
        struct line_metrics;
        const font_variant& font_at( const layout_context& c, u32 font_index, float weight, bool italic );
        void classify( const layout_context& c );
        void shape( const layout_context& c, std::size_t first, std::size_t end, std::vector<detail::shaped_glyph>& out );
        void shape_all( const layout_context& c, shaped_text::data& out );   // 分類して段落('\n' まで)ごとに shape()
        float min_content() const noexcept;
        void break_lines( line_sink& sink, u32 first_byte, u32 end_byte, bool more );   // more: この後に段落が続く
        void truncate_line( line_sink& sink, const line_span& span );   // span を、終わりを「…」にして 1 行に置く
        void append_ellipsis( const layout_context& c, u32 cluster, std::vector<detail::shaped_glyph>& out );
        void emit_line( line_sink& sink, const line_span& span );
        line_metrics measure_line( const layout_context& c, const line_span& span ) const noexcept;
        void add_caret_stops( text_layout& out, text_line& line, const line_span& span, float pen ) const;
        void place_line( line_sink& sink, const text_line& line, std::size_t first, std::size_t last, float pen );
        void place_glyph( line_sink& sink, const detail::shaped_glyph& g, float pen, float baseline );

        // 字の形(text_system.cpp)
        detail::cached_glyph& glyph( glyph_atlas& atlas, const font& f, u16 variant, hb_font_t* hb, u32 glyph_id );   // 無ければ GPU の輪郭を作る
        void distance_field( glyph_atlas& atlas, const font& f, hb_font_t* hb, u32 glyph_id, detail::cached_glyph& g );   // 無ければ作る。輪郭が無い字は作らない
        std::vector<const font*> all_fonts;   // layout_context::fonts(作業用)
        u32 field_count = 0;
        u64 field_bytes = 0;
        u64 shapings = 0;
    };

    // layout() の1回分の条件。行の高さ・ベースライン・下線の位置は、先頭のフォントの値を字の大きさに合わせて使う
    struct text_system::impl::layout_context
    {
        std::string_view utf8;
        std::span<const font* const> fonts;   // layout() に渡したものと、その後ろに範囲のフォント(text_span::fonts。重ならない)
        u32 base_font_count = 0;              // そのうち layout() に渡したものの数
        const text_options& options;
        float size = 0.0f;               // 文字の大きさ(ピクセル / em)
        float line_height = 0.0f;        // 行の高さ(大きさに掛ける)
        float wrap_width = 0.0f;         // 折り返す幅(折り返さなければ無限大)
        font_metrics primary;            // 先頭のフォント
        float primary_em = 1.0f;         // 先頭のフォントの units_per_em

        float scale_of( u32 index, float glyph_size ) const noexcept
        {
            return glyph_size / static_cast<float>( fonts[ index ]->metrics().units_per_em );
        }
        u32 end_byte() const noexcept { return static_cast<u32>( utf8.size() ); }
        const text_span* span_of( u32 span_plus_one ) const noexcept
        {
            return span_plus_one == 0 ? nullptr : &options.spans[ span_plus_one - 1 ];
        }
        float size_of( const text_span* s ) const noexcept { return s ? size * std::max( s->scale, 0.0f ) : size; }
        float weight_of( const text_span* s ) const noexcept { return s && s->weight > 0.0f ? s->weight : options.weight; }
        bool italic_of( const text_span* s ) const noexcept { return s && s->italic ? *s->italic : options.italic; }
        float spacing_of( const text_span* s ) const noexcept { return s && s->letter_spacing ? *s->letter_spacing : options.letter_spacing; }

        // 大きさ glyph_size の字の行の箱(ベースラインからの上端と下端。y は下が正)。行の高さとの差は上下に等しく分ける
        glm::vec2 line_box( float glyph_size ) const noexcept
        {
            const float scale = glyph_size / primary_em;
            const float ascent = primary.ascender * scale;
            const float descent = -primary.descender * scale;
            const float leading = ( glyph_size * line_height - ( ascent + descent ) ) * 0.5f;
            return glm::vec2( -ascent - leading, descent + leading );
        }
        // 物の縦の真ん中(ベースラインからの y。字の上端と下端の真ん中)
        float object_center( float glyph_size ) const noexcept
        {
            return -( primary.ascender + primary.descender ) * 0.5f * glyph_size / primary_em;
        }
    };

    // 行を置く先と、並べた行を積む位置
    struct text_system::impl::line_sink
    {
        text_layout& out;
        glyph_atlas& atlas;
        const layout_context& c;
        float top = 0.0f;
        float widest = 0.0f;
    };

    // 1 行: shaped の [first, last) と、それが表す utf8 の [first_byte, end_byte)
    struct text_system::impl::line_span
    {
        std::size_t first = 0;
        std::size_t last = 0;
        u32 first_byte = 0;
        u32 end_byte = 0;
    };

    // 行の幅(行末の空白を除く)と、行の箱(ベースラインからの上端と下端)
    struct text_system::impl::line_metrics
    {
        std::size_t visible_end = 0;   // 行末の空白の手前
        float width = 0.0f;
        glm::vec2 box = glm::vec2( 0.0f );
    };
}
