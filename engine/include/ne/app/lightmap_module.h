#pragma once

// ライトマップのモジュール(runtime_module.h)。
//
// - コンポーネント scene::lightmaps(設定と結果)と scene::lightmap_instance(割り当て)を runtime::components() に登録する。
// - ライトマップ(.nlmap)の置き場を持ち、シーンの最初の enabled な scene::lightmaps の data を render::lightmap_view として渡す
//   (ne.gbuffer が読む)。
// - plan_lightmaps() は静的な物にアトラスの領域を割り当てる(ベイクの前にエディタが使う)。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/lightmap_atlas.h"
#include "ne/render/lightmaps.h"

#include <entt/entity/fwd.hpp>

#include <array>
#include <vector>

namespace ne::scene
{
    struct lightmaps;
    class component_registry;
}

namespace ne::app
{
    class lightmap_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit lightmap_module( runtime& rt );

        // ライトマップのアセットのストレージ(load() はどのスレッドからでも呼べる)
        render::lightmap_assets& assets() noexcept { return m_assets; }

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;

    private:
        render::lightmap_assets m_assets;
        std::array<render::lightmap_asset, frame_packet_count> m_views;   // パケットごと
    };

    // scene::lightmaps と scene::lightmap_instance を登録する(lightmap_module が使う。ライトマップの読み込みは別に登録する)
    void register_lightmap_components( scene::component_registry& components );

    // シーンの最初の enabled な scene::lightmaps の結果(無ければ空)
    render::lightmap_asset scene_lightmap( const entt::registry& registry );

    struct lightmap_target
    {
        entt::entity entity;
        render::lightmap_placement placement;
    };

    struct lightmap_layout
    {
        u32 page_count = 0;
        std::vector<lightmap_target> targets;   // ベイクする物(エンティティの並びの順)
        u32 loading = 0;                        // メッシュが読み込み中で入れなかった静的な物の数
    };

    // ライトマップを使う静的な物: static_object で lightmap_scale > 0、world_transform を持ち、メッシュにライトマップの UV がある
    bool uses_lightmap( const entt::registry& registry, entt::entity entity );

    // 静的な物にアトラスの領域を割り当てる。表面積はメッシュの表面積をワールドの拡大で変える(拡大が軸ごとに違えば近い値)
    lightmap_layout plan_lightmaps( const entt::registry& registry, const scene::lightmaps& settings );
}
