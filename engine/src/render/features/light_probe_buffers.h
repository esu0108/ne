#pragma once

// ne.light_probes が持つ GPU のバッファ: プローブ(スロット × 64 個 × 1088 バイト。スロット light_probes)と索引(スロット light_probe_index)。
// フレームをまたいで残し(履歴の破棄では消さない)、毎フレーム取り込む。light_probes.upload は索引の変わった所と、
// 新しく置いたブリックの初めの値(.nbrick の値か、まだ値が無いマーク。大きければ数フレームに分ける)を書く

#include "ne/core/result.h"
#include "ne/render/light_probe_planner.h"
#include "ne/render/render_feature.h"

namespace ne::render::features
{
    class light_probe_buffers
    {
    public:
        explicit light_probe_buffers( rhi::device& device ) : m_device( device ) {}

        // プローブのバッファを slots 個のスロットにする。作り直したら true(中身は未定義なので planner をやり直す)
        result<bool> ensure_probes( u32 slot_count );
        // 索引のバッファを size バイト以上にする(作り直したら、次の upload ですべてを書く)
        result<void> ensure_index( std::size_t size );

        struct imported
        {
            rg_buffer probes;
            rg_buffer index;
        };
        // 取り込み、planner の索引の変わった所と初めの値を書くパスを足す
        imported add_upload( render_graph& graph, const light_probe_planner& planner );

    private:
        rhi::device& m_device;
        rhi::unique_buffer m_probes;
        u32 m_slots = 0;
        rhi::unique_buffer m_index;
        u64 m_index_capacity = 0;
        bool m_index_fresh = true;   // 作り直した(次の upload ですべてを書く)
    };
}
