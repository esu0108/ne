#pragma once

// app::gpu_work のフレーム側の操作。app::run() だけが呼ぶ(ゲームには見せないので、公開ヘッダーに置かない)

#include "ne/app/gpu_work.h"

#include <utility>

namespace ne::app::detail
{
    struct gpu_work_frames
    {
        // 受け付けを始め、頼みが来たときに呼ぶ関数を決める(app::run() の初め。wake は眠っているゲームスレッドを起こす)
        static void open( gpu_work& work, std::function<void()> wake ) { work.open( std::move( wake ) ); }
        // 受け付けをやめ、残りの頼みを知らせる(app::run() の終わり。GPU を待ち終えた後に呼ぶ: 記録済みのものは成功、まだのものは失敗)
        static void close( gpu_work& work ) { work.close(); }
        // 記録するか、GPU の完了を待っている頼みがある(描画スレッド)
        static bool pending( const gpu_work& work ) { return work.pending(); }
        // GPU が終えた頼みを知らせ、新しい頼みを record_one で記録する(描画スレッドが begin_frame() の後に呼ぶ。frame は今のフレームの番号)
        static void process( gpu_work& work, u64 frame, function_ref<void( const gpu_work::record_function& )> record_one )
        {
            work.process( frame, record_one );
        }
    };
}

namespace ne::app
{
    using detail::gpu_work_frames;
}
