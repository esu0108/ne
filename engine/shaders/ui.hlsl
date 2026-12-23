// UI の描画(ne.ui): ui::draw_list の図形を、インスタンス描画1回で描く。
//
// - 図形1つが4頂点の三角形ストリップ。頂点バッファは使わず、頂点シェーダーが図形をバッファから読む。
// - 形はピクセルシェーダーで角丸の四角の距離(SDF)から求め、境界の 1 ピクセルで滑らかにする。
// - 影は角丸の四角をガウス関数でぼかした値を、近似の式で直接求める(Evan Wallace の方法。ぼかしのパスは無い)。
// - 字は輪郭のデータ(HarfBuzz の harfbuzz-gpu が作る)から、ピクセルが字の内側にある割合を直接求める
//   (Eric Lengyel の Slug の方法。hb-gpu-fragment.hlsl)。焼いた画像を使わないので、どの大きさでも鮮明になる。
// - 線分は線分までの距離から求める。グラフは列ごとの表(1 列 = 上端・下端・左端・右端の y)を読み、列の中の折れ線
//   (点が少なければ両端を結ぶ線分、点が多ければ中央の縦の範囲と隣の列とを結ぶ包絡線)までの距離で線を、
//   基準線との間で塗りを求める(点がいくつでも図形1つ)。
// - 色は sRGB の値のまま、不透明度を掛けて出す(合成は premultiplied alpha、RTV は sRGB の変換をしないビュー)。
//   sRGB のテクスチャは読むと線形になるので、sRGB に戻してから混ぜる。
// - 3D 空間の板(g_ui.panel が ui_no_panel でない): 図形の四角の角を板の行列でクリップ空間へ移し、ピクセルシェーダーは
//   画面の UI と同じく板のピクセル座標(遠近の補間)で形を求める。滑らかにする幅は 1 ピクセルの決め打ちでなく、
//   画面の 1 ピクセルが板の何ピクセルかを微分から求める(aa。画面の UI では 1)。物の陰は scene_depth と比べて
//   消すか薄くする(深度のターゲットは使わない。深度は書かない)。

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "ne/interop/nine_slice.h"
#include "ne/interop/ui.h"
#include "ne/interop/ui_gradient.h"
#include "ne/interop/ui_shapes.h"

ConstantBuffer<ne::shader::ui_constants> g_ui : register( b0, space0 );

// hb-gpu-fragment.hlsl は hb_gpu_atlas[ texel の番号 ] で輪郭のデータ(16bit 整数 × 4)を読む。
// ne ではバインドレスの ByteAddressBuffer に置くので、読み方を差し替える。
// バッファの番号は定数バッファから直接読む(書き換える static の変数を置くと、DXC の Debug ビルド(-Od -Zi)で
// デバッグ情報の検査に失敗する: "!dbg attachment points at wrong subprogram")

struct ne_glyph_atlas
{
    int4 operator[]( int texel )
    {
        const uint2 v = g_buffers[ g_ui.glyphs ].Load2( uint( texel ) * 8 );
        return int4( int( v.x << 16 ) >> 16, int( v.x ) >> 16, int( v.y << 16 ) >> 16, int( v.y ) >> 16 );   // 符号を広げる
    }
};
static ne_glyph_atlas hb_gpu_atlas;

#include "hb-gpu-fragment.hlsl"

struct vs_output
{
    float4 position : SV_Position;
    float2 pixel : PIXEL;             // 図形の座標(回った変形の中なら変形の前。形はこの座標で求める)
    float2 list_pixel : LIST_PIXEL;   // draw_list の座標(画面のピクセル、板のピクセル。切り抜きはこの座標で求める)
    nointerpolation float4 rect : RECT;
    nointerpolation float4 radii : RADII;
    nointerpolation float4 extra : EXTRA;
    nointerpolation uint4 colors : COLORS;   // color, color2, border_color, texture
    nointerpolation float border_width : BORDER;
    nointerpolation uint kind : KIND;
    nointerpolation uint reserved : RESERVED;
    nointerpolation uint has_clip : HAS_CLIP;
    nointerpolation float4 clip_rect : CLIP_RECT;
    nointerpolation float4 clip_radii : CLIP_RADII;
    nointerpolation float4 clip_bounds : CLIP_BOUNDS;
    nointerpolation uint transformed : TRANSFORMED;           // 回った変形の中の図形
    nointerpolation uint clip_transformed : CLIP_TRANSFORMED; // 回った切り抜き(clip_inverse で draw_list の座標から戻す)
    nointerpolation float4 clip_inverse : CLIP_INVERSE;       // 逆変換の x_axis.xy, y_axis.xy
    nointerpolation float2 clip_inverse_offset : CLIP_INVERSE_OFFSET;
};

ne::shader::ui_transform load_transform( ByteAddressBuffer buffer, uint index )
{
    return buffer.Load<ne::shader::ui_transform>( g_ui.transform_offset + index * sizeof( ne::shader::ui_transform ) );
}

