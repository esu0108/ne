#include "ne/app/frame_pipeline.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"
#include "ne/platform/platform.h"

#include <array>
#include <condition_variable>
#include <mutex>
#include <cstdint>
#include <thread>
#include <type_traits>
#include <vector>

namespace ne::app
{
    namespace
    {
        // ゲームと描画の間のパケットの受け渡し
        struct packet_queue
        {
            std::mutex mutex;
            std::condition_variable changed;
            u64 produced = 0;        // ゲームが書き終えたフレーム数
            u64 consumed = 0;        // 描画が処理し終えたフレーム数
            bool stop = false;       // 停止の要求(メインスレッドまたはゲームから)
            bool game_finished = false;
        };

        // 外部スレッドとしてジョブシステムに登録している間の RAII
        struct external_thread_scope
        {
            explicit external_thread_scope( job::scheduler& jobs_ ) : jobs( jobs_ ), registered( jobs_.register_external_thread() )
            {
                if( !registered )
                {
                    log_error( "ジョブシステムの外部スレッドの枠が足りません(scheduler_desc::external_threads を増やしてください)" );
                }
            }
            ~external_thread_scope()
            {
                if( registered )
                {
                    jobs.unregister_external_thread();
                }
            }
            external_thread_scope( const external_thread_scope& ) = delete;
            external_thread_scope& operator=( const external_thread_scope& ) = delete;

            job::scheduler& jobs;
            bool registered;
        };

        // std::thread のネイティブハンドル(MSVC では HANDLE)を platform::wait_for_messages_or() に渡す形にする
        template <class Thread>   // テンプレートにして、使わない側の分岐をコンパイルしない
        void* wait_handle( Thread& thread )
        {
            auto native = thread.native_handle();
            if constexpr( std::is_pointer_v<decltype( native )> )
            {
                return native;
            }
            else
            {
                return reinterpret_cast<void*>( static_cast<std::uintptr_t>( native ) );   // Windows 以外(テスト用)
            }
        }

        void game_thread( job::scheduler& jobs, packet_queue& queue, function_ref<bool( u64, u32 )> game )
        {
            external_thread_scope scope( jobs );
            for( u64 frame = 0;; ++frame )
            {
                {
                    // 書こうとしているパケットを、描画が読み終わるまで待つ
                    std::unique_lock lock( queue.mutex );
                    queue.changed.wait( lock, [ & ] { return queue.stop || frame - queue.consumed < frame_packet_count; } );
                    if( queue.stop )
                    {
                        break;
                    }
                }

                const bool keep_running = game( frame, static_cast<u32>( frame % frame_packet_count ) );

                std::scoped_lock lock( queue.mutex );
                if( !keep_running )
                {
                    queue.stop = true;
                    break;
                }
                queue.produced = frame + 1;
                queue.changed.notify_all();
            }
            std::scoped_lock lock( queue.mutex );
            queue.game_finished = true;
            queue.changed.notify_all();
        }

        void render_thread( job::scheduler& jobs, packet_queue& queue, function_ref<void( u64, u32 )> render_packet )
        {
            external_thread_scope scope( jobs );
            for( ;; )
            {
                u64 frame;
                {
                    std::unique_lock lock( queue.mutex );
                    queue.changed.wait( lock, [ & ] { return queue.consumed < queue.produced || queue.game_finished; } );
                    if( queue.consumed == queue.produced )
                    {
                        break;   // ゲームが終わり、書き終わったパケットもすべて処理した
                    }
                    frame = queue.consumed;
                }

                render_packet( frame, static_cast<u32>( frame % frame_packet_count ) );

                std::scoped_lock lock( queue.mutex );
                queue.consumed = frame + 1;
                queue.changed.notify_all();
            }
        }
    }

    void run_frame_pipeline( job::scheduler& jobs, const frame_pipeline_callbacks& callbacks )
    {
        packet_queue queue;
        std::thread game( game_thread, std::ref( jobs ), std::ref( queue ), callbacks.game );
        std::thread render_worker( render_thread, std::ref( jobs ), std::ref( queue ), callbacks.render );

        const auto request_stop = [ & ] {
            std::scoped_lock lock( queue.mutex );
            queue.stop = true;
            queue.changed.notify_all();
        };

        // メインスレッド: メッセージを処理しながら、両スレッドの終了を待つ。
        // 描画スレッドの DXGI 呼び出しがウィンドウにメッセージを送ることがあるので、終了待ちの間もメッセージを処理し続ける
        std::vector<void*> running = { wait_handle( game ), wait_handle( render_worker ) };
        bool stop_requested = false;
        while( !running.empty() )
        {
            const int signaled = platform::wait_for_messages_or( running );
            if( signaled >= 0 )
            {
                running.erase( running.begin() + signaled );
                continue;
            }
            const bool quit = !platform::pump_messages( false );
            if( !stop_requested && ( quit || !callbacks.main() ) )
            {
                stop_requested = true;
                request_stop();
            }
        }

        game.join();
        render_worker.join();
    }
}
