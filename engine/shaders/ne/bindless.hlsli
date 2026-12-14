// 全シェーダー共通のバインドレスのテーブル(ne::rhi の共通のルートシグネチャ)。
// 番号は device::bindless_index() で取得する。
#ifndef NE_BINDLESS_HLSLI
#define NE_BINDLESS_HLSLI

ByteAddressBuffer g_buffers[] : register( t0, space1 );
Texture2D g_textures[] : register( t0, space2 );
Texture2DArray g_texture_arrays[] : register( t0, space3 );
TextureCube g_cube_textures[] : register( t0, space4 );
// t0 space5: RaytracingAccelerationStructure(シェーダーモデル 6.5 以上のシェーダーだけ。ne/raytracing.hlsli)
Texture2DMS<float4> g_ms_textures[] : register( t0, space6 );   // MSAA のテクスチャ(見本ごとに Load( 位置, 見本 ))

SamplerState g_linear_wrap : register( s0 );
SamplerState g_linear_clamp : register( s1 );
SamplerState g_point_wrap : register( s2 );
SamplerState g_point_clamp : register( s3 );
SamplerComparisonState g_shadow_compare : register( s4 );   // reversed-Z: 受ける側の深度 >= 記録された深度 なら 1
SamplerState g_anisotropic_wrap : register( s5 );           // マテリアルのテクスチャ(異方性 16 倍、繰り返し)

#endif
