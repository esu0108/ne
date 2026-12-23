// ne.terrain_water_simulation: 水の計算(terrain_view::simulation の gpu_shallow_water)を 1 フレームに 1 回進める。
// 地形の機能より前(prepare)に置く(地形の機能は計算の水深から水面と岸を作る)。地形を書き換えた所は起こす
#include "ne/terrain/render_features.h"

#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/gpu_terrain.h"

#include "interop/terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>

namespace ne::terrain
{
    namespace
    {
        using render::render_graph;
        using render::render_view;
        using render::rg_blackboard;
        using render::rg_buffer;

        constexpr std::array<std::string_view, 9> shader_names = { "ne.shallow_water_reset.cs", "ne.shallow_water_copy.cs",  "ne.shallow_water_faces.cs",
                                                                   "ne.shallow_water_limit.cs", "ne.shallow_water_apply.cs", "ne.shallow_water_depth.cs",
                                                                   "ne.shallow_water_falls.cs", "ne.shallow_water_wet.cs",   "ne.shallow_water_shore.cs" };

        // 水の中のサンプルを探す範囲(サンプル): 水際から、沈める深さが変わる所の終わり(shader::terrain_shore_first サンプル + range メートル)まで。
        // 水際は水の中のサンプルから最大で斜めの隣(√2 サンプル)まで離れるので、その分を足す
        u32 shore_radius( float range, float spacing )
        {
            return static_cast<u32>( std::ceil( shader::terrain_shore_first + std::max( range, 0.0f ) / std::max( spacing, 1e-3f ) + std::numbers::sqrt2_v<float> ) );
        }

        class water_simulation_feature final : public render::render_feature
        {
        public:
            explicit water_simulation_feature( std::array<rhi::unique_pipeline, 9> pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void build( render_graph& graph, rg_blackboard&, const render_view& view ) override
            {
                const terrain_view* source = view.parameters.find<terrain_view>();
                if( source == nullptr || source->terrain == nullptr || source->terrain->empty() || source->simulation.system == nullptr )
                {
                    return;
                }
                gpu_shallow_water& water = *source->simulation.system;
                if( !water.begin_frame( source->simulation.frame ) )
                {
                    return;   // このフレームはほかのビューで進めた
                }
                gpu_terrain& gpu = *source->terrain;
                const rg_buffer heights = gpu.import( graph );   // 書き換えを先に送る
                for( const sample_rect& rect : gpu.take_sent() )
                {
                    water.wake( rect );
                }
                // 描く水面の作り方(水の見た目の設定から): 水際の外 1 サンプル(斜めも)の先、shore_range まで探す
                drawn_water_settings drawn = water.drawn_water();
                drawn.thin_flow = source->water.thin_flow;
                drawn.film_depth = source->water.film_depth;
                drawn.shore_radius = shore_radius( source->water.shore_range, gpu.desc().spacing );
                water.set_drawn_water( drawn );
                water.add_passes( graph, heights, source->simulation.seconds,
                                  { .reset = m_pipelines[ 0 ].get(),
                                    .copy = m_pipelines[ 1 ].get(),
                                    .faces = m_pipelines[ 2 ].get(),
                                    .limit = m_pipelines[ 3 ].get(),
                                    .apply = m_pipelines[ 4 ].get(),
                                    .depth = m_pipelines[ 5 ].get(),
                                    .falls = m_pipelines[ 6 ].get(),
                                    .wet = m_pipelines[ 7 ].get(),
                                    .shore = m_pipelines[ 8 ].get() } );
            }

        private:
            std::array<rhi::unique_pipeline, 9> m_pipelines;
        };

        result<std::unique_ptr<render::render_feature>> create_water_simulation( const render::feature_context& context )
        {
            std::array<rhi::unique_pipeline, 9> pipelines;
            for( std::size_t i = 0; i < shader_names.size(); ++i )
            {
                auto pipeline = context.create_compute_pipeline( shader_names[ i ] );
                if( !pipeline )
                {
                    return pipeline.error();
                }
                pipelines[ i ] = std::move( pipeline ).value();
            }
            return std::make_unique<water_simulation_feature>( std::move( pipelines ) );
        }
    }

    const render::feature_type terrain_water_simulation_feature{ "ne.terrain_water_simulation", &create_water_simulation, { render::render_phase::prepare } };
}
