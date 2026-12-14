// ne.environment_background: 何も描かれていない所(reversed-Z の遠方)に、環境のキューブマップの mip 0 を視線の向きで描く。
// ほかの画素は入力の色のまま。読み書きを分ける(入力がフレームをまたぐ履歴のテクスチャでも書ける。段の中のどこに置いてもよい)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/environment.hlsli"
#include "ne/view.hlsli"

#include "interop/environment_background.h"

ConstantBuffer<ne::shader::environment_background_constants> g_background : register( b0, space0 );
ConstantBuffer<ne::shader::environment_background_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

[numthreads( ne::shader::environment_background_group_size, ne::shader::environment_background_group_size, 1 )]
void environment_background_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_background.width || id.y >= g_background.height )
    {
        return;
    }
    const int2 pixel = int2( id.xy );
    const float4 base = g_textures[ g_background.color ].Load( int3( pixel, 0 ) );
    if( g_textures[ g_background.depth ].Load( int3( pixel, 0 ) ).r > 0.0f )
    {
        g_out[ pixel ] = base;   // 描かれた物
        return;
    }
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_background.width, g_background.height );
    const float4 near_point = mul( ne_view.inverse_view_projection, float4( ne_uv_to_ndc( uv ), 1.0f, 1.0f ) );
    const float3 direction = ne_environment_direction( normalize( near_point.xyz / near_point.w - ne_view.camera_position ), g_frame.rotation );
    g_out[ pixel ] = float4( ne_prefiltered_radiance( g_cube_textures[ g_frame.cube ], g_linear_clamp, direction, 0.0f, 0.0f ) * g_frame.intensity, base.a );
}
