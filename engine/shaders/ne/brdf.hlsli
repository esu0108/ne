// BRDF。シェーディングモデル(ne/gbuffer.hlsli)ごとに、光 1 つ分の反射(ne_evaluate_light)と、裏から抜ける光(ne_evaluate_transmission)。
// roughness は知覚的な値(glTF と同じ)で、α = roughness²。
// - default_lit: Cook-Torrance(D: GGX、V: 高さ相関の Smith、F: Schlick)+ Lambert のディフューズ
// - sheen: 上に Charlie の分布(Estevez と Kulla 2017)+ Neubelt の可視性。下のレイヤーはシーンの方向アルベドで弱める(glTF の KHR_materials_sheen と同じ)
// - clearcoat: 上に GGX + Kelemen の可視性のレイヤー(F0 = 0.04)。下のレイヤーは上のレイヤーのフレネルで弱める(Filament と同じ)
// - subsurface: ディフューズを色付きで回り込ませる(エネルギーの増えない wrap。赤ほど深く)。裏から抜ける光は、裏への回り込むディフューズ ×
//   逆光に寄る幅の広い山(GGX の分布。UE の Two Sided Foliage と同じ形)で、薄い葉のように横から見ても裏が光る
// - hair: ne/hair.hlsli
#ifndef NE_BRDF_HLSLI
#define NE_BRDF_HLSLI

#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/interop/sampling.h"

static const float ne_min_roughness = 0.045f;   // スペキュラのハイライトが点にならないように

float ne_d_ggx( float n_dot_h, float alpha )
{
    return ne::shader::sampling::ggx_distribution( n_dot_h, alpha );
}

// 可視性項 V = G / (4 n·l n·v)
float ne_v_smith_ggx_correlated( float n_dot_v, float n_dot_l, float alpha )
{
    const float a2 = alpha * alpha;
    const float ggx_l = n_dot_v * sqrt( ( n_dot_l - n_dot_l * a2 ) * n_dot_l + a2 );
    const float ggx_v = n_dot_l * sqrt( ( n_dot_v - n_dot_v * a2 ) * n_dot_v + a2 );
    return 0.5f / ( ggx_v + ggx_l );
}

float3 ne_surface_f0( ne_surface s )
{
    const float dielectric = 0.16f * s.specular * s.specular;
    return lerp( float3( dielectric, dielectric, dielectric ), s.base_color, s.metallic );
}

float3 ne_surface_diffuse( ne_surface s )
{
    return s.base_color * ( 1.0f - s.metallic );
}

float ne_f_schlick_scalar( float f0, float v_dot_h )
{
    const float f = pow( 1.0f - v_dot_h, 5.0f );
    return f + f0 * ( 1.0f - f );
}

float ne_max3( float3 v )
{
    return max( v.x, max( v.y, v.z ) );
}

// 真横から見たときの反射率(F90)。F0 が 2% より低い面(反射率を下げたマテリアル)ほど下げる(saturate( 50 × F0 )。Unreal と同じ)。
// 低い反射率は、細かい凹凸が自分を隠して光らない面(苔・落ち葉・布など)を表すので、斜めの照り返しも同じだけ弱める。
// specular 0.354 以上(F0 2% 以上)と金属は 1(Schlick のまま)
float ne_surface_f90( ne_surface s )
{
    return saturate( 50.0f * ne_max3( ne_surface_f0( s ) ) );
}

// F90 を持つ Schlick の近似
float3 ne_f_schlick_f90( float3 f0, float f90, float v_dot_h )
{
    const float f = pow( 1.0f - v_dot_h, 5.0f );
    return f0 + ( f90 - f0 ) * f;
}

// --- sheen ---

float ne_d_charlie( float n_dot_h, float alpha )
{
    const float inv_alpha = 1.0f / alpha;
    const float sin2 = max( 1.0f - n_dot_h * n_dot_h, 1e-4f );
    return ( 2.0f + inv_alpha ) * pow( sin2, inv_alpha * 0.5f ) / ( 2.0f * ne_pi );
}

float ne_v_neubelt( float n_dot_v, float n_dot_l )
{
    return saturate( 1.0f / ( 4.0f * ( n_dot_l + n_dot_v - n_dot_l * n_dot_v ) ) );
}

static const float ne_min_sheen_roughness = 0.07f;   // α が小さすぎると pow が潰れる

// シーンの方向アルベド(その向きから見た、シーンのレイヤーが返す光の割合)。Imageworks の当てはめ(three.js の IBLSheenBRDF と同じ式)
float ne_sheen_albedo( float n_dot_v, float roughness )
{
    const float r = max( roughness, ne_min_sheen_roughness );
    const float r2 = r * r;
    const float a = r < 0.25f ? -339.2f * r2 + 161.4f * r - 25.9f : -8.48f * r2 + 14.3f * r - 9.95f;
    const float b = r < 0.25f ? 44.0f * r2 - 23.7f * r + 3.26f : 1.97f * r2 - 3.27f * r + 0.72f;
    return saturate( exp( a * n_dot_v + b ) + ( r < 0.25f ? 0.0f : 0.1f * ( r - 0.25f ) ) );
}

// --- clearcoat ---

