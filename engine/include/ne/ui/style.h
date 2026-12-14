#pragma once

// UI の要素(ui::document の節)のスタイル: レイアウト(CSS の Flexbox と Grid の一部)と見た目。
//
// 長さの単位は論理ピクセル。document::update() の scale(DPI の倍率)を掛けた値で並べて描く。
// 名前と意味は CSS に合わせる(width / min_width / flex_grow / justify_content / align_items / gap / padding ...)。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/text.h"

#include <span>
#include <string>

#include <memory>
#include <optional>
#include <vector>

namespace ne::ui
{
    // 長さ: auto / ピクセル / 親の内側(content box)の大きさに対する割合
    struct length
    {
        enum class unit : u8
        {
            automatic,
            pixels,
            percent,
        };

        float value = 0.0f;
        unit kind = unit::automatic;

        static constexpr length automatic() noexcept { return {}; }
        static constexpr length px( float v ) noexcept { return { v, unit::pixels }; }
        static constexpr length percent( float v ) noexcept { return { v, unit::percent }; }   // 割合の長さ(0〜100)
        constexpr bool is_auto() const noexcept { return kind == unit::automatic; }
        friend constexpr bool operator==( const length&, const length& ) = default;
    };

    // 上下左右の幅(ピクセル)
    struct edges
    {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;

        static constexpr edges all( float v ) noexcept { return { v, v, v, v }; }
        static constexpr edges symmetric( float x, float y ) noexcept { return { x, y, x, y }; }
        constexpr float horizontal() const noexcept { return left + right; }
        constexpr float vertical() const noexcept { return top + bottom; }
        friend constexpr bool operator==( const edges&, const edges& ) = default;
    };

    // 上下左右ごとのマーク(margin の auto など)
    struct edge_flags
    {
        bool left = false;
        bool top = false;
        bool right = false;
        bool bottom = false;

        static constexpr edge_flags all( bool v = true ) noexcept { return { v, v, v, v }; }
        static constexpr edge_flags horizontal( bool v = true ) noexcept { return { v, false, v, false }; }
        static constexpr edge_flags vertical( bool v = true ) noexcept { return { false, v, false, v }; }
        constexpr bool any() const noexcept { return left || top || right || bottom; }
        friend constexpr bool operator==( const edge_flags&, const edge_flags& ) = default;
    };

    enum class display : u8
    {
        flex,
        none,   // 並べず、描かない(子も)
        grid,   // 子を列と行のトラック(grid_template_columns / rows)のセルに置く
    };

    // 置き方(CSS の position。fixed・sticky は無い)
    enum class position : u8
    {
        normal,     // 親の並べ方のまま置く(CSS の static。static は C++ の予約語)。inset は使わない
        relative,   // 並べた位置から inset だけずらす(並びは変えない。CSS と同じ)
        absolute,   // 親の内側(padding box)に inset で置く。並びに加わらない(CSS と違い、基準はいつも直接の親)
    };

    enum class flex_direction : u8
    {
        row,              // 主軸が横(左から右)
        column,           // 主軸が縦(上から下)
        row_reverse,      // 右から左(木の順は変えない。描く順・Tab の順・当たり判定はそのまま)
        column_reverse,   // 主軸が縦(下から上)
    };

    enum class flex_wrap : u8
    {
        no_wrap,
        wrap,           // 主軸の幅に収まらなければ次の行へ
        wrap_reverse,   // 行を交差軸の終わりの側から積む
    };

    // 余りの配り方: justify_content(Flexbox の主軸、Grid の列のトラック)と align_content(Flexbox の折り返した行、Grid の行のトラック)
    enum class justify : u8
    {
        normal,   // justify_content の Flexbox は start、それ以外は stretch
        start,
        center,
        end,
        space_between,
        space_around,
        space_evenly,
        stretch,   // 行(Flexbox)・auto のトラック(Grid)を引き伸ばして余りを埋める。Flexbox の主軸では start
    };

    // 交差軸の方向の寄せ方(align_items、align_self)
    enum class align : u8
    {
        automatic,   // align_self だけ: 親の align_items に従う
        start,
        center,
        end,
        stretch,     // 交差軸の大きさが auto なら、行の高さ(幅)いっぱいに広げる
    };

