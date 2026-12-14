#include "render/light_probes/volume_state.h"

namespace ne::render::light_probe_detail
{
    namespace
    {
        // 照らす前に動かす回数(8 回まで)
        u32 relocations( const light_probe_settings& settings, bool relocate ) noexcept
        {
            return relocate ? std::min( settings.relocation_passes, 8u ) : 0u;
        }
    }

    // ---- volume_shape

    volume_shape volume_shape::of( const glm::mat4& to_world, glm::vec3 extent, glm::uvec3 probe_counts, float probe_spacing ) noexcept
    {
        return { .world = to_world, .size = extent, .counts = probe_counts, .bricks = shader::light_probe_brick_counts( probe_counts ), .spacing = probe_spacing };
    }

    probe_mask volume_shape::inside_mask( u32 brick ) const noexcept
    {
        probe_mask mask = 0;
        for( u32 i = 0; i < brick_probes; ++i )
        {
            mask |= inside( brick, i ) ? probe_mask{ 1 } << i : 0;
        }
        return mask;
    }

    glm::vec3 volume_shape::cell_size() const noexcept
    {
        glm::vec3 cell;
        for( int axis = 0; axis < 3; ++axis )
        {
            cell[ axis ] = axis_length( world, size, axis ) / static_cast<float>( counts[ axis ] );
        }
        return cell;
    }

    light_probe_bounds volume_shape::brick_bounds( u32 brick ) const noexcept
    {
        const glm::uvec3 first = cell_of( brick, 0 );
        const glm::vec3 lo = glm::vec3( first ) / glm::vec3( counts ) - 0.5f;
        const glm::vec3 hi = glm::min( glm::vec3( first + brick_size ) / glm::vec3( counts ), glm::vec3( 1.0f ) ) - 0.5f;
        return world_bounds( world, lo * size, hi * size );
    }

    std::optional<std::pair<glm::uvec3, glm::uvec3>> volume_shape::brick_range( glm::vec3 center, float radius ) const noexcept
    {
        const glm::vec3 local = glm::vec3( glm::inverse( unit_to_world( world, size ) ) * glm::vec4( center, 1.0f ) );   // 単位の座標
        glm::uvec3 lo( 0u );
        glm::uvec3 hi( 0u );
        for( int axis = 0; axis < 3; ++axis )
        {
            const float r = radius / std::max( axis_length( world, size, axis ), 1e-6f );
            const float a = ( local[ axis ] - r ) * static_cast<float>( counts[ axis ] ) / brick_size;
            const float b = ( local[ axis ] + r ) * static_cast<float>( counts[ axis ] ) / brick_size;
            const float last = static_cast<float>( bricks[ axis ] - 1 );
            if( !std::isfinite( a ) || !std::isfinite( b ) || b < 0.0f || a > last + 1.0f )
            {
                return std::nullopt;
            }
            lo[ axis ] = static_cast<u32>( std::clamp( std::ceil( a ) - 1.0f, 0.0f, last ) );   // 端がちょうど届くブリックも入れる
            hi[ axis ] = static_cast<u32>( std::clamp( std::floor( b ), 0.0f, last ) );
        }
        return std::pair( lo, hi );
    }

    light_probe_update volume_shape::update_of( u32 slot, u32 brick, u32 local, bool relocate ) const noexcept
    {
        constexpr float min_front_ratio = 0.3f;      // 表面からの最小の距離 = セルの短い辺 × これ
        constexpr float max_distance_ratio = 1.5f;   // 距離のマップの上限 = セルの対角 × これ
        const glm::vec3 cell = cell_size();
        const float shortest = std::min( { cell.x, cell.y, cell.z } );
        return { .probe = slot * brick_probes + local,
                 .position = position( brick, local ),
                 .relocate = relocate,
                 .min_front = shortest * min_front_ratio,
                 .max_offset = shortest * shader::light_probe_max_offset,
                 .max_distance = glm::length( cell ) * max_distance_ratio };
    }

    // ---- ベイクのマーク

    void rebake( brick_state& b, const light_probe_settings& settings, bool relocate )
    {
        b.bake.schedule.mark( b.inside, relocations( settings, relocate ) );
        b.bake.schedule.set_repeats( settings.bounces > 0 ? settings.bounces - 1 : 0 );
    }

    void mark_near( const volume_shape& shape, brick_state& b, glm::vec3 center, float radius, const light_probe_settings& settings )
    {
        const float reach = radius + settings.influence_distance;
        for( u32 i = 0; i < brick_probes; ++i )
        {
            if( shape.inside( b.index, i ) && glm::distance( shape.position( b.index, i ), center ) <= reach )
            {
                b.bake.schedule.mark( i, relocations( settings, true ) );
            }
        }
    }

    // ---- volume_state

    volume_state volume_state::create( const light_probe_volume& v, glm::vec3 box, glm::uvec3 counts, float spacing, u64 new_generation )
    {
        volume_state state;
        state.key = v.key;
        state.source = v.probes.id();
        state.mode = v.mode;
        state.shape = volume_shape::of( v.world, box, counts, spacing );
        state.generation = new_generation;
        if( const light_probe_data* data = v.probes.get(); data && state.shape.matches( data->world(), data->size(), data->counts() ) )
        {
            state.index = v.probes;
        }
        return state;
    }

    const lpf::brick_entry* volume_state::entry( u32 brick ) const noexcept
    {
        const light_probe_data* data = index.get();
        return data ? data->find( brick ) : nullptr;
    }

    bool volume_state::has_ambient( u32 brick ) const noexcept
    {
        const lpf::brick_entry* e = entry( brick );
        return ambient_override.contains( brick ) || ( e && ( e->flags & lpf::brick_ambient ) != 0 );
    }

    brick_state& volume_state::place( u32 brick, bool& added )
    {
        const auto [ it, inserted ] = active.try_emplace( brick );
        added = inserted;
        if( inserted )
        {
            it->second.index = brick;
            it->second.inside = shape.inside_mask( brick );
        }
        return it->second;
    }
}
