#pragma once

// DDGI のモジュール(runtime_module.h。描画の機能 ne.ddgi と使う)。
//
//     desc.modules.push_back( &ne::app::ddgi_module::type );
//     registry.emplace<scene::ddgi_volume>( e, scene::ddgi_volume{ .size = …, .probes = rt.module<app::ddgi_module>().assets().load( id ) } );
//
// - インデックス(.nddgi)とブリック(.nddgibrick)の置き場を持ち、描画スレッドで読み込みを最終処理する。
// - コンポーネント scene::ddgi_volume と、インデックスを読む関数を runtime::components() に登録する。
// - シーンの enabled なボリュームを render::ddgi_volumes として渡す。読み戻し・全体のベイク・知らせる変化は、アプリが
//   frame_packet::parameters に入れる(render::ddgi_readback / ddgi_bake / ddgi_invalidations)。
//   結果は render_result::outputs の render::ddgi_snapshots / ddgi_bake_results。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/ddgi.h"

#include <array>
#include <vector>

namespace ne::app
{
    class ddgi_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit ddgi_module( runtime& rt );

        // インデックスの置き場(load() はどのスレッドでも)。ブリックは ne.ddgi が描画スレッドで読み込む
        render::ddgi_assets& assets() noexcept { return m_assets; }

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;

    private:
        render::ddgi_assets m_assets;
        render::ddgi_brick_assets m_bricks;
        std::array<std::vector<render::ddgi_volume>, frame_packet_count> m_volumes;   // パケットごと
    };

    // シーンの enabled なボリューム(transform を持つもの。エンティティの並びの順)。out を作り直す(領域は使い回す)
    void ddgi_volumes_from( const entt::registry& registry, std::vector<render::ddgi_volume>& out );
    std::vector<render::ddgi_volume> ddgi_volumes_from( const entt::registry& registry );
}
