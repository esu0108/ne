#pragma once

// renderer: 1 つのビューを、レンダーパイプラインに従って描く(スワップチェーンかテクスチャへ)。
// ビューの履歴(前のフレームのカメラ、フレームの数)を持ち、render_view に設定する。
// ビューごとの共通の定数(b2。make_view_constants())を作り、グラフの全部のパスに置く。
// レンダーグラフ・一時リソースのプール・ブラックボードを持ち、グラフの構築(各機能の build)→ compile → execute を行う。
//
// - render(): 1 フレームに1ビュー。device の begin_frame() と end_frame()(present)も行う
// - draw(): 1 フレームにいくつものビュー(エディタのシーンのパネルなど)。呼ぶ側が begin_frame() と end_frame() の間で、
//   ビューごとの renderer の draw() を呼ぶ(テクスチャに描くビューを先に、スワップチェーンを最後に)。ビューごとに履歴が別になる
//
// rhi を使うスレッド(描画スレッド)から呼ぶ。

#include "ne/core/result.h"
#include "ne/render/blackboard.h"
#include "ne/render/render_graph.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/render_target.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"

#include <optional>
#include <span>
#include <string>

namespace ne::render
{
    // output の 0 の値をスワップチェーンのモニターの値で埋め、mode を決める(renderer::render() が呼ぶ)
    void resolve_output( output_settings& output, const rhi::swap_chain& target ) noexcept;
    // テクスチャに描くとき: いつも SDR。0 の値は既定の明るさ
    void resolve_output( output_settings& output ) noexcept;

    class renderer final : non_copyable
    {
    public:
        explicit renderer( rhi::device& device );
        ~renderer();

        // グラフの構築に失敗した場合はエラーを返す(そのフレームは何も描かず、フレームだけ進める)。
        // 同じエラーは続けてログに出さない。outputs があれば、機能の結果(render_feature::publish())を書き足す
        result<void> render( rhi::swap_chain& target, render_pipeline& pipeline, render_view view, view_outputs* outputs = nullptr );
        // device の begin_frame() と end_frame() の間で呼ぶ(commands は begin_frame() のもの)。エラーは render() と同じ
        result<void> draw( rhi::command_context& commands, const render_target& target, render_pipeline& pipeline, render_view view,
                           view_outputs* outputs = nullptr );

        // カメラが飛んだとき(シーンの切り替えなど)に呼ぶ。次のフレームは前のフレームのカメラを今のカメラと同じにする
        void reset_history() noexcept { m_previous_camera.reset(); }

        const rg_statistics& statistics() const noexcept { return m_graph.statistics(); }
        std::span<const rg_pass_timing> pass_timings() const noexcept { return m_graph.pass_timings(); }
        rg_description describe() const { return m_graph.describe(); }   // 最後に描いたフレームのグラフの説明(次に描くまで)
        void set_async_compute( bool enabled ) noexcept { m_graph.set_async_compute( enabled ); }
        void set_aliasing( bool enabled ) noexcept { m_graph.set_aliasing( enabled ); }
        void set_pass_timing( bool enabled ) noexcept { m_graph.set_pass_timing( enabled ); }

    private:
        rhi::device& m_device;
        rg_resource_pool m_pool;
        render_graph m_graph;
        rg_blackboard m_blackboard;
        std::string m_last_error;
        std::optional<render_camera> m_previous_camera;
        u64 m_frame_index = 0;
    };
}