    // グリッドのトラックの大きさ(minmax の片側)
    struct grid_size
    {
        enum class unit : u8
        {
            automatic,     // 中身に合わせる(最小は min-content、最大は max-content。余りがあれば引き伸ばす)
            pixels,
            percent,       // グリッドの内側の大きさに対する割合(決まっていなければ auto)
            fraction,      // fr: 残りを比で分ける(最大の側だけ。最小は auto)
            min_content,   // 中身の一番小さい大きさ(文字なら折り返せる所ですべて折り返した幅)
            max_content,   // 中身を折り返さないときの大きさ
        };

        float value = 0.0f;
        unit kind = unit::automatic;

        static constexpr grid_size automatic() noexcept { return {}; }
        static constexpr grid_size px( float v ) noexcept { return { v, unit::pixels }; }
        static constexpr grid_size percent( float v ) noexcept { return { v, unit::percent }; }
        static constexpr grid_size fr( float v ) noexcept { return { v, unit::fraction }; }
        static constexpr grid_size min_content() noexcept { return { 0.0f, unit::min_content }; }
        static constexpr grid_size max_content() noexcept { return { 0.0f, unit::max_content }; }
        friend constexpr bool operator==( const grid_size&, const grid_size& ) = default;
    };

    // トラック1本(CSS の minmax( min, max ))
    struct grid_track
    {
        grid_size min;
        grid_size max;

        // 1 つの大きさ(fr なら minmax( auto, fr ))
        static constexpr grid_track of( grid_size size ) noexcept
        {
            return { size.kind == grid_size::unit::fraction ? grid_size::automatic() : size, size };
        }
        static constexpr grid_track minmax( grid_size low, grid_size high ) noexcept { return { low, high }; }
        friend constexpr bool operator==( const grid_track&, const grid_track& ) = default;
    };

    // 自動で数を決める繰り返し(CSS の repeat( auto-fill / auto-fit, … ))
    enum class grid_repeat : u8
    {
        none,
        fill,   // 収まるだけ繰り返す
        fit,    // fill と同じだが、要素の無い繰り返しのトラックは 0 にする(残りの要素が広がる)
    };

    // トラックの並び(grid_template_columns / rows と grid_auto_columns / rows)。
    // tracks の [repeat_first, repeat_first + repeat_count) が自動で繰り返す組(repeat が none なら無し)。
    // 中身は共有して持ち、比べるときは中身を比べる(スタイルをコピーしても並びをコピーしない)
    class grid_template
    {
    public:
        grid_template() = default;
        grid_template( std::vector<grid_track> track_list );   // 繰り返しの無いトラックから作る
        grid_template( std::vector<grid_track> before, grid_repeat repeat_mode, std::vector<grid_track> repeated, std::vector<grid_track> after );

        std::span<const grid_track> tracks() const noexcept;
        grid_repeat repeat() const noexcept { return m_data ? m_data->repeat : grid_repeat::none; }
        std::size_t repeat_first() const noexcept { return m_data ? m_data->repeat_first : 0; }
        std::size_t repeat_count() const noexcept { return m_data ? m_data->repeat_count : 0; }
        bool empty() const noexcept { return tracks().empty(); }

        friend bool operator==( const grid_template& a, const grid_template& b ) noexcept;

    private:
        struct data
        {
            std::vector<grid_track> tracks;
            grid_repeat repeat = grid_repeat::none;
            std::size_t repeat_first = 0;
            std::size_t repeat_count = 0;
            friend bool operator==( const data&, const data& ) = default;
        };
        std::shared_ptr<const data> m_data;
    };

    // 自動で置く順(CSS の grid-auto-flow。dense は無い)
    enum class grid_flow : u8
    {
        row,      // 行の順に置く(左から右、上から下)
        column,   // 列の順に置く(上から下、左から右)
    };

    // 要素を置く線(CSS の grid-column / grid-row)。線の番号は 1 から、負なら終わりから(-1 が最後の線)。
    // 0 は auto。start も end も auto なら自動で置く(span の数のトラックにまたがる)
    struct grid_placement
    {
        i16 start = 0;
        i16 end = 0;
        u16 span = 1;

