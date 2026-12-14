// ne.taa: 時間方向のアンチエイリアス。HDR の scene_color(ジッターあり)を、前のフレームの結果と混ぜる。
//
// 1. 近傍 3x3 の色の平均と分散(YCoCg)と、最も手前の深度の位置を求める
// 2. 前のフレームの位置: 最も手前の位置のモーションベクトルで戻す(背景・モーションベクトルが無いときは、深度とカメラから)
// 3. 履歴を Catmull-Rom で読み、近傍の色の範囲(分散で狭めた AABB)へ切り詰める(ゴースト・にじみを抑える)
// 4. 輝度で重みを付けて混ぜる(明るい画素のちらつきを抑える)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/view.hlsli"

#include "interop/taa.h"

ConstantBuffer<ne::shader::taa_constants> g_taa : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

float3 rgb_to_ycocg( float3 c )
{
    return float3( dot( c, float3( 0.25f, 0.5f, 0.25f ) ), dot( c, float3( 0.5f, 0.0f, -0.5f ) ), dot( c, float3( -0.25f, 0.5f, -0.25f ) ) );
}

float3 ycocg_to_rgb( float3 c )
{
    return float3( c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z );
}

// q を AABB の中心へ向かって、箱の中に入るところまで寄せる
float3 clip_to_box( float3 box_min, float3 box_max, float3 q )
{
    const float3 center = 0.5f * ( box_max + box_min );
    const float3 extent = 0.5f * ( box_max - box_min ) + 1e-5f;
    const float3 v = q - center;
    const float3 a = abs( v / extent );
    const float m = max( a.x, max( a.y, a.z ) );
    return m > 1.0f ? center + v / m : q;
}

// Catmull-Rom を双線形の 5 回の読み込みで近似する(四隅の寄与は小さいので省く)
float3 sample_catmull_rom( Texture2D texture, float2 uv, float2 size )
{
    const float2 position = uv * size;
    const float2 center = floor( position - 0.5f ) + 0.5f;
    const float2 f = position - center;
    const float2 w0 = f * ( -0.5f + f * ( 1.0f - 0.5f * f ) );
    const float2 w1 = 1.0f + f * f * ( -2.5f + 1.5f * f );
    const float2 w2 = f * ( 0.5f + f * ( 2.0f - 1.5f * f ) );
    const float2 w3 = f * f * ( -0.5f + 0.5f * f );
    const float2 w12 = w1 + w2;
    const float2 uv0 = ( center - 1.0f ) / size;
    const float2 uv12 = ( center + w2 / w12 ) / size;
    const float2 uv3 = ( center + 2.0f ) / size;

    float3 result = 0.0f;
    float weight = 0.0f;
    const float weights[ 5 ] = { w12.x * w0.y, w0.x * w12.y, w12.x * w12.y, w3.x * w12.y, w12.x * w3.y };
    const float2 uvs[ 5 ] = { float2( uv12.x, uv0.y ), float2( uv0.x, uv12.y ), uv12, float2( uv3.x, uv12.y ), float2( uv12.x, uv3.y ) };
    [unroll]
    for( uint i = 0; i < 5; ++i )
    {
        result += texture.SampleLevel( g_linear_clamp, uvs[ i ], 0.0f ).rgb * weights[ i ];
        weight += weights[ i ];
    }
    return max( result / weight, 0.0f );   // 負の重みで暗い側にはみ出さない
}

[numthreads( ne::shader::taa_group_size, ne::shader::taa_group_size, 1 )]
void taa_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_taa.width, g_taa.height );
    const int2 p = int2( id.xy );
    if( any( p >= size ) )
    {
        return;
    }
    Texture2D color = g_textures[ g_taa.color ];
    Texture2D depth = g_textures[ g_taa.depth ];
    const float3 current = color.Load( int3( p, 0 ) ).rgb;
    if( g_taa.history_valid == 0 )
    {
        g_out[ p ] = float4( current, 1.0f );
        return;
    }

    // 1. 近傍
    float3 sum = 0.0f;
    float3 sum_sq = 0.0f;
    float3 neighbor_min = 1e30f;
    float3 neighbor_max = -1e30f;
    float closest_depth = 0.0f;   // reversed-Z なので大きいほど手前
    int2 closest = p;
    [unroll]
    for( int y = -1; y <= 1; ++y )
    {
        [unroll]
        for( int x = -1; x <= 1; ++x )
        {
            const int2 q = clamp( p + int2( x, y ), 0, size - 1 );
            const float3 c = rgb_to_ycocg( color.Load( int3( q, 0 ) ).rgb );
            sum += c;
            sum_sq += c * c;
            neighbor_min = min( neighbor_min, c );
            neighbor_max = max( neighbor_max, c );
            const float d = depth.Load( int3( q, 0 ) ).r;
            if( d > closest_depth )
            {
                closest_depth = d;
                closest = q;
            }
        }
    }

    // 2. 前のフレームの位置
    const float2 uv = ( float2( p ) + 0.5f ) / float2( size );
    float2 history_uv;
    if( g_taa.motion != ne::shader::invalid_index && closest_depth > 0.0f )
    {
        history_uv = uv - g_textures[ g_taa.motion ].Load( int3( closest, 0 ) ).rg;
    }
    else
    {
        const float4 previous = mul( ne_view.reproject, float4( ne_uv_to_ndc( uv ), closest_depth, 1.0f ) );
        history_uv = ne_clip_to_uv( previous );
    }
    if( any( history_uv < 0.0f ) || any( history_uv > 1.0f ) )
    {
        g_out[ p ] = float4( current, 1.0f );   // 前のフレームでは画面の外
        return;
    }

    // 3. 履歴を読み、近傍の色の範囲へ切り詰める
    Texture2D history_texture = g_textures[ g_taa.history ];
    float3 history = g_taa.catmull_rom != 0 ? sample_catmull_rom( history_texture, history_uv, float2( size ) )
                                            : history_texture.SampleLevel( g_linear_clamp, history_uv, 0.0f ).rgb;
    const float3 mean = sum / 9.0f;
    const float3 sigma = sqrt( max( sum_sq / 9.0f - mean * mean, 0.0f ) );
    const float3 box_min = max( neighbor_min, mean - g_taa.variance_gamma * sigma );
    const float3 box_max = min( neighbor_max, mean + g_taa.variance_gamma * sigma );
    history = ycocg_to_rgb( clip_to_box( box_min, box_max, rgb_to_ycocg( history ) ) );

    // 4. 輝度で重みを付けて混ぜる
    const float current_weight = g_taa.blend / ( 1.0f + ne_luminance( current ) );
    const float history_weight = ( 1.0f - g_taa.blend ) / ( 1.0f + ne_luminance( history ) );
    float3 result = ( current * current_weight + history * history_weight ) / ( current_weight + history_weight );
    if( any( isnan( result ) ) || any( isinf( result ) ) )
    {
        result = current;
    }
    g_out[ p ] = float4( max( result, 0.0f ), 1.0f );
}
