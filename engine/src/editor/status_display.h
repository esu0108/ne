#pragma once

// ステータスバーの中身(editor_app.cpp だけが使う)。エディタが毎フレームの値(status_values)を集めて渡し、ここが文に直して外枠に出す。
//
// - FPS は続けて描いたフレームから(描かない間は数えない。止まっていた後の 1 フレームの長い間も数えない)。見せる数は 0.5 秒ごと
//   (数え方で文字が変わると、それだけで描き直すことになる)。出すのは時間を進めている間だけ(ほかは描かないフレームがあるので)

#include "ne/app/application.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/gizmo.h"

#include "editor_shell.h"

#include <optional>
#include <span>
#include <string>

namespace ne::editor
{
    struct status_values
    {
        std::size_t selected = 0;           // 選んでいる数
        std::string primary;                // 選んでいるもの(主)の名前(1 つのとき)
        bool running = false;               // プレイしていて時間を進めている
        gizmo_mode mode = gizmo_mode::translate;
        gizmo_space space = gizmo_space::world;
        bool can_copy = false;
        u64 warnings = 0;                   // ログの数
        u64 errors = 0;
        std::optional<float> camera_speed;  // シーンのカメラの速さを変えたすぐ後なら m/s
        std::optional<float> lightmap_bake; // ライトマップをベイクしている間(0〜1)
    };

    class status_display final : non_copyable
    {
    public:
        status_display( editor_shell& shell, const text_catalog& texts ) : m_shell( shell ), m_texts( texts ) {}

        void update( float delta_time, std::span<const app::render_result> rendered, const status_values& values );

    private:
        editor_shell& m_shell;
        const text_catalog& m_texts;
        float m_frame_time = 1.0f / 60.0f;   // 1 フレームの時間(滑らかにした秒。描いたフレームから)
        float m_fps_shown = 60.0f;           // ステータスバーに出している FPS
        float m_fps_timer = 0.0f;
    };
}
