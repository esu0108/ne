// 地形の水面(ne.terrain_water)。height_field の水面の層を、地面と同じノードの格子(CDLOD)で描く(terrain_common.hlsli)。
// ライティングの後に、scene_color のコピーを読みながら scene_color に描き、深度とモーションベクトルも書く(後の空気遠近と TAA が水面を見る)。
// - 波: 向き・波長・位相を散らした波(波の表 terrain_water_frame::waves)の傾きを足した法線。遠くでは 1 ピクセルの幅より細かい波を消し、消した分を反射の粗さに回す
// - 映り込み: 環境(ne/environment.hlsli。空の環境光があれば空)を反射の向きで読み、Fresnel(水の F0 = 0.02)で混ぜる。太陽の照り返しは GGX
//   地形と画面内の物は、半分の解像度で求めた平らな鏡の反射(terrain_water_reflections.hlsl。traced_reflection())を波でずらして読む。
//   terrain_water_guide_ps はその前に描く水面の深度。反射はジッターなしの画面で持つ。モーションベクトルは、映り込みの明るさの割合だけ
//   像(鏡の向こうの点)の動きに寄せる(TAA が映り込みを水面の動きで読むと、カメラを動かしたときに像が揺れる)
// - 水の中: 水を描く前の色を、波で少しずらして読み、水の中を通る長さ(水面から地面まで ÷ 視線の上向きの成分)で吸収し、散った光を足す
// - 水底の光の網(コースティクス): terrain_caustics.hlsl が作ったテクスチャを水底の位置で読み、水の中の景色の太陽の光の分を明るく・暗くする
// - ほぼ垂直な水面(滝の上端の段)は描かない
// - 流れ(水の計算 terrain_frame::water か、遠景の層の流れ layer_flow)の速い所は、格子の水面の波を流れに乗せて流し、流れが摩擦で失う力の大きい所に泡を出す
//   (流れの無い湖・海は、波がそのまま進む)
// - 波の育ち: 風の波は水際までの距離(吹送距離)で長い波から減らし(細い川・池は細かいさざ波だけ)、流れの速い所は流れの乱れで短い波を立てる
//   (wave_growth_at。淵の遅い所は静かで空が映り、瀬は細かく波立つ)
// 水を描く前の scene_color のコピーは terrain_water_copy.hlsl、波の決まりは C++ の engine/src/terrain/water_waves.h

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/brdf.hlsli"
#include "ne/environment.hlsli"
#include "ne/view.hlsli"

#include "interop/shallow_water.h"
#include "interop/terrain.h"
#include "interop/water_reflections.h"
#include "interop/wave_range.h"

ConstantBuffer<ne::shader::terrain_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_water_frame> g_frame : register( b1, space0 );

#define NE_TERRAIN_FRAME g_frame.terrain
#include "terrain_common.hlsli"
#include "terrain_waves.hlsli"

struct water_vs_output
{
    float4 position      : SV_Position;
    float3 world         : POSITION0;
    float4 current_clip  : MOTION0;
    float4 previous_clip : MOTION1;
};

water_vs_output terrain_water_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    // 格子は地面と同じ(形の寄せ方も地面の高さで測る)。高さだけ描く水面に(遠景の層の穴の縁と中は内側の層の水面。terrain_vertex_level)
    const float3 ground = terrain_vertex( vertex_id, instance_id );
    const float3 world = float3( ground.x, terrain_vertex_level( ground.xz, true ), ground.z );
    water_vs_output output;
    output.position = mul( ne_view.view_projection, float4( world, 1.0f ) );
    output.world = world;
    output.current_clip = mul( ne_view.unjittered_view_projection, float4( world, 1.0f ) );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( world, 1.0f ) );   // 水面は動かない(波は法線だけ)
    return output;
}

// 0〜1 の擬似乱数(整数から。泡のノイズの格子の値)
float foam_hash( uint n )
{
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    return float( n & 0x7fffffffu ) / 2147483647.0f;
}

