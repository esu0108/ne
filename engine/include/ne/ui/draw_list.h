#pragma once

// ui::draw_list: UI の描画命令の一覧(1 フレーム分)。ne.ui(ne/ui/render_feature.h)がインスタンス描画1回で描く(後ろをぼかす図形があれば、その前で区切る)。
//
// - ゲームスレッドで作り、フレームパケットに入れて描画スレッドへ渡す(描画中は書き換えない)。
//   clear() は確保した領域を残すので、パケットごとに1つ持って毎フレーム使い回す。
// - 座標はピクセル(左上が原点、右・下が正)。後に追加したものほど手前に描く。
// - 命令は追加した時点で GPU の形(shader::ui_primitive)に詰める。切り抜きの外に出る図形はここで省く。
// - 切り抜きは入れ子にできる。外側の切り抜きは矩形として重ね、角の丸みは一番内側のものだけが効く。
// - 変形(push_transform。transform_2d)は以後の命令に掛ける。拡大・縮小と移動だけなら座標に掛け、太さ・半径・ぼかしなどの
//   長さには縦横の倍率の相乗平均を掛ける(縦横で違う倍率なら近似)。回っていれば変形の表の番号を付けてシェーダーが移す。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/interop/ui.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace ne::ui
{
    class glyph_atlas;
    class text_layout;
    struct text_glyph;
    class waveform_summary;
    struct text_style;

    // 色(sRGB の 8bit、不透明度を掛けていない値)。CSS の #rrggbbaa と同じ
    struct color
    {
        u8 r = 0;
        u8 g = 0;
        u8 b = 0;
        u8 a = 255;

        static constexpr color rgb( u32 hex ) noexcept   // 16 進の 0xRRGGBB から色を作る(不透明)
        {
            return { static_cast<u8>( hex >> 16 ), static_cast<u8>( hex >> 8 ), static_cast<u8>( hex ), 255 };
        }
        static constexpr color rgba( u32 hex ) noexcept   // 16 進の 0xRRGGBBAA から色を作る
        {
            return { static_cast<u8>( hex >> 24 ), static_cast<u8>( hex >> 16 ), static_cast<u8>( hex >> 8 ), static_cast<u8>( hex ) };
        }
        static constexpr color white() noexcept { return { 255, 255, 255, 255 }; }
        static constexpr color transparent() noexcept { return { 0, 0, 0, 0 }; }

        // 不透明度を掛ける(0〜1)
        constexpr color with_alpha( float alpha ) const noexcept
        {
            const float v = static_cast<float>( a ) * ( alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha );
            return { r, g, b, static_cast<u8>( v + 0.5f ) };
        }

        constexpr u32 packed() const noexcept   // shader::ui_primitive の形(r が最下位バイト)
        {
            return u32( r ) | ( u32( g ) << 8 ) | ( u32( b ) << 16 ) | ( u32( a ) << 24 );
        }
        constexpr bool visible() const noexcept { return a != 0; }
        friend constexpr bool operator==( const color&, const color& ) = default;
    };

    // 2 色を t(0〜1)で混ぜる。不透明度を掛けた値で混ぜる(透明から色へ変えても、途中が黒ずまない。不透明度が同じなら普通の混ぜ方と同じ)
    inline color mix( color a, color b, float t ) noexcept
    {
        const float alpha_a = static_cast<float>( a.a ) / 255.0f;
        const float alpha_b = static_cast<float>( b.a ) / 255.0f;
        const glm::vec3 rgb = glm::mix( glm::vec3( a.r, a.g, a.b ) * alpha_a, glm::vec3( b.r, b.g, b.b ) * alpha_b, t );
        const float alpha = alpha_a + ( alpha_b - alpha_a ) * t;
        const glm::vec3 straight = alpha > 0.0f ? rgb / alpha : glm::vec3( 0.0f );
        const auto channel = []( float v ) { return static_cast<u8>( glm::clamp( v + 0.5f, 0.0f, 255.0f ) ); };
        return { channel( straight.r ), channel( straight.g ), channel( straight.b ), channel( alpha * 255.0f ) };
    }

    struct rect
    {
        glm::vec2 min = glm::vec2( 0.0f );
        glm::vec2 max = glm::vec2( 0.0f );

        static rect from_size( const glm::vec2& position, const glm::vec2& extent ) noexcept { return { position, position + extent }; }

        float width() const noexcept { return max.x - min.x; }
        float height() const noexcept { return max.y - min.y; }
        glm::vec2 size() const noexcept { return max - min; }
        bool empty() const noexcept { return max.x <= min.x || max.y <= min.y; }

        // 各辺を amount だけ外へ広げる(負なら内へ縮める)
        rect expanded( float amount ) const noexcept { return { min - amount, max + amount }; }
        rect translated( const glm::vec2& offset ) const noexcept { return { min + offset, max + offset }; }
        bool overlaps( const rect& other ) const noexcept
        {
            return min.x < other.max.x && other.min.x < max.x && min.y < other.max.y && other.min.y < max.y;
        }
        // 点が中にある(min を含み、max を含まない)
        bool contains( const glm::vec2& point ) const noexcept { return point.x >= min.x && point.y >= min.y && point.x < max.x && point.y < max.y; }
        bool contains( const rect& other ) const noexcept
        {
            return min.x <= other.min.x && min.y <= other.min.y && other.max.x <= max.x && other.max.y <= max.y;
        }
        rect intersection( const rect& other ) const noexcept { return { glm::max( min, other.min ), glm::min( max, other.max ) }; }
        friend bool operator==( const rect&, const rect& ) = default;
    };

    // 角の半径(ピクセル)。辺に収まらないときは、CSS と同じく全体を同じ割合で縮める
    struct corner_radii
    {
        float top_left = 0.0f;
        float top_right = 0.0f;
        float bottom_right = 0.0f;
        float bottom_left = 0.0f;

        static constexpr corner_radii all( float radius ) noexcept { return { radius, radius, radius, radius }; }
        constexpr corner_radii scaled( float k ) const noexcept { return { top_left * k, top_right * k, bottom_right * k, bottom_left * k }; }
        constexpr bool any() const noexcept { return top_left > 0.0f || top_right > 0.0f || bottom_right > 0.0f || bottom_left > 0.0f; }
        friend constexpr bool operator==( const corner_radii&, const corner_radii& ) = default;
    };

    // 枠線の 1 つの辺(太さはピクセル。0 なら描かない)
    struct border_side
    {
        float width = 0.0f;
        color fill = color::transparent();

        constexpr bool visible() const noexcept { return width > 0.0f && fill.visible(); }
        friend constexpr bool operator==( const border_side&, const border_side& ) = default;
    };

    // 枠線(辺ごとの太さと色。CSS の border-top など)。四角の内側に描く
    struct border_style
    {
        border_side top;
        border_side right;
        border_side bottom;
        border_side left;

        static constexpr border_style all( float width, color c ) noexcept { return { { width, c }, { width, c }, { width, c }, { width, c } }; }
        constexpr bool uniform() const noexcept { return top == right && top == bottom && top == left; }   // 4 辺が同じ
        constexpr bool visible() const noexcept { return top.visible() || right.visible() || bottom.visible() || left.visible(); }
        // 太さが同じ(色は比べない。太さはレイアウトに効く)
        constexpr bool same_widths( const border_style& o ) const noexcept
        {
            return top.width == o.top.width && right.width == o.right.width && bottom.width == o.bottom.width && left.width == o.left.width;
        }
        constexpr border_style scaled( float k ) const noexcept
        {
            return { { top.width * k, top.fill }, { right.width * k, right.fill }, { bottom.width * k, bottom.fill }, { left.width * k, left.fill } };
        }
        // 4 辺の色に不透明度を掛ける(color::with_alpha())
        constexpr border_style with_alpha( float alpha ) const noexcept
        {
            return { { top.width, top.fill.with_alpha( alpha ) },
                     { right.width, right.fill.with_alpha( alpha ) },
                     { bottom.width, bottom.fill.with_alpha( alpha ) },
                     { left.width, left.fill.with_alpha( alpha ) } };
        }
        friend constexpr bool operator==( const border_style&, const border_style& ) = default;
    };

    // ピクセルと割合の和(位置のずらし・グラデーションの色の位置など)。割合の基準は使う所が決める。
    // 和で持つので、px から割合へ動かす途中の値も表せる(CSS の calc() の補間と同じ)
    struct offset_length
    {
        float pixels = 0.0f;
        float ratio = 0.0f;   // 割合(0〜100)

        constexpr offset_length() noexcept = default;
        constexpr offset_length( float px, float percent = 0.0f ) noexcept : pixels( px ), ratio( percent ) {}   // 数だけなら px
        static constexpr offset_length percent( float v ) noexcept { return { 0.0f, v }; }

        // 物理ピクセルの値(reference は割合の基準の物理ピクセル、scale は論理ピクセルの倍率)
        constexpr float resolve( float reference, float scale ) const noexcept { return pixels * scale + reference * ratio * 0.01f; }
        constexpr offset_length operator+( const offset_length& o ) const noexcept { return { pixels + o.pixels, ratio + o.ratio }; }
        constexpr offset_length operator*( float k ) const noexcept { return { pixels * k, ratio * k }; }
        friend constexpr bool operator==( const offset_length&, const offset_length& ) = default;
    };

    // 横と縦の offset_length(translate・object-position・グラデーションの中心)
    struct offset_2d
    {
        offset_length x;
        offset_length y;

        constexpr offset_2d() noexcept = default;
        constexpr offset_2d( offset_length horizontal, offset_length vertical ) noexcept : x( horizontal ), y( vertical ) {}
        constexpr offset_2d( glm::vec2 px ) noexcept : x( px.x ), y( px.y ) {}

        glm::vec2 resolve( glm::vec2 reference, float scale ) const noexcept { return { x.resolve( reference.x, scale ), y.resolve( reference.y, scale ) }; }
        constexpr offset_2d operator+( const offset_2d& o ) const noexcept { return { x + o.x, y + o.y }; }
        constexpr offset_2d operator*( float k ) const noexcept { return { x * k, y * k }; }
        friend constexpr bool operator==( const offset_2d&, const offset_2d& ) = default;
    };

    // グラデーションの色 1 つ。position は並びの中の位置(割合 0〜100 とピクセルの和)。無ければ、最初は 0%、最後は 100%、
    // 間は前後の位置の間を等しく分ける(CSS と同じ)。前の色より手前の位置を書いたら、前の色と同じ位置になる
    struct gradient_stop
    {
        color fill;
        std::optional<offset_length> position;
        friend bool operator==( const gradient_stop&, const gradient_stop& ) = default;
    };

    // グラデーション(CSS の linear-gradient・radial-gradient・conic-gradient と、repeating- の付いたもの)
    struct gradient_style
    {
        enum class shape : u8
        {
            linear,   // angle の向きの直線に沿って(四角の角から角まで)
            radial,   // center から外へ(circle なら円、そうでなければ四角の比の楕円)
            conic,    // center の周りを、angle の向きから時計回りに 1 周
        };
        // radial の、100% になる所
        enum class extent : u8
        {
            farthest_corner,
            closest_corner,
            farthest_side,
            closest_side,
            lengths,   // radius の長さ
        };

        shape kind = shape::linear;
        std::vector<gradient_stop> stops;   // 2 つ以上(1 つなら単色)
        float angle = 180.0f;               // 度。linear: 0 = 下から上、90 = 左から右、180 = 上から下。conic: 始まりの向き(0 = 上)
        // linear を角へ向ける(CSS の to top right など。x・y は右・下が 1)。真ん中を通る線が隣の 2 つの角を通るように、
        // 四角の縦横の比から向きを決める。0 なら angle を使う
        glm::vec2 corner = glm::vec2( 0.0f );
        offset_2d center = { offset_length::percent( 50.0f ), offset_length::percent( 50.0f ) };
        bool circle = false;
        extent size = extent::farthest_corner;
        offset_2d radius;                   // size が lengths のときの横と縦の半径(割合は四角の幅と高さに対するもの。circle は x だけ)
        bool repeating = false;             // 最初の色から最後の色までを繰り返す

        static gradient_style linear( color from, color to, float angle = 180.0f );
        static gradient_style radial( color from, color to );
        bool visible() const noexcept;                          // 見える色がある
        gradient_style scaled( float k ) const;                 // ピクセルの値を k 倍する
        gradient_style with_alpha( float alpha ) const;         // 色に不透明度を掛ける
        friend bool operator==( const gradient_style&, const gradient_style& ) = default;
    };

    // 角丸の四角。枠線は内側に描く(CSS の box-sizing: border-box)。gradient があれば fill の代わりに使う
    struct box_style
    {
        color fill = color::transparent();
        std::optional<gradient_style> gradient;
        corner_radii radius;
        border_style border;

        box_style scaled( float k ) const   // ピクセルの値を k 倍する(ほかのスタイルの scaled() も同じ)
        {
            box_style s = *this;
            s.radius = radius.scaled( k );
            s.border = border.scaled( k );
            if( gradient )
            {
                s.gradient = gradient->scaled( k );
            }
            return s;
        }
        friend bool operator==( const box_style&, const box_style& ) = default;
    };

    // 画像(バインドレス番号の Texture2D。sRGB の形式を想定する)。tint を掛ける
    struct image_style
    {
        color tint = color::white();
        corner_radii radius;
        border_style border;
        rect uv = { glm::vec2( 0.0f ), glm::vec2( 1.0f ) };
        // uv が 0〜1 の外へ出たら画像を繰り返す(false なら端の色を伸ばす)。画像を並べても図形は 1 つ
        bool repeat_x = false;
        bool repeat_y = false;

        image_style scaled( float k ) const noexcept
        {
            image_style s = *this;
            s.radius = radius.scaled( k );
            s.border = border.scaled( k );
            return s;
        }
    };

    // 画像の枠(CSS の border-image)。画像を縦横 3 つずつに分け、角はそのまま、辺と真ん中は伸ばすか並べて描く(図形 1 つ)
    struct nine_slice_style
    {
        color tint = color::white();
        glm::vec4 widths = glm::vec4( 0.0f );   // 枠の太さ(左・上・右・下。ピクセル。収まらなければ同じ割合で縮める)
        glm::vec4 source = glm::vec4( 0.0f );   // それに当たる画像の幅(左・上・右・下。画像の大きさを 1 とする)
        glm::vec2 tiles = glm::vec2( 0.0f );    // 間に並べる枚数(横・縦。0 なら 1 枚を伸ばす。整数でなければ真ん中を中心に並べる)
        bool fill = false;                      // 真ん中も描く

        nine_slice_style scaled( const glm::vec2& k ) const noexcept   // 横と縦の倍率
        {
            nine_slice_style s = *this;
            s.widths *= glm::vec4( k, k );
            return s;
        }
    };

    // 後ろに見えるものを変える(CSS の backdrop-filter の blur()・brightness()・saturate())。半透明の窓の後ろをぼかす、など
    struct backdrop_style
    {
        float blur = 0.0f;         // ぼかしの σ(ピクセル。CSS の blur() と同じ。box-shadow のぼかしの幅の半分に当たる)
        float brightness = 1.0f;   // 明るさの倍率
        float saturation = 1.0f;   // 彩度の倍率(0 で白黒)

        constexpr bool visible() const noexcept { return blur > 0.0f || brightness != 1.0f || saturation != 1.0f; }   // 何か変える
        constexpr backdrop_style scaled( float k ) const noexcept { return { blur * k, brightness, saturation }; }
        friend constexpr bool operator==( const backdrop_style&, const backdrop_style& ) = default;
    };

    // 影。CSS の box-shadow と同じ意味: offset だけずらし、spread だけ広げ、blur の幅でぼかす(σ = blur / 2)。
    // inset なら四角の内側の影(縁から内へ。spread は影を内へ広げる)
    struct shadow_style
    {
        color shadow = color::rgba( 0x00000066 );
        glm::vec2 offset = glm::vec2( 0.0f );
        float blur = 0.0f;
        float spread = 0.0f;
        corner_radii radius;   // 影を落とす四角の角の半径
        bool inset = false;

        shadow_style scaled( float k ) const noexcept
        {
            shadow_style s = *this;
            s.offset *= k;
            s.blur *= k;
            s.spread *= k;
            s.radius = radius.scaled( k );
            return s;
        }
        friend bool operator==( const shadow_style&, const shadow_style& ) = default;
    };

    enum class line_cap : u8
    {
        butt = shader::ui_cap_butt,       // 端で切る
        round = shader::ui_cap_round,     // 端を半円にする
        square = shader::ui_cap_square,   // 太さの半分だけ延ばして切る
    };

    // 線。太さが 1 ピクセルより細ければ、1 ピクセルの太さで不透明度を太さの割合だけ下げる。
    // gap が 0 より大きければ点線: dash の長さの線と gap の長さの隙間を繰り返す(端の形は cap。round で dash 0 なら丸い点。
    // 線の長さには端の形の分は含まない)。dash_offset は始点での模様の位置(動かすと流れる)
    struct line_style
    {
        color stroke = color::white();
        float width = 1.0f;
        line_cap cap = line_cap::butt;
        float dash = 0.0f;
        float gap = 0.0f;
        float dash_offset = 0.0f;

        line_style scaled( float k ) const noexcept
        {
            line_style s = *this;
            s.width *= k;
            s.dash *= k;
            s.gap *= k;
            s.dash_offset *= k;
            return s;
        }
    };

    // ベジェ曲線(ne/ui/bezier.h)。太さ・端の形・点線は line_style と同じ。stroke_end があれば始点の stroke から
    // 終点の stroke_end へ曲線のパラメータで色を変える(ノードエディタの線の、出力と入力の型の色など)。
    // 3次曲線は誤差 tolerance(ピクセル)以下の2次曲線のつながりにして描く(2次曲線1本が図形1つ)。
    // 点線の模様は2次曲線ごとの長さで続ける(1 本の中はパラメータで進めるので、線の長さが少し不揃いになる)
    struct bezier_style
    {
        color stroke = color::white();
        std::optional<color> stroke_end;
        float width = 1.0f;
        line_cap cap = line_cap::butt;
        float dash = 0.0f;
        float gap = 0.0f;
        float dash_offset = 0.0f;
        float tolerance = 0.1f;

        bezier_style scaled( float k ) const noexcept   // 誤差の上限は描く先のピクセルなので変えない
        {
            bezier_style s = *this;
            s.width *= k;
            s.dash *= k;
            s.gap *= k;
            s.dash_offset *= k;
            return s;
        }
    };

    enum class plot_mode : u8
    {
        automatic,   // 点が列(ピクセル)の 1/4 より少なく、塗りが無ければ lines、それ以外は columns
        columns,     // 列ごとの最小・最大の表で図形1つ(点がいくつでも図形は1つ)
        lines,       // 点の間を線分でつなぐ(線分1つが図形1つ。塗りは描かない)
    };

    // グラフ(折れ線・波形)。サンプル i の位置: x は first が左端、first + count - 1 が右端、y は min_value が下端、max_value が上端
    struct plot_style
    {
        color line = color::white();
        float line_width = 1.0f;                // 0 なら線を描かない(columns の太さは 2 × shader::ui_plot_max_reach まで)
        color fill = color::transparent();      // baseline と線の間を塗る色(columns のときだけ)
        float baseline = 0.0f;                  // 塗りの基準の値
        float min_value = -1.0f;
        float max_value = 1.0f;
        double first = 0.0;                     // 左端に置くサンプルの番号(小数なら途中から)
        double count = 0.0;                     // 左端から右端までに並べるサンプルの数(0 ならすべて)
        plot_mode mode = plot_mode::automatic;

        plot_style scaled( float k ) const noexcept
        {
            plot_style s = *this;
            s.line_width *= k;
            return s;
        }
    };

    // 変形(アフィン変換): p' = x_axis × p.x + y_axis × p.y + offset。
    // 軸に沿った変形(拡大・縮小と移動)なら draw_list は座標に掛けて足す。回っていれば図形は自分の座標のまま足し、
    // 変形の表の番号を付ける(頂点シェーダーが移し、ピクセルシェーダーは自分の座標で形を求める)
    struct transform_2d
    {
        glm::vec2 x_axis = glm::vec2( 1.0f, 0.0f );   // ( 1, 0 ) の行き先(x 軸)
        glm::vec2 y_axis = glm::vec2( 0.0f, 1.0f );   // ( 0, 1 ) の行き先(y 軸)
        glm::vec2 offset = glm::vec2( 0.0f );

        // 拡大・縮小と移動
        static transform_2d scaling( const glm::vec2& factor, const glm::vec2& translation = glm::vec2( 0.0f ) ) noexcept
        {
            return { glm::vec2( factor.x, 0.0f ), glm::vec2( 0.0f, factor.y ), translation };
        }
        // center を中心に scale 倍して degrees 度回し(時計回り。y は下が正)、translate だけ動かす
        static transform_2d around( const glm::vec2& center, const glm::vec2& factor, const glm::vec2& translate, float degrees = 0.0f ) noexcept
        {
            const float r = degrees * 0.017453292519943295f;
            const float c = degrees == 0.0f ? 1.0f : std::cos( r );
            const float s = degrees == 0.0f ? 0.0f : std::sin( r );
            transform_2d t{ glm::vec2( c, s ) * factor.x, glm::vec2( -s, c ) * factor.y, glm::vec2( 0.0f ) };
            t.offset = center + translate - t.linear( center );
            return t;
        }

        glm::vec2 linear( const glm::vec2& v ) const noexcept { return x_axis * v.x + y_axis * v.y; }   // 向き・長さだけを変形する(移動は含めない)
        glm::vec2 apply( const glm::vec2& p ) const noexcept { return linear( p ) + offset; }
        rect apply( const rect& r ) const noexcept   // 4 つの角を移して囲む四角(軸に沿っていればそのまま)
        {
            const glm::vec2 a = apply( r.min );
            const glm::vec2 b = apply( r.max );
            const glm::vec2 c = apply( glm::vec2( r.max.x, r.min.y ) );
            const glm::vec2 d = apply( glm::vec2( r.min.x, r.max.y ) );
            return { glm::min( glm::min( a, b ), glm::min( c, d ) ), glm::max( glm::max( a, b ), glm::max( c, d ) ) };
        }
        float determinant() const noexcept { return x_axis.x * y_axis.y - y_axis.x * x_axis.y; }
        float length_scale() const noexcept { return std::sqrt( std::abs( determinant() ) ); }   // 長さに掛ける倍率(面積の比の平方根)
        glm::vec2 scale() const noexcept { return glm::vec2( x_axis.x, y_axis.y ); }   // 軸に沿っているときの縦横の倍率
        bool axis_aligned() const noexcept { return x_axis.y == 0.0f && y_axis.x == 0.0f; }   // 回っていない(拡大・縮小と移動だけ)
        bool identity() const noexcept { return axis_aligned() && x_axis.x == 1.0f && y_axis.y == 1.0f && offset == glm::vec2( 0.0f ); }
        // this の後に inner を掛ける(inner を先に当てる)
        transform_2d then( const transform_2d& inner ) const noexcept
        {
            return { linear( inner.x_axis ), linear( inner.y_axis ), apply( inner.offset ) };
        }
        transform_2d inverse() const noexcept
        {
            const float det = determinant();
            if( det == 0.0f )
            {
                return { glm::vec2( 0.0f ), glm::vec2( 0.0f ), glm::vec2( 0.0f ) };
            }
            const float k = 1.0f / det;
            transform_2d t{ glm::vec2( y_axis.y, -x_axis.y ) * k, glm::vec2( -y_axis.x, x_axis.x ) * k, glm::vec2( 0.0f ) };
            t.offset = -t.linear( offset );
            return t;
        }
        friend bool operator==( const transform_2d&, const transform_2d& ) = default;
    };

    // draw_list の表(draw_list::tables() の並び)
    enum class draw_table : u8
    {
        primitives,       // 図形
        clips,            // 切り抜き(0 番は「切り抜きなし」)
        transforms,       // 回った変形(0 番は「変形なし」)
        borders,          // 辺ごとに違う枠線(0 番は使わない)
        gradient_stops,   // グラデーションの色
        plot_columns,     // グラフの列
    };
    inline constexpr std::size_t draw_table_count = 6;

    class draw_list
    {
    public:
        draw_list();

        // 命令を空にする(確保した領域は残す)
        void clear() noexcept;
        void reserve( std::size_t primitive_count );

        void add_box( const rect& bounds, const box_style& style );
        void add_image( const rect& bounds, u32 texture, const image_style& style = {} );
        void add_nine_slice( const rect& bounds, u32 texture, const nine_slice_style& style );
        // これより前に描いたもの(ゲームの画面と、それまでの UI)のうち bounds の中を、ぼかした色などに替える。上に半透明の背景を重ねて使う。
        // bounds の外の色は混ざらない(端で折り返す。CSS と同じ)。画面の UI だけで、3D 空間の板では何も描かない
        void add_backdrop( const rect& bounds, const backdrop_style& style, const corner_radii& radius = {}, float opacity = 1.0f );
        // box: 影を落とす四角。外側の影は box の外だけに描く(box が半透明でも透けて見えない)。box の下になるので先に、内側の影(inset)は背景の後に追加する(box は枠線の内側)
        void add_shadow( const rect& box, const shadow_style& style );
        // 並べた文字(ne/ui/text.h)を position(text_layout の左上)に描く。字1つが図形1つ。
        // 1 つの draw_list に入れる文字は、同じ glyph_atlas(同じ text_system)のものにする
        void add_text( const glm::vec2& position, const text_layout& text, const text_style& style );
        // 範囲ごとのスタイル(text_span::style)で描く。字のスタイルは styles[ text_glyph::style ](範囲の外なら styles[ 0 ])。
        // 下線・取り消し線は text_layout::runs() から描く
        void add_text( const glm::vec2& position, const text_layout& text, std::span<const text_style> styles );

        // 線分(図形1つ。形はピクセルシェーダーで線分までの距離から求める)
        void add_line( const glm::vec2& from, const glm::vec2& to, const line_style& style );
        // 折れ線(線分1つが図形1つ。つなぎ目は半円で埋める。style.cap は両端だけに使う。点線の模様はつなぎ目で続く)。
        // 半透明だと、つなぎ目の重なった所が少し濃くなる
        void add_polyline( std::span<const glm::vec2> points, const line_style& style );
        // 3次・2次のベジェ曲線(p0 → p3 / p0 → p2)。形はピクセルシェーダーで2次曲線までの距離から求める(太くしても拡大しても滑らか)。
        // 分けた2次曲線のつなぎ目は、端の向きの平面でピクセルを分け合うので、半透明でも重ならず暗くもならない
        void add_bezier( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, const bezier_style& style );
        void add_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const bezier_style& style );
        // グラフ(bounds の中に、サンプルを並べた折れ線と、その下の塗り)。columns では、見えている列ごとに
        // 「その列の中の折れ線の最小と最大、列の両端での値」を表にして図形1つで描く(切り抜きの外の列は作らない)。
        // 線は形までの距離で滑らかにする(点が少なければ線分そのもの、点が多ければ列ごとの縦の範囲と、隣の列とを結ぶ包絡線)
        void add_plot( const rect& bounds, std::span<const float> samples, const plot_style& style );
        void add_plot( const rect& bounds, const waveform_summary& samples, const plot_style& style );

        // 切り抜き(pop_clip() まで、以後の命令はこの角丸の四角の内側だけに描く)
        void push_clip( const rect& bounds, const corner_radii& radius = {} );
        void pop_clip();

        // 変形(pop_transform() まで、以後の命令に掛ける。入れ子なら外側と合わせる)
        void push_transform( const transform_2d& t );
        void pop_transform();
        const transform_2d& current_transform() const noexcept { return m_transform; }

        std::span<const shader::ui_primitive> primitives() const noexcept { return m_primitives; }
        std::span<const shader::ui_clip> clips() const noexcept { return m_clips; }   // 切り抜き(0 番は「切り抜きなし」)
        std::span<const shader::ui_transform> transforms() const noexcept { return m_transforms; }   // 回った変形(0 番は「変形なし」)
        std::span<const glm::vec4> plot_columns() const noexcept { return m_plot_columns; }   // グラフの列(上端・下端・左端・右端の y)
        std::span<const shader::ui_border> borders() const noexcept { return m_borders; }   // 辺ごとに違う枠線(0 番は使わない)
        rect bounds_of( const shader::ui_primitive& primitive ) const noexcept;   // 図形が描く範囲(変形と切り抜きの後。境界を滑らかにする 1 ピクセルは除く)
        std::span<const shader::ui_gradient_stop> gradient_stops() const noexcept { return m_gradient_stops; }   // グラデーションの色
        std::array<std::span<const std::byte>, draw_table_count> tables() const noexcept;   // すべての表のバイト(draw_table の順。GPU へ書く)
        bool empty() const noexcept { return m_primitives.empty(); }
        // 描く中身(命令・切り抜き・変形・グラフの列)のハッシュ。前のフレームと同じなら画面を描き直さなくてよい(エディタ・ランチャー)
        u64 content_hash() const noexcept;
        u32 culled_count() const noexcept { return m_culled; }   // 切り抜きの外だったので省いた命令の数
        u32 clip_depth() const noexcept { return static_cast<u32>( m_clip_stack.size() ); }
        const glyph_atlas* atlas() const noexcept { return m_atlas; }   // 文字の輪郭のデータ(文字が無ければ nullptr)

        // 命令のコピー(ui::document が、変わらない部分木の前のフレームの命令を使い回す)。
        // mark() で区間の初めと終わりを覚え、replay() でその区間に足した命令を別の draw_list の後に足す。
        // コピーできるのは、区間を足したときと切り抜きの状態(replay_state)が同じで、どちらも変形の中でないときだけ
        struct marker
        {
            std::array<u32, draw_table_count> sizes{};   // 表ごとの大きさ
            u32 culled = 0;
            u32 entry_clip = 0;   // 覚えたときの切り抜きの番号(切り抜きの中でなければ 0)

            u32 operator[]( draw_table t ) const noexcept { return sizes[ static_cast<std::size_t>( t ) ]; }
        };
        // 今の切り抜き(外側と重ねた範囲と、切り抜かなくてよい内側)。区間の命令の省き方と切り抜きの番号はこれで決まる
        struct replay_state
        {
            bool clipped = false;
            rect bounds;
            rect inner;
            friend bool operator==( const replay_state&, const replay_state& ) = default;
        };
        marker mark() const noexcept;
        replay_state current_replay_state() const noexcept;
        bool can_replay() const noexcept { return m_frame == 0 && m_transform.identity(); }   // 命令を写せる(変形の中でない)
        // source の [from, to) の命令(とその間に足した切り抜き・変形・枠線・グラフの列)を後に足す。番号は付け直す
        void replay( const draw_list& source, const marker& from, const marker& to );

    private:
        struct clip_state
        {
            u32 index = 0;   // m_clips の添字
            rect bounds;     // 外側の切り抜きと重ねた範囲
            rect inner;      // この中に収まる図形は切り抜かなくてよい(角の丸みの分だけ内側)
        };

        bool visible( const rect& drawn ) const noexcept;   // 切り抜きの範囲と重なるか(重ならなければ数えて省く)
        rect clip_bounds() const noexcept;                   // 今の切り抜きの範囲(無ければとても大きな四角)
        // 線分・2次曲線 1 本分の線の描き方
        struct stroke_piece
        {
            float half_width = 0.0f;
            color start;                 // 始点の色
            color end;                   // 終点の色
            u32 start_cap = 0;           // 端の形(shader::ui_cap_*。line_cap の値と同じ)
            u32 end_cap = 0;
            line_cap dash_cap = line_cap::butt;   // 点線の点の端(曲線だけ)
            float dash = 0.0f;           // 点線(gap が 0 なら実線)
            float gap = 0.0f;
            float phase = 0.0f;          // 模様の位置(線分・曲線をまたいで続ける)
        };
        void push_line( const glm::vec2& from, const glm::vec2& to, const stroke_piece& piece );
        void push_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const stroke_piece& piece, float length );
        template <class Add>
        bool transformed( Add&& add );   // 今の変形を掛けた値で足し直す(add_* の始め)
        template <class Source>
        void add_plot_transformed( const rect& bounds, const Source& source, const plot_style& style );   // 変形を掛けて add_plot_impl
        template <class Source>
        void add_plot_impl( const rect& bounds, const Source& source, const plot_style& style );
        // add_text() の段
        void add_glyph( const text_glyph& g, const glm::vec2& origin, const color& c );
        void add_text_decorations( const text_layout& text, std::span<const text_style> styles, const glm::vec2& origin, bool shadow );
        void add_glyph_effects( const text_layout& text, std::span<const text_style> styles, const glm::vec2& position );
        template <class Mapping>
        void add_plot_lines( const Mapping& map, double first, double last );
        template <class Mapping>
        void add_plot_columns( const Mapping& map, float column_begin, u32 columns, float half_width, color line_color );
        // 図形に付ける切り抜きの番号(切り抜く必要が無ければ 0)と、回った変形の中なら変形の番号(上位 16 bit)
        u32 clip_for( const rect& drawn ) const noexcept;
        rect to_list( const rect& drawn ) const noexcept;   // 図形の座標の四角 → draw_list の座標で囲む四角(回った変形の中なら移す)
        u32 transform_index();                              // 今の(回った)変形の表の番号(初めて使うときに足す)
        // 枠線を図形に書く(見えない辺は太さ 0。4 辺同じなら border_width と border_color、違えば表に足して reserved に番号)
        void set_border( shader::ui_primitive& p, const border_style& border );
        void set_gradient( shader::ui_primitive& p, const rect& bounds, const gradient_style& gradient );   // 形と色の表を図形に書く
        friend struct draw_list_frame_scope;

        // すべての表(draw_table の順)。空にする・大きさを覚える・コピーする・ハッシュ・GPU への書き込みは、どれもこの並びでする
        auto table_refs() noexcept { return std::tie( m_primitives, m_clips, m_transforms, m_borders, m_gradient_stops, m_plot_columns ); }
        auto table_refs() const noexcept { return std::tie( m_primitives, m_clips, m_transforms, m_borders, m_gradient_stops, m_plot_columns ); }

        std::vector<shader::ui_primitive> m_primitives;
        std::vector<shader::ui_clip> m_clips;
        std::vector<shader::ui_transform> m_transforms;
        std::vector<shader::ui_border> m_borders;
        std::vector<shader::ui_gradient_stop> m_gradient_stops;
        std::vector<glm::vec4> m_plot_columns;
        std::vector<clip_state> m_clip_stack;
        transform_2d m_transform;                  // 今の変形
        u32 m_transform_index = 0;                 // 今の変形の表の番号(回っていて、もう足していれば)
        struct saved_transform
        {
            transform_2d transform;
            u32 index;
        };
        std::vector<saved_transform> m_transform_stack;
        // 回った変形の中で図形を足している間(draw_list_frame_scope): 図形は自分の座標のまま、この番号を付ける
        u32 m_frame = 0;
        transform_2d m_frame_transform;
        std::vector<glm::vec2> m_points;           // 変形した折れ線の点(作業用)
        const glyph_atlas* m_atlas = nullptr;
        mutable u32 m_culled = 0;
    };

    // 辺の長さに収まるように縮めた角の半径(CSS と同じく、はみ出す辺の割合で全体を縮める)
    corner_radii fit_radii( const corner_radii& radius, const glm::vec2& size ) noexcept;
}
