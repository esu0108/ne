// ビューごとの共通の定数(b2)。renderer がビューごとに 1 回送り、描画でも compute でも読める。
//   #include "ne/view.hlsli"
//   output.position = mul( ne_view.view_projection, world );
// 中身は ne/interop/view.h(shader::view_constants)
// - ne_view_ray() / ne_view_position(): 画面の UV のピクセルへの向きと、カメラの前方向の距離からの位置(行列を使わない)
// - ne_unjittered_view_ray(): ジッターなしの画面の UV のピクセルへの向き
#ifndef NE_VIEW_HLSLI
#define NE_VIEW_HLSLI

#include "ne/interop/view.h"

ConstantBuffer<ne::shader::view_constants> ne_view : register( b2, space0 );

// 画面の UV(0〜1、y 下向き)のピクセルへの向き(ne_view.camera_forward の成分が 1。ジッターあり)
float3 ne_view_ray( float2 uv )
{
    return ne::shader::view_ray( ne_view, float2( uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f ) );
}

// ジッターなしの画面の UV のピクセルへの向き(ne_view.camera_forward の成分が 1)
float3 ne_unjittered_view_ray( float2 uv )
{
    return ne::shader::unjittered_view_ray( ne_view, float2( uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f ) );
}

// 画面の UV のピクセルの、カメラの前方向の距離 view_depth の所のワールドの位置
float3 ne_view_position( float2 uv, float view_depth )
{
    return ne_view.camera_position + ne_view_ray( uv ) * view_depth;
}

#endif
