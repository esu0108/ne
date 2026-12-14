// ne.gtao(after_opaque): Ground Truth Ambient Occlusion(XeGTAO を参考にした compute の3段)。
// 読むスロット: scene_depth、gbuffer_b(法線)
// 書くスロット: ambient_occlusion(R8、1 が遮蔽なし)
//
// 途中のリソース(ビュー空間の距離の mip、ノイズ除去前の AO、エッジ)はこのフィーチャーの中だけの一時リソース。

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "interop/gtao.h"

#include <algorithm>
#include <bit>

namespace ne::render::features
{
    namespace
    {
        enum class gtao_quality : u8
        {
            low,      // 1 スライス × 2 ステップ
            medium,   // 2 × 2
            high,     // 3 × 3
            ultra,    // 9 × 3
        };
        constexpr std::string_view gtao_quality_names[] = { "low", "medium", "high", "ultra" };

        struct gtao_settings
        {
            gtao_quality quality = gtao_quality::high;
            bool half_resolution = false;   // AO を半分の解像度で求める(ライティングは双線形で読む)
            u32 denoise_passes = 2;          // 0 でノイズ除去なし
            float radius = 0.5f;             // ワールドの長さ(メートル)
            float falloff_range = 0.615f;
            float radius_multiplier = 1.457f;
            float final_value_power = 2.2f;
            float thin_occluder_compensation = 0.0f;
        };

        // XeGTAO の既定値のまま使う内部の値
        constexpr float depth_mip_sampling_offset = 3.30f;
        constexpr float sample_distribution_power = 2.0f;
        constexpr float denoise_blur_beta = 1.2f;

        // 3 つの段が共有する大きさとフレームの定数
        struct gtao_layout
        {
            u32 width = 0;    // 深度の大きさ
            u32 height = 0;
            u32 base_mip = 0;  // AO を求める深度の mip(半分の解像度なら 1)
            u32 mips = 1;      // 深度の mip の数
            rg_texture_desc ao_desc;
            shader::gtao_frame frame = {};

            // AO の大きさのルート定数(使わない番号は invalid_index)
            shader::gtao_constants constants( u32 depth, u32 gbuffer_b, u32 ao_in, u32 edges, bool final_pass ) const noexcept
            {
                return { .depth = depth,
                         .gbuffer_b = gbuffer_b,
                         .ao_in = ao_in,
                         .edges = edges,
                         .width = ao_desc.width,
                         .height = ao_desc.height,
                         .base_mip = base_mip,
                         .final_pass = final_pass ? 1u : 0u };
            }
        };

        struct prefilter_data
        {
            rg_texture depth;
            rg_texture mips;
        };

        struct main_data
        {
            rg_texture mips;
            rg_texture normals;
            rg_texture ao;
            rg_texture edges;
        };

        struct denoise_data
        {
            rg_texture ao_in;
            rg_texture edges;
            rg_texture ao_out;
        };

        struct gtao_pipelines
        {
            rhi::unique_pipeline prefilter;
            rhi::unique_pipeline main;
            rhi::unique_pipeline denoise;
        };

