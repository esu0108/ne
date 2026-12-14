// ne.reflections(after_opaque): 滑らかな面のスペキュラ反射を、画面内(深度のピラミッドで Hi-Z のマーチ)と DXR 1.1 のインラインのレイで求める。
// 粗さ max_roughness までの面にピクセルあたり 1 本(resolution = half なら 2x2 の区画に
// 1 本をフレームごとに回す)を飛ばし、時間方向(履歴)→ 空間方向(à-trous)でノイズを除き、元の大きさに戻す。トレースは受け持つ面を
// ガイドに書き、後の段はそれを読む(GBuffer を読み直さない)。段の間のテクスチャの仕様は interop/reflections.h。ne.lighting がスペキュラの
// 環境光の代わりに混ぜる(粗い面ほど環境マップに戻す。max_roughness + fade で環境マップだけ)。
// method: raytrace = DXR だけ(既定)/ hybrid = 画面内を探し、見つからなければ DXR(前のフレームに DXR で求めた所は探さない。
// 画面の外を映す所が多いと raytrace より遅い)/
// screen = 画面内だけ。シェーダーは method ごとに分ける(reflections_trace.hlsli)。DXR 1.1 に対応していないか、
// scene_tlas が無ければ screen になる(画面内も探せなければ何も書かず、ne.lighting は環境マップのまま)。
// 読むスロット: scene_depth、gbuffer_b(法線・粗さ)、gbuffer_c(シェーディングモデル)、scene_tlas と常駐描画シーン(DXR)、
//             gbuffer_a・gbuffer_d・scene_color(画面内で当たった面。scene_color は GBuffer の段が書いた自己発光とライトマップ)、
//             directional_shadow + shadow_cascades(任意。画面内で当たった面の太陽の影)、
//             motion_vectors(任意。粗い面の履歴を戻す)、light_probes + light_probe_index(任意。hit_lighting = probes のとき、
//             当たった面のディフューズの光)
// 書くスロット: specular_reflection、reflection_trace・reflection_temporal・reflection_source(デバッグ用)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "render/features/bake_lighting.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/scene_raytracing.h"
#include "ne/render/slots.h"

#include "interop/depth_pyramid.h"
#include "interop/reflections.h"
#include "ne/interop/screen_trace.h"

#include <algorithm>
#include <format>

namespace ne::render::features
{
    namespace
    {
        enum class reflection_resolution : u8
        {
            half,   // 縦横半分(2x2 の区画に 1 本)
            full,
        };
        constexpr std::string_view reflection_resolution_names[] = { "half", "full" };

        // 当たった面のディフューズの光
        enum class hit_lighting : u8
        {
            probes,        // ライトプローブ(無ければ環境光)
            environment,   // 環境光だけ
        };
        constexpr std::string_view hit_lighting_names[] = { "probes", "environment" };

        // どこでレイを探すか
        enum class reflection_method : u8
        {
            hybrid,     // 画面内を探し、見つからなければ DXR(画面内で当たる所が多いシーン向け)
            raytrace,   // DXR だけ(既定)
            screen,     // 画面内だけ
        };
        constexpr std::string_view reflection_method_names[] = { "hybrid", "raytrace", "screen" };

        struct reflections_settings
        {
            reflection_method method = reflection_method::raytrace;
            float max_roughness = 0.5f;
            float fade = 0.1f;
            reflection_resolution resolution = reflection_resolution::half;
            float max_distance = 200.0f;
            bool shadow_rays = true;
            hit_lighting lighting = hit_lighting::probes;
            bool temporal = true;
            u32 history_limit = 16;
            u32 spatial_passes = 2;
            u32 screen_steps = 48;
            float thickness = 0.1f;
        };

        struct reflections_pipelines
        {
            rhi::unique_pipeline trace;    // hybrid: 画面内 + DXR 1.1(対応していなければ空)
            rhi::unique_pipeline rays;     // raytrace: DXR 1.1 だけ(対応していなければ空)
            rhi::unique_pipeline screen;   // 画面内だけ
            rhi::unique_pipeline pyramid;
            rhi::unique_pipeline temporal;
            rhi::unique_pipeline spatial;
            rhi::unique_pipeline upsample;
        };