// その場所で立っている波(波の表のどの波がどれだけ育っているか。式は ne::shader::terrain_water)
struct water_wave_growth
{
    float wind_longest;     // 風の波が育つ一番長い波長(メートル。吹送距離から)
    float ripple;           // 流れの乱れのさざ波の強さ(0〜1)
    float ripple_longest;   // 流れの乱れで立つ一番長い波長(メートル)
};

// その場所の波の育ち: 風の波は水際までの距離(吹送距離)から、流れのさざ波は流れが摩擦で失う力 power(W/m²)と流れの速さ speed から
water_wave_growth wave_growth_at( float2 xz, float power, float speed )
{
    water_wave_growth growth;
    growth.wind_longest = g_frame.wave_longest;
    if( g_frame.fetch_cover != ne::shader::invalid_index )
    {
        const float shore = ne::shader::terrain_water::shore_distance( terrain_cover_of( g_frame.fetch_cover, xz ) );
        growth.wind_longest = ne::shader::terrain_water::wind_longest( g_frame.wave_longest, shore, g_frame.fetch_full );
    }
    growth.ripple = smoothstep( g_frame.ripple_power_start, g_frame.ripple_power_end, power );
    growth.ripple_longest = ne::shader::terrain_water::ripple_longest( speed, g_frame.ripple_shortest, g_frame.ripple_longest );
    return growth;
}

struct water_ps_output
{
    float4 color  : SV_Target0;   // scene_color
    float2 motion : SV_Target1;   // motion_vectors
};

// 水底の光の網(terrain_caustics.hlsl のテクスチャ)の明るさ(平均 1)。bed は水底の位置、depth は水深、footprint は 1 ピクセルの幅(メートル)
float water_caustics( float2 bed, float depth, float footprint )
{
    // テクスチャの位置は、太陽がまっすぐ屈折して届く向きに沿って水面へ戻したもの
    const float3 straight = refract( -g_frame.sun_direction, float3( 0.0f, 1.0f, 0.0f ), ne::shader::terrain_water_eta );
    const float2 surface = bed - depth * straight.xz / max( -straight.y, 0.05f );
    const float lod = log2( max( footprint / g_frame.caustics_texel, 1.0f ) );
    const float4 slices = g_textures[ g_frame.caustics ].SampleLevel( g_linear_wrap, surface / g_frame.caustics_size, lod );
    // 水深 0 は一様。作った水深(terrain_caustics_first_depth の 1・2・4・8 倍)の間は混ぜ、その先は一番深いもの
    const float first = ne::shader::terrain_caustics_first_depth;
    float light = lerp( 1.0f, slices.x, saturate( depth / first ) );
    if( depth > first )
    {
        const float s = min( log2( depth / first ), float( ne::shader::terrain_caustics_slices - 1u ) );
        const uint i = min( uint( s ), ne::shader::terrain_caustics_slices - 2u );
        light = lerp( slices[ i ], slices[ i + 1u ], s - float( i ) );
    }
    // 一番小さい mip より粗く見る所は一様へ
    return lerp( light, 1.0f, saturate( lod - ( ne::shader::terrain_caustics_vanish_mip - 1.0f ) ) );
}

// 水の色の部分(調べる表示で 1 つずつ見る)
struct water_parts
{
    float3 below;        // 水の中の景色(屈折・吸収・散った光)
    float3 reflection;   // 映り込み
    float3 sun;          // 太陽の照り返し
    float fresnel;
    float3 light;        // 水面の上の光(泡を照らす)
    float distance;      // 映り込みの当たった距離(鏡の向こうの点。外れは water_reflection_miss)
};

float3 water_compose( water_parts p ) { return lerp( p.below, p.reflection, p.fresnel ) + p.sun; }

// 調べる表示(debug。interop の terrain_water_debug_*)。0 なら color のまま
// flow は流れの速さ(4 m/s で 1)、rapid は瀬の泡の強さ
float3 water_debug( float3 color, water_parts p, float3 n, float depth, float2 flow, float rapid )
{
    switch( g_frame.debug )
    {
    case ne::shader::terrain_water_debug_normal: return n * 0.5f + 0.5f;
    case ne::shader::terrain_water_debug_depth: return depth > 0.0f ? saturate( depth ).xxx : float3( 1.0f, 0.0f, 0.0f );
    case ne::shader::terrain_water_debug_below: return p.below;
    case ne::shader::terrain_water_debug_reflection: return p.reflection * p.fresnel + p.sun;
    case ne::shader::terrain_water_debug_flow: return float3( flow * 0.5f + 0.5f, saturate( rapid ) );
    default: return color;
    }
}

