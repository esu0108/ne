#pragma once

// 描画スレッドの外(エディタの変換のスレッドなど)から GPU の作業を頼むためのインターフェース。rhi のフレームとコマンドリストは描画スレッドだけが
// 使うので、ほかのスレッドは記録する関数を預け、描画スレッドがフレームの中で compute キューに記録する。
//
//   const bool done = rt.gpu_work().run( [ & ]( rhi::command_context& commands ) { ... } );   // GPU が終えるまで待つ
//
// - 記録する関数は描画スレッドが begin_frame() の後に呼ぶ。渡すのは compute キューのコマンドリスト(描画・レンダーパスと、
//   compute キューで使えない状態への遷移は使えない)。関数が使うリソースは run() が戻るまで生かしておく
// - 終わるのは、記録したフレームを GPU が終えたとき(frames_in_flight フレーム後の begin_frame())。頼みがある間、描画スレッドは
//   描くものが無くてもフレームを回す。エディタのフレームは compute キューの完了を待つので、重い作業はその分フレームを遅らせる
// - app::run() の前に頼んだものは、フレームが始まってから記録する。app::run() が終わると残りの頼みは失敗にし(run() が false)、
//   次の app::run() までの run() もすぐ false を返す

#include "ne/core/function_ref.h"
#include "ne/core/types.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace ne::rhi
{
    class command_context;
}

namespace ne::app
{
    namespace detail
    {
        struct gpu_work_frames;   // フレーム側の操作(app::run() だけが使う。engine/src/app/gpu_work_frames.h)
    }

    class gpu_work final : non_copyable
    {
    public:
        using record_function = std::function<void( rhi::command_context& )>;

        // どのスレッドからでも(描画スレッドを除く。描画スレッドから呼ぶとアサート)。GPU が終えたら true、
        // 受け付けなかった・終わる前に止めたら false
        bool run( record_function record );

    private:
        friend struct detail::gpu_work_frames;

        struct request
        {
            record_function record;
            bool submitted = false;
            u64 frame = 0;   // 記録したフレーム
            bool finished = false;
            bool succeeded = false;
        };

        void open( std::function<void()> wake );
        void close();
        bool pending() const;
        void process( u64 frame, function_ref<void( const record_function& )> record_one );
        void finish( request& r, bool succeeded );   // ロックを持って呼ぶ

        mutable std::mutex m_mutex;
        std::condition_variable m_finished;
        std::deque<request*> m_requests;   // run() の中の値を指す(run() は知らせるまで戻らない)
        std::vector<request*> m_recording;   // process() がロックの外で記録するもの(描画スレッドだけが使う)
        std::function<void()> m_wake;
        std::atomic<std::thread::id> m_render_thread;   // process() を呼んだスレッド(run() をそこから呼べない)
        bool m_closed = false;
    };
}
