// ne.directional_shadows(after_opaque): 平行光源のカスケードシャドウマップ(CSM)を描く。
// 書くスロット: directional_shadow(D32F のテクスチャ配列)、shadow_cascades(カスケードの行列と分割)、
//               directional_shadow_views(CPU の値。後の機能が影を描き足すためのカスケードの行列とバイアス)
//
// 影を落とすインスタンス(shader::instance_flag_cast_shadows)だけを、全カスケードまとめて 1 回で GPU でカリングし(視点 = カスケード)、
// カスケードごとに描く。
// 計算は ne/render/shadow_cascades.h(境界球 + テクセルのスナップで、カメラが動いても影が揺れない)。

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/shadow_casters.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/shadow_cascades.h"
#include "ne/render/slots.h"

#include "interop/shadow.h"

#include <algorithm>
#include <array>
#include <format>

namespace ne::render::features
{
    namespace
    {
        class directional_shadows_feature final : public render_feature
        {
        public:
            directional_shadows_feature( rhi::device& device, shadow_casters casters )
                : m_device( device ), m_casters( std::move( casters ) )
            {
            }

            // パイプラインを作れるかを確認する(作成時のエラーを、最初のフレームまで遅らせない)
            result<void> initialize() { return update_pipeline(); }

            void parameters( parameter_list& list ) override
            {
                list.add( "cascades", m_settings.cascade_count, 1u, max_shadow_cascades );
                list.add( "resolution", m_settings.resolution, 256u, 8192u );
                list.add( "distance", m_settings.distance, 1.0f, 10000.0f );
                list.add( "split_lambda", m_settings.split_lambda, 0.0f, 1.0f );
                list.add( "blend_ratio", m_settings.blend_ratio, 0.0f, 0.5f );
                list.add( "normal_offset", m_settings.normal_offset, 0.0f, 8.0f );
                list.add( "depth_bias", m_settings.depth_bias, -10000, 0 );
                list.add( "slope_scaled_depth_bias", m_settings.slope_scaled_depth_bias, -16.0f, 0.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const scene_source source = view.parameters.get<scene_source>();
                if( !source.scene || !source.indirect )
                {
                    return;   // GPU 駆動描画が無ければ影なし(読む側は影なしで動く)
                }
                if( auto updated = update_pipeline(); !updated )
                {
                    graph.error( updated.error().message );
                    return;
                }
                const render_camera& camera = view.camera;
                const shadow_cascade_set set =
                    compute_shadow_cascades( camera.view, camera.unjittered_projection, view.light.direction, m_settings );   // ジッターで揺らさない
                const rg_buffer cascades = add_cascade_upload( graph, set );
                const std::vector<indirect_draw_list> lists = add_culling( graph, source, view, set );
                blackboard.set( slots::directional_shadow, add_cascade_draws( graph, source, set, lists ) );
                blackboard.set( slots::shadow_cascades, cascades );
                blackboard.set( slots::directional_shadow_views, directional_shadow_views{ .set = set,
                                                                                                 .resolution = m_settings.resolution,
                                                                                                 .depth_bias = m_settings.depth_bias,
                                                                                                 .slope_scaled_depth_bias = m_settings.slope_scaled_depth_bias } );
            }

        private:
            rg_buffer add_cascade_upload( render_graph& graph, const shadow_cascade_set& set ) const
            {
                struct upload_data
                {
                    rg_buffer cascades;
                };
                return graph
                    .add_pass<upload_data>(
                        "shadow.cascades", queue_type::graphics,
                        []( rg_builder& builder, upload_data& d ) {
                            d.cascades = builder.write( builder.create_buffer( "shadow_cascades", { sizeof( shader::shadow_cascades ) } ),
                                                        rg_access::copy_dest );
                        },
                        [ gpu = to_gpu( set, m_settings ) ]( const upload_data& d, rg_context& context ) {
                            context.commands().update_buffer( context.buffer( d.cascades ), 0, std::as_bytes( std::span( &gpu, 1 ) ) );
                        } )
                    .cascades;
            }

            // カスケードをまとめて 1 回でカリングする(視点 = カスケード)
            static std::vector<indirect_draw_list> add_culling( render_graph& graph, const scene_source& source, const render_view& view,
                                                                const shadow_cascade_set& set )
            {
                const lod_selection lod = lod_selection::from( view, view.parameters.get<lod_settings>().shadow_offset );   // メインのカメラで選んだ LOD(影は粗く)
                std::array<cull_view_desc, max_shadow_cascades> views;
                for( u32 i = 0; i < set.count; ++i )
                {
                    views[ i ] = { math::extract_frustum( set.cascades[ i ].view_projection ),
                                   { .required_flags = shader::instance_flag_cast_shadows, .ignore_near_plane = true, .lod = lod } };
                }
                return source.indirect->add_cull_passes( graph, *source.scene, std::span( views.data(), set.count ), "shadow" );
            }

            // カスケードごとに、テクスチャ配列の 1 枚へ描く
            rg_texture add_cascade_draws( render_graph& graph, const scene_source& source, const shadow_cascade_set& set,
                                          const std::vector<indirect_draw_list>& lists ) const
            {
                // テクスチャ配列は 2 枚以上(1 枚だと Texture2DArray として読めないため)
                const rg_texture_desc map_desc = {
                    .width = m_settings.resolution,
                    .height = m_settings.resolution,
                    .format = rhi::format::d32_float,
                    .array_size = std::max( set.count, 2u ),
                };
                struct pass_data
                {
                    rg_texture map;
                };
                rg_texture map;
                for( u32 i = 0; i < set.count; ++i )
                {
                    const indirect_draw_list& list = lists[ i ];
                    const pass_data& data = graph.add_pass<pass_data>(
                        std::format( "shadow{}", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& d ) {
                            d.map = map ? map : builder.create_texture( "directional_shadow", map_desc );
                            builder.depth_target( d.map, { .load = rhi::load_op::clear, .array_slice = i } );
                            source.indirect->read( builder, list );
                        },
                        [ casters = m_casters.draws(), frame = shader::shadow_frame{ set.cascades[ i ].view_projection }, list,
                          indirect = source.indirect ]( const pass_data&, rg_context& context ) {
                            if( list )
                            {
                                casters.draw( context, *indirect, list, frame );
                            }
                        } );
                    map = data.map;
                }
                return map;
            }

            // 深度バイアスはパイプラインに入るので、パラメータが変わったら作り直す
            struct pipeline_key
            {
                i32 depth_bias = 0;
                float slope_scaled_depth_bias = 0.0f;
                friend bool operator==( const pipeline_key&, const pipeline_key& ) = default;
            };

            result<void> update_pipeline()
            {
                const pipeline_key key{ m_settings.depth_bias, m_settings.slope_scaled_depth_bias };
                if( m_casters.created() && key == m_pipeline_key )
                {
                    return {};
                }
                auto created = m_casters.create( m_device, { .depth_format = rhi::format::d32_float,
                                                             .depth_test = true,
                                                             .depth_write = true,
                                                             .depth_clip = false,   // 光源の手前の遮蔽物も深度 1 に押し込んで描く(パンケーキ)
                                                             .depth_bias = key.depth_bias,
                                                             .slope_scaled_depth_bias = key.slope_scaled_depth_bias,
                                                             .debug_name = "ne.directional_shadows" } );
                if( !created )
                {
                    return created.error();
                }
                m_pipeline_key = key;
                return {};
            }

            rhi::device& m_device;
            shadow_casters m_casters;
            shadow_settings m_settings;
            pipeline_key m_pipeline_key;
        };
    }

    static feature_result create_directional_shadows( const feature_context& context )
    {
        auto casters = shadow_casters::load( context );
        if( !casters )
        {
            return casters.error();
        }
        auto feature = std::make_unique<directional_shadows_feature>( context.device, std::move( casters ).value() );
        if( auto initialized = feature->initialize(); !initialized )
        {
            return initialized.error();
        }
        return feature;
    }
}

namespace ne::render
{
    const feature_type builtin::directional_shadows{ "ne.directional_shadows", &features::create_directional_shadows, { render_phase::after_opaque } };
}
