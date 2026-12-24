#pragma once

// ui::style_sheet: 名前の付いたスタイルの規則(CSS のクラスと状態の一部)。
//
// - 要素にはクラスの名前を付け(document::add_class() など)、状態(乗っている・押している・フォーカス・選んでいる…)を持つ。
//   hover / pressed / focus / focus-visible / focus-within は ui::interaction が付け、selected / disabled / checked などはゲームが付ける。
// - 規則は「セレクター」と「スタイルの差分」(style_patch。書いた項目だけを上書きする)。セレクターは
//   `.card`、`.card.big:hover`、`.panel:focus-visible`、`:disabled`、`.button:hover .label`(先祖の条件。空白で区切る)、
//   `.list > .row`(直接の親の条件。> で区切る)、`.row:not( .selected )`・`:not( :hover, .a )`(.クラス か :状態 を 1 つずつ)、
//   `:enabled`(= :not( :disabled ))、親の子の中の順番(`:first-child`・`:last-child`・`:only-child`・`:nth-child( 2n + 1 )`・
//   `:nth-last-child( odd )`。CSS と同じく、隠した要素も数える)。型・#id・属性・兄弟(+ ~)・擬似要素などは対応していない(知らせる)。
// - 要素のスタイル(CSS の重ねる順と同じ): C++ で書いたスタイル(document::create / edit_layout / edit_visual / set_text_content。
//   ブラウザーの既定に当たる)から始め、受け継ぐ文字の項目は親の値(C++ で既定と違う値を書いた項目は除く)。
//   合う規則を「レイヤー(style_layer。ウィジェット < アプリ)→ 詳しさ(クラスと状態の数の合計)→ シートの順 → 規則の順」に重ね(後が勝つ)、
//   インラインの style(markup の style="" = document::set_inline_style)を重ね、!important の宣言をレイヤーを逆にして重ねる
//   (インラインの !important が最後)。
// - 受け継ぐのは文字の項目(font-size・line-height・text-align・white-space・font-weight・font-family・text-outline・text-glow)と
//   文字の色・キャレットと選択範囲の色・カーソル・visibility。文字の項目は文字でない要素にも書け、子孫の文字の要素へ受け継ぐ。text-decoration は受け継がない。
//
// ファイル(.nss。parse_style_sheet())。CSS で書ける書き方は、できるだけ CSS と同じ意味で読む。CSS では書けるが nss では
// 対応していない物は、書き間違いと分けて「CSS では書けるが nss では対応していない: …」と知らせる(unsupported_prefix)。
//   /* コメント */ と // コメント(nss だけ)。$名前: 値; で変数(後の値の $名前 を置き換える。nss だけ)。
//   .card, .chip:hover { background: #ffffff10; border-radius: 10px; transition: background 0.12s ease-out; }
//   セレクターの並びの 1 つでも読めなければ規則ごと捨てる(CSS と同じ)。項目の名前と言葉は大文字小文字を区別しない。
//   値はどの項目も initial(既定の値)・inherit(親の値)・unset(受け継ぐ項目は inherit、ほかは initial)を書ける。最後の !important も書ける。
//   長さ: px(単位の無い数も px。nss だけ)、em(font-size では親の字の大きさ、ほかの項目では自分の字の大きさの倍)、
//   rem(ルートの要素の字の大きさの倍。無ければ rem_pixels)、vw / vh / vmin / vmax(画面の大きさの 1/100。論理ピクセル)、
//   割合(大きさの項目と font-size・line-height)。数・長さを書く所には式 calc() / min() / max() / clamp() も書ける(+ と - の前後は空ける。
//   割合を含められるのは width・height とその最小・最大、flex-basis、left など、translate。割合を含むものどうしの min・max と、
//   left など・translate の割合の min・max は読めない)。
//   項目:
//   レイアウト: display(flex / grid / none)、position(static / relative / absolute)、flex-direction、flex-wrap、flex-flow、flex
//   (none / auto / 伸び [縮み] [基準]。数 1 つなら基準は 0)、flex-grow、flex-shrink、flex-basis、justify-content、align-items、
//   align-self(この 2 つは baseline も。横に並べた子の文字の下を揃える)、align-content、justify-items、justify-self、place-items / place-content / place-self(縦 [横])、overflow・overflow-x・overflow-y
//   (visible / hidden / scroll / auto。auto は scroll と同じ: スクロールバーは溢れたときだけ描く。overflow は 1〜2 個: 横 縦)、scrollbar-gutter(auto / stable)、
//   width、height(auto / 12px / 50% / fit-content / min-content / max-content)、min-width、min-height(auto / 12px / 50%)、max-width、max-height(none / auto / 長さ)、
//   aspect-ratio(auto / 16 / 9 / 1.5。幅 ÷ 高さ。使われ方は style.h の layout_style::aspect_ratio)、
//   box-sizing(border-box だけ。大きさはいつも枠線と余白を含む)、padding、margin、inset(1〜4 個。CSS と同じ順。margin・inset は auto も)、
//   padding-left など・margin-left など(1 個)、left / top / right / bottom(auto・割合も。inset も同じ。absolute なら親の内側からの距離で、左右の両方を書き
//   大きさが auto なら伸ばす。relative なら並べた位置からずらす。static では使わない。style.h の layout_style::inset)、
//   gap(1〜2 個: 行 列)、row-gap、column-gap、grid-*(grid-template-columns など)。
//   見た目: background(none / 色 / グラデーション / [url( パス )] [位置 [/ 大きさ]] [繰り返し] [色])、
//   background-color、background-image(none / url( パス ) / グラデーション)、background-size(auto / cover / contain / 長さか割合 1〜2 個)、
//   グラデーションは linear-gradient( [角度 か to 辺 [辺],] 色 [位置 [位置]], 色, … )、radial-gradient( [circle / ellipse] [半径 1〜2 個 / closest-side など] [at 位置], … )、
//   conic-gradient( [from 角度] [at 位置], … )と、repeating- を付けて最初から最後の色までを繰り返すもの(位置は長さか割合。conic は角度か割合)、
//   background-position(object-position と同じ書き方。既定は左上)、background-repeat(repeat / repeat-x / repeat-y / no-repeat。1〜2 個)、
//   border-image(url( パス ) 切る位置 [fill] [/ 太さ] [埋め方])、border-image-source、border-image-slice(画像のピクセルの数か割合 1〜4 個と fill)、
//   border-image-width(長さか、border-width の何倍かの数。1〜4 個)、border-image-repeat(stretch / repeat / round。1〜2 個)、
//   url( パス ) は assets/ からのパス(読むのは呼ぶ側: app::ui_images。C++ で登録した名前も書ける)、border-radius(1〜4 個。画像の要素では画像の角も丸める)、
//   border・border-top など(太さ・線の種類・色を順不同で。どれも省ける。太さは長さか thin / medium / thick。線の種類は solid、
//   none / hidden は太さ 0、dashed などは solid で描く。線の種類を省いて太さを書いたら solid(nss だけ。CSS は描かない)、
//   色を省いたら色は変えない)、border-width・border-color・border-style(1〜4 個)、border-top-width など(辺ごと)、
//   box-shadow(none / [inset] x y [ぼかし [広げる]] 色。色は前でも後でもよい。, で並べる。前のものほど手前。inset は枠線の内側の影)、
//   backdrop-filter(none / blur( 長さ ) brightness( 倍率 ) saturate( 倍率 ) grayscale( 0〜1 ) を空白で並べる。後ろに見えるものを変える。
//   画面の UI だけ。style.h の visual_style::backdrop)、opacity(数か割合)、z-index(auto / 整数。兄弟の中の描く順。style.h の visual_style::z_index)、visibility(visible / hidden / collapse)、color、
//   caret-color(auto / 色。入力フィールドのキャレット。auto は文字の色)、selection-color(auto / 色。入力フィールドの選択範囲。nss だけ)、cursor(default / auto / pointer / text / move / *-resize /
//   not-allowed / none)、pointer-events(auto / none)、focusable、draggable(true / false。nss だけ)、
//   object-fit(fill / contain / cover / none / scale-down)、object-position(長さか割合か left / center / right と top / center / bottom。
//   1〜2 個)、transform(none / translate( x[, y] ) translateX( x ) translateY( y ) scale( s[, sy] ) scaleX( s ) scaleY( s ) rotate( 角度 ) を空白で並べる。
//   順は問わず、移動は足し、倍率は掛け、角度は足す。移動の割合は要素自身の大きさが基準)、translate / scale / rotate(CSS の個別の性質。transform と同じ合わせ方で合わせる)、
//   transform-origin(割合 か left / center / right と top / center / bottom。1〜2 個)。
//   文字(子孫の文字の要素へ受け継ぐ): font([斜体] [太さ] 大きさ[/行の高さ] 系統)、font-size、font-weight(1〜1000 / normal / bold)、
//   font-style(normal / italic / oblique)、letter-spacing(normal / 長さ。行の終わりには足さない)、
//   font-family(font_library の系統の名前。並びは最初の 1 つ)、line-height(倍率 / normal / 割合 / em / 長さ。どれも倍率にして受け継ぐ)、
//   text-align(start / center / end / left / right)、
//   white-space(normal / nowrap / pre / pre-wrap / pre-line。空白と改行の扱いは .nui に書いた文字だけ: C++ で渡した文字は書いたとおりに出す)、line-clamp(none / 行数。受け継がない。続きがあれば最後の行の終わりを「…」にし、高さもその行数にする)、
//   text-overflow(clip / ellipsis。受け継がない。文字の要素に white-space: nowrap; overflow: hidden と一緒に書く)、text-outline / text-glow(none / 太さ・半径 色。縁取り・光彩。nss だけ)、
//   text-decoration(none / underline / line-through / 両方)、text-decoration-color。
//   transition(none / [項目] [時間] [曲線] [遅れ], …。順は問わず、時間は 1 つ目が長さ・2 つ目が遅れ。項目を省くと all。
//   項目は all・background・border-color・border-width・color・opacity・border-radius・box-shadow・backdrop-filter・transform・translate・scale・rotate と
//   辺ごとの枠線、width・height(auto や中身の大きさとの間も)、min-width など・padding・margin・inset・left など・gap・flex・flex-grow・flex-basis
//   (数どうしの間だけ)。動かせない・知らない項目の組はその組だけ捨てる。曲線は linear / ease / ease-in / ease-out / ease-in-out / cubic-bezier())、
//   animation(none / 名前 時間 [曲線] [遅れ] [回数 / infinite] [normal / alternate] [none / forwards / backwards / both], …)。
//   @keyframes 名前 { from { … } 50% { … } to { … } }(0%〜100%。「0%, 100% { … }」のように並べてもよい。同じ名前を
//   また書くと前のものを置き換える。項目は動かせるものだけ。!important の宣言は使わない)。
//   @font-face { font-family: 系統; src: "fonts/Title.ttf"; }(src は url( … ) でもよい。並びは最初の 1 つ。src は assets/ からのパス。
//   読むのは呼ぶ側: app::ui_font_faces。style_sheet::font_faces())。
//   色: #rgb、#rgba、#rrggbb、#rrggbbaa、rgb() / rgba()(カンマか空白区切り、/ 不透明度、割合も)、hsl() / hsla()、transparent、名前の色(148 個)。
//
// - トランジション: 規則に transition( 項目, 秒, 曲線 ) を書くと、その項目が変わったときに時間をかけて変える
//   (document::update() の delta_time で進む)。変えられるのは色(背景・枠線・文字)、不透明度、角の半径、枠線の太さ、影、後ろのぼかし、変形、
//   大きさ・余白・位置(動いている間は毎フレーム並べ直す)。
//   いちばん詳しい規則の transition が使われる(CSS と同じく、まとめて上書き)。途中で戻ると今の値から戻る。
//   要素を作って初めてのスタイルでは動かさない。
// - キーフレームのアニメーション: 規則に animation を書くと、その名前が付いたとき(要素を作ったときも)に始まり、名前が外れたら
//   止まって元のスタイルに戻る。動かせるのはトランジションと同じ項目(枠線の太さ・大きさ・余白・位置は除く)。動いている値はスタイルとトランジションの
//   上に重ね、描くとき・当たり判定に使う(document::visual() は重ねる前のスタイル。並べ直さない)。