float ne_v_kelemen( float l_dot_h )
{
    return 0.25f / max( l_dot_h * l_dot_h, 1e-4f );
}

static const float ne_clearcoat_f0 = 0.04f;   // 屈折率 1.5

// --- subsurface ---

static const float ne_subsurface_wrap = 0.5f;            // 表面下の色 1 のチャンネルが回り込む量
static const float ne_subsurface_back_wrap = 0.5f;       // 抜ける光: 裏へのディフューズが光の向きより回り込む量
static const float ne_subsurface_scatter_alpha = 0.6f;   // 抜ける光: 逆光に寄る山の広がり(GGX の α。大きいほど横から見ても光る)

// 髪の BSDF(ne_hair_bsdf。ne_pi と ne_surface を使う)
#include "ne/hair.hlsli"

// 光 1 つ分の反射(l は光へ向かう向き。illuminance は光に垂直な面の照度、線形の RGB)。裏から抜ける光は ne_evaluate_transmission()
float3 ne_evaluate_light( ne_surface s, float3 v, float3 l, float3 illuminance )
{
    if( s.shading_model == ne_shading_model_hair )
    {
        return ne_hair_bsdf( s, v, l ) * illuminance;
    }
    const float3 n = s.normal;
    const float n_dot_l_signed = dot( n, l );
    // ディフューズの cos(表面下は色付きで回り込む。積分は Lambert と同じ)
    float3 diffuse_cos = saturate( n_dot_l_signed ).xxx;
    if( s.shading_model == ne_shading_model_subsurface )
    {
        const float3 w = s.subsurface_color * ne_subsurface_wrap;
        diffuse_cos = saturate( ( n_dot_l_signed + w ) / ( ( 1.0f + w ) * ( 1.0f + w ) ) );
    }
    const float3 diffuse = ne_surface_diffuse( s ) * ( 1.0f / ne_pi );
    if( n_dot_l_signed <= 0.0f )
    {
        return diffuse * diffuse_cos * illuminance;   // 回り込む分だけ(表面下以外は 0)
    }
    const float n_dot_l = n_dot_l_signed;
    const float3 h = normalize( v + l );
    const float n_dot_v = max( abs( dot( n, v ) ), 1e-4f );
    const float n_dot_h = saturate( dot( n, h ) );
    const float v_dot_h = saturate( dot( v, h ) );

    const float roughness = max( s.roughness, ne_min_roughness );
    const float alpha = roughness * roughness;
    const float3 f = ne_f_schlick_f90( ne_surface_f0( s ), ne_surface_f90( s ), v_dot_h );
    const float3 specular = ne_d_ggx( n_dot_h, alpha ) * ne_v_smith_ggx_correlated( n_dot_v, n_dot_l, alpha ) * f;
    float3 color = diffuse * ( 1.0f - f ) * diffuse_cos + specular * n_dot_l;

    if( s.shading_model == ne_shading_model_sheen )
    {
        const float sheen_roughness = max( s.sheen_roughness, ne_min_sheen_roughness );
        const float3 sheen = s.sheen_color * ( ne_d_charlie( n_dot_h, sheen_roughness * sheen_roughness ) * ne_v_neubelt( n_dot_v, n_dot_l ) );
        const float strength = ne_max3( s.sheen_color );
        const float scale = min( 1.0f - strength * ne_sheen_albedo( n_dot_v, sheen_roughness ), 1.0f - strength * ne_sheen_albedo( n_dot_l, sheen_roughness ) );
        color = color * scale + sheen * n_dot_l;
    }
    else if( s.shading_model == ne_shading_model_clearcoat )
    {
        const float coat_roughness = max( s.clearcoat_roughness, ne_min_roughness );
        const float coat_alpha = coat_roughness * coat_roughness;
        const float fc = ne_f_schlick_scalar( ne_clearcoat_f0, v_dot_h ) * s.clearcoat;
        const float coat = ne_d_ggx( n_dot_h, coat_alpha ) * ne_v_kelemen( v_dot_h ) * fc;
        color = color * ( 1.0f - fc ) + coat * n_dot_l;
    }
    return color * illuminance;
}

// 裏から抜ける光(表面下だけ。ほかは 0)。裏への回り込むディフューズ(エネルギーの増えない wrap)× 逆光に寄る山
// (−v·l を n·h とした GGX の分布。真逆光で 1 / πα²、横からで α² / π)。光が葉の表に届いているか(影)は呼ぶ側(ne_directional_light)
float3 ne_evaluate_transmission( ne_surface s, float3 v, float3 l, float3 illuminance )
{
    if( s.shading_model != ne_shading_model_subsurface )
    {
        return float3( 0.0f, 0.0f, 0.0f );
    }
    const float wrap = ne_subsurface_back_wrap;
    const float back = saturate( ( -dot( s.normal, l ) + wrap ) / ( ( 1.0f + wrap ) * ( 1.0f + wrap ) ) );
    const float scatter = ne_d_ggx( saturate( -dot( v, l ) ), ne_subsurface_scatter_alpha );
    return s.subsurface_color * ( ( 1.0f - s.opacity ) * back * scatter ) * illuminance;
}

#endif
