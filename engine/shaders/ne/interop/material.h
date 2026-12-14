// GPU のマテリアル(メッシュの materials バッファ)。C++ は render::gpu_mesh の読み込みが書き、シェーダーは ne/material.hlsli で読む。
#ifndef NE_INTEROP_MATERIAL_H
#define NE_INTEROP_MATERIAL_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // テクスチャはバインドレス番号(無ければ invalid_index)。係数はテクスチャの値に掛ける
        struct material
        {
            float4 base_color;
            float3 emissive;
            float  metallic;
            float  roughness;
            float  alpha_cutoff;
            float  normal_scale;
            float  occlusion_strength;
            uint   base_color_texture;
            uint   normal_texture;
            uint   orm_texture;   // R = AO、G = roughness、B = metallic
            uint   emissive_texture;
            // シェーディングモデル(ne/gbuffer.hlsli の ne_shading_model_*)と、その値(material_format::material と同じ意味)
            uint   shading_model;
            uint   model_flags;       // material_model_flag_*
            uint   model_texture;     // sheen: rgb 色 a 粗さ(sRGB)/ clearcoat: r 強さ g 粗さ / subsurface: rgb 色 a 不透明度(sRGB)
            uint   model_padding;
            float4 model_color;       // sheen: シーンの色 / subsurface: 表面下の色(rgb。線形)
            float4 model_values;      // sheen: x 粗さ / clearcoat: x 強さ y 粗さ / subsurface: x 不透明度 / hair: x 散乱 y 逆光
        };
        NE_SHADER_SIZE( material, 112 );

        static const uint material_model_flag_hair_bitangent = 1u << 0;   // hair: 毛の向きは従接線(UV の V)。無ければ接線(UV の U)
    }
}

#endif
