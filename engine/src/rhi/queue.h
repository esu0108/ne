#pragma once

#include "rhi/d3d12_common.h"

#include "ne/rhi/device.h"

namespace ne::rhi
{
    // コマンドキューとフェンスの組。D3D12 の呼び出しの失敗は所有者(device::impl::report())に知らせる。
    // 失敗すると続けられないので、その後は CPU で待たない(待っても進まない)
    class queue : non_copyable
    {
    public:
        queue() = default;
        ~queue();

        result<void> initialize( device::impl& owner, ID3D12Device* device, queue_type kind );

        ID3D12CommandQueue* native() const noexcept { return m_queue.get(); }
        queue_type type() const noexcept { return m_type; }

        // フェンスをシグナルし、その値を返す
        u64 signal();

        // 指定した値までの完了を CPU で待つ(デバイスが失われていれば待たない)
        void wait( u64 value );

        // 別のキューのフェンス値を GPU 上で待つ(キュー間の同期)
        void wait_gpu( const queue& other, u64 value );

        bool is_completed( u64 value ) const noexcept { return completed_value() >= value; }
        u64 completed_value() const noexcept;

        // 記録中で、まだ送信していないコマンドがあるかどうか。
        // 遅延破棄で「次にシグナルする値」まで待つべきかの判断に使う。
        void set_open_work( bool value ) noexcept { m_open_work = value; }

        // 今の時点で破棄したオブジェクトが、安全に解放できるようになるフェンス値
        u64 release_point() const noexcept { return m_open_work ? m_last_signaled + 1 : m_last_signaled; }

        void execute( ID3D12CommandList* const* lists, u32 count );

    private:
        device::impl* m_owner = nullptr;
        com_ptr<ID3D12CommandQueue> m_queue;
        com_ptr<ID3D12Fence> m_fence;
        HANDLE m_event = nullptr;
        u64 m_last_signaled = 0;
        bool m_open_work = false;
        queue_type m_type = queue_type::graphics;
    };
}
