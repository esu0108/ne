// 滝(ne.terrain_waterfalls)。ライティングの後に scene_color へ、不透明度を掛けた色で重ねて描く(深度は読むだけ)。
// 1 つの滝(SV_InstanceID)を頂点のバッファなしで作る:
// - 落ちる水の幕(大きな滝は奥と手前の 2 枚、沢の小さな落ち込みは粗い 1 枚。細かさはドローごと): 上端から放物線で前へ飛び、真ん中が少し膨らみ、下ほど広がって揺れる。
//   模様は上端からの時間で流す(下ほど加速して見える)。縦に強く伸ばした筋と、尾を引いて落ちる白い泡のかたまりを重ね、
//   上端のすぐ下は滑らかに透けた水(空の映り込みとつや)、その下で白く砕け、下ほど筋の間が開いて房に分かれ、縁はぎざぎざ。
//   筋の凹凸から法線を作り、濡れたつやと、日を透かす光(泡の中で散る)を足す。日の光は平行光源のカスケードの影を受ける(谷の陰では空の光だけ)
// - 滝つぼの泡: 落ちた所から外へ広がる泡の輪と、下流へ流れる泡のレース(真ん中ほど白く濃い)
// - しぶき: 落ちた所の低く濃いしぶきと、高く上って流れる薄い霧(カメラに向けた板。もこもこした縁)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/environment.hlsli"
#include "ne/shadow.hlsli"
#include "ne/view.hlsli"

#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_waterfall_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_waterfall_frame> g_frame : register( b1, space0 );

static const float waterfall_gravity = 9.8f;
static const float waterfall_pi = 3.14159265f;

struct waterfall_vs_output
{
    float4 position : SV_Position;
    float3 world    : POSITION0;
    float3 normal   : NORMAL0;
    float3 right    : TANGENT0;
    float2 uv       : TEXCOORD0;               // 幕: 横 0〜1・落ちた割合 0〜1。泡・しぶき: 板の上の −1〜1
    nointerpolation uint part : TEXCOORD1;     // 0 幕、1 滝つぼの泡、2 しぶき
    nointerpolation float4 size : TEXCOORD2;   // 幕: 幅・落差・奥の幕なら 1・模様のずらし。泡: 半径。しぶき: 半径・濃さ・低いしぶきなら 1
    nointerpolation float seed : TEXCOORD3;
    nointerpolation float amount : TEXCOORD4;   // 水の量(0〜1。terrain_waterfall::amount)
};

ne::shader::terrain_waterfall waterfall_at( uint index )
{
    return g_buffers[ g_draw.falls ].Load<ne::shader::terrain_waterfall>( index * 48u );
}

// 上端から前へ出る距離(落ちた割合 v で)。
// 宙を落ちる滝: 前へは時間に比例、落ちるのは時間の 2 乗に比例するので √v
// 岩肌を滑り落ちる滝(run が正): 上端から落ちた所まで、岩肌に沿ってまっすぐ(生成がその線で溝を彫る)
float waterfall_throw( ne::shader::terrain_waterfall f, float v )
{
    if( f.run > 0.0f )
    {
        return f.run * saturate( v );
    }
    return clamp( g_frame.throw_distance * f.height, 0.5f, 4.0f ) * sqrt( saturate( v ) );
}

float waterfall_hash( float2 p )
{
    p = frac( p * float2( 0.1031f, 0.1030f ) );
    p += dot( p, p.yx + 33.33f );
    return frac( ( p.x + p.y ) * p.x );
}

float waterfall_noise( float2 p )
{
    const float2 c = floor( p );
    const float2 f = p - c;
    const float2 u = f * f * ( 3.0f - 2.0f * f );
    const float a = waterfall_hash( c );
    const float b = waterfall_hash( c + float2( 1.0f, 0.0f ) );
    const float d = waterfall_hash( c + float2( 0.0f, 1.0f ) );
    const float e = waterfall_hash( c + float2( 1.0f, 1.0f ) );
    return lerp( lerp( a, b, u.x ), lerp( d, e, u.x ), u.y );
}

// 3 オクターブ(0〜1)。オクターブごとに少しずらして格子をそろえない
float waterfall_fbm( float2 p )
{
    return waterfall_noise( p ) * 0.5f + waterfall_noise( p * 2.03f + float2( 5.2f, 1.3f ) ) * 0.3f + waterfall_noise( p * 4.11f + float2( 2.7f, 8.1f ) ) * 0.2f;
}

