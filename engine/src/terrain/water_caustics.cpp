#include "water_caustics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace ne::terrain
{
    namespace
    {
        constexpr float min_sun = 0.02f;   // 太陽への向きの上向きの成分がこれ以下なら作らない(地平線の下)
        constexpr u32 grid_texels = 2;     // 水面の格子の間隔(テクセル)
        constexpr float margin_deviations = 4.0f;   // 余白を決める傾き(傾きのばらつきの倍)

        // 水の中へ入った光が 1 m 沈む間に水平に進む距離(terrain_caustics.hlsl の caustics_run())
        glm::vec2 run( const glm::vec3& sun, const glm::vec3& normal )
        {
            const glm::vec3 bent = glm::refract( -sun, normal, shader::terrain_water_eta );
            return glm::vec2( bent.x, bent.z ) / std::max( -bent.y, 0.05f );
        }

        // 傾き slope の水面で、光が 1 m 沈む間に、平らな水面のときからずれる距離の最大(太陽の向きへ・逆へ・横へ傾けて調べる)
        float shift_per_meter( const glm::vec3& sun, float slope )
        {
            const glm::vec2 straight = run( sun, { 0.0f, 1.0f, 0.0f } );
            const float flat_length = glm::length( glm::vec2( sun.x, sun.z ) );
            const glm::vec2 along = flat_length > 1e-4f ? glm::vec2( sun.x, sun.z ) / flat_length : glm::vec2( 1.0f, 0.0f );
            float shift = 0.0f;
            for( const glm::vec2 tilt : { along, -along, glm::vec2( -along.y, along.x ) } )
            {
                const glm::vec3 normal = glm::normalize( glm::vec3( -tilt.x * slope, 1.0f, -tilt.y * slope ) );
                shift = std::max( shift, glm::length( run( sun, normal ) - straight ) );
            }
            return shift;
        }
    }

    caustics_layout caustics_layout_of( const water_look& look ) noexcept
    {
        return { .size = std::max( look.caustics_size, 1.0f ), .resolution = std::clamp( ( look.caustics_resolution + 16u ) / 32u * 32u, 64u, 2048u ) };
    }

    std::optional<shader::terrain_caustics_frame> make_caustics_frame( const water_look& look, const wave_list& waves, const glm::vec3& sun, float time )
    {
        if( look.caustics <= 0.0f || waves.count == 0 || sun.y <= min_sun )
        {
            return std::nullopt;
        }
        const caustics_layout layout = caustics_layout_of( look );
        const float step = layout.size / static_cast<float>( layout.resolution ) * static_cast<float>( grid_texels );
        const float deepest = shader::terrain_caustics_first_depth * static_cast<float>( 1u << ( shader::terrain_caustics_slices - 1u ) );
        const float shift = shift_per_meter( sun, margin_deviations * slope_deviation( waves.view() ) ) * deepest;
        const u32 cells = layout.resolution / grid_texels;
        const u32 margin = std::min( static_cast<u32>( std::ceil( shift / step ) ) + 1u, cells / 2u );
        shader::terrain_caustics_frame frame{ .sun_direction = sun,
                                              .time = time,
                                              .size = layout.size,
                                              .resolution = static_cast<float>( layout.resolution ),
                                              .step = step,
                                              .grid = cells + 2u * margin,
                                              .margin = margin,
                                              .wave_count = waves.count,
                                              .shifts = shader::invalid_index,   // パスの中で入れる
                                              .padding1 = 0 };
        std::ranges::copy( waves.waves, frame.waves );
        return frame;
    }

    result<caustics_passes> caustics_passes::create( const render::feature_context& context )
    {
        caustics_passes passes;
        auto shaders = context.load_graphics_shaders( "ne.terrain_caustics.vs", "ne.terrain_caustics.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        rhi::graphics_pipeline_desc desc{ .cull = rhi::cull_mode::none,   // 光が交わった先は面が裏返る
                                          .blend = rhi::blend_mode::additive,
                                          .debug_name = "ne.terrain_caustics" };
        desc.render_target_formats[ 0 ] = rhi::format::r16g16b16a16_float;
        auto draw = shaders->create_pipeline( context.device, desc );
        if( !draw )
        {
            return draw.error();
        }
        passes.m_draw = std::move( draw ).value();
        auto use = context.create_compute_pipeline( "ne.terrain_caustics_use.cs" );
        if( !use )
        {
            return use.error();
        }
        passes.m_use = std::move( use ).value();
        auto shifts = context.create_compute_pipeline( "ne.terrain_caustics_shifts.cs" );
        if( !shifts )
        {
            return shifts.error();
        }
        passes.m_shifts = std::move( shifts ).value();
        auto mips = context.create_compute_pipeline( "ne.terrain_caustics_mips.cs" );
        if( !mips )
        {
            return mips.error();
        }
        passes.m_mips = std::move( mips ).value();

        const auto signature = [ & ]( rhi::indirect_argument_type type, u32 stride, const char* name ) {
            const rhi::indirect_argument arguments[] = { { type } };
            rhi::command_signature_desc signature_desc;
            signature_desc.arguments = arguments;
            signature_desc.stride = stride;
            signature_desc.debug_name = name;
            return rhi::adopt( context.device, context.device.create_command_signature( signature_desc ) );
        };
        auto draw_signature = signature( rhi::indirect_argument_type::draw, sizeof( rhi::indirect_draw ), "ne.terrain_caustics.draw" );
        if( !draw_signature )
        {
            return draw_signature.error();
        }
        passes.m_draw_signature = std::move( draw_signature ).value();
        auto dispatch_signature = signature( rhi::indirect_argument_type::dispatch, sizeof( rhi::indirect_dispatch ), "ne.terrain_caustics.dispatch" );
        if( !dispatch_signature )
        {
            return dispatch_signature.error();
        }
        passes.m_dispatch_signature = std::move( dispatch_signature ).value();
        return passes;
    }

    caustics_passes::output caustics_passes::add( render::render_graph& graph, const shader::terrain_caustics_frame& frame, render::rg_texture surface_depth,
                                                  render::rg_texture scene_depth ) const
    {
        using namespace render;
        const u32 resolution = static_cast<u32>( frame.resolution );
        const u32 vertices = frame.grid * frame.grid * 6u;
        const u32 groups = rhi::group_count( resolution, shader::terrain_caustics_group );
        const u32 points = frame.grid + 1u;   // 水面の格子の点(一辺)
        const u32 shift_groups = rhi::group_count( points, shader::terrain_caustics_group );

        // 1. 見える画素があるか(あれば描く数が入る)
        rg_buffer use;
        if( surface_depth )
        {
            struct clear_data
            {
                rg_buffer use;
            };
            const clear_data& cleared = graph.add_pass<clear_data>(
                "gpu.water_caustics_reset", queue_type::graphics,
                [ & ]( rg_builder& builder, clear_data& d ) {
                    d.use = builder.write( builder.create_buffer( "gpu.water_caustics_use", { sizeof( shader::terrain_caustics_use ) } ), rg_access::copy_dest );
                },
                []( const clear_data& d, rg_context& context ) {
                    const shader::terrain_caustics_use none{};
                    context.commands().update_buffer( context.buffer( d.use ), 0, std::as_bytes( std::span( &none, 1 ) ) );
                } );

            struct use_data
            {
                rg_texture guide;
                rg_texture depth;
                rg_buffer use;
            };
            use = graph
                      .add_pass<use_data>(
                          "gpu.water_caustics_use", queue_type::graphics,
                          [ & ]( rg_builder& builder, use_data& d ) {
                              d.guide = builder.read( surface_depth );
                              d.depth = builder.read( scene_depth );
                              d.use = builder.write( cleared.use );
                          },
                          [ pipeline = m_use.get(), vertices, groups, shift_groups,
                            vanish = frame.size / frame.resolution * std::exp2( shader::terrain_caustics_vanish_mip ) ]( const use_data& d, rg_context& context ) {
                              const rg_texture_desc& half = context.desc( d.guide );
                              const rg_texture_desc& full = context.desc( d.depth );
                              rhi::command_context& commands = context.commands();
                              commands.set_pipeline( pipeline );
                              commands.set_constants( shader::terrain_caustics_use_constants{ .guide = context.bindless( d.guide ),
                                                                                              .depth = context.bindless( d.depth ),
                                                                                              .width = half.width,
                                                                                              .height = half.height,
                                                                                              .full_width = full.width,
                                                                                              .full_height = full.height,
                                                                                              .vanish = vanish,
                                                                                              .vertices = vertices,
                                                                                              .groups = groups,
                                                                                              .shift_groups = shift_groups } );
                              const std::array uavs = { context.uav( d.use ) };
                              commands.set_unordered_access( uavs );
                              commands.dispatch( rhi::group_count( half.width, shader::terrain_caustics_group ),
                                                 rhi::group_count( half.height, shader::terrain_caustics_group ) );
                          } )
                      .use;
        }

        // 2. 水面の格子の点ごとに、光が横へずれる量を求める
        struct shifts_data
        {
            rg_buffer shifts;
            rg_buffer use;
        };
        const shifts_data& shifted = graph.add_pass<shifts_data>(
            "gpu.water_caustics_shifts", queue_type::graphics,
            [ & ]( rg_builder& builder, shifts_data& d ) {
                if( use )
                {
                    d.use = builder.read( use, rg_access::indirect_argument );
                }
                d.shifts = builder.write( builder.create_buffer( "gpu.water_caustics_shifts", { u64( points ) * points * sizeof( glm::vec2 ) } ) );
            },
            [ pipeline = m_shifts.get(), signature = m_dispatch_signature.get(), frame, shift_groups ]( const shifts_data& d, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constant_buffer( frame );
                const std::array uavs = { context.uav( d.shifts ) };
                commands.set_unordered_access( uavs );
                if( d.use )
                {
                    commands.execute_indirect( signature, 1, context.buffer( d.use ), offsetof( shader::terrain_caustics_use, shifts ) );
                }
                else
                {
                    commands.dispatch( shift_groups, shift_groups );
                }
            } );

        // 3. 水面の格子を水底へ写して、加算で描く
        struct draw_data
        {
            rg_texture target;
            rg_buffer shifts;
            rg_buffer use;
        };
        const draw_data& drawn = graph.add_pass<draw_data>(
            "gpu.water_caustics", queue_type::graphics,
            [ & ]( rg_builder& builder, draw_data& d ) {
                if( use )
                {
                    d.use = builder.read( use, rg_access::indirect_argument );
                }
                d.shifts = builder.read( shifted.shifts );
                d.target = builder.create_texture( "gpu.water_caustics_drawn",
                                                   { .width = resolution, .height = resolution, .format = rhi::format::r16g16b16a16_float } );
                builder.color_target( d.target, rhi::load_op::clear );
            },
            [ pipeline = m_draw.get(), signature = m_draw_signature.get(), frame, vertices ]( const draw_data& d, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                shader::terrain_caustics_frame bound = frame;
                bound.shifts = context.bindless( d.shifts );
                commands.set_pipeline( pipeline );
                commands.set_constant_buffer( bound );
                if( d.use )
                {
                    commands.execute_indirect( signature, 1, context.buffer( d.use ), offsetof( shader::terrain_caustics_use, draw ) );
                }
                else
                {
                    commands.draw( vertices, shader::terrain_caustics_slices );   // インスタンス = 水深
                }
            } );

        // 4. mip 付きのテクスチャへ写す
        struct mips_data
        {
            rg_texture source;
            rg_texture mips;
            rg_buffer use;
        };
        const mips_data& result = graph.add_pass<mips_data>(
            "gpu.water_caustics_mips", queue_type::graphics,
            [ & ]( rg_builder& builder, mips_data& d ) {
                if( use )
                {
                    d.use = builder.read( use, rg_access::indirect_argument );
                }
                d.source = builder.read( drawn.target );
                d.mips = builder.write( builder.create_texture( "gpu.water_caustics", { .width = resolution,
                                                                                        .height = resolution,
                                                                                        .format = rhi::format::r16g16b16a16_float,
                                                                                        .mip_levels = shader::terrain_caustics_mips } ) );
            },
            [ pipeline = m_mips.get(), signature = m_dispatch_signature.get(), resolution, groups ]( const mips_data& d, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constants( shader::terrain_caustics_mips_constants{
                    .source = context.bindless( d.source ), .resolution = resolution, .padding0 = 0, .padding1 = 0 } );
                std::array<rhi::unordered_access_view, shader::terrain_caustics_mips> uavs = {};
                for( u32 i = 0; i < shader::terrain_caustics_mips; ++i )
                {
                    uavs[ i ] = context.uav( d.mips, i );
                }
                commands.set_unordered_access( uavs );
                if( d.use )
                {
                    commands.execute_indirect( signature, 1, context.buffer( d.use ), offsetof( shader::terrain_caustics_use, dispatch ) );
                }
                else
                {
                    commands.dispatch( groups, groups );
                }
            } );
        return { result.mips, use };
    }
}
