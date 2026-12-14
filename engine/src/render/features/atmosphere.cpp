// ne.atmosphere(after_lighting): 空と大気(Hillaire 2020)。大気の値はパラメータ(atmosphere_settings。既定は地球)。
// prepare_view() でビューに atmosphere_lighting を入れ(太陽はビューの平行光源。tint_sun なら光を減らす)、build() はそれで描く。
// sky_lighting なら、シーンに環境光の環境が無いとき、地面から見た空を環境光にする(environment_lighting::lighting。sky_environment.h。
// シーンの環境(撮った環境マップ・置いた HDRI)があればそれを使い、空の環境は作らない)。
// enabled が false なら何もしない。
// 表はフレームをまたいで持ち(render_graph::persistent_texture())、変わったときだけ作り直す:
//   透過率・多重散乱 … 大気(atmosphere::parameters)が変わったとき
//   空の見え方・空気遠近 … それに加えて、カメラの高さが 10 m、太陽の天頂角の cos が 1e-4 を超えて変わったとき、空気遠近の距離を変えたとき
//                         (どちらもカメラの向きによらない形。ne/interop/atmosphere.h)
// 描くパスは毎フレーム: 何も描かれていない所は空と太陽の円盤(前の機能が描いた背景は使わない)、描かれた物には空気遠近
// (パラメータ aerial_perspective)。式は ne/interop/atmosphere.h(C++ と共有)、シェーダーは atmosphere.hlsl。
// 読むスロット: scene_color、scene_depth
// 書くスロット: scene_color(新しいテクスチャ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"
#include "render/features/sky_environment.h"

#include "ne/render/atmosphere.h"
#include "ne/render/slots.h"

#include "interop/atmosphere_passes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string_view>

namespace ne::render::features
{
    namespace
    {
        namespace sky = shader::atmosphere;

        constexpr float view_height_step = 0.01f;   // km(これより動けば空の見え方・空気遠近を作り直す)
        constexpr float sun_zenith_step = 1e-4f;    // 太陽の天頂角の cos

        bool same( const sky::parameters& a, const sky::parameters& b ) noexcept
        {
            return std::memcmp( &a, &b, sizeof( a ) ) == 0;
        }

        // 空の見え方・空気遠近を作ったときの値
        struct view_key
        {
            sky::parameters parameters{};
            float view_height = 0.0f;
            float sun_zenith_cos = 0.0f;
            float aerial_distance = 0.0f;

            bool close_to( const view_key& other ) const noexcept
            {
                return same( parameters, other.parameters ) && std::abs( view_height - other.view_height ) <= view_height_step &&
                       std::abs( sun_zenith_cos - other.sun_zenith_cos ) <= sun_zenith_step && aerial_distance == other.aerial_distance;
            }
        };

        struct atmosphere_pipelines
        {
            rhi::unique_pipeline transmittance;
            rhi::unique_pipeline multiple_scattering;
            rhi::unique_pipeline sky_view;
            rhi::unique_pipeline aerial;
            rhi::unique_pipeline apply;
        };

        // 表を作るパスが読む表(無ければ空)
        struct lut_inputs
        {
            rg_texture transmittance;
            rg_texture multiple_scattering;
        };

        // 表 1 つ: 名前、作るシェーダー、スレッドの数(横 × 縦)
        struct lut_pass
        {
            std::string_view name;
            rhi::pipeline_handle pipeline;
            u32 width = 0;
            u32 height = 0;
        };

        class atmosphere_feature final : public render_feature
        {
        public:
            atmosphere_feature( rhi::device& device, job::scheduler* jobs, atmosphere_pipelines pipelines )
                : m_pipelines( std::move( pipelines ) ), m_sky( device, jobs )
            {
            }