        // GBuffer と深度(トレースと拡大が読む)
        struct surface_inputs
        {
            rg_texture gbuffer_b;
            rg_texture gbuffer_c;
            rg_texture depth;

            surface_inputs read( rg_builder& builder ) const
            {
                return { .gbuffer_b = builder.read( gbuffer_b ), .gbuffer_c = builder.read( gbuffer_c ), .depth = builder.read( depth ) };
            }
        };

        // 画面内で当たった面の色付けに読むもの(影は任意)
        struct screen_inputs
        {
            rg_texture pyramid;
            rg_texture gbuffer_a;
            rg_texture gbuffer_d;
            rg_texture color;
            rg_texture shadow_map;
            rg_buffer shadow_cascades;

            screen_inputs read( rg_builder& builder ) const
            {
                screen_inputs bound{ .pyramid = builder.read( pyramid ),
                                     .gbuffer_a = builder.read( gbuffer_a ),
                                     .gbuffer_d = builder.read( gbuffer_d ),
                                     .color = builder.read( color ) };
                if( shadow_map && shadow_cascades )
                {
                    bound.shadow_map = builder.read( shadow_map );
                    bound.shadow_cascades = builder.read( shadow_cascades );
                }
                return bound;
            }
        };

        // トレースが書くもの: 放射輝度と当たった距離、後の段が読む面(ガイド)、どこで求めたか
        struct traced_textures
        {
            rg_texture radiance;
            rg_texture guide;
            rg_texture source;
        };

        // このフレームのトレースの仕方(method と、使えるものから決める)
        enum class trace_kind : u8
        {
            rays,     // DXR だけ(ne.reflections_rays.cs)
            hybrid,   // 画面内を探し、見つからなければ DXR(ne.reflections_trace.cs)
            screen,   // 画面内だけ(ne.reflections_screen.cs)
        };

        constexpr bool traces_rays( trace_kind kind ) noexcept
        {
            return kind != trace_kind::screen;
        }

        constexpr bool searches_screen( trace_kind kind ) noexcept
        {
            return kind != trace_kind::rays;
        }

        // トレースのパスが読むもの
        struct trace_inputs
        {
            trace_kind kind = trace_kind::rays;
            shader::bake_lighting lighting = {};
            surface_inputs surface;
            screen_inputs screen;                     // searches_screen() のとき(ほかは空)
            const gpu_scene* gpu = nullptr;           // traces_rays() のとき
            rg_acceleration_structure tlas;           // traces_rays() のとき
            bool reuse_history = false;               // 前のフレームの値を読んでよい(履歴を消していない・止めた画でない)
        };

        // 段が共有する大きさとフレームの定数
        struct reflections_layout
        {
            rg_texture_desc trace_desc;   // トレースとノイズ除去の大きさ(ガイドも同じ)
            rg_texture_desc full_desc;    // specular_reflection の大きさ
            shader::reflections_frame frame = {};
            u32 pyramid_levels = 0;       // 深度のピラミッドの段の数(ne/interop/screen_trace.h)
        };

