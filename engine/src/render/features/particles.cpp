// ne.particles(transparent): GPU パーティクル(render::particle_system)を更新し、scene_color に重ねる。
// ビューの parameters の render::particle_frame(app::particle_module が入れる)が無ければ何もしない。
// 更新は 1 フレームに 1 回(最初に描くビュー)、描画はビューごと: エミッターごとに 1 コマンドの間接描画を、加算・アルファの順に、
// 透明から始めたレイヤー(RGBA16F)へ描き、レイヤーを scene_color の上に重ねた新しいテクスチャを scene_color にする。scene_color へ直接は
// 描かない(TAA の後の scene_color は履歴のテクスチャで、描くと次のフレームの履歴にパーティクルが残る。描く先の usage も無い)。
// アルファのパーティクルは、ビューごとに 1 つの列へまとめてカメラからの距離で奥から並べ(particles.sort。バイトニックソート、
// particles_sort.hlsl)、1 コマンドで描く(多すぎて並べられなければエミッターごとのコマンドのまま)。
// 描くパーティクルが無ければ何も足さない。
// 光を受けるエミッターがあれば、描画に particle_light(b1。太陽・影・ライトプローブ・環境光)を置く。
// 読むスロット: scene_color、scene_depth(任意。隠れる所とソフトパーティクル。大きさが違えば使わない。衝突は大きさによらず使う)、
//               光を受けるエミッターがあるとき directional_shadow + shadow_cascades・light_probes + light_probe_index(任意。無ければその光なし)
// 書くスロット: scene_color(パーティクルを重ねたもの)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"
#include "render/features/lighting_common.h"

#include "ne/render/particles.h"
#include "ne/render/slots.h"

#include "interop/particles.h"

#include <optional>

namespace ne::render::features
{
    namespace
    {
        struct particle_draw_pipelines
        {
            rhi::pipeline_handle additive;
            rhi::pipeline_handle alpha;
        };

        // 並べ替えのパイプライン(参照)
        struct particle_sort_pipelines
        {
            rhi::pipeline_handle init;
            rhi::pipeline_handle keys;
            rhi::pipeline_handle local;
            rhi::pipeline_handle merge;
            rhi::pipeline_handle local_merge;
        };

        // 更新のパスのパイプライン(持つ。particles_simulate.hlsl)
        struct simulate_pipelines
        {
            rhi::unique_pipeline begin;
            rhi::unique_pipeline simulate;
            rhi::unique_pipeline emit;
            rhi::unique_pipeline args;

            particle_pipelines handles() const noexcept
            {
                return { .begin = begin.get(), .simulate = simulate.get(), .emit = emit.get(), .args = args.get() };
            }
        };

        // 並べ替えのパイプライン(持つ。particles_sort.hlsl)
        struct sort_pipelines
        {
            rhi::unique_pipeline init;
            rhi::unique_pipeline keys;
            rhi::unique_pipeline local;
            rhi::unique_pipeline merge;
            rhi::unique_pipeline local_merge;

            particle_sort_pipelines handles() const noexcept
            {
                return { .init = init.get(), .keys = keys.get(), .local = local.get(), .merge = merge.get(), .local_merge = local_merge.get() };
            }
        };

        // 並べたアルファのパーティクル(無ければ空)
        struct sorted_particles
        {
            rg_buffer entries;   // particle_sort_entry × 列の長さ
            rg_buffer command;   // particle_draw_command 1 つ

            explicit operator bool() const noexcept { return static_cast<bool>( command ); }
        };

        // 光を受けるパーティクルが読むもの(どれも任意)
        struct particle_light_inputs
        {
            rg_texture shadow_map;
            rg_buffer shadow_cascades;
            rg_buffer probes;
            rg_buffer probe_index;
        };

        // 光を受けるパーティクルの光: 読むスロットと定数(スロットの番号は記録するときに入れる)
        struct particle_lighting
        {
            particle_light_inputs inputs;
            shader::particle_light constants;
        };