// 地形と画面内の物の映り込み(interop/water_reflections.h): 平らな鏡で求めた反射を、波で曲がった向き r に合わせてずらして読む。
// r の先の当たった所(距離 distance は平らな鏡で求めた値)を水面で折り返した点(鏡の向こうの点)が、平らな鏡でそれを映すピクセル。
// 反射はジッターなしの画面で持っているので、ジッターなしの行列で読む(このピクセル自体はジッターありの位置なので、色は正しくジッターする)。
// 当たらなかった所は sky(空の映り込み)。粗い水面(alpha が大きい)ほど sky に寄せる(反射はぼかしていない)
float3 traced_reflection( float2 screen, float3 world, float3 r, float distance, float alpha, float3 sky )
{
    float3 beyond = world + r * distance;
    beyond.y = 2.0f * world.y - beyond.y;
    const float4 clip = mul( ne_view.unjittered_view_projection, float4( beyond, 1.0f ) );
    const float2 at = clip.w > 0.0f ? ne_ndc_to_uv( clip.xy / clip.w ) : screen / ne_view.viewport_size;
    const float4 traced = g_textures[ g_frame.reflection ].SampleLevel( g_linear_clamp, at, 0.0f );
    const float3 mirror = traced.rgb + sky * ( 1.0f - saturate( traced.a ) );
    return lerp( mirror, sky, smoothstep( 0.15f, 0.45f, alpha ) );
}

// 映り込みの像のモーションベクトル: 像は鏡の向こうの点(視線をまっすぐ当たった距離だけ延ばした所)にあるように動く
// (外れ・空は遠く、カメラを回したときだけ動く)。水面そのものの動きとは、カメラを動かしたときの視差だけ違う
float2 image_motion( float3 world, float distance )
{
    const float3 image = world + normalize( world - ne_view.camera_position ) * distance;
    const float4 current = mul( ne_view.unjittered_view_projection, float4( image, 1.0f ) );
    const float4 previous = mul( ne_view.previous_view_projection, float4( image, 1.0f ) );
    return ne_clip_to_uv( current ) - ne_clip_to_uv( previous );
}

// 水の色。world は水面、n は法線、depth は水面から地面まで、slope は屈折のずらし(波の傾き)、caustics は水底の光の網の明るさ(平均 1)、
// lost は消した波の傾きの分散(反射の粗さに回す。傾きの分散 = GGX の α²)
water_parts water_color( float2 screen, float3 world, float3 n, float depth, float2 slope, float caustics, float lost )
{
    const float3 v = normalize( ne_view.camera_position - world );
    const float n_dot_v = max( dot( n, v ), 1e-3f );
    const float fresnel = ne_f_schlick_scalar( 0.02f, n_dot_v );

    // 映り込み(地平線より下を向いた反射は地平線へ寄せる)
    const ne::shader::environment_light environment = ne_read_environment( g_frame.environment );
    float3 r = reflect( -v, n );
    r.y = max( r.y, 0.02f );
    const float alpha = sqrt( max( g_frame.roughness * g_frame.roughness * g_frame.roughness * g_frame.roughness + lost, 1e-6f ) );
    r = normalize( r );
    float3 reflection = ne_environment_radiance( environment, r, sqrt( alpha ) );
    float distance = ne::shader::water_reflection_miss;
    if( g_frame.reflection != ne::shader::invalid_index )
    {
        distance = g_textures[ g_frame.reflection_distance ].SampleLevel( g_point_clamp, screen / ne_view.viewport_size, 0.0f ).r;
        reflection = traced_reflection( screen, world, r, distance, alpha, reflection );
    }

    // 太陽の照り返し
    const float3 l = g_frame.sun_direction;
    const float n_dot_l = saturate( dot( n, l ) );
    const float3 h = normalize( l + v );
    const float specular = ne_d_ggx( saturate( dot( n, h ) ), alpha ) * ne_v_smith_ggx_correlated( n_dot_v, n_dot_l, alpha ) *
                           ne_f_schlick_scalar( 0.02f, saturate( dot( v, h ) ) );
    const float3 sun = g_frame.sun_illuminance * ( specular * n_dot_l );

    // 水の中: コピーした色をずらして読み、通る長さで吸収し、散った光を足す
    const float2 uv = screen / ne_view.viewport_size;
    const float2 offset = slope * ( g_frame.refraction * saturate( depth * 0.5f ) );
    float3 background = g_textures[ g_frame.background ].SampleLevel( g_linear_clamp, uv + offset, 0.0f ).rgb;
    const float path = min( depth / max( v.y, 0.05f ), 400.0f );
    const float3 transmittance = exp( -g_frame.absorption * path );
    const float3 sun_light = g_frame.sun_illuminance * ( saturate( l.y ) / ne_pi );
    const float3 light = ne_ambient_irradiance( environment, float3( 0.0f, 1.0f, 0.0f ) ) + sun_light;
    // 水底の光の網: 水の中の景色のうち、太陽の光の分だけを明るく・暗くする(景色の明るさのうち太陽の分は、水面の上の光と同じ割合とみなす。
    // 影の中かどうかはここでは分からない)
    background *= 1.0f + ( caustics - 1.0f ) * ( ne_luminance( sun_light ) / max( ne_luminance( light ), 1e-6f ) );
    const float3 scattered = g_frame.scattering * light * ( 1.0f - transmittance );
    const float3 below = background * transmittance + scattered;
    water_parts parts;
    parts.below = below;
    parts.reflection = reflection;
    parts.sun = sun;
    parts.fresnel = fresnel;
    parts.distance = distance;
    parts.light = light;
    return parts;
}