        static constexpr grid_placement automatic( u16 count = 1 ) noexcept { return { 0, 0, count }; }
        static constexpr grid_placement at( i16 line, u16 count = 1 ) noexcept { return { line, 0, count }; }
        static constexpr grid_placement between( i16 first, i16 last ) noexcept { return { first, last, 1 }; }
        friend constexpr bool operator==( const grid_placement&, const grid_placement& ) = default;
    };

    // 内側からはみ出したものの扱い
    enum class overflow : u8
    {
        visible,
        hidden,   // はみ出したものを、要素の角丸の四角で切り抜く
        scroll,   // 切り抜き、document::set_scroll() の分だけ中身をずらす
    };

    struct layout_style
    {
        ui::display display = ui::display::flex;
        ui::position position = ui::position::normal;
        flex_direction direction = flex_direction::row;
        flex_wrap wrap = flex_wrap::no_wrap;
        justify justify_content = justify::normal;
        justify align_content = justify::normal;   // 折り返した行(Flexbox)・行のトラック(Grid)への交差軸の余りの配り方
        align align_items = align::stretch;        // 交差軸の子の寄せ方(Grid ではセルの中の縦の揃え)
        align align_self = align::automatic;
        align justify_items = align::stretch;      // Grid のセルの中の横の揃え
        align justify_self = align::automatic;
        ui::overflow overflow = ui::overflow::visible;
        // overflow::scroll のとき、縦のスクロールバーの分(visual_style::scrollbar の hover_width + margin × 2)を中身の右に空けておく
        // (CSS の scrollbar-gutter: stable。ずらせないときも空ける)。選んだ行の背景がスクロールバーと重ならない
        bool scrollbar_gutter = false;

        float flex_grow = 0.0f;
        float flex_shrink = 1.0f;
        length flex_basis;   // auto なら width / height、それも auto なら中身の大きさ

        length width;
        length height;
        length min_width;
        length min_height;
        length max_width;    // 幅の最大(auto なら上限なし)
        length max_height;

        edges padding;
        edges margin;
        edge_flags margin_auto;   // auto の辺(CSS の margin: auto。余りを分けて、寄せたり真ん中に置いたりする)
        glm::vec2 gap = glm::vec2( 0.0f );   // 子の間隔(x: 列の間、y: 行の間)
        // CSS の left / top / right / bottom。inset_specified は auto でない辺。
        // absolute: 親の内側からの距離。左右(上下)の片方だけならその辺を基準に置き、両方で width(height)が auto なら
        //           間いっぱいに伸ばす(大きさが決まっていれば left / top が勝つ)。どちらも無ければ left / top の値(既定 0)。
        // relative: 並べた位置からのずれ(left は右へ、right は左へ。両方なら left / top が勝つ)。normal では使わない
        edges inset;
        edge_flags inset_specified;

        // Grid(display::grid のとき。gap は列の間・行の間)
        grid_template grid_columns;        // 明示のトラック(無ければ置いた要素の数だけ grid_auto_columns)
        grid_template grid_rows;
        grid_template grid_auto_columns;   // 明示の外に増やすトラックの大きさ(順に繰り返す。無ければ auto)
        grid_template grid_auto_rows;
        grid_flow grid_auto_flow = grid_flow::row;
        grid_placement grid_column;        // グリッドの列の位置
        grid_placement grid_row;

        friend bool operator==( const layout_style&, const layout_style& ) = default;
    };

    // スクロールバー(overflow::scroll の要素の、ずらせる向き)。中身に重ねて描き、レイアウトの場所は取らない
    // (layout_style::scrollbar_gutter なら縦のスクロールバーの分を空ける)。
    // 縦は右の端、横は下の端。乗っている・ドラッグしているときは太くし、溝も描く(ui::interaction が状態を決める)
    struct scrollbar_style
    {
        bool visible = true;
        float width = 6.0f;          // つまみの太さ(論理ピクセル)
        float hover_width = 10.0f;   // 乗っている・ドラッグしているときの太さ(当たり判定もこの太さ)
        float margin = 3.0f;         // 枠の内側からの隙間(論理ピクセル)
        float min_length = 24.0f;    // つまみの最小の長さ(論理ピクセル)
        color track = color::rgba( 0xFFFFFF14 );
        color thumb = color::rgba( 0xFFFFFF4D );
        color thumb_hover = color::rgba( 0xFFFFFF80 );
        color thumb_active = color::rgba( 0xFFFFFFB3 );
        friend bool operator==( const scrollbar_style&, const scrollbar_style& ) = default;
    };

