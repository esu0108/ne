#pragma once

// エディタの再生(play_controller が持つ): 再生で今のシーンを文字に残してゲームの中身を作り、停止で中身を壊してシーンを戻す。
//
// - play(): シーンを save_scene() で残し、start でプレイする中身(app::application)を作る。作れなければシーンはそのまま(編集に戻る)
// - update() / late_update(): プレイしている間、エディタの update() / late_update() から呼ぶ。一時停止の間は呼ばない。
//   update() が false を返したら stop_requested()(エディタが停止する)
// - stop(): シーンのエンティティを消し(clear_scene。runtime::clear_scene() でモジュールのシーンの状態(ボイス・群衆など)も消す。
//   コンポーネントが中身の持つものを指していることがあるので、中身より先に)、中身を壊し、
//   残した文字から作り直す。選んでいたものは、残したときの順番で選び直す(プレハブのパーツは残さないので外れる)
// - プレイしている間のシーンの変更は停止で全部戻る。コンポーネントの登録表(component_registry)に無いコンポーネントは残らない

#include "ne/app/application.h"
#include "ne/core/result.h"
#include "ne/editor/selection.h"
#include "ne/render/render_target.h"
#include "ne/scene/component_registry.h"

#include <entt/entity/registry.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ne::editor
{
    enum class play_state : u8
    {
        editing,
        playing,
        paused,
    };

    class play_session final : non_copyable
    {
    public:
        using start_function = std::function<result<std::unique_ptr<app::application>>()>;

        // start が空なら再生できない(can_play() が false)。clear_scene: シーンを空にする(空なら registry.clear())
        play_session( entt::registry& registry, const scene::component_registry& components, start_function start,
                      std::function<void()> clear_scene = {} );
        ~play_session();
        play_session( play_session&& ) = delete;
        play_session& operator=( play_session&& ) = delete;

        bool can_play() const noexcept { return static_cast<bool>( m_start ); }
        play_state state() const noexcept { return m_state; }
        bool playing() const noexcept { return m_state != play_state::editing; }   // プレイしている(一時停止を含む)
        bool running() const noexcept { return m_state == play_state::playing; }   // 時間を進めている
        float time() const noexcept { return m_time; }                            // 再生してから進めた時間(秒)

        result<void> play( selection& selected );
        void set_paused( bool paused ) noexcept;
        // 戻したシーンの、再生する前のエンティティ → 作り直したエンティティ(残した順。元に戻すの履歴を付け替える)
        std::vector<std::pair<entt::entity, entt::entity>> stop( selection& selected );

        // プレイしている間に呼ぶ(一時停止の間は何もしない)。frame.time は再生してからの時間にする
        void update( app::frame_context& frame );
        void late_update( app::frame_context& frame );
        bool stop_requested() const noexcept { return m_stop_requested; }

    private:
        entt::registry& m_registry;
        const scene::component_registry& m_components;
        start_function m_start;
        std::function<void()> m_clear_scene;
        play_state m_state = play_state::editing;
        std::unique_ptr<app::application> m_game;
        std::string m_snapshot;                  // 再生したときのシーン
        std::vector<entt::entity> m_saved;       // 残したエンティティ(残した順)
        std::optional<std::size_t> m_selected;   // 再生したときに選んでいたもの(残した順の番号)
        float m_time = 0.0f;
        bool m_stop_requested = false;
    };

    // ゲームが書いたパケットを、テクスチャに描くビューにする(カメラ・背景・パラメータをコピーする。一時停止の間は同じパケットを使い続ける)。LOD の段は残さない
    // (シーンのビューが残す。render::lod_settings::keep_state)。パイプラインのパラメータとゲームのテクスチャのビューは使わない
    app::offscreen_view game_view( const app::frame_packet& packet, u32 pipeline, const render::render_target& target );
}
