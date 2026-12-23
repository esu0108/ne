// ne.terrain_water(after_lighting: 水面)。説明は ne/terrain/render_features.h、シェーダーは terrain_water.hlsl・terrain_water_copy.hlsl・
// terrain_caustics.hlsl(水底の光の網)

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "terrain_draw.h"
#include "water_caustics.h"
#include "water_reflections.h"
#include "water_waves.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <optional>
#include <span>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // -----------------------------------------------------------------------------------------
        // ne.terrain_water: 水面(ライティングの後)
        // -----------------------------------------------------------------------------------------
        // ne.terrain_water の debug(調べるための表示。interop の terrain_water_debug_* の順)
        enum class water_debug : u32
        {
            off,
            normal,
            depth,
            below,
            reflection,
            flow,
        };
        constexpr std::string_view water_debug_names[] = { "off", "normal", "depth", "below", "reflection", "flow" };

        class terrain_water_feature_impl final : public render_feature
        {
        public:
            void parameters( parameter_list& list ) override
            {
                list.add( "debug", m_debug, water_debug_names );
                list.add( "reflections", m_reflections );   // 地形と画面内の物の映り込み(false なら空だけ)
            }

            terrain_water_feature_impl( rhi::device& device, graphics_shaders shaders, rhi::unique_pipeline copy, caustics_passes caustics,
                                        water_reflections reflections )
                : m_device( device ), m_shaders( std::move( shaders ) ), m_copy( std::move( copy ) ), m_caustics_passes( std::move( caustics ) ),
                  m_reflection_passes( std::move( reflections ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                if( source == nullptr )
                {
                    return;
                }
                const rg_texture color = blackboard.find( slots::scene_color );
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rg_texture_desc color_desc = graph.desc( color );
                rg_texture motion = blackboard.find( slots::motion_vectors );
                if( motion && ( graph.desc( motion ).width != color_desc.width || graph.desc( motion ).height != color_desc.height ) )
                {
                    motion = {};
                }

                gpu_terrain& gpu = *source->terrain;
                gpu_shallow_water* simulation = source->simulation.system;
                m_nodes.clear();
                const terrain_layers layers = layers_of( *source );
                const terrain_layer_draws draws =
                    select_layers( layers, source->lod, view, true, simulation != nullptr ? &simulation->node_mask( gpu.tree() ) : nullptr, m_nodes );
                if( m_nodes.empty() )
                {
                    return;
                }
                const pipeline_entry* pipelines = pipeline_for( graph, color_desc.format, static_cast<bool>( motion ) );
                if( pipelines == nullptr )
                {
                    return;
                }

                const terrain_layer_buffers layer_buffers = import_layers( graph, layers, layer_extra::flows );
                std::array<rg_buffer, max_layers> fetch;
                if( source->water.fetch_cover >= 0 && static_cast<u32>( source->water.fetch_cover ) < max_covers )
                {
                    for( u32 id = 0; id < layers.count; ++id )
                    {
                        fetch[ id ] = layers.layers[ id ].terrain->import_cover( graph, static_cast<u32>( source->water.fetch_cover ) );
                    }
                }
                const rg_buffer nodes = upload_nodes( graph, m_nodes, "gpu.water_nodes" );
                const water_flow_buffers flow = import_water( graph, *source );

                // 水を描く前の色をコピーする(水の下の景色として読む)
                struct copy_data
                {
                    rg_texture source;
                    rg_texture background;
                };
                const copy_data& copied = graph.add_pass<copy_data>(
                    "gpu.water_background", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.source = builder.read( color );
                        d.background = builder.write( builder.create_texture(
                            "gpu.water_background", { .width = color_desc.width, .height = color_desc.height, .format = color_desc.format } ) );
                    },
                    [ pipeline = m_copy.get() ]( const copy_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.background );
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants(
                            shader::terrain_water_copy_constants{ .source = context.bindless( d.source ), .width = size.width, .height = size.height, .padding = 0 } );
                        const rhi::unordered_access_view uavs[] = { context.uav( d.background ) };
                        commands.set_unordered_access( uavs );
                        commands.dispatch( rhi::group_count( size.width, shader::terrain_water_copy_group ),
                                           rhi::group_count( size.height, shader::terrain_water_copy_group ) );
                    } );

                // 波の表(波の設定が変わったときだけ作り直す)と、水底の光の網を作るときの定数
                m_waves.update( source->water, caustics_layout_of( source->water ).size );
                const std::optional<shader::terrain_caustics_frame> caustics_constants =
                    make_caustics_frame( source->water, m_waves.caustics(), -glm::normalize( view.light.direction ), view.time );
                const shader::terrain_water_frame water_frame = make_water_frame( *source, view, static_cast<u32>( m_debug ), m_waves.surface(), caustics_constants );

                // 地形と画面内の物の映り込み: 水面の深度(半分の解像度)を描いてから求める
                water_reflections::traced reflection;
                rg_texture surface_depth;
                if( m_reflections )
                {
                    struct guide_data
                    {
                        terrain_layer_buffers layers;
                        rg_buffer nodes;
                        water_flow_buffers flow;
                        rg_texture depth;
                    };
                    const guide_data& guide = graph.add_pass<guide_data>(
                        "gpu.water_guide", queue_type::graphics,
                        [ & ]( rg_builder& builder, guide_data& d ) {
                            d.layers = read_layers( builder, layer_buffers, layers.count );
                            d.nodes = builder.read( nodes );
                            d.flow = flow;
                            read_water( builder, flow );
                            d.depth = builder.create_texture( "terrain_water.guide", water_reflections::guide_desc( color_desc.width, color_desc.height ) );
                            builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                        },
                        [ pipeline = m_reflection_passes.guide_pipeline(), frame = water_frame, layers, draws, skirt = source->skirt_slope ](
                            const guide_data& d, rg_context& context ) {
                            draw_water_layers( context, pipeline, frame, layers, draws, d.layers, {}, d.nodes, d.flow, skirt );
                        } );
                    surface_depth = guide.depth;
                    reflection = m_reflection_passes.add( graph, { .guide = guide.depth,
                                                                    .color = color,
                                                                    .depth = depth,
                                                                    .source = source,
                                                                    .layers = &layers,
                                                                    .buffers = &layer_buffers,
                                                                    .water = &water_frame } );
                }

                // 水底の光の網: 水面の深度があれば、見える画素のあるフレームだけ作る
                const caustics_passes::output caustics =
                    caustics_constants ? m_caustics_passes.add( graph, *caustics_constants, surface_depth, depth ) : caustics_passes::output{};

                struct water_data
                {
                    rg_texture background;
                    caustics_passes::output caustics;
                    rg_texture reflection;
                    rg_texture reflection_distance;
                    terrain_layer_buffers layers;
                    std::array<rg_buffer, max_layers> fetch;   // 層ごとの水際までの距離の覆い(water_look::fetch_cover)
                    rg_buffer nodes;
                    water_flow_buffers flow;
                };
                graph.add_pass<water_data>(
                    "gpu.water", queue_type::graphics,
                    [ & ]( rg_builder& builder, water_data& d ) {
                        d.background = builder.read( copied.background );
                        if( caustics.texture )
                        {
                            d.caustics.texture = builder.read( caustics.texture );
                        }
                        if( caustics.use )
                        {
                            d.caustics.use = builder.read( caustics.use );
                        }
                        if( reflection.color )
                        {
                            d.reflection = builder.read( reflection.color );
                            d.reflection_distance = builder.read( reflection.distance );
                        }
                        d.layers = read_layers( builder, layer_buffers, layers.count );
                        for( u32 id = 0; id < layers.count; ++id )
                        {
                            if( fetch[ id ] )
                            {
                                d.fetch[ id ] = builder.read( fetch[ id ] );
                            }
                        }
                        d.nodes = builder.read( nodes );
                        d.flow = flow;
                        read_water( builder, flow );
                        builder.color_target( color, rhi::load_op::load );
                        if( motion )
                        {
                            builder.color_target( motion, rhi::load_op::load );
                        }
                        builder.depth_target( depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = pipelines->pipeline.get(), frame = water_frame, layers, draws, skirt = source->skirt_slope ]( const water_data& d,
                                                                                                                         rg_context& context ) {
                        shader::terrain_water_frame bound = frame;
                        bound.background = context.bindless( d.background );
                        if( d.caustics.texture )
                        {
                            bound.caustics = context.bindless( d.caustics.texture );
                        }
                        if( d.caustics.use )
                        {
                            bound.caustics_use = context.bindless( d.caustics.use );
                        }
                        if( d.reflection )
                        {
                            bound.reflection = context.bindless( d.reflection );
                            bound.reflection_distance = context.bindless( d.reflection_distance );
                        }
                        draw_water_layers( context, pipeline, bound, layers, draws, d.layers, d.fetch, d.nodes, d.flow, skirt );
                    } );

                blackboard.set( slots::scene_color, color );
                blackboard.set( slots::scene_depth, depth );
                if( motion )
                {
                    blackboard.set( slots::motion_vectors, motion );
                }
            }

        private:
            // 水面のノードを層ごとに描く(frame の background・caustics・reflection は呼ぶ側が入れておく。fetch は層ごとの水際までの距離の覆い)
            static void draw_water_layers( rg_context& context, rhi::pipeline_handle pipeline, const shader::terrain_water_frame& frame,
                                           const terrain_layers& layers, const terrain_layer_draws& draws, const terrain_layer_buffers& read,
                                           const std::array<rg_buffer, max_layers>& fetch, rg_buffer nodes, const water_flow_buffers& flow, float skirt )
            {
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                for( u32 i = 0; i < draws.count; ++i )
                {
                    const terrain_layer_draw& draw = draws.draws[ i ];
                    shader::terrain_draw_constants bound = draw_constants( *layers.layers[ draw.id ].terrain, draw.first_node );
                    bound.heights = context.bindless( read.heights[ draw.id ] );
                    bound.nodes = context.bindless( nodes );
                    shader::terrain_water_frame bound_frame = frame;
                    set_layer( bound_frame.terrain, layers, draw.id, read, skirt, context );
                    if( draw.id == 0 && flow )   // 水の計算は本体の地形だけ(遠景は生成の水面)
                    {
                        bind_water( bound_frame.terrain, flow, context );
                    }
                    if( fetch[ draw.id ] )
                    {
                        bound_frame.fetch_cover = context.bindless( fetch[ draw.id ] );
                    }
                    if( read.flows[ draw.id ] )   // 遠景の層の流れの速さ(生成の川から)
                    {
                        bound_frame.layer_flow = context.bindless( read.flows[ draw.id ] );
                    }
                    commands.set_constants( bound );
                    commands.set_constant_buffer( bound_frame );
                    commands.draw( shader::terrain_patch_vertices, draw.node_count );
                }
            }

            // waves は水面の波の表、caustics は水底の光の網を作るときの定数(作らないなら空)
            static shader::terrain_water_frame make_water_frame( const terrain_view& source, const render_view& view, u32 debug, const wave_list& waves,
                                                                 const std::optional<shader::terrain_caustics_frame>& caustics )
            {
                shader::terrain_water_frame frame{};
                frame.terrain = make_frame( source, view, glm::mat4( 1.0f ), 0u );
                frame.environment = environment_light_of( view );
                frame.sun_direction = -glm::normalize( view.light.direction );
                frame.time = view.time;
                frame.sun_illuminance = view.light.illuminance;
                frame.background = shader::invalid_index;
                frame.absorption = source.water.absorption;
                frame.roughness = source.water.roughness;
                frame.scattering = source.water.scattering;
                frame.refraction = source.water.refraction;
                frame.foam_color = source.water.foam_color;
                frame.rapids = std::clamp( source.water.rapids, 0.0f, 1.0f );
                frame.debug = debug;
                frame.layer_flow = shader::invalid_index;
                frame.foam_power_start = std::max( source.water.foam_power_start, 0.0f );
                frame.foam_power_end = std::max( source.water.foam_power_end, frame.foam_power_start + 1e-3f );
                frame.foam_manning = std::max( source.water.foam_manning, 0.0f );
                frame.caustics = shader::invalid_index;
                frame.caustics_use = shader::invalid_index;
                frame.wave_count = waves.count;
                frame.fetch_cover = shader::invalid_index;   // パスの中で入れる
                frame.reflection = shader::invalid_index;
                frame.reflection_distance = shader::invalid_index;
                frame.fetch_full = std::max( source.water.fetch_full, 1.0f );
                frame.wave_longest = std::max( source.water.wave_length, 1e-3f );
                frame.ripple_power_start = std::max( source.water.ripple_power_start, 0.0f );
                frame.ripple_power_end = std::max( source.water.ripple_power_end, frame.ripple_power_start + 1e-3f );
                frame.ripple_shortest = std::max( source.water.ripple_shortest, 0.0f );
                frame.ripple_longest = std::max( source.water.ripple_longest, frame.ripple_shortest );
                std::ranges::copy( waves.waves, frame.waves );
                if( caustics )
                {
                    frame.caustics_size = caustics->size;
                    frame.caustics_texel = caustics->size / caustics->resolution;
                    frame.caustics_strength = source.water.caustics;
                }
                return frame;
            }

            struct pipeline_entry
            {
                rhi::format color;
                bool motion;
                rhi::unique_pipeline pipeline;
            };

            // scene_color の形式と、モーションベクトルを書くかごとに作る
            const pipeline_entry* pipeline_for( render_graph& graph, rhi::format color_format, bool motion )
            {
                for( const pipeline_entry& entry : m_pipelines )
                {
                    if( entry.color == color_format && entry.motion == motion )
                    {
                        return &entry;
                    }
                }
                rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                                  .cull = rhi::cull_mode::none,   // 水の中から見上げても見える
                                                  .depth_test = true,
                                                  .depth_write = true,
                                                  .debug_name = "ne.terrain_water" };
                desc.render_target_formats[ 0 ] = color_format;
                if( motion )
                {
                    desc.render_target_formats[ 1 ] = rhi::format::r16g16_float;
                }
                auto created = m_shaders.create_pipeline( m_device, desc );
                if( !created )
                {
                    graph.error( created.error().message );
                    return nullptr;
                }
                return &m_pipelines.emplace_back( pipeline_entry{ color_format, motion, std::move( created ).value() } );
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            rhi::unique_pipeline m_copy;
            wave_tables m_waves;                    // 水面の波と、水底の光の網の波
            caustics_passes m_caustics_passes;      // 水底の光の網
            std::deque<pipeline_entry> m_pipelines;   // 要素のアドレスを渡すので、増やしても動かない入れ物
            std::vector<lod_node> m_nodes;
            water_debug m_debug = water_debug::off;
            water_reflections m_reflection_passes;
            bool m_reflections = true;
        };

        result<std::unique_ptr<render::render_feature>> create_terrain_water( const render::feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.terrain_water.vs", "ne.terrain_water.ps" );
            if( !shaders )
            {
                return shaders.error();
            }
            auto copy = context.create_compute_pipeline( "ne.terrain_water_copy.cs" );
            if( !copy )
            {
                return copy.error();
            }
            auto caustics = caustics_passes::create( context );
            if( !caustics )
            {
                return caustics.error();
            }
            auto reflections = water_reflections::create( context );
            if( !reflections )
            {
                return reflections.error();
            }
            return std::make_unique<terrain_water_feature_impl>( context.device, std::move( shaders ).value(), std::move( copy ).value(),
                                                                 std::move( caustics ).value(), std::move( reflections ).value() );
        }
    }

    const render::feature_type terrain_water_feature{ "ne.terrain_water", &create_terrain_water, { render::render_phase::after_lighting } };
}
