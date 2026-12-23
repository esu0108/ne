#include "water_reflections.h"

#include <algorithm>
#include <array>

namespace ne::terrain::detail
{
    using namespace ne::render;

    namespace
    {
        constexpr float temporal_blend = 0.15f;   // 前の値に混ぜる今の値の割合
        constexpr u32 screen_steps = 64;          // 画面内のマーチの回数の上限
        constexpr float screen_thickness = 0.3f;  // 画面内で当たったとみなす厚みの下限(メートル)
        static_assert( shader::water_reflection_max_layers == max_layers );
        static_assert( shader::terrain_max_covers == max_covers );
        static_assert( shader::height_trace::tile_cells == tile_cells );
        static_assert( shader::height_trace::max_levels == max_lod_levels );
    }

    result<water_reflections> water_reflections::create( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.terrain_water.vs", "ne.terrain_water_guide.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        const rhi::graphics_pipeline_desc guide_desc{ .depth_format = rhi::format::d32_float,
                                                      .cull = rhi::cull_mode::none,   // 水面の描き方と同じ
                                                      .depth_test = true,
                                                      .depth_write = true,
                                                      .debug_name = "ne.terrain_water_guide" };
        auto guide = shaders->create_pipeline( context.device, guide_desc );
        if( !guide )
        {
            return guide.error();
        }
        auto trace = context.create_compute_pipeline( "ne.terrain_water_reflection_trace.cs" );
        if( !trace )
        {
            return trace.error();
        }
        auto temporal = context.create_compute_pipeline( "ne.terrain_water_reflection_temporal.cs" );
        if( !temporal )
        {
            return temporal.error();
        }
        auto pyramid = depth_pyramid::create( context );
        if( !pyramid )
        {
            return pyramid.error();
        }
        return water_reflections( std::move( guide ).value(), std::move( trace ).value(), std::move( temporal ).value(), std::move( pyramid ).value() );
    }

    rg_texture_desc water_reflections::guide_desc( u32 width, u32 height ) noexcept
    {
        return { .width = std::max( ( width + 1u ) / 2u, 1u ), .height = std::max( ( height + 1u ) / 2u, 1u ), .format = rhi::format::d32_float };
    }

    float reflection_top( const terrain_layers& layers, float canopy_height ) noexcept
    {
        float top = -1.0e30f;
        for( u32 id = 0; id < layers.count; ++id )
        {
            const lod_tree& tree = layers.layers[ id ].terrain->tree();
            if( tree.empty() )
            {
                continue;
            }
            const u32 last = tree.level_count() - 1u;   // 一番粗い段(1 つのノードが全体)
            for( u32 z = 0; z < tree.nodes_z( last ); ++z )
            {
                for( u32 x = 0; x < tree.nodes_x( last ); ++x )
                {
                    top = std::max( top, tree.height_range( last, x, z ).y );
                }
            }
        }
        return top + std::max( canopy_height, 0.0f );
    }

