// ne.terrain_waterfalls(after_lighting: 滝)。説明は ne/terrain/render_features.h、シェーダーは terrain_waterfall.hlsl

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "terrain_draw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <span>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // -----------------------------------------------------------------------------------------
        // ne.terrain_waterfalls: 滝(落ちる水の幕・滝つぼの泡・しぶき)を scene_color に重ねて描く(terrain_waterfall.hlsl)
        // -----------------------------------------------------------------------------------------
        class terrain_waterfalls_feature_impl final : public render_feature
        {
        public:
            terrain_waterfalls_feature_impl( rhi::device& device, graphics_shaders shaders ) : m_device( device ), m_shaders( std::move( shaders ) ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = view.parameters.find<terrain_view>();
                if( source == nullptr )
                {
                    return;
                }
                // 水の計算から見つけた滝
                const std::vector<waterfall>* list = source->simulation.system != nullptr ? &source->simulation.system->falls() : nullptr;
                if( list == nullptr || list->empty() )
                {
                    return;
                }
                const rg_texture color = blackboard.find( slots::scene_color );
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rhi::pipeline_handle pipeline = pipeline_for( graph, graph.desc( color ).format );
                if( !pipeline )
                {
                    return;
                }
                // 画面で小さすぎない滝だけを、高い滝(細かく)を先に、低い落ち込み(粗く)を後に並べる
                const waterfall_look& look = source->falls;
                const glm::vec3 eye = view.camera.position;
                std::vector<shader::terrain_waterfall> falls;
                std::vector<shader::terrain_waterfall> cascades;
                for( std::size_t i = 0; i < list->size(); ++i )
                {
                    const waterfall& f = ( *list )[ i ];
                    const bool large = f.height >= look.large_height;
                    if( f.height < look.min_angle * glm::distance( f.top, eye ) )
                    {
                        continue;
                    }
                    const glm::vec2 direction = glm::length( f.direction ) > 1e-4f ? glm::normalize( f.direction ) : glm::vec2( 1.0f, 0.0f );
                    ( large ? falls : cascades )
                        .push_back( { .top = f.top, .width = std::max( f.width, 0.1f ), .direction = direction, .height = std::max( f.height, 0.1f ), .seed = float( i ) * 1.618f,
                                                                 .run = std::max( f.run, 0.0f ),
                                                                 .amount = std::sqrt( std::clamp( f.flow / std::max( look.full_flow, 1e-6f ), 0.0f, 1.0f ) ),
                                                                 .padding = {} } );
                }
                const auto large_count = static_cast<u32>( falls.size() );
                const auto cascade_count = static_cast<u32>( cascades.size() );
                falls.insert( falls.end(), cascades.begin(), cascades.end() );
                if( falls.empty() )
                {
                    return;
                }
                struct upload_data
                {
                    rg_buffer falls;
                };
                const u64 size = falls.size() * sizeof( shader::terrain_waterfall );
                const rg_buffer uploaded =
                    graph
                        .add_pass<upload_data>(
                            "terrain.waterfalls.upload", queue_type::graphics,
                            [ & ]( rg_builder& builder, upload_data& d ) {
                                d.falls = builder.write( builder.create_buffer( "terrain.waterfalls", { size } ), rg_access::copy_dest );
                            },
                            [ falls ]( const upload_data& d, rg_context& context ) {
                                context.commands().update_buffer( context.buffer( d.falls ), 0, std::as_bytes( std::span( falls ) ) );
                            } )
                        .falls;

                // 日の影(組がそろっているときだけ)
                rg_texture shadow_map = blackboard.find( slots::directional_shadow );
                rg_buffer shadow_cascades = blackboard.find( slots::shadow_cascades );
                if( !shadow_map || !shadow_cascades )
                {
                    shadow_map = {};
                    shadow_cascades = {};
                }
                struct draw_data
                {
                    rg_buffer falls;
                    rg_texture shadow_map;
                    rg_buffer shadow_cascades;
                };
                graph.add_pass<draw_data>(
                    "terrain.waterfalls", queue_type::graphics,
                    [ & ]( rg_builder& builder, draw_data& d ) {
                        d.falls = builder.read( uploaded );
                        if( shadow_map )
                        {
                            d.shadow_map = builder.read( shadow_map );
                            d.shadow_cascades = builder.read( shadow_cascades );
                        }
                        builder.color_target( color, rhi::load_op::load );
                        builder.depth_target( depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline, frame = make_frame( *source, view ), large_count, cascade_count ]( const draw_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        shader::terrain_waterfall_frame bound = frame;
                        if( d.shadow_map )
                        {
                            bound.shadow_map = context.bindless( d.shadow_map );
                            bound.shadow_cascades = context.bindless( d.shadow_cascades );
                        }
                        commands.set_constant_buffer( bound );
                        // 大きな滝: 12 × 32 の幕 2 枚、しぶき 16。低い落ち込み: 6 × 8 の幕 1 枚、しぶき 4
                        const auto draw = [ & ]( u32 first, u32 count, u32 columns, u32 rows, u32 layers, u32 puffs ) {
                            if( count == 0 )
                            {
                                return;
                            }
                            commands.set_constants( shader::terrain_waterfall_constants{ .falls = context.bindless( d.falls ),
                                                                                         .first = first,
                                                                                         .shape = columns | rows << 8 | layers << 16 | puffs << 24,
                                                                                         .padding = 0 } );
                            commands.draw( columns * rows * 6u * layers + shader::terrain_waterfall_pool_vertices + puffs * 6u, count );
                        };
                        draw( 0, large_count, 12, 32, 2, 16 );
                        draw( large_count, cascade_count, 6, 8, 1, 4 );
                    } );
                blackboard.set( slots::scene_color, color );
                blackboard.set( slots::scene_depth, depth );
            }

        private:
            static shader::terrain_waterfall_frame make_frame( const terrain_view& source, const render_view& view )
            {
                const waterfall_look& look = source.falls;
                shader::terrain_waterfall_frame frame{};
                frame.environment = environment_light_of( view );
                frame.sun_direction = -glm::normalize( view.light.direction );
                frame.time = view.time;
                frame.sun_illuminance = view.light.illuminance;
                frame.speed = std::max( look.speed, 0.0f );
                frame.foam_color = look.foam_color;
                frame.opacity = std::clamp( look.opacity, 0.0f, 1.0f );
                frame.water_color = look.water_color;
                frame.throw_distance = std::max( look.throw_distance, 0.0f );
                frame.mist = std::clamp( look.mist, 0.0f, 1.0f );
                frame.shadow_cascades = shader::invalid_index;
                frame.shadow_map = shader::invalid_index;
                return frame;
            }

            // scene_color の形式ごとに作る(不透明度を掛けた色で重ねる。深度は読むだけ。裏も描く)
            rhi::pipeline_handle pipeline_for( render_graph& graph, rhi::format color_format )
            {
                for( const auto& [ format, pipeline ] : m_pipelines )
                {
                    if( format == color_format )
                    {
                        return pipeline.get();
                    }
                }
                rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                                  .cull = rhi::cull_mode::none,
                                                  .blend = rhi::blend_mode::premultiplied_alpha,
                                                  .depth_test = true,
                                                  .depth_write = false,
                                                  .debug_name = "ne.terrain_waterfalls" };
                desc.render_target_formats[ 0 ] = color_format;
                auto created = m_shaders.create_pipeline( m_device, desc );
                if( !created )
                {
                    graph.error( created.error().message );
                    return {};
                }
                return m_pipelines.emplace_back( color_format, std::move( created ).value() ).second.get();
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            std::vector<std::pair<rhi::format, rhi::unique_pipeline>> m_pipelines;
        };

        result<std::unique_ptr<render::render_feature>> create_terrain_waterfalls( const render::feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.terrain_waterfall.vs", "ne.terrain_waterfall.ps" );
            if( !shaders )
            {
                return shaders.error();
            }
            return std::make_unique<terrain_waterfalls_feature_impl>( context.device, std::move( shaders ).value() );
        }
    }

    const render::feature_type terrain_waterfalls_feature{ "ne.terrain_waterfalls", &create_terrain_waterfalls, { render::render_phase::after_lighting } };
}