vs_output ui_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ByteAddressBuffer buffer = g_buffers[ g_ui.buffer ];
    const ne::shader::ui_primitive p = buffer.Load<ne::shader::ui_primitive>( g_ui.primitive_offset + instance_id * sizeof( ne::shader::ui_primitive ) );
    const bool on_panel = g_ui.panel != ne::shader::ui_no_panel;
    ne::shader::ui_panel panel = (ne::shader::ui_panel)0;
    if( on_panel )
    {
        panel = buffer.Load<ne::shader::ui_panel>( g_ui.panel );
    }

    const uint clip_index = p.clip & ne::shader::ui_clip_mask;
    const uint transform_index = p.clip >> ne::shader::ui_transform_shift;
    ne::shader::ui_transform xf = (ne::shader::ui_transform)0;
    float to_local = 1.0f;   // draw_list の 1 ピクセルが、図形の座標でいくつか(広げる量に掛ける)
    if( transform_index != 0 )
    {
        xf = load_transform( buffer, transform_index );
        to_local = 1.0f / max( min( length( xf.axes.xy ), length( xf.axes.zw ) ), 1e-4f );
    }

    // 境界を滑らかにする 1 ピクセル(板なら画面の 1 ピクセル分。影はぼかしの広がり 3σ も)だけ広げる
    const float aa_margin = on_panel ? max( panel.margin, 1.0f ) : 1.0f;
    float4 bounds = p.rect;
    float margin = aa_margin * to_local;
    if( p.kind == ne::shader::ui_kind_shadow )
    {
        const ne::shader::ui_shadow shadow = ne::shader::ui_shadow_of( p );
        bounds = ne::shader::ui_shape_of( shadow, false ).rect;
        margin += ne::shader::ui_shadow_reach( shadow );
    }
    float2 lo = bounds.xy - margin;
    float2 hi = bounds.zw + margin;

    vs_output output;
    output.has_clip = clip_index != 0 ? 1u : 0u;
    output.clip_rect = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    output.clip_radii = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    output.clip_bounds = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    output.transformed = transform_index != 0 ? 1u : 0u;
    output.clip_transformed = 0u;
    output.clip_inverse = float4( 1.0f, 0.0f, 0.0f, 1.0f );
    output.clip_inverse_offset = float2( 0.0f, 0.0f );
    if( clip_index != 0 )
    {
        const ne::shader::ui_clip clip = buffer.Load<ne::shader::ui_clip>( g_ui.clip_offset + clip_index * sizeof( ne::shader::ui_clip ) );
        output.clip_rect = clip.rect;
        output.clip_radii = clip.radii;
        output.clip_bounds = clip.bounds;
        if( clip.transform != 0 )
        {
            const ne::shader::ui_transform ct = load_transform( buffer, clip.transform );
            output.clip_transformed = 1u;
            output.clip_inverse = ct.inverse;
            output.clip_inverse_offset = ct.offsets.zw;
        }
        // 切り抜きの外のピクセルを塗らないよう、四角を切り抜きの範囲に縮める(UV などはピクセル座標から求めるので変わらない)。
        // 回った図形は四角が軸に沿わないので縮めない(ピクセルシェーダーで切り抜く)
        if( transform_index == 0 )
        {
            lo = max( lo, clip.bounds.xy - aa_margin );
            hi = max( lo, min( hi, clip.bounds.zw + aa_margin ) );
        }
    }

    const float2 corner = float2( vertex_id & 1, vertex_id >> 1 );   // ストリップ: (0,0) (1,0) (0,1) (1,1)
    const float2 local = lerp( lo, hi, corner );
    const float2 pixel = transform_index != 0 ? xf.axes.xy * local.x + xf.axes.zw * local.y + xf.offsets.xy : local;
    if( on_panel )
    {
        const float4 q = float4( pixel, 0.0f, 1.0f );
        output.position = float4( dot( panel.to_clip_x, q ), dot( panel.to_clip_y, q ), dot( panel.to_clip_z, q ), dot( panel.to_clip_w, q ) );
    }
    else
    {
        output.position = float4( pixel * g_ui.pixel_to_ndc + float2( -1.0f, 1.0f ), 0.0f, 1.0f );
    }
    output.pixel = local;
    output.list_pixel = pixel;
    output.rect = p.rect;
    output.radii = p.radii;
    output.extra = p.extra;
    output.colors = uint4( p.color, p.color2, p.border_color, p.texture );
    output.border_width = p.border_width;
    output.kind = p.kind;
    output.reserved = p.reserved;
    return output;
}

// ピクセルシェーダーに渡した図形(ui_shapes.h の関数で種類ごとの値を取り出す。切り抜きの番号は渡さない)
ne::shader::ui_primitive primitive_of( vs_output input )
{
    ne::shader::ui_primitive p;
    p.rect = input.rect;
    p.radii = input.radii;
    p.extra = input.extra;
    p.color = input.colors.x;
    p.color2 = input.colors.y;
    p.border_color = input.colors.z;
    p.texture = input.colors.w;
    p.border_width = input.border_width;
    p.clip = 0u;
    p.kind = input.kind;
    p.reserved = input.reserved;
    return p;
}

float4 unpack_color( uint c )
{
    return float4( c & 0xFF, ( c >> 8 ) & 0xFF, ( c >> 16 ) & 0xFF, c >> 24 ) * ( 1.0f / 255.0f );
}

float4 premultiply( float4 c )
{
    return float4( c.rgb * c.a, c.a );
}

// 点 p がある象限の角の半径(radii: 左上、右上、右下、左下。p は中心からの位置、y は下が正)
float corner_radius( float2 p, float4 radii )
{
    const float2 side = p.x < 0.0f ? radii.xw : radii.yz;   // (上, 下)
    return p.y < 0.0f ? side.x : side.y;
}

// 角丸の四角までの符号付き距離(内側が負)。p は中心からの位置、half は大きさの半分
float rounded_rect_distance( float2 p, float2 half_size, float4 radii )
{
    const float r = min( corner_radius( p, radii ), min( half_size.x, half_size.y ) );
    const float2 q = abs( p ) - half_size + r;
    return min( max( q.x, q.y ), 0.0f ) + length( max( q, 0.0f ) ) - r;
}

// 距離(ピクセル)から、ピクセルを覆う割合(境界の画面の 1 ピクセルで 0〜1)。aa は画面の 1 ピクセルが何ピクセルか
float coverage( float distance, float aa )
{
    return saturate( 0.5f - distance / aa );
}

