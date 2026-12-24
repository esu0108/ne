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

#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // 長さ: auto / ピクセル / 親の内側(content box)の大きさに対する割合 / 中身の大きさ(width・height だけ)。
    // 割合には、足すピクセルと、下限・上限のピクセルを付けられる(CSS の calc( 100% - 20px )、min( 100%, 320px )、clamp( … ))
    struct length
    {
        enum class unit : u8
        {
            automatic,
            pixels,
            percent,
            fit_content,   // 中身の大きさ(使える大きさまで)。auto と違い、引き伸ばさない
            min_content,   // 中身の一番小さい大きさ(文字なら折り返せる所ですべて折り返した幅)
            max_content,   // 中身を折り返さないときの大きさ
        };
        static constexpr float no_limit = std::numeric_limits<float>::infinity();

        float value = 0.0f;
        unit kind = unit::automatic;
        // percent のときだけ: 割合に足すピクセルと、収める範囲(下限が上限より大きければ下限を使う)
        float offset = 0.0f;
        float low = -no_limit;
        float high = no_limit;

        static constexpr length automatic() noexcept { return {}; }
        static constexpr length px( float v ) noexcept { return { v, unit::pixels }; }
        static constexpr length percent( float v, float px = 0.0f ) noexcept { return { v, unit::percent, px }; }   // 割合の長さ(0〜100)と、足すピクセル
        static constexpr length fit_content() noexcept { return { 0.0f, unit::fit_content }; }
        static constexpr length min_content() noexcept { return { 0.0f, unit::min_content }; }
        static constexpr length max_content() noexcept { return { 0.0f, unit::max_content }; }
        // 割合の長さを lo〜hi(ピクセル)に収めたもの
        constexpr length limited( float lo, float hi ) const noexcept { return { value, kind, offset, lo, hi }; }
        constexpr bool is_auto() const noexcept { return kind == unit::automatic; }
        constexpr bool sized_by_content() const noexcept { return kind == unit::fit_content || kind == unit::min_content || kind == unit::max_content; }
        // pixels・percent の物理ピクセルの値(reference は割合の基準の物理ピクセル、scale は論理ピクセルの倍率)
        constexpr float resolve( float reference, float scale ) const noexcept
        {
            if( kind != unit::percent )
            {
                return value * scale;
            }
            const float v = reference * value * 0.01f + offset * scale;
            const float below = v < high * scale ? v : high * scale;
            return below > low * scale ? below : low * scale;
        }
        friend constexpr bool operator==( const length&, const length& ) = default;
    };

    // 上下左右の offset_length(CSS の left / top / right / bottom)
    struct offset_edges
    {
        offset_length left;
        offset_length top;
        offset_length right;
        offset_length bottom;
        friend constexpr bool operator==( const offset_edges&, const offset_edges& ) = default;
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
        baseline,    // 横に並べた子の、最初の行の文字の下(ベースライン)を揃える。文字の無い子は下端で揃える。
                     // Flexbox の横の並びだけ(縦の並びと Grid では start と同じ)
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

    // 横と縦の overflow(CSS の overflow-x・overflow-y)。片方だけが visible なら、CSS と同じくその向きは scroll とみなす
    // (切り抜きは両方の向きに掛かるので、見せたままにはできない)
    struct overflow_axes
    {
        overflow x = overflow::visible;
        overflow y = overflow::visible;

        constexpr overflow_axes() noexcept = default;
        constexpr overflow_axes( overflow both ) noexcept : x( both ), y( both ) {}
        constexpr overflow_axes( overflow horizontal, overflow vertical ) noexcept : x( horizontal ), y( vertical ) {}

        constexpr bool clips() const noexcept { return x != overflow::visible || y != overflow::visible; }
        // axis(0: 横、1: 縦)の向きにずらせるか
        constexpr bool scrolls( int axis ) const noexcept
        {
            const overflow v = axis == 0 ? x : y;
            return v == overflow::scroll || ( v == overflow::visible && clips() );
        }
        constexpr bool scrolls() const noexcept { return scrolls( 0 ) || scrolls( 1 ); }
        friend constexpr bool operator==( const overflow_axes&, const overflow_axes& ) = default;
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
        overflow_axes overflow;   // はみ出した中身の扱い(横と縦。overflow::hidden などを代入すると両方)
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
        // 幅 ÷ 高さ(CSS の aspect-ratio。0 なら auto)。幅か高さの片方が決まり、もう片方が auto のとき、比からもう片方を決める
        // (枠線と余白を含む大きさの比)。画像はこれが 0 でも元の比を保つ。中身が入りきらなければ、切り抜かない要素は中身まで広がる。
        // CSS と同じく、Flexbox の stretch で両方の大きさが決まると比は使わない(保つには align-self を start などにする)。
        // Grid では、幅はセルいっぱいに、高さは比で決める
        float aspect_ratio = 0.0f;

        edges padding;
        edges margin;
        edge_flags margin_auto;   // auto の辺(CSS の margin: auto。余りを分けて、寄せたり真ん中に置いたりする)
        glm::vec2 gap = glm::vec2( 0.0f );   // 子の間隔(x: 列の間、y: 行の間)
        // CSS の left / top / right / bottom。inset_specified は auto でない辺。
        // absolute: 親の内側からの距離。左右(上下)の片方だけならその辺を基準に置き、両方で width(height)が auto なら
        //           間いっぱいに伸ばす(大きさが決まっていれば left / top が勝つ)。どちらも無ければ left / top の値(既定 0)。
        // relative: 並べた位置からのずれ(left は右へ、right は左へ。両方なら left / top が勝つ)。normal では使わない
        // 割合の基準は、absolute なら親の枠線の内側、relative なら親の中身の大きさ(Grid ではセル)
        offset_edges inset;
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
    // 要素の四角の origin(transform_origin。0〜1 の割合)を中心に scale 倍し、translate だけ動かす
    // (論理ピクセルと、要素自身の大きさに対する割合)
    struct transform_style
    {
        offset_2d translate;
        glm::vec2 scale = glm::vec2( 1.0f );
        float rotate = 0.0f;   // 度(時計回り。トランジション・キーフレームは角度のまま補間するので 0 → 360 で1周する)

        bool identity() const noexcept { return translate == offset_2d{} && scale == glm::vec2( 1.0f ) && rotate == 0.0f; }
        // 2 つを合わせる(移動は足し、倍率は掛け、角度は足す。transform の並びの合わせ方と同じ)
        transform_style combined( const transform_style& other ) const noexcept
        {
            return { translate + other.translate, scale * other.scale, rotate + other.rotate };
        }
        friend bool operator==( const transform_style&, const transform_style& ) = default;
    };

    // 画像の名前(document::set_inline_image で登録する名前。.nss の url( … ) なら assets/ からのパス)を番号にしたもの。
    // スタイルが文字列を持たないようにする(プロセスで共通。同じ名前は同じ番号。どのスレッドからでもよい)
    struct image_name
    {
        u32 id = 0;   // 0 は無し

        image_name() = default;
        explicit image_name( std::string_view name );   // 空なら無し
        std::string text() const;
        explicit operator bool() const noexcept { return id != 0; }
        friend bool operator==( const image_name&, const image_name& ) = default;
    };

    // 背景の画像の大きさ(CSS の background-size)
    struct background_size
    {
        enum class mode : u8
        {
            lengths,   // width と height(どちらも auto なら元の大きさ、片方だけ auto なら元の比)
            contain,   // 比を保ち、全体が見える一番大きい大きさ
            cover,     // 比を保ち、要素を埋める一番小さい大きさ
        };

        mode kind = mode::lengths;
        length width;    // 割合は枠線の内側の大きさに対するもの
        length height;
        friend bool operator==( const background_size&, const background_size& ) = default;
    };

    struct background_repeat
    {
        bool x = true;
        bool y = true;
        friend bool operator==( const background_repeat&, const background_repeat& ) = default;
    };

    // 背景の画像(CSS の background-image など)。background の色の上、枠線の下に描く。枠線の内側を基準に置き、繰り返しは枠線の下まで続く
    struct background_image_style
    {
        image_name image;
        background_size size;
        offset_2d position;   // 割合は余り(枠線の内側 - 画像)に対するもの(50% で真ん中)
        background_repeat repeat;
        friend bool operator==( const background_image_style&, const background_image_style& ) = default;
    };

    // 枠の画像の、辺と真ん中の埋め方(CSS の border-image-repeat)
    enum class slice_repeat : u8
    {
        stretch,   // 伸ばす
        repeat,    // 真ん中を中心に並べる(両端は途中で切れる)
        round,     // ちょうど収まる枚数になるように、少し伸び縮みさせて並べる
    };

    struct border_image_repeat
    {
        slice_repeat x = slice_repeat::stretch;
        slice_repeat y = slice_repeat::stretch;
        friend bool operator==( const border_image_repeat&, const border_image_repeat& ) = default;
    };

    // 枠の画像(9 分割。CSS の border-image)。画像が登録されていれば、枠線の色の代わりに描く。大きさは変えない(場所は border-width で空ける)
    struct border_image_style
    {
        static constexpr offset_edges whole() noexcept
        {
            constexpr offset_length all = offset_length::percent( 100.0f );
            return { all, all, all, all };
        }

        image_name image;
        offset_edges slice = whole();   // 画像を切る位置(端からの画像のピクセルと、画像の大きさに対する割合)
        bool fill = false;              // 真ん中も描く
        offset_edges width = whole();   // 描く太さ(割合は border-width に対するもの。100% なら枠線の太さ)
        border_image_repeat repeat;
        friend bool operator==( const border_image_style&, const border_image_style& ) = default;
    };

    // 画像を枠に収める方法(CSS の object-fit)。枠と画像の縦横の比が違うときの扱い
    enum class object_fit : u8
    {
        fill,         // 枠いっぱいに引き伸ばす(比は変わる)
        contain,      // 比を保ち、全体が見える一番大きい大きさ(余りは空く)
        cover,        // 比を保ち、枠を埋める一番小さい大きさ(はみ出す分は描かない)
        none,         // 元の大きさのまま
        scale_down,   // none と contain の小さい方
    };

    // 色か auto(caret-color・selection-color の値)
    struct auto_color
    {
        std::optional<color> fixed;   // 決まった色(無ければ auto)
        friend bool operator==( const auto_color&, const auto_color& ) = default;
    };

    struct visual_style
    {
        box_style background;
        background_image_style background_image;
        border_image_style border_image;
        std::vector<shadow_style> shadows;   // 影(前のものほど手前)。外側の影は背景の下、内側の影(inset)は背景と背景の画像の上に描く
        backdrop_style backdrop;             // 後ろに見えるものをぼかす・明るさや彩度を変える(CSS の backdrop-filter。背景を半透明にして使う)
        // 描く順(CSS の z-index。大きいほど手前。同じなら要素の順)。比べるのは同じ親の子どうしだけで、当たり判定も同じ順になる。
        // CSS と違い、どの要素も重ね合わせの単位(stacking context)で、position を書かなくても効く: 子は親の兄弟を越えない
        int z_index = 0;
        float opacity = 1.0f;          // 子にも掛かる(要素ごとに色の不透明度に掛ける。重なりはまとめて合成しない)。0 でも当たり判定には入る(CSS と同じ。外すなら visible か hit_testable)
        std::optional<color> text_color;   // 文字の色。子孫の文字の要素に受け継ぐ(一番近い先祖のもの。無ければ text_content の色)
        // 文字の入力フィールド(text_field)のキャレットの色(CSS の caret-color)と、選択範囲の色。文字の色と同じく、無ければ一番近い
        // 先祖のもの。どこにも無いか auto なら、キャレットは文字の色、選択範囲は text_field の既定の色
        std::optional<auto_color> caret_color;
        std::optional<auto_color> selection_color;
        bool hit_testable = true;      // 当たり判定で選ばれる(false でも子は選ばれる)
        bool focusable = false;        // キーボード・ゲームパッドで選べる(ui::interaction。押すとフォーカスが移る)
        bool text_input = false;       // 文字の入力フィールド(フォーカスがあるとき、矢印キー・Enter・Space をフォーカスの移動や決定に使わない)
        bool adjustable = false;       // 左右の方向で値を変える(スライダー。フォーカスがあるとき、左右はフォーカスを動かさず event_type::adjust になる)
        bool draggable = false;        // 押して動かすとドラッグになる(ui::interaction。false なら少し動いてもクリックになる)
        std::optional<platform::cursor_shape> cursor;   // 乗ったときのカーソルの形(無ければ先祖のもの、どれにも無ければ矢印)
        scrollbar_style scrollbar;                       // スクロールバーの見た目(overflow::scroll のときに使う)
        transform_style transform;
        transform_style individual_transform;   // CSS の個別の translate / scale / rotate(transform と合わせて描く: shown_transform())
        glm::vec2 transform_origin = glm::vec2( 0.5f );   // 変形の中心(要素の四角の中の割合。0,0 が左上)
        // 見えるか(CSS の visibility。無ければ先祖のもの、どれにも無ければ見える)。見えない要素は場所を取るが、
        // 描かず、当たり判定・フォーカスで選ばれない。子は自分の visibility で見える(CSS と同じ)
        std::optional<bool> visible;
        // 画像の要素の、枠の中での大きさと位置。位置の割合は余り(枠 - 画像)に対するもの(50% で真ん中、100% で右・下に揃う)
        ui::object_fit object_fit = ui::object_fit::fill;
        offset_2d object_position = { offset_length::percent( 50.0f ), offset_length::percent( 50.0f ) };

        // 描くときの変形(transform と個別の translate / scale / rotate を合わせたもの)
        transform_style shown_transform() const noexcept { return transform.combined( individual_transform ); }
        friend bool operator==( const visual_style&, const visual_style& ) = default;
    };

    // .nui に書いた文字の空白と改行の扱い(CSS の white-space のうち、折り返し以外の部分)。C++ の set_text() などで渡した文字は、
    // どれでも書いたとおりに出す
    enum class white_space_collapse : u8
    {
        collapse,          // 空白と改行の続きを 1 つの空白にする(normal・nowrap)
        preserve_breaks,   // 改行は残し、行の中の空白の続きを 1 つにする(pre-line)
        preserve,          // どちらも残す(pre・pre-wrap)。タブは 8 字ごとの位置まで空ける
    };

    // 文字のスタイル(文字の要素の中身)。文字でない要素も計算済みのスタイルを持ち、受け継ぐ項目(字の大きさ・行の高さ・揃え・折り返し・
    // 空白の扱い・太さ・斜体・字の間・系統・縁取り・光彩)を子孫へ受け継ぐ(CSS と同じ。ui/style_sheet.h の is_inherited)
    struct text_content
    {
        float size = 16.0f;
        float line_height = 1.3f;
        text_align align = text_align::start;
        bool wrap = true;   // 親の幅で折り返す
        // 折り返さない行が入りきらなければ、終わりを「…」にする(CSS の text-overflow: ellipsis)。文字の要素に書き、
        // CSS と同じく overflow が visible でなく、折り返さないときだけ効く。受け継がない
        bool ellipsis = false;
        u32 line_clamp = 0;    // 0 でなければこの行数まで出し、続きがあれば最後の行の終わりを「…」にする(CSS の line-clamp)。受け継がない
        white_space_collapse collapse = white_space_collapse::collapse;   // .nui に書いた文字の空白と改行の扱い
        bool italic = false;           // 斜体(text_options::italic)
        float letter_spacing = 0.0f;   // 字の間に足す幅(論理ピクセル。text_options::letter_spacing)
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
