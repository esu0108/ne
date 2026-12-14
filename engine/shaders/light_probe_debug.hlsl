// ne.debug.light_probes: プローブの位置(再配置のずれ込み)に小さな球を描き、球の法線の向きの照度 ÷ π(照度のマップ)を色にする。
// GPU に置いているブリックのプローブだけ。まだベイクしていないプローブは紫、物の中にあるプローブ(使わない)は灰色。球はカメラに向けた四角で描き、ピクセルシェーダーで丸く切り抜く(深度は四角の中心)。

#include "ne/bindless.hlsli"
#include "ne/environment.hlsli"
#include "ne/light_probes.hlsli"
#include "ne/view.hlsli"

#include "interop/light_probes.h"

ConstantBuffer<ne::shader::light_probe_debug_constants> g_debug : register( b0, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float2 corner   : TEXCOORD0;   // -1〜1
    nointerpolation uint probe : PROBE0;
};

vs_output light_probe_debug_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    static const float2 corners[ 6 ] = { float2( -1, -1 ), float2( 1, -1 ), float2( 1, 1 ), float2( -1, -1 ), float2( 1, 1 ), float2( -1, 1 ) };
    ByteAddressBuffer volumes = g_buffers[ g_debug.light_probe_index ];
    const ne::shader::light_probe_header header = ne_load_light_probe_header( volumes );

    // instance_id をスロット × 64 + ブリックの中の番号として、スロットに入っているブリックのセルを探す
    const uint slot_index = instance_id / ne::shader::light_probe_brick_probes;
    const uint local = instance_id % ne::shader::light_probe_brick_probes;
    bool found = false;
    float3 center = float3( 0.0f, 0.0f, 0.0f );
    if( slot_index < header.slot_count )
    {
        const ne::shader::light_probe_slot slot = ne_load_light_probe_slot( volumes, header, slot_index );
        if( slot.volume < header.volume_count )
        {
            const ne::shader::light_probe_volume volume = ne_load_light_probe_volume( volumes, slot.volume );
            const uint3 cell = ne::shader::light_probe_cell_of( slot.brick, local, volume.counts );
            if( all( cell < volume.counts ) )
            {
                found = true;
                center = ne_probe_position( volume, cell, ne_load_probe_state( g_buffers[ g_debug.light_probes ], instance_id ).xyz );
            }
        }
    }
    const float2 corner = corners[ vertex_id ];
    const float3 world = center + ( ne_view.camera_right * corner.x + ne_view.camera_up * corner.y ) * g_debug.radius;

    vs_output output;
    // 空いたスロットと、ボリュームの端のブリックの使わない所は画面の外に置く
    output.position = found ? mul( ne_view.view_projection, float4( world, 1.0f ) ) : float4( 2.0f, 2.0f, 2.0f, 1.0f );
    output.corner = corner;
    output.probe = instance_id;
    return output;
}

float4 light_probe_debug_ps( vs_output input ) : SV_Target0
{
    const float r2 = dot( input.corner, input.corner );
    if( r2 > 1.0f )
    {
        discard;
    }
    ByteAddressBuffer probes = g_buffers[ g_debug.light_probes ];
    const float state = ne_load_probe_state( probes, input.probe ).w;
    if( state == 0.0f )
    {
        return float4( 0.8f, 0.1f, 0.8f, 1.0f );
    }
    if( state < 0.0f )
    {
        return float4( 0.25f, 0.25f, 0.25f, 1.0f );
    }
    const float3 toward_camera = cross( ne_view.camera_right, ne_view.camera_up );
    const float3 n = normalize( ne_view.camera_right * input.corner.x + ne_view.camera_up * input.corner.y + toward_camera * sqrt( 1.0f - r2 ) );
    return float4( ne_probe_irradiance_at( probes, input.probe, n ) * g_debug.exposure, 1.0f );
}
