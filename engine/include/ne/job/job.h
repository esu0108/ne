#pragma once

// ジョブシステム(enkiTS の薄いラッパー)。enkiTS のヘッダーはここに出さず、差し替えられるようにする。
//
// スレッド番号: 0 がスケジューラーを作ったスレッド(メインスレッド)、1〜 がワーカー、その後ろが外部スレッド。
// 各処理には実行中のスレッド番号が渡されるので、スレッドごとのバッファの添字に使える。
//
// 外部スレッド: ゲームスレッドや描画スレッドのような専用スレッド。register_external_thread() で登録すると、
// そのスレッドからも parallel_for() や wait() を呼べ、待つ間は処理を手伝う。

#include "ne/core/function_ref.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <memory>

namespace ne::job
{
    // 処理する範囲 [begin, end)
    struct range
    {
        u32 begin = 0;
        u32 end = 0;

        constexpr range() noexcept = default;
        constexpr range( u32 first, u32 last ) noexcept : begin( first ), end( last ) {}
        // コピーを自分で書くのは、値で渡すときにメモリで渡させるため。レジスタ 1 つに入れて渡すと、MSVC 14.52 の /O2 が
        // begin を配列の番号に使う所で上位 32 ビットの end を消さず、範囲の外を読むことがある(job_tests.cpp で起きた)
        constexpr range( const range& other ) noexcept : begin( other.begin ), end( other.end ) {}
        constexpr range& operator=( const range& ) noexcept = default;
    };

    struct scheduler_desc
    {
        u32 worker_threads = 0;     // ワーカーのスレッドの数(0 なら「論理コアの数 - 1」)
        u32 external_threads = 0;   // register_external_thread() で登録できる専用スレッドの数
    };

    class scheduler;

    // 非同期に実行する処理。派生して execute() を実装する。
    // submit() してから done() になるまで、オブジェクトを破棄・再投入してはならない(デストラクタで確認する)。
    class task : non_copyable
    {
    public:
        // set_size 個の要素を、min_range 個以上ずつに分けて並列に execute() する(既定は1回だけ実行)
        explicit task( u32 batch_size = 1, u32 min_range = 1 ) noexcept;
        virtual ~task();

        bool done() const noexcept;

        // 次の submit() で処理する要素数を変える(実行中は不可)
        void set_size( u32 batch_size, u32 min_range = 1 ) noexcept;

    protected:
        virtual void execute( range items, u32 thread_index ) = 0;

    private:
        friend class scheduler;
        struct backend;
        backend& get_backend() noexcept;
        const backend& get_backend() const noexcept;

        static constexpr std::size_t backend_size = 128;
        alignas( std::max_align_t ) std::byte m_backend[ backend_size ];
    };

    class scheduler : non_copyable
    {
    public:
        static result<std::unique_ptr<scheduler>> create( const scheduler_desc& desc = {} );
        ~scheduler();   // 実行中の処理の完了を待ってから、ワーカーを止める

        u32 thread_count() const noexcept;   // 処理に加わるスレッドの数(ワーカーに、メインスレッドと外部スレッドを足したもの)

        // 呼んだスレッドを外部スレッドとして登録する(枠が無ければ false)。終了前に unregister する
        bool register_external_thread();
        void unregister_external_thread();

        // [0, count) を min_range 個以上ずつに分けて並列に処理し、すべて終わるまで待つ。
        // 呼んだスレッドも待つ間に処理を手伝う。function はスレッドセーフに書く
        void parallel_for( u32 count, u32 min_range, function_ref<void( range, u32 thread_index )> function );

        void submit( task& work );
        void wait( const task& work );   // work が終わるまで待つ(待つ間、他の処理を手伝う)

    private:
        scheduler();
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
