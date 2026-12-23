#pragma once

// シーンのパネルに重ねるマーク(scene_viewport が持つ): 光とカメラのアイコン、平行光源(太陽)の光線と地面に当たる所。
//
// - アイコン: 光(平行・点・スポット)とカメラのエンティティの位置に、画面に正対する 2D のアイコン(大きさは一定)。光は光の色。
//   選んでいるものには輪を付ける。カメラの後ろと画面の外のものは出さない。遠いものから描く
// - 光線(3D。debug_draw に足す。物の陰でも見える): 選んでいる平行光源の位置から、光の進む向き(エンティティの -Z)に矢印 1 本
//   (長さは画面の上で一定)。光の向きに地面(y = 0)まで線を伸ばし、当たる所に円
// - 視錐台(3D。同じく物の陰でも見える): 選んでいるカメラ(いくつでも)の near から frustum_distance までの線。遠い面の上に上向きの
//   三角。被写界深度を使う(f_stop > 0)カメラはピントの距離の面も。縦横比はゲームのパネルのもの
// - DDGI の範囲(3D。同じく物の陰でも見える): 選んでいる DDGI のボリューム(いくつでも)の枠。無効のボリュームは灰色。
//   ブリックとプローブの位置はパイプラインの設定で決まるので出さない(範囲はボリュームだけで決まる)
// - アイコンはシーンのパネルの中身に置いた canvas の要素が描く(3D の画面の画像の上、外枠の document の中)

#include "ne/core/types.h"
#include "ne/scene/debug_draw.h"
#include "ne/ui/document.h"
#include "ne/ui/world_panel.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <span>
#include <vector>

namespace ne::editor
{
    enum class scene_icon_kind : u8
    {
        sun,
        bulb,
        spot,
        camera,
        particles,   // パーティクルのエミッター
    };

    struct scene_icon
    {
        entt::entity entity = entt::null;
        scene_icon_kind kind = scene_icon_kind::sun;
        glm::vec2 position = glm::vec2( 0.0f );   // パネルの中(物理ピクセル)
        ui::color color = ui::color::white();
        float distance = 0.0f;                    // カメラから(メートル)
        bool selected = false;
    };

    struct scene_overlay_options
    {
        float icon_size = 22.0f;        // アイコン(論理ピクセル)
        float ray_length = 80.0f;       // 光線の長さ(論理ピクセル)
        float frustum_distance = 5.0f;  // 視錐台を描く遠い面の距離(メートル。射影は遠方無限なので表示用)
    };

    class scene_overlay final : non_copyable
    {
    public:
        // content: シーンのパネルの中身の要素(position: relative)
        scene_overlay( ui::document& doc, ui::node content, const scene_overlay_options& options = {} );
        ~scene_overlay();
        scene_overlay( scene_overlay&& ) = delete;
        scene_overlay& operator=( scene_overlay&& ) = delete;

        // ゲームスレッドで毎フレーム(document::update() の前)。camera はシーンのパネルのもの(viewport はパネルの大きさ)
        void update( const entt::registry& registry, entt::entity selected, const ui::world_camera& camera );
        // 選んでいる平行光源の光線と地面への線を足す
        void draw( const entt::registry& registry, entt::entity selected, const ui::world_camera& camera, scene::debug_draw& debug ) const;
        // 選んでいるカメラの視錐台を足す(aspect はゲームのパネルの縦横比)
        void draw_frustums( const entt::registry& registry, std::span<const entt::entity> selected, float aspect, scene::debug_draw& debug ) const;
        // 選んでいる DDGI のボリュームの範囲を足す
        void draw_ddgi( const entt::registry& registry, std::span<const entt::entity> selected, scene::debug_draw& debug ) const;
        // 選んだ照度のボリュームの範囲と、ベイクした葉のブリック(レベルごとの色。max_irradiance_bricks 個まで)
        void draw_irradiance_volumes( const entt::registry& registry, std::span<const entt::entity> selected, scene::debug_draw& debug ) const;
        // 選んでいるパーティクルのエミッターの出す形(ワールド行列で。cone・box は +Y の出す向きの矢印も)を足す
        void draw_particle_emitters( const entt::registry& registry, std::span<const entt::entity> selected, scene::debug_draw& debug ) const;

        std::span<const scene_icon> icons() const noexcept { return m_icons; }

    private:
        void paint_icons( ui::draw_list& list, const ui::canvas_context& context ) const;

        ui::document& m_doc;
        scene_overlay_options m_options;
        ui::node m_icon_layer;
        std::vector<scene_icon> m_icons;
    };
}