// ---------------------------------------------------------------------------------------------
// 格子の水面(水の計算があれば、その流れに乗せる)
// ---------------------------------------------------------------------------------------------

// 模様を流れに乗せるときの値(water_patterns_at())
static const float flow_period = 1.6f;   // 模様を下流へずらしては場所を変える周期(秒)
// 模様を流れに乗せ始める・全部乗せる流れの速さ(m/s)
static const float flow_ride_start = 0.05f;
static const float flow_ride_end = 0.3f;

// サンプル p の流れの速さ(m/s。両側の面の流量の平均 ÷ 水深)と水深
float3 flow_sample( int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
    const uint entry = terrain_water_entry( p );
    if( entry == ne::shader::shallow_water_no_slot )
    {
        return 0.0f;
    }
    const float depth = asfloat( g_buffers[ g_frame.terrain.water.depth ].Load( terrain_water_address( entry, p ) ) );
    return float3( terrain_water_flow( p ) / max( depth, 0.05f ), depth );   // 薄い膜で速さが飛ばないように
}

// ワールドの x, z の流れの速さ(.xy)と水深(.z)。サンプルの間は双線形
float3 flow_at( float2 world_xz )
{
    const float2 s = ( world_xz - g_draw.origin ) / g_draw.spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const int2 p = int2( base );
    return lerp( lerp( flow_sample( p ), flow_sample( p + int2( 1, 0 ) ), f.x ), lerp( flow_sample( p + int2( 0, 1 ) ), flow_sample( p + int2( 1, 1 ) ), f.x ),
                 f.y );
}

// 遠景の層のサンプル p の流れの速さ(m/s。far_layer_source::flow)と水深(描く水面 − 地面)
float3 layer_flow_sample( int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
    const float2 velocity = asfloat( g_buffers[ g_frame.layer_flow ].Load2( ( uint( p.y ) * g_draw.samples_x + uint( p.x ) ) * 8u ) );
    const float2 h = terrain_sample2( p );
    return float3( velocity, max( h.y - h.x, 0.0f ) );
}

// ワールドの x, z の遠景の層の流れの速さ(.xy)と水深(.z)。サンプルの間は双線形
float3 layer_flow_at( float2 world_xz )
{
    const float2 s = ( world_xz - g_draw.origin ) / g_draw.spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const int2 p = int2( base );
    return lerp( lerp( layer_flow_sample( p ), layer_flow_sample( p + int2( 1, 0 ) ), f.x ),
                 lerp( layer_flow_sample( p + int2( 0, 1 ) ), layer_flow_sample( p + int2( 1, 1 ) ), f.x ), f.y );
}

