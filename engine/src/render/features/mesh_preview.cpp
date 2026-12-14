// ne.mesh_preview(lighting): メッシュのタブの 3D の確認(ne/render/mesh_preview.h、mesh_preview.hlsl)。
// 常駐描画シーンは描かない。view.parameters の mesh_preview が無いか、メッシュがまだ読めていなければ背景だけ。
// - サブメッシュごとに、スロットのマテリアル(mesh_preview::materials)が片面なら裏を捨てるパイプライン、両面なら捨てないパイプラインで、
//   インデックスを付けて描く(マテリアルの値はフレームの定数に入れる)
// - 光: mesh_preview の平行光源(影なし)・環境光・自己発光(ne.material_preview と同じ)
// 書くスロット: scene_color(背景色でクリア)、scene_depth(ne.environment_background と ne.debug_draw が見る)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/lighting_common.h"

#include "ne/render/mesh_preview.h"
#include "ne/render/slots.h"

#include "ne/interop/gpu_scene.h"
#include "interop/mesh_preview.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format scene_color_format = rhi::format::r16g16b16a16_float;   // ne.forward と同じ
        constexpr rhi::format depth_format = rhi::format::d32_float;

        u32 bindless_or_invalid( const rhi::device& device, rhi::buffer_handle buffer )
        {
            return buffer ? device.bindless_index( buffer ) : shader::invalid_index;
        }

        shader::mesh_preview_frame make_frame( const render_view& view, const mesh_preview& preview, const gpu_mesh& mesh, u32 lod,
                                               const rhi::device& device, u32 brdf_lut )
        {
            shader::mesh_preview_frame frame = {};
            frame.mode = static_cast<u32>( preview.mode );
            frame.light_direction = glm::normalize( preview.light_direction );
            frame.light_illuminance = preview.light_illuminance;
            frame.environment = make_environment_light( view, brdf_lut );
            frame.lod = lod;
            frame.selected_joint = preview.selected_joint >= 0 && static_cast<u32>( preview.selected_joint ) < mesh.skin_joint_count
                                       ? static_cast<u32>( preview.selected_joint )
                                       : shader::invalid_index;
            frame.positions = device.bindless_index( mesh.positions );
            frame.attributes = device.bindless_index( mesh.attributes );
            const u32 slot_count = std::min<u32>( static_cast<u32>( preview.materials.size() ), shader::mesh_preview_max_materials );
            for( u32 slot = 0; slot < slot_count; ++slot )
            {
                if( const gpu_material* material = preview.materials[ slot ].get() )
                {
                    frame.materials[ slot ] = material->gpu;
                    frame.material_count = slot + 1;
                }
            }
            frame.skin = bindless_or_invalid( device, mesh.skin );
            frame.morph_ranges = bindless_or_invalid( device, mesh.morph_ranges );
            frame.morph_deltas = bindless_or_invalid( device, mesh.morph_deltas );
            if( mesh.morph_deltas )
            {
                const u32 count = std::min<u32>( static_cast<u32>( mesh.morph_targets.size() ), shader::mesh_preview_max_morph_targets );
                frame.morph_count = count;
                for( u32 t = 0; t < count; ++t )
                {
                    const float weight = t < preview.morph_weights.size() ? preview.morph_weights[ t ] : mesh.morph_targets[ t ].default_weight;
                    frame.morph_weights[ t / 4 ][ static_cast<int>( t % 4 ) ] = weight - mesh.morph_targets[ t ].default_weight;   // 頂点は既定の形
                }
            }
            return frame;
        }

        struct submesh_draw
        {
            shader::mesh_preview_draw constants;
            u32 index_offset = 0;
            u32 index_count = 0;
            bool double_sided = false;
        };

        class mesh_preview_feature final : public render_feature
        {
        public:
            mesh_preview_feature( rhi::device& device, rhi::unique_pipeline single_sided, rhi::unique_pipeline double_sided, shared_texture brdf_lut )
                : m_device( device ), m_single_sided( std::move( single_sided ) ), m_double_sided( std::move( double_sided ) ),
                  m_brdf_lut( std::move( brdf_lut ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                struct pass_data
                {
                    rg_texture color;
                    rg_texture depth;
                };
                struct draw_list
                {
                    shader::mesh_preview_frame frame = {};
                    rhi::buffer_handle indices;
                    std::vector<submesh_draw> draws;
                };
                std::optional<draw_list> list;
                const mesh_preview* preview = view.parameters.find<mesh_preview>();
                const gpu_mesh* mesh = preview != nullptr ? preview->mesh.get() : nullptr;
                if( mesh != nullptr && !mesh->lods.empty() )
                {
                    const u32 lod = std::min<u32>( preview->lod, static_cast<u32>( mesh->lods.size() ) - 1 );
                    list.emplace();
                    list->frame = make_frame( view, *preview, *mesh, lod, m_device, m_brdf_lut.bindless );
                    list->indices = mesh->indices;
                    const std::vector<gpu_submesh>& submeshes = mesh->lods[ lod ].submeshes;
                    for( u32 s = 0; s < submeshes.size(); ++s )
                    {
                        const gpu_submesh& sub = submeshes[ s ];
                        if( sub.index_count == 0 )
                        {
                            continue;
                        }
                        const gpu_material* material = sub.material_index < std::min<std::size_t>( preview->materials.size(), shader::mesh_preview_max_materials )
                                                           ? preview->materials[ sub.material_index ].get()
                                                           : nullptr;
                        const u32 flags = material != nullptr ? material->group_flags : 0u;
                        list->draws.push_back( { .constants = { .submesh = s,
                                                                .material = material != nullptr ? sub.material_index : shader::invalid_index,
                                                                .flags = flags,
                                                                .padding = 0 },
                                                 .index_offset = sub.index_offset,
                                                 .index_count = sub.index_count,
                                                 .double_sided = ( flags & shader::draw_group_flag_double_sided ) != 0 } );
                    }
                }
                const pass_data& data = graph.add_pass<pass_data>(
                    "mesh_preview", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.create_texture(
                            "scene_color", { .width = view.width, .height = view.height, .format = scene_color_format, .clear_color = view.background } );
                        d.depth = builder.create_texture( "scene_depth", { .width = view.width, .height = view.height, .format = depth_format } );
                        builder.color_target( d.color, rhi::load_op::clear, view.background );
                        builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                    },
                    [ single = m_single_sided.get(), both = m_double_sided.get(), recorded = std::move( list ) ]( const pass_data&, rg_context& context ) {
                        if( !recorded )
                        {
                            return;
                        }
                        rhi::command_context& commands = context.commands();
                        commands.set_index_buffer( recorded->indices );
                        rhi::pipeline_handle bound;
                        for( const submesh_draw& draw : recorded->draws )
                        {
                            const rhi::pipeline_handle pipeline = draw.double_sided ? both : single;
                            if( pipeline != bound )
                            {
                                commands.set_pipeline( pipeline );
                                if( !bound )   // ルート引数は set_pipeline() をまたいで残るので、フレームの定数は 1 回だけコピーして置く
                                {
                                    commands.set_constant_buffer( recorded->frame );
                                }
                                bound = pipeline;
                            }
                            commands.set_constants( draw.constants );
                            commands.draw_indexed( draw.index_count, 1, draw.index_offset );
                        }
                    } );
                blackboard.set( slots::scene_color, data.color );
                blackboard.set( slots::scene_depth, data.depth );
            }

        private:
            rhi::device& m_device;
            rhi::unique_pipeline m_single_sided;
            rhi::unique_pipeline m_double_sided;
            shared_texture m_brdf_lut;   // 機能どうしで共有する BRDF の表(feature_context::brdf_lut())
        };
    }

    static feature_result create_mesh_preview( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.mesh_preview.vs", "ne.mesh_preview.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        const auto make = [ & ]( rhi::cull_mode cull, const char* name ) {
            return shaders->create_pipeline( context.device, { .render_target_formats = { scene_color_format },
                                                               .depth_format = depth_format,
                                                               .cull = cull,
                                                               .depth_test = true,
                                                               .depth_write = true,
                                                               .debug_name = name } );
        };
        auto single_sided = make( rhi::cull_mode::back, "ne.mesh_preview" );
        if( !single_sided )
        {
            return single_sided.error();
        }
        auto double_sided = make( rhi::cull_mode::none, "ne.mesh_preview_double_sided" );
        if( !double_sided )
        {
            return double_sided.error();
        }
        auto brdf_lut = context.brdf_lut();
        if( !brdf_lut )
        {
            return brdf_lut.error();
        }
        return std::make_unique<mesh_preview_feature>( context.device, std::move( single_sided ).value(), std::move( double_sided ).value(),
                                                       std::move( brdf_lut ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::mesh_preview{ "ne.mesh_preview", &features::create_mesh_preview, { render_phase::lighting } };
}
