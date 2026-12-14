// 読み込み側(glTF・FBX)が共有する処理

#include "model_import_util.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ne::cook
{
    namespace mf = asset::mesh_format;
    namespace matf = asset::material_format;

    namespace
    {
        glm::vec3 get_position( const mesh_data& mesh, u32 v )
        {
            return { mesh.positions[ v * 3 + 0 ], mesh.positions[ v * 3 + 1 ], mesh.positions[ v * 3 + 2 ] };
        }
    }

    matf::material default_material()
    {
        matf::material m = {};
        m.base_color[ 0 ] = m.base_color[ 1 ] = m.base_color[ 2 ] = m.base_color[ 3 ] = 1.0f;
        m.metallic = 0.0f;
        m.roughness = 0.5f;
        m.alpha_cutoff = 0.5f;
        m.alpha = matf::alpha_mode::opaque;
        m.flags = 0;
        m.normal_scale = 1.0f;
        m.occlusion_strength = 1.0f;
        return m;
    }

    u32 default_material_slot( mesh_data& mesh, std::optional<u32>& slot )
    {
        if( !slot )
        {
            slot = static_cast<u32>( mesh.material_count() );
            mesh.material_sources.push_back( -1 );
        }
        return *slot;
    }

    void merge_parts_by_material( mesh_data& mesh )
    {
        std::vector<u32> order;   // マテリアルの番号(最初に使った順)
        for( const mesh_data::part& part : mesh.parts )
        {
            if( std::ranges::find( order, part.material_index ) == order.end() )
            {
                order.push_back( part.material_index );
            }
        }
        if( order.size() == mesh.parts.size() )
        {
            return;   // まとめるものが無い
        }
        std::vector<u32> indices;
        indices.reserve( mesh.indices.size() );
        std::vector<mesh_data::part> parts;
        for( const u32 material : order )
        {
            const u32 offset = static_cast<u32>( indices.size() );
            for( const mesh_data::part& part : mesh.parts )
            {
                if( part.material_index == material )
                {
                    indices.insert( indices.end(), mesh.indices.begin() + part.index_offset, mesh.indices.begin() + part.index_offset + part.index_count );
                }
            }
            parts.push_back( { .index_offset = offset, .index_count = static_cast<u32>( indices.size() ) - offset, .material_index = material } );
        }
        mesh.indices = std::move( indices );
        mesh.parts = std::move( parts );
    }

    void keep_used_materials( mesh_data& mesh )
    {
        std::vector<i32> remap( mesh.material_count(), -1 );
        std::vector<i32> sources;
        for( mesh_data::part& part : mesh.parts )
        {
            i32& to = remap[ part.material_index ];
            if( to < 0 )
            {
                to = static_cast<i32>( sources.size() );
                sources.push_back( mesh.material_source( part.material_index ) );
            }
            part.material_index = static_cast<u32>( to );
        }
        mesh.material_sources = std::move( sources );
    }

    void compute_normals( mesh_data& mesh, u32 first_vertex, u32 vertex_count, u32 first_index, u32 index_count )
    {
        std::vector<glm::vec3> sums( vertex_count, glm::vec3( 0.0f ) );
        for( u32 i = 0; i + 2 < index_count; i += 3 )
        {
            const u32 a = mesh.indices[ first_index + i + 0 ];
            const u32 b = mesh.indices[ first_index + i + 1 ];
            const u32 c = mesh.indices[ first_index + i + 2 ];
            const glm::vec3 face = glm::cross( get_position( mesh, b ) - get_position( mesh, a ), get_position( mesh, c ) - get_position( mesh, a ) );
            sums[ a - first_vertex ] += face;
            sums[ b - first_vertex ] += face;
            sums[ c - first_vertex ] += face;
        }
        for( u32 v = 0; v < vertex_count; ++v )
        {
            const float length = glm::length( sums[ v ] );
            const glm::vec3 n = length > 1e-20f ? sums[ v ] / length : glm::vec3( 0.0f, 1.0f, 0.0f );
            auto& attr = mesh.attributes[ first_vertex + v ];
            attr.normal[ 0 ] = n.x;
            attr.normal[ 1 ] = n.y;
            attr.normal[ 2 ] = n.z;
        }
    }

    glm::vec3 orthogonal_tangent( const glm::vec3& tangent, const glm::vec3& normal )
    {
        const glm::vec3 along = tangent - normal * glm::dot( normal, tangent );
        const float length = glm::length( along );
        return length > 1e-12f ? along / length : glm::vec3( 1.0f, 0.0f, 0.0f );
    }

    void compute_tangents( mesh_data& mesh, u32 first_vertex, u32 vertex_count, u32 first_index, u32 index_count )
    {
        std::vector<glm::vec3> tan1( vertex_count, glm::vec3( 0.0f ) );
        std::vector<glm::vec3> tan2( vertex_count, glm::vec3( 0.0f ) );

        for( u32 i = 0; i + 2 < index_count; i += 3 )
        {
            const u32 ids[ 3 ] = { mesh.indices[ first_index + i ], mesh.indices[ first_index + i + 1 ], mesh.indices[ first_index + i + 2 ] };
            const glm::vec3 p0 = get_position( mesh, ids[ 0 ] );
            const glm::vec3 p1 = get_position( mesh, ids[ 1 ] );
            const glm::vec3 p2 = get_position( mesh, ids[ 2 ] );
            const auto& a0 = mesh.attributes[ ids[ 0 ] ];
            const auto& a1 = mesh.attributes[ ids[ 1 ] ];
            const auto& a2 = mesh.attributes[ ids[ 2 ] ];

            const glm::vec3 e1 = p1 - p0;
            const glm::vec3 e2 = p2 - p0;
            const float s1 = a1.uv[ 0 ] - a0.uv[ 0 ];
            const float t1 = a1.uv[ 1 ] - a0.uv[ 1 ];
            const float s2 = a2.uv[ 0 ] - a0.uv[ 0 ];
            const float t2 = a2.uv[ 1 ] - a0.uv[ 1 ];
            const float det = s1 * t2 - s2 * t1;
            if( std::fabs( det ) < 1e-20f )
            {
                continue;
            }
            const float r = 1.0f / det;
            const glm::vec3 sdir = ( e1 * t2 - e2 * t1 ) * r;
            const glm::vec3 tdir = ( e2 * s1 - e1 * s2 ) * r;
            for( u32 id : ids )
            {
                tan1[ id - first_vertex ] += sdir;
                tan2[ id - first_vertex ] += tdir;
            }
        }

        for( u32 v = 0; v < vertex_count; ++v )
        {
            auto& attr = mesh.attributes[ first_vertex + v ];
            const glm::vec3 n( attr.normal[ 0 ], attr.normal[ 1 ], attr.normal[ 2 ] );
            glm::vec3 t = tan1[ v ] - n * glm::dot( n, tan1[ v ] );
            float w = 1.0f;
            if( glm::length( t ) > 1e-12f )
            {
                t = glm::normalize( t );
                w = glm::dot( glm::cross( n, t ), tan2[ v ] ) < 0.0f ? -1.0f : 1.0f;
            }
            else
            {
                const glm::vec3 axis = std::fabs( n.y ) < 0.999f ? glm::vec3( 0, 1, 0 ) : glm::vec3( 1, 0, 0 );
                t = glm::normalize( glm::cross( axis, n ) );
            }
            attr.tangent[ 0 ] = t.x;
            attr.tangent[ 1 ] = t.y;
            attr.tangent[ 2 ] = t.z;
            attr.tangent[ 3 ] = w;
        }
    }

    mf::skin_vertex pack_skin( std::span<const joint_weight> influences, u32 joint_count, u32& invalid )
    {
        std::vector<joint_weight> valid;
        valid.reserve( influences.size() );
        for( const joint_weight& influence : influences )
        {
            if( !( influence.weight > 0.0f ) )
            {
                continue;
            }
            if( influence.joint >= joint_count )
            {
                ++invalid;
                continue;
            }
            valid.push_back( influence );
        }
        // 大きい順(同じ重みは元の順)の先頭 4 つ
        std::stable_sort( valid.begin(), valid.end(), []( const joint_weight& a, const joint_weight& b ) { return a.weight > b.weight; } );
        valid.resize( std::min<std::size_t>( valid.size(), mf::skin_influences ) );

        mf::skin_vertex v = {};
        float total = 0.0f;
        for( const joint_weight& influence : valid )
        {
            total += influence.weight;
        }
        if( valid.empty() || total <= 0.0f )
        {
            v.weights[ 0 ] = 65535;   // 重みが無い: 最初のジョイントに付ける
            return v;
        }
        // 2 番目からは切り捨て、残りを最大の重みにする(合計がちょうど 65535 で、大きい順が崩れない)
        u32 rest = 0;
        for( std::size_t i = 0; i < valid.size(); ++i )
        {
            v.joints[ i ] = static_cast<u16>( valid[ i ].joint );
            if( i > 0 )
            {
                v.weights[ i ] = static_cast<u16>( std::floor( valid[ i ].weight / total * 65535.0f ) );
                rest += v.weights[ i ];
            }
        }
        v.weights[ 0 ] = static_cast<u16>( 65535 - rest );
        return v;
    }

    i32 texture_for( std::vector<model_materials::texture_ref>& textures, asset::texture_format::usage usage, i32 image_index, i32 occlusion_image )
    {
        if( image_index < 0 && occlusion_image < 0 )
        {
            return -1;
        }
        for( std::size_t i = 0; i < textures.size(); ++i )
        {
            const model_materials::texture_ref& t = textures[ i ];
            if( t.usage == usage && t.image == image_index && t.occlusion_image == occlusion_image )
            {
                return static_cast<i32>( i );
            }
        }
        textures.push_back( { usage, image_index, occlusion_image } );
        return static_cast<i32>( textures.size() - 1 );
    }

    u32 resampled_frame_count( float duration, float rate ) noexcept
    {
        return std::max( 2u, static_cast<u32>( std::ceil( duration * rate - 1e-3f ) ) + 1u );
    }

    void align_hemisphere( const float* previous, float* q ) noexcept
    {
        if( previous[ 0 ] * q[ 0 ] + previous[ 1 ] * q[ 1 ] + previous[ 2 ] * q[ 2 ] + previous[ 3 ] * q[ 3 ] < 0.0f )
        {
            for( u32 i = 0; i < 4; ++i )
            {
                q[ i ] = -q[ i ];
            }
        }
    }

    void warn_skipped( const std::filesystem::path& path, u32 count, std::string_view what, std::string_view note )
    {
        if( count > 0 )
        {
            log_warning( "{}: {}を {} 個読み飛ばしました{}", path_to_generic_utf8( path ), what, count, note );
        }
    }

    void warn_found( const std::filesystem::path& path, u32 count, std::string_view what, std::string_view note )
    {
        if( count > 0 )
        {
            log_warning( "{}: {}が {} 個あります{}", path_to_generic_utf8( path ), what, count, note );
        }
    }
}
