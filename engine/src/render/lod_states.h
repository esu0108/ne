#pragma once

// LOD の状態の枠(ビューごと)。engine/src/render の中だけで読む(gpu_scene が持つ)。
//
// 枠はインスタンスの数の u32 のバッファの 2 組。片方が前のフレームの LOD(カリングが読む)、もう一方にこのフレームの LOD を
// 書く(メインのパス)。next_frame() ごとに組を入れ替える。0 番(ビューの番号 0)は必ずあり、ほかはビューの番号で引く。
// しばらく使わない枠は捨て(空いた枠は次に足すビューが使う)、作ったばかりの枠は次の upload() で 0(LOD 0)にする

#include "ne/core/function_ref.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include <vector>

namespace ne::render::detail
{
    class lod_states
    {
    public:
        struct buffers
        {
            rhi::buffer_handle previous;   // 前のフレームの LOD(読む)
            rhi::buffer_handle next;       // このフレームの LOD(書く)
        };

        explicit lod_states( rhi::device& device ) : m_device( device ) {}

        void resize( u32 instance_capacity );    // インスタンスのバッファを作り直した(枠も同じ数に作り直す)
        void next_frame( u64 revision );        // 組を入れ替え、しばらく使っていない枠を捨てる
        u32 slot_for( u64 view_key, u64 revision );
        u32 count() const noexcept;             // 作ってある枠
        buffers of( u32 index ) const noexcept;   // 無ければ 0 番

        void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const;
        void upload( rhi::command_context& context );

    private:
        struct slot
        {
            rhi::unique_buffer states[ 2 ];
            u32 capacity = 0;    // インスタンスの数(m_capacity と違えば作り直す)
            bool clear = false;  // 作ったばかり(次の upload() で 0 にする)
            u64 used = 0;        // 最後に使ったフレーム(gpu_scene::revision())
            u64 key = 0;         // ビューの番号
        };
        bool create( slot& s );

        rhi::device& m_device;
        std::vector<slot> m_slots;
        u32 m_parity = 0;     // この組が前のフレーム
        u32 m_capacity = 0;   // インスタンスのバッファの数
    };
}