#include "ne/core/types.h"
#include "ne/ui/style.h"

#include <array>
#include <bit>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ne::ui
{
    // 状態(ビット)
    using state_flags = u32;
    namespace state_bit
    {
        inline constexpr state_flags hover = 1u << 0;           // ポインタが乗っている(子孫に乗っていても立つ)
        inline constexpr state_flags pressed = 1u << 1;         // 押している(子孫を押していても立つ。CSS の :active)
        inline constexpr state_flags focus = 1u << 2;           // フォーカスがある
        inline constexpr state_flags focus_visible = 1u << 3;   // キーボード・ゲームパッドで移したフォーカス(枠を見せる)
        inline constexpr state_flags selected = 1u << 4;
        inline constexpr state_flags checked = 1u << 5;
        inline constexpr state_flags disabled = 1u << 6;
        inline constexpr state_flags invalid = 1u << 7;
        // ゲームが自由に使う状態(セレクターでは :state0 〜 :state7)
        constexpr state_flags custom( u32 index ) noexcept { return 1u << ( 8 + ( index & 7 ) ); }
        inline constexpr state_flags focus_within = 1u << 16;   // 自分か子孫にフォーカスがある
    }

    // セレクターの状態の名前(hover、pressed / active、focus、focus-visible、focus-within、selected、checked、disabled、invalid、state0〜7)
    std::optional<state_flags> state_from_name( std::string_view name ) noexcept;

    // クラスの名前を番号にする(プロセスで共通。同じ名前は同じ番号。どのスレッドからでもよい)
    u32 class_id( std::string_view name );
    std::string class_name( u32 id );

    // トランジションの速さの曲線(CSS の cubic-bezier)
    struct easing
    {
        float x1 = 0.25f;
        float y1 = 0.1f;
        float x2 = 0.25f;
        float y2 = 1.0f;

        static constexpr easing linear() noexcept { return { 0.0f, 0.0f, 1.0f, 1.0f }; }
        static constexpr easing ease() noexcept { return { 0.25f, 0.1f, 0.25f, 1.0f }; }
        static constexpr easing ease_in() noexcept { return { 0.42f, 0.0f, 1.0f, 1.0f }; }
        static constexpr easing ease_out() noexcept { return { 0.0f, 0.0f, 0.58f, 1.0f }; }
        static constexpr easing ease_in_out() noexcept { return { 0.42f, 0.0f, 0.58f, 1.0f }; }
        static constexpr easing cubic_bezier( float p1x, float p1y, float p2x, float p2y ) noexcept { return { p1x, p1y, p2x, p2y }; }

        // 進み具合 t(0〜1)の値
        float operator()( float t ) const noexcept;
        friend bool operator==( const easing&, const easing& ) = default;
    };

    // スタイルの項目(名前, スタイルの中の場所)。場所は重ならない: 辺をまとめて書くもの(padding・margin・border など)は項目にせず、
    // style_patch の関数と .nss の宣言が辺ごとの項目を書く
#define NE_UI_LAYOUT_PROPERTIES( X )                                                                                   \
    X( display, display )                                                                                              \
    X( position, position )                                                                                            \
    X( direction, direction )                                                                                          \
    X( wrap, wrap )                                                                                                    \
    X( justify_content, justify_content )                                                                              \
    X( align_items, align_items )                                                                                      \
    X( align_self, align_self )                                                                                        \
    X( overflow_x, overflow.x )                                                                                        \
    X( overflow_y, overflow.y )                                                                                        \
    X( scrollbar_gutter, scrollbar_gutter )                                                                            \
    X( flex_grow, flex_grow )                                                                                          \
    X( flex_shrink, flex_shrink )                                                                                      \
    X( flex_basis, flex_basis )                                                                                        \
    X( width, width )                                                                                                  \
    X( height, height )                                                                                                \
    X( min_width, min_width )                                                                                          \
    X( min_height, min_height )                                                                                        \
    X( max_width, max_width )                                                                                          \
    X( max_height, max_height )                                                                                        \
    X( aspect_ratio, aspect_ratio )                                                                                    \
    X( padding_left, padding.left )                                                                                    \
    X( padding_top, padding.top )                                                                                      \
    X( padding_right, padding.right )                                                                                  \
    X( padding_bottom, padding.bottom )                                                                                \
    X( margin_left, margin.left )                                                                                      \
    X( margin_top, margin.top )                                                                                        \
    X( margin_right, margin.right )                                                                                    \
    X( margin_bottom, margin.bottom )                                                                                  \
    X( margin_left_auto, margin_auto.left )                                                                            \
    X( margin_top_auto, margin_auto.top )                                                                              \
    X( margin_right_auto, margin_auto.right )                                                                          \
    X( margin_bottom_auto, margin_auto.bottom )                                                                        \
    X( column_gap, gap.x )                                                                                             \
    X( row_gap, gap.y )                                                                                                \
    X( left, inset.left )                                                                                              \
    X( top, inset.top )                                                                                                \
    X( right, inset.right )                                                                                            \
    X( bottom, inset.bottom )                                                                                          \
    X( left_specified, inset_specified.left )                                                                          \
    X( top_specified, inset_specified.top )                                                                            \
    X( right_specified, inset_specified.right )                                                                        \
    X( bottom_specified, inset_specified.bottom )                                                                      \
    X( align_content, align_content )                                                                                  \
    X( justify_items, justify_items )                                                                                  \
    X( justify_self, justify_self )                                                                                    \
    X( grid_template_columns, grid_columns )                                                                           \
    X( grid_template_rows, grid_rows )                                                                                 \
    X( grid_auto_columns, grid_auto_columns )                                                                          \
    X( grid_auto_rows, grid_auto_rows )                                                                                \
    X( grid_auto_flow, grid_auto_flow )                                                                                \
    X( grid_column, grid_column )                                                                                      \
    X( grid_row, grid_row )

#define NE_UI_VISUAL_PROPERTIES( X )                                                                                   \
    X( background, background.fill )                                                                                   \
    X( gradient, background.gradient )                                                                                 \
    X( radius, background.radius )                                                                                     \
    X( background_image, background_image.image )                                                                      \
    X( background_size, background_image.size )                                                                        \
    X( background_position, background_image.position )                                                                \
    X( background_repeat, background_image.repeat )                                                                    \
    X( border_image_source, border_image.image )                                                                       \
    X( border_image_slice, border_image.slice )                                                                        \
    X( border_image_fill, border_image.fill )                                                                          \
    X( border_image_width, border_image.width )                                                                        \
    X( border_image_repeat, border_image.repeat )                                                                      \
    X( border_top_width, background.border.top.width )                                                                 \
    X( border_right_width, background.border.right.width )                                                             \
    X( border_bottom_width, background.border.bottom.width )                                                           \
    X( border_left_width, background.border.left.width )                                                               \
    X( border_top_color, background.border.top.fill )                                                                  \
    X( border_right_color, background.border.right.fill )                                                              \
    X( border_bottom_color, background.border.bottom.fill )                                                            \
    X( border_left_color, background.border.left.fill )                                                                \
    X( shadow, shadows )                                                                                               \
    X( backdrop_filter, backdrop )                                                                                     \
    X( opacity, opacity )                                                                                              \
    X( z_index, z_index )                                                                                              \
    X( text_color, text_color )                                                                                        \
    X( caret_color, caret_color )                                                                                      \
    X( selection_color, selection_color )                                                                              \
    X( hit_testable, hit_testable )                                                                                    \
    X( focusable, focusable )                                                                                          \
    X( draggable, draggable )                                                                                          \
    X( cursor, cursor )                                                                                                \
    X( scrollbar, scrollbar )                                                                                          \
    X( transform, transform )                                                                                          \
    X( translate, individual_transform.translate )                                                                     \
    X( scale, individual_transform.scale )                                                                             \
    X( rotate, individual_transform.rotate )                                                                           \
    X( transform_origin, transform_origin )                                                                            \
    X( visible, visible )                                                                                              \
    X( object_fit, object_fit )                                                                                        \
    X( object_position, object_position )

#define NE_UI_TEXT_PROPERTIES( X )                                                                                     \
    X( font_size, size )                                                                                               \
    X( line_height, line_height )                                                                                      \
    X( text_align, align )                                                                                             \
    X( text_wrap, wrap )                                                                                               \
    X( text_overflow, ellipsis )                                                                                       \
    X( white_space_collapse, collapse )                                                                                \
    X( line_clamp, line_clamp )                                                                                        \
    X( font_style, italic )                                                                                            \
    X( letter_spacing, letter_spacing )                                                                                \
    X( font_weight, weight )                                                                                           \
    X( font_family, family )                                                                                           \
    X( text_outline, style.outline )                                                                                   \
    X( text_outline_width, style.outline_width )                                                                       \
    X( text_glow, style.glow )                                                                                         \
    X( text_glow_radius, style.glow_radius )                                                                           \
    X( text_underline, style.underline )                                                                               \
    X( text_strikeout, style.strikeout )                                                                               \
    X( text_decoration_color, style.decoration )

    enum class style_property : u8
    {
#define NE_UI_PROPERTY_ENUM( name, path ) name,
        NE_UI_LAYOUT_PROPERTIES( NE_UI_PROPERTY_ENUM ) NE_UI_VISUAL_PROPERTIES( NE_UI_PROPERTY_ENUM ) NE_UI_TEXT_PROPERTIES( NE_UI_PROPERTY_ENUM )
#undef NE_UI_PROPERTY_ENUM
        count
    };
    inline constexpr std::size_t style_property_count = static_cast<std::size_t>( style_property::count );
    std::string_view style_property_name( style_property p ) noexcept;   // C++ の項目の名前(flex_shrink など。知らせに使う)

    // style_property の集合(スタイルの差分が書いた項目)。for_each() は入っている項目だけを番号の順に回る
    class style_property_set
    {
    public:
        void insert( style_property p ) noexcept { m_words[ word_of( p ) ] |= bit_of( p ); }
        bool contains( style_property p ) const noexcept { return ( m_words[ word_of( p ) ] & bit_of( p ) ) != 0; }
        bool empty() const noexcept
        {
            for( const u64 word : m_words )
            {
                if( word != 0 )
                {
                    return false;
                }
            }
            return true;
        }
        style_property_set& operator|=( const style_property_set& other ) noexcept
        {
            for( std::size_t i = 0; i < word_count; ++i )
            {
                m_words[ i ] |= other.m_words[ i ];
            }
            return *this;
        }
        style_property_set& operator&=( const style_property_set& other ) noexcept
        {
            for( std::size_t i = 0; i < word_count; ++i )
            {
                m_words[ i ] &= other.m_words[ i ];
            }
            return *this;
        }
        // other の項目を除く
        style_property_set& operator-=( const style_property_set& other ) noexcept
        {
            for( std::size_t i = 0; i < word_count; ++i )
            {
                m_words[ i ] &= ~other.m_words[ i ];
            }
            return *this;
        }
        friend style_property_set operator&( style_property_set a, const style_property_set& b ) noexcept { return a &= b; }
        friend style_property_set operator-( style_property_set a, const style_property_set& b ) noexcept { return a -= b; }
        friend bool operator==( const style_property_set&, const style_property_set& ) = default;

        template <class F>
        void for_each( F&& f ) const
        {
            for( std::size_t i = 0; i < word_count; ++i )
            {
                for( u64 word = m_words[ i ]; word != 0; word &= word - 1 )
                {
                    f( static_cast<style_property>( i * 64 + static_cast<std::size_t>( std::countr_zero( word ) ) ) );
                }
            }
        }

    private:
        static constexpr std::size_t word_count = ( style_property_count + 63 ) / 64;
        static constexpr std::size_t word_of( style_property p ) noexcept { return static_cast<std::size_t>( p ) / 64; }
        static constexpr u64 bit_of( style_property p ) noexcept { return u64{ 1 } << ( static_cast<std::size_t>( p ) % 64 ); }

        std::array<u64, word_count> m_words = {};
    };

    constexpr bool is_border_width( style_property p ) noexcept
    {
        return p == style_property::border_top_width || p == style_property::border_right_width || p == style_property::border_bottom_width ||
               p == style_property::border_left_width;
    }
    constexpr bool is_border_color( style_property p ) noexcept
    {
        return p == style_property::border_top_color || p == style_property::border_right_color || p == style_property::border_bottom_color ||
               p == style_property::border_left_color;
    }

    // 変形の項目(transform と個別の translate / scale / rotate)
    constexpr bool is_transform( style_property p ) noexcept
    {
        return p == style_property::transform || p == style_property::translate || p == style_property::scale || p == style_property::rotate;
    }

    // トランジションで動かせる、レイアウトの項目(動いている間は毎フレーム並べ直す)
    constexpr bool is_animatable_layout( style_property p ) noexcept
    {
        switch( p )
        {
        case style_property::width:
        case style_property::height:
        case style_property::min_width:
        case style_property::min_height:
        case style_property::max_width:
        case style_property::max_height:
        case style_property::flex_grow:
        case style_property::flex_basis:
        case style_property::padding_left:
        case style_property::padding_top:
        case style_property::padding_right:
        case style_property::padding_bottom:
        case style_property::margin_left:
        case style_property::margin_top:
        case style_property::margin_right:
        case style_property::margin_bottom:
        case style_property::column_gap:
        case style_property::row_gap:
        case style_property::left:
        case style_property::top:
        case style_property::right:
        case style_property::bottom: return true;
        default: return false;
        }
    }

    // トランジションで時間をかけて変えられる項目か。
    // width・height は auto や中身の大きさ・割合との間も動く: 始めるときに行き先の並びを 1 度求め、そのときの大きさ(px)まで動かし、
    // 着いたら書いた値にする(途中で中身や画面の大きさが変わった分は、着いたときに合う)。
    // ほかの大きさ・余白・位置は、数どうし(px と割合)だけ動く(auto・none・min() などとの間はすぐに変わる)
    constexpr bool is_animatable( style_property p ) noexcept
    {
        return is_animatable_layout( p ) || p == style_property::background || is_border_color( p ) || p == style_property::text_color || p == style_property::opacity ||
               p == style_property::radius || is_border_width( p ) || p == style_property::shadow || p == style_property::backdrop_filter || is_transform( p );
    }

    // キーフレームのアニメーションで動かせる項目(トランジションと同じ。枠線の太さや大きさなど、レイアウトに効くものは除く)
    constexpr bool is_keyframe_animatable( style_property p ) noexcept
    {
        return is_animatable( p ) && !is_border_width( p ) && !is_animatable_layout( p );
    }

    // CSS で受け継ぐ項目(書かなければ親の値)。文字の項目はスタイルの計算で親の text_content からコピーする。
    // 文字の色・キャレットと選択範囲の色・カーソル・visibility は「無し」(std::nullopt)が先祖のものを使う(描くとき・当たり判定で先祖をたどる)
    constexpr bool is_inherited( style_property p ) noexcept
    {
        switch( p )
        {
        case style_property::font_size:
        case style_property::line_height:
        case style_property::text_align:
        case style_property::text_wrap:
        case style_property::white_space_collapse:
        case style_property::font_style:
        case style_property::letter_spacing:
        case style_property::font_weight:
        case style_property::font_family:
        case style_property::text_outline:
        case style_property::text_outline_width:
        case style_property::text_glow:
        case style_property::text_glow_radius:
        case style_property::text_color:
        case style_property::caret_color:
        case style_property::selection_color:
        case style_property::cursor:
        case style_property::visible: return true;
        default: return false;
        }
    }

    // キーフレームのアニメーションの終わった後・始まる前に値を残すか(CSS の animation-fill-mode)
    enum class animation_fill : u8
    {
        none,
        forwards,    // 終わった後も最後のキーフレームの値を残す
        backwards,   // 始まるまでの遅れの間も、最初のキーフレームの値にする
        both,
    };

    // キーフレームのアニメーション(CSS の animation)。name は style_sheet::keyframes の名前
    struct animation_spec
    {
        std::string name;
        float duration = 0.0f;   // 1 回の長さ(秒)
        float delay = 0.0f;
        ui::easing curve = ui::easing::ease();   // 速さの曲線(キーフレームの間ごとに掛ける。CSS と同じ)
        float iterations = 1.0f;                 // 回数(小数も。std::numeric_limits<float>::infinity() なら続ける)
        bool alternate = false;                  // 往復する(偶数回目は逆向きに進む)
        animation_fill fill = animation_fill::none;
        friend bool operator==( const animation_spec&, const animation_spec& ) = default;
    };

    struct transition_spec
    {
        style_property property = style_property::count;   // 時間をかけて変える項目(count なら変えられる項目すべて)
        float duration = 0.0f;                             // 長さ(秒)
        float delay = 0.0f;
        ui::easing curve = ui::easing::ease();
    };

    // 長さの rem の 1 つ分の既定(論理ピクセル)。ルートの要素に font-size が無いときの CSS のルートの字の大きさ(text_content::size の既定)
    inline constexpr float rem_pixels = 16.0f;

    // 規則を重ねるときの親のスタイルと字の大きさ(inherit と em・rem の基準。document がスタイルの計算で渡す)
    struct style_context
    {
        const layout_style* parent_layout = nullptr;   // 親の計算済みのスタイル(ルートなら無く、inherit は既定の値)
        const visual_style* parent_visual = nullptr;
        const text_content* parent_text = nullptr;
        float parent_font_size = rem_pixels;   // font-size の em と % の基準(親の字の大きさ)
        float font_size = rem_pixels;          // em の基準(自分の字の大きさ。ピクセル)
        float root_font_size = rem_pixels;     // rem の基準(ルートの要素の字の大きさ。ピクセル)
        glm::vec2 viewport = glm::vec2( 0.0f );   // vw・vh の基準(画面の大きさ。論理ピクセル)
    };

    // 受け継ぐ文字の項目(is_inherited)を parent から text へコピーする(要素のスタイルの計算の始まり)
    void inherit_text( const text_content& parent, text_content& text ) noexcept;
    // 受け継ぐ文字の項目がどれも同じか(違えば子のスタイルを計算し直す)
    bool same_inherited_text( const text_content& a, const text_content& b ) noexcept;

    // C++ で書いたスタイル(document::create・edit_layout・set_text_content など)は、規則の下の既定(CSS のブラウザーの既定に当たる)。
    // 規則が書いた項目は規則の値になる。骨組みと動かす値は C++、見た目はクラスで書き、同じ項目を両方で書かない

    // 2 つのスタイルで値の違う項目(text のどちらかが nullptr なら文字の項目は比べない)
    style_property_set differing_properties( const layout_style& layout_a, const visual_style& visual_a, const text_content* text_a,
                                             const layout_style& layout_b, const visual_style& visual_b, const text_content* text_b );
    // 受け継ぐ文字の項目(is_inherited)
    const style_property_set& inherited_text_properties() noexcept;
    // C++ で書いた文字のスタイルのうち、既定と違う受け継ぐ項目(親から受け継がず、この値を使う。CSS のブラウザーの既定が受け継ぎより強いのと同じ)
    style_property_set written_text_properties( const text_content& base_text );
    // properties の文字の項目を base_text から text へコピーする
    void apply_text_properties( const style_property_set& properties, const text_content& base_text, text_content& text );

    // スタイルの差分(書いた項目だけを上書きする)。sheet.rule( ".card:hover" ).background( c ).radius( r ) のように続けて書く
    class style_patch
    {
    public:
#define NE_UI_PATCH_SETTER( group, type, name, path )                                                                  \
    style_patch& name( const std::remove_cvref_t<decltype( std::declval<type&>().path )>& value )                     \
    {                                                                                                                  \
        m_##group.path = value;                                                                                        \
        m_set.insert( style_property::name );                                                                          \
        return *this;                                                                                                  \
    }
#define NE_UI_LAYOUT_SETTER( name, path ) NE_UI_PATCH_SETTER( layout, layout_style, name, path )
#define NE_UI_VISUAL_SETTER( name, path ) NE_UI_PATCH_SETTER( visual, visual_style, name, path )
#define NE_UI_TEXT_SETTER( name, path ) NE_UI_PATCH_SETTER( text, text_content, name, path )
        NE_UI_LAYOUT_PROPERTIES( NE_UI_LAYOUT_SETTER )
        NE_UI_VISUAL_PROPERTIES( NE_UI_VISUAL_SETTER )
        NE_UI_TEXT_PROPERTIES( NE_UI_TEXT_SETTER )
#undef NE_UI_LAYOUT_SETTER
#undef NE_UI_VISUAL_SETTER
#undef NE_UI_TEXT_SETTER
#undef NE_UI_PATCH_SETTER

        // 余白・位置の 4 辺まとめて(CSS の padding / margin / inset)。margin_auto と inset_specified は辺のマーク
        style_patch& padding( const edges& e ) { return padding_left( e.left ).padding_top( e.top ).padding_right( e.right ).padding_bottom( e.bottom ); }
        style_patch& margin( const edges& e ) { return margin_left( e.left ).margin_top( e.top ).margin_right( e.right ).margin_bottom( e.bottom ); }
        style_patch& margin_auto( const edge_flags& e )
        {
            return margin_left_auto( e.left ).margin_top_auto( e.top ).margin_right_auto( e.right ).margin_bottom_auto( e.bottom );
        }
        style_patch& inset( const offset_edges& e ) { return left( e.left ).top( e.top ).right( e.right ).bottom( e.bottom ); }
        style_patch& inset_specified( const edge_flags& e )
        {
            return left_specified( e.left ).top_specified( e.top ).right_specified( e.right ).bottom_specified( e.bottom );
        }
        // 枠線の 4 辺まとめて(CSS の border-width / border-color / border)
        style_patch& border_width( float w ) { return border_top_width( w ).border_right_width( w ).border_bottom_width( w ).border_left_width( w ); }
        style_patch& overflow( overflow_axes o ) { return overflow_x( o.x ).overflow_y( o.y ); }   // 横と縦をまとめて(CSS の overflow)
        // 子の間隔(x: 列の間、y: 行の間。CSS の column-gap と row-gap)
        style_patch& gap( glm::vec2 g ) { return column_gap( g.x ).row_gap( g.y ); }
        style_patch& border_color( const color& c ) { return border_top_color( c ).border_right_color( c ).border_bottom_color( c ).border_left_color( c ); }
        style_patch& border( float w, const color& c ) { return border_width( w ).border_color( c ); }

        // トランジション(続けて書くと足す)。transition_all は変えられる項目すべて。no_transition は消す(動かさない)
        style_patch& transition( style_property property, float duration, easing curve = easing::ease(), float delay = 0.0f );
        style_patch& transition_all( float duration, easing curve = easing::ease(), float delay = 0.0f );
        style_patch& no_transition();
        bool has_transitions() const noexcept { return m_transitions_set; }
        std::span<const transition_spec> transitions() const noexcept { return m_transitions; }

        // キーフレームのアニメーション(続けて書くと足す。同じ項目なら後のものが勝つ)。no_animation は消す(止める)。
        // トランジションと同じく、いちばん詳しい規則のものをまとめて使う
        style_patch& animation( animation_spec spec );
        style_patch& no_animation();
        bool has_animations() const noexcept { return m_animations_set; }
        std::span<const animation_spec> animations() const noexcept { return m_animations; }

        bool has( style_property p ) const noexcept { return m_set.contains( p ); }
        const style_property_set& properties() const noexcept { return m_set; }   // 書いた項目の集合
        bool empty() const noexcept { return m_set.empty(); }

        // which の項目を既定の値(layout_style・visual_style・text_content を作ったときの値)にする(CSS の initial)
        style_patch& reset( const style_property_set& which );
        // which の項目を親の計算済みの値にする(CSS の inherit。重ねるときに style_context の親からコピーする。親が無ければ既定の値)。
        // 文字の色・キャレットと選択範囲の色・カーソル・visibility は「無し」にする(先祖のものを使う)
        style_patch& inherit( const style_property_set& which );
        const style_property_set& inherited_properties() const noexcept { return m_inherit; }
        // 受け継がない項目を inherit で書いた(親のスタイルが変わったら計算し直す)
        bool inherits_from_parent() const noexcept;
        // 書いた画像の名前(background-image と border-image-source)を out の後ろに足す
        void append_images( std::vector<image_name>& out ) const;

        // 字の大きさか画面の大きさに依る宣言(em・rem・font-size の %・line-height の長さ・vw・vh。.nss を読むときに足される)。
        // 重ねるとき(style_context があるとき)に、そのときの大きさで読み直して上書きする。viewport は vw・vh を使ったか
        void add_context_relative( std::string_view name, std::string_view value, bool viewport );
        bool has_context_relative() const noexcept { return !m_context_relative.empty(); }

        bool uses_viewport() const noexcept;   // vw・vh を使った宣言がある(画面の大きさが変わったら計算し直す)

        // !important(CSS): 今書いてある項目・トランジション・アニメーションを、重ねるときの後の段(important)に回す。
        // merge() では important の項目を important でない項目で上書きしない(同じ規則の中でも CSS と同じく勝つ)
        style_patch& make_important();
        const style_property_set& important_properties() const noexcept { return m_important; }
        bool has_important() const noexcept { return !m_important.empty() || m_transitions_important || m_animations_important; }
        bool transitions_important() const noexcept { return m_transitions_important; }
        bool animations_important() const noexcept { return m_animations_important; }

        // 書いた項目をスタイルに上書きする(nullptr の text には文字の項目を書かない)。context が無ければ inherit は既定の値、
        // 字の大きさに依る値は rem_pixels を基準にしたもの、vw・vh は 0
        void apply( layout_style& layout, visual_style& visual, text_content* text, const style_context* context = nullptr ) const;
        // 重ねる段の片方だけを上書きする(important なら !important の項目だけ、そうでなければほかの項目だけ)
        void apply( layout_style& layout, visual_style& visual, text_content* text, bool important, const style_context* context = nullptr ) const;
        // other の書いた項目で上書きする
        void merge( const style_patch& other );

    private:
        // 字の大きさか画面の大きさに依る宣言(重ねるときに読み直す)。properties はこの宣言がまだ所有者の項目(後の宣言が上書きした項目を除く)
        struct context_relative_declaration
        {
            std::string name;
            std::string value;
            style_property_set properties;
            bool important = false;
            bool viewport = false;   // vw・vh を使った
        };

        void copy( const style_property_set& which, layout_style& layout, visual_style& visual, text_content* text,
                   const style_context* context ) const;
        void apply_context_relative( bool important, layout_style& layout, visual_style& visual, text_content* text, const style_context& context ) const;
        void take( const style_property_set& which );   // which の所有者を後の宣言に替える(前の、大きさに依る宣言から外す)

        layout_style m_layout;
        visual_style m_visual;
        text_content m_text;
        style_property_set m_set;
        style_property_set m_important;
        style_property_set m_inherit;   // m_set のうち、親からコピーする項目
        std::vector<context_relative_declaration> m_context_relative;
        std::vector<transition_spec> m_transitions;
        bool m_transitions_set = false;
        bool m_transitions_important = false;
        std::vector<animation_spec> m_animations;
        bool m_animations_set = false;
        bool m_animations_important = false;
    };

    // 名前の付いたキーフレームの並び(CSS の @keyframes)。各キーフレームは動かせる項目(is_keyframe_animatable)の差分で、
    // ほかの項目は使わない。0 と 1 のキーフレームが無ければ、そこは要素のスタイルの値
    class keyframes
    {
    public:
        struct frame
        {
            float offset = 0.0f;   // キーフレームの位置(0〜1)
            style_patch patch;
        };

        explicit keyframes( std::string keyframes_name ) : m_name( std::move( keyframes_name ) ) {}
        // offset(0〜1)のキーフレーム(同じ位置なら同じもの。参照は keyframes が生きている間使える)
        style_patch& at( float offset );
        void clear();

        const std::string& name() const noexcept { return m_name; }
        std::size_t size() const noexcept { return m_order.size(); }
        const frame& operator[]( std::size_t i ) const noexcept { return m_frames[ m_order[ i ] ]; }   // i 番目のキーフレーム(offset の順)

    private:
        std::string m_name;
        std::deque<frame> m_frames;
        std::vector<u32> m_order;
    };

    // セレクター: 左が先祖の条件、右が対象の要素の条件
    // 親の子の中の順番の条件(:first-child・:nth-child() など): step × n + offset 番目(n は 0 以上。番号は 1 から)
    struct child_order
    {
        enum class origin : u8
        {
            first,   // 最初の子から数える
            last,    // 最後の子から数える
            only,    // 子が 1 つだけ(step と offset は使わない)
        };
        origin from = origin::first;
        int step = 0;
        int offset = 1;

        // number は最初の子を 1 とした番号、count は子の数
        bool matches( u32 number, u32 count ) const noexcept;
        friend bool operator==( const child_order&, const child_order& ) = default;
    };

    struct selector
    {
        struct part
        {
            std::vector<u32> classes;
            state_flags states = 0;
            std::vector<u32> excluded_classes;   // :not( .a ) で書いたクラス(どれも付いていないこと)
            state_flags excluded_states = 0;     // :not( :hover ) と :enabled の状態(どれも無いこと)
            std::vector<child_order> orders;            // 順番の条件(すべてに合うこと)
            std::vector<child_order> excluded_orders;   // :not( :first-child ) などの順番の条件(どれにも合わないこと)
            bool ordered() const noexcept { return !orders.empty() || !excluded_orders.empty(); }
            bool direct = false;   // 右の部分の要素の親そのもの(> で区切った)。false なら先祖のどれか
        };
        std::vector<part> parts;
        u32 specificity = 0;   // クラスと状態と順番の条件(:not() は中の 1 つ、:enabled は 1)の数の合計
    };

    // 規則のセレクターが要素のどの状態・クラスに依るか。状態・クラスが変わったとき、スタイルを計算し直す範囲を document が決める
    // (変わった要素だけ・子まで・子孫すべて)。style_sheet が規則を足すたびに書き足す
    struct style_dependencies
    {
        state_flags target_states = 0;       // 対象の要素の条件にある状態(変わった要素のスタイルが変わる)
        state_flags parent_states = 0;       // 対象のすぐ左の > の条件にある状態(子のスタイルが変わる)
        state_flags ancestor_states = 0;     // それより左の先祖の条件にある状態(子孫のスタイルが変わる)
        std::vector<u32> ancestor_classes;   // 先祖の条件にあるクラス(番号の順。変わったら子孫のスタイルが変わる)
        bool ancestor_conditions = false;    // 先祖の条件のある規則がある(親が変わると合い方が変わる)
        bool target_orders = false;          // 対象の条件に順番がある(子の並びが変わったら、その親の子のスタイルが変わる)
        bool ancestor_orders = false;        // 先祖の条件に順番がある(子の並びが変わったら、その親の子孫のスタイルが変わる)

        void add( const selector& s );
        bool has_ancestor_class( u32 id ) const noexcept;
    };

    // セレクターの文字列を読む(読めなければ空。error に理由を書く)
    std::optional<selector> parse_selector( std::string_view text, std::string* error = nullptr );

    class style_sheet;

    // スタイルシートの文字列(CSS の一部。ne/ui/style_sheet.h の下の説明)を読んで sheet に規則を足す。
    // 書き間違いは「ファイル名:行: 理由」をログに出し、その宣言(セレクターが読めなければその規則)だけを飛ばす
    struct style_parse_result
    {
        u32 rules = 0;
        u32 errors = 0;        // 知らせの数(messages の数。unsupported も含む)
        u32 unsupported = 0;   // そのうち「CSS では書けるが nss では対応していない」もの
        std::vector<std::string> messages;   // 書き間違いのメッセージ(ログに出したものと同じ)
    };

    // CSS では正しいが nss が対応していない書き方の知らせのマーク(書き間違いの知らせと分ける。知らせの文の中にある)
    inline constexpr std::string_view unsupported_prefix = "CSS では書けるが nss では対応していない: ";
    inline bool is_unsupported_message( std::string_view message ) noexcept { return message.find( unsupported_prefix ) != std::string_view::npos; }
    style_parse_result parse_style_sheet( std::string_view text, style_sheet& sheet, std::string_view file_name = "<style>" );
    // 「項目: 値; …」(.nss の { } の中と同じ書き方。変数は使えない)を patch に書く。transition と animation は書けない。
    // 読めなかった宣言の理由を返す(読めた宣言は書く)
    std::vector<std::string> parse_style_declarations( std::string_view text, style_patch& patch );
    // 色の書き方(.nss と同じ。#rgb、#rrggbbaa、rgb()、rgba()、transparent、white、black)を読む
    std::optional<color> parse_style_color( std::string_view text ) noexcept;

    // 書ける項目と、その値の種類(エディタの入力の助け: 選択肢・ドラッグで増減・色の見本)
    enum class style_value_kind : u8
    {
        keyword,   // 決まった言葉の 1 つ(keywords。true / false も)
        length,    // 長さ(12px・50%。いくつか並ぶもの・auto も。増減するのは最初の数)
        number,    // 単位の無い数(flex-grow・opacity など)
        color,     // 色
        other,     // まとめて書くもの(border・transition など)
    };
    struct style_property_info
    {
        std::string_view name;
        style_value_kind kind = style_value_kind::other;
        std::span<const std::string_view> keywords;   // kind が keyword のとき(同じ意味の別名も入る)
    };
    std::span<const style_property_info> style_properties() noexcept;             // スタイルの項目の情報の一覧(読み方の表の順)
    const style_property_info* find_style_property( std::string_view name ) noexcept;   // CSS の名前の項目の情報(無ければ nullptr)

    // document に重ねるスタイルシートのレイヤー(ウィジェットの既定 → アプリ)。詳しさより先に比べ、後のレイヤーが勝つ(CSS の @layer と同じ。
    // !important の宣言は逆に前のレイヤーが勝つ)
    enum class style_layer : u8
    {
        component,     // ウィジェット(context_menu、menu_bar、title_bar、immediate)の組み込みの見た目
        application,   // アプリの規則(.nss のファイルなど)
    };

    // @font-face(フォントの系統と、そのフォントのファイル)
    struct font_face
    {
        std::string family;
        std::string source;   // フォントのファイルのパス(assets/ から)
        u32 line = 0;
        friend bool operator==( const font_face&, const font_face& ) = default;
    };

    class style_sheet final : non_copyable
    {
    public:
        struct rule_entry
        {
            ui::selector selector;
            style_patch patch;
            u32 order = 0;        // 足した順(詳しさが同じなら後が勝つ)
            std::string text;     // セレクターの文字列(知らせに使う)
            std::string origin;   // 規則を書いた所(「ファイル名:行」。C++ で足した規則は空)
        };

        // 規則を足して、スタイルの差分を返す(参照は style_sheet が生きている間ずっと使える)。
        // セレクターが読めなければログに出し、どの要素にも合わない規則を返す。origin は書いた所(知らせに使う)
        style_patch& rule( std::string_view selector, std::string_view origin = {} );
        void clear();   // 規則・キーフレーム・@font-face をすべて消す

        // 名前のキーフレームの並び(無ければ作る。参照は style_sheet が生きている間ずっと使える)
        ui::keyframes& keyframes( std::string_view name );
        const ui::keyframes* find_keyframes( std::string_view name ) const noexcept;

        void add_font_face( font_face face );
        std::span<const font_face> font_faces() const noexcept { return m_font_faces; }

        // 変わるたびに増える(document がスタイルを計算し直す。返した style_patch を後から書き換えたら touch() を呼ぶ)
        u64 version() const noexcept { return m_version; }
        void touch() noexcept { ++m_version; }

        // document が使う: 対象の要素の条件の最初のクラスごとの規則、クラスの無い規則
        std::span<const u32> rules_with_class( u32 class_id ) const noexcept;
        std::span<const u32> rules_without_class() const noexcept { return m_universal; }
        const rule_entry& at( u32 index ) const noexcept { return m_rules[ index ]; }
        u32 size() const noexcept { return static_cast<u32>( m_rules.size() ); }   // 規則の数
        const style_dependencies& dependencies() const noexcept { return m_dependencies; }

    private:
        std::deque<rule_entry> m_rules;
        std::vector<std::pair<u32, std::vector<u32>>> m_by_class;   // クラスの番号の順
        std::vector<u32> m_universal;
        std::deque<ui::keyframes> m_keyframes;
        std::vector<font_face> m_font_faces;
        style_dependencies m_dependencies;
        u64 m_version = 1;
    };

    // 文字列から読んだスタイルシート(ウィジェットの組み込みの見た目を関数の static に持つ。読んだ後は書き換えない)
    struct builtin_style_sheet
    {
        style_sheet sheet;
        builtin_style_sheet( std::string_view text, std::string_view file_name ) { parse_style_sheet( text, sheet, file_name ); }
    };
}