        class gtao_feature final : public render_feature
        {
        public:
            explicit gtao_feature( gtao_pipelines pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "quality", m_settings.quality, gtao_quality_names );
                list.add( "half_resolution", m_settings.half_resolution );
                list.add( "denoise_passes", m_settings.denoise_passes, 0u, 4u );
                list.add( "radius", m_settings.radius, 0.01f, 10.0f );
                list.add( "falloff_range", m_settings.falloff_range, 0.0f, 1.0f );
                list.add( "radius_multiplier", m_settings.radius_multiplier, 0.3f, 3.0f );
                list.add( "final_value_power", m_settings.final_value_power, 0.5f, 5.0f );
                list.add( "thin_occluder_compensation", m_settings.thin_occluder_compensation, 0.0f, 0.7f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture depth = blackboard.get( slots::scene_depth );
                const rg_texture normals = blackboard.get( slots::gbuffer_b );
                if( !depth || !normals )
                {
                    return;
                }
                const rg_texture_desc& depth_desc = graph.desc( depth );
                gtao_layout layout;
                layout.width = depth_desc.width;
                layout.height = depth_desc.height;
                layout.base_mip = m_settings.half_resolution ? 1 : 0;
                layout.ao_desc = { .width = std::max( layout.width >> layout.base_mip, 1u ),
                                   .height = std::max( layout.height >> layout.base_mip, 1u ),
                                   .format = rhi::format::r8_unorm };
                layout.mips = std::min( shader::gtao_depth_mip_count, static_cast<u32>( std::bit_width( std::max( layout.width, layout.height ) ) ) );
                layout.frame = make_frame( view.camera, layout.ao_desc.width, layout.ao_desc.height );
                // TAA などが時間方向に積み上げるなら、ノイズをフレームごとに変えて、空間方向のノイズ除去の残りも均す
                layout.frame.noise_index = view.temporal_accumulation ? static_cast<u32>( view.frame_index % 64 ) : 0;

                // 1. 深度の前処理 → 2. AO の計算 → 3. ノイズ除去(読み書きを分けて繰り返す)
                const rg_texture mips = add_prefilter( graph, layout, depth );
                const main_data& main = add_main( graph, layout, mips, normals );
                rg_texture ao = main.ao;
                for( u32 i = 0; i < m_settings.denoise_passes; ++i )
                {
                    ao = add_denoise( graph, layout, ao, main.edges, i, i + 1 == m_settings.denoise_passes );
                }
                blackboard.set( slots::ambient_occlusion, ao );
            }

        private:
            rg_texture add_prefilter( render_graph& graph, const gtao_layout& layout, rg_texture depth ) const
            {
                return graph
                    .add_pass<prefilter_data>(
                        "gtao.prefilter", queue_type::async_compute,
                        [ & ]( rg_builder& builder, prefilter_data& d ) {
                            d.depth = builder.read( depth );
                            d.mips = builder.write( builder.create_texture(
                                "gtao.depth_mips", { .width = layout.width, .height = layout.height, .format = rhi::format::r32_float, .mip_levels = layout.mips } ) );
                        },
                        [ pipeline = m_pipelines.prefilter.get(), layout ]( const prefilter_data& d, rg_context& context ) {
                            std::array<rhi::unordered_access_view, shader::gtao_depth_mip_count> uavs = {};
                            for( u32 i = 0; i < layout.mips; ++i )
                            {
                                uavs[ i ] = context.uav( d.mips, i );
                            }
                            // 深度の大きさのまま(AO の大きさではない)
                            shader::gtao_constants constants = layout.constants( context.bindless( d.depth ), shader::invalid_index,
                                                                                 shader::invalid_index, shader::invalid_index, false );
                            constants.width = layout.width;
                            constants.height = layout.height;
                            constants.base_mip = 0;
                            rhi::command_context& commands = bind_compute( context, pipeline, constants, std::span( uavs.data(), layout.mips ) );
                            commands.set_constant_buffer( layout.frame );
                            dispatch_pixels( commands, layout.width, layout.height, shader::gtao_prefilter_tile );
                        } )
                    .mips;
            }

