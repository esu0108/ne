// depth_of_field.hlsl と ne.depth_of_field(features/depth_of_field.cpp)、render::circle_of_confusion が共有する定義
#ifndef NE_INTEROP_DEPTH_OF_FIELD_H
#define NE_INTEROP_DEPTH_OF_FIELD_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_DOF_FN
#else
#define NE_DOF_FN inline
#endif

namespace ne
{
    namespace shader
    {
        // タイルの大きさ(半解像度のピクセル。全解像度で 32 ピクセル)。準備のパスは 1 グループ 1 タイル
        static const uint dof_tile_size = 16;
        // 近傍のタイルの範囲(±2 タイル)。ぼけの半径の上限は dof_tile_size × dof_neighbor_reach(半解像度)
        static const uint dof_neighbor_reach = 2;
        static const uint dof_group_size = 8;   // 近傍・集める・最終処理・重ねるのパス

        // 錯乱円の半径(ピクセル、手前が負)。薄いレンズの式を、reversed-Z・遠方無限の深度で書いたもの
        // (距離 = near ÷ 深度、focus_ratio = ピントの距離 ÷ near なので 深度 × focus_ratio = ピントの距離 ÷ 距離)。
        // coc_scale は無限遠の半径
        NE_DOF_FN float dof_coc_radius( float coc_scale, float focus_ratio, float depth )
        {
            return coc_scale * ( 1.0f - depth * focus_ratio );
        }

        // ルート定数(b0)。5 つのパスで共有し、使わない番号は invalid_index
        struct dof_constants
        {
            uint color;       // scene_color(全解像度)
            uint depth;       // scene_depth(全解像度。準備のパスだけ)
            uint half_color;  // 半解像度の色(rgb)と錯乱円の半径(a。半解像度のピクセル、手前が負)
            uint tiles;       // タイルごと: x = 手前のぼけの最大、y = |半径| の最大、z = |半径| の最小
            uint neighbors;   // tiles の近傍の最大・最小
            uint far_layer;   // 奥のレイヤー(rgb)
            uint near_layer;  // 手前のレイヤー(rgb はアルファを掛けた色、a = 覆う割合)
            uint width;
            uint height;
            uint half_width;
            uint half_height;
            uint tiles_x;
            uint tiles_y;
        };
        NE_SHADER_SIZE( dof_constants, 52 );

        // フレームの定数(b1。準備と集めるパス)
        struct dof_frame
        {
            float coc_scale;       // dof_coc_radius() の係数(全解像度のピクセル)
            float focus_ratio;
            float max_radius;      // 全解像度のピクセル
            uint  rings;           // 集めるときの輪の数(輪 k に 8k 個)
            uint  blades;          // 絞りの羽根の数。3 未満なら円
            float blade_rotation;  // ラジアン
            float pad0;
            float pad1;
        };
        NE_SHADER_SIZE( dof_frame, 32 );
    }
}

#endif
