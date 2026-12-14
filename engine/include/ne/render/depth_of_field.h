#pragma once

// 被写界深度: カメラのレンズ(view.parameters に入れる型)と、錯乱円(ぼけの大きさ)の計算。
// app::run() が scene::camera から camera_lens を入れ、描画の機能 ne.depth_of_field(ぼかす)と
// ne.debug.circle_of_confusion(大きさを色で出す)が circle_of_confusion で読む。

#include "ne/core/types.h"

#include <optional>

namespace ne::render
{
    struct render_camera;

    // レンズの、ぼけを決める値(scene::camera と同じ意味)
    struct camera_lens
    {
        float focus_distance = 10.0f;   // ピントの合う距離(メートル)
        float f_stop = 0.0f;            // F 値。0 ならピンホール(ぼけない)
        float sensor_height = 0.024f;   // センサーの高さ(メートル)。出力の高さに対応させる
    };

    // 薄いレンズの錯乱円。半径(ピクセル、手前が負)= scale × ( 1 − ピントの距離 ÷ 距離 )。
    // scale = f² ÷ ( F値 × ( ピントの距離 − f ) ) ÷ 2 × 出力の高さ ÷ センサーの高さ(f は縦の画角とセンサーの高さから)。
    // シェーダーと同じ式(shader::dof_coc_radius)で求める
    struct circle_of_confusion
    {
        float scale = 0.0f;         // 無限遠での錯乱円の半径(ピクセル)
        float focus_ratio = 0.0f;   // ピントの距離 ÷ 近い面の距離(半径の式に使う)

        // camera の射影(縦の画角・近い面)と出力の高さ height で求める。ぼけないとき(ピンホール、
        // ピントの距離が焦点距離以下、近い面が正でない)は無し
        static std::optional<circle_of_confusion> of( const camera_lens& lens, const render_camera& camera, u32 height ) noexcept;

        // reversed-Z・遠方無限の深度(1 = 近い面、0 = 無限遠)での半径
        float radius_at_depth( float depth ) const noexcept;

        // 近い面から無限遠までで一番大きい |半径|
        float largest_radius() const noexcept;
    };
}
