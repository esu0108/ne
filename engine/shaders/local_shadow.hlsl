// ne.local_shadows: アトラスの区画(ビューポート)を埋める全画面の三角形。
// ne.local_shadow_fill.vs だけ(ピクセルシェーダーなし)なら、区画を深度 0(reversed-Z の遠方)で埋める(区画だけのクリア)。
// ne.local_shadow_copy.ps を付けると、静的な物だけのアトラスの同じ場所の深度をコピーする(動く物はこの上に描く)。
// どちらも深度テストは always。影を落とす物は shadow.hlsl(ne.shadow.vs)で描く。

#include "ne/bindless.hlsli"
#include "ne/fullscreen.hlsli"

#include "interop/local_shadow.h"

ConstantBuffer<ne::shader::local_shadow_copy_constants> g_copy : register( b0, space0 );

float4 local_shadow_fill_vs( uint vertex_id : SV_VertexID ) : SV_Position
{
    return ne_fullscreen_position( vertex_id );
}

float local_shadow_copy_ps( float4 position : SV_Position ) : SV_Depth
{
    // SV_Position はターゲット全体のピクセル(ビューポートの位置を含む)なので、そのまま同じ場所を読む
    return g_textures[ g_copy.source ].Load( int3( int2( position.xy ), 0 ) ).r;
}