            void parameters( parameter_list& list ) override
            {
                atmosphere_settings& s = m_settings;
                list.add( "enabled", m_enabled );
                list.add( "ground_height", s.ground_height, -100000.0f, 100000.0f );   // m
                list.add( "planet_radius", s.planet_radius, 1.0f, 100000.0f );           // km
                list.add( "atmosphere_height", s.atmosphere_height, 0.01f, 1000.0f );    // km
                list.add( "rayleigh_scattering", s.rayleigh_scattering, 0.0f, 1.0f );    // 1/km
                list.add( "rayleigh_scale_height", s.rayleigh_scale_height, 0.0f, 100.0f );
                list.add( "mie_scattering", s.mie_scattering, 0.0f, 1.0f );
                list.add( "mie_absorption", s.mie_absorption, 0.0f, 1.0f );
                list.add( "mie_scale_height", s.mie_scale_height, 0.0f, 100.0f );
                list.add( "mie_anisotropy", s.mie_anisotropy, -0.999f, 0.999f );
                list.add( "ozone_absorption", s.ozone_absorption, 0.0f, 1.0f );
                list.add( "ozone_center", s.ozone_center, 0.0f, 1000.0f );
                list.add( "ozone_width", s.ozone_width, 0.0f, 1000.0f );
                list.add( "ground_albedo", s.ground_albedo, 0.0f, 1.0f );
                list.add( "multiple_scattering", s.multiple_scattering, 0.0f, 10.0f );
                list.add( "sun_angular_radius", s.sun_angular_radius, 0.0f, 0.5f );   // ラジアン
                list.add( "tint_sun", s.tint_sun );
                list.add( "sky_lighting", m_sky_lighting );
                list.add( "aerial_perspective", m_aerial_perspective );
                list.add( "aerial_distance", m_aerial_distance, 1.0f, 400.0f );   // km
            }

