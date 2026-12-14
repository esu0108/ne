#pragma once

// マテリアルのファイル(.nmat)。エディタで作る・モデルの取り込みが書くマテリアルで、mesh_renderer がメッシュのマテリアルのスロットに割り当てる。
// 文字の「キー = 値」の行(# から始まる行はコメント)。書いていないキーは既定の値(default_material())。
//
//   # ne material
//   base_color = 1 1 1 1
//   base_color_texture = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   (テクスチャは変換済みテクスチャの GUID。無ければ書かない)
//   metallic = 0
//   roughness = 0.5
//   emissive = 0 0 0
//   normal_scale = 1
//   occlusion_strength = 1
//   alpha = opaque                                          (opaque / mask / blend。blend は不透明として描く)
//   alpha_cutoff = 0.5
//   double_sided = false
//   shading_model = sheen                                   (default_lit / unlit / sheen / clearcoat / subsurface / hair。
//                                                            default_lit なら書かない。続けてそのモデルのキーだけ)
//   sheen_color = 0.8 0.8 0.8       sheen_roughness = 0.5      sheen_texture = …(rgb 色 a 粗さ)
//   clearcoat = 1                   clearcoat_roughness = 0.1  clearcoat_texture = …(r 強さ g 粗さ)
//   subsurface_color = 1 0.3 0.2    opacity = 0.5              subsurface_texture = …(rgb 色 a 不透明度)
//   hair_scatter = 0.5              hair_backlit = 0.5         hair_bitangent = false(毛の向きは従接線)
//
// 値は material_format::material(glTF のメタリック・ラフネス)と同じ意味。
// モデルのキーは ne/asset/shading_models.h の表のもの。知らないキー・読めない値・ほかのモデルのキーはエラー(行の番号を添える)。
// モデルのキーで書いていないものはモデルの既定の値(set_shading_model())。ne_cook は書き間違いを確認して文字のままコピー、実行時はこれで読む。

#include "ne/asset/material_format.h"
#include "ne/asset/shading_models.h"
#include "ne/core/result.h"

#include <string>
#include <string_view>

namespace ne::asset
{
    // 書いていないキーの値(白、金属でない、ラフネス 0.5、不透明、片面、default_lit)
    material_format::material default_material() noexcept;

    result<material_format::material> parse_material( std::string_view text );
    // 全部のキーを決まった順に書く(テクスチャは有効なものだけ)。parse_material() で読むと同じ値
    std::string serialize_material( const material_format::material& material );
}