// 流れが摩擦で失う力(面積あたり W/m²。Manning の摩擦 ρ g n² |v|³ / h^(1/3))。速く浅い所ほど大きい(薄い膜で飛ばないよう水深は 5 cm から)
float flow_power( float2 velocity, float depth )
{
    const float speed = length( velocity );
    return 1000.0f * 9.81f * g_frame.foam_manning * g_frame.foam_manning * speed * speed * speed / pow( max( depth, 0.05f ), 1.0f / 3.0f );
}

// 泡の模様の値ノイズ(0〜1)
float foam_noise( float2 p )
{
    const float2 c = floor( p );
    const float2 f = p - c;
    const float2 u = f * f * ( 3.0f - 2.0f * f );
    const float a = foam_hash( asuint( int( c.x ) ) * 73856093u ^ asuint( int( c.y ) ) * 19349663u );
    const float b = foam_hash( asuint( int( c.x ) + 1 ) * 73856093u ^ asuint( int( c.y ) ) * 19349663u );
    const float d = foam_hash( asuint( int( c.x ) ) * 73856093u ^ asuint( int( c.y ) + 1 ) * 19349663u );
    const float e = foam_hash( asuint( int( c.x ) + 1 ) * 73856093u ^ asuint( int( c.y ) + 1 ) * 19349663u );
    return lerp( lerp( a, b, u.x ), lerp( d, e, u.x ), u.y );
}

// 流れに乗せた泡(地図の座標。流れの向きで回さない: 向きが場所で変わると、遠い座標ほど模様が飛ぶ)
float flow_foam( float2 xz, float rapid )
{
    const float foam = foam_noise( xz / 0.7f ) * 0.6f + foam_noise( xz / 0.3f + 5.1f ) * 0.4f;
    return saturate( ( foam - 0.55f + 0.12f * rapid ) * 2.5f );
}

// 水面の模様(波・水底の光の網・瀬の泡)を読む位置と重み。流れの速い所は模様を流れに乗せる(フローマップ: 下流へ flow_period 秒だけ
// ずらしては場所を変える 2 つの組を、半周期ずらして重ねる。時刻 × 速さでずらし続けると、速さが場所で違う所ほど模様が伸び縮みし続ける)。流れの無い所(湖・海)はその場で読む: 乗せると流れが 0 でも模様が
// flow_period ごとに入れ替わり、波が進まずに脈打って見える
static const uint water_pattern_count = 3;   // 流れに乗せた 2 つの組と、その場
struct water_patterns
{
    float2 at[ water_pattern_count ];
    float weight[ water_pattern_count ];   // 合計 1
};

water_patterns water_patterns_at( float2 xz, float2 flow )
{
    const float riding = smoothstep( flow_ride_start, flow_ride_end, length( flow ) );
    water_patterns patterns;
    [unroll] for( uint k = 0u; k < 2u; ++k )
    {
        const float cycle = g_frame.time / flow_period + 0.5f * float( k );
        const float t = frac( cycle );
        const float2 jump = float2( frac( floor( cycle ) * 0.618f ), frac( floor( cycle ) * 0.382f + 0.5f * float( k ) ) ) * 37.0f;
        patterns.at[ k ] = xz + jump - flow * ( flow_period * t );
        patterns.weight[ k ] = riding * ( 1.0f - abs( 1.0f - 2.0f * t ) );
    }
    patterns.at[ 2 ] = xz;
    patterns.weight[ 2 ] = 1.0f - riding;
    return patterns;
}

// 水面の波(模様の組を重みで重ねたもの)
struct water_wave_sum
{
    float2 slope;   // 傾き(dh/dx, dh/dz)
    // 1 ピクセルの幅より短くて消した波の傾きの分散(x と z の合計): 見分けられない細かい波も光を散らすので、呼ぶ側が反射の粗さに回す
    // (消すだけだと遠くの水面が平らな鏡になり、太陽の照り返しが光の帯にならない)
    float lost;
    float share;    // 育っている波の傾きの大きさの、波の表全部に対する割合(傾きの二乗平均の平方根の比。水底の光の網の強さに掛ける)
};