            void prepare_view( render_view& view ) override
            {
                if( !m_enabled )
                {
                    return;
                }
                apply_atmosphere( m_settings, view );
                if( m_sky_lighting )
                {
                    use_sky_lighting( view );
                }
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const atmosphere_lighting* lighting = view.parameters.find<atmosphere_lighting>();
                if( !lighting )
                {
                    return;
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rg_persistent_texture transmittance =
                    graph.persistent_texture( "transmittance", lut_desc( sky::transmittance_width, sky::transmittance_height ) );
                const rg_persistent_texture multiple_scattering =
                    graph.persistent_texture( "multiple_scattering", lut_desc( sky::multiple_scattering_size, sky::multiple_scattering_size ) );
                const rg_persistent_texture sky_view = graph.persistent_texture( "sky_view", lut_desc( sky::sky_view_width, sky::sky_view_height ) );
                const rg_persistent_texture aerial = graph.persistent_texture( "aerial", lut_desc( sky::aerial_width, sky::aerial_height ) );
                if( !transmittance.texture || !multiple_scattering.texture || !sky_view.texture || !aerial.texture )
                {
                    return;   // エラーはグラフが記録している
                }

                const sky::parameters& params = lighting->parameters;
                const glm::vec3 camera = atmosphere_position( *lighting, view.camera.position );
                const view_key key = {
                    .parameters = params,
                    .view_height = std::max( glm::length( camera ), params.bottom_radius + sky::ground_offset ),
                    .sun_zenith_cos = glm::dot( glm::normalize( camera ), lighting->sun_direction ),
                    .aerial_distance = m_aerial_distance,
                };

                const bool base_stale = !same( params, m_base_parameters ) || !m_transmittance.holds( transmittance ) ||
                                        !m_multiple_scattering.holds( multiple_scattering );
                const bool view_stale = base_stale || !key.close_to( m_view_key ) || !m_sky_view.holds( sky_view ) || !m_aerial.holds( aerial );
                if( view_stale )
                {
                    m_view_key = key;   // 作り直すときの値を使い続ける(少しずつ動いても、幅を超えるまで作り直さない)
                }
                const shader::atmosphere_frame frame = make_frame( *lighting, camera );

                if( base_stale )
                {
                    m_base_parameters = params;
                    add_lut_pass( graph, frame,
                                  { "atmosphere.transmittance", m_pipelines.transmittance.get(), sky::transmittance_width, sky::transmittance_height },
                                  {}, transmittance.texture );
                    add_lut_pass( graph, frame,
                                  { "atmosphere.multiple_scattering", m_pipelines.multiple_scattering.get(), sky::multiple_scattering_size,
                                    sky::multiple_scattering_size },
                                  { .transmittance = transmittance.texture }, multiple_scattering.texture );
                    m_transmittance.wrote( transmittance );
                    m_multiple_scattering.wrote( multiple_scattering );
                }
                if( view_stale )
                {
                    const lut_inputs both = { .transmittance = transmittance.texture, .multiple_scattering = multiple_scattering.texture };
                    add_lut_pass( graph, frame, { "atmosphere.sky_view", m_pipelines.sky_view.get(), sky::sky_view_width, sky::sky_view_height }, both,
                                  sky_view.texture );
                    add_lut_pass( graph, frame, { "atmosphere.aerial", m_pipelines.aerial.get(), sky::aerial_azimuths, sky::aerial_zeniths }, both,
                                  aerial.texture );
                    m_sky_view.wrote( sky_view );
                    m_aerial.wrote( aerial );
                }
                blackboard.set( slots::scene_color, add_apply_pass( graph, frame, color, depth, transmittance.texture, sky_view.texture, aerial.texture ) );
            }

        private:
            // シーンに環境光の環境が無ければ、空の環境を環境光にする(あればシーンのものが勝つ。空の環境は作らない)
            void use_sky_lighting( render_view& view )
            {
                const environment_lighting* scene_lighting = view.parameters.find<environment_lighting>();
                if( scene_lighting && scene_lighting->lighting.environment )
                {
                    return;
                }
                std::shared_ptr<const gpu_environment> generated = m_sky.update( view.parameters.get<atmosphere_lighting>() );
                if( !generated )
                {
                    return;
                }
                environment_lighting lighting = scene_lighting ? *scene_lighting : environment_lighting{};
                lighting.lighting = { .environment = std::move( generated ) };
                view.parameters.set( std::move( lighting ) );
            }

            static rg_texture_desc lut_desc( u32 width, u32 height )
            {
                return { .width = width, .height = height, .format = rhi::format::r16g16b16a16_float };
            }

            shader::atmosphere_frame make_frame( const atmosphere_lighting& lighting, const glm::vec3& camera ) const
            {
                const float radius = lighting.sun_angular_radius;
                const float solid_angle = 2.0f * sky::pi * ( 1.0f - std::cos( radius ) );
                return {
                    .sky = lighting.parameters,
                    .camera_atmosphere = camera,
                    .sun_disk_scale = radius > 0.0f ? 1.0f / solid_angle : 0.0f,
                    .sun_direction = glm::normalize( lighting.sun_direction ),
                    .lut_view_height = m_view_key.view_height,
                    .sun_illuminance = lighting.sun_illuminance,
                    .lut_sun_zenith_cos = m_view_key.sun_zenith_cos,
                    .aerial_distance = m_view_key.aerial_distance,
                    .aerial_enabled = m_aerial_perspective ? 1u : 0u,
                    .sun_cos_radius = radius > 0.0f ? std::cos( radius ) : 2.0f,
                    .padding = 0.0f,
                };
            }

            // 表を 1 つ作る
            static void add_lut_pass( render_graph& graph, const shader::atmosphere_frame& frame, const lut_pass& pass, const lut_inputs& inputs,
                                      rg_texture target )
            {
                struct pass_data
                {
                    lut_inputs inputs;
                    rg_texture target;
                };
                graph.add_pass<pass_data>(
                    pass.name, queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.inputs.transmittance = inputs.transmittance ? builder.read( inputs.transmittance ) : rg_texture{};
                        d.inputs.multiple_scattering = inputs.multiple_scattering ? builder.read( inputs.multiple_scattering ) : rg_texture{};
                        d.target = builder.write( target );
                    },
                    [ pass, frame ]( const pass_data& d, rg_context& context ) {
                        const auto index = [ & ]( rg_texture texture ) { return texture ? context.bindless( texture ) : shader::invalid_index; };
                        const shader::atmosphere_constants constants = {
                            .transmittance = index( d.inputs.transmittance ),
                            .multiple_scattering = index( d.inputs.multiple_scattering ),
                            .sky_view = shader::invalid_index,
                            .aerial = shader::invalid_index,
                            .color = shader::invalid_index,
                            .depth = shader::invalid_index,
                            .width = pass.width,
                            .height = pass.height,
                        };
                        rhi::command_context& commands = bind_compute( context, pass.pipeline, constants, { context.uav( d.target ) } );
                        commands.set_constant_buffer( frame );
                        dispatch_pixels( commands, pass.width, pass.height, shader::atmosphere_group_size );
                    } );
            }

