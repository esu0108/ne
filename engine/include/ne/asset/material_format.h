#pragma once

// マテリアルの値(.nmat の中身。ne/asset/material_file.h が文字との行き来をする)。モデルの取り込み(ne_cook)が glTF・FBX から作り、
// 実行時は render::material_assets が GPU の形(shader::material)にする

#include "ne/core/guid.h"
#include "ne/core/types.h"

namespace ne::asset::material_format
{
    enum class alpha_mode : u32
    {
        opaque = 0,
        mask = 1,
        blend = 2,
    };

    inline constexpr u32 material_flag_double_sided = 1u << 0;

    // シェーディングモデル(シェーダーの ne_shading_model_* と同じ番号。光の受け方は ne/brdf.hlsli)
    enum class shading_model : u32
    {
        default_lit = 0,   // GGX のスペキュラ + Lambert のディフューズ(glTF の標準)
        unlit = 1,         // 光を受けない(KHR_materials_unlit)
        sheen = 2,         // 布(KHR_materials_sheen)
        clearcoat = 3,     // 上にもう 1 枚のレイヤー(KHR_materials_clearcoat)
        subsurface = 4,    // 皮膚など(光が回り込むディフューズと、薄い所の透過。簡易)
        hair = 5,          // 髪(Marschner / Karis のモデル)
    };

    inline constexpr u32 material_model_flag_hair_bitangent = 1u << 0;   // hair: 毛の向きは従接線(UV の V)。無ければ接線(UV の U)

    // glTF のメタリック・ラフネス PBR と、シェーディングモデルの値。テクスチャはテクスチャのアセット(.ntex)の GUID で参照する
    // (無効な GUID は無し)。係数はテクスチャの値に掛ける(glTF と同じ)。
    // モデルの値(model_color・model_values・model_texture)の意味はモデルごと:
    //   sheen       model_color rgb: シーンの色  values[0]: シーンの粗さ  texture: rgb 色 a 粗さ(sRGB)
    //   clearcoat   values[0]: 強さ  values[1]: 粗さ  texture: r 強さ g 粗さ(線形)
    //   subsurface  model_color rgb: 表面下の色  values[0]: 不透明度  texture: rgb 色 a 不透明度(sRGB)
    //   hair        values[0]: 散乱  values[1]: 逆光  model_flags: material_model_flag_hair_bitangent
    struct material
    {
        float base_color[ 4 ];
        float emissive[ 3 ];
        float metallic;
        float roughness;
        float alpha_cutoff;
        alpha_mode alpha;
        u32 flags;
        float normal_scale;         // 法線マップの強さ(xy に掛ける)
        float occlusion_strength;   // AO の強さ(0 で無効、1 でテクスチャのまま)
        shading_model model;
        u32 model_flags;
        guid base_color_texture;    // 基本色のテクスチャの GUID(BC7 sRGB)
        guid normal_texture;        // 法線マップの GUID(BC5。接線空間の xy)
        guid orm_texture;           // BC7(R = AO、G = roughness、B = metallic)
        guid emissive_texture;      // 自己発光のテクスチャの GUID(BC7 sRGB)
        float model_color[ 4 ];
        float model_values[ 4 ];
        guid model_texture;
    };
    static_assert( sizeof( material ) == 176 );
}
