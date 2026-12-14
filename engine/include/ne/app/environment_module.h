#pragma once

// 環境マップの環境光(IBL)と背景のモジュール(runtime_module.h)。
//
//     desc.modules.push_back( &ne::app::environment_module::type );
//     registry.emplace<scene::environment_light>( e, scene::environment_light{ .environment = rt.module<app::environment_module>().assets().load( id ) } );
//
// - 環境(.nibl)の置き場を持ち、描画スレッドで読み込みを最終処理する。
// - コンポーネント scene::environment_light・scene::environment_capture(撮る所。エディタが撮る)と、環境を読む関数を
//   runtime::components() に登録する。
// - シーンの最初の environment_light を、描画の機能(ne.lighting)へ render::environment_lighting として渡す。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/environment.h"

#include <array>
#include <optional>

namespace ne::scene
{
    class component_registry;
}

namespace ne::app
{
    class environment_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit environment_module( runtime& rt );

        // 環境光のアセットのストレージ(load() はどのスレッドからでも呼べる)
        render::environment_assets& assets() noexcept { return m_assets; }

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;

    private:
        render::environment_assets m_assets;
        std::array<std::optional<render::environment_lighting>, frame_packet_count> m_packets;   // パケットごと
    };

    // scene::environment_light と scene::environment_capture を登録する(environment_module が使う。環境の読み込みは別に登録する)
    void register_environment_components( scene::component_registry& components );

    // シーンの最初の environment_light(無ければ値なし)
    std::optional<render::environment_lighting> environment_from( const entt::registry& registry );
}
