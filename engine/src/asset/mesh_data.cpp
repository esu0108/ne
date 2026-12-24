#include "ne/asset/mesh_data.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <limits>
#include <span>

namespace ne::asset
{
    namespace
    {
        namespace mf = mesh_format;

        // indices の頂点を囲む AABB と、その真ん中を中心にした境界球
        mf::bounds bounds_of( const mesh_data& data, std::span<const u32> indices )
        {
            glm::vec3 low( std::numeric_limits<float>::max() );
            glm::vec3 high( std::numeric_limits<float>::lowest() );
            for( const u32 i : indices )
            {
                low = glm::min( low, data.positions[ i ] );
                high = glm::max( high, data.positions[ i ] );
            }
            const glm::vec3 center = ( low + high ) * 0.5f;
            float radius = 0.0f;
            for( const u32 i : indices )
            {
                radius = std::max( radius, glm::length( data.positions[ i ] - center ) );
            }
            return { .center = { center.x, center.y, center.z },
                     .radius = radius,
                     .aabb_min = { low.x, low.y, low.z },
                     .padding0 = 0.0f,
                     .aabb_max = { high.x, high.y, high.z },
                     .padding1 = 0.0f };
        }
    }

    u32 mesh_data::add_slot( std::string name, const guid& material )
    {
        slots.push_back( { .name = std::move( name ), .material = material, .indices = {} } );
        return static_cast<u32>( slots.size() - 1 );
    }

    bool mesh_data::empty() const noexcept
    {
        return std::ranges::all_of( slots, []( const slot& s ) { return s.indices.empty(); } );
    }

    std::vector<std::byte> write_mesh( const mesh_data& data, const guid& id )
    {
        NE_ASSERT( !data.empty() && data.attributes.size() == data.positions.size() );
        std::vector<u32> indices;
        std::vector<mf::submesh> submeshes;
        std::vector<mf::material_slot> material_slots;
        std::string names;
        for( const mesh_data::slot& s : data.slots )
        {
            const u32 slot = static_cast<u32>( material_slots.size() );
            material_slots.push_back( { .material = s.material, .name_offset = static_cast<u32>( names.size() ), .name_length = static_cast<u32>( s.name.size() ) } );
            names += s.name;
            if( s.indices.empty() )
            {
                continue;
            }
            submeshes.push_back( { .index_offset = static_cast<u32>( indices.size() ),
                                   .index_count = static_cast<u32>( s.indices.size() ),
                                   .material_index = slot,
                                   .padding = 0,
                                   .submesh_bounds = bounds_of( data, s.indices ) } );
            indices.insert( indices.end(), s.indices.begin(), s.indices.end() );
        }
        const mf::mesh_info info{ .vertex_count = static_cast<u32>( data.positions.size() ),
                                  .index_count = static_cast<u32>( indices.size() ),
                                  .submesh_count = static_cast<u32>( submeshes.size() ),
                                  .material_count = static_cast<u32>( material_slots.size() ),
                                  .mesh_bounds = bounds_of( data, indices ) };

        chunk_file::writer writer;
        writer.add_value( mf::chunk_info, info );
        writer.add( mf::chunk_positions, data.positions );
        writer.add( mf::chunk_attributes, data.attributes );
        writer.add( mf::chunk_indices, indices );
        writer.add( mf::chunk_submeshes, submeshes );
        writer.add( mf::chunk_material_slots, material_slots );
        writer.add( mf::chunk_material_names, std::span<const char>( names ) );
        return writer.finish( mf::magic, mf::version, id );
    }
}
