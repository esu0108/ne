// マテリアル(ne/interop/material.h の ne::shader::material)の読み出しと、法線マップの復元、表面の値(ne_material_surface())。
// GBuffer(gbuffer.hlsl)・フォワード(forward.hlsl)・ライトプローブのキャプチャ(light_probe_capture.hlsl)・マテリアルの確認
// (material_preview.hlsl)が同じ表面を使う
#ifndef NE_MATERIAL_HLSLI
#define NE_MATERIAL_HLSLI

#include "ne/bindless.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/gpu_scene.hlsli"
#include "ne/interop/material.h"

ne::shader::material ne_load_material( ByteAddressBuffer materials, uint index )
{
    return materials.Load<ne::shader::material>( index * sizeof( ne::shader::material ) );
}

// BC5 の接線空間の法線(xy)から z を求める
float3 ne_decode_normal_map( float2 xy, float scale )
{
    float2 n = xy * 2.0f - 1.0f;
    const float z = sqrt( saturate( 1.0f - dot( n, n ) ) );
    return normalize( float3( n * scale, z ) );
}

// マテリアル(ne::shader::material)とテクスチャから表面の値を取り出す(ne_material_surface_of。描画グループのものは _grad)。テクスチャが無ければ係数だけ。
// テクスチャは UV の勾配(ddx / ddy。ラスタライズでは画素の差、レイでは ray cone)で mip と異方性を決めて読む
ne_surface ne_material_surface_of( ne::shader::material m, float3 normal, float4 tangent, float2 uv, float2 uv_dx, float2 uv_dy )
{
    ne_surface s = ne_default_surface();
    float3 base_color = m.base_color.rgb;
    if( m.base_color_texture != ne::shader::invalid_index )
    {
        base_color *= g_textures[ m.base_color_texture ].SampleGrad( g_anisotropic_wrap, uv, uv_dx, uv_dy ).rgb;
    }
    float roughness = m.roughness;
    float metallic = m.metallic;
    float ao = 1.0f;
    if( m.orm_texture != ne::shader::invalid_index )
    {
        const float3 orm = g_textures[ m.orm_texture ].SampleGrad( g_anisotropic_wrap, uv, uv_dx, uv_dy ).rgb;
        ao = lerp( 1.0f, orm.r, m.occlusion_strength );
        roughness *= orm.g;
        metallic *= orm.b;
    }
    float3 emissive = m.emissive;
    if( m.emissive_texture != ne::shader::invalid_index )
    {
        emissive *= g_textures[ m.emissive_texture ].SampleGrad( g_anisotropic_wrap, uv, uv_dx, uv_dy ).rgb;
    }
    const float3 geometric = normalize( normal );
    // 接線空間(Gram-Schmidt で接線を法線に直交させる。接線の無いメッシュは法線に垂直な適当な向き)
    float3 t = tangent.xyz - geometric * dot( geometric, tangent.xyz );
    t = dot( t, t ) > 1e-8f ? normalize( t ) : normalize( cross( geometric, abs( geometric.y ) < 0.99f ? float3( 0.0f, 1.0f, 0.0f ) : float3( 1.0f, 0.0f, 0.0f ) ) );
    const float3 b = cross( geometric, t ) * ( tangent.w < 0.0f ? -1.0f : 1.0f );
    float3 n = geometric;
    if( m.normal_texture != ne::shader::invalid_index )
    {
        const float3 tn = ne_decode_normal_map( g_textures[ m.normal_texture ].SampleGrad( g_anisotropic_wrap, uv, uv_dx, uv_dy ).rg, m.normal_scale );
        n = normalize( tn.x * t + tn.y * b + tn.z * n );
    }
    s.base_color = base_color;
    s.ao = ao;
    s.roughness = roughness;
    s.metallic = metallic;
    s.emissive = emissive;
    s.normal = n;
    s.shading_model = m.shading_model;

    // シェーディングモデルの値(テクスチャがあれば係数に掛ける)
    float4 model_texture = float4( 1.0f, 1.0f, 1.0f, 1.0f );
    if( m.model_texture != ne::shader::invalid_index )
    {
        model_texture = g_textures[ m.model_texture ].SampleGrad( g_anisotropic_wrap, uv, uv_dx, uv_dy );
    }
    if( m.shading_model == ne_shading_model_sheen )
    {
        s.sheen_color = m.model_color.rgb * model_texture.rgb;
        s.sheen_roughness = m.model_values.x * model_texture.a;
    }
    else if( m.shading_model == ne_shading_model_clearcoat )
    {
        s.clearcoat = m.model_values.x * model_texture.r;
        s.clearcoat_roughness = m.model_values.y * model_texture.g;
    }
    else if( m.shading_model == ne_shading_model_subsurface )
    {
        s.subsurface_color = m.model_color.rgb * model_texture.rgb;
        s.opacity = m.model_values.x * model_texture.a;
    }
    else if( m.shading_model == ne_shading_model_hair )
    {
        // 毛の向きは法線マップを掛ける前の接線か従接線(ヘアカードは UV の V に毛が流れるので従接線)
        s.hair_tangent = ( m.model_flags & ne::shader::material_model_flag_hair_bitangent ) != 0 ? normalize( b ) : t;
        s.hair_scatter = m.model_values.x;
        s.hair_backlit = m.model_values.y;
    }
    return s;
}

// 描画グループのマテリアル(group.materials の group.material_index 番目)の表面
ne_surface ne_material_surface_grad( ne::shader::draw_group group, float3 normal, float4 tangent, float2 uv, float2 uv_dx, float2 uv_dy )
{
    return ne_material_surface_of( ne_load_material( g_buffers[ group.materials ], group.material_index ), normal, tangent, uv, uv_dx, uv_dy );
}

// ベースカラーのアルファ(係数 × テクスチャ)が alpha_cutoff 未満のピクセルを捨てる(ピクセルシェーダー用)。
// 描画グループのもの(ne_material_alpha_test)は、アルファで抜くマテリアル(draw_group_flag_alpha_mask)だけ。抜かないマテリアルは
// テクスチャのアルファを使わない(glTF の OPAQUE)
void ne_material_alpha_test_of( ne::shader::material m, float2 uv )
{
    float alpha = m.base_color.a;
    if( m.base_color_texture != ne::shader::invalid_index )
    {
        alpha *= g_textures[ m.base_color_texture ].Sample( g_anisotropic_wrap, uv ).a;
    }
    if( alpha < m.alpha_cutoff )
    {
        discard;
    }
}

// ベースカラーのアルファ(係数 × テクスチャの mip level)が alpha_cutoff 以上か(レイの当たりなど、勾配の無い所用)
bool ne_material_alpha_passes( ne::shader::material m, float2 uv, float level )
{
    float alpha = m.base_color.a;
    if( m.base_color_texture != ne::shader::invalid_index )
    {
        alpha *= g_textures[ m.base_color_texture ].SampleLevel( g_anisotropic_wrap, uv, level ).a;
    }
    return alpha >= m.alpha_cutoff;
}

void ne_material_alpha_test( ne::shader::draw_group group, float2 uv )
{
    if( ( group.flags & ne::shader::draw_group_flag_alpha_mask ) != 0 )
    {
        ne_material_alpha_test_of( ne_load_material( g_buffers[ group.materials ], group.material_index ), uv );
    }
}

// ピクセルシェーダー用(勾配は隣の画素との差)
ne_surface ne_material_surface( ne::shader::draw_group group, float3 normal, float4 tangent, float2 uv )
{
    return ne_material_surface_grad( group, normal, tangent, uv, ddx( uv ), ddy( uv ) );
}

#endif