waterfall_vs_output terrain_waterfall_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::terrain_waterfall f = waterfall_at( instance_id + g_draw.first );
    const uint columns = g_draw.shape & 0xFFu;
    const uint rows = ( g_draw.shape >> 8 ) & 0xFFu;
    const uint layers = ( g_draw.shape >> 16 ) & 0xFFu;
    const uint puffs = g_draw.shape >> 24;
    const uint per_layer = columns * rows * 6u;
    const uint curtain_vertices = per_layer * layers;
    const float3 forward = float3( f.direction.x, 0.0f, f.direction.y );
    const float3 right = float3( -f.direction.y, 0.0f, f.direction.x );
    const float2 corners[ 6 ] = { float2( 0, 0 ), float2( 1, 0 ), float2( 0, 1 ), float2( 1, 0 ), float2( 1, 1 ), float2( 0, 1 ) };
    const float3 landing = f.top + forward * waterfall_throw( f, 1.0f ) - float3( 0.0f, f.height, 0.0f );
    const float time = g_frame.time;
    const float tall = saturate( f.height / 4.0f );   // 低い落ち込み(沢の淵の間)ほど膨らみと滝つぼの泡を小さく
    const float spread = lerp( 0.35f, 1.0f, f.amount );   // 水の少ない滝ほど幕が細く(溝の真ん中に集まる)、滝つぼが小さい

    waterfall_vs_output output;
    output.seed = f.seed;
    output.amount = f.amount;
    output.right = right;
    float3 world;
    if( vertex_id < curtain_vertices )
    {
        const uint layer = vertex_id / per_layer;   // 2 枚なら 0 が奥
        const uint local = vertex_id % per_layer;
        const uint quad = local / 6u;
        const float2 corner = corners[ local % 6u ];
        const float u = ( float( quad % columns ) + corner.x ) / float( columns );
        const float v = ( float( quad / columns ) + corner.y ) / float( rows );
        const float back = layers > 1u && layer == 0u ? 1.0f : 0.0f;
        const float width = f.width * spread * ( 0.92f + 0.38f * v ) * ( 1.0f - 0.12f * back );
        const float across = u - 0.5f;
        // 真ん中が前へ膨らむ(上端の水の盛り上がり)。下ほど横に揺れ、奥の幕は少し後ろ
        const float slide = f.run > 0.0f ? 1.0f : 0.0f;   // 岩肌を滑る滝は膨らまない(岩に沿う)
        const float bulge = ( 1.0f - 4.0f * across * across ) * min( 0.25f * f.width, 1.2f ) * tall * f.amount * ( 1.0f - 0.8f * slide ) *
                            ( 0.35f + 0.65f * sqrt( saturate( v ) ) );
        const float sway = sin( time * 1.7f + v * 5.0f + f.seed * 3.0f ) * 0.18f * v + sin( time * 2.9f + across * 6.0f ) * 0.08f * v;
        world = f.top + right * ( across * width + sway ) + forward * ( waterfall_throw( f, v ) + bulge - back * 0.5f ) -
                float3( 0.0f, ( f.height + 0.4f ) * v, 0.0f );
        // 法線: 前へ向き、上端の近くは弧に沿って上へ、膨らみで横へ
        // 岩肌を滑る滝は、岩肌の斜面に垂直(上と前の間)
        const float3 fall_normal = forward * ( 1.0f + v ) + float3( 0.0f, 1.2f * ( 1.0f - v ) * ( 1.0f - v ), 0.0f );
        const float3 slide_normal = forward * f.height + float3( 0.0f, f.run, 0.0f );
        output.normal = normalize( normalize( lerp( fall_normal, normalize( slide_normal ) * 2.0f, slide ) ) + right * ( -across * 1.2f ) );
        output.uv = float2( u, v );
        output.part = 0u;
        output.size = float4( width, f.height, back, back * 7.31f );
    }
    else if( vertex_id < curtain_vertices + ne::shader::terrain_waterfall_pool_vertices )
    {
        const float2 corner = corners[ vertex_id - curtain_vertices ] * 2.0f - 1.0f;
        const float radius = ( f.width * ( 0.6f + 0.5f * tall ) + f.height * 0.15f ) * spread;
        world = landing + right * ( corner.x * radius ) + forward * ( corner.y * radius + radius * 0.35f ) + float3( 0.0f, 0.06f, 0.0f );
        output.normal = float3( 0.0f, 1.0f, 0.0f );
        output.uv = corner + float2( 0.0f, 0.35f );   // 落ちた所が (0, 0)
        output.part = 1u;
        output.size = float4( radius, 0.0f, 0.0f, 0.0f );
    }
    else
    {
        const uint index = vertex_id - curtain_vertices - ne::shader::terrain_waterfall_pool_vertices;
        const uint puff = index / 6u;
        const float2 corner = corners[ index % 6u ] * 2.0f - 1.0f;
        const bool low = puff < puffs / 2u || puffs < 2u;   // 落ちた所の低く濃いしぶき(後の半分は高く上る霧)
        const float phase = waterfall_hash( float2( float( puff ) * 7.13f, f.seed ) );
        const float life = frac( time * ( low ? 0.35f : 0.09f ) + phase );
        const float2 jitter = float2( waterfall_hash( float2( float( puff ), f.seed + 3.1f ) ), waterfall_hash( float2( f.seed + 5.7f, float( puff ) ) ) ) * 2.0f - 1.0f;
        float radius;
        float3 center;
        if( low )
        {
            radius = ( f.width * 0.25f + f.height * 0.05f ) * ( 0.7f + 0.8f * life );
            center = landing + right * ( jitter.x * f.width * 0.45f ) + forward * ( jitter.y * f.width * 0.25f + 0.5f ) +
                     float3( 0.0f, radius * 0.5f + f.height * 0.12f * life, 0.0f );
        }
        else
        {
            // 高く上りながら下流へ流れる
            radius = ( f.width * 0.5f + f.height * 0.15f ) * ( 0.6f + 1.0f * life );
            center = landing + right * ( jitter.x * f.width * 0.6f ) + forward * ( jitter.y * f.width * 0.3f + f.width * 0.4f + life * f.width * 0.8f ) +
                     float3( 0.0f, f.height * 0.55f * life + radius * 0.3f, 0.0f );
        }
        world = center + ( ne_view.camera_right * corner.x + ne_view.camera_up * corner.y ) * radius;
        output.normal = -ne_view.camera_forward;
        output.uv = corner;
        output.part = 2u;
        // 低い落ち込みのしぶきは薄く(落差 6 m で全部)。岩肌を滑る滝はゆるいほど薄く(傾き 1 で全部)
        output.size = float4( radius, g_frame.mist * f.amount * saturate( f.height / 6.0f ) * ( f.run > 0.0f ? saturate( f.height / f.run ) : 1.0f ) * sin( waterfall_pi * life ) * ( low ? 1.6f : 0.55f ), low ? 1.0f : 0.0f,
                              phase * 17.0f );
    }
    output.world = world;
    output.position = mul( ne_view.view_projection, float4( world, 1.0f ) );
    return output;
}

