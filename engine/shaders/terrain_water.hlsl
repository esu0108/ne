// 地形の水面(ne.terrain_water)。height_field の水面の層を、地面と同じノードの格子(CDLOD)で描く(terrain_common.hlsli)。
// ライティングの後に、scene_color のコピーを読みながら scene_color に描き、深度とモーションベクトルも書く(後の空気遠近と TAA が水面を見る)。
// - 波: 向き・波長・位相を散らした 12 の波と、流れるノイズのさざ波の傾きを足した法線(遠くでは 1 ピクセルの幅より細かい波を消す)
// - 映り込み: 環境(ne/environment.hlsli。空の環境光があれば空)を反射の向きで読み、Fresnel(水の F0 = 0.02)で混ぜる。太陽の照り返しは GGX
// - 水の中: 水を描く前の色を、波で少しずらして読み、水の中を通る長さ(水面から地面まで ÷ 視線の上向きの成分)で吸収し、散った光を足す
// - ほぼ垂直な水面(滝の上端の段)は描かない
// - 流れ(水の計算 terrain_frame::water か、遠景の層の流れ layer_flow)があれば、格子の水面の波を流れに乗せて流し、流れが摩擦で失う力の大きい所に泡を出す
// 水を描く前の scene_color のコピーは terrain_water_copy.hlsl

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/brdf.hlsli"
#include "ne/environment.hlsli"
#include "ne/view.hlsli"

#include "interop/shallow_water.h"
#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_water_frame> g_frame : register( b1, space0 );

#define NE_TERRAIN_FRAME g_frame.terrain
#include "terrain_common.hlsli"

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

// 0〜1 の擬似乱数(整数から。波ごとの向き・波長・位相と、ノイズの格子の値)
float wave_hash( uint n )
{
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    return float( n & 0x7fffffffu ) / 2147483647.0f;
}

// 値ノイズの傾き(p はノイズの格子の単位。5 次の補間で傾きも滑らか)。値は −1〜1
float2 noise_gradient( float2 p )
{
    const float2 cell = floor( p );
    const float2 f = p - cell;
    const float2 u = f * f * f * ( f * ( f * 6.0f - 15.0f ) + 10.0f );
    const float2 du = 30.0f * f * f * ( f * ( f - 2.0f ) + 1.0f );
    const int2 c = int2( cell );
    const float a = wave_hash( asuint( c.x ) * 1597334677u ^ asuint( c.y ) * 3812015801u ) * 2.0f - 1.0f;
    const float b = wave_hash( asuint( c.x + 1 ) * 1597334677u ^ asuint( c.y ) * 3812015801u ) * 2.0f - 1.0f;
    const float d = wave_hash( asuint( c.x ) * 1597334677u ^ asuint( c.y + 1 ) * 3812015801u ) * 2.0f - 1.0f;
    const float e = wave_hash( asuint( c.x + 1 ) * 1597334677u ^ asuint( c.y + 1 ) * 3812015801u ) * 2.0f - 1.0f;
    const float k = a - b - d + e;
    return du * float2( ( b - a ) + k * u.y, ( d - a ) + k * u.x );
}

