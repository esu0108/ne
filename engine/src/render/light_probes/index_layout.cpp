#include "render/light_probes/index_layout.h"

#include "ne/core/log.h"
#include "ne/core/math.h"

#include <cstring>

namespace ne::render::light_probe_detail
{
    namespace
    {
        // ワールドの格子(ボリュームを囲む範囲を grid_cells で割る)。セルに 4 つまでのボリュームの番号(8 ビットずつ。空きは 0xFF)
        struct world_grid
        {
            shader::light_probe_header header = {};
            std::vector<u32> cells;
            bool overflow = false;
        };

        world_grid build_grid( std::span<const volume_state> volumes, float pad, u32 limit )
        {
            world_grid out;
            std::optional<light_probe_bounds> all;
            std::vector<light_probe_bounds> boxes;
            for( const volume_state& v : volumes )
            {
                light_probe_bounds box = v.shape.bounds();
                box.min -= pad;
                box.max += pad;
                boxes.push_back( box );
                merge( all, box );
            }
            if( !all )
            {
                return out;
            }
            const glm::vec3 extent = all->max - all->min;
            const float cell = std::max( std::max( { extent.x, extent.y, extent.z } ) / static_cast<float>( limit ), 1e-3f );
            glm::uvec3 counts;
            for( int axis = 0; axis < 3; ++axis )
            {
                counts[ axis ] = static_cast<u32>( std::clamp( std::ceil( extent[ axis ] / cell ), 1.0f, static_cast<float>( limit ) ) );
            }
            out.header.grid_origin = all->min;
            out.header.grid_inverse_cell = 1.0f / cell;
            out.header.grid_counts = counts;
            out.cells.assign( product( counts ), 0xFFFFFFFFu );
            const auto cell_of = [ & ]( glm::vec3 p ) {
                return glm::uvec3( glm::clamp( glm::floor( ( p - all->min ) / cell ), glm::vec3( 0.0f ), glm::vec3( counts - 1u ) ) );
            };
            for( u32 vi = 0; vi < boxes.size(); ++vi )
            {
                const glm::uvec3 first = cell_of( boxes[ vi ].min );
                const glm::uvec3 last = cell_of( boxes[ vi ].max );
                for( u32 z = first.z; z <= last.z; ++z )
                {
                    for( u32 y = first.y; y <= last.y; ++y )
                    {
                        for( u32 x = first.x; x <= last.x; ++x )
                        {
                            u32& entry = out.cells[ x + counts.x * ( y + counts.y * z ) ];
                            u32 k = 0;
                            while( k < shader::light_probe_grid_entries && ( ( entry >> ( 8 * k ) ) & 0xFFu ) != 0xFFu )
                            {
                                ++k;
                            }
                            if( k == shader::light_probe_grid_entries )
                            {
                                out.overflow = true;
                                continue;
                            }
                            entry = ( entry & ~( 0xFFu << ( 8 * k ) ) ) | ( vi << ( 8 * k ) );
                        }
                    }
                }
            }
            return out;
        }

        template <class T>
        void copy_to( std::vector<std::byte>& bytes, std::size_t offset, const T& value )
        {
            std::memcpy( bytes.data() + offset, &value, sizeof( T ) );
        }
    }

    void index_layout::begin_frame( const light_probe_settings& settings )
    {
        m_writes.clear();
        m_rewrite = false;
        if( m_normal_bias != settings.normal_bias || m_view_bias != settings.view_bias )
        {
            m_dirty = true;
        }
    }

