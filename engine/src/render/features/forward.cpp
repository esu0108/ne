// ne.forward(lighting。影などの after_opaque の後): 常駐描画シーンを GPU 駆動で 1 パスで描き、ピクセルシェーダーで光を求める
// (深度のプリパスも GBuffer も無い、いちばん簡単な描き方。forward.hlsl)。
// - 光: 平行光源 1 つ・環境光(IBL か半球の色)・自己発光。点光源・ライトプローブ・GTAO は使わない(GBuffer が要る機能も置けない)
// - 背景: view.background でクリアするだけ(環境の背景は ne.environment_background、空は ne.atmosphere。後の機能)
// - 光の値の準備は lighting_common.h、シェーダーの光の計算は ne/lighting.hlsli(どちらも ne.lighting と共有)
// 読むスロット: directional_shadow + shadow_cascades(任意。無ければ影なし)
// 書くスロット: scene_color(背景色でクリア)、scene_depth、motion_vectors(背景は 0)
// パラメータ: msaa(off / 2x / 4x / 8x。既定 off)。MSAA なら見本ごとのテクスチャに描き、forward.resolve のパスで見本の数 1 にする
//   (色は明るさで重みを付けた平均、深度は一番手前の見本、モーションはその見本。forward_resolve.hlsl)。後の機能は今までどおり読む。
//   対応していない数は、対応する一番近い少ない数にする(警告を出す)。変えたら parameters_changed() でパイプラインを作り直す

#include "ne/render/builtin_features.h"
#include "ne/core/log.h"
#include "render/features/builtin.h"
#include "render/features/class_pipelines.h"
#include "render/features/lighting_common.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/slots.h"

#include "interop/forward.h"

