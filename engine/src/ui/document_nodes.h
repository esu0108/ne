#pragma once

// ui::document の要素の中身(src/ui だけが読む)

#include "ne/ui/document.h"
#include "ne/ui/rich_text.h"

#include "ui/animated_value.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <vector>
#include <string>

namespace ne::ui
{
    inline constexpr u32 no_node = ~0u;
    inline constexpr float undefined = std::numeric_limits<float>::quiet_NaN();
    inline constexpr float unbounded = std::numeric_limits<float>::infinity();

    inline bool defined( float v ) noexcept
    {
        return !std::isnan( v );
    }

    // 大きさを求めるときの条件(未定は NaN)。NaN どうしも同じとみなして比べる
    struct document::layout_input
    {
        glm::vec2 known = glm::vec2( undefined );   // 決まっている大きさ(枠の外側)
        glm::vec2 available = glm::vec2( unbounded );   // 使える大きさ(割合の基準にもする)

        friend bool operator==( const layout_input& a, const layout_input& b ) noexcept
        {
            return std::bit_cast<std::array<u32, 4>>( a ) == std::bit_cast<std::array<u32, 4>>( b );
        }
    };

    // 文字の要素: 並べた結果を幅ごとに2つまで覚える
    struct text_node
    {
        std::string text;       // 表示する文字(リッチテキストならタグを除いたもの)
        // .nui に書いたままの文字(document::set_markup_text)。white-space で空白と改行の扱いが変わったら text を作り直す。無ければ空
        std::string source;
        bool source_rich = false;
        white_space_collapse source_collapse = white_space_collapse::collapse;   // 今の text を作ったときの扱い
        text_content base;      // 直接指定した中身(計算済みのスタイルは node_data::text_format)

        // リッチテキスト(document::set_rich_text。空ならスタイルなし)
        std::vector<rich_text_span> rich;
        // 範囲ごとのスタイル(rich と同じ数。スタイルを計算するときに、要素のスタイル・span の class の規則・タグの順に重ねて求める)
        struct span_format
        {
            float size = 0.0f;                  // 字の大きさ(論理ピクセル)
            float weight = 0.0f;
            bool italic = false;
            float letter_spacing = 0.0f;         // 論理ピクセル
            std::optional<color> fill;          // 無ければ要素の字の色
            text_style style;                   // 影・縁取り・光彩・下線(fill は使わない)
            bool object = false;                // 文の中の画像
            u32 texture = shader::invalid_index;   // 登録の無い名前なら invalid_index(場所だけ空ける)
            glm::vec2 object_size = glm::vec2( 0.0f );   // 論理ピクセル
            std::string family;                  // フォントの系統(要素の系統と同じなら空)

            // 並べ方に効く値が同じか
            bool same_layout( const span_format& o ) const noexcept
            {
                return size == o.size && weight == o.weight && italic == o.italic && letter_spacing == o.letter_spacing && object == o.object && object_size == o.object_size &&
                       style.has_effects() == o.style.has_effects() && family == o.family;
            }
        };
        std::vector<span_format> formats;
        std::vector<text_span> spans;   // 並べるときに渡すもの(作業用)
        bool effects = false;           // 要素か範囲のどれかが縁取り・光彩を持つ(距離の表を作る)

        struct entry
        {
            float width = undefined;   // 並べた幅(unbounded は折り返しなし)
            float scale = 0.0f;        // そのときの倍率(字の大きさに掛ける。倍率が変わったら並べ直す)
            u64 version = 0;           // そのときの要素のバージョン
            text_layout layout;
        };
        std::array<entry, 2> entries;
        shaped_text shaping;   // シェーピングの結果(幅だけ変わったときに使い回す。フォントが変わったら document が消す)
        u32 final_entry = 0;   // 描くときに使うもの(もう 1 つは測るときに使う)

        // 消した要素のものを別の文字の要素に使い回す(確保した領域は残し、中身は作ったときと同じにする)
        void reset() noexcept
        {
            text.clear();
            source.clear();
            source_rich = false;
            source_collapse = white_space_collapse::collapse;
            base = {};
            rich.clear();
            formats.clear();
            spans.clear();
            effects = false;
            for( entry& e : entries )
            {
                e.width = undefined;
                e.version = 0;
                e.layout.clear();
            }
            shaping.clear();
            final_entry = 0;
        }
    };

    // 動いているキーフレームのアニメーション
    struct active_animation
    {
        animation_spec spec;
        float start = 0.0f;   // document の時刻
        bool finished = false;
    };