    void index_layout::build( std::span<volume_state> volumes, u32 slot_count, const light_probe_settings& settings )
    {
        using shader::light_probe_header;
        using shader::light_probe_slot;
        constexpr u32 ambient_bytes = sizeof( shader::light_probe_ambient );
        const u32 count = static_cast<u32>( volumes.size() );
        u32 offset = static_cast<u32>( sizeof( light_probe_header ) + count * sizeof( shader::light_probe_volume ) );
        m_slots_offset = offset;
        offset += slot_count * static_cast<u32>( sizeof( light_probe_slot ) );

        // ボリュームの境界を、読む位置のずれの分だけ広げて囲む
        world_grid grid = build_grid( volumes, settings.normal_bias + settings.view_bias + 1e-3f, grid_cells );
        if( grid.overflow && !m_overflow_warned )
        {
            m_overflow_warned = true;
            log_warning( "ライトプローブのボリュームが 1 か所に {} 個より多く重なっています(多い分は使いません)", shader::light_probe_grid_entries );
        }
        light_probe_header& header = grid.header;
        header.volume_count = count;
        header.slot_count = slot_count;
        header.slots_offset = m_slots_offset;
        header.grid_offset = offset;
        offset += static_cast<u32>( grid.cells.size() * 4 );
        for( volume_state& v : volumes )
        {
            v.table_offset = offset;
            offset += v.shape.brick_count() * 4;
            v.ambient_offset = offset;
            offset += v.shape.brick_count() * ambient_bytes;
        }

        m_bytes.assign( offset, std::byte{ 0 } );
        m_rewrite = true;
        m_writes.clear();
        copy_to( m_bytes, 0, header );
        for( u32 vi = 0; vi < count; ++vi )
        {
            const volume_state& v = volumes[ vi ];
            const glm::mat4 to_world = unit_to_world( v.shape.world, v.shape.size );
            shader::light_probe_volume out = {};
            out.world_to_unit = math::to_affine_rows( glm::inverse( to_world ) );
            out.unit_to_world = math::to_affine_rows( to_world );
            out.counts = v.shape.counts;
            out.table_offset = v.table_offset;
            out.normal_bias = settings.normal_bias;
            out.view_bias = settings.view_bias;
            out.ambient_offset = v.ambient_offset;
            copy_to( m_bytes, sizeof( header ) + vi * sizeof( out ), out );
        }
        for( u32 slot = 0; slot < slot_count; ++slot )
        {
            copy_to( m_bytes, m_slots_offset + slot * sizeof( light_probe_slot ),
                     light_probe_slot{ .volume = shader::light_probe_empty_slot, .brick = 0, .fade = 0.0f, .padding0 = 0 } );
        }
        if( !grid.cells.empty() )
        {
            std::memcpy( m_bytes.data() + header.grid_offset, grid.cells.data(), grid.cells.size() * 4 );
        }
        for( u32 vi = 0; vi < count; ++vi )
        {
            const volume_state& v = volumes[ vi ];
            for( const auto& [ brick, b ] : v.active )
            {
                copy_to( m_bytes, m_slots_offset + b.residency.slot * sizeof( light_probe_slot ),
                         light_probe_slot{ .volume = vi, .brick = brick, .fade = b.residency.fade, .padding0 = 0 } );
            }
            for( u32 brick = 0; brick < v.shape.brick_count(); ++brick )
            {
                copy_to( m_bytes, v.table_offset + brick * 4, table_entry( v, brick ) );
            }
            if( const light_probe_data* data = v.index.get() )
            {
                for( const lpf::brick_entry& e : data->bricks )
                {
                    if( ( e.flags & lpf::brick_ambient ) != 0 && e.index < v.shape.brick_count() )
                    {
                        std::memcpy( m_bytes.data() + v.ambient_offset + e.index * ambient_bytes, e.ambient, sizeof( e.ambient ) );
                    }
                }
            }
            for( const auto& [ brick, ambient ] : v.ambient_override )
            {
                copy_to( m_bytes, v.ambient_offset + brick * ambient_bytes, ambient );
            }
        }
        m_normal_bias = settings.normal_bias;
        m_view_bias = settings.view_bias;
        m_dirty = false;
    }

    template <class T>
    void index_layout::put( u32 offset, const T& value )
    {
        std::memcpy( m_bytes.data() + offset, &value, sizeof( T ) );
        if( !m_rewrite )
        {
            m_writes.push_back( { offset, static_cast<u32>( sizeof( T ) ) } );
        }
    }

    void index_layout::write_slot( u32 slot, u32 volume, u32 brick, float fade )
    {
        if( m_dirty )
        {
            return;   // このフレームに作り直す
        }
        put( m_slots_offset + slot * static_cast<u32>( sizeof( shader::light_probe_slot ) ),
             shader::light_probe_slot{ .volume = volume, .brick = brick, .fade = fade, .padding0 = 0 } );
    }

    void index_layout::clear_slot( u32 slot )
    {
        write_slot( slot, shader::light_probe_empty_slot, 0, 0.0f );
    }

    void index_layout::write_table( const volume_state& v, u32 brick )
    {
        if( m_dirty )
        {
            return;
        }
        put( v.table_offset + brick * 4, table_entry( v, brick ) );
    }

    void index_layout::write_ambient( const volume_state& v, u32 brick, const shader::light_probe_ambient& ambient )
    {
        if( m_dirty )
        {
            return;
        }
        put( v.ambient_offset + brick * static_cast<u32>( sizeof( shader::light_probe_ambient ) ), ambient );
        write_table( v, brick );
    }

    u32 index_layout::table_entry( const volume_state& v, u32 brick ) noexcept
    {
        u32 value = no_slot;
        if( const auto it = v.active.find( brick ); it != v.active.end() && it->second.ready() )
        {
            value = it->second.residency.slot;
        }
        if( v.has_ambient( brick ) )
        {
            value |= shader::light_probe_ambient_bit;
        }
        return value;
    }

    void index_layout::finish()
    {
        if( m_rewrite )
        {
            m_writes.clear();
            return;
        }
        std::ranges::sort( m_writes, {}, &light_probe_index_write::offset );
        std::vector<light_probe_index_write> merged;
        for( const light_probe_index_write& w : m_writes )
        {
            if( !merged.empty() && w.offset <= merged.back().offset + merged.back().size )
            {
                merged.back().size = std::max( merged.back().size, w.offset + w.size - merged.back().offset );
            }
            else
            {
                merged.push_back( w );
            }
        }
        m_writes = std::move( merged );
    }
}