// 日の当たる割合(平行光源のカスケードの影。影が無ければ 1)。滝は崖から 1〜2 m しか離れていないので、影のマップの粗さで
// 崖そのものの影をかぶらないよう、読む位置を太陽の方へ waterfall_shadow_lift だけずらす
static const float waterfall_shadow_lift = 2.0f;
float waterfall_sun_visibility( float3 world )
{
    const float3 p = world + g_frame.sun_direction * waterfall_shadow_lift;
    const float view_depth = dot( p - ne_view.camera_position, ne_view.camera_forward );
    return ne_directional_shadow( g_frame.shadow_cascades, g_frame.shadow_map, p, g_frame.sun_direction, view_depth );
}

// 泡の光: 柔らかく回り込む太陽、空の光、日を透かす光(泡の中で散って、太陽の側から見ると明るい)。sun は日の当たる割合
float3 waterfall_foam_light( float3 albedo, float3 normal, float3 view, float translucency, float sun )
{
    const ne::shader::environment_light environment = ne_read_environment( g_frame.environment );
    const float3 l = g_frame.sun_direction;
    const float wrap = saturate( ( dot( normal, l ) + 0.5f ) / 1.5f );
    const float through = pow( saturate( dot( -view, l ) ), 4.0f ) * translucency;
    const float3 sky = ne_ambient_irradiance( environment, normal );
    return albedo * ( g_frame.sun_illuminance * ( ( wrap + through ) * sun ) + sky ) / waterfall_pi;
}

