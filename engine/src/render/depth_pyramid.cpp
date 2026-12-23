#include "ne/render/depth_pyramid.h"

#include "render/features/common.h"

#include "interop/depth_pyramid.h"
#include "ne/interop/screen_trace.h"

#include <algorithm>
#include <array>
#include <string>

namespace ne::render
{
    result<depth_pyramid> depth_pyramid::create( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.depth_pyramid.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return depth_pyramid( std::move( pipeline ).value() );
    }

    u32 depth_pyramid::levels( u32 width, u32 height ) noexcept { return shader::screen_trace::pyramid_levels( width, height ); }

    // 1 回のディスパッチで 4 段ずつ、2 回目は 1 回目の一番粗い段を読む
    rg_texture depth_pyramid::add( render_graph& graph, rg_texture depth, std::string_view name, keep kept ) const
    {
        struct pyramid_data
        {
            rg_texture depth;
            rg_texture pyramid;
        };
        const rg_texture_desc& source = graph.desc( depth );
        const u32 width = source.width;
        const u32 height = source.height;
        const u32 level_count = levels( width, height );
        const rg_texture_desc desc{ .width = shader::screen_trace::level_size( width, 1 ),
                                    .height = shader::screen_trace::level_size( height, 1 ),
                                    .format = rhi::format::r32_float,
                                    .mip_levels = level_count };
        const std::string texture_name( name );
        return graph
            .add_pass<pyramid_data>(
                texture_name, queue_type::graphics,
                [ & ]( rg_builder& builder, pyramid_data& d ) {
                    d.depth = builder.read( depth );
                    d.pyramid = builder.write( builder.create_texture( texture_name, desc ) );
                },
                [ pipeline = m_pipeline.get(), width, height, level_count, farthest = kept == keep::farthest ? 1u : 0u ]( const pyramid_data& d, rg_context& context ) {
                    constexpr u32 per_pass = shader::depth_pyramid_levels_per_pass;
                    for( u32 first = 0; first < level_count; first += per_pass )
                    {
                        // 書く段は u0〜u3(mip first〜)、2 回目からは前の一番粗い段を u4 で読む
                        std::array<rhi::unordered_access_view, per_pass + 1> uavs = {};
                        const u32 count = std::min( level_count - first, per_pass );
                        for( u32 i = 0; i < count; ++i )
                        {
                            uavs[ i ] = context.uav( d.pyramid, first + i );
                        }
                        if( first > 0 )
                        {
                            uavs[ per_pass ] = context.uav( d.pyramid, first - 1 );
                            const std::array barrier = { rhi::resource_barrier::uav( rhi::resource_ref( context.texture( d.pyramid ) ) ) };
                            context.commands().barriers( barrier );
                        }
                        // 読む段は level first(0 なら depth)
                        const shader::depth_pyramid_constants constants{ .source = first == 0 ? context.bindless( d.depth ) : shader::invalid_index,
                                                                         .source_width = shader::screen_trace::level_size( width, first ),
                                                                         .source_height = shader::screen_trace::level_size( height, first ),
                                                                         .levels = count,
                                                                         .farthest = farthest,
                                                                         .padding0 = 0,
                                                                         .padding1 = 0,
                                                                         .padding2 = 0 };
                        features::dispatch_pixels( features::bind_compute( context, pipeline, constants, uavs ),
                                                   shader::screen_trace::level_size( width, first + 1 ),
                                                   shader::screen_trace::level_size( height, first + 1 ), shader::depth_pyramid_group_size );
                    }
                } )
            .pyramid;
    }
}
