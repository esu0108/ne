#pragma once

// ne.light_probes のベイク専用の影のマップ(persistent_texture "shadow"。D32)。置いているブリックを shadow_margin 広げて囲む太陽の正射影に、
// 影を落とす静的な物を描く。射影・静的な物が変わったか、中身が無い(初め・捨てられた・描いたフレームが失われた)ときだけ描き直す。
// メインのカメラによらない

#include "ne/render/light_probe_planner.h"
#include "ne/render/render_feature.h"
#include "render/features/shadow_casters.h"

#include <optional>

namespace ne::render::features
{
    class light_probe_shadow_map
    {
    public:
        // ベイクに使う影(map が無ければ影なし)
        struct binding
        {
            rg_texture map;
            light_probe_shadow_view view;
        };

        explicit light_probe_shadow_map( shadow_casters casters ) : m_casters( std::move( casters ) ) {}

        // 静的な物が変わった(次の add() で描き直す)
        void invalidate() noexcept { m_stale = true; }

        // bounds(置いているブリックを囲むボックス。無ければ影なし)の影のマップを、要れば描くパスを足して返す
        binding add( render_graph& graph, const render_view& view, const scene_source& source, const std::optional<light_probe_bounds>& bounds,
                     const light_probe_raster_settings& settings );

    private:
        shadow_casters m_casters;   // 深度だけ(ne.directional_shadows と同じシェーダー)
        light_probe_shadow_view m_view;    // 最後に描いた射影
        rg_persistent_content m_content;   // 描いた影のマップが残っているか
        bool m_stale = true;
    };
}
