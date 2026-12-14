#pragma once

// 3D 空間に置く UI の板(ECS のコンポーネント)と、板を置く・光線で当てる計算。
//
// - 板は ui::document 1 つを、エンティティの scene::transform の位置(親があればワールドの位置)に、平面として置く。描くのは ne.ui
//   (world_ui_panel。画面の UI と同じ図形を、板の平面へ移して描く。テクスチャには描かない)。
// - 板の座標は document の物理ピクセル(論理ピクセル × 倍率。左上が原点、右・下が正)。
// - 置き方:
//     facing  fixed: transform の向き(板の表は +Z、右が +X、上が +Y) / billboard: カメラの向き(画面と平行)
//     sizing  world: 1 論理ピクセルを pixel_size メートルにする / screen: 画面の 1 論理ピクセルと同じ大きさ(名札など。
//             遠くても大きさが変わらない)
//   transform の位置に板の pivot(割合。既定は真ん中)が来る。transform の大きさ(scale)は使わない。
// - document と interaction の所有者はアプリ(コンポーネントは指すだけ)。ui::world_ui(ne/ui/world_ui.h)が
//   毎フレーム光線の入力を渡し、並べて draw_list に描く。

#include "ne/core/types.h"
#include "ne/ui/render_feature.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace ne::scene
{
    struct transform;
}

namespace ne::ui
{
    class document;
    class interaction;
    class text_field;

    enum class panel_facing : u8
    {
        fixed,       // transform の向きのまま
        billboard,   // カメラに向ける(画面と平行。上はカメラの上)
    };

    enum class panel_sizing : u8
    {
        world,    // ワールドの大きさ(1 論理ピクセル = pixel_size メートル)
        screen,   // 画面の大きさ(画面の 1 論理ピクセルと同じ。距離によらない)
    };

    // 光線(direction は長さ 1)
    struct ray
    {
        glm::vec3 origin = glm::vec3( 0.0f );
        glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f );
    };

    // 板を置く・光線を作るためのカメラ(ジッターの無い行列。射影は reversed-Z・遠方無限を前提にする)
    struct world_camera
    {
        glm::mat4 view = glm::mat4( 1.0f );
        glm::mat4 projection = glm::mat4( 1.0f );
        glm::mat4 view_projection = glm::mat4( 1.0f );
        glm::mat4 inverse_view_projection = glm::mat4( 1.0f );
        glm::vec3 position = glm::vec3( 0.0f );
        glm::vec3 right = glm::vec3( 1.0f, 0.0f, 0.0f );
        glm::vec3 up = glm::vec3( 0.0f, 1.0f, 0.0f );
        glm::vec3 forward = glm::vec3( 0.0f, 0.0f, -1.0f );   // 視線の向き(カメラの前)
        glm::vec2 viewport = glm::vec2( 1.0f );               // 画面の大きさ(物理ピクセル)
        float scale = 1.0f;                                    // DPI の倍率(画面の UI と同じ)

        static world_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix, glm::vec2 viewport_size, float pixel_scale = 1.0f );

        // 画面の点(物理ピクセル。左上が原点)を通る光線
        ray ray_at( glm::vec2 pixel ) const noexcept;
        // 視線の向きの距離 depth にある 1 物理ピクセルの大きさ(メートル)
        float pixel_size_at( float depth ) const noexcept;
        // ワールドの点 → 画面の点(物理ピクセル)。カメラの後ろ(近平面より手前)なら無し
        std::optional<glm::vec2> to_screen( glm::vec3 point ) const noexcept;
    };

    // コンポーネント: 3D 空間に置く UI の板
    struct world_panel
    {
        document* doc = nullptr;           // 描く document(所有者はアプリ)
        interaction* input = nullptr;      // 光線の入力を渡す interaction(無ければ入力を渡さない)
        // doc の中の文字の入力フィールド(所有者はアプリ。input で作る)。world_ui が板の入力の後に process() を呼ぶ(並べた後の処理と描くのは document)
        std::vector<text_field*> text_fields;
        glm::vec2 size = glm::vec2( 400.0f, 300.0f );   // 板の大きさ(論理ピクセル。document の viewport になる)
        glm::vec2 pivot = glm::vec2( 0.5f );            // transform の位置に来る板の点(板の大きさに対する割合。0,0 が左上)
        float pixel_size = 0.002f;                      // sizing が world のとき、1 論理ピクセルのメートル
        float resolution = 1.0f;                        // sizing が world のときの document の倍率(screen はカメラの倍率)
        panel_facing facing = panel_facing::fixed;
        panel_sizing sizing = panel_sizing::world;
        world_ui_depth depth = world_ui_depth::test;
        float occluded_opacity = 0.3f;   // depth が fade のとき、物の陰に掛ける不透明度
        float max_distance = 0.0f;       // カメラからこれより遠ければ描かず、入力も渡さない(0 なら制限なし)
        bool visible = true;
    };

    // 板の置き方を決めた結果(ui::world_ui が毎フレーム求める)
    struct panel_placement
    {
        glm::mat4 world = glm::mat4( 1.0f );   // 板の座標(document の物理ピクセル)からワールドへの変換
        glm::vec2 size = glm::vec2( 0.0f );    // 板の大きさ(document の物理ピクセル)
        float scale = 1.0f;                    // document の倍率(DPI)
        float distance = 0.0f;                 // カメラから transform の位置までの距離(メートル)
    };

    panel_placement place_panel( const world_panel& panel, const scene::transform& transform, const world_camera& camera );

    // 板が視錐台と重なりうるか(4 つの角がすべて同じ面の外なら false)
    bool panel_in_view( const panel_placement& placement, const world_camera& camera ) noexcept;

    // 光線と板の平面の交わり
    struct panel_hit
    {
        glm::vec2 point = glm::vec2( 0.0f );   // 交わった点の板の座標(document の物理ピクセル)
        float distance = 0.0f;                 // 光線の始点からの距離(メートル)
        bool inside = false;                   // 交わった点が板の四角の中にある
    };

    // 光線の前にある交わり(平面と平行・後ろなら nullopt)
    std::optional<panel_hit> intersect_panel( const panel_placement& placement, const ray& r ) noexcept;
}
