#pragma once

// シェーディングモデルの値の表(material_format::material の汎用のフィールド model_color・model_values・model_texture・model_flags の、モデルごとの意味)。
// .nmat のキー(material_file)、モデルの既定の値(set_shading_model())、エディタのマテリアルのタブの行は、すべてこの表から作る。
// シェーダー(ne/material.hlsli)は GPU の形(shader::material)の同じフィールドを同じ意味で読む。
//
//   for( const model_parameter& p : shading_model_parameters( m.model ) )
//   {
//       std::span<float> values = parameter_values( m, p );   // 色は 3 つ、値は 1 つ(テクスチャ・フラグは空)
//   }

#include "ne/asset/material_format.h"
#include "ne/asset/texture_format.h"

#include <optional>
#include <span>
#include <string_view>

namespace ne::asset
{
    // シェーディングモデルの値を入れる、マテリアルのフィールド
    enum class model_slot : u8
    {
        color,     // model_color の rgb(線形)
        value0,    // model_values[ 0 ]
        value1,    // model_values[ 1 ]
        texture,   // model_texture
        flag,      // model_flags の 1 bit(model_parameter::flag)
    };

    // 色の既定(モデルを選んだときの base_color から)
    enum class color_default : u8
    {
        base_color,        // 基本色と同じ色
        sqrt_base_color,   // √(同じ色味で少し明るい。Filament のシーンの既定)
    };

    struct model_parameter
    {
        std::string_view key;   // .nmat のキー。エディタのテキストは "material.<key>"
        model_slot slot;
        float default_value = 0.0f;                                         // 既定の値(slot が value0 / value1 のとき)
        color_default color = color_default::base_color;                    // 既定の色(slot が color のとき)
        texture_format::usage usage = texture_format::usage::base_color;    // テクスチャの用途(slot が texture のとき)
        u32 flag = 0;                                                       // 使うときに立てる model_flags のビット(slot が flag のとき)
    };

    namespace detail
    {
        inline constexpr model_parameter sheen_parameters[] = {
            { .key = "sheen_color", .slot = model_slot::color, .color = color_default::sqrt_base_color },
            { .key = "sheen_roughness", .slot = model_slot::value0, .default_value = 0.5f },
            { .key = "sheen_texture", .slot = model_slot::texture, .usage = texture_format::usage::base_color },   // rgb 色 a 粗さ
        };
        inline constexpr model_parameter clearcoat_parameters[] = {
            { .key = "clearcoat", .slot = model_slot::value0, .default_value = 1.0f },
            { .key = "clearcoat_roughness", .slot = model_slot::value1, .default_value = 0.1f },
            { .key = "clearcoat_texture", .slot = model_slot::texture, .usage = texture_format::usage::orm },   // r 強さ g 粗さ
        };
        inline constexpr model_parameter subsurface_parameters[] = {
            { .key = "subsurface_color", .slot = model_slot::color, .color = color_default::base_color },
            { .key = "opacity", .slot = model_slot::value0, .default_value = 0.5f },
            { .key = "subsurface_texture", .slot = model_slot::texture, .usage = texture_format::usage::base_color },   // rgb 色 a 不透明度
        };
        inline constexpr model_parameter hair_parameters[] = {
            { .key = "hair_scatter", .slot = model_slot::value0, .default_value = 0.5f },
            { .key = "hair_backlit", .slot = model_slot::value1, .default_value = 0.5f },
            { .key = "hair_bitangent", .slot = model_slot::flag, .flag = material_format::material_model_flag_hair_bitangent },
        };
    }

    // すべてのシェーディングモデル(エディタの一覧の順)
    inline constexpr material_format::shading_model all_shading_models[] = {
        material_format::shading_model::default_lit, material_format::shading_model::unlit,      material_format::shading_model::sheen,
        material_format::shading_model::clearcoat,   material_format::shading_model::subsurface, material_format::shading_model::hair,
    };

    // シェーディングモデルの値の一覧(default_lit・unlit は無し)
    constexpr std::span<const model_parameter> shading_model_parameters( material_format::shading_model model ) noexcept
    {
        using sm = material_format::shading_model;
        switch( model )
        {
        case sm::sheen: return detail::sheen_parameters;
        case sm::clearcoat: return detail::clearcoat_parameters;
        case sm::subsurface: return detail::subsurface_parameters;
        case sm::hair: return detail::hair_parameters;
        case sm::default_lit:
        case sm::unlit: break;
        }
        return {};
    }

    // シェーディングモデルのテクスチャの値(無ければ nullptr)
    constexpr const model_parameter* shading_model_texture( material_format::shading_model model ) noexcept
    {
        for( const model_parameter& p : shading_model_parameters( model ) )
        {
            if( p.slot == model_slot::texture )
            {
                return &p;
            }
        }
        return nullptr;
    }

    std::string_view shading_model_name( material_format::shading_model model ) noexcept;   // シェーディングモデルの名前(.nmat に書く値。"default_lit" など)
    std::optional<material_format::shading_model> parse_shading_model( std::string_view name ) noexcept;

    // モデルを替え、モデルの値をそのモデルの既定にする(値の意味がモデルで違うため)
    void set_shading_model( material_format::material& material, material_format::shading_model model ) noexcept;

    // 値の場所(色は 3 つ、値は 1 つ。テクスチャ・フラグは空)
    std::span<float> parameter_values( material_format::material& material, const model_parameter& parameter ) noexcept;
    std::span<const float> parameter_values( const material_format::material& material, const model_parameter& parameter ) noexcept;
}
