#pragma once

// 遠景の層のデータ(app::terrain_module::set_far_layers に渡す)。本体の地形の外を粗い格子で描く(terrain_far_layer)。
//
//     std::vector<ne::terrain::far_layer_source> layers;
//     layers.push_back( { .field = std::move( band ), .cover = std::move( band_forest ), .flow = std::move( band_flow ) } );   // 内側から
//     rt.module<ne::app::terrain_module>().set_far_layers( std::move( layers ) );

#include "ne/terrain/cell_paint.h"
#include "ne/terrain/height_field.h"

namespace ne::terrain
{
    struct far_layer_source
    {
        height_field field;   // 高さと水(描く水面は field.surface())
        cell_paint cover;     // 覆い 0(森の密度など。terrain_material::covers[ 0 ] と遠くの色 far_color で塗る。無ければ空。格子は自由)
        // 水面の流れの速さ(m/s。ワールドの x, z。field のサンプルごと。空なら無し)。遠景の層は水の計算が無いので、ne.terrain_water は
        // これで波を流れに乗せ、流れが摩擦で失う力で瀬の泡を出す(water_look::foam_power_start。本体の地形の水の計算と同じ見た目)
        std::vector<glm::vec2> flow;
    };

    // 遠景の層 layer の頂点が、内側の層 inner の範囲の縁(層の境目)で、内側の層の頂点と同じ位置に来る一番大きな頂点の間隔
    // (メートル。layer のサンプルの間隔の 2 の累乗倍。LOD の頂点の間隔がこれ以下なら境目に隙間ができない)。
    // 条件: 間隔の比(layer / inner)が 2 の累乗、内側の層の縁が両方の層の頂点の格子に乗り、形を寄せる偶数・奇数もそろう
    // (縁と原点の差が間隔の 2 倍の倍数)。サンプルの間隔でもそろわなければ 0
    float far_layer_aligned_spacing( const height_field_desc& inner, const height_field_desc& layer ) noexcept;
}