// --- 影(角丸の四角をガウス関数でぼかす) ---
// x 方向は誤差関数で閉じた形に、y 方向は 4 点で数値積分する

float2 erf2( float2 x )
{
    const float2 s = sign( x );
    const float2 a = abs( x );
    float2 t = 1.0f + ( 0.278393f + ( 0.230389f + 0.078108f * ( a * a ) ) * a ) * a;
    t *= t;
    return s - s / ( t * t );
}

float gaussian( float x, float sigma )
{
    return exp( -( x * x ) / ( 2.0f * sigma * sigma ) ) / ( 2.5066283f * sigma );   // sqrt( 2π )
}

// 高さ y の行で、x 方向にぼかした値
float shadow_row( float x, float y, float sigma, float radius, float2 half_size )
{
    const float delta = min( half_size.y - radius - abs( y ), 0.0f );
    const float curved = half_size.x - radius + sqrt( max( 0.0f, radius * radius - delta * delta ) );
    const float2 integral = 0.5f + 0.5f * erf2( ( x + float2( -curved, curved ) ) * ( 0.70710678f / sigma ) );
    return integral.y - integral.x;
}

float rounded_rect_shadow( float2 p, float2 half_size, float4 radii, float sigma, float aa )
{
    const float radius = min( corner_radius( p, radii ), min( half_size.x, half_size.y ) );
    if( sigma < 0.01f )
    {
        return coverage( rounded_rect_distance( p, half_size, radii ), aa );   // ぼかしなし
    }
    const float low = p.y - half_size.y;
    const float high = p.y + half_size.y;
    const float start = clamp( -3.0f * sigma, low, high );
    const float end = clamp( 3.0f * sigma, low, high );
    const float step = ( end - start ) * 0.25f;
    float y = start + step * 0.5f;
    float value = 0.0f;
    [unroll]
    for( int i = 0; i < 4; ++i )
    {
        value += shadow_row( p.x, p.y - y, sigma, radius, half_size ) * gaussian( y, sigma ) * step;
        y += step;
    }
    return value;
}

// 端の形 cap で、端から外へ along だけ出た所の符号付き距離(外側が正。across は線からの距離)
float cap_distance( float along, float across, float half_width, uint cap )
{
    if( cap == ne::shader::ui_cap_round )
    {
        return length( float2( max( along, 0.0f ), across ) ) - half_width;
    }
    const float extend = cap == ne::shader::ui_cap_square ? half_width : 0.0f;
    return max( across - half_width, along - extend );
}

// 線分 a→b までの符号付き距離(外側が正)。cap: 0 = 切る、1 = 半円、2 = 延ばして切る。
// gap > 0 なら点線: 始点から phase の位置の模様で、dash の長さの線と gap の隙間を繰り返す(線・隙間の端も start_cap の形)
float line_distance( float2 pixel, float2 a, float2 b, float half_width, uint start_cap, uint end_cap, float dash, float gap, float phase )
{
    const float2 ab = b - a;
    const float len = length( ab );
    const float2 dir = len > 1e-4f ? ab / len : float2( 1.0f, 0.0f );
    const float2 q = pixel - a;
    const float t = dot( q, dir );
    const float across = abs( dot( q, float2( -dir.y, dir.x ) ) );
    const bool at_start = t < len * 0.5f;
    const float d = cap_distance( at_start ? -t : t - len, across, half_width, at_start ? start_cap : end_cap );
    if( gap <= 0.0f )
    {
        return d;
    }
    // 点線: 一番近い線の部分(長さ dash)の端から外へ出た距離
    const float period = dash + gap;
    const float local = ( t + phase ) - floor( ( t + phase ) / period ) * period;   // 0 〜 period
    const float along = local <= dash ? max( -local, local - dash ) : min( local - dash, period - local );
    return max( d, cap_distance( along, across, half_width, start_cap ) );
}

// 2次のベジェ曲線 a → c(制御点 b)の一番近い所: ( 距離, t )。
// 微分が 0 になる t を 3次方程式の解の公式で求める(Inigo Quilez の方法)。まっすぐなら線分として求める
float2 quadratic_closest( float2 pos, float2 a, float2 b, float2 c )
{
    const float2 e = b - a;
    const float2 f = a - 2.0f * b + c;
    const float2 g = e * 2.0f;
    const float2 d = a - pos;
    const float ff = dot( f, f );
    if( ff < 1e-6f * max( dot( e, e ), 1e-6f ) )
    {
        const float2 ac = c - a;
        const float t = saturate( dot( pos - a, ac ) / max( dot( ac, ac ), 1e-12f ) );
        return float2( length( pos - ( a + ac * t ) ), t );
    }
    const float kk = 1.0f / ff;
    const float kx = kk * dot( e, f );
    const float ky = kk * ( 2.0f * dot( e, e ) + dot( d, f ) ) / 3.0f;
    const float kz = kk * dot( d, e );
    const float p = ky - kx * kx;
    const float q = kx * ( 2.0f * kx * kx - 3.0f * ky ) + kz;
    const float h = q * q + 4.0f * p * p * p;
    if( h >= 0.0f )
    {
        const float r = sqrt( h );
        const float2 x = ( float2( r, -r ) - q ) * 0.5f;
        const float2 uv = sign( x ) * pow( abs( x ), 1.0f / 3.0f );
        const float t = saturate( uv.x + uv.y - kx );
        const float2 v = d + ( g + f * t ) * t;
        return float2( sqrt( dot( v, v ) ), t );
    }
    const float z = sqrt( -p );
    const float angle = acos( clamp( q / ( p * z * 2.0f ), -1.0f, 1.0f ) ) / 3.0f;
    const float m = cos( angle );
    const float n = sin( angle ) * 1.732050808f;
    const float2 t = saturate( float2( m + m, -n - m ) * z - kx );   // 3 つ目の解は一番近くならない
    const float2 v0 = d + ( g + f * t.x ) * t.x;
    const float2 v1 = d + ( g + f * t.y ) * t.y;
    const float d0 = dot( v0, v0 );
    const float d1 = dot( v1, v1 );
    return d0 < d1 ? float2( sqrt( d0 ), t.x ) : float2( sqrt( d1 ), t.y );
}