        class reflections_feature final : public render_feature
        {
        public:
            explicit reflections_feature( reflections_pipelines pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "method", m_settings.method, reflection_method_names );
                list.add( "max_roughness", m_settings.max_roughness, 0.0f, 1.0f );
                list.add( "fade", m_settings.fade, 0.0f, 0.5f );
                list.add( "resolution", m_settings.resolution, reflection_resolution_names );
                list.add( "max_distance", m_settings.max_distance, 1.0f, 10000.0f );
                list.add( "shadow_rays", m_settings.shadow_rays );
                list.add( "hit_lighting", m_settings.lighting, hit_lighting_names );
                list.add( "temporal", m_settings.temporal );
                list.add( "history_limit", m_settings.history_limit, 1u, 64u );
                list.add( "spatial_passes", m_settings.spatial_passes, 0u, 4u );
                list.add( "screen_steps", m_settings.screen_steps, 8u, 256u );
                list.add( "thickness", m_settings.thickness, 0.001f, 4.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const surface_inputs surface{ .gbuffer_b = blackboard.get( slots::gbuffer_b ),
                                              .gbuffer_c = blackboard.get( slots::gbuffer_c ),
                                              .depth = blackboard.get( slots::scene_depth ) };
                if( !surface.gbuffer_b || !surface.gbuffer_c || !surface.depth )
                {
                    return;
                }
                const reflections_layout layout = make_layout( view, graph.desc( surface.depth ) );
                const bool still = view.parameters.find<still_view>() != nullptr;   // 止めた画: 時間方向を使わない
                trace_inputs inputs{ .lighting = make_bake_lighting( view ),
                                     .surface = surface,
                                     .gpu = view.parameters.get<scene_source>().scene,
                                     .tlas = blackboard.find( slots::scene_tlas ),
                                     .reuse_history = !view.history_reset && !still };
                // 画面内の色付けに読むものは、画面内を探すかもしれないときだけ探す
                const std::optional<trace_kind> kind = choose_trace( inputs.gpu && inputs.tlas, [ & ] {
                    inputs.screen = { .gbuffer_a = blackboard.get( slots::gbuffer_a ),
                                      .gbuffer_d = blackboard.get( slots::gbuffer_d ),
                                      .color = blackboard.get( slots::scene_color ),
                                      .shadow_map = blackboard.find( slots::directional_shadow ),
                                      .shadow_cascades = blackboard.find( slots::shadow_cascades ) };
                    return inputs.screen.gbuffer_a && inputs.screen.gbuffer_d && inputs.screen.color && layout.pyramid_levels > 0;
                } );
                if( !kind )
                {
                    return;   // DXR も画面内も使えない
                }
                inputs.kind = *kind;
                if( searches_screen( inputs.kind ) )
                {
                    inputs.screen.pyramid = add_depth_pyramid( graph, layout, surface.depth );
                }

                const traced_textures traced = add_trace( graph, blackboard, layout, inputs );
                blackboard.set( slots::reflection_trace, traced.radiance );
                blackboard.set( slots::reflection_source, traced.source );
                rg_texture radiance = traced.radiance;
                bool history_lengths = false;   // radiance の a が履歴の長さか(時間方向を通ったか)
                if( m_settings.temporal && !still )
                {
                    radiance = add_temporal( graph, layout, traced, blackboard.find( slots::motion_vectors ), view.history_reset );
                    history_lengths = radiance != traced.radiance;
                    if( history_lengths )
                    {
                        blackboard.set( slots::reflection_temporal, radiance );
                    }
                }
                for( u32 i = 0; i < m_settings.spatial_passes; ++i )
                {
                    radiance = add_spatial( graph, layout, radiance, traced.guide, i );
                }
                blackboard.set( slots::specular_reflection, add_upsample( graph, layout, surface, radiance, traced.guide, history_lengths ) );
            }

        private:
            // method と、使えるもの(DXR の加速構造と常駐描画シーン・画面内の色付けに読む GBuffer)から決める。DXR が使えなければ画面内、
            // hybrid で画面内が使えなければ DXR だけ。screen_ready() は画面内を探すかもしれないときだけ呼ぶ
            template <typename ScreenReady>
            std::optional<trace_kind> choose_trace( bool scene_ready, ScreenReady&& screen_ready ) const
            {
                const bool rays_ready = scene_ready && m_pipelines.rays;
                if( rays_ready && m_settings.method == reflection_method::raytrace )
                {
                    return trace_kind::rays;
                }
                const bool screen_usable = screen_ready();
                if( rays_ready && m_settings.method == reflection_method::hybrid )
                {
                    return screen_usable && m_pipelines.trace ? trace_kind::hybrid : trace_kind::rays;
                }
                return screen_usable ? std::optional( trace_kind::screen ) : std::nullopt;
            }

