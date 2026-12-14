#pragma once

// ui::world_ui: 3D 空間に置く UI の板(ui::world_panel を持つエンティティ)の system。
//
// 1 フレームの順(ゲームスレッド):
//     world.process( registry, camera, { .input = input, .gamepads = gamepads, .delta_time = dt } );   // 光線の入力を板の interaction に渡す
//     (ゲームが interaction のイベントを読み、document のスタイル・文字を変える)
//     world.update( registry, camera, dt, packet.world_ui );   // 板を置き、document を並べて draw_list に描く
//     view.parameters.set( ui::world_ui_panels{ packet.world_ui.panels() } );   // 描画スレッドで render_view に渡す(ne.ui が描く)
//
// 入力:
// - カーソルの光線が一番近くで当たった板(四角の中、max_distance の中、blocking_distance より手前)にポインタを渡す。
//   板の interaction には、当たった点を板の座標(document の物理ピクセル)にしたポインタの入力が届く。
//   ほかの板には「外にいる」入力を渡す(乗っている状態が外れる)。
// - 押したまま(interaction::capturing())の板には、離すまで、光線と板の平面の交わりを渡し続ける(外へ出ても)。
// - キーボード・文字・ゲームパッドの入力は、最後に押した板(focused())だけに渡す。何も無い所を押すとどの板にも渡さない。
// - 文字の入力フィールド(world_panel::text_fields。板の interaction で作る): 板の interaction の後に text_field::process() を呼び、
//   update() で document::update() → document::paint()(入力フィールドのキャレット・選択は document_component として重なる)。
//   IME の候補ウィンドウは text_input_area()(キャレットを画面へコピーした四角)を window::set_text_input() に渡す。変換中のまま
//   フォーカスが外れたフィールドはそのフィールドに確定するので、committed_composition() なら window::cancel_composition() を呼ぶ。
// - 画面の UI がポインタを使っている間(pointer_available = false)は、どの板にもポインタを渡さない。
//   物に隠れた板に当てないときは、アプリが光線の当たる物までの距離(物理の raycast など)を blocking_distance に渡す。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/render_feature.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/world_panel.h"

#include <entt/entity/fwd.hpp>
#include <entt/entity/entity.hpp>

#include <limits>
#include <optional>
#include <memory>
#include <span>
#include <vector>

namespace ne::ui
{
    // 1 フレーム分の板の描画(フレームパケットに1つずつ持ち、使い回す。描画スレッドが読み終わるまで書き換えない)
    class world_ui_frame final : non_copyable
    {
    public:
        void clear();
        std::span<const world_ui_panel> panels() const noexcept { return m_panels; }

        // 板を1枚足し、描く draw_list を返す(確保した draw_list は使い回す)
        draw_list& add( const world_ui_panel& panel );

    private:
        std::vector<std::unique_ptr<draw_list>> m_lists;
        std::vector<world_ui_panel> m_panels;
    };

    // world_ui::process() に渡す1フレーム分の入力
    struct world_ui_input
    {
        const platform::input_state& input;
        std::span<const platform::gamepad_state> gamepads = {};   // ゲームパッドの状態(キーボードを渡す板へ渡す)
        float delta_time = 0.0f;
        bool pointer_available = true;   // ポインタを使える(false: 画面の UI がポインタを使っている)
        float blocking_distance = std::numeric_limits<float>::infinity();   // 光線の当たる物までの距離(メートル。これより遠い板には当てない)
    };

    class world_ui final : non_copyable
    {
    public:
        void process( entt::registry& registry, const world_camera& camera, const world_ui_input& in );

        // 板を置き、見える板の document を並べ(update)、frame に描く。frame は初めに空にする
        void update( entt::registry& registry, const world_camera& camera, float delta_time, world_ui_frame& frame );

        // キーボードを渡す板の入力フィールドにフォーカスがある(IME を有効にする)
        bool wants_text_input() const noexcept { return m_text_area.has_value(); }
        // その入力フィールドのキャレットを画面へコピーして囲んだ四角(物理ピクセル。update() の後)。IME の候補ウィンドウの位置に使う
        std::optional<rect> text_input_area() const noexcept { return m_text_area; }
        // このフレームの process() で、変換中のままフォーカスが外れて確定した入力フィールドがあった
        bool committed_composition() const noexcept { return m_committed_composition; }

        entt::entity hovered() const noexcept { return m_hovered; }   // ポインタを渡している板(押したままの板も)
        entt::entity focused() const noexcept { return m_focused; }   // キーボードの入力を渡す板
        bool wants_pointer() const noexcept { return m_hovered != entt::null; }   // 板がポインタを使っている(ゲームはその間ポインタを使わない)
        bool wants_keyboard() const noexcept { return m_focused_text_input; }   // キーボードを渡す板の、入力フィールドにフォーカスがある
        platform::cursor_shape cursor() const noexcept { return m_cursor; }   // ポインタを渡している板のカーソルの形
        void clear_focus( entt::registry& registry );   // キーボードの入力をどの板にも渡さない(板の中のフォーカスも外す)

    private:
        // ポインタを渡す板と、そこでの点(板の座標。外なら -1)
        struct pointer_target
        {
            entt::entity panel = entt::null;
            glm::vec2 point = glm::vec2( 0.0f );
        };

        pointer_target find_target( entt::registry& registry, const world_camera& camera, const world_ui_input& in ) const;
        void focus_pressed( entt::registry& registry, const world_ui_input& in, entt::entity target );
        void dispatch( entt::registry& registry, const world_ui_input& in, const pointer_target& target );

        entt::entity m_hovered = entt::null;
        entt::entity m_capture = entt::null;
        entt::entity m_focused = entt::null;
        bool m_focused_text_input = false;
        bool m_committed_composition = false;
        std::optional<rect> m_text_area;
        platform::cursor_shape m_cursor = platform::cursor_shape::arrow;
    };
}