float2 safe_direction( float2 v, float2 fallback )
{
    return dot( v, v ) > 1e-12f ? normalize( v ) : ( dot( fallback, fallback ) > 1e-12f ? normalize( fallback ) : float2( 1.0f, 0.0f ) );
}

// ベジェ曲線(2次の1本)の色(不透明度を掛けたもの)。端は端の形か、隣の曲線とのつなぎ目(ui_cap_joint)
float4 bezier_color( vs_output input, float aa )
{
    const ne::shader::ui_bezier curve = ne::shader::ui_bezier_of( primitive_of( input ) );
    const float2 a = curve.from;
    const float2 b = curve.control;
    const float2 c = curve.to;
    const float half_width = curve.half_width;
    const uint start_cap = curve.start_cap;
    const uint end_cap = curve.end_cap;
    const float2 hit = quadratic_closest( input.pixel, a, b, c );
    const float t = hit.y;
    float distance = hit.x - half_width;
    // つなぎ目(ui_cap_joint): 端の向きの平面のどちら側かでピクセルを隣の曲線と分け合う(滑らかにしない)。
    // 向きは続いているので、つなぎ目のピクセルはどちらの曲線で求めても同じ割合になる。滑らかにする幅を分け合うと、
    // 重ねて混ぜたときに覆う割合が足りず、つなぎ目が暗く見える
    const float reach = 2.0f * half_width + 2.0f * aa;
    if( start_cap == ne::shader::ui_cap_joint && length( input.pixel - a ) < reach && dot( input.pixel - a, safe_direction( b - a, c - a ) ) < 0.0f )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    if( end_cap == ne::shader::ui_cap_joint && length( input.pixel - c ) < reach && dot( input.pixel - c, safe_direction( c - b, c - a ) ) >= 0.0f )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    if( t <= 0.0f && start_cap != ne::shader::ui_cap_joint )
    {
        const float2 dir = safe_direction( b - a, c - a );
        const float2 q = input.pixel - a;
        distance = cap_distance( -dot( q, dir ), abs( dot( q, float2( -dir.y, dir.x ) ) ), half_width, start_cap );
    }
    else if( t >= 1.0f && end_cap != ne::shader::ui_cap_joint )
    {
        const float2 dir = safe_direction( c - b, c - a );
        const float2 q = input.pixel - c;
        distance = cap_distance( dot( q, dir ), abs( dot( q, float2( -dir.y, dir.x ) ) ), half_width, end_cap );
    }
    const float dash = curve.dash;
    const float gap = curve.gap;
    if( gap > 0.0f )
    {
        // 点線: 曲線の上の位置は t × 長さ(1 本の中はパラメータで進める)
        const float period = dash + gap;
        const float s = curve.phase + t * curve.arc;
        const float local = s - floor( s / period ) * period;
        const float along = local <= dash ? max( -local, local - dash ) : min( local - dash, period - local );
        distance = max( distance, cap_distance( along, hit.x, half_width, curve.dash_cap ) );
    }
    const float4 color = lerp( premultiply( unpack_color( input.colors.x ) ), premultiply( unpack_color( input.colors.z ) ), t );
    return color * coverage( distance, aa );
}

// 線分 a-b までの距離
float segment_distance( float2 p, float2 a, float2 b )
{
    const float2 ab = b - a;
    const float t = saturate( dot( p - a, ab ) / max( dot( ab, ab ), 1e-6f ) );
    return length( p - ( a + ab * t ) );
}

// グラフの1列(上端の y、下端の y、左端での y、右端での y)。上端 > 下端なら空
float4 plot_column( uint index )
{
    return asfloat( g_buffers[ g_ui.buffer ].Load4( g_ui.plot_offset + index * sizeof( float4 ) ) );
}

// 列の中に、両端より外へ出る山・谷があるか(点の多い列)
bool2 plot_extremes( float4 v )
{
    return bool2( v.x < min( v.z, v.w ) - 0.01f, v.y > max( v.z, v.w ) + 0.01f );
}

// ピクセルの行 [y - 0.5, y + 0.5] と [top, bottom] の重なり
float row_overlap( float y, float top, float bottom )
{
    return saturate( min( bottom, y + 0.5f ) - max( top, y - 0.5f ) );
}