            rhi::pipeline_handle trace_pipeline( trace_kind kind ) const
            {
                switch( kind )
                {
                case trace_kind::rays:
                    return m_pipelines.rays.get();
                case trace_kind::hybrid:
                    return m_pipelines.trace.get();
                case trace_kind::screen:
                    break;
                }
                return m_pipelines.screen.get();
            }

            reflections_layout make_layout( const render_view& view, const rg_texture_desc& depth ) const
            {
                const u32 scale = m_settings.resolution == reflection_resolution::half ? 2u : 1u;
                const u32 width = std::max( ( depth.width + scale - 1 ) / scale, 1u );
                const u32 height = std::max( ( depth.height + scale - 1 ) / scale, 1u );
                reflections_layout layout;
                layout.full_desc = { .width = depth.width, .height = depth.height, .format = rhi::format::r16g16b16a16_float };
                layout.trace_desc = { .width = width, .height = height, .format = rhi::format::r16g16b16a16_float };
                layout.frame = { .sub_pixel = shader::reflections_sub_pixel( static_cast<u32>( view.frame_index ), scale ),
                                 .scale = scale,
                                 .seed = static_cast<u32>( view.frame_index ),
                                 .max_roughness = m_settings.max_roughness,
                                 .fade = m_settings.fade,
                                 .max_distance = m_settings.max_distance,
                                 .shadow_rays = m_settings.shadow_rays ? 1u : 0u,
                                 .history_limit = static_cast<float>( m_settings.history_limit ),
                                 .full_width = depth.width,
                                 .full_height = depth.height,
                                 .padding = 0 };
                layout.pyramid_levels = shader::screen_trace::pyramid_levels( depth.width, depth.height );
                return layout;
            }

            // 深度のピラミッド(level 1〜。1 回のディスパッチで 4 段ずつ、2 回目は 1 回目の一番粗い段を読む)
            rg_texture add_depth_pyramid( render_graph& graph, const reflections_layout& layout, rg_texture depth ) const
            {
                struct pyramid_data
                {
                    rg_texture depth;
                    rg_texture pyramid;
                };
                const u32 width = layout.frame.full_width;
                const u32 height = layout.frame.full_height;
                const rg_texture_desc desc{ .width = shader::screen_trace::level_size( width, 1 ),
                                            .height = shader::screen_trace::level_size( height, 1 ),
                                            .format = rhi::format::r32_float,
                                            .mip_levels = layout.pyramid_levels };
                return graph
                    .add_pass<pyramid_data>(
                        "reflections.depth_pyramid", queue_type::graphics,
                        [ & ]( rg_builder& builder, pyramid_data& d ) {
                            d.depth = builder.read( depth );
                            d.pyramid = builder.write( builder.create_texture( "reflections.depth_pyramid", desc ) );
                        },
                        [ pipeline = m_pipelines.pyramid.get(), width, height, levels = layout.pyramid_levels ]( const pyramid_data& d,
                                                                                                              rg_context& context ) {
                            constexpr u32 per_pass = shader::depth_pyramid_levels_per_pass;
                            for( u32 first = 0; first < levels; first += per_pass )
                            {
                                // 書く段は u0〜u3(mip first〜)、2 回目からは前の一番粗い段を u4 で読む
                                std::array<rhi::unordered_access_view, per_pass + 1> uavs = {};
                                const u32 count = std::min( levels - first, per_pass );
                                for( u32 i = 0; i < count; ++i )
                                {
                                    uavs[ i ] = context.uav( d.pyramid, first + i );
                                }
                                if( first > 0 )
                                {
                                    uavs[ per_pass ] = context.uav( d.pyramid, first - 1 );
                                    const std::array barrier = { rhi::resource_barrier::uav( rhi::resource_ref( context.texture( d.pyramid ) ) ) };
                                    context.commands().barriers( barrier );
                                }
                                // 読む段は level first(0 なら scene_depth)
                                const shader::depth_pyramid_constants constants{
                                    .source = first == 0 ? context.bindless( d.depth ) : shader::invalid_index,
                                    .source_width = shader::screen_trace::level_size( width, first ),
                                    .source_height = shader::screen_trace::level_size( height, first ),
                                    .levels = count };
                                dispatch_pixels( bind_compute( context, pipeline, constants, uavs ),
                                                 shader::screen_trace::level_size( width, first + 1 ),
                                                 shader::screen_trace::level_size( height, first + 1 ), shader::depth_pyramid_group_size );
                            }
                        } )
                    .pyramid;
            }