        // 光の向き・照度・環境光と、あれば影(directional_shadow + shadow_cascades)とプローブ(light_probes + light_probe_index)
        particle_lighting gather_lighting( rg_blackboard& blackboard, const render_view& view )
        {
            particle_lighting lighting;
            lighting.inputs.shadow_map = blackboard.find( slots::directional_shadow );
            lighting.inputs.shadow_cascades = blackboard.find( slots::shadow_cascades );
            if( !lighting.inputs.shadow_map || !lighting.inputs.shadow_cascades )
            {
                lighting.inputs.shadow_map = {};
                lighting.inputs.shadow_cascades = {};
            }
            lighting.inputs.probes = blackboard.find( slots::light_probes );
            lighting.inputs.probe_index = blackboard.find( slots::light_probe_index );
            if( !lighting.inputs.probes || !lighting.inputs.probe_index )
            {
                lighting.inputs.probes = {};
                lighting.inputs.probe_index = {};
            }
            shader::particle_light& light = lighting.constants;
            light = {};
            light.light_direction = glm::normalize( view.light.direction );
            light.shadow_cascades = shader::invalid_index;
            light.light_illuminance = view.light.illuminance;
            light.shadow_map = shader::invalid_index;
            light.light_probes = shader::invalid_index;
            light.light_probe_index = shader::invalid_index;
            light.environment = make_environment_light( view );
            return lighting;
        }

        // 描画のパスが読むもの
        struct draw_inputs
        {
            rg_particles drawn;
            rg_texture_desc color_desc;                   // レイヤーの大きさ(scene_color)
            rg_texture depth;                             // 隠れる所・ソフトパーティクル(無ければ比べない)
            particle_draw_pipelines pipelines;
            std::optional<particle_lighting> lighting;    // 光を受けるエミッターがあるとき
            sorted_particles sorted;                      // アルファを並べたとき
        };

