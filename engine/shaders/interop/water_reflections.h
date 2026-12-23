// 水面の反射(ne.terrain_water の reflections。terrain_water_reflections.hlsl と engine/src/terrain/water_reflections.cpp)が共有する定義。
//
// 半分の解像度で、水面を平らな鏡とみなした反射を求め、時間方向にためる。水面のピクセルシェーダーは、波で曲がった反射の向きに合わせて
// ずらして読む(水面の点から当たった所までの距離を使い、鏡の向こうの点の画面の位置で読む)。
// 1. 水面の深度(半分の解像度。水面だけを描く。terrain_water.hlsl の terrain_water_guide_ps)
// 2. トレース: 画面内(水を描く前の scene_color と深度の階層のマーチ。ne/interop/screen_trace.h)で探し、見つからなければ地形の高さ
//    (全部の層。森は覆いの密度 × 樹冠の高さだけ高い面)をたどる(LOD の木で、何も無い所を飛ばす。interop/height_trace.h)。どちらも外れた所は空(水面のシェーダーが環境で埋める)
// 3. 時間方向: 鏡の向こうの点で前のフレームの位置を求め、近くの値の範囲に抑えて混ぜる
#ifndef NE_INTEROP_WATER_REFLECTIONS_H
#define NE_INTEROP_WATER_REFLECTIONS_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

#include "interop/height_trace.h"
#include "interop/terrain.h"

namespace ne
{
    namespace shader
    {
        static const uint water_reflection_group = 8;      // 8x8 スレッド
        static const uint water_reflection_max_layers = 5; // 地形の層の数の上限(本体 + 遠景 4。terrain::max_layers)
        static const float water_reflection_miss = 1.0e4f; // 何にも当たらなかったときの距離(メートル。時間方向と、波でずらして読むときに使う)

        // 地形をたどる 1 つの層(本体の地形か遠景の層。内側から)。176 バイト
        struct water_reflection_layer
        {
            uint heights;          // サンプルごとの float2(地面、水面)。g_buffers の番号
            uint samples_x;
            uint samples_z;
            float spacing;         // サンプルの間隔(メートル)
            float2 origin;         // サンプル (0, 0) のワールドの x, z
            float2 hole_min;       // 穴(内側の層の範囲。この中は内側の層を読む)。hole_min >= hole_max なら穴は無い
            float2 hole_max;
            float2 cell_origin;    // マス (0, 0) の角(覆いの格子)
            uint cells_x;
            uint cells_z;
            float cell_size;
            uint canopy;           // 森の密度の覆い(樹冠の高さを足す。g_buffers の番号。無ければ invalid_index)
            uint4 covers[ 2 ];     // 覆い 0〜5 のバッファ(色を混ぜる。[ i / 4 ][ i % 4 ]。無ければ invalid_index)
            uint tops;             // LOD の木のノードごとの一番高い所(float。gpu_terrain::import_node_tops()。g_buffers の番号)
            uint levels;           // LOD の数
            uint padding0;
            uint padding1;
            uint4 first_tops[ 4 ]; // LOD ごとの最初のノードの番号([ level / 4 ][ level % 4 ])
        };
        NE_SHADER_SIZE( water_reflection_layer, 176 );

        // トレースのフレームの定数(b1)。出力は u0(rgba16f: rgb = 当たった光 × 当たった割合、a = 当たった割合)、u1(r32f: 当たった距離)
        struct water_reflection_frame
        {
            terrain_frame terrain;            // マテリアルのレイヤー・覆いの色(当たった地面の色)
            environment_light environment;    // 当たった地面の空の光
            float3 sun_direction;             // 太陽への向き(単位)
            uint guide;                       // 水面の深度(半分の解像度。g_textures の番号)
            float3 sun_illuminance;
            uint color;                       // 水を描く前の scene_color(元の大きさ)
            uint depth;                       // 水を描く前の scene_depth
            uint pyramid;                     // その深度のピラミッド(ne/render/depth_pyramid.h。level 1〜)
            uint pyramid_levels;
            uint steps;                       // 画面内のマーチの回数の上限
            uint full_width;                  // 元の大きさ
            uint full_height;
            uint width;                       // 半分の解像度
            uint height;
            float thickness;                  // 画面内で当たったとみなす厚みの下限(メートル。遠い所は距離に比例して厚く)
            float distance;                   // 地形をたどる長さ(メートル)
            float top;                        // 地形と樹冠の一番高い所(これより上へ出たレイは何にも当たらない)
            float canopy_height;              // 森の密度 1 の所の樹冠の高さ(メートル)
            uint layer_count;
            uint canopy_cover;                // 森の密度の覆いの番号(樹冠の色は terrain.cover_far[ canopy_cover ]。無ければ invalid_index)
            uint padding1;
            uint padding2;
            water_reflection_layer layers[ water_reflection_max_layers ];
        };
        NE_SHADER_SIZE( water_reflection_frame, sizeof( terrain_frame ) + sizeof( environment_light ) + 96 + sizeof( water_reflection_layer ) * water_reflection_max_layers );

        // 時間方向のルート定数(b0)。出力は u0(rgba16f。次のフレームの history)
        struct water_reflection_temporal_constants
        {
            uint current;          // このフレームのトレース(rgba16f)
            uint distance;         // 当たった距離(r32f)
            uint guide;            // 水面の深度
            uint history;          // 前のフレームの結果(無ければ invalid_index)
            uint width;            // 半分の解像度
            uint height;
            float blend;           // 前の値に混ぜる今の値の割合
            uint padding;
        };
        NE_SHADER_SIZE( water_reflection_temporal_constants, 32 );
    }
}

#endif
