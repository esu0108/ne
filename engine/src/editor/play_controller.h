#pragma once

// エディタの再生(editor_app が 1 つ持つ): プレイする中身(play_session)とゲームのパネル(game_viewport)を持ち、再生・一時停止・停止を
// まとめて行う。
//
// - start(): (コンソールの設定なら)ログを消し、シーンの元に戻すの記録を止めてプレイを始め、ゲームのパネルを見せて入力を渡す
// - stop(): シーンを再生する前に戻し、元に戻すの記録を戻して、作り直したエンティティに履歴を付け替える
// - 壊れる順: ゲームのパネル → プレイする中身

#include "ne/app/runtime.h"
#include "ne/editor/selection.h"

#include "console_panel.h"
#include "editor_shell.h"
#include "game_viewport.h"
#include "log_buffer.h"
#include "play_session.h"
#include "scene_tab.h"

namespace ne::editor
{
    struct play_controller_desc
    {
        app::runtime& rt;
        play_session::start_function start;   // 空なら再生できない
        log_buffer& log;
        const console_panel& console;
        scene_tab& scene;
        editor_shell& shell;
        selection& selected;
    };

    class play_controller final : non_copyable
    {
    public:
        explicit play_controller( play_controller_desc desc );

        play_session& session() noexcept { return m_play; }
        const play_session& session() const noexcept { return m_play; }
        game_viewport& game() noexcept { return m_game; }
        const game_viewport& game() const noexcept { return m_game; }

        void start();
        void stop();
        void toggle();         // 編集中なら始め、プレイしている間は一時停止・再開
        void toggle_pause();   // プレイしている間だけ

    private:
        log_buffer& m_log;
        const console_panel& m_console;
        scene_tab& m_scene;
        editor_shell& m_shell;
        selection& m_selected;
        play_session m_play;
        game_viewport m_game;   // ゲームのパネル(m_play を使う)
    };
}
