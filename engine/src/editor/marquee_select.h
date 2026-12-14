#pragma once

// シーンのパネルの矩形選択(scene_viewport が使う): 何も無い所で左ボタンを押してドラッグすると、囲んだ四角で選ぶ。
//
// - start_distance(物理ピクセル)より動いたら始める(短ければクリック。selection_picker が選ぶ)。押した時点でギズモ・UI が
//   ポインタを使っていれば(input にイベントが無い)始めない。Alt(注視点の周りを回る)と右ボタン(カメラ)の間も始めない
// - 押したときの修飾キー: 無し = 選び直す、Shift = 足す、Ctrl = 外す。ドラッグしている間も選びを変える(輪郭線もその場で)
// - Esc で取り消して、押す前の選びに戻す
// - 当て方(marquee_candidates()): メッシュ(読み終わったもの)は境界の箱を画面に映した四角の中心、形の無いもの(marker の
//   コンポーネント。光・カメラなど)は位置が四角に入れば選ぶ。カメラの後ろは選ばない。隠れていても選ぶ(GPU の当たりは使わない)。
//   プレハブのパーツは一番外のインスタンスのルートに上げる。skip(エディタのカメラなど)は選ばない

#include "ne/core/types.h"
#include "ne/editor/selection.h"
#include "ne/platform/input.h"
#include "ne/scene/component_registry.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/world_panel.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace ne::editor
{
    enum class marquee_mode : u8
    {
        replace,   // 選び直す
        add,       // Shift: 足す
        remove,    // Ctrl: 外す
    };

    // 四角(物理ピクセル。camera の画面の中)で当たるもの(並びは registry の順。重なりは 1 つ)
    std::vector<entt::entity> marquee_candidates( const entt::registry& registry, const scene::component_registry& components,
                                                  const ui::world_camera& camera, const ui::rect& area, entt::entity skip = entt::null );

    class marquee_select final : non_copyable
    {
    public:
        explicit marquee_select( float start_distance = 4.0f ) : m_start_distance( start_distance ) {}

        // input はシーンのパネルの入力(位置はパネルの中。ギズモ・UI が使った分は消したもの)。選びを変えたら true
        bool update( const platform::input_state& input, const entt::registry& registry, const scene::component_registry& components,
                     const ui::world_camera& camera, selection& selected, entt::entity skip = entt::null );

        bool active() const noexcept { return m_active; }             // ドラッグして四角で選んでいる
        std::optional<ui::rect> area() const noexcept;                // 今の四角(active() の間だけ)
        marquee_mode mode() const noexcept { return m_mode; }

    private:
        void cancel( selection& selected );

        float m_start_distance;
        std::optional<glm::vec2> m_press;   // 左ボタンを押した所
        glm::vec2 m_cursor = glm::vec2( 0.0f );
        marquee_mode m_mode = marquee_mode::replace;
        bool m_active = false;
        std::vector<entt::entity> m_before;   // 始めたときの選び
        entt::entity m_before_primary = entt::null;
        std::vector<entt::entity> m_hits;     // 前のフレームに当たったもの(変わったときだけ選び直す)
    };
}