    struct active_transition
    {
        style_property property = style_property::count;
        animated_value from;
        animated_value to;
        // width・height で、行き先の大きさが書いた値だけでは決まらない(auto・割合など)とき: 並べて測る(測ったら measured に px で入れる)
        bool needs_measure = false;
        std::optional<length> measured;
        float start = 0.0f;   // document の時刻
        float duration = 0.0f;
        float delay = 0.0f;
        easing curve;
    };

    struct document::node_data
    {
        u32 generation = 0;
        bool alive = false;

        // 木(番号。no_node は無し)
        u32 parent = no_node;
        u32 first_child = no_node;
        u32 last_child = no_node;
        u32 previous = no_node;
        u32 next = no_node;
        // 親の子の中の番号(1 から)と、子の数。順番の条件(child_order)を調べるときに、親ごとに 1 度だけ数える
        mutable u32 number = 0;
        mutable u32 child_count = 0;
        mutable bool children_numbered = false;   // 子の number と child_count が今の並びのもの
        bool children_reordered = false;          // document::m_reordered に入っている

        // スタイル: base_* は直接指定したもの、layout / visual はスタイルシートを重ねたもの(並べる・描くときに使う)
        layout_style base_layout;
        visual_style base_visual;
        layout_style layout;
        visual_style visual;
        text_content text_format;   // 計算済みの文字のスタイル(文字でない要素も持ち、子へ受け継ぐ。文字の要素はこれで並べて描く)
        std::unique_ptr<style_patch> inline_style;   // 直接書いた宣言(markup の style=""。document::set_inline_style)
        bool uses_parent = false;   // 受け継がない項目を inherit で書いた(親のスタイルが変わったら計算し直す)
        style_property_set written_text;   // text->base のうち既定と違う受け継ぐ項目(受け継ぎより強い。written_dirty なら求め直す)
        bool written_dirty = true;
        std::vector<u32> classes;   // クラスの番号
        state_flags state = 0;
        std::string language;       // document::set_language()(空なら先祖のもの)
        std::string tooltip;        // document::set_tooltip()
        bool style_dirty = false;   // スタイルを計算し直す(document::m_restyle に入っている)
        bool styled = false;        // 一度はスタイルを計算した(初めてのスタイルではトランジションしない)
        bool appearing = false;     // 隠れていた先祖(display: none)が、この計算で見えるようになった(大きさのトランジションをしない)
        bool animating = false;     // document::m_animating に入っている
        std::vector<active_transition> transitions;   // 動いている項目(visual はその途中の値)
        bool keyframed = false;     // document::m_keyframed に入っている
        std::vector<active_animation> animations;
        std::unique_ptr<visual_style> shown;   // アニメーションの値を visual に重ねたもの(値を重ねている間だけ。描く・当たり判定に使う)
        const visual_style& shown_visual() const noexcept { return shown ? *shown : visual; }
        std::unique_ptr<text_node> text;     // 文字の要素
        std::unique_ptr<image_content> image;   // 画像の要素
        std::unique_ptr<canvas_painter> canvas;   // canvas の要素
        glm::vec2 scroll = glm::vec2( 0.0f );   // 論理ピクセル
        std::array<scrollbar_state, 2> scrollbar_states{};   // 横・縦のスクロールバーの描き方

        // 変わったら(自分か子孫)増える。結果を覚えたときのバージョンと比べる
        u64 version = 1;
        // 描く中身が変わったとき(自分か子孫)の paint_cache::clock。前の paint() の番号より大きければ前の命令を使わない
        u64 paint_version = 0;

        // 結果(物理ピクセル)。position は親の枠の外側(border box)の左上から
        glm::vec2 position = glm::vec2( 0.0f );
        glm::vec2 size = glm::vec2( 0.0f );
        glm::vec2 content_extent = glm::vec2( 0.0f );   // 子(と、overflow::visible の子からはみ出した中身)が占める範囲の右下(スクロールの範囲)

        // 前の結果(大きさを求めただけのものと、並べたもの)
        struct cache
        {
            layout_input input;
            glm::vec2 size = glm::vec2( 0.0f );
            glm::vec2 natural = glm::vec2( 0.0f );   // min / max に収める前の大きさ(flex の基準の大きさに使う)
            u64 version = 0;   // 0 は無効
            float scale = 0.0f;
        };
        std::array<cache, 4> measure;   // 大きさだけ(条件を変えて何度か求めるので4つ覚える)
        u32 next_measure = 0;
        cache arrange;
        // ベースラインの位置(要素の上端から。無ければ undefined)。baseline で揃えるときだけ求める
        struct baseline_cache
        {
            glm::vec2 size = glm::vec2( 0.0f );
            u64 version = 0;   // 0 は無効
            float scale = 0.0f;
            float value = 0.0f;
        };
        baseline_cache baseline;
    };

