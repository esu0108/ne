#pragma once

// ui::document の要素の大きさと位置を求める(src/ui だけが読む)
//
// compute( 要素, 条件 ) が要素の大きさ(枠の外側)を求める。条件は「決まっている大きさ」(未定は NaN)と「使える大きさ」。
// - 並べる(arrange)ときは、大きさが決まっていなければ先に大きさだけを求め、決まった大きさで子を並べる
//   (justify_content / align_items が最終の大きさを基準にするため)。
// - 要素ごとに「大きさだけ」と「並べた」の前の結果を覚え、要素のバージョン(変わると上がる)と条件が同じなら使う。
// 中身の並べ方は要素の display で決まる: 文字・画像・canvas は中身の大きさ、flex は layout_flex.cpp、grid は layout_grid.cpp。
// position::absolute の子は、どの並べ方でも内側(padding box)に inset で置く。

#include "ne/ui/document.h"

#include "ui/document_nodes.h"

#include <deque>
#include <span>
#include <vector>

namespace ne::ui
{
    class document::layout_engine
    {
    public:
        // measuring: 大きさを知るためだけに並べる(結果は描かず、並べ直す)。スクロールの量を変えない
        explicit layout_engine( document& doc, bool measuring = false ) : m_doc( doc ), m_scale( doc.m_scale ), m_measuring( measuring ) {}

        glm::vec2 compute( u32 index, const layout_input& input, bool arrange ) { return evaluate( index, input, arrange ).size; }

    private:
        // --- 大きさを求める(layout.cpp) ---
        struct result
        {
            glm::vec2 size;
            glm::vec2 natural;   // min / max に収める前
        };
        result evaluate( u32 index, const layout_input& input, bool arrange );

        // evaluate() の段
        struct box_limits
        {
            edges inset;             // 枠線と padding
            glm::vec2 inset_total;
            glm::vec2 min;
            glm::vec2 max;
        };
        static layout_input cache_input( const node_data& n, const layout_input& requested ) noexcept;
        const node_data::cache* find_cache( const node_data& n, const layout_input& input, bool arrange ) const noexcept;
        box_limits limits_of( const node_data& n, const layout_input& input ) const noexcept;
        glm::vec2 known_size( node_data& n, const layout_input& input, const box_limits& limits );
        // aspect-ratio で決める大きさ(known のもう一方の軸から axis の大きさを出す)
        float size_from_ratio( node_data& n, glm::vec2 known, glm::vec2 available, const box_limits& limits, int axis );
        // 中身が入る一番小さい大きさ(axis の軸。もう一方の軸は known。aspect-ratio は使わずに中身だけから求める)
        float content_minimum( node_data& n, glm::vec2 known, glm::vec2 available, const edges& inset, int axis );
        result size_to_content( node_data& n, const layout_input& input, const box_limits& limits, bool arrange );
        void store_cache( u32 index, const layout_input& input, const result& r, bool arrange );

        glm::vec2 measure_content( node_data& n, const layout_input& input, const edges& inset, bool arrange );
        // 大きさが size のときの、最初の行の文字のベースラインの位置(上端から。文字が無ければ undefined)。入れ子なら最初の子のもの
        float baseline_of( u32 index, glm::vec2 size );
        // 子のベースライン(無ければ下端)
        float baseline_or_bottom( u32 index, glm::vec2 size );
        const text_layout& text_at( node_data& n, float width, bool arrange );
        void place_absolute( u32 index, glm::vec2& extent );
        // position::relative のずれ(物理ピクセル。reference は割合の基準: 親の中身かセルの大きさ)
        glm::vec2 relative_offset( const layout_style& s, glm::vec2 reference ) const noexcept;

        // 長さ(物理ピクセル)。割合の基準が決まっていなければ undefined
        float resolve( const length& l, float reference ) const noexcept
        {
            switch( l.kind )
            {
            case length::unit::pixels: return l.resolve( 0.0f, m_scale );
            case length::unit::percent: return defined( reference ) && reference != unbounded ? l.resolve( reference, m_scale ) : undefined;
            default: return undefined;   // auto と、中身から決める大きさ
            }
        }
        float resolve_min( const length& l, float reference ) const noexcept
        {
            const float v = resolve( l, reference );
            return defined( v ) ? v : 0.0f;
        }
        float resolve_max( const length& l, float reference ) const noexcept
        {
            const float v = resolve( l, reference );
            return defined( v ) ? v : unbounded;
        }
        static float clamp( float v, float lo, float hi ) noexcept
        {
            return std::max( std::min( v, hi ), lo );   // min が max より大きければ min を優先する(CSS と同じ)
        }
        static glm::vec2 inset_size( const edges& e ) noexcept { return { e.horizontal(), e.vertical() }; }

