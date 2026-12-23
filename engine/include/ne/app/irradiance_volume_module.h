#pragma once

// 照度のボリュームのモジュール(runtime_module.h)。
//
//     desc.modules.push_back( &ne::app::irradiance_volume_module::type );
//     registry.emplace<scene::irradiance_volume>( e, scene::irradiance_volume{ .size = …,
//                                                 .data = rt.module<app::irradiance_volume_module>().assets().load( id ) } );
//
// - ベイクした値(.nirvol)の置き場を持つ。
// - コンポーネント scene::irradiance_volume と、値を読む関数を runtime::components() に登録する。
// - シーンの enabled なボリュームの値を render::irradiance_volumes として渡す(描くのは ne.irradiance_volume。ベイクしたときの配置に描く)。
// - irradiance_volume_shape_of() はコンポーネントから形を作る(エディタがベイクと、ベイクしたときとの比較に使う)。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/irradiance_volume.h"

#include <array>
#include <vector>

namespace ne::scene
{
    struct irradiance_volume;
}

namespace ne::app
{
    class irradiance_volume_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit irradiance_volume_module( runtime& rt );

        // 値の置き場(load() はどのスレッドでも)
        render::irradiance_volume_assets& assets() noexcept { return m_assets; }

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;

    private:
        render::irradiance_volume_assets m_assets;
        std::array<std::vector<render::irradiance_volume_asset>, frame_packet_count> m_volumes;   // パケットごと
    };

    // コンポーネント volume と、そのエンティティのワールド行列 world から、ボリュームの形を作る
    render::irradiance_volume_shape irradiance_volume_shape_of( const scene::irradiance_volume& volume, const glm::mat4& world ) noexcept;
}