    // 描画の命令の使い回し: 前の paint() で作った命令(lists[ current ])と、要素ごとにその部分木の命令の区間を覚える。
    // 部分木の描く中身(paint_version)も、入るときの条件(枠・受け継いだ不透明度と文字の色・切り抜き)も同じなら、区間をコピーする
    struct document::paint_cache
    {
        struct record
        {
            u32 generation = 0;   // 要素の世代(番号を使い回した別の要素の区間を使わない)
            u64 painted = 0;      // 区間を覚えた paint() の番号(0 は無し)
            rect box;             // 要素の枠(物理ピクセル)
            float opacity = 1.0f;   // 先祖から受け継いだ不透明度
            std::optional<color> text_color;   // 先祖から受け継いだ文字の色
            bool visible = true;               // 先祖から受け継いだ visibility
            float scale = 1.0f;
            draw_list::replay_state clip;
            draw_list::marker begin;
            draw_list::marker end;
        };
        std::array<draw_list, 2> lists;   // 前の命令と、今作っている命令(入れ替えて使う)
        std::array<draw_list::marker, 2> list_begin;   // 空にした直後の位置
        u32 current = 0;
        u64 clock = 1;              // 描く中身を変えた要素に付ける番号(paint() で描き直すたびに進む)
        u64 painted = 0;            // lists[ current ] を作った paint() の番号
        u64 previous_painted = 0;   // その前の命令(描いている間は、コピー元の lists の番号)
        float scale = 0.0f;
        bool replayable = false;       // lists[ current ] をそのまま使える(canvas が無い)
        std::vector<record> records;   // 要素の番号ごと
    };

    // 辺ごとの枠線の太さ(物理ピクセル)。色が透明でも太さの分は場所を取る(CSS と同じ。色を変えるだけで並びが動かないように)
    inline edges border_edges( const visual_style& v, float scale ) noexcept
    {
        const border_style& b = v.background.border;
        return { std::max( b.left.width, 0.0f ) * scale, std::max( b.top.width, 0.0f ) * scale, std::max( b.right.width, 0.0f ) * scale,
                 std::max( b.bottom.width, 0.0f ) * scale };
    }

    // 四角を辺ごとに縮める(枠線の内側)
    inline rect inset_rect( const rect& r, const edges& e ) noexcept
    {
        return { r.min + glm::vec2( e.left, e.top ), r.max - glm::vec2( e.right, e.bottom ) };
    }

    // 枠線と padding(物理ピクセル)。中身はこの内側に並ぶ
    // 枠線と padding(と、scrollbar_gutter ならスクロールバーの分)
    inline edges inner_edges( const layout_style& l, const visual_style& v, float scale ) noexcept
    {
        const edges b = border_edges( v, scale );
        const bool gutter = l.scrollbar_gutter && l.overflow.scrolls( 1 ) && v.scrollbar.visible;
        const float bar = gutter ? ( v.scrollbar.hover_width + v.scrollbar.margin * 2.0f ) * scale : 0.0f;
        return { l.padding.left * scale + b.left, l.padding.top * scale + b.top, l.padding.right * scale + b.right + bar, l.padding.bottom * scale + b.bottom };
    }

    // 中身をずらせる最大の量(物理ピクセル。ずらせない向きは 0)
    inline glm::vec2 scroll_room( const overflow_axes& o, glm::vec2 content, glm::vec2 view ) noexcept
    {
        const glm::vec2 room = glm::max( content - view, glm::vec2( 0.0f ) );
        return { o.scrolls( 0 ) ? room.x : 0.0f, o.scrolls( 1 ) ? room.y : 0.0f };
    }

    // n の子を描く順に回る(z-index の小さい方から、同じなら要素の順。front_first なら逆に、手前から)。visit が true を返したら止める
    template <class F>
    void document::visit_children( const node_data& n, bool front_first, F&& visit ) const
    {
        bool layered = false;
        for( u32 c = n.first_child; c != no_node && !layered; c = m_nodes[ c ].next )
        {
            layered = m_nodes[ c ].visual.z_index != 0;
        }
        if( !layered )
        {
            for( u32 c = front_first ? n.last_child : n.first_child; c != no_node; c = front_first ? m_nodes[ c ].previous : m_nodes[ c ].next )
            {
                if( visit( c ) )
                {
                    return;
                }
            }
            return;
        }
        std::vector<u32> order;
        for( u32 c = n.first_child; c != no_node; c = m_nodes[ c ].next )
        {
            order.push_back( c );
        }
        std::ranges::stable_sort( order, {}, [ & ]( u32 c ) { return m_nodes[ c ].visual.z_index; } );
        if( front_first )
        {
            std::ranges::reverse( order );
        }
        for( const u32 c : order )
        {
            if( visit( c ) )
            {
                return;
            }
        }
    }
}