            // トレース。reflection_source は 2 つの役を持つ: デバッグ表示(ne.debug.reflections の source)と、hybrid の次のフレームの
            // 判断(DXR で求めた所は画面内を探さない)。hybrid のときだけ履歴のテクスチャに書く
            traced_textures add_trace( render_graph& graph, rg_blackboard& blackboard, const reflections_layout& layout,
                                       const trace_inputs& inputs ) const
            {
                rg_buffer probes;
                rg_buffer probe_index;
                if( m_settings.lighting == hit_lighting::probes )
                {
                    probes = blackboard.find( slots::light_probes );
                    probe_index = blackboard.find( slots::light_probe_index );
                    if( !probes || !probe_index )
                    {
                        probes = {};
                        probe_index = {};
                    }
                }
                struct trace_data
                {
                    rg_raytracing_scene scene;   // DXR のときだけ
                    surface_inputs surface;
                    screen_inputs screen;        // 画面内を探すときだけ
                    rg_buffer probes;
                    rg_buffer probe_index;
                    rg_texture previous_source;   // hybrid: 前のフレームのどこで求めたか
                    traced_textures out;
                };
                rg_texture_desc source_desc = layout.trace_desc;
                source_desc.format = rhi::format::r8_unorm;
                const rg_texture_history source_history =
                    inputs.kind == trace_kind::hybrid ? graph.history_texture( "source", source_desc ) : rg_texture_history{};
                const bool read_previous = source_history.current && source_history.valid && inputs.reuse_history;
                const shader::reflections_trace_frame frame{
                    .frame = layout.frame,
                    .lighting = inputs.lighting,
                    .screen = { .pyramid = shader::invalid_index,
                                .pyramid_levels = layout.pyramid_levels,
                                .gbuffer_a = shader::invalid_index,
                                .gbuffer_d = shader::invalid_index,
                                .color = shader::invalid_index,
                                .shadow_cascades = shader::invalid_index,
                                .shadow_map = shader::invalid_index,
                                .steps = m_settings.screen_steps,
                                .thickness = m_settings.thickness,
                                .previous_source = shader::invalid_index,
                                .padding1 = 0,
                                .padding2 = 0 } };
                const rhi::pipeline_handle pipeline = trace_pipeline( inputs.kind );
                const bool rays = traces_rays( inputs.kind );
                return graph
                    .add_pass<trace_data>(
                        "reflections.trace", queue_type::graphics,
                        [ & ]( rg_builder& builder, trace_data& d ) {
                            if( rays )
                            {
                                d.scene = rg_raytracing_scene::read( builder, graph, *inputs.gpu, inputs.tlas );
                            }
                            d.surface = inputs.surface.read( builder );
                            if( searches_screen( inputs.kind ) )
                            {
                                d.screen = inputs.screen.read( builder );
                            }
                            if( probes )
                            {
                                d.probes = builder.read( probes );
                                d.probe_index = builder.read( probe_index );
                            }
                            if( read_previous )
                            {
                                d.previous_source = builder.read( source_history.previous );
                            }
                            const rg_texture source_target =
                                source_history.current ? source_history.current : builder.create_texture( "reflections.source", source_desc );
                            d.out = { .radiance = builder.write( builder.create_texture( "reflections.traced", layout.trace_desc ) ),
                                      .guide = builder.write( builder.create_texture( "reflections.guide", layout.trace_desc ) ),
                                      .source = builder.write( source_target ) };
                        },
                        [ pipeline, frame, size = layout.trace_desc, rays ]( const trace_data& d, rg_context& context ) {
                            shader::reflections_trace_frame bound = frame;
                            if( d.probes )
                            {
                                bound.lighting.light_probes = context.bindless( d.probes );
                                bound.lighting.light_probe_index = context.bindless( d.probe_index );
                            }
                            if( d.screen.pyramid )
                            {
                                bound.screen.pyramid = context.bindless( d.screen.pyramid );
                                bound.screen.gbuffer_a = context.bindless( d.screen.gbuffer_a );
                                bound.screen.gbuffer_d = context.bindless( d.screen.gbuffer_d );
                                bound.screen.color = context.bindless( d.screen.color );
                                if( d.screen.shadow_map )
                                {
                                    bound.screen.shadow_map = context.bindless( d.screen.shadow_map );
                                    bound.screen.shadow_cascades = context.bindless( d.screen.shadow_cascades );
                                }
                            }
                            if( d.previous_source )
                            {
                                bound.screen.previous_source = context.bindless( d.previous_source );
                            }
                            const shader::reflections_trace_constants constants{
                                .scene = rays ? d.scene.bind( context ) : shader::raytracing_scene{},
                                .gbuffer_b = context.bindless( d.surface.gbuffer_b ),
                                .gbuffer_c = context.bindless( d.surface.gbuffer_c ),
                                .depth = context.bindless( d.surface.depth ),
                                .width = size.width,
                                .height = size.height };
                            rhi::command_context& commands = bind_compute(
                                context, pipeline, constants, { context.uav( d.out.radiance ), context.uav( d.out.guide ), context.uav( d.out.source ) } );
                            commands.set_constant_buffer( bound );
                            dispatch_pixels( commands, size.width, size.height, shader::reflections_group_size );
                        } )
                    .out;
            }