// 波の傾き(dh/dx, dh/dz)。fade で細かい波から消す(1 ピクセルの幅より短い波はちらつく)
// - 12 の波: 波長は wave_length から 0.72 倍ずつ短く(少しばらつかせる)、向きは風の向きの ±63° に散らし、位相もばらばら。
//   どの波も同じ険しさ(振幅 ∝ 波長)。4 つの波では縞と格子の模様がはっきり見えた
// - 流れるノイズ 2 つ: 波の重なりの規則を崩す(さざ波)
float2 wave_slope( float2 xz, float time, float footprint )
{
    static const uint wave_count = 12;
    static const float wind_angle = 0.6f;   // 風の向き(ラジアン。x から z へ)
    const float steepness = g_frame.wave_height / g_frame.wave_length;
    float2 slope = float2( 0.0f, 0.0f );
    float wave_length = g_frame.wave_length;
    [unroll]
    for( uint i = 0; i < wave_count; ++i )
    {
        const float jitter = wave_hash( i * 3u + 1u );
        const float spread = wave_hash( i * 3u + 2u );
        const float phase = wave_hash( i * 3u + 3u ) * 2.0f * ne_pi;
        const float length_i = wave_length * lerp( 0.85f, 1.15f, jitter );
        const float angle = wind_angle + ( spread - 0.5f ) * 2.2f;
        const float2 direction = float2( cos( angle ), sin( angle ) );
        const float k = 2.0f * ne_pi / length_i;
        const float speed = sqrt( 9.81f / k ) * g_frame.wave_speed;   // 深い水の波の速さ
        const float fade = saturate( 1.0f - footprint * 2.0f / length_i );
        const float a = steepness * length_i * 0.28f * fade;
        slope += direction * ( a * k * cos( k * ( dot( direction, xz ) - speed * time ) + phase ) );
        wave_length *= 0.72f;
    }
    // さざ波: 3 m と 1.1 m の格子のノイズを、違う向きに流す
    const float2 drift = float2( cos( wind_angle ), sin( wind_angle ) ) * ( time * g_frame.wave_speed );
    const float ripple = g_frame.wave_height / g_frame.wave_length * 1.8f;
    slope += noise_gradient( ( xz + drift * 0.6f ) / 3.0f ) * ( ripple * saturate( 1.0f - footprint * 2.0f / 3.0f ) );
    slope += noise_gradient( ( xz.yx * float2( 1.0f, -1.0f ) + drift * 0.35f ) / 1.1f ) * ( ripple * 0.6f * saturate( 1.0f - footprint * 2.0f / 1.1f ) );
    return slope;
}

struct water_ps_output
{
    float4 color  : SV_Target0;   // scene_color
    float2 motion : SV_Target1;   // motion_vectors
};

// 水の色の部分(調べる表示で 1 つずつ見る)
struct water_parts
{
    float3 below;        // 水の中の景色(屈折・吸収・散った光)
    float3 reflection;   // 映り込み
    float3 sun;          // 太陽の照り返し
    float fresnel;
    float3 light;        // 水面の上の光(泡を照らす)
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

// 水の色。world は水面、n は法線、depth は水面から地面まで、slope は屈折のずらし(波の傾き)
water_parts water_color( float2 screen, float3 world, float3 n, float depth, float2 slope )
{
    const float3 v = normalize( ne_view.camera_position - world );
    const float n_dot_v = max( dot( n, v ), 1e-3f );
    const float fresnel = ne_f_schlick_scalar( 0.02f, n_dot_v );

    // 映り込み(地平線より下を向いた反射は地平線へ寄せる)
    const ne::shader::environment_light environment = ne_read_environment( g_frame.environment );
    float3 r = reflect( -v, n );
    r.y = max( r.y, 0.02f );
    const float3 reflection = ne_environment_radiance( environment, normalize( r ), g_frame.roughness );

    // 太陽の照り返し
    const float3 l = g_frame.sun_direction;
    const float n_dot_l = saturate( dot( n, l ) );
    const float3 h = normalize( l + v );
    const float alpha = max( g_frame.roughness * g_frame.roughness, 1e-3f );
    const float specular = ne_d_ggx( saturate( dot( n, h ) ), alpha ) * ne_v_smith_ggx_correlated( n_dot_v, n_dot_l, alpha ) *
                           ne_f_schlick_scalar( 0.02f, saturate( dot( v, h ) ) );
    const float3 sun = g_frame.sun_illuminance * ( specular * n_dot_l );

    // 水の中: コピーした色をずらして読み、通る長さで吸収し、散った光を足す
    const float2 uv = screen / ne_view.viewport_size;
    const float2 offset = slope * ( g_frame.refraction * saturate( depth * 0.5f ) );
    const float3 background = g_textures[ g_frame.background ].SampleLevel( g_linear_clamp, uv + offset, 0.0f ).rgb;
    const float path = min( depth / max( v.y, 0.05f ), 400.0f );
    const float3 transmittance = exp( -g_frame.absorption * path );
    const float3 light = ne_ambient_irradiance( environment, float3( 0.0f, 1.0f, 0.0f ) ) + g_frame.sun_illuminance * ( saturate( l.y ) / ne_pi );
    const float3 scattered = g_frame.scattering * light * ( 1.0f - transmittance );
    const float3 below = background * transmittance + scattered;
    water_parts parts;
    parts.below = below;
    parts.reflection = reflection;
    parts.sun = sun;
    parts.fresnel = fresnel;
    parts.light = light;
    return parts;
}

// ---------------------------------------------------------------------------------------------
// 格子の水面(水の計算があれば、その流れに乗せる)
// ---------------------------------------------------------------------------------------------

// 流れに乗せる模様(フローマップの方法): 模様を下流へ flow_period 秒だけずらしては戻す 2 つの組を、半周期ずらして重ねる。
// 時刻 × 速さでずらし続けると、速さが場所で違う所ほど模様が伸び縮みし続ける
static const float flow_period = 1.6f;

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
    const float a = wave_hash( asuint( int( c.x ) ) * 73856093u ^ asuint( int( c.y ) ) * 19349663u );
    const float b = wave_hash( asuint( int( c.x ) + 1 ) * 73856093u ^ asuint( int( c.y ) ) * 19349663u );
    const float d = wave_hash( asuint( int( c.x ) ) * 73856093u ^ asuint( int( c.y ) + 1 ) * 19349663u );
    const float e = wave_hash( asuint( int( c.x ) + 1 ) * 73856093u ^ asuint( int( c.y ) + 1 ) * 19349663u );
    return lerp( lerp( a, b, u.x ), lerp( d, e, u.x ), u.y );
}