        // 余りの配り方(justify_content / align_content。flex の主軸・交差軸と grid のトラックで共通)
        struct free_space
        {
            float lead = 0.0f;      // 最初の前
            float between = 0.0f;   // 間ごと
        };
        static free_space distribute_free_space( justify j, float free, std::size_t count ) noexcept;

        // --- Flex(layout_flex.cpp) ---
        struct item
        {
            u32 index = no_node;
            float basis = 0.0f;
            float hypothetical = 0.0f;
            float main = 0.0f;
            float cross = undefined;
            glm::vec2 position = glm::vec2( 0.0f );   // place_flex_items() の結果
            float min_main = 0.0f;
            float max_main = unbounded;
            float min_cross = 0.0f;
            float max_cross = unbounded;
            float margin_main_start = 0.0f;
            float margin_main_end = 0.0f;
            float margin_cross_start = 0.0f;
            float margin_cross_end = 0.0f;
            float baseline = 0.0f;   // baseline で揃える子の、交差軸の始まりの辺からベースラインまで
            // margin: auto の辺(値は 0。余りを分ける)
            bool auto_main_start = false;
            bool auto_main_end = false;
            bool auto_cross_start = false;
            bool auto_cross_end = false;
            align alignment = align::stretch;
            bool stretch = false;   // 交差軸を行の大きさに広げる
            bool automatic_min = false;   // 主軸の min が auto(縮めるときに中身の最小の大きさより小さくしない)
            bool frozen = false;
            bool aligns_baseline( bool row ) const noexcept { return row && alignment == align::baseline && !auto_cross_start && !auto_cross_end; }
            float margin_main() const noexcept { return margin_main_start + margin_main_end; }
            float margin_cross() const noexcept { return margin_cross_start + margin_cross_end; }
        };
        struct line
        {
            std::size_t first = 0;
            std::size_t count = 0;
            float cross = 0.0f;
            float baseline = undefined;   // 行の交差軸の始まりから、揃えたベースラインまで(揃える子が無ければ undefined)
        };
        // 1 つのコンテナの主軸・交差軸(行か列かで入れ替わる値)
        struct flex_axes
        {
            const layout_style& style;
            bool row;
            bool main_reverse;    // 逆向き: 論理の位置で求めてから、内側の大きさの中で裏返す
            bool wraps;
            bool cross_reverse;   // wrap-reverse
            int main_axis;
            int cross_axis;
            float main_known;     // 内側の大きさ(決まっていなければ undefined)
            float cross_known;
            float main_available;
            float gap_main;
            float gap_cross;
            glm::vec2 reference;   // 子の割合の基準(内側の大きさが決まっていなければ使える大きさ)
            glm::vec2 size_of( float main, float cross ) const noexcept { return row ? glm::vec2( main, cross ) : glm::vec2( cross, main ); }
            static flex_axes of( const layout_style& s, glm::vec2 inner_known, glm::vec2 inner_available, float scale ) noexcept;
        };
        // baseline があれば、最初の行のベースライン(内側の上端から。子が無ければ undefined)も求める
        glm::vec2 flex( u32 index, glm::vec2 inner_known, glm::vec2 inner_available, bool arrange, float* baseline = nullptr );
        void collect_flex_items( u32 index, const flex_axes& a, std::vector<item>& items );
        static void break_lines( const flex_axes& a, std::span<const item> items, std::vector<line>& lines );
        static float line_main_used( std::span<const item> line_items, float gap ) noexcept;
        void resolve_main_sizes( const flex_axes& a, std::span<item> items, std::span<const line> lines );
        void flex_line( const flex_axes& a, std::span<item> line_items );
        void apply_automatic_min( const flex_axes& a, std::span<item> line_items );
        void freeze_inflexible( std::span<item> line_items, bool grow ) const;
        void resolve_flexible_lengths( std::span<item> line_items, float line_space, bool grow ) const;
        free_space resolve_cross_sizes( const flex_axes& a, std::span<item> items, std::span<line> lines );
        // 子の位置(コンテナの内側の始まりから)を求めて item::position に書く
        void place_flex_items( const flex_axes& a, std::span<item> items, std::span<const line> lines, const free_space& cross_free, glm::vec2 inner ) const;
        void arrange_flex_items( u32 index, const flex_axes& a, std::span<const item> items, glm::vec2 inner );
        float flex_baseline( const flex_axes& a, std::span<const item> items, const line& first_line );