            rg_texture add_temporal( render_graph& graph, const reflections_layout& layout, const traced_textures& traced, rg_texture motion,
                                     bool history_reset ) const
            {
                const rg_texture_history history = graph.history_texture( "history", layout.trace_desc );
                if( !history.current )
                {
                    return traced.radiance;   // 作れなかった(グラフのエラーに入っている)
                }
                const bool use_history = history.valid && !history_reset;
                struct temporal_data
                {
                    rg_texture input;
                    rg_texture guide;
                    rg_texture history;
                    rg_texture motion;
                    rg_texture out;
                };
                return graph
                    .add_pass<temporal_data>(
                        "reflections.temporal", queue_type::graphics,
                        [ & ]( rg_builder& builder, temporal_data& d ) {
                            d.input = builder.read( traced.radiance );
                            d.guide = builder.read( traced.guide );
                            d.history = use_history ? builder.read( history.previous ) : rg_texture{};
                            d.motion = motion ? builder.read( motion ) : rg_texture{};
                            d.out = builder.write( history.current );
                        },
                        [ pipeline = m_pipelines.temporal.get(), frame = layout.frame, size = layout.trace_desc ]( const temporal_data& d,
                                                                                                                 rg_context& context ) {
                            const shader::reflections_temporal_constants constants{
                                .input = context.bindless( d.input ),
                                .guide = context.bindless( d.guide ),
                                .history = d.history ? context.bindless( d.history ) : shader::invalid_index,
                                .motion = d.motion ? context.bindless( d.motion ) : shader::invalid_index,
                                .width = size.width,
                                .height = size.height };
                            rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.out ) } );
                            commands.set_constant_buffer( frame );
                            dispatch_pixels( commands, size.width, size.height, shader::reflections_group_size );
                        } )
                    .out;
            }

            rg_texture add_spatial( render_graph& graph, const reflections_layout& layout, rg_texture input, rg_texture guide, u32 index ) const
            {
                struct spatial_data
                {
                    rg_texture input;
                    rg_texture guide;
                    rg_texture out;
                };
                return graph
                    .add_pass<spatial_data>(
                        std::format( "reflections.spatial{}", index ), queue_type::graphics,
                        [ & ]( rg_builder& builder, spatial_data& d ) {
                            d.input = builder.read( input );
                            d.guide = builder.read( guide );
                            d.out = builder.write( builder.create_texture( "reflections.filtered", layout.trace_desc ) );
                        },
                        [ pipeline = m_pipelines.spatial.get(), frame = layout.frame, size = layout.trace_desc,
                          step = 1u << index ]( const spatial_data& d, rg_context& context ) {
                            const shader::reflections_spatial_constants constants{ .input = context.bindless( d.input ),
                                                                                   .guide = context.bindless( d.guide ),
                                                                                   .width = size.width,
                                                                                   .height = size.height,
                                                                                   .step = step };
                            rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.out ) } );
                            commands.set_constant_buffer( frame );
                            dispatch_pixels( commands, size.width, size.height, shader::reflections_group_size );
                        } )
                    .out;
            }

            rg_texture add_upsample( render_graph& graph, const reflections_layout& layout, const surface_inputs& surface, rg_texture input,
                                     rg_texture guide, bool history_lengths ) const
            {
                struct upsample_data
                {
                    surface_inputs surface;
                    rg_texture input;
                    rg_texture guide;
                    rg_texture out;
                };
                return graph
                    .add_pass<upsample_data>(
                        "reflections.upsample", queue_type::graphics,
                        [ & ]( rg_builder& builder, upsample_data& d ) {
                            d.surface = surface.read( builder );
                            d.input = builder.read( input );
                            d.guide = builder.read( guide );
                            d.out = builder.write( builder.create_texture( "specular_reflection", layout.full_desc ) );
                        },
                        [ pipeline = m_pipelines.upsample.get(), frame = layout.frame, size = layout.trace_desc, full = layout.full_desc,
                          history_lengths ]( const upsample_data& d, rg_context& context ) {
                            const shader::reflections_upsample_constants constants{ .input = context.bindless( d.input ),
                                                                                    .guide = context.bindless( d.guide ),
                                                                                    .gbuffer_b = context.bindless( d.surface.gbuffer_b ),
                                                                                    .gbuffer_c = context.bindless( d.surface.gbuffer_c ),
                                                                                    .depth = context.bindless( d.surface.depth ),
                                                                                    .width = size.width,
                                                                                    .height = size.height,
                                                                                    .history_lengths = history_lengths ? 1u : 0u };
                            rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.out ) } );
                            commands.set_constant_buffer( frame );
                            dispatch_pixels( commands, full.width, full.height, shader::reflections_group_size );
                        } )
                    .out;
            }

            reflections_pipelines m_pipelines;   // trace は DXR 1.1 に対応していなければ空
            reflections_settings m_settings;
        };
    }

    static feature_result create_reflections( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.reflections_screen.cs", "ne.depth_pyramid.cs", "ne.reflections_temporal.cs",
                                                   "ne.reflections_spatial.cs", "ne.reflections_upsample.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ screen, pyramid, temporal, spatial, upsample ] = *pipelines;
        reflections_pipelines created{ .screen = std::move( screen ),
                                       .pyramid = std::move( pyramid ),
                                       .temporal = std::move( temporal ),
                                       .spatial = std::move( spatial ),
                                       .upsample = std::move( upsample ) };
        if( context.device.caps().inline_raytracing() )   // シェーダーモデル 6.5 のシェーダーは対応する GPU でだけ作る
        {
            auto traced = create_compute_pipelines( context, "ne.reflections_trace.cs", "ne.reflections_rays.cs" );
            if( !traced )
            {
                return traced.error();
            }
            auto& [ trace, rays ] = *traced;
            created.trace = std::move( trace );
            created.rays = std::move( rays );
        }
        return std::make_unique<reflections_feature>( std::move( created ) );
    }
}

namespace ne::render
{
    const feature_type builtin::reflections{ "ne.reflections", &features::create_reflections, { render_phase::after_opaque } };
}
