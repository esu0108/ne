// ne.outline の 3 段目: scene_color に輪郭線を重ねる(premultiplied alpha。ビューポートとシザーで選んだ物の長方形だけを描く)。
// 外側は縁までの距離で線(太さの外の 1 ピクセルでなめらかにする)、中は fill_opacity で塗る。物の陰の部分は hidden_opacity を掛ける。
// 縁のピクセルは、選んだ物が覆う割合(MSAA の見本)で 線と中を分ける(線と物の境目のアンチエイリアス)。縁までの距離も覆う割合で直す

#include "ne/bindless.hlsli"
#include "ne/fullscreen.hlsli"

#include "interop/outline.h"
#include "outline_coverage.hlsli"

ConstantBuffer<ne::shader::outline_composite_constants> g_composite : register( b0, space0 );

// 長方形いっぱいの三角形(ビューポートが長方形)
float4 outline_composite_vs( uint vertex_id : SV_VertexID ) : SV_Position
{
    return ne_fullscreen_position( vertex_id );
}

float4 outline_composite_ps( float4 position : SV_Position ) : SV_Target0
{
    const int2 p = int2( position.xy ) - int2( g_composite.origin_x, g_composite.origin_y );   // 長方形の中のピクセル
    Texture2D mask = g_textures[ g_composite.mask ];
    const outline_coverage here = outline_coverage_at( mask, p );

    // 中: 選んだ物が覆う割合だけ塗る
    float amount = g_composite.fill_opacity * here.covered * lerp( g_composite.hidden_opacity, 1.0f, here.visible );

    // 線: 一番近い縁のピクセルまでの距離。縁のピクセルを全部覆っていれば縁は中心から半ピクセル先、半分なら中心(覆う割合で直す)。
    // 太さの外の 1 ピクセルでなめらかにし、このピクセルを物が覆う分は描かない(物と線の境目)
    const float2 offset = g_textures[ g_composite.seeds ].Load( int3( p, 0 ) ).rg;
    if( abs( offset.x ) < ne::shader::outline_no_seed && here.covered < 1.0f )
    {
        const outline_coverage edge = outline_coverage_at( mask, p + int2( offset ) );
        const float edge_distance = length( offset ) + 0.5f - edge.covered;
        const float line_amount = saturate( g_composite.line_width - edge_distance ) * ( 1.0f - here.covered );
        amount += line_amount * lerp( g_composite.hidden_opacity, 1.0f, edge.visible );
    }
    return float4( g_composite.line_color * amount, amount );
}