// 滑らかな水の映り込みと照り返し(水の F0 = 0.02)
float3 waterfall_water_reflection( float3 normal, float3 view, float roughness, float sun )
{
    const ne::shader::environment_light environment = ne_read_environment( g_frame.environment );
    float3 r = reflect( -view, normal );
    r.y = max( r.y, 0.02f );
    const float n_dot_v = saturate( dot( normal, view ) );
    const float fresnel = 0.02f + 0.98f * pow( 1.0f - n_dot_v, 5.0f );
    const float3 h = normalize( g_frame.sun_direction + view );
    const float glint = pow( saturate( dot( normal, h ) ), 2.0f / max( roughness * roughness, 1e-3f ) ) * saturate( dot( normal, g_frame.sun_direction ) );
    return ne_environment_radiance( environment, normalize( r ), roughness ) * fresnel + g_frame.sun_illuminance * ( glint * fresnel * 0.5f * sun );
}

float4 waterfall_curtain( waterfall_vs_output input, float3 view, float3 normal, float sun )
{
    const float u = input.uv.x;
    const float v = input.uv.y;
    const float width = input.size.x;
    const float height = input.size.y;
    const float back = input.size.z;
    // 上端からの時間(落ちた距離 y で √( 2y / g ))。模様をこの時間で流すと、下ほど速く流れる(加速して見える)
    const float fallen = sqrt( 2.0f * max( v * height, 0.0f ) / waterfall_gravity );
    const float along = ( fallen - g_frame.time * g_frame.speed * ( 0.9f + 0.15f * back ) ) * 3.2f;
    const float across = ( u - 0.5f ) * width;
    const float shift = input.seed * 11.0f + input.size.w;
    // 筋: 横に細かく(0.18 m)縦に長い模様、太い房(0.6 m)、白い泡のかたまり(0.9 m。尾を引いて落ちる)
    const float2 p = float2( across / 0.18f + shift, along * 2.2f );
    const float2 q = float2( across / 0.6f + shift * 0.37f, along * 0.7f );
    const float fine = waterfall_fbm( p );
    const float coarse = waterfall_fbm( q );
    const float clump = waterfall_fbm( float2( across / 0.9f + shift * 1.7f, along * 1.1f + 3.0f ) );
    const float density = fine * 0.45f + coarse * 0.3f + clump * 0.25f;
    // 凹凸の傾き(横の差)から法線をずらす
    const float slope = ( waterfall_fbm( p + float2( 0.35f, 0.0f ) ) - fine ) * 0.45f / 0.35f + ( waterfall_fbm( q + float2( 0.35f, 0.0f ) ) - coarse ) * 0.3f / 0.35f;
    const float3 n = normalize( normal - input.right * ( slope * 0.8f ) );

    // 泡立ち: 上端から 3〜15% で白く砕ける(上は短い滑らかな水)
    const float aerate = smoothstep( 0.03f, 0.15f, v + ( coarse - 0.5f ) * 0.08f );
    // 下ほど筋の間が開いて房に分かれる(上の芯は詰まっている)。水の少ない滝は、濃い筋だけが残るまばらな幕
    const float gap = lerp( 0.62f, lerp( 0.12f, 0.45f, smoothstep( 0.35f, 1.0f, v ) ), input.amount );
    const float body = smoothstep( gap, gap + 0.12f, density );
    // 縁: ぎざぎざに透ける(下ほど広く崩れる)
    const float edge_noise = ( waterfall_fbm( float2( v * height / 1.5f - g_frame.time * 2.0f, u * 3.0f + shift ) ) - 0.5f ) * ( 0.15f + 0.35f * v );
    const float edge = smoothstep( 1.0f, 0.72f, abs( u - 0.5f ) * 2.0f + edge_noise );
    const float top = smoothstep( 0.0f, 0.02f, v );

    // 滑らかな水(上端の下): 暗く透けた水に、細かい筋の映り込み
    const float sheen = 0.6f + 0.9f * smoothstep( 0.45f, 0.8f, fine );
    const float3 smooth_color = g_frame.water_color * waterfall_foam_light( float3( 1.0f, 1.0f, 1.0f ), n, view, 0.3f, sun ) +
                                waterfall_water_reflection( n, view, 0.08f, sun ) * ( sheen * 2.0f );
    const float smooth_alpha = 0.45f + 0.25f * fine;
    // 白い泡: かたまりの所ほど白く明るい(芯はほぼ不透明)
    const float bright = smoothstep( 0.35f, 0.75f, clump * 0.6f + fine * 0.4f );
    const float3 foam_albedo = g_frame.foam_color * ( 0.7f + 0.4f * bright ) * ( 1.0f - 0.15f * back );
    const float3 foam_color = waterfall_foam_light( foam_albedo, n, view, 0.8f, sun ) + waterfall_water_reflection( n, view, 0.35f, sun ) * 0.3f;
    const float foam_alpha = body * ( 0.8f + 0.2f * bright );

    const float3 color = lerp( smooth_color, foam_color, aerate );
    const float alpha = g_frame.opacity * edge * top * lerp( smooth_alpha, foam_alpha, aerate ) * ( 1.0f - 0.25f * back ) * lerp( 0.55f, 1.0f, input.amount );
    return float4( color * alpha, alpha );
}

