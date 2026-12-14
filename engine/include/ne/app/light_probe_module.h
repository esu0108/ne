#pragma once

// ライトプローブのモジュール(runtime_module.h。描画の機能 ne.light_probes と使う)。
//
//     desc.modules.push_back( &ne::app::light_probe_module::type );
//     registry.emplace<scene::light_probe_volume>( e, scene::light_probe_volume{ .size = …, .probes = rt.module<app::light_probe_module>().assets().load( id ) } );
//
// - インデックス(.nprobes)とブリック(.nbrick)の置き場を持ち、描画スレッドで読み込みを最終処理する。
// - コンポーネント scene::light_probe_volume と、インデックスを読む関数を runtime::components() に登録する。
// - シーンの enabled なボリュームを render::light_probe_volumes として渡す。読み戻し・全体のベイク・知らせる変化は、アプリが
//   frame_packet::parameters に入れる(render::light_probe_readback / light_probe_bake / light_probe_invalidations)。
//   結果は render_result::outputs の render::light_probe_snapshots / light_probe_bake_results。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/light_probes.h"

#include <array>
#include <vector>

namespace ne::app
{
    class light_probe_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit light_probe_module( runtime& rt );

        // インデックスの置き場(load() はどのスレッドでも)。ブリックは ne.light_probes が描画スレッドで読み込む
        render::light_probe_assets& assets() noexcept { return m_assets; }

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;

    private:
        render::light_probe_assets m_assets;
        render::light_probe_brick_assets m_bricks;
        std::array<std::vector<render::light_probe_volume>, frame_packet_count> m_volumes;   // パケットごと
    };

    // シーンの enabled なボリューム(transform を持つもの。エンティティの並びの順)。out を作り直す(領域は使い回す)
    void light_probe_volumes_from( const entt::registry& registry, std::vector<render::light_probe_volume>& out );
    std::vector<render::light_probe_volume> light_probe_volumes_from( const entt::registry& registry );
}
