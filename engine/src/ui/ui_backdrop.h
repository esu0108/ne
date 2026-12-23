#pragma once

// 後ろをぼかす(CSS の backdrop-filter。draw_list::add_backdrop())の、GPU の側の組み立て(ne.ui の中だけで使う)。
//
// ぼかすには、そこまでに描いた画面が要る。UI の図形はふだん 1 回で描くが、後ろをぼかす図形があると、その前で描くのを区切り、
// 描く先のその範囲を縮小してぼかし、続きを描く(plan_backdrops() が区切り方を決め、backdrop_blur がぼかすパスを足す)。
// - 間に描いたものと重ならない図形どうしは同じ区切りにまとめる(並んだ半透明の窓なら、何枚でも 1 回)。
// - 範囲の外の色は使わない(端で折り返す。CSS と同じ)。だから範囲ごとに別のテクスチャで済み、隣の窓の影響を受けない。
// - ぼかしの大きさに合わせて縮小してからぼかすので、大きくぼかしても重くならない(縮小と、描くときの拡大の分のぼけは σ から引く)。

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/unique_handle.h"

#include <glm/glm.hpp>

#include <span>
#include <utility>
#include <vector>

namespace ne::render
{
    struct feature_context;
}

namespace ne::ui
{
    class draw_list;

    // ぼかす範囲 1 つ(図形 1 つ分)
    struct backdrop_region
    {
        u32 primitive = 0;                       // draw_list の図形の番号
        glm::uvec2 origin = glm::uvec2( 0u );    // 描く先の中の左上(ピクセル)
        glm::uvec2 size = glm::uvec2( 0u );      // 大きさ(ピクセル)
        u32 reduction = 1;                       // 1 辺を何分の 1 に縮めてぼかすか(2 の累乗)
        float sigma = 0.0f;                      // 縮めた後のぼかしの σ(縮めた後のピクセル)。0 ならぼかさない

        glm::uvec2 texels() const noexcept { return ( size + reduction - 1u ) / reduction; }   // 縮めた後の大きさ
    };

    // 区切り 1 つ: 図形 primitive の前で描くのを区切り、regions の [first_region, first_region + region_count) をぼかす
    struct backdrop_group
    {
        u32 primitive = 0;
        u32 first_region = 0;
        u32 region_count = 0;
    };

    struct backdrop_plan
    {
        std::vector<backdrop_region> regions;   // 図形の順
        std::vector<backdrop_group> groups;
    };

    // list の中の後ろをぼかす図形を集めて、区切り方を決める(画面や切り抜きの外の図形は入らない)。viewport は描く先の大きさ(ピクセル)
    backdrop_plan plan_backdrops( const draw_list& list, glm::uvec2 viewport );

    // ぼかすときに読む、そこまでに描いた画面
    struct backdrop_source
    {
        render::rg_texture color;     // 描く先。HDR10 なら scene_color(無ければ黒)
        render::rg_texture overlay;   // HDR10 の ui_overlay
        u32 encoding = 0;             // shader::ui_backdrop_*
        float scale = 1.0f;           // shader::ui_backdrop_down_constants の scale と maximum
        float maximum = 1.0f;
        glm::uvec2 size = glm::uvec2( 0u );   // 描く先の大きさ
    };

    class backdrop_blur
    {
    public:
        static result<backdrop_blur> create( const render::feature_context& context );

        // regions をぼかすパスを足して、範囲ごとの結果を返す(同じ順)。
        // 結果の左上の texels() のピクセルに入る。残りは使わない
        std::vector<render::rg_texture> add_passes( render::render_graph& graph, const backdrop_source& source, std::span<const backdrop_region> regions ) const;

    private:
        backdrop_blur( rhi::unique_pipeline down, rhi::unique_pipeline blur ) : m_down( std::move( down ) ), m_blur( std::move( blur ) ) {}

        rhi::unique_pipeline m_down;
        rhi::unique_pipeline m_blur;
    };
}