            rg_texture add_apply_pass( render_graph& graph, const shader::atmosphere_frame& frame, rg_texture color, rg_texture depth,
                                       rg_texture transmittance, rg_texture sky_view, rg_texture aerial ) const
            {
                struct pass_data
                {
                    rg_texture color, depth, transmittance, sky_view, aerial, output;
                };
                rg_texture_desc desc = graph.desc( color );
                desc.clear_color = {};   // UAV で書く
                const pass_data& pass = graph.add_pass<pass_data>(
                    "atmosphere.apply", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.read( color );
                        d.depth = builder.read( depth );
                        d.transmittance = builder.read( transmittance );
                        d.sky_view = builder.read( sky_view );
                        d.aerial = builder.read( aerial );
                        d.output = builder.write( builder.create_texture( "scene_color.atmosphere", desc ) );
                    },
                    [ pipeline = m_pipelines.apply.get(), frame, width = desc.width, height = desc.height ]( const pass_data& d, rg_context& context ) {
                        const shader::atmosphere_constants constants = {
                            .transmittance = context.bindless( d.transmittance ),
                            .multiple_scattering = shader::invalid_index,
                            .sky_view = context.bindless( d.sky_view ),
                            .aerial = context.bindless( d.aerial ),
                            .color = context.bindless( d.color ),
                            .depth = context.bindless( d.depth ),
                            .width = width,
                            .height = height,
                        };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.output ) } );
                        commands.set_constant_buffer( frame );
                        dispatch_pixels( commands, width, height, shader::atmosphere_group_size );
                    } );
                return pass.output;
            }

            atmosphere_pipelines m_pipelines;
            atmosphere_settings m_settings;
            bool m_enabled = true;
            bool m_sky_lighting = true;
            bool m_aerial_perspective = true;
            float m_aerial_distance = 32.0f;
            sky::parameters m_base_parameters{};
            view_key m_view_key;
            rg_persistent_content m_transmittance;
            rg_persistent_content m_multiple_scattering;
            rg_persistent_content m_sky_view;
            rg_persistent_content m_aerial;
            sky_environment m_sky;
        };
    }

    static feature_result create_atmosphere( const feature_context& context )
    {
        auto created = create_compute_pipelines( context, "ne.atmosphere_transmittance.cs", "ne.atmosphere_multiple_scattering.cs",
                                                 "ne.atmosphere_sky_view.cs", "ne.atmosphere_aerial.cs", "ne.atmosphere_apply.cs" );
        if( !created )
        {
            return created.error();
        }
        auto& [ transmittance, multiple_scattering, sky_view, aerial, apply ] = *created;
        return std::make_unique<atmosphere_feature>( context.device, context.jobs, atmosphere_pipelines{ .transmittance = std::move( transmittance ),
                                                                           .multiple_scattering = std::move( multiple_scattering ),
                                                                           .sky_view = std::move( sky_view ),
                                                                           .aerial = std::move( aerial ),
                                                                           .apply = std::move( apply ) } );
    }
}

namespace ne::render
{
    const feature_type builtin::atmosphere{ "ne.atmosphere", &features::create_atmosphere, { render_phase::after_lighting } };
}
