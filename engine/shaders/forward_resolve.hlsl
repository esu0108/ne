// ne.forward の MSAA の resolve: 見本ごとに描いた色・モーション・深度を、全画面の三角形で見本の数 1 の scene_color・motion_vectors・
// scene_depth に書く(深度は SV_Depth。深度テストは常に通す)
// - 色: 明るさで重みを付けた平均(Karis。HDR の明るい見本が縁を白く太らせない)
// - 深度: 一番手前(reversed-Z なので最大)の見本。モーション: その見本のもの(平均すると縁の動きが壊れる)

#include "ne/bindless.hlsli"
#include "ne/fullscreen.hlsli"

#include "interop/forward.h"

float4 forward_resolve_vs( uint vertex_id : SV_VertexID ) : SV_Position
{
    return ne_fullscreen_position( vertex_id );
}

ConstantBuffer<ne::shader::forward_resolve_constants> g_resolve : register( b0, space0 );

struct resolve_output
{
    float4 color  : SV_Target0;
    float2 motion : SV_Target1;
    float  depth  : SV_Depth;
};

resolve_output forward_resolve_ps( float4 position : SV_Position )
{
    const int2 pixel = int2( position.xy );
    float3 color = float3( 0.0f, 0.0f, 0.0f );
    float alpha = 0.0f;
    float weight = 0.0f;
    float nearest = -1.0f;
    uint chosen = 0;
    for( uint i = 0; i < g_resolve.samples; ++i )
    {
        const float4 c = g_ms_textures[ g_resolve.color ].Load( pixel, i );
        const float w = 1.0f / ( 1.0f + max( c.r, max( c.g, c.b ) ) );   // 明るい見本ほど軽く(Karis)
        color += c.rgb * w;
        alpha += c.a;
        weight += w;
        const float d = g_ms_textures[ g_resolve.depth ].Load( pixel, i ).r;
        if( d > nearest )
        {
            nearest = d;
            chosen = i;
        }
    }
    resolve_output output;
    output.color = float4( color / max( weight, 1e-6f ), alpha / float( g_resolve.samples ) );
    output.motion = g_ms_textures[ g_resolve.motion ].Load( pixel, chosen ).xy;
    output.depth = nearest;
    return output;
}