// 波の表の波長(interop/wave_range.h に渡す)
struct surface_wave_table
{
    float wave_length( uint i ) { return g_frame.waves[ i ].wave_length; }
};

// 波の表(terrain_water_frame::waves)の波を、growth の強さで模様の組ごとに足す。波の強さと消し方は場所だけで決まるので、波ごとに 1 回求める。
// 育っていない長い波は飛ばし、形に出ない短い波は粗さの分だけをまとめて足す(interop/wave_range.h)
water_wave_sum pattern_waves( water_patterns patterns, float footprint, water_wave_growth growth )
{
    water_wave_sum sum;
    sum.slope = float2( 0.0f, 0.0f );
    const surface_wave_table table;
    const ne::shader::wave_range::range range =
        ne::shader::wave_range::find( table, g_frame.wave_count, growth.wind_longest, growth.ripple, growth.ripple_longest, footprint );
    const float tail_power = range.tail < g_frame.wave_count ? g_frame.waves[ range.tail ].power_after : 0.0f;
    const float total_power = g_frame.wave_count > 0u ? g_frame.waves[ 0 ].power_after : 0.0f;
    float grown_power = tail_power;
    sum.lost = 0.5f * tail_power;
    for( uint i = range.first; i < range.tail; ++i )
    {
        const ne::shader::terrain_wave wave = g_frame.waves[ i ];
        const float power = wave.steep * wave.steep;
        const float grown = ne::shader::terrain_water::wave_grown( wave.wave_length, growth.wind_longest, growth.ripple, growth.ripple_longest );
        grown_power += power * grown * grown;
        const float fade = ne::shader::terrain_water::wave_fade( wave.wave_length, footprint );
        sum.lost += 0.5f * power * grown * grown * ( 1.0f - fade * fade );
        if( fade * grown <= 0.0f )
        {
            continue;
        }
        float2 slope = float2( 0.0f, 0.0f );
        [unroll] for( uint k = 0u; k < water_pattern_count; ++k )
        {
            if( patterns.weight[ k ] > 0.0f )
            {
                slope += terrain_wave_slope( wave, patterns.at[ k ], g_frame.time ) * patterns.weight[ k ];
            }
        }
        sum.slope += slope * ( fade * grown );
    }
    sum.share = total_power > 0.0f ? sqrt( grown_power / total_power ) : 1.0f;
    return sum;
}

// 水底の光の網の明るさ(平均 1。無ければ 1): 視線をまっすぐ延ばして水底に当たる所で読む。瀬の泡の所は消す。
// strength は網の強さ(育っている波の割合。静かな水面ほど網も弱い)
float pattern_caustics( water_patterns patterns, float3 world, float depth, float footprint, float rapid, float strength )
{
    if( g_frame.caustics == ne::shader::invalid_index || depth <= 0.0f )
    {
        return 1.0f;
    }
    // 見える画素が無いフレームは網を作っていない(テクスチャの中身は決まっていない)
    if( g_frame.caustics_use != ne::shader::invalid_index &&
        g_buffers[ g_frame.caustics_use ].Load<ne::shader::terrain_caustics_use>( 0 ).used == 0u )
    {
        return 1.0f;
    }
    const float3 to_camera = normalize( ne_view.camera_position - world );
    const float2 to_bed = -to_camera.xz * ( depth / max( to_camera.y, 0.2f ) );
    float light = 0.0f;
    [unroll] for( uint k = 0u; k < water_pattern_count; ++k )
    {
        if( patterns.weight[ k ] > 0.0f )
        {
            light += water_caustics( patterns.at[ k ] + to_bed, depth, footprint ) * patterns.weight[ k ];
        }
    }
    return 1.0f + ( min( light, ne::shader::terrain_caustics_max_gain ) - 1.0f ) * ( g_frame.caustics_strength * strength * ( 1.0f - rapid ) );
}

