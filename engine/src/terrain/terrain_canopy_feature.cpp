// ne.terrain_canopy(after_opaque: 樹冠による空の遮り)。説明は ne/terrain/render_features.h、シェーダーは terrain_canopy.hlsl

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "terrain_draw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <span>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // ne.terrain_canopy: 樹冠による空の遮りを ambient_occlusion に掛ける(説明は ne/terrain/render_features.h)
        class terrain_canopy_feature_impl final : public render_feature
        {
        public:
            explicit terrain_canopy_feature_impl( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "strength", m_strength, 0.0f, 1.0f );
                list.add( "density", m_density, 0.0f, 10.0f );
                list.add( "depth", m_depth, 0.1f, 100.0f );
                list.add( "height", m_height, 0.0f, 200.0f );
                list.add( "fade_start", m_fade_start, 0.0f, 100000.0f );
                list.add( "fade_end", m_fade_end, 0.0f, 100000.0f );
                list.add( "cover", m_cover, 0u, max_covers - 1u );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = view.parameters.find<terrain_view>();
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( source == nullptr || source->terrain == nullptr || source->terrain->empty() || !depth || m_strength <= 0.0f )
                {
                    return;
                }
                gpu_terrain& gpu = *source->terrain;
                const rg_buffer cover = gpu.import_cover( graph, std::min( m_cover, max_covers - 1u ) );
                if( !cover )
                {
                    return;   // 森の密度の覆いが無い
                }
                const rg_texture ao_in = blackboard.find( slots::ambient_occlusion );
                const rg_texture_desc& depth_desc = graph.desc( depth );
                const rg_texture_desc size = ao_in ? graph.desc( ao_in ) : depth_desc;
                const cell_paint_desc& cells = gpu.cell_grid();
                const shader::terrain_canopy_frame frame{ .cell_origin = cells.origin,
                                                          .cell_size = std::max( cells.cell_size, 1e-3f ),
                                                          .strength = std::clamp( m_strength, 0.0f, 1.0f ),
                                                          .height_origin = gpu.desc().origin,
                                                          .spacing = std::max( gpu.desc().spacing, 1e-3f ),
                                                          .canopy_height = std::max( m_height, 0.0f ),
                                                          .depth = std::max( m_depth, 0.1f ),
                                                          .density = std::max( m_density, 0.0f ),
                                                          .canopy_unit = canopy_unit,
                                                          .fade_start = std::max( m_fade_start, 0.0f ),
                                                          .fade_end = std::max( m_fade_end, 0.0f ),
                                                          .padding = {} };
                const shader::terrain_canopy_constants constants{ .depth = shader::invalid_index,
                                                                  .ao_in = shader::invalid_index,
                                                                  .cover = shader::invalid_index,
                                                                  .canopy = shader::invalid_index,
                                                                  .heights = shader::invalid_index,
                                                                  .width = size.width,
                                                                  .height = size.height,
                                                                  .depth_width = depth_desc.width,
                                                                  .depth_height = depth_desc.height,
                                                                  .cells_x = cells.cells_x,
                                                                  .cells_z = cells.cells_z,
                                                                  .samples_x = gpu.samples_x(),
                                                                  .samples_z = gpu.samples_z(),
                                                                  .padding1 = 0,
                                                                  .padding2 = 0,
                                                                  .padding3 = 0 };
                const rg_buffer heights = gpu.import( graph );
                const rg_buffer canopy = gpu.import_canopy( graph );   // 無ければ樹冠の上端は height で一定
                struct pass_data
                {
                    rg_texture depth;
                    rg_texture ao_in;   // 無ければ無効
                    rg_buffer cover;
                    rg_buffer canopy;   // 無ければ無効
                    rg_buffer heights;
                    rg_texture ao_out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "gpu.canopy", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.depth = builder.read( depth );
                        d.ao_in = ao_in ? builder.read( ao_in ) : rg_texture{};
                        d.cover = builder.read( cover );
                        d.canopy = canopy ? builder.read( canopy ) : rg_buffer{};
                        d.heights = builder.read( heights );
                        d.ao_out = builder.write( builder.create_texture(
                            "ambient_occlusion.canopy", { .width = size.width, .height = size.height, .format = rhi::format::r8_unorm } ) );
                    },
                    [ pipeline = m_pipeline.get(), constants, frame ]( const pass_data& d, rg_context& context ) {
                        shader::terrain_canopy_constants bound = constants;
                        bound.depth = context.bindless( d.depth );
                        bound.ao_in = d.ao_in ? context.bindless( d.ao_in ) : shader::invalid_index;
                        bound.cover = context.bindless( d.cover );
                        bound.canopy = d.canopy ? context.bindless( d.canopy ) : shader::invalid_index;
                        bound.heights = context.bindless( d.heights );
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bound );
                        commands.set_constant_buffer( frame );
                        const rhi::unordered_access_view uavs[] = { context.uav( d.ao_out ) };
                        commands.set_unordered_access( uavs );
                        commands.dispatch( rhi::group_count( bound.width, shader::terrain_canopy_group ),
                                           rhi::group_count( bound.height, shader::terrain_canopy_group ) );
                    } );
                blackboard.set( slots::ambient_occlusion, data.ao_out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            float m_strength = 0.8f;   // 葉に全部遮られる所で減らす空の光の割合(横から入る光は残す)
            float m_density = 0.25f;   // 森の密度が 1 の所の葉の濃さ(1 メートルあたり。樹冠の上端から depth 下で 1 − e^(−2.5) が遮られる)
            float m_depth = 10.0f;     // 樹冠の厚み(メートル)
            float m_height = 22.0f;    // 樹冠の上端の地面からの高さ(マスごとの高さ terrain_module::canopy() が無いとき)
            float m_fade_start = 0.0f; // カメラからこの距離から遮りを弱め、fade_end で 0(fade_end が fade_start 以下なら弱めない)
            float m_fade_end = 0.0f;
            u32 m_cover = 0;           // 森の密度の覆いの番号(terrain_module::cover())
        };

        result<std::unique_ptr<render::render_feature>> create_terrain_canopy( const render::feature_context& context )
        {
            auto pipeline = context.create_compute_pipeline( "ne.terrain_canopy.cs" );
            if( !pipeline )
            {
                return pipeline.error();
            }
            return std::make_unique<terrain_canopy_feature_impl>( std::move( pipeline ).value() );
        }
    }

    const render::feature_type terrain_canopy_feature{ "ne.terrain_canopy", &create_terrain_canopy, { render::render_phase::after_opaque } };
}