        class particles_feature final : public render_feature
        {
        public:
            particles_feature( rhi::device& device, const graphics_shaders& shaders, simulate_pipelines simulate, sort_pipelines sort,
                               rhi::unique_pipeline compose, rhi::unique_handle<rhi::command_signature_handle> signature )
                : m_additive( device, shaders,
                              { .topology = rhi::primitive_topology::triangle_strip,
                                .cull = rhi::cull_mode::none,
                                .blend = rhi::blend_mode::additive,
                                .debug_name = "ne.particles.additive" } ),
                  m_alpha( device, shaders,
                           { .topology = rhi::primitive_topology::triangle_strip,
                             .cull = rhi::cull_mode::none,
                             .blend = rhi::blend_mode::premultiplied_alpha,
                             .debug_name = "ne.particles.alpha" } ),
                  m_simulate( std::move( simulate ) ),
                  m_sort( std::move( sort ) ),
                  m_compose( std::move( compose ) ),
                  m_signature( std::move( signature ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const particle_frame* frame = view.parameters.find<particle_frame>();
                if( frame == nullptr || frame->system == nullptr )
                {
                    return;
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                rg_texture depth = blackboard.find( slots::scene_depth );
                const rg_particles drawn = frame->system->add_passes( graph, *frame, m_simulate.handles(), depth );
                if( !drawn )
                {
                    return;
                }
                draw_inputs inputs{ .drawn = drawn,
                                    .color_desc = graph.desc( color ),
                                    .depth = depth,
                                    .pipelines = { .additive = drawn.additive > 0 ? m_additive.get( graph, layer_format ) : rhi::pipeline_handle{},
                                                   .alpha = drawn.alpha > 0 ? m_alpha.get( graph, layer_format ) : rhi::pipeline_handle{} },
                                    .lighting = drawn.lit ? std::optional( gather_lighting( blackboard, view ) ) : std::nullopt,
                                    .sorted = {} };
                if( depth && ( graph.desc( depth ).width != inputs.color_desc.width || graph.desc( depth ).height != inputs.color_desc.height ) )
                {
                    inputs.depth = {};   // ピクセルが合わなければ比べない
                }
                if( drawn.alpha > 0 && drawn.sort_length > 0 )
                {
                    inputs.sorted = add_sort_pass( graph, drawn, m_sort.handles() );
                }
                const rg_texture layer = add_draw_pass( graph, inputs, m_signature.get() );
                blackboard.set( slots::scene_color, add_compose_pass( graph, color, layer, m_compose.get() ) );
            }

        private:
            static constexpr rhi::format layer_format = rhi::format::r16g16b16a16_float;

            // アルファのパーティクルをカメラからの距離で奥から並べる(1 つのパスでステージごとに dispatch し、間に UAV のバリアを置く)
            static sorted_particles add_sort_pass( render_graph& graph, const rg_particles& drawn, const particle_sort_pipelines& pipelines )
            {
                struct sort_data
                {
                    rg_buffer emitters;
                    rg_buffer counters;
                    rg_buffer particles;
                    rg_buffer alive;
                    sorted_particles out;
                };
                const sort_data& data = graph.add_pass<sort_data>(
                    "particles.sort", queue_type::graphics,
                    [ & ]( rg_builder& builder, sort_data& d ) {
                        d.emitters = builder.read( drawn.emitters );
                        d.counters = builder.read( drawn.counters );
                        d.particles = builder.read( drawn.particles );
                        d.alive = builder.read( drawn.alive );
                        d.out.entries = builder.write(
                            builder.create_buffer( "particles.sorted", { .size = u64( drawn.sort_length ) * sizeof( shader::particle_sort_entry ) } ) );
                        d.out.command = builder.write( builder.create_buffer( "particles.sorted_command", { .size = sizeof( shader::particle_draw_command ) } ) );
                    },
                    [ pipelines, length = drawn.sort_length, used = drawn.sort_used, first_row = drawn.additive,
                      rows = drawn.additive + drawn.alpha ]( const sort_data& d, rg_context& context ) {
                        shader::particle_sort_constants constants{ .emitters = context.bindless( d.emitters ),
                                                                   .first_row = first_row,
                                                                   .row_count = rows,
                                                                   .length = length,
                                                                   .used = used,
                                                                   .k = 0,
                                                                   .j = 0,
                                                                   .counters = context.bindless( d.counters ),
                                                                   .particles = context.bindless( d.particles ),
                                                                   .alive = context.bindless( d.alive ),
                                                                   .padding0 = 0,
                                                                   .padding1 = 0 };
                        const std::array<rhi::unordered_access_view, 2> uavs = { context.uav( d.out.entries ), context.uav( d.out.command ) };
                        rhi::command_context& recorder = context.commands();
                        const rhi::buffer_handle entries = context.buffer( d.out.entries );
                        const auto run = [ & ]( rhi::pipeline_handle pipeline, u32 groups ) {
                            recorder.set_pipeline( pipeline );
                            recorder.set_constants( constants );
                            recorder.set_unordered_access( uavs );
                            recorder.dispatch( groups );
                            recorder.uav_barrier( entries );
                        };
                        const u32 blocks = length / shader::particle_sort_block;
                        run( pipelines.init, rhi::group_count( length, shader::particle_group_size ) );
                        run( pipelines.keys, rhi::group_count( used, shader::particle_group_size ) );
                        run( pipelines.local, blocks );
                        for( u32 k = shader::particle_sort_block * 2; k <= length; k *= 2 )
                        {
                            constants.k = k;
                            for( u32 j = k / 2; j >= shader::particle_sort_block; j /= 2 )
                            {
                                constants.j = j;
                                run( pipelines.merge, rhi::group_count( length / 2, shader::particle_sort_group_size ) );
                            }
                            run( pipelines.local_merge, blocks );
                        }
                    } );
                return data.out;
            }

            // パーティクルを、透明から始めたレイヤー(scene_color の大きさ)に描く。光があれば光を受けるパーティクルの定数(b1)を置き、
            // 並べた列があればアルファはそのコマンド 1 つで描く
            static rg_texture add_draw_pass( render_graph& graph, const draw_inputs& in, rhi::command_signature_handle signature )
            {
                struct draw_data
                {
                    rg_buffer emitters;
                    rg_buffer particles;
                    rg_buffer alive;
                    rg_buffer commands;
                    rg_texture depth;
                    rg_texture layer;
                    particle_light_inputs lights;
                    sorted_particles sorted;
                };
                return graph.add_pass<draw_data>(
                    "particles.draw", queue_type::graphics,
                    [ & ]( rg_builder& builder, draw_data& d ) {
                        d.emitters = builder.read( in.drawn.emitters );
                        d.particles = builder.read( in.drawn.particles );
                        d.alive = builder.read( in.drawn.alive );
                        d.commands = builder.read( in.drawn.commands, rg_access::indirect_argument );
                        if( in.depth )
                        {
                            d.depth = builder.read( in.depth );
                        }
                        if( in.sorted )
                        {
                            d.sorted.entries = builder.read( in.sorted.entries );
                            d.sorted.command = builder.read( in.sorted.command, rg_access::indirect_argument );
                        }
                        if( in.lighting && in.lighting->inputs.shadow_map )
                        {
                            d.lights.shadow_map = builder.read( in.lighting->inputs.shadow_map );
                            d.lights.shadow_cascades = builder.read( in.lighting->inputs.shadow_cascades );
                        }
                        if( in.lighting && in.lighting->inputs.probes )
                        {
                            d.lights.probes = builder.read( in.lighting->inputs.probes );
                            d.lights.probe_index = builder.read( in.lighting->inputs.probe_index );
                        }
                        d.layer = builder.create_texture( "particles.layer",
                                                          { .width = in.color_desc.width, .height = in.color_desc.height, .format = layer_format } );
                        builder.color_target( d.layer, rhi::load_op::clear );
                    },
                    [ pipelines = in.pipelines, signature, additive = in.drawn.additive, alpha = in.drawn.alpha,
                      light = in.lighting ? std::optional( in.lighting->constants ) : std::nullopt ]( const draw_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        const shader::particle_draw_constants constants{ .emitter = 0,
                                                                         .emitters = context.bindless( d.emitters ),
                                                                         .particles = context.bindless( d.particles ),
                                                                         .alive = context.bindless( d.alive ),
                                                                         .depth = d.depth ? context.bindless( d.depth ) : shader::invalid_index,
                                                                         .sorted = d.sorted ? context.bindless( d.sorted.entries ) : shader::invalid_index,
                                                                         .padding0 = 0,
                                                                         .padding1 = 0 };
                        std::optional<shader::particle_light> bound = light;
                        if( bound )
                        {
                            const auto optional_index = [ & ]( auto handle ) { return handle ? context.bindless( handle ) : shader::invalid_index; };
                            bound->shadow_map = optional_index( d.lights.shadow_map );
                            bound->shadow_cascades = optional_index( d.lights.shadow_cascades );
                            bound->light_probes = optional_index( d.lights.probes );
                            bound->light_probe_index = optional_index( d.lights.probe_index );
                        }
                        bool light_bound = false;   // ルート引数は set_pipeline() をまたいで残るので、光の定数は 1 回だけコピーして置く
                        const auto draw_range = [ & ]( rhi::pipeline_handle pipeline, rg_buffer arguments, u32 first, u32 count ) {
                            if( count == 0 || !pipeline )
                            {
                                return;
                            }
                            commands.set_pipeline( pipeline );
                            commands.set_constants( constants );
                            if( bound && !light_bound )
                            {
                                commands.set_constant_buffer( *bound );
                                light_bound = true;
                            }
                            commands.execute_indirect( signature, count, context.buffer( arguments ),
                                                       u64( first ) * sizeof( shader::particle_draw_command ) );
                        };
                        draw_range( pipelines.additive, d.commands, 0, additive );
                        if( d.sorted )
                        {
                            draw_range( pipelines.alpha, d.sorted.command, 0, alpha > 0 ? 1u : 0u );   // 並べた列の 1 コマンド
                        }
                        else
                        {
                            draw_range( pipelines.alpha, d.commands, additive, alpha );
                        }
                    } )
                    .layer;
            }

            // scene_color の上にレイヤーを重ねた新しいテクスチャ
            static rg_texture add_compose_pass( render_graph& graph, rg_texture color, rg_texture layer, rhi::pipeline_handle pipeline )
            {
                struct compose_data
                {
                    rg_texture color;
                    rg_texture layer;
                    rg_texture out;
                };
                const rg_texture_desc color_desc = graph.desc( color );
                return graph
                    .add_pass<compose_data>(
                        "particles.compose", queue_type::graphics,
                        [ & ]( rg_builder& builder, compose_data& d ) {
                            d.color = builder.read( color );
                            d.layer = builder.read( layer );
                            d.out = builder.write( builder.create_texture( "particles.color", color_desc ) );
                        },
                        [ pipeline, width = color_desc.width, height = color_desc.height ]( const compose_data& d, rg_context& context ) {
                            const shader::particle_compose_constants constants{
                                .scene = context.bindless( d.color ), .layer = context.bindless( d.layer ), .width = width, .height = height };
                            dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.out ) } ), width, height, 8 );
                        } )
                    .out;
            }

