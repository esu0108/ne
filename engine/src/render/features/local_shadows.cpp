// ne.local_shadows(after_opaque。ne.lighting より前): 点光源・スポットライト(render::local_lights の cast_shadows)の
// シャドウマップを、1 枚のアトラスの区画に描く。どの光をどの大きさで描き、どの面を描き直すかは render::local_shadow_planner
// (ne/render/local_shadows.h)が決める。
// 書くスロット: local_shadows(光ごとの面と行列)、local_shadow_atlas(D32F)。影を描く光が無いフレームは書かない。
//
// アトラスはフレームをまたいで残す(render_graph::persistent_texture())。static_cache なら静的な物だけのアトラス("static")を
// もう 1 枚持つ。描き直す面ごとのパス:
//   local_shadows.static<n>: 静的なレイヤーの区画を空にし(深度 0)、静的な影を落とす物を描く(静的な物が変わったときだけ)
//   local_shadows.face<n>  : アトラスの区画に静的なレイヤーをコピー(static_cache でなければ空にし)、動く物を描く
// カリングは全部の面をまとめて 1 回(indirect_renderer の複数の視点。視点 = 面とレイヤー)。LOD は光の位置から選ぶ(カメラが動いても描き直さない)。

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/shadow_casters.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/local_lights.h"
#include "ne/render/local_shadows.h"
#include "ne/render/slots.h"