// 流れに乗せた泡(地図の座標。流れの向きで回さない: 向きが場所で変わると、遠い座標ほど模様が飛ぶ)
float flow_foam( float2 xz, float rapid )
{
    const float foam = foam_noise( xz / 0.7f ) * 0.6f + foam_noise( xz / 0.3f + 5.1f ) * 0.4f;
    return saturate( ( foam - 0.55f + 0.12f * rapid ) * 2.5f );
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

    float2 slope = 0.0f;
    float2 flow = 0.0f;
    float rapid = 0.0f;
    float2 foam_at[ 2 ] = { world.xz, world.xz };
    float foam_weight[ 2 ] = { 1.0f, 0.0f };
    const bool layer_flow = g_frame.layer_flow != ne::shader::invalid_index;
    if( terrain_has_simulation() || layer_flow )
    {
        // 流れ(水の計算か、遠景の層の生成の川の流れ): 波の模様を流れに乗せる(フローマップ。半周期ずらした 2 つの組)。
        // 流れが失う力の大きい所は荒く、泡を出す
        const float3 at = layer_flow ? layer_flow_at( world.xz ) : flow_at( world.xz );
        flow = at.xy;
        rapid = g_frame.rapids * smoothstep( g_frame.foam_power_start, g_frame.foam_power_end, flow_power( flow, at.z ) );
        [unroll] for( uint k = 0u; k < 2u; ++k )
        {
            const float cycle = g_frame.time / flow_period + 0.5f * float( k );
            const float t = frac( cycle );
            const float2 jump = float2( frac( floor( cycle ) * 0.618f ), frac( floor( cycle ) * 0.382f + 0.5f * float( k ) ) ) * 37.0f;
            const float weight = 1.0f - abs( 1.0f - 2.0f * t );
            const float2 moved = world.xz + jump - flow * ( flow_period * t );
            slope += wave_slope( moved, g_frame.time, footprint ) * weight;
            foam_at[ k ] = moved;
            foam_weight[ k ] = weight;
        }
        slope *= 1.0f + 3.0f * rapid;
    }
    else
    {
        slope = wave_slope( world.xz, g_frame.time, footprint );
    }
    const float3 n = normalize( float3( -slope.x, 1.0f, -slope.y ) );
    const water_parts parts = water_color( input.position.xy, world, n, depth, slope / ( 1.0f + 3.0f * rapid ) );
    float3 color = water_compose( parts );
    if( rapid > 0.0f )
    {
        float foam = 0.0f;
        [unroll] for( uint k = 0u; k < 2u; ++k )
        {
            foam += flow_foam( foam_at[ k ], rapid ) * foam_weight[ k ];
        }
        color = lerp( color, g_frame.foam_color * parts.light / ne_pi, rapid * 0.9f * lerp( foam, 0.25f, saturate( footprint / 0.6f ) ) );
    }
    water_ps_output output;
    output.color = float4( water_debug( color, parts, n, depth, flow / 4.0f, rapid ), 1.0f );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}