        // --- Grid(layout_grid.cpp) ---
        struct grid_item
        {
            u32 index = no_node;
            int start[ 2 ] = { -1, -1 };   // 0: 列、1: 行(0 からのトラックの番号。-1 は自動で置く)
            int span[ 2 ] = { 1, 1 };
            float margin_start[ 2 ] = {};
            float margin_end[ 2 ] = {};
            bool auto_start[ 2 ] = {};
            bool auto_end[ 2 ] = {};
            align alignment[ 2 ] = { align::stretch, align::stretch };   // 0: justify、1: align
            float min_contribution[ 2 ] = {};   // margin を含む
            float max_contribution[ 2 ] = {};
            glm::vec2 size = glm::vec2( 0.0f );
        };
        struct grid_track_state
        {
            grid_size min;
            grid_size max;
            float base = 0.0f;       // 大きさ
            float limit = 0.0f;      // 伸ばせる上限
            float position = 0.0f;   // 内側の始まりから
            bool collapsed = false;  // auto-fit の空の繰り返し(0、隙間も無し)
        };
        struct grid_work
        {
            std::vector<grid_item> items;
            std::vector<grid_track_state> tracks[ 2 ];
            std::vector<u8> occupied;
            std::size_t explicit_count[ 2 ] = {};   // 明示のトラックの数
            std::size_t repeat_begin[ 2 ] = {};     // auto-fill / auto-fit の繰り返しの範囲
            std::size_t repeat_end[ 2 ] = {};
        };
        // 自動で置くときのセルの埋まり具合
        struct grid_occupancy
        {
            std::vector<u8>& cells;
            int minor;
            int major;
            int minor_count;
            int major_count = 0;
            bool taken( int mj, int mn ) const noexcept;
            bool fits( const grid_item& it, int mj, int mn ) const noexcept;
            void place( grid_item& it, int mj, int mn );
        };
        glm::vec2 grid( u32 index, glm::vec2 inner_known, glm::vec2 inner_available, bool arrange, float* baseline = nullptr );
        float track_size( const grid_size& g, float reference ) const noexcept;
        // 繰り返しで足したトラックの範囲 [begin, end)
        struct repeat_range
        {
            std::size_t begin = 0;
            std::size_t end = 0;
        };
        repeat_range expand_tracks( const grid_template& t, float space, float gap, float reference, std::vector<grid_track_state>& out );
        std::size_t repetitions( const grid_template& t, float space, float gap, float reference ) const noexcept;
        float grid_item_size( const grid_item& it, int axis, float cell, float other );
        void collect_grid_items( u32 index, grid_work& w );
        int auto_place_grid_items( grid_work& w, int minor );
        void add_implicit_tracks( const layout_style& s, grid_work& w, int minor, int minor_count );
        // セルの中での要素の位置(コンテナの内側の始まりから)と大きさ
        struct grid_placed
        {
            glm::vec2 offset;
            glm::vec2 size;
            glm::vec2 cell;
        };
        grid_placed place_grid_item( const grid_work& w, const grid_item& it );
        void arrange_grid_items( u32 index, grid_work& w, glm::vec2 content );
        float grid_baseline( const grid_work& w );
        static glm::vec2 grid_area( std::span<const grid_track_state> tracks, const grid_item& it, int axis ) noexcept;
        static float track_gaps( std::span<const grid_track_state> tracks, std::size_t first, std::size_t count, float gap ) noexcept;
        static float tracks_total( std::span<const grid_track_state> tracks, float gap ) noexcept;
        void size_tracks( std::vector<grid_track_state>& tracks, std::span<grid_item> items, int axis, float space, float gap, justify distribution );
        void fit_tracks_to_items( std::vector<grid_track_state>& tracks, std::span<const grid_item> items, int axis, float gap );
        static void fit_single_track_item( std::vector<grid_track_state>& tracks, const grid_item& it, int axis ) noexcept;
        static void fit_spanning_item( std::vector<grid_track_state>& tracks, const grid_item& it, int axis, float gap ) noexcept;
        static void grow_tracks_to_limits( std::vector<grid_track_state>& tracks, float space, float gap );
        void expand_flexible_tracks( std::vector<grid_track_state>& tracks, std::span<const grid_item> items, int axis, float space, float gap );
        float place_tracks( std::vector<grid_track_state>& tracks, float space, float gap, justify distribution );

        document& m_doc;
        float m_scale;
        bool m_measuring;
        // 作業領域。入れ子の深さごとに別のものを使う(深い要素を並べても浅い要素の一覧が動かない)
        // (deque は後ろに足しても前の要素の参照が変わらない)
        std::deque<std::vector<item>> m_item_pools;
        std::deque<std::vector<line>> m_line_pools;
        std::deque<grid_work> m_grid_pools;
        std::vector<u8> m_fixed_fr_tracks;   // fr のトラックのうち、比の分より中身が大きいもの
        std::size_t m_depth = 0;
    };
}
