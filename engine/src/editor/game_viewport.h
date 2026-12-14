#pragma once

// ゲームのパネル(play_controller が持つ): プレイしている間はゲームの update() を呼び、ゲームが書いたパケットをパネルの
// テクスチャに描く。編集中はシーンの最初のカメラから見る。
//
// - ゲームのパネルを押したらゲームが入力を受ける(input_active())。ほかを押すか Shift+F1 で外れる。受けていなければ空の入力
// - ゲームに渡す入力の位置はパネルの中(物理ピクセル)。ゲームの UI のレイヤーはエディタのウィンドウには反映しない
// - 再生・停止は editor_app(元に戻すの記録とコンソールも触る)。始めと終わりに reset() でパケットを捨てる

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/platform/input.h"
#include "ne/ui/draw_list.h"

#include "play_session.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <optional>

namespace ne::editor
{
    class game_viewport final : non_copyable
    {
    public:
        game_viewport( rhi::device& device, entt::registry& registry, play_session& play );
        game_viewport( game_viewport&& ) = delete;
        game_viewport& operator=( game_viewport&& ) = delete;

        // テクスチャをパネルの大きさに合わせる(前のフレームのレイアウト。隠れていれば今のまま)
        void prepare( const app::frame_context& frame, const std::optional<ui::rect>& area );
        // 押した所で、ゲームが入力を受けるか決める(pointer_free: ほかの UI のポップアップなどが受けていない)
        void update_input( const platform::input_state& raw, bool pointer_free );
        bool input_active() const noexcept { return m_input_active; }
        // ゲームに渡した入力(プレイしていて、ゲームのパネルが入力を受けている間。無ければ nullptr)
        const platform::input_state* game_input() const noexcept { return m_play.running() && m_input_active ? &m_input : nullptr; }
        std::span<const platform::gamepad_state> game_gamepads() const noexcept { return m_gamepads; }
        void set_input_active( bool active ) noexcept { m_input_active = active; }
        void reset() { m_packet = {}; }

        // ゲームの 1 フレーム(プレイしていれば update()、編集中は最初のカメラ)。見えていればビューを frame.packet に入れる。
        // 描き直すのは、時間を進めている間と、scene_changed(登録したコンポーネントが変わった)・大きさが変わったとき
        void run( app::frame_context& frame, bool scene_changed );
        void late_update( app::frame_context& frame );

        u32 image() const noexcept { return m_drawn ? m_target.bindless() : shader::invalid_index; }
        glm::vec2 size() const noexcept { return m_size; }   // 物理ピクセル

    private:
        // ゲームに渡す frame_context(時間は play_session、入力・パケット・フォーカスはゲームのもの)
        app::frame_context context( const app::frame_context& frame );

        entt::registry& m_registry;
        play_session& m_play;
        app::view_target m_target;   // view_pipelines の 1(ゲームの定義)で描く
        std::optional<ui::rect> m_area;
        glm::vec2 m_size = glm::vec2( 1.0f );
        app::frame_packet m_packet;       // ゲームが書くパケット(一時停止の間は前のもの)
        platform::input_state m_input;    // ゲームに渡す入力
        platform::gamepad_states m_gamepads{};   // ゲームに渡すゲームパッド(ゲームのパネルが入力を受けている間だけ)
        app::input_focus m_focus;         // ゲームの UI のレイヤー
        bool m_input_active = false;
        bool m_drawn = false;
        bool m_warned_parameters = false;
        glm::vec2 m_drawn_size = glm::vec2( 0.0f );   // 前に描き直したときの大きさ
    };
}