// 瀬の泡(0〜1)
float pattern_foam( water_patterns patterns, float rapid )
{
    float foam = 0.0f;
    [unroll] for( uint k = 0u; k < water_pattern_count; ++k )
    {
        if( patterns.weight[ k ] > 0.0f )
        {
            foam += flow_foam( patterns.at[ k ], rapid ) * patterns.weight[ k ];
        }
    }
    return foam;
}

// 水面の深度だけ(半分の解像度。水面の反射のトレースが読む。terrain_water_ps と同じ所を捨てる)
void terrain_water_guide_ps( water_vs_output input )
{
    const float3 world = input.world;
    if( terrain_in_hole_interior( world.xz ) )
    {
        discard;
    }
    const float3 face = cross( ddy( world ), ddx( world ) );
    if( abs( face.y ) < 0.4f * length( face ) )
    {
        discard;
    }
}

water_ps_output terrain_water_ps( water_vs_output input )
{
    const float3 world = input.world;
    if( terrain_in_hole_interior( world.xz ) )
    {
        discard;   // 遠景の層: 穴の中は内側の層が描く
    }
    // ほぼ垂直な水面(滝の上端の段。地形の格子の 2 m で水面が大きく下がる所)は描かない(滝の幕 ne.terrain_waterfalls が覆う)
    const float3 face = cross( ddy( world ), ddx( world ) );
    if( abs( face.y ) < 0.4f * length( face ) )
    {
        discard;
    }
    const float ground = terrain_height( world.xz );
    const float depth = max( world.y - ground, 0.0f );   // 地面より下の水面(岸の外に伸ばした所)は深度テストで地面に隠れる
    const float footprint = length( fwidth( world.xz ) );

    // 流れ(水の計算か、遠景の層の生成の川の流れ)。流れが失う力の大きい所(瀬)は荒く、泡を出す
    float2 flow = 0.0f;
    float power = 0.0f;
    float rapid = 0.0f;
    const bool layer_flow = g_frame.layer_flow != ne::shader::invalid_index;
    if( terrain_has_simulation() || layer_flow )
    {
        const float3 at = layer_flow ? layer_flow_at( world.xz ) : flow_at( world.xz );
        flow = at.xy;
        power = flow_power( flow, at.z );
        rapid = g_frame.rapids * smoothstep( g_frame.foam_power_start, g_frame.foam_power_end, power );
    }
    const water_wave_growth growth = wave_growth_at( world.xz, power, length( flow ) );
    const water_patterns patterns = water_patterns_at( world.xz, flow );
    const float rough = 1.0f + 3.0f * rapid;
    const water_wave_sum waves = pattern_waves( patterns, footprint, growth );
    const float2 slope = waves.slope * rough;
    const float lost = waves.lost * rough * rough;
    const float caustics = pattern_caustics( patterns, world, depth, footprint, rapid, waves.share );
    const float3 n = normalize( float3( -slope.x, 1.0f, -slope.y ) );
    const water_parts parts = water_color( input.position.xy, world, n, depth, slope / rough, caustics, lost );
    float3 color = water_compose( parts );
    float foam_mix = 0.0f;
    if( rapid > 0.0f )
    {
        const float foam = pattern_foam( patterns, rapid );
        foam_mix = rapid * 0.9f * lerp( foam, 0.25f, saturate( footprint / 0.6f ) );
        color = lerp( color, g_frame.foam_color * parts.light / ne_pi, foam_mix );
    }
    // モーションベクトル: 1 ピクセルに動きは 1 つなので、光の多い層の動きに寄せる。映り込みと太陽の照り返しは像(鏡の向こう)の動き、
    // 水の中の景色と泡は水面の動き。割合はそのピクセルの明るさのうち映り込みの分(TAA が前のフレームの色を正しい所から読む)
    const float3 mirrored = ( parts.reflection * parts.fresnel + parts.sun ) * ( 1.0f - foam_mix );
    const float share = saturate( ne_luminance( mirrored ) / max( ne_luminance( color ), 1e-6f ) );
    const float2 surface_motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    water_ps_output output;
    output.color = float4( water_debug( color, parts, n, depth, flow / 4.0f, rapid ), 1.0f );
    output.motion = lerp( surface_motion, image_motion( world, parts.distance ), share );
    return output;
}
