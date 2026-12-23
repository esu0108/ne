// ne.gbuffer(opaque): 常駐描画シーンを GPU 駆動で描き、GBuffer を書く。
// 先に深度のプリパス(gbuffer.depth。render_feature::build_depth())で scene_depth を作って深度だけを書き、GBuffer は深度が等しいピクセルだけを
// 描く(重ね描きでシェーディングしない)。ほかの opaque の機能(地形・木など)のプリパスもこの深度に描き足すので、それらに隠れた物も描かない。
// ピクセルを捨てる(アルファで抜く、LOD の切り替えのディザ)のはプリパスだけで、GBuffer のパイプラインは捨てない。
// パラメータ: show_lod(基本色を LOD の色にする。デバッグ)
// ライトマップ: view.parameters の lightmap_view を読み終わっていれば、割り当てのある物の間接光のディフューズを scene_color に足す
// (ne/render/lightmaps.h。割り当ては gpu_scene の instance_lightmaps)
// 書くスロット: gbuffer_a / gbuffer_b / gbuffer_c / gbuffer_d、scene_color(自己発光とライトマップ。背景色でクリア)、scene_depth、
//               motion_vectors(前のフレームのワールド行列とカメラから。背景は 0)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/class_pipelines.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/lightmaps.h"
#include "ne/render/slots.h"

#include "interop/gbuffer.h"

#include <utility>


namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format gbuffer_a_format = rhi::format::r8g8b8a8_unorm_srgb;
        constexpr rhi::format gbuffer_b_format = rhi::format::r10g10b10a2_unorm;
        constexpr rhi::format gbuffer_c_format = rhi::format::r8g8b8a8_unorm;
        constexpr rhi::format gbuffer_d_format = rhi::format::r8g8b8a8_unorm;
        constexpr rhi::format scene_color_format = rhi::format::r16g16b16a16_float;
        constexpr rhi::format motion_format = rhi::format::r16g16_float;

        class gbuffer_feature final : public render_feature
        {
        public:
            gbuffer_feature( class_pipelines depth, class_pipelines gbuffer ) : m_depth( std::move( depth ) ), m_gbuffer( std::move( gbuffer ) )
            {
            }

            void parameters( parameter_list& list ) override { list.add( "show_lod", m_show_lod ); }

            // デプスプリパス(scene_depth を作って深度だけを書く)。ほかの opaque の機能のプリパスが、この深度に描き足す
            void build_depth( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const scene_source source = view.parameters.get<scene_source>();
                m_list = {};
                if( source.scene && source.indirect )
                {
                    // メインのカメラなので、選んだ LOD を残す(次のフレームと影のパスが読む)
                    m_list = source.indirect->add_cull_passes( graph, *source.scene, math::extract_frustum( view.camera.view_projection ), "gbuffer",
                                                             { .lod = lod_selection::from( view, 0, true ) } );
                }
                struct depth_data
                {
                    rg_texture depth;
                };
                const depth_data& depth = graph.add_pass<depth_data>(
                    "gbuffer.depth", queue_type::graphics,
                    [ & ]( rg_builder& builder, depth_data& d ) {
                        d.depth = builder.create_texture( "scene_depth", { .width = view.width, .height = view.height, .format = rhi::format::d32_float } );
                        builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                        if( m_list )
                        {
                            source.indirect->read( builder, m_list );
                        }
                    },
                    [ draws = m_depth.draws(), list = m_list, indirect = source.indirect ]( const depth_data&, rg_context& context ) {
                        if( list )
                        {
                            draws.draw( context, *indirect, list );
                        }
                    } );
                blackboard.set( slots::scene_depth, depth.depth );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const scene_source source = view.parameters.get<scene_source>();
                const indirect_draw_list list = std::exchange( m_list, {} );
                const rg_texture scene_depth = blackboard.find( slots::scene_depth );   // プリパスの深度(ほかの機能が描き足したもの)
                shader::gbuffer_frame frame = make_frame( m_show_lod );
                const lightmap_view* view_lightmap = view.parameters.find<lightmap_view>();
                const gpu_lightmap* lightmap = view_lightmap ? view_lightmap->lightmap.get() : nullptr;
                rg_buffer instance_lightmaps;
                if( lightmap && lightmap->page_count > 0 && source.scene && source.scene->tables().instance_lightmaps )
                {
                    frame.lightmap_pages = lightmap->pages_bindless;
                    frame.lightmap_page_count = lightmap->page_count;
                    instance_lightmaps = graph.import_buffer( "gpu_scene.instance_lightmaps", source.scene->tables().instance_lightmaps );
                }

                struct pass_data
                {
                    rg_texture a;
                    rg_texture b;
                    rg_texture c;
                    rg_texture d;
                    rg_texture color;
                    rg_texture motion;
                    rg_buffer lightmaps;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "gbuffer", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        const u32 w = view.width;
                        const u32 h = view.height;
                        d.a = builder.create_texture( "gbuffer_a", { .width = w, .height = h, .format = gbuffer_a_format } );
                        d.b = builder.create_texture( "gbuffer_b", { .width = w, .height = h, .format = gbuffer_b_format } );
                        d.c = builder.create_texture( "gbuffer_c", { .width = w, .height = h, .format = gbuffer_c_format } );
                        d.d = builder.create_texture( "gbuffer_d", { .width = w, .height = h, .format = gbuffer_d_format } );
                        d.color = builder.create_texture(
                            "scene_color", { .width = w, .height = h, .format = scene_color_format, .clear_color = view.background } );
                        d.motion = builder.create_texture( "motion_vectors", { .width = w, .height = h, .format = motion_format } );
                        // 何も描かれないピクセルは、ライティングが深度 0 で見分けるので GBuffer の値は問わない
                        builder.color_target( d.a, rhi::load_op::discard );
                        builder.color_target( d.b, rhi::load_op::discard );
                        builder.color_target( d.c, rhi::load_op::discard );
                        builder.color_target( d.d, rhi::load_op::discard );
                        builder.color_target( d.color, rhi::load_op::clear, view.background );
                        builder.color_target( d.motion, rhi::load_op::clear );   // 背景は 0
                        builder.depth_target( scene_depth, { .load = rhi::load_op::load, .read_only = true } );
                        if( list )
                        {
                            source.indirect->read( builder, list );
                        }
                        if( instance_lightmaps )
                        {
                            d.lightmaps = builder.read( instance_lightmaps );
                        }
                    },
                    [ draws = m_gbuffer.draws(), frame, list, indirect = source.indirect ]( const pass_data& d, rg_context& context ) {
                        if( list )
                        {
                            shader::gbuffer_frame bound = frame;
                            if( d.lightmaps )
                            {
                                bound.instance_lightmaps = context.bindless( d.lightmaps );
                            }
                            draws.draw( context, *indirect, list, bound );
                        }
                    } );

                blackboard.set( slots::gbuffer_a, data.a );
                blackboard.set( slots::gbuffer_b, data.b );
                blackboard.set( slots::gbuffer_c, data.c );
                blackboard.set( slots::gbuffer_d, data.d );
                blackboard.set( slots::scene_color, data.color );
                blackboard.set( slots::scene_depth, scene_depth );
                blackboard.set( slots::motion_vectors, data.motion );
            }

        private:
            static shader::gbuffer_frame make_frame( bool show_lod )
            {
                return { .show_lod = show_lod ? 1u : 0u,
                         .instance_lightmaps = shader::invalid_index,
                         .lightmap_pages = shader::invalid_index,
                         .lightmap_page_count = 0 };
            }

            class_pipelines m_depth;     // 深度のプリパス
            indirect_draw_list m_list;   // build_depth() で選んだ物(同じビューの build() が描く)
            class_pipelines m_gbuffer;
            bool m_show_lod = false;
        };
    }

    static feature_result create_gbuffer( const feature_context& context )
    {
        auto depth_only = context.load_graphics_shaders( "ne.gbuffer_depth.vs" );
        auto depth_mask = context.load_graphics_shaders( "ne.gbuffer_depth.vs", "ne.gbuffer_depth_mask.ps" );
        auto depth_fade = context.load_graphics_shaders( "ne.gbuffer_depth.vs", "ne.gbuffer_depth_fade.ps" );
        auto gbuffer_shaders = context.load_graphics_shaders( "ne.gbuffer.vs", "ne.gbuffer.ps" );
        for( const auto* loaded : { &depth_only, &depth_mask, &depth_fade, &gbuffer_shaders } )
        {
            if( !*loaded )
            {
                return loaded->error();
            }
        }

        // 深度のプリパス: 不透明の普通の組はピクセルシェーダー無し、抜く組は抜き、フェード中の組はディザ(と抜き)で捨てる。
        // 片面は裏面を捨て、両面は裏面も描く
        const class_pipeline_desc depth_descs[] = {
            { { .normal = class_bits::of( shader::material_class_opaque ), .fade = 0 }, &depth_only.value(), rhi::cull_mode::back, "ne.gbuffer_depth" },
            { { .normal = class_bits::of( shader::material_class_double_sided ), .fade = 0 }, &depth_only.value(), rhi::cull_mode::none, "ne.gbuffer_depth_double_sided" },
            { { .normal = class_bits::of( shader::material_class_alpha_mask ), .fade = 0 }, &depth_mask.value(), rhi::cull_mode::back, "ne.gbuffer_depth_mask" },
            { { .normal = class_bits::of( shader::material_class_alpha_mask_double_sided ), .fade = 0 }, &depth_mask.value(), rhi::cull_mode::none,
              "ne.gbuffer_depth_mask_double_sided" },
            { { .normal = 0, .fade = class_bits::single_sided }, &depth_fade.value(), rhi::cull_mode::back, "ne.gbuffer_depth_fade" },
            { { .normal = 0, .fade = class_bits::double_sided }, &depth_fade.value(), rhi::cull_mode::none, "ne.gbuffer_depth_fade_double_sided" },
        };
        auto depth = class_pipelines::create( context.device, { .depth_format = rhi::format::d32_float, .depth_test = true, .depth_write = true },
                                              depth_descs );
        if( !depth )
        {
            return depth.error();
        }

        // GBuffer: 普通の組もフェード中の組も同じ(深度が等しいピクセルだけ描く。捨てない)
        const class_pipeline_desc gbuffer_descs[] = {
            { { .normal = class_bits::single_sided, .fade = class_bits::single_sided }, &gbuffer_shaders.value(), rhi::cull_mode::back, "ne.gbuffer" },
            { { .normal = class_bits::double_sided, .fade = class_bits::double_sided }, &gbuffer_shaders.value(), rhi::cull_mode::none,
              "ne.gbuffer_double_sided" },
        };
        auto gbuffer = class_pipelines::create(
            context.device,
            { .render_target_formats = { gbuffer_a_format, gbuffer_b_format, gbuffer_c_format, gbuffer_d_format, scene_color_format, motion_format },
              .depth_format = rhi::format::d32_float,
              .depth_test = true,
              .depth_compare = rhi::compare_op::equal,   // プリパスと同じ位置(深度は書かない)
              .depth_write = false },
            gbuffer_descs );
        if( !gbuffer )
        {
            return gbuffer.error();
        }
        return std::make_unique<gbuffer_feature>( std::move( depth ).value(), std::move( gbuffer ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::gbuffer{ "ne.gbuffer", &features::create_gbuffer, { render_phase::opaque } };
}