            format_pipelines m_additive;
            format_pipelines m_alpha;
            simulate_pipelines m_simulate;
            sort_pipelines m_sort;
            rhi::unique_pipeline m_compose;
            rhi::unique_handle<rhi::command_signature_handle> m_signature;
        };
    }

    static feature_result create_particles( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.particles.vs", "ne.particles.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        // 名前を付けるのはここだけ(並びは create_compute_pipelines() に渡した順)
        auto stages = create_compute_pipelines( context, "ne.particles_begin.cs", "ne.particles_simulate.cs", "ne.particles_emit.cs",
                                                "ne.particles_args.cs" );
        if( !stages )
        {
            return stages.error();
        }
        auto [ begin_cs, simulate_cs, emit_cs, args_cs ] = std::move( stages ).value();
        auto sorting = create_compute_pipelines( context, "ne.particles_sort_init.cs", "ne.particles_sort_keys.cs", "ne.particles_sort_local.cs",
                                                 "ne.particles_sort_merge.cs", "ne.particles_sort_local_merge.cs" );
        if( !sorting )
        {
            return sorting.error();
        }
        auto [ init_cs, keys_cs, local_cs, merge_cs, local_merge_cs ] = std::move( sorting ).value();
        auto compose = create_compute_pipelines( context, "ne.particles_compose.cs" );
        if( !compose )
        {
            return compose.error();
        }
        // 1 コマンド = b0 の 0 番(表の番号)+ draw(interop の particle_draw_command)
        const rhi::indirect_argument arguments[] = {
            { rhi::indirect_argument_type::constants, 0, 1 },
            { rhi::indirect_argument_type::draw },
        };
        auto signature = rhi::adopt( context.device, context.device.create_command_signature( { .arguments = arguments,
                                                                                                .stride = sizeof( shader::particle_draw_command ),
                                                                                                .debug_name = "ne.particles.signature" } ) );
        if( !signature )
        {
            return signature.error();
        }
        return std::make_unique<particles_feature>(
            context.device, shaders.value(),
            simulate_pipelines{ .begin = std::move( begin_cs ), .simulate = std::move( simulate_cs ), .emit = std::move( emit_cs ), .args = std::move( args_cs ) },
            sort_pipelines{ .init = std::move( init_cs ),
                            .keys = std::move( keys_cs ),
                            .local = std::move( local_cs ),
                            .merge = std::move( merge_cs ),
                            .local_merge = std::move( local_merge_cs ) },
            std::move( compose.value()[ 0 ] ), std::move( signature ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::particles{ "ne.particles", &features::create_particles, { render_phase::transparent } };
}