// 不透明度を掛けた色
float4 plot_color( vs_output input, float aa )
{
    const float x0 = input.extra.x;
    const float baseline = input.extra.y;
    const int count = int( input.colors.y );
    const int column = int( floor( input.pixel.x - x0 ) );
    const float half_width = input.border_width;
    const float4 line_color = premultiply( unpack_color( input.colors.x ) );
    const float4 fill_color = premultiply( unpack_color( input.colors.z ) );

    // 塗り: 線と基準線の間がピクセルを覆う割合。点の少ない列は線分の下を横に 4 点で、
    // 山・谷のある列は [min( 上端, 基準線 ), max( 下端, 基準線 )]
    float fill = 0.0f;
    if( fill_color.a > 0.0f && column >= 0 && column < count )
    {
        const float4 v = plot_column( input.colors.w + uint( column ) );
        if( v.x <= v.y )
        {
            const bool2 extra = plot_extremes( v );
            if( extra.x || extra.y )
            {
                fill = row_overlap( input.pixel.y, min( v.x, baseline ), max( v.y, baseline ) );
            }
            else
            {
                [unroll]
                for( int i = 0; i < 4; ++i )
                {
                    const float y = lerp( v.z, v.w, ( float( i ) + 0.5f ) * 0.25f );
                    fill += row_overlap( input.pixel.y, min( y, baseline ), max( y, baseline ) );
                }
                fill *= 0.25f;
            }
        }
    }

    // 線: 近くの列の形までの一番近い距離(境界の 1 ピクセルで滑らかにする)。
    // - 山・谷の無い列(点の少ない所): 両端を結ぶ線分
    // - 山・谷のある列(点の多い所): 中央の縦の範囲 [上端, 下端] と、隣の列の上端どうし・下端どうしを結ぶ線分(包絡線)。
    //   ピクセルの中心は列の中央にあるので、縦の範囲の中なら形の内側(距離 0)
    float stroke = 0.0f;   // line は HLSL の予約語(ジオメトリシェーダーの入力の種類)
    if( line_color.a > 0.0f )
    {
        const int reach = int( input.radii.x );
        float distance = 1e30f;
        float4 previous = float4( 1.0f, -1.0f, 0.0f, 0.0f );   // 空
        bool previous_dense = false;
        for( int j = -reach - 1; j <= reach; ++j )
        {
            const int c = column + j;
            float4 v = float4( 1.0f, -1.0f, 0.0f, 0.0f );
            if( c >= 0 && c < count )
            {
                v = plot_column( input.colors.w + uint( c ) );
            }
            const bool empty = v.x > v.y;
            const bool2 extra = plot_extremes( v );
            const bool dense = !empty && ( extra.x || extra.y );
            const float center = x0 + float( c ) + 0.5f;
            if( !empty && j >= -reach )
            {
                if( dense )
                {
                    const float dx = input.pixel.x - center;
                    const float dy = max( max( v.x - input.pixel.y, input.pixel.y - v.y ), 0.0f );
                    distance = min( distance, length( float2( dx, dy ) ) );
                }
                else
                {
                    distance = min( distance, segment_distance( input.pixel, float2( center - 0.5f, v.z ), float2( center + 0.5f, v.w ) ) );
                }
            }
            // 前の列との間の包絡線(どちらかが点の多い列のとき)
            if( !empty && previous.x <= previous.y && ( dense || previous_dense ) )
            {
                const float2 p0 = float2( center - 1.0f, 0.0f );
                distance = min( distance, segment_distance( input.pixel, float2( p0.x, previous.x ), float2( center, v.x ) ) );
                distance = min( distance, segment_distance( input.pixel, float2( p0.x, previous.y ), float2( center, v.y ) ) );
            }
            previous = v;
            previous_dense = dense;
        }
        stroke = coverage( distance - half_width, aa );
    }
    return fill_color * fill * ( 1.0f - stroke ) + line_color * stroke;
}

// 字の輪郭からの距離の表の1点(0〜1。128/255 が輪郭)。範囲の外は端の点
float field_texel( uint base, uint2 size, int2 p )
{
    const uint2 q = uint2( clamp( p, int2( 0, 0 ), int2( size ) - 1 ) );
    const uint address = base + q.y * size.x + q.x;
    const uint word = g_buffers[ g_ui.glyphs ].Load( address & ~3u );
    return float( ( word >> ( ( address & 3u ) * 8u ) ) & 0xFFu );
}

// 字の縁取りと光彩(不透明度を掛けた色)。距離の表を補間して、輪郭からの距離(ピクセル。内側が負)を求める
float4 glyph_effect_color( vs_output input, float aa )
{
    const ne::shader::ui_glyph_effect effect = ne::shader::ui_glyph_effect_of( primitive_of( input ) );
    const uint2 size = uint2( effect.size & 0xFFFFu, effect.size >> 16 );
    const uint base = effect.field * 8u;
    const float2 uv = ( input.pixel - input.rect.xy ) / max( input.rect.zw - input.rect.xy, 1e-6f );
    const float2 t = uv * float2( size ) - 0.5f;
    const int2 i = int2( floor( t ) );
    const float2 f = t - floor( t );
    const float v = lerp( lerp( field_texel( base, size, i ), field_texel( base, size, i + int2( 1, 0 ) ), f.x ),
                          lerp( field_texel( base, size, i + int2( 0, 1 ) ), field_texel( base, size, i + int2( 1, 1 ) ), f.x ), f.y );
    const float texels = ( v - 128.0f ) / 127.0f * float( ne::shader::ui_distance_field_spread );
    const float distance = texels * effect.texel;   // ピクセル(内側が負)

    const float4 outline_color = premultiply( unpack_color( input.colors.x ) );
    const float4 glow_color = premultiply( unpack_color( input.colors.z ) );
    const float outline = outline_color.a > 0.0f ? coverage( distance - effect.outline_width, aa ) : 0.0f;
    float glow = 0.0f;
    if( glow_color.a > 0.0f && effect.glow_radius > 0.0f )
    {
        const float k = saturate( 1.0f - max( distance - effect.outline_width, 0.0f ) / effect.glow_radius );
        glow = k * k;   // 外へ滑らかに薄くする
    }
    return outline_color * outline + glow_color * glow * ( 1.0f - outline );
}

