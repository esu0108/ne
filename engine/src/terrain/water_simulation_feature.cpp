// ne.terrain_water_simulation: 水の計算(terrain_view::simulation の gpu_shallow_water)を 1 フレームに 1 回進める。
// 地形の機能より前(prepare)に置く(地形の機能は計算の水深から水面と岸を作る)。地形を書き換えた所は起こす
#include "ne/terrain/render_features.h"

#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/gpu_terrain.h"

#include <array>
#include <string_view>

namespace ne::terrain
{
    namespace
    {
        using render::render_graph;
        using render::render_view;
        using render::rg_blackboard;
        using render::rg_buffer;

        constexpr std::array<std::string_view, 7> shader_names = { "ne.shallow_water_reset.cs", "ne.shallow_water_copy.cs",  "ne.shallow_water_faces.cs",
                                                                   "ne.shallow_water_limit.cs", "ne.shallow_water_apply.cs", "ne.shallow_water_depth.cs",
                                                                   "ne.shallow_water_falls.cs" };

        class water_simulation_feature final : public render::render_feature
        {
        public:
            explicit water_simulation_feature( std::array<rhi::unique_pipeline, 7> pipelines ) : m_pipelines( std::move( pipelines ) ) {}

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
                water.add_passes( graph, heights, source->simulation.seconds,
                                  { m_pipelines[ 0 ].get(), m_pipelines[ 1 ].get(), m_pipelines[ 2 ].get(), m_pipelines[ 3 ].get(), m_pipelines[ 4 ].get(),
                                    m_pipelines[ 5 ].get(), m_pipelines[ 6 ].get() } );
            }

        private:
            std::array<rhi::unique_pipeline, 7> m_pipelines;
        };

        result<std::unique_ptr<render::render_feature>> create_water_simulation( const render::feature_context& context )
        {
            std::array<rhi::unique_pipeline, 7> pipelines;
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