            const main_data& add_main( render_graph& graph, const gtao_layout& layout, rg_texture mips, rg_texture normals ) const
            {
                return graph.add_pass<main_data>(
                    "gtao.main", queue_type::async_compute,
                    [ & ]( rg_builder& builder, main_data& d ) {
                        d.mips = builder.read( mips );
                        d.normals = builder.read( normals );
                        d.ao = builder.write( builder.create_texture( "gtao.ao", layout.ao_desc ) );
                        d.edges = builder.write( builder.create_texture( "gtao.edges", layout.ao_desc ) );
                    },
                    [ pipeline = m_pipelines.main.get(), layout ]( const main_data& d, rg_context& context ) {
                        const shader::gtao_constants constants = layout.constants( context.bindless( d.mips ), context.bindless( d.normals ),
                                                                                   shader::invalid_index, shader::invalid_index, false );
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.ao ), context.uav( d.edges ) } );
                        commands.set_constant_buffer( layout.frame );
                        dispatch_pixels( commands, layout.ao_desc.width, layout.ao_desc.height, shader::gtao_group_size );
                    } );
            }

            rg_texture add_denoise( render_graph& graph, const gtao_layout& layout, rg_texture ao, rg_texture edges, u32 index, bool final_pass ) const
            {
                return graph
                    .add_pass<denoise_data>(
                        graph.numbered_name( "gtao.denoise", index ), queue_type::async_compute,
                        [ & ]( rg_builder& builder, denoise_data& d ) {
                            d.ao_in = builder.read( ao );
                            d.edges = builder.read( edges );
                            d.ao_out = builder.write( builder.create_texture( final_pass ? "ambient_occlusion" : "gtao.ao_denoised", layout.ao_desc ) );
                        },
                        [ pipeline = m_pipelines.denoise.get(), layout, final_pass ]( const denoise_data& d, rg_context& context ) {
                            shader::gtao_constants constants = layout.constants( shader::invalid_index, shader::invalid_index, context.bindless( d.ao_in ),
                                                                                 context.bindless( d.edges ), final_pass );
                            constants.base_mip = 0;
                            rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.ao_out ) } );
                            commands.set_constant_buffer( layout.frame );
                            dispatch_pixels( commands, layout.ao_desc.width, layout.ao_desc.height, shader::gtao_group_size );
                        } )
                    .ao_out;
            }

            shader::gtao_frame make_frame( const render_camera& camera, u32 ao_width, u32 ao_height ) const
            {
                // perspective_reversed_z: m[0][0] = f / aspect、m[1][1] = f、m[3][2] = near
                const float tan_x = 1.0f / camera.projection[ 0 ][ 0 ];
                const float tan_y = 1.0f / camera.projection[ 1 ][ 1 ];
                shader::gtao_frame frame = {};
                frame.ndc_to_view_mul = glm::vec2( 2.0f * tan_x, -2.0f * tan_y );
                frame.ndc_to_view_add = glm::vec2( -tan_x, tan_y );
                frame.viewport_pixel_size = glm::vec2( 1.0f / static_cast<float>( ao_width ), 1.0f / static_cast<float>( ao_height ) );
                frame.ndc_to_view_mul_x_pixel_size = frame.ndc_to_view_mul * frame.viewport_pixel_size;
                frame.effect_radius = m_settings.radius;
                frame.effect_falloff_range = m_settings.falloff_range;
                frame.radius_multiplier = m_settings.radius_multiplier;
                frame.final_value_power = m_settings.final_value_power;
                frame.depth_mip_sampling_offset = depth_mip_sampling_offset;
                frame.sample_distribution_power = sample_distribution_power;
                frame.thin_occluder_compensation = m_settings.thin_occluder_compensation;
                frame.denoise_blur_beta = denoise_blur_beta;
                switch( m_settings.quality )
                {
                case gtao_quality::low:
                    frame.slice_count = 1;
                    frame.steps_per_slice = 2;
                    break;
                case gtao_quality::medium:
                    frame.slice_count = 2;
                    frame.steps_per_slice = 2;
                    break;
                case gtao_quality::high:
                    frame.slice_count = 3;
                    frame.steps_per_slice = 3;
                    break;
                case gtao_quality::ultra:
                    frame.slice_count = 9;
                    frame.steps_per_slice = 3;
                    break;
                }
                return frame;
            }

            gtao_pipelines m_pipelines;
            gtao_settings m_settings;
        };
    }

    static feature_result create_gtao( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.gtao_prefilter.cs", "ne.gtao_main.cs", "ne.gtao_denoise.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ prefilter, main, denoise ] = *pipelines;
        return std::make_unique<gtao_feature>( gtao_pipelines{ std::move( prefilter ), std::move( main ), std::move( denoise ) } );
    }
}

namespace ne::render
{
    const feature_type builtin::gtao{ "ne.gtao", &features::create_gtao, { render_phase::after_opaque } };
}