// 辺ごとの枠線(ui_border)。fill は中身の色。p は中心からの位置。中身は辺ごとの太さだけ縮めた角丸の四角(角の半径は隣の辺の太い方だけ
// 縮める)、枠線の色は一番近い辺の色(太さで割った距離で比べるので、角では外側の角と内側の角を結ぶ線で分かれる。太さ 0 の辺は選ばない)
float4 border_sides_color( float4 fill, float2 p, float2 half_size, float4 radii, uint index, float aa )
{
    const ne::shader::ui_border b = g_buffers[ g_ui.buffer ].Load<ne::shader::ui_border>( g_ui.border_offset + index * sizeof( ne::shader::ui_border ) );
    const float top = b.widths.x;
    const float right = b.widths.y;
    const float bottom = b.widths.z;
    const float left = b.widths.w;
    const float outer = coverage( rounded_rect_distance( p, half_size, radii ), aa );
    const float2 inner_half = max( half_size - float2( left + right, top + bottom ) * 0.5f, 0.0f );
    const float2 inner_center = float2( left - right, top - bottom ) * 0.5f;
    const float4 inner_radii = max( radii - float4( max( top, left ), max( top, right ), max( bottom, right ), max( bottom, left ) ), 0.0f );
    const float inner = coverage( rounded_rect_distance( p - inner_center, inner_half, inner_radii ), aa );

    // 辺までの距離 ÷ 太さ(太さ 0 の辺は大きな値)
    const float big = 1e30f;
    const float4 distance = float4( p.y + half_size.y, half_size.x - p.x, half_size.y - p.y, p.x + half_size.x );
    const float4 ratio = float4( top > 0.0f ? distance.x / top : big, right > 0.0f ? distance.y / right : big,
                                 bottom > 0.0f ? distance.z / bottom : big, left > 0.0f ? distance.w / left : big );
    uint side = 0;
    float best = ratio.x;
    [unroll] for( uint i = 1; i < 4; ++i )
    {
        if( ratio[ i ] < best )
        {
            best = ratio[ i ];
            side = i;
        }
    }
    const float4 edge = premultiply( unpack_color( b.colors[ side ] ) );
    return fill * inner + edge * max( outer - inner, 0.0f );
}

// 画像の 1 点(不透明度を掛けた sRGB)に tint を掛けた色
float4 tinted_texel( float4 texel, uint tint )
{
    texel.rgb = ne_linear_to_srgb( saturate( texel.rgb ) );
    return premultiply( texel * unpack_color( tint ) );
}

// 画像の枠(9 分割)。画像の座標とその微分は、縦と横で別々に求める(部分の境目で座標が飛んでも、mip は正しく選ばれる)
float4 nine_slice_color( vs_output input, float2 p, float2 half_size, float2 pixel_dx, float2 pixel_dy, float aa )
{
    Texture2D image = g_textures[ input.colors.w ];
    float2 dimensions;
    image.GetDimensions( dimensions.x, dimensions.y );
    const ne::shader::ui_nine_slice slice = ne::shader::ui_nine_slice_of( primitive_of( input ) );
    const float4 widths = slice.widths;   // 左・上・右・下
    const float4 source = slice.source;
    const float2 tiles = slice.tiles;
    const ne::shader::nine_slice::axis across = { half_size.x * 2.0f, widths.x, widths.z, source.x, source.z, tiles.x, 1.0f / dimensions.x };
    const ne::shader::nine_slice::axis down = { half_size.y * 2.0f, widths.y, widths.w, source.y, source.w, tiles.y, 1.0f / dimensions.y };
    const float2 x = ne::shader::nine_slice::sample_at( across, p.x + half_size.x );
    const float2 y = ne::shader::nine_slice::sample_at( down, p.y + half_size.y );
    const float2 rate = float2( x.y, y.y );
    const float4 color = tinted_texel( image.SampleGrad( g_linear_clamp, float2( x.x, y.x ), pixel_dx * rate, pixel_dy * rate ), input.colors.x );
    float covered = coverage( rounded_rect_distance( p, half_size, float4( 0.0f, 0.0f, 0.0f, 0.0f ) ), aa );
    if( slice.fill == 0 )
    {
        const float2 inner_half = max( half_size - ( widths.xy + widths.zw ) * 0.5f, 0.0f );
        const float2 inner_center = ( widths.xy - widths.zw ) * 0.5f;
        if( inner_half.x > 0.0f && inner_half.y > 0.0f )
        {
            covered = max( covered - coverage( rounded_rect_distance( p - inner_center, inner_half, float4( 0.0f, 0.0f, 0.0f, 0.0f ) ), aa ), 0.0f );
        }
    }
    return color * covered;
}

// 角丸の四角の影。p と half_size は影を落とす四角のもの。
// - 外側の影: 四角の中には描かない(半透明の背景から透けて見えないように。CSS と同じ)。ただし縁の 1 ピクセルは残す
//   (四角の縁の滑らかにしたピクセルから、影の無い背景が明るい線になって見えないように)
// - 内側の影(inset): 四角の中で、ぼかした穴の外側を塗る
float4 shadow_color( vs_output input, float2 p, float2 half_size, bool inset, float aa )
{
    const ne::shader::ui_shadow shadow = ne::shader::ui_shadow_of( primitive_of( input ) );
    const ne::shader::ui_shadow_shape shape = ne::shader::ui_shape_of( shadow, inset );
    const float2 center = ( shape.rect.xy + shape.rect.zw ) * 0.5f;
    const float2 shape_half = ( shape.rect.zw - shape.rect.xy ) * 0.5f;
    const float blurred = rounded_rect_shadow( input.pixel - center, shape_half, shape.radii, shadow.sigma, aa );
    const float box = rounded_rect_distance( p, half_size, shadow.radii );
    const float covered = inset ? coverage( box, aa ) * saturate( 1.0f - blurred ) : blurred * ( 1.0f - coverage( box + aa, aa ) );
    return premultiply( unpack_color( input.colors.x ) ) * covered;
}

