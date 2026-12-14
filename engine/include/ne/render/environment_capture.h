#pragma once

// 環境マップの撮影(エディタの「ライティング → 環境マップを作る」。scene::environment_capture)。
//
//   1. 位置から 6 面を、90° の正方形のビュー(cube_face_view())で描く。ビューの parameters には environment_capture_request と
//      render::still_view(ジッターも履歴も使わない)を入れる
//   2. ne.environment_capture(エディタがシーンのパネルのパイプラインの transparent の最後に足す)が、ポストプロセスの手前の
//      scene_color(線形 HDR、露出をかける前。描く大きさは面の大きさと違ってもよい)を読み戻し、数フレーム後に
//      environment_capture_results に出す(app::render_result::frame_outputs)
//   3. 6 面をパノラマにし(cube_to_panorama())、Radiance HDR(.hdr。asset::write_radiance_hdr())にする。ne_cook が .nibl にする
//
// 面の割り付けは共有の ne/interop/sampling.h(TextureCube の面。ne の向きの z を反転)。面の画像は行の順で、上の行が面の t = −1

#include "ne/core/types.h"
#include "ne/render/environment_bake.h"

#include <glm/glm.hpp>

#include <span>
#include <vector>

namespace ne::render
{
    inline constexpr u32 cube_face_count = 6;

    // ビューの parameters に入れる頼み(このビューの scene_color を読み戻す)
    struct environment_capture_request
    {
        u64 request = 0;   // 頼む側が決める 0 でない番号(結果にそのまま返す)
        u32 face = 0;
    };

    // 読み戻した 1 面(線形 HDR の放射輝度。行の順)
    struct environment_capture_face
    {
        u64 request = 0;
        u32 face = 0;
        u32 width = 0;
        u32 height = 0;
        std::vector<glm::vec3> radiance;
    };

    // ne.environment_capture の結果(frame_outputs)
    struct environment_capture_results
    {
        std::vector<environment_capture_face> faces;
    };

    // 面 face を position から撮るビュー行列(右手系。縦の画角 90°、縦横比 1 の射影と組む)
    glm::mat4 cube_face_view( u32 face, const glm::vec3& position ) noexcept;

    // 6 面(faces[ i ] が面 i。大きさは面ごと)を width × height のパノラマにする(面の中は双線形、端で止める)
    environment_panorama cube_to_panorama( std::span<const environment_capture_face, cube_face_count> faces, u32 width, u32 height );
}