float4 waterfall_pool( waterfall_vs_output input, float3 view, float sun )
{
    const float2 at = input.uv;   // 落ちた所が (0, 0)、板の縁で ±1
    const float radius = input.size.x;
    const float r = length( at );
    const float angle = atan2( at.y, at.x );
    // 外へ広がる泡の輪(輪ごとにちぎれる)と細かい泡
    const float rings = waterfall_fbm( float2( angle * 2.5f + input.seed, r * radius / 0.9f - g_frame.time * 1.8f ) );
    // 泡のレース(0.45 m。下流 = 板の +y へ流れ、流れの向きに少し伸びる)
    const float bubbles = waterfall_fbm( float2( at.x * radius / 0.45f, ( at.y * radius - g_frame.time * 1.2f ) / 0.7f ) + input.seed );
    const float center = 1.0f - smoothstep( 0.0f, 0.45f, r );
    const float reach = 1.0f - smoothstep( 0.35f, 1.0f, r + ( rings - 0.5f ) * 0.3f );
    const float foam = saturate( center * 0.9f + reach * smoothstep( 0.35f, 0.75f, rings * 0.6f + bubbles * 0.4f ) );
    const float3 n = normalize( float3( ( bubbles - 0.5f ) * 0.6f, 1.0f, ( rings - 0.5f ) * 0.6f ) );
    const float3 color = waterfall_foam_light( g_frame.foam_color * lerp( 0.7f, 1.1f, bubbles ), n, view, 0.3f, sun );
    const float alpha = g_frame.opacity * foam * lerp( 0.35f, 1.0f, input.amount );
    return float4( color * alpha, alpha );
}

float4 waterfall_mist( waterfall_vs_output input, float3 view, float sun )
{
    const float r2 = dot( input.uv, input.uv );
    const float low = input.size.z;
    // もこもこした縁: 丸の半径を模様で揺らす
    const float billow = waterfall_fbm( input.uv * 1.6f + input.size.w + g_frame.time * float2( 0.05f, 0.12f ) );
    const float shape = saturate( 1.0f - r2 / ( 0.45f + 0.55f * billow ) );
    const float detail = waterfall_fbm( input.uv * 4.0f - input.size.w + g_frame.time * 0.3f );
    const float alpha = input.size.y * shape * shape * lerp( 0.6f, 1.0f, detail ) * lerp( 0.35f, 1.0f, low );
    const float3 color = waterfall_foam_light( g_frame.foam_color, input.normal, view, 1.5f, sun );
    return float4( color * alpha, alpha );
}

float4 terrain_waterfall_ps( waterfall_vs_output input, bool front : SV_IsFrontFace ) : SV_Target0
{
    const float3 view = normalize( ne_view.camera_position - input.world );
    // 日の影(幕・しぶきは薄いので、法線のずらしは太陽の側へ)
    const float sun = waterfall_sun_visibility( input.world );
    float4 result;
    if( input.part == 0u )
    {
        result = waterfall_curtain( input, view, front ? input.normal : -input.normal, sun );
    }
    else if( input.part == 1u )
    {
        result = waterfall_pool( input, view, sun );
    }
    else
    {
        result = waterfall_mist( input, view, sun );
    }
    if( result.a <= 0.002f )
    {
        discard;
    }
    return result;
}