// 後ろをぼかした色(ne.ui が図形の前までの画面をぼかしたもの)。明るさと彩度は CSS と同じく sRGB の値のまま変える
float4 backdrop_color( vs_output input, float2 p, float2 half_size, float aa )
{
    const ne::shader::ui_backdrop backdrop = ne::shader::ui_backdrop_of( primitive_of( input ) );
    const float2 texels = float2( backdrop.texels );
    if( g_ui.backdrop == ne::shader::invalid_index || texels.x == 0.0f )
    {
        return 0.0f;
    }
    Texture2D blurred = g_textures[ g_ui.backdrop ];
    float2 dimensions;
    blurred.GetDimensions( dimensions.x, dimensions.y );
    const float2 at = clamp( ( input.position.xy - float2( backdrop.origin ) ) * backdrop.scale, 0.5f, texels - 0.5f );
    float3 color = blurred.SampleLevel( g_linear_clamp, at / dimensions, 0.0f ).rgb;
    color = lerp( ne_luminance( color ).xxx, color, backdrop.saturation ) * backdrop.brightness;
    return float4( saturate( color ), 1.0f ) * unpack_color( input.colors.x ).a * coverage( rounded_rect_distance( p, half_size, input.radii ), aa );
}

// グラデーションの色(不透明度を掛けた値で混ぜる。CSS と同じ)
float4 gradient_color( vs_output input, float aa )
{
    const ByteAddressBuffer buffer = g_buffers[ g_ui.buffer ];
    const uint base = g_ui.gradient_offset + input.colors.w * 8;
    const uint count = input.colors.y & ne::shader::ui_gradient_count_mask;
    const uint shape = ( input.colors.y >> ne::shader::ui_gradient_shape_shift ) & 0xFFu;
    const bool repeats = ( input.colors.y & ne::shader::ui_gradient_repeats ) != 0;
    const ne::shader::ui_gradient_stop first = buffer.Load<ne::shader::ui_gradient_stop>( base );
    const ne::shader::ui_gradient_stop last = buffer.Load<ne::shader::ui_gradient_stop>( base + ( count - 1 ) * sizeof( ne::shader::ui_gradient_stop ) );
    const float2 at = ne::shader::gradient::parameter( shape, input.pixel, input.extra );
    const float width = at.y * aa;
    const float start = repeats ? first.position : 0.0f;
    const float period = repeats ? last.position - first.position : 1.0f;
    const float t = repeats ? ne::shader::gradient::wrap( at.x, start, period ) : at.x;

    const float4 first_color = premultiply( unpack_color( first.color ) );
    float4 color = first_color;
    float before = first.position;
    for( uint i = 1; i < count; ++i )
    {
        const ne::shader::ui_gradient_stop s = buffer.Load<ne::shader::ui_gradient_stop>( base + i * sizeof( ne::shader::ui_gradient_stop ) );
        color = lerp( color, premultiply( unpack_color( s.color ) ), ne::shader::gradient::blend( t, before, s.position, width ) );
        before = s.position;
    }
    if( repeats || shape == ne::shader::gradient::shape_conic )
    {
        // 1 周・1 回の終わりと始まりの継ぎ目
        const float4 last_color = premultiply( unpack_color( last.color ) );
        color = lerp( last_color, color, ne::shader::gradient::blend( t, start, start, width ) );
        color = lerp( color, first_color, ne::shader::gradient::blend( t, start + period, start + period, width ) );
    }
    return color;
}

// 3D 空間の板: 物の陰なら消す・薄くする割合(1 は陰でない)
float panel_depth_factor( float4 position )
{
    const ne::shader::ui_panel panel = g_buffers[ g_ui.buffer ].Load<ne::shader::ui_panel>( g_ui.panel );
    if( panel.depth_mode == ne::shader::ui_depth_always || g_ui.depth == ne::shader::invalid_index )
    {
        return 1.0f;
    }
    // reversed-Z(手前ほど大きい)。シーンの深度はジッター込みの射影なので、少しの差は陰とみなさない
    const float scene = g_textures[ g_ui.depth ].Load( int3( int2( position.xy ), 0 ) ).r;
    const bool occluded = scene > position.z * 1.0005f + 1e-7f;
    return occluded ? ( panel.depth_mode == ne::shader::ui_depth_fade ? panel.occluded_opacity : 0.0f ) : 1.0f;
}