    water_reflections::traced water_reflections::add( render_graph& graph, const inputs& in ) const
    {
        const water_look& look = in.source->water;
        const terrain_layers& layers = *in.layers;
        // 値で持つ(参照は、後でテクスチャを作ると指す先が消える)
        const rg_texture_desc guide = graph.desc( in.guide );
        const rg_texture_desc full = graph.desc( in.depth );
        const rg_texture pyramid = m_pyramid.add( graph, in.depth, "terrain_water.reflection_pyramid" );
        const u32 pyramid_levels = depth_pyramid::levels( full.width, full.height );

        // 層ごとの覆い(色と樹冠)
        const bool canopy = look.reflection_canopy_cover >= 0 && static_cast<u32>( look.reflection_canopy_cover ) < max_covers;
        std::array<std::array<rg_buffer, max_covers>, max_layers> covers{};
        std::array<rg_buffer, max_layers> tops{};
        for( u32 id = 0; id < layers.count; ++id )
        {
            tops[ id ] = layers.layers[ id ].terrain->import_node_tops( graph );
            for( u32 c = 0; c < max_covers; ++c )
            {
                covers[ id ][ c ] = layers.layers[ id ].terrain->import_cover( graph, c );
            }
        }

        shader::water_reflection_frame frame{};
        frame.terrain = in.water->terrain;
        frame.environment = in.water->environment;
        frame.sun_direction = in.water->sun_direction;
        frame.sun_illuminance = in.water->sun_illuminance;
        frame.steps = screen_steps;
        frame.pyramid_levels = pyramid_levels;
        frame.full_width = full.width;
        frame.full_height = full.height;
        frame.width = guide.width;
        frame.height = guide.height;
        frame.thickness = screen_thickness;
        frame.distance = std::max( look.reflection_distance, 0.0f );
        frame.canopy_height = canopy ? std::max( look.reflection_canopy_height, 0.0f ) : 0.0f;
        frame.top = reflection_top( layers, frame.canopy_height );
        frame.layer_count = layers.count;
        frame.canopy_cover = canopy ? static_cast<u32>( look.reflection_canopy_cover ) : shader::invalid_index;
        for( u32 id = 0; id < layers.count; ++id )
        {
            const terrain_layer& layer = layers.layers[ id ];
            const gpu_terrain& gpu = *layer.terrain;
            const cell_paint_desc& cells = gpu.cell_grid();
            shader::water_reflection_layer& out = frame.layers[ id ];
            out.samples_x = gpu.samples_x();
            out.samples_z = gpu.samples_z();
            out.spacing = gpu.desc().spacing;
            out.origin = gpu.desc().origin;
            out.hole_min = layer.hole_min;
            out.hole_max = layer.hole_max;
            out.cells_x = cells.cells_x;
            out.cells_z = cells.cells_z;
            out.cell_size = cells.cell_size;
            out.cell_origin = cells.origin;
            out.levels = std::min( gpu.tree().level_count(), max_lod_levels );
            for( u32 level = 0; level < out.levels; ++level )
            {
                out.first_tops[ level / 4u ][ level % 4u ] = gpu.tree().first_node( level );
            }
        }

        struct trace_data
        {
            rg_texture guide;
            rg_texture color;
            rg_texture depth;
            rg_texture pyramid;
            std::array<rg_buffer, max_layers> heights;
            std::array<rg_buffer, max_layers> tops;
            std::array<std::array<rg_buffer, max_covers>, max_layers> covers;
            rg_texture out;
            rg_texture distance;
        };
        const rg_texture_desc out_desc{ .width = guide.width, .height = guide.height, .format = rhi::format::r16g16b16a16_float };
        const rg_texture_desc distance_desc{ .width = guide.width, .height = guide.height, .format = rhi::format::r32_float };
        const trace_data& traced_pass = graph.add_pass<trace_data>(
            "terrain_water.reflection_trace", queue_type::graphics,
            [ & ]( rg_builder& builder, trace_data& d ) {
                d.guide = builder.read( in.guide );
                d.color = builder.read( in.color );
                d.depth = builder.read( in.depth );
                d.pyramid = builder.read( pyramid );
                for( u32 id = 0; id < layers.count; ++id )
                {
                    d.heights[ id ] = builder.read( in.buffers->heights[ id ] );
                    d.tops[ id ] = builder.read( tops[ id ] );
                    for( u32 c = 0; c < max_covers; ++c )
                    {
                        if( covers[ id ][ c ] )
                        {
                            d.covers[ id ][ c ] = builder.read( covers[ id ][ c ] );
                        }
                    }
                }
                d.out = builder.write( builder.create_texture( "terrain_water.reflection", out_desc ) );
                d.distance = builder.write( builder.create_texture( "terrain_water.reflection_distance", distance_desc ) );
            },
            [ pipeline = m_trace.get(), frame, count = layers.count, canopy_cover = frame.canopy_cover ]( const trace_data& d, rg_context& context ) {
                shader::water_reflection_frame bound = frame;
                bound.guide = context.bindless( d.guide );
                bound.color = context.bindless( d.color );
                bound.depth = context.bindless( d.depth );
                bound.pyramid = context.bindless( d.pyramid );
                for( u32 id = 0; id < count; ++id )
                {
                    shader::water_reflection_layer& layer = bound.layers[ id ];
                    layer.heights = context.bindless( d.heights[ id ] );
                    layer.tops = context.bindless( d.tops[ id ] );
                    for( u32 c = 0; c < max_covers; ++c )
                    {
                        layer.covers[ c / 4u ][ c % 4u ] = d.covers[ id ][ c ] ? context.bindless( d.covers[ id ][ c ] ) : shader::invalid_index;
                    }
                    for( u32 c = max_covers; c < 8u; ++c )
                    {
                        layer.covers[ c / 4u ][ c % 4u ] = shader::invalid_index;
                    }
                    layer.canopy = canopy_cover != shader::invalid_index ? layer.covers[ canopy_cover / 4u ][ canopy_cover % 4u ] : shader::invalid_index;
                }
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constant_buffer( bound );
                const std::array uavs = { context.uav( d.out ), context.uav( d.distance ) };
                commands.set_unordered_access( uavs );
                commands.dispatch( rhi::group_count( bound.width, shader::water_reflection_group ), rhi::group_count( bound.height, shader::water_reflection_group ) );
            } );

        // 時間方向
        struct temporal_data
        {
            rg_texture current;
            rg_texture distance;
            rg_texture guide;
            rg_texture history;
            rg_texture out;
        };
        const rg_texture_history history = graph.history_texture( "terrain_water.reflection_history", out_desc );
        const temporal_data& resolved = graph.add_pass<temporal_data>(
            "terrain_water.reflection_temporal", queue_type::graphics,
            [ & ]( rg_builder& builder, temporal_data& d ) {
                d.current = builder.read( traced_pass.out );
                d.distance = builder.read( traced_pass.distance );
                d.guide = builder.read( in.guide );
                if( history.valid )
                {
                    d.history = builder.read( history.previous );
                }
                d.out = builder.write( history.current );
            },
            [ pipeline = m_temporal.get(), width = guide.width, height = guide.height ]( const temporal_data& d, rg_context& context ) {
                const shader::water_reflection_temporal_constants constants{ .current = context.bindless( d.current ),
                                                                             .distance = context.bindless( d.distance ),
                                                                             .guide = context.bindless( d.guide ),
                                                                             .history = d.history ? context.bindless( d.history ) : shader::invalid_index,
                                                                             .width = width,
                                                                             .height = height,
                                                                             .blend = temporal_blend,
                                                                             .padding = 0 };
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constants( constants );
                const std::array uavs = { context.uav( d.out ) };
                commands.set_unordered_access( uavs );
                commands.dispatch( rhi::group_count( width, shader::water_reflection_group ), rhi::group_count( height, shader::water_reflection_group ) );
            } );
        return { resolved.out, traced_pass.distance };
    }
}