#include <optional>
#include <utility>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format scene_color_format = rhi::format::r16g16b16a16_float;
        constexpr rhi::format motion_format = rhi::format::r16g16_float;
        constexpr rhi::format depth_format = rhi::format::d32_float;

        shader::forward_frame make_frame( const render_view& view, u32 brdf_lut )
        {
            shader::forward_frame frame = {};
            frame.light_direction = glm::normalize( view.light.direction );
            frame.shadow_cascades = shader::invalid_index;   // 記録するときに入れる
            frame.light_illuminance = view.light.illuminance;
            frame.shadow_map = shader::invalid_index;
            frame.environment = make_environment_light( view, brdf_lut );
            return frame;
        }

        // MSAA の見本の数(パラメータ msaa)
        enum class msaa_mode : u32
        {
            off,
            x2,
            x4,
            x8,
        };
        constexpr std::string_view msaa_names[] = { "off", "2x", "4x", "8x" };
        constexpr u32 samples_of( msaa_mode mode ) noexcept { return 1u << static_cast<u32>( mode ); }

        // 見本の数ごとに作るパイプライン(シェーダーは作るときに読んだものを持つ)
        struct forward_shaders
        {
            graphics_shaders scene;
            graphics_shaders clip;
            graphics_shaders resolve;
        };

        struct forward_pipelines
        {
            class_pipelines scene;
            u32 samples = 0;
        };

        result<forward_pipelines> create_pipelines( rhi::device& device, const forward_shaders& shaders, u32 samples )
        {
            const rhi::graphics_pipeline_desc base{ .render_target_formats = { scene_color_format, motion_format },
                                                    .depth_format = depth_format,
                                                    .depth_test = true,
                                                    .depth_write = true,
                                                    .sample_count = samples };
            // 不透明の普通の組はピクセルを捨てない。アルファで抜く組とフェード中の組は捨てる。片面は裏面を捨て、両面は裏面も描く
            const class_pipeline_desc descs[] = {
                { { .normal = class_bits::of( shader::material_class_opaque ), .fade = 0 }, &shaders.scene, rhi::cull_mode::back, "ne.forward" },
                { { .normal = class_bits::of( shader::material_class_double_sided ), .fade = 0 }, &shaders.scene, rhi::cull_mode::none,
                  "ne.forward_double_sided" },
                { { .normal = class_bits::of( shader::material_class_alpha_mask ), .fade = class_bits::single_sided }, &shaders.clip, rhi::cull_mode::back,
                  "ne.forward_clip" },
                { { .normal = class_bits::of( shader::material_class_alpha_mask_double_sided ), .fade = class_bits::double_sided }, &shaders.clip,
                  rhi::cull_mode::none, "ne.forward_clip_double_sided" },
            };
            auto scene_pipelines = class_pipelines::create( device, base, descs );
            if( !scene_pipelines )
            {
                return scene_pipelines.error();
            }
            return forward_pipelines{ .scene = std::move( scene_pipelines ).value(), .samples = samples };
        }

        class forward_feature final : public render_feature
        {
        public:
            forward_feature( rhi::device& device, forward_shaders shaders, forward_pipelines pipelines, rhi::unique_pipeline resolve,
                             shared_texture brdf_lut )
                : m_device( device ), m_shaders( std::move( shaders ) ), m_pipelines( std::move( pipelines ) ), m_resolve( std::move( resolve ) ),
                  m_brdf_lut( std::move( brdf_lut ) )
            {
            }

            void parameters( parameter_list& list ) override { list.add( "msaa", m_msaa, msaa_names ); }
            void parameters_changed() override { update_pipelines(); }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const u32 samples = m_pipelines.samples;
                const scene_source source = view.parameters.get<scene_source>();
                indirect_draw_list list;
                if( source.scene && source.indirect )
                {
                    // メインのカメラなので、選んだ LOD の段を残す(次のフレームと影のパスが読む)
                    list = source.indirect->add_cull_passes( graph, *source.scene, math::extract_frustum( view.camera.view_projection ), "forward",
                                                           { .lod = lod_selection::from( view, 0, true ) } );
                }
                // 影は組がそろっているときだけ
                rg_texture shadow_map = blackboard.find( slots::directional_shadow );
                rg_buffer shadow_cascades = blackboard.find( slots::shadow_cascades );
                if( !shadow_map || !shadow_cascades )
                {
                    shadow_map = {};
                    shadow_cascades = {};
                }

                struct pass_data
                {
                    rg_texture color;
                    rg_texture motion;
                    rg_texture depth;
                    rg_texture shadow_map;
                    rg_buffer shadow_cascades;
                };
                // MSAA なら見本ごとのテクスチャに描き、後で見本の数 1 にする(名前もそちらに譲る)
                const bool msaa = samples > 1;
                const pass_data& data = graph.add_pass<pass_data>(
                    "forward", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        const u32 w = view.width;
                        const u32 h = view.height;
                        d.color = builder.create_texture( msaa ? "forward.color_ms" : "scene_color",
                                                          { .width = w, .height = h, .format = scene_color_format, .clear_color = view.background,
                                                            .sample_count = samples } );
                        d.motion = builder.create_texture( msaa ? "forward.motion_ms" : "motion_vectors",
                                                           { .width = w, .height = h, .format = motion_format, .sample_count = samples } );
                        d.depth = builder.create_texture( msaa ? "forward.depth_ms" : "scene_depth",
                                                          { .width = w, .height = h, .format = depth_format, .sample_count = samples } );
                        builder.color_target( d.color, rhi::load_op::clear, view.background );
                        builder.color_target( d.motion, rhi::load_op::clear );   // 背景は 0
                        builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                        if( shadow_map )
                        {
                            d.shadow_map = builder.read( shadow_map );
                            d.shadow_cascades = builder.read( shadow_cascades );
                        }
                        if( list )
                        {
                            source.indirect->read( builder, list );
                        }
                    },
                    [ draws = m_pipelines.scene.draws(), base = make_frame( view, m_brdf_lut.bindless ), list,
                      indirect = source.indirect ]( const pass_data& d, rg_context& context ) {
                        shader::forward_frame frame = base;
                        if( d.shadow_map )
                        {
                            frame.shadow_map = context.bindless( d.shadow_map );
                            frame.shadow_cascades = context.bindless( d.shadow_cascades );
                        }
                        if( list )
                        {
                            draws.draw( context, *indirect, list, frame );
                        }
                    } );

                if( !msaa )
                {
                    blackboard.set( slots::scene_color, data.color );
                    blackboard.set( slots::scene_depth, data.depth );
                    blackboard.set( slots::motion_vectors, data.motion );
                    return;
                }
                add_resolve( graph, blackboard, view, data.color, data.motion, data.depth, samples );
            }

        private:
            // パラメータの見本の数のパイプラインにする(対応していなければ、対応する一番近い少ない数。作れなければ前のまま)
            void update_pipelines()
            {
                u32 wanted = samples_of( m_msaa );
                while( wanted > 1 && !( m_device.supports_sample_count( scene_color_format, wanted ) &&
                                        m_device.supports_sample_count( motion_format, wanted ) &&
                                        m_device.supports_sample_count( depth_format, wanted ) ) )
                {
                    wanted /= 2;
                }
                if( wanted != samples_of( m_msaa ) && m_warned != m_msaa )
                {
                    log_warning( "ne.forward: MSAA {} は使えないので、見本の数 {} で描きます", msaa_names[ static_cast<u32>( m_msaa ) ], wanted );
                    m_warned = m_msaa;
                }
                if( wanted == m_pipelines.samples )
                {
                    return;
                }
                auto created = create_pipelines( m_device, m_shaders, wanted );
                if( !created )
                {
                    log_warning( "ne.forward: MSAA のパイプラインを作れません: {}", created.error().message );
                    return;
                }
                m_pipelines = std::move( created ).value();
            }

            // 見本ごとの色・モーション・深度を、見本の数 1 の scene_color・motion_vectors・scene_depth にする(forward_resolve.hlsl)
            void add_resolve( render_graph& graph, rg_blackboard& blackboard, const render_view& view, rg_texture color, rg_texture motion,
                              rg_texture depth, u32 samples )
            {
                struct resolve_data
                {
                    rg_texture color_ms, motion_ms, depth_ms;
                    rg_texture color, motion, depth;
                };
                const resolve_data& resolved = graph.add_pass<resolve_data>(
                    "forward.resolve", queue_type::graphics,
                    [ & ]( rg_builder& builder, resolve_data& d ) {
                        const u32 w = view.width;
                        const u32 h = view.height;
                        d.color_ms = builder.read( color );
                        d.motion_ms = builder.read( motion );
                        d.depth_ms = builder.read( depth );
                        d.color = builder.create_texture( "scene_color",
                                                          { .width = w, .height = h, .format = scene_color_format, .clear_color = view.background } );
                        d.motion = builder.create_texture( "motion_vectors", { .width = w, .height = h, .format = motion_format } );
                        d.depth = builder.create_texture( "scene_depth", { .width = w, .height = h, .format = depth_format } );
                        builder.color_target( d.color, rhi::load_op::discard );   // 全部のピクセルを書く
                        builder.color_target( d.motion, rhi::load_op::discard );
                        builder.depth_target( d.depth, { .load = rhi::load_op::discard } );
                    },
                    [ pipeline = m_resolve.get(), samples ]( const resolve_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( shader::forward_resolve_constants{ .color = context.bindless( d.color_ms ),
                                                                                   .motion = context.bindless( d.motion_ms ),
                                                                                   .depth = context.bindless( d.depth_ms ),
                                                                                   .samples = samples } );
                        commands.draw( 3 );
                    } );
                blackboard.set( slots::scene_color, resolved.color );
                blackboard.set( slots::scene_depth, resolved.depth );
                blackboard.set( slots::motion_vectors, resolved.motion );
            }

            rhi::device& m_device;
            forward_shaders m_shaders;
            forward_pipelines m_pipelines;
            rhi::unique_pipeline m_resolve;
            shared_texture m_brdf_lut;   // 機能どうしで共有する BRDF の表(feature_context::brdf_lut())
            msaa_mode m_msaa = msaa_mode::off;
            std::optional<msaa_mode> m_warned;   // 使えないと知らせた設定
        };
    }

    static feature_result create_forward( const feature_context& context )
    {
        forward_shaders shaders;
        const std::pair<graphics_shaders*, std::pair<std::string_view, std::string_view>> loads[] = {
            { &shaders.scene, { "ne.forward.vs", "ne.forward.ps" } },
            { &shaders.clip, { "ne.forward.vs", "ne.forward_clip.ps" } },
            { &shaders.resolve, { "ne.forward_resolve.vs", "ne.forward_resolve.ps" } },
        };
        for( const auto& [ out, names ] : loads )
        {
            auto loaded = context.load_graphics_shaders( names.first, names.second );
            if( !loaded )
            {
                return loaded.error();
            }
            *out = std::move( loaded ).value();
        }
        auto pipelines = create_pipelines( context.device, shaders, 1 );
        if( !pipelines )
        {
            return pipelines.error();
        }
        // MSAA の resolve: 深度は SV_Depth で書くので、テストは常に通す
        auto resolve = shaders.resolve.create_pipeline( context.device, { .render_target_formats = { scene_color_format, motion_format },
                                                                          .depth_format = depth_format,
                                                                          .cull = rhi::cull_mode::none,
                                                                          .depth_test = true,
                                                                          .depth_compare = rhi::compare_op::always,
                                                                          .depth_write = true,
                                                                          .debug_name = "ne.forward_resolve" } );
        if( !resolve )
        {
            return resolve.error();
        }
        auto brdf_lut = context.brdf_lut();
        if( !brdf_lut )
        {
            return brdf_lut.error();
        }
        return std::make_unique<forward_feature>( context.device, std::move( shaders ), std::move( pipelines ).value(), std::move( resolve ).value(),
                                                  std::move( brdf_lut ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::forward{ "ne.forward", &features::create_forward, { render_phase::lighting } };
}