float4 ui_ps( vs_output input ) : SV_Target0
{
    // 画面の 1 ピクセルが図形の座標でいくつか(画面の UI で回っていなければ 1。分岐の外で微分する)
    const float2 pixel_dx = ddx( input.pixel );
    const float2 pixel_dy = ddy( input.pixel );
    const float2 list_dx = ddx( input.list_pixel );
    const float2 list_dy = ddy( input.list_pixel );
    const bool on_panel = g_ui.panel != ne::shader::ui_no_panel;
    const float aa = on_panel || input.transformed != 0 ? max( 0.5f * ( length( pixel_dx ) + length( pixel_dy ) ), 1e-4f ) : 1.0f;
    const float aa_list = on_panel ? max( 0.5f * ( length( list_dx ) + length( list_dy ) ), 1e-4f ) : 1.0f;

    const float2 center = ( input.rect.xy + input.rect.zw ) * 0.5f;
    const float2 half_size = max( ( input.rect.zw - input.rect.xy ) * 0.5f, 0.0f );
    const float2 p = input.pixel - center;

    // 画像の UV(字ならフォントの単位の座標)と微分(分岐の外で求める)
    const float2 size = max( input.rect.zw - input.rect.xy, 1e-3f );
    const float2 uv = lerp( input.extra.xy, input.extra.zw, ( input.pixel - input.rect.xy ) / size );
    const float2 uv_dx = ddx( uv );
    const float2 uv_dy = ddy( uv );

    float4 color;   // 不透明度を掛けた sRGB
    if( input.kind == ne::shader::ui_kind_glyph )
    {
        const float2 pixels_per_em = 1.0f / max( abs( uv_dx ) + abs( uv_dy ), 1e-6f );
        const float4 tint = unpack_color( input.colors.x );
        float c = _hb_gpu_slug( uv, pixels_per_em, input.colors.w );
        // 小さい字は細く見えるので、明るい色ほど少し太らせる
        c = hb_gpu_stem_darken( c, ne_luminance( tint.rgb ), hb_gpu_ppem( uv, input.colors.w ) );
        color = premultiply( tint ) * c;
    }
    else if( input.kind == ne::shader::ui_kind_glyph_effect )
    {
        color = glyph_effect_color( input, aa );
    }
    else if( input.kind == ne::shader::ui_kind_line )
    {
        const ne::shader::ui_line l = ne::shader::ui_line_of( primitive_of( input ) );
        const float d = line_distance( input.pixel, l.from, l.to, l.half_width, l.start_cap, l.end_cap, l.dash, l.gap, l.phase );
        color = premultiply( unpack_color( input.colors.x ) ) * coverage( d, aa );
    }
    else if( input.kind == ne::shader::ui_kind_plot )
    {
        color = plot_color( input, aa );
    }
    else if( input.kind == ne::shader::ui_kind_bezier )
    {
        color = bezier_color( input, aa );
    }
    else if( input.kind == ne::shader::ui_kind_nine_slice )
    {
        color = nine_slice_color( input, p, half_size, pixel_dx, pixel_dy, aa );
    }
    else if( input.kind == ne::shader::ui_kind_shadow )
    {
        color = shadow_color( input, p, half_size, false, aa );
    }
    else if( input.kind == ne::shader::ui_kind_inset_shadow )
    {
        color = shadow_color( input, p, half_size, true, aa );
    }
    else if( input.kind == ne::shader::ui_kind_backdrop )
    {
        color = backdrop_color( input, p, half_size, aa );
    }
    else
    {
        float4 fill = premultiply( unpack_color( input.colors.x ) );
        if( input.kind == ne::shader::ui_kind_gradient )
        {
            fill = gradient_color( input, aa );
        }
        else if( input.kind == ne::shader::ui_kind_image )
        {
            Texture2D image = g_textures[ input.colors.w ];
            const uint repeats = input.colors.y;
            if( repeats == 0 )
            {
                fill = tinted_texel( image.SampleGrad( g_linear_clamp, uv, uv_dx, uv_dy ), input.colors.x );
            }
            else
            {
                // 繰り返さない向きは、反対の端の色が混ざらないように端の半分の点で止める
                float2 dimensions;
                image.GetDimensions( dimensions.x, dimensions.y );
                const float2 half_texel = 0.5f / dimensions;
                const float2 inside = clamp( uv, half_texel, 1.0f - half_texel );
                const float2 at = float2( ( repeats & ne::shader::ui_repeat_x ) != 0 ? uv.x : inside.x, ( repeats & ne::shader::ui_repeat_y ) != 0 ? uv.y : inside.y );
                fill = tinted_texel( image.SampleGrad( g_linear_wrap, at, uv_dx, uv_dy ), input.colors.x );
            }
        }

        const float outer = coverage( rounded_rect_distance( p, half_size, input.radii ), aa );
        if( input.reserved != 0 )
        {
            color = border_sides_color( fill, p, half_size, input.radii, input.reserved, aa );
        }
        else if( input.border_width > 0.0f )
        {
            const float w = input.border_width;
            const float inner = coverage( rounded_rect_distance( p, max( half_size - w, 0.0f ), max( input.radii - w, 0.0f ) ), aa );
            color = fill * inner + premultiply( unpack_color( input.colors.z ) ) * max( outer - inner, 0.0f );
        }
        else
        {
            color = fill * outer;
        }
    }

    if( input.has_clip != 0 )
    {
        const float2 clip_center = ( input.clip_rect.xy + input.clip_rect.zw ) * 0.5f;
        const float2 clip_half = max( ( input.clip_rect.zw - input.clip_rect.xy ) * 0.5f, 0.0f );
        const float2 bounds_center = ( input.clip_bounds.xy + input.clip_bounds.zw ) * 0.5f;
        const float2 bounds_half = max( ( input.clip_bounds.zw - input.clip_bounds.xy ) * 0.5f, 0.0f );
        // 角丸の四角は切り抜きの座標(回っていれば逆変換で戻す)、外側との重なりは draw_list の座標。2 つの形の重なり = 覆う割合の小さい方
        float2 q = input.list_pixel;
        float aa_clip = aa_list;
        if( input.clip_transformed != 0 )
        {
            const float2x2 inverse = float2x2( input.clip_inverse.x, input.clip_inverse.z, input.clip_inverse.y, input.clip_inverse.w );
            q = mul( inverse, input.list_pixel ) + input.clip_inverse_offset;
            aa_clip = on_panel ? max( 0.5f * ( length( mul( inverse, list_dx ) ) + length( mul( inverse, list_dy ) ) ), 1e-4f )
                               : max( 0.5f * ( length( input.clip_inverse.xy ) + length( input.clip_inverse.zw ) ), 1e-4f );
        }
        color *= min( coverage( rounded_rect_distance( q - clip_center, clip_half, input.clip_radii ), aa_clip ),
                      coverage( rounded_rect_distance( input.list_pixel - bounds_center, bounds_half, float4( 0.0f, 0.0f, 0.0f, 0.0f ) ), aa_list ) );
    }
    if( on_panel )
    {
        color *= panel_depth_factor( input.position );
    }
    if( g_ui.linear_output != 0 && color.a > 0.0f )
    {
        // sRGB の RTV: ハードウェアが線形の値を混ぜて符号化する(不透明な所はバックバッファと同じ色。半透明の縁は線形で混ざる)
        color.rgb = ne_srgb_to_linear( saturate( color.rgb / color.a ) ) * color.a;
    }
    return color;
}
