#pragma once

// 文字列を並べる(シェーピング、フォールバック、折り返し)と、字の輪郭の GPU 用のデータ。
//
// - ui::text_system::layout() が UTF-8 の文字列を字の並び(ui::text_layout)にする。字の選び方と位置は HarfBuzz が求め、
//   使うフォントは文字ごとに、渡した順で最初にその字を持つものにする(フォールバック)。
// - 字の形は「輪郭の GPU 用のデータ」(HarfBuzz の harfbuzz-gpu。Slug の方法)で描く。初めて使う字だけを layout() の中で作り、
//   ui::glyph_atlas に足していく。焼いた画像は作らないので、どの大きさでも輪郭のまま鮮明に描け、初めて出る字も待たない。
// - text_layout を draw_list::add_text() に渡すと、字1つが図形1つ(ui_kind_glyph)になる。
//
// スレッド: text_system はゲームスレッドで使う(layout() は同時に呼ばない)。glyph_atlas の読み取り(ne.ui)は
// 描画スレッドから同時に行ってよい。
//
// 範囲ごとのスタイル(text_options::spans): 大きさ・太さを変え(並べ直す)、描くときのスタイル(色、下線など)の番号を付け、
// 文の中に物(画像など)の場所を空ける。行の高さは行ごとに、その行で一番大きいものに合わせる。
//
// 対象外: 右から左へ書く文字の並べ替え(双方向)、縦書き。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // 字の輪郭のデータを並べた領域(追記だけ)。GPU では ne.ui が同じ並びのバッファにコピーして読む。
    // 書き込み(text_system)は1つのスレッドから、読み取りはどのスレッドからでもよい(書いた範囲は変わらない)
    class glyph_atlas final : non_copyable
    {
    public:
        static constexpr u32 texel_size = 8;   // 字のデータの単位のバイト数(16bit 整数 × 4)

        glyph_atlas();
        ~glyph_atlas();

        // 書き込み済みの大きさ(バイト)。これより前は読んでよい
        u64 size() const noexcept { return m_size.load( std::memory_order_acquire ); }
        // [offset, offset + out.size()) をコピーする(size() より前だけ)
        void copy( u64 offset, std::span<std::byte> out ) const noexcept;
        // 別の glyph_atlas と区別する番号(ne.ui が GPU のコピーを作り直すかを決める)
        u64 instance_id() const noexcept { return m_instance_id; }

        // 書き込み(text_system だけが使う)。追記した位置を、データの単位(texel)の番号で返す。上限を超えたら full
        static constexpr u32 full = 0xFFFFFFFFu;
        u32 append( std::span<const std::byte> data );

    private:
        static constexpr std::size_t page_size = 1 << 20;   // 1 MiB(追記しても前のデータの場所が変わらないよう、ページに分ける)
        static constexpr std::size_t max_pages = 1024;

        std::array<std::unique_ptr<std::byte[]>, max_pages> m_pages;
        std::atomic<u64> m_size = 0;
        u64 m_instance_id = 0;
    };

    enum class text_align : u8
    {
        start,    // 左揃え(右から左の文では右)
        center,
        end,      // 右揃え(右から左の文では左)
    };

    // 範囲ごとのスタイル(text_options::spans)。範囲は元の文字列のバイトの位置。重なれば後のものを使う(重ねない使い方を想定する)
    struct text_span
    {
        u32 first = 0;
        u32 end = 0;
        float scale = 1.0f;    // 字の大きさに掛ける(text_options::size × scale)
        float weight = 0.0f;   // 太さ(text_options::weight と同じ)。0 なら text_options::weight
        std::optional<bool> italic;            // 斜体(無ければ text_options::italic)
        std::optional<float> letter_spacing;   // 字の間に足す幅(ピクセル。無ければ text_options::letter_spacing)
        u32 style = 0;         // 描くときのスタイルの番号(draw_list::add_text の styles。0 は全体のスタイル)。並べ方には効かない
        // 空でなければ、範囲の文字はこのフォントの並びから字を探す(別の系統。layout() の間だけ読む)。
        // 行の高さとベースラインは layout() に渡したフォントのまま
        std::span<const font* const> fonts;
        // 0 でなければ、範囲の文字を描かず、この大きさ(ピクセル)の場所を空ける(文の中の画像など。text_layout::objects())。
        // 縦は字の真ん中に合わせ、両側で折り返せる
        glm::vec2 object = glm::vec2( 0.0f );
    };

    struct text_options
    {
        float size = 16.0f;           // 文字の大きさ(ピクセル。1 em の大きさ)
        float line_height = 1.3f;     // 行の高さ(size に掛ける倍率)
        float max_width = 0.0f;       // 折り返す幅(ピクセル)。0 なら折り返さない(改行だけで行を変える)
        text_align align = text_align::start;   // max_width の中での揃え
        bool wrap = true;             // false なら max_width を揃え(と ellipsis)にだけ使い、折り返さない
        bool ellipsis = false;        // wrap が false のとき、max_width に入りきらない行の終わりを「…」にする(字の塊の切れ目で省く)
        float weight = 0.0f;          // 太さ(wght。100〜900)。0 ならフォントの太さ(font_weight_range::base)。
                                      // 可変フォントは軸の範囲に収め、軸の無いフォントは太くするときだけ合成の太字にする。
                                      // 太さ(整数に丸めた値)ごとに字のデータを作るので、少しずつ動かす使い方は避ける
        bool italic = false;          // 斜体。フォントに斜体の軸(ital・slnt)があればそれを使い、無ければ輪郭を 14 度傾ける(字の送りは変わらない)
        float letter_spacing = 0.0f;  // 字の塊の間に足す幅(ピクセル。負なら詰める)。行の終わりには足さない。0 でなければ合字(fi など)を使わない
        u32 max_lines = 0;            // 0 でなければこの行数まで並べ、続きがあれば最後の行の終わりを「…」にする
        bool distance_field = false;  // 字ごとに輪郭からの距離の表を作る(縁取り・光彩を描くとき。初めての字だけ作る)
        std::span<const text_span> spans;   // 範囲ごとのスタイル(layout() の間だけ読む)
    };

    // 並べた字1つ
    struct text_glyph
    {
        rect bounds;           // 字の輪郭を囲む四角(ピクセル。text_layout の左上が原点)
        glm::vec4 em;          // bounds の左上と右下に当たる、フォントの単位の座標(x0, y_top, x1, y_bottom。y は上が正)
        u32 data = 0;          // 輪郭のデータの位置(glyph_atlas の texel の番号)
        u32 cluster = 0;       // 元の文字列の中の位置(バイト)
        u32 font = 0;          // 使ったフォントの番号: layout() に渡した並びの番号。範囲のフォント(text_span::fonts)はその後ろに続く
        u32 style = 0;         // 描くときのスタイルの番号(text_span::style)
        // 輪郭からの距離の表(text_options::distance_field のときだけ。縁取り・光彩に使う)
        rect field_bounds;                      // 表の範囲(ピクセル。bounds より distance_field_spread だけ広い)
        u32 field = shader::invalid_index;      // 表の位置(glyph_atlas の texel の番号。1 点 1 バイト、行の順)
        u32 field_size = 0;                     // 距離の表の大きさ(幅 | 高さ << 16。点の数)
    };

    // 輪郭からの距離の表の作り方(縁取り・光彩)。1em あたりの点の数と、外へ持つ距離(点の数)。
    // 縁取りの太さ + 光彩の半径は、字の大きさ × distance_field_spread / distance_field_resolution まで(0.25em)
    inline constexpr u32 distance_field_resolution = 48;
    inline constexpr u32 distance_field_spread = shader::ui_distance_field_spread;

    struct text_line
    {
        u32 first_glyph = 0;
        u32 glyph_count = 0;
        float baseline = 0.0f;   // ベースラインの y(ピクセル)
        float top = 0.0f;        // 行の上端の y(ピクセル。キャレットと選択の範囲に使う)
        float height = 0.0f;
        float width = 0.0f;      // 行の幅(行末の空白を除く。ピクセル)
        u32 first_byte = 0;      // 元の文字列の範囲(折り返した行の end_byte は次の行の first_byte。'\n' は含まない)
        u32 end_byte = 0;
        u32 first_stop = 0;      // キャレットを置ける位置(text_layout::stops())
        u32 stop_count = 0;
    };

    // 文の中の物(text_span::object)。場所を空けるだけで、描くのは呼ぶ側
    struct text_object
    {
        rect bounds;        // 埋め込んだ物の四角(ピクセル。text_layout の左上が原点)
        u32 span = 0;       // 範囲の番号(text_options::spans の番号)
        u32 cluster = 0;    // 元の文字列の中の位置(バイト。範囲の初め)
    };

    // 行の中の、スタイルの番号と大きさが同じ字の続き(下線・取り消し線を描くのに使う。物は含まない)
    struct text_run
    {
        float x0 = 0.0f;     // 左端(ピクセル。字の送りの位置。行末の空白は含まない)
        float x1 = 0.0f;
        u32 style = 0;
        float underline = 0.0f;          // 下線の中心の y(ピクセル。先頭のフォントの値)
        float underline_thickness = 0.0f;
        float strikeout = 0.0f;          // 取り消し線の中心の y(ピクセル)
        float strikeout_thickness = 0.0f;
    };

    // キャレットを置ける位置(字の塊の境目。行の終わりも含む)
    struct text_caret_stop
    {
        u32 byte = 0;     // 元の文字列の中の位置(バイト)
        float x = 0.0f;   // その位置の x(ピクセル。字の送りの位置)
    };

    // 並べた結果。draw_list::add_text() で描く。glyph_atlas を指すので、それより先に破棄する
    class text_layout
    {
    public:
        std::span<const text_glyph> glyphs() const noexcept { return m_glyphs; }
        std::span<const text_line> lines() const noexcept { return m_lines; }
        std::span<const text_caret_stop> stops() const noexcept { return m_stops; }
        std::span<const text_object> objects() const noexcept { return m_objects; }
        std::span<const text_run> runs() const noexcept { return m_runs; }

        // 文字列の位置を含む行(折り返しの境目は次の行。行が無ければ 0)
        u32 line_of( u32 byte ) const noexcept;
        // 文字列の位置のキャレットの x(その行の、byte 以前で一番近い境目)
        float caret_x( u32 byte, u32 line ) const noexcept;
        // 点(text_layout の左上が原点)に一番近い境目の文字列の位置
        u32 position_at( glm::vec2 point ) const noexcept;
        // 行の中で x に一番近い境目
        u32 position_in_line( u32 line, float x ) const noexcept;
        glm::vec2 size() const noexcept { return m_size; }   // 大きさ(幅は一番長い行、高さは行の高さ × 行数)
        // 折り返せる所の間の一番長い幅(CSS の min-content。この幅で折り返すと、語を途中で切らない)
        float min_content_width() const noexcept { return m_min_content; }
        const glyph_atlas* atlas() const noexcept { return m_atlas; }
        void clear() noexcept;

    private:
        friend class text_system;
        std::vector<text_glyph> m_glyphs;
        std::vector<text_line> m_lines;
        std::vector<text_caret_stop> m_stops;
        std::vector<text_object> m_objects;
        std::vector<text_run> m_runs;
        glm::vec2 m_size = glm::vec2( 0.0f );
        float m_min_content = 0.0f;
        const glyph_atlas* m_atlas = nullptr;
    };

    // シェーピングの結果(text_system::layout() の途中の段: 文字の分類・フォールバック・HarfBuzz の字の並び。折り返す前)。
    // layout() に渡すと、文字列・フォント・大きさ・太さ・範囲のスタイルが前と同じならシェーピングを使い回し、折り返しと字の配置だけを
    // やり直す(幅だけが変わったとき)。条件は自分で覚えて比べるので、何を渡しても古い結果は使わない。
    // ui::document の文字の要素が 1 つずつ持つ
    class shaped_text final
    {
    public:
        shaped_text();
        ~shaped_text();
        shaped_text( shaped_text&& other ) noexcept;
        shaped_text& operator=( shaped_text&& other ) noexcept;

        void clear() noexcept;   // 次の layout() でシェーピングし直す(同じフォントの中身が替わったときなど)

    private:
        friend class text_system;
        struct data;
        std::unique_ptr<data> m_data;
    };

    struct text_statistics
    {
        u32 cached_glyphs = 0;    // 輪郭のデータを作った字の数
        u64 atlas_bytes = 0;      // glyph_atlas の大きさ(バイト)
        u32 distance_fields = 0;  // 距離の表を作った字の数
        u64 distance_field_bytes = 0;
        u64 shapings = 0;         // シェーピングした回数(shaped_text を使い回した layout() は数えない)
    };

    class text_system final : non_copyable
    {
    public:
        text_system();
        ~text_system();

        // 文字列を並べて out に書く(out の領域は使い回す)。fonts は先頭から順に字を探す(フォールバック)。
        // 字の無い文字は先頭のフォントの「字なし」の字で描く。'\n' で改行する
        void layout( text_layout& out, std::string_view utf8, std::span<const font* const> fonts, const text_options& options );
        text_layout layout( std::string_view utf8, std::span<const font* const> fonts, const text_options& options );
        // shaping の条件が同じならシェーピングを使い回す(shaped_text)。結果は上の layout() と同じ
        void layout( text_layout& out, shaped_text& shaping, std::string_view utf8, std::span<const font* const> fonts, const text_options& options );

        // 読み終わったアセットだけを使う(読み込み中のフォントは飛ばす)
        void layout( text_layout& out, std::string_view utf8, std::span<const font_asset> fonts, const text_options& options );

        const glyph_atlas& atlas() const noexcept { return m_atlas; }
        text_statistics statistics() const noexcept;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
        glyph_atlas m_atlas;
    };

    // 輪郭(線分。フォントの単位、y は上が正)からの符号付き距離の表を作る(内側が負。テスト・ツール用。text_system が使う)。
    // origin は表の左上、step は 1 点の大きさ。1 点 1 バイト: 128 が輪郭、0 / 255 が内側 / 外側へ distance_field_spread 点
    std::vector<u8> build_distance_field( std::span<const glm::vec4> segments, glm::vec2 origin, float step, u32 width, u32 height );

    // 文字のスタイル(draw_list::add_text)
    struct text_style
    {
        color fill = color::white();
        color shadow = color::transparent();   // 影の色(ずらして重ねる。透明なら描かない)
        glm::vec2 shadow_offset = glm::vec2( 0.0f, 1.0f );
        // 縁取りと光彩(text_options::distance_field で並べたときだけ描く。太さ・半径はピクセル。
        // 合わせて字の大きさの 0.25 倍まで。字の本体の下に、縁取り、その外に光彩)
        color outline = color::transparent();
        float outline_width = 0.0f;
        color glow = color::transparent();
        float glow_radius = 0.0f;
        // 下線と取り消し線(字の塗りの色。decoration が透明でなければその色)
        bool underline = false;
        bool strikeout = false;
        color decoration = color::transparent();

        bool has_effects() const noexcept { return ( outline.visible() && outline_width > 0.0f ) || ( glow.visible() && glow_radius > 0.0f ); }
        friend bool operator==( const text_style&, const text_style& ) = default;
    };
}
