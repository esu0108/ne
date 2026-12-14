#pragma once

// GPU(rhi の compute)で環境をベイクする environment_baker(ライブラリ ne_cook_gpu)。
// シェーダーは <shader_directory>/ne_cook.*.cso(tools/cook/shaders/)。
//
// - 1 回のベイクは gpu_runner::run() 1 回(記録して送り、GPU が終えたら読み戻す)
// - runner を渡さなければ、最初のベイクのときに自分のデバイスを作る(ne_cook_cli)。エディタは app::gpu_work で描画スレッドに
//   記録させる runner を渡す(D3D12 のデバイスはアダプターごとに 1 つなので、2 つ目の rhi::device を作らない)

#include "ne/cook/environment_baker.h"
#include "ne/core/function_ref.h"
#include "ne/core/result.h"

#include <filesystem>
#include <memory>

namespace ne::rhi
{
    class command_context;
    class device;
}

namespace ne::cook
{
    // GPU で作業を 1 つ動かすインターフェース
    class gpu_runner
    {
    public:
        virtual ~gpu_runner() = default;

        // 使うデバイス(初めて呼んだときに作ってよい。作れなければエラー)
        virtual result<rhi::device*> device() = 0;
        // record に記録させて送り、GPU が終えるまで待つ。record は compute キューで使えるものだけを記録する
        // (compute キューで動かす runner もあるので。描画・レンダーパスと、ピクセルシェーダーの状態への遷移は使わない)
        virtual result<void> run( function_ref<void( rhi::command_context& )> record ) = 0;
    };

    // device の上で、フレームを 1 つ使って動かす runner(begin_frame() → end_frame() → wait_idle()。描画のフレームの外から使う。
    // device は持たない)
    std::unique_ptr<gpu_runner> make_frame_runner( rhi::device& device );

    std::unique_ptr<environment_baker> make_gpu_environment_baker( std::filesystem::path shader_directory, std::unique_ptr<gpu_runner> runner = {} );
}