#include "interop/local_shadow.h"
#include "interop/shadow.h"
#include "ne/interop/local_shadows.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::texture_usage atlas_usage = rhi::texture_usage::shader_resource | rhi::texture_usage::depth_stencil;

        // パラメータを 2 の累乗と範囲にそろえる
        local_shadow_settings normalized( local_shadow_settings s ) noexcept
        {
            s.atlas_size = std::bit_floor( std::clamp( s.atlas_size, 256u, 8192u ) );
            s.max_resolution = std::bit_floor( std::clamp( s.max_resolution, 16u, s.atlas_size ) );
            s.min_resolution = std::bit_floor( std::clamp( s.min_resolution, 16u, s.max_resolution ) );
            return s;
        }

        shader::local_shadow_face to_gpu( const local_shadow_face& face, float atlas_size )
        {
            shader::local_shadow_face out = {};
            out.view_projection = face.view_projection;
            out.rect = glm::vec4( static_cast<float>( face.tile.x ), static_cast<float>( face.tile.y ), static_cast<float>( face.tile.size ),
                                  static_cast<float>( face.tile.size ) ) /
                       atlas_size;
            out.texel_size = face.texel_size;
            out.ready = face.ready ? 1u : 0u;
            return out;
        }

        class local_shadows_feature final : public render_feature
        {
        public:
            local_shadows_feature( rhi::device& device, shadow_casters casters, graphics_shaders fill, graphics_shaders copy )
                : m_device( device ), m_casters( std::move( casters ) ), m_fill_shaders( std::move( fill ) ), m_copy_shaders( std::move( copy ) )
            {
            }

            result<void> initialize()
            {
                const rhi::graphics_pipeline_desc fill = { .depth_format = rhi::format::d32_float,
                                                           .cull = rhi::cull_mode::none,
                                                           .depth_test = true,
                                                           .depth_compare = rhi::compare_op::always,
                                                           .depth_write = true,
                                                           .debug_name = "ne.local_shadows.fill" };
                auto clear = m_fill_shaders.create_pipeline( m_device, fill );
                if( !clear )
                {
                    return clear.error();
                }
                rhi::graphics_pipeline_desc copy_desc = fill;
                copy_desc.debug_name = "ne.local_shadows.copy";
                auto copy = m_copy_shaders.create_pipeline( m_device, copy_desc );
                if( !copy )
                {
                    return copy.error();
                }
                m_clear_pipeline = std::move( clear ).value();
                m_copy_pipeline = std::move( copy ).value();
                return update_caster_pipeline();
            }

            void parameters( parameter_list& list ) override
            {
                list.add( "atlas_size", m_settings.atlas_size, 256u, 8192u );
                list.add( "max_resolution", m_settings.max_resolution, 16u, 8192u );
                list.add( "min_resolution", m_settings.min_resolution, 16u, 8192u );
                list.add( "resolution_scale", m_settings.resolution_scale, 0.0f, 16.0f );
                list.add( "max_lights", m_settings.max_lights, 0u, shader::max_local_shadow_faces / 6 );
                list.add( "max_updates", m_settings.max_updates, 0u, shader::max_local_shadow_faces );
                list.add( "static_cache", m_settings.static_cache );
                list.add( "normal_offset", m_settings.normal_offset, 0.0f, 8.0f );
                list.add( "depth_bias", m_settings.depth_bias, -10000, 0 );
                list.add( "slope_scaled_depth_bias", m_settings.slope_scaled_depth_bias, -16.0f, 0.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const scene_source source = view.parameters.get<scene_source>();
                const local_lights& lights = view.parameters.get<local_lights>();
                if( !source.scene || !source.indirect ||
                    std::ranges::none_of( lights.gpu_lights(), []( const local_light& light ) { return light.cast_shadows; } ) )
                {
                    return;   // 影を描く光が無ければアトラスも作らない
                }
                if( auto updated = update_caster_pipeline(); !updated )
                {
                    graph.error( updated.error().message );
                    return;
                }
                const local_shadow_settings settings = normalized( m_settings );
                const rg_texture_desc atlas_desc = {
                    .width = settings.atlas_size, .height = settings.atlas_size, .format = rhi::format::d32_float, .clear_depth = 0.0f };
                const rg_persistent_texture atlas = graph.persistent_texture( "atlas", atlas_desc, atlas_usage );
                const rg_persistent_texture cache =
                    settings.static_cache ? graph.persistent_texture( "static", atlas_desc, atlas_usage ) : rg_persistent_texture{};
                if( !atlas.texture || ( settings.static_cache && !cache.texture ) )
                {
                    return;   // エラーはグラフが記録している
                }

                const local_shadow_camera camera = { .position = view.camera.position,
                                                     .view_projection = view.camera.unjittered_view_projection,
                                                     .projection_y = std::abs( view.camera.unjittered_projection[ 1 ][ 1 ] ) };
                m_planner.plan( lights, camera, source.scene->changes(),
                                { .atlas_valid = atlas.valid, .atlas_writes = atlas.writes, .cache_valid = cache.valid }, settings );
                if( m_planner.faces().empty() )
                {
                    return;
                }

                const rg_buffer shadows = add_upload_pass( graph, settings );
                add_face_passes( graph, view, source, settings, atlas, cache );
                blackboard.set( slots::local_shadows, shadows );
                blackboard.set( slots::local_shadow_atlas, atlas.texture );
            }

        private:
            // 光ごとの項目と面(ne/interop/local_shadows.h の並び)
            rg_buffer add_upload_pass( render_graph& graph, const local_shadow_settings& settings )
            {
                const float atlas_size = static_cast<float>( settings.atlas_size );
                const shader::local_shadow_header header = { .face_count = static_cast<u32>( m_planner.faces().size() ),
                                                             .normal_offset = settings.normal_offset,
                                                             .atlas_texel = 1.0f / atlas_size,
                                                             .padding = 0 };
                std::vector<std::byte> head( sizeof( header ) + m_planner.light_entries().size_bytes() );
                std::memcpy( head.data(), &header, sizeof( header ) );
                std::memcpy( head.data() + sizeof( header ), m_planner.light_entries().data(), m_planner.light_entries().size_bytes() );
                std::vector<shader::local_shadow_face> faces;
                faces.reserve( m_planner.faces().size() );
                for( const local_shadow_face& face : m_planner.faces() )
                {
                    faces.push_back( to_gpu( face, atlas_size ) );
                }

                struct upload_data
                {
                    rg_buffer shadows;
                };
                const upload_data& upload = graph.add_pass<upload_data>(
                    "local_shadows.upload", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.shadows = builder.write( builder.create_buffer( "local_shadows", { shader::local_shadows_size } ), rg_access::copy_dest );
                    },
                    [ head = std::move( head ), faces = std::move( faces ) ]( const upload_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.update_buffer( context.buffer( d.shadows ), 0, head );
                        commands.update_buffer( context.buffer( d.shadows ), shader::local_shadow_faces_offset, std::as_bytes( std::span( faces ) ) );
                    } );
                return upload.shadows;
            }

            void add_face_passes( render_graph& graph, const render_view& view, const scene_source& source, const local_shadow_settings& settings,
                                  const rg_persistent_texture& atlas, const rg_persistent_texture& cache )
            {
                // 作ったばかり・中身を捨てたアトラスは、最初の書き込みで全体をクリアする(D3D12 は描く先の初期化を求める)
                bool clear_atlas = !atlas.valid;
                bool clear_cache = settings.static_cache && !cache.valid;
                // 全部の面(静的なレイヤーとアトラス)をまとめて 1 回でカリングする。視点は 静的なレイヤーの面 → アトラスの面 の順
                const lod_selection base_lod = lod_selection::from( view, view.parameters.get<lod_settings>().shadow_offset );
                const std::span<const local_shadow_update> updates = m_planner.updates();
                std::vector<cull_view_desc> views;
                views.reserve( updates.size() * 2 );
                const auto add_view = [ & ]( const local_shadow_update& update, u32 required, u32 excluded ) {
                    const local_shadow_face& face = m_planner.faces()[ update.face ];
                    lod_selection lod = base_lod;
                    lod.camera = face.light_position;   // カメラによらない LOD(使い回した影と合う)
                    views.push_back( { math::extract_frustum( face.view_projection ),
                                       { .required_flags = required, .excluded_flags = excluded, .lod = lod } } );
                };
                for( const local_shadow_update& update : updates )
                {
                    if( update.static_layer )
                    {
                        add_view( update, shader::instance_flag_cast_shadows | shader::instance_flag_static, 0u );
                    }
                }
                const std::size_t first_face_view = views.size();
                for( const local_shadow_update& update : updates )
                {
                    add_view( update, shader::instance_flag_cast_shadows, settings.static_cache ? shader::instance_flag_static : 0u );
                }
                const std::vector<indirect_draw_list> lists = source.indirect->add_cull_passes( graph, *source.scene, views, "local_shadow" );

                const auto face_draw = [ & ]( const local_shadow_update& update, const indirect_draw_list& list ) {
                    const local_shadow_face& face = m_planner.faces()[ update.face ];
                    return layer_draw{ .list = list,
                                       .area = { face.tile.x, face.tile.y, face.tile.size, face.tile.size },
                                       .frame = { face.view_projection } };
                };
                // 静的なレイヤーを先にまとめて描く(静的なアトラスの状態の切り替えが1回で済む)
                std::size_t next = 0;
                for( u32 n = 0; n < updates.size(); ++n )
                {
                    if( !updates[ n ].static_layer )
                    {
                        continue;
                    }
                    add_layer_pass( graph, graph.numbered_name( "local_shadows.static", n ), { .texture = cache.texture, .clear_all = clear_cache },
                                    face_draw( updates[ n ], lists[ next++ ] ), source );
                    clear_cache = false;
                }
                for( u32 n = 0; n < updates.size(); ++n )
                {
                    add_layer_pass( graph, graph.numbered_name( "local_shadows.face", n ),
                                    { .texture = atlas.texture, .clear_all = clear_atlas, .base = cache.texture },
                                    face_draw( updates[ n ], lists[ first_face_view + n ] ), source );
                    clear_atlas = false;
                }
                // 描く面が無くても、作ったばかりのものは初期化しておく(ライティングが読む)
                if( clear_atlas )
                {
                    add_clear_pass( graph, "local_shadows.clear", atlas.texture );
                }
                if( clear_cache )
                {
                    add_clear_pass( graph, "local_shadows.clear_static", cache.texture );
                }
            }

            // 書く先のアトラス。clear_all なら全体を空にしてから(そのレイヤーで最初の面)
            struct layer_target
            {
                rg_texture texture;
                bool clear_all = false;
                rg_texture base;   // 区画にコピーする静的なレイヤー(無ければ区画を空にする)
            };

            // 1 つの面に描くもの
            struct layer_draw
            {
                const indirect_draw_list& list;
                rhi::viewport area;           // アトラスの中の区画
                shader::shadow_frame frame;   // 面の視点
            };

            // 区画を空にするか静的なレイヤーをコピー(base)、影を落とす物を描く
            void add_layer_pass( render_graph& graph, std::string_view name, const layer_target& target, const layer_draw& draw,
                                 const scene_source& source )
            {
                const indirect_draw_list& list = draw.list;
                struct pass_data
                {
                    rg_texture base;
                };
                graph.add_pass<pass_data>(
                    name, queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        builder.depth_target( target.texture, { .load = target.clear_all ? rhi::load_op::clear : rhi::load_op::load } );
                        if( target.base )
                        {
                            d.base = builder.read( target.base );
                        }
                        source.indirect->read( builder, list );
                    },
                    [ clear = m_clear_pipeline.get(), copy = m_copy_pipeline.get(), casters = m_casters.draws(), area = draw.area, frame = draw.frame, list,
                      indirect = source.indirect ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_viewport( area );
                        if( d.base )
                        {
                            commands.set_pipeline( copy );
                            commands.set_constants( shader::local_shadow_copy_constants{ context.bindless( d.base ) } );
                        }
                        else
                        {
                            commands.set_pipeline( clear );
                        }
                        commands.draw( 3 );
                        if( list )
                        {
                            casters.draw( context, *indirect, list, frame );
                        }
                    } );
            }

            static void add_clear_pass( render_graph& graph, const std::string& name, rg_texture target )
            {
                struct pass_data
                {
                };
                graph.add_pass<pass_data>(
                    name, queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& ) { builder.depth_target( target, { .load = rhi::load_op::clear } ); },
                    []( const pass_data&, rg_context& ) {} );
            }

            // 深度バイアスはパイプラインに入るので、パラメータが変わったら作り直す
            struct pipeline_key
            {
                i32 depth_bias = 0;
                float slope_scaled_depth_bias = 0.0f;
                friend bool operator==( const pipeline_key&, const pipeline_key& ) = default;
            };

            result<void> update_caster_pipeline()
            {
                const pipeline_key key{ m_settings.depth_bias, m_settings.slope_scaled_depth_bias };
                if( m_casters.created() && key == m_pipeline_key )
                {
                    return {};
                }
                auto created = m_casters.create( m_device, { .depth_format = rhi::format::d32_float,
                                                             .depth_test = true,
                                                             .depth_write = true,
                                                             .depth_bias = key.depth_bias,
                                                             .slope_scaled_depth_bias = key.slope_scaled_depth_bias,
                                                             .debug_name = "ne.local_shadows" } );
                if( !created )
                {
                    return created.error();
                }
                m_pipeline_key = key;
                return {};
            }

            rhi::device& m_device;
            shadow_casters m_casters;   // 平行光源の影と同じ
            graphics_shaders m_fill_shaders;
            graphics_shaders m_copy_shaders;
            rhi::unique_pipeline m_clear_pipeline;
            rhi::unique_pipeline m_copy_pipeline;
            pipeline_key m_pipeline_key;
            local_shadow_settings m_settings;
            local_shadow_planner m_planner;
        };
    }

    static feature_result create_local_shadows( const feature_context& context )
    {
        auto casters = shadow_casters::load( context );
        if( !casters )
        {
            return casters.error();
        }
        auto fill = context.load_graphics_shaders( "ne.local_shadow_fill.vs" );
        if( !fill )
        {
            return fill.error();
        }
        auto copy = context.load_graphics_shaders( "ne.local_shadow_fill.vs", "ne.local_shadow_copy.ps" );
        if( !copy )
        {
            return copy.error();
        }
        auto feature = std::make_unique<local_shadows_feature>( context.device, std::move( casters ).value(), std::move( fill ).value(),
                                                                std::move( copy ).value() );
        if( auto initialized = feature->initialize(); !initialized )
        {
            return initialized.error();
        }
        return feature;
    }
}

namespace ne::render
{
    const feature_type builtin::local_shadows{ "ne.local_shadows", &features::create_local_shadows, { render_phase::after_opaque } };
}