    // 見た目。背景の枠線の太さは、色が透明でもレイアウトの内側の余白に足す(CSS の border と同じ)
    // 変形(CSS の transform の translate と scale)。描くときと当たり判定だけに使い、並べ直さない。子孫にも掛かる。
    // 要素の四角の origin(transform_origin。0〜1 の割合)を中心に scale 倍し、translate(論理ピクセル)だけ動かす
    struct transform_style
    {
        glm::vec2 translate = glm::vec2( 0.0f );
        glm::vec2 scale = glm::vec2( 1.0f );
        float rotate = 0.0f;   // 度(時計回り。トランジション・キーフレームは角度のまま補間するので 0 → 360 で1周する)

        bool identity() const noexcept { return translate == glm::vec2( 0.0f ) && scale == glm::vec2( 1.0f ) && rotate == 0.0f; }
        // 2 つを合わせる(移動は足し、倍率は掛け、角度は足す。transform の並びの合わせ方と同じ)
        transform_style combined( const transform_style& other ) const noexcept
        {
            return { translate + other.translate, scale * other.scale, rotate + other.rotate };
        }
        friend bool operator==( const transform_style&, const transform_style& ) = default;
    };

    struct visual_style
    {
        box_style background;
        std::optional<shadow_style> shadow;
        float opacity = 1.0f;          // 子にも掛かる(要素ごとに色の不透明度に掛ける。重なりはまとめて合成しない)
        std::optional<color> text_color;   // 文字の色。子孫の文字の要素に受け継ぐ(一番近い先祖のもの。無ければ text_content の色)
        bool hit_testable = true;      // 当たり判定で選ばれる(false でも子は選ばれる)
        bool focusable = false;        // キーボード・ゲームパッドで選べる(ui::interaction。押すとフォーカスが移る)
        bool text_input = false;       // 文字の入力フィールド(フォーカスがあるとき、矢印キー・Enter・Space をフォーカスの移動や決定に使わない)
        bool draggable = false;        // 押して動かすとドラッグになる(ui::interaction。false なら少し動いてもクリックになる)
        std::optional<platform::cursor_shape> cursor;   // 乗ったときのカーソルの形(無ければ先祖のもの、どれにも無ければ矢印)
        scrollbar_style scrollbar;                       // スクロールバーの見た目(overflow::scroll のときに使う)
        transform_style transform;
        transform_style individual_transform;   // CSS の個別の translate / scale / rotate(transform と合わせて描く: shown_transform())
        glm::vec2 transform_origin = glm::vec2( 0.5f );   // 変形の中心(要素の四角の中の割合。0,0 が左上)
        // 見えるか(CSS の visibility。無ければ先祖のもの、どれにも無ければ見える)。見えない要素は場所を取るが、
        // 描かず、当たり判定・フォーカスで選ばれない。子は自分の visibility で見える(CSS と同じ)
        std::optional<bool> visible;

        // 描くときの変形(transform と個別の translate / scale / rotate を合わせたもの)
        transform_style shown_transform() const noexcept { return transform.combined( individual_transform ); }
        friend bool operator==( const visual_style&, const visual_style& ) = default;
    };

    // 文字のスタイル(文字の要素の中身)。文字でない要素も計算済みのスタイルを持ち、受け継ぐ項目(字の大きさ・行の高さ・揃え・折り返し・
    // 太さ・系統・縁取り・光彩)を子孫へ受け継ぐ(CSS と同じ。ui/style_sheet.h の is_inherited)
    struct text_content
    {
        float size = 16.0f;
        float line_height = 1.3f;
        text_align align = text_align::start;
        bool wrap = true;   // 親の幅で折り返す
        float weight = 0.0f;   // 太さ(100〜900。0 ならフォントの太さ。text_options::weight)
        std::string family;    // フォントの系統(font_library。空か知らない系統なら既定の系統)
        text_style style;
        friend bool operator==( const text_content&, const text_content& ) = default;
    };

    // 画像の要素の中身
    struct image_content
    {
        u32 texture = shader::invalid_index;
        glm::vec2 size = glm::vec2( 0.0f );   // 本来の大きさ(論理ピクセル。width / height が auto のときに使う)
        image_style style;
    };
}
