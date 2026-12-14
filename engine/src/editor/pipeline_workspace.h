#pragma once

// レンダーパイプラインのワークスペース(editor_app が 1 つ持つ): GPU プロファイラのパネルと、選んでいる対象を結ぶ。
//
// - process(): 選んでいる対象(editor_document::profile())のレポートをプロファイラに出し(変わったときだけ)、プロファイラの頼み
//   (測る・機能を選ぶ)を対象に渡す。プロファイラに出すものが無い対象なら空にする
// スレッド: ゲームスレッド。

#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include "editor_document.h"
#include "pipeline_timeline.h"

namespace ne::editor
{
    class pipeline_workspace final : non_copyable
    {
    public:
        // profiler_panel: GPU プロファイラのパネルの中身(editor_shell::panel_content( panels::profiler ))
        pipeline_workspace( ui::document& doc, ui::interaction& input, ui::node profiler_panel, const text_catalog& texts );

        // 毎フレーム(開いている対象を動かす前)
        void process( const platform::input_state& raw, float scale, float delta_time, editor_document* active );   // 選んでいる対象(無ければ nullptr)

        pipeline_timeline& profiler() noexcept { return m_profiler; }

    private:
        pipeline_timeline m_profiler;
        u64 m_shown = 0;   // 出している対象(profile_source::profile_id()。0 なら無し)
        u64 m_revision = 0;
    };
}
