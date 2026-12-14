// FBX のメッシュを mesh_data に足す

#include "fbx_mesh_reader.h"

#include "fbx_util.h"

#include "ne/core/hash.h"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_map>

namespace ne::cook::fbx
{
    namespace mf = asset::mesh_format;

    namespace
    {
        // 面の角(ufbx の index)の属性の番号の組。同じ組の角は同じ頂点にする
        struct corner_key
        {
            std::array<u32, 6> ids;   // 位置、法線、UV、接線、従法線、2 つ目の UV
            bool operator==( const corner_key& ) const noexcept = default;
        };
        struct corner_hash
        {
            std::size_t operator()( const corner_key& key ) const noexcept
            {
                fnv1a64 h;
                for( const u32 id : key.ids )
                {
                    h.update( static_cast<u64>( id ) );
                }
                return static_cast<std::size_t>( h.value() );
            }
        };

        template<typename attribute>
        u32 index_or_none( const attribute& a, std::size_t corner ) noexcept
        {
            return a.exists ? a.indices.data[ corner ] : UFBX_NO_INDEX;
        }

        // 2 つ目の UV(ライトマップ用。無ければ nullptr)
        const ufbx_vertex_vec2* second_uv( const ufbx_mesh& mesh ) noexcept
        {
            return mesh.uv_sets.count > 1 && mesh.uv_sets.data[ 1 ].vertex_uv.exists ? &mesh.uv_sets.data[ 1 ].vertex_uv : nullptr;
        }

        corner_key key_of( const ufbx_mesh& mesh, u32 corner ) noexcept
        {
            const ufbx_vertex_vec2* uv2 = second_uv( mesh );
            return { { index_or_none( mesh.vertex_position, corner ), index_or_none( mesh.vertex_normal, corner ), index_or_none( mesh.vertex_uv, corner ),
                       index_or_none( mesh.vertex_tangent, corner ), index_or_none( mesh.vertex_bitangent, corner ),
                       uv2 != nullptr ? uv2->indices.data[ corner ] : UFBX_NO_INDEX } };
        }
    }

    void mesh_reader::add_mesh( const ufbx_node& node, const ufbx_mesh& source, const mesh_placement& place, const ufbx_skin_deformer* skin )
    {
        const std::string name = source.name.length > 0 ? std::string( view( source.name ) )
                                 : node.name.length > 0 ? std::string( view( node.name ) )
                                                        : std::format( "mesh{}", source.typed_id );
        const std::vector<shape_target> targets = add_morph_targets( source, name );
        for( std::size_t p = 0; p < source.material_parts.count; ++p )
        {
            const ufbx_mesh_part& part = source.material_parts.data[ p ];
            if( part.num_triangles > 0 )
            {
                add_part( node, source, part, place, skin, targets );
            }
        }
        skipped_faces += static_cast<u32>( source.num_point_faces + source.num_line_faces );
    }

    std::vector<mesh_reader::shape_target> mesh_reader::add_morph_targets( const ufbx_mesh& source, const std::string& name )
    {
        std::vector<shape_target> targets;
        for( std::size_t d = 0; d < source.blend_deformers.count; ++d )
        {
            const ufbx_blend_deformer& deformer = *source.blend_deformers.data[ d ];
            for( std::size_t c = 0; c < deformer.channels.count; ++c )
            {
                const ufbx_blend_channel& channel = *deformer.channels.data[ c ];
                if( channel.target_shape == nullptr )
                {
                    continue;
                }
                mesh_data::morph_target t;
                t.name = name + "." + std::string( view( channel.name ) );
                t.default_weight = static_cast<float>( channel.weight );
                t.deltas.resize( mesh.vertex_count(), mesh_data::morph_vertex{} );
                const u32 index = static_cast<u32>( mesh.morphs.size() );
                morph_channels.push_back( { &channel, index, t.default_weight } );
                mesh.morphs.push_back( std::move( t ) );
                targets.push_back( { channel.target_shape, index } );
            }
        }
        return targets;
    }

    void mesh_reader::add_part( const ufbx_node& node, const ufbx_mesh& source, const ufbx_mesh_part& part, const mesh_placement& place, const ufbx_skin_deformer* skin,
                                const std::vector<shape_target>& targets )
    {
        const u32 first_vertex = mesh.vertex_count();
        const u32 first_index = static_cast<u32>( mesh.indices.size() );
        const bool has_tangents = source.vertex_tangent.exists && source.vertex_bitangent.exists;
        std::unordered_map<corner_key, u32, corner_hash> vertices;
        std::vector<u32> logical;   // 足した頂点ごとの ufbx の頂点(スキンとブレンドシェイプが指す)
        std::vector<u32> triangles( source.max_face_triangles * 3 );
        for( std::size_t f = 0; f < part.face_indices.count; ++f )
        {
            const ufbx_face face = source.faces.data[ part.face_indices.data[ f ] ];
            const u32 count = ufbx_triangulate_face( triangles.data(), triangles.size(), &source, face ) * 3;
            for( u32 k = 0; k < count; k += 3 )
            {
                u32 ids[ 3 ];
                for( u32 c = 0; c < 3; ++c )
                {
                    const u32 corner = triangles[ k + c ];
                    const auto [ it, added ] = vertices.try_emplace( key_of( source, corner ), mesh.vertex_count() );
                    if( added )
                    {
                        add_vertex( source, corner, place, has_tangents );
                        logical.push_back( source.vertex_indices.data[ corner ] );
                    }
                    ids[ c ] = it->second;
                }
                if( place.flip_winding )
                {
                    std::swap( ids[ 1 ], ids[ 2 ] );
                }
                mesh.indices.insert( mesh.indices.end(), std::begin( ids ), std::end( ids ) );
            }
        }
        const u32 vertex_count = mesh.vertex_count() - first_vertex;
        const u32 index_count = static_cast<u32>( mesh.indices.size() ) - first_index;
        if( skin != nullptr )
        {
            add_skin( *skin, logical );
        }
        add_morph_deltas( targets, logical, first_vertex, place );
        if( !has_tangents )
        {
            compute_tangents( mesh, first_vertex, vertex_count, first_index, index_count );
        }
        if( index_count > 0 )
        {
            mesh.parts.push_back( { first_index, index_count, material_for( node, source, part.index ) } );
        }
    }

    void mesh_reader::add_vertex( const ufbx_mesh& source, u32 corner, const mesh_placement& place, bool has_tangents )
    {
        const glm::vec3 p = glm::vec3( place.world * glm::vec4( to_glm( ufbx_get_vertex_vec3( &source.vertex_position, corner ) ), 1.0f ) );
        mesh.positions.insert( mesh.positions.end(), { p.x, p.y, p.z } );

        mf::vertex_attributes a = {};
        glm::vec3 n = glm::vec3( 0.0f, 1.0f, 0.0f );
        if( source.vertex_normal.exists )
        {
            n = place.normal_matrix * to_glm( ufbx_get_vertex_vec3( &source.vertex_normal, corner ) );
            const float length = glm::length( n );
            n = length > 1e-20f ? n / length : glm::vec3( 0.0f, 1.0f, 0.0f );
        }
        a.normal[ 0 ] = n.x;
        a.normal[ 1 ] = n.y;
        a.normal[ 2 ] = n.z;
        if( source.vertex_uv.exists )
        {
            const ufbx_vec2 uv = ufbx_get_vertex_vec2( &source.vertex_uv, corner );
            a.uv[ 0 ] = static_cast<float>( uv.x );
            a.uv[ 1 ] = 1.0f - static_cast<float>( uv.y );   // FBX は左下が原点
        }
        a.tangent[ 3 ] = 1.0f;
        if( has_tangents )
        {
            // 従法線は FBX の V の向き。V を反転したので、エンジンの V の向きは従法線の逆
            const glm::vec3 t = orthogonal_tangent( place.linear * to_glm( ufbx_get_vertex_vec3( &source.vertex_tangent, corner ) ), n );
            const glm::vec3 b = place.linear * to_glm( ufbx_get_vertex_vec3( &source.vertex_bitangent, corner ) );
            a.tangent[ 0 ] = t.x;
            a.tangent[ 1 ] = t.y;
            a.tangent[ 2 ] = t.z;
            a.tangent[ 3 ] = glm::dot( glm::cross( n, t ), -b ) < 0.0f ? -1.0f : 1.0f;
        }
        mesh.attributes.push_back( a );
        add_lightmap_uv( source, corner );
    }

    // 2 つ目の UV。どれかのメッシュにあれば、無いメッシュの頂点は 0 にする
    void mesh_reader::add_lightmap_uv( const ufbx_mesh& source, u32 corner )
    {
        const ufbx_vertex_vec2* uv2 = second_uv( source );
        if( uv2 == nullptr && mesh.lightmap_uvs.empty() )
        {
            return;
        }
        mesh.lightmap_uvs.resize( static_cast<std::size_t>( mesh.vertex_count() - 1 ) * 2, 0.0f );
        const ufbx_vec2 uv = uv2 != nullptr ? ufbx_get_vertex_vec2( uv2, corner ) : ufbx_vec2{};
        mesh.lightmap_uvs.push_back( static_cast<float>( uv.x ) );
        mesh.lightmap_uvs.push_back( uv2 != nullptr ? 1.0f - static_cast<float>( uv.y ) : 0.0f );   // FBX は左下が原点
    }

    void mesh_reader::add_skin( const ufbx_skin_deformer& skin, const std::vector<u32>& logical )
    {
        const std::vector<u32>& clusters = ( *palette )[ skin.typed_id ];
        std::vector<joint_weight> influences;
        for( const u32 v : logical )
        {
            influences.clear();
            if( v < skin.vertices.count )
            {
                const ufbx_skin_vertex& sv = skin.vertices.data[ v ];
                for( u32 w = 0; w < sv.num_weights; ++w )
                {
                    const ufbx_skin_weight& weight = skin.weights.data[ sv.weight_begin + w ];
                    // 範囲外のクラスターはジョイントの数(pack_skin が範囲外として数える)
                    const u32 joint = weight.cluster_index < clusters.size() ? clusters[ weight.cluster_index ] : skin_joint_count;
                    influences.push_back( { joint, static_cast<float>( weight.weight ) } );
                }
            }
            unweighted_vertices += influences.empty() ? 1u : 0u;
            mesh.skin.push_back( pack_skin( influences, skin_joint_count, invalid_joints ) );
        }
    }

    void mesh_reader::add_morph_deltas( const std::vector<shape_target>& targets, const std::vector<u32>& logical, u32 first_vertex, const mesh_placement& place )
    {
        for( mesh_data::morph_target& t : mesh.morphs )
        {
            t.deltas.resize( mesh.vertex_count(), mesh_data::morph_vertex{} );
        }
        for( const shape_target& t : targets )
        {
            std::vector<mesh_data::morph_vertex>& deltas = mesh.morphs[ t.index ].deltas;
            for( std::size_t i = 0; i < logical.size(); ++i )
            {
                const u32 offset = ufbx_get_blend_shape_offset_index( t.shape, logical[ i ] );
                if( offset == UFBX_NO_INDEX )
                {
                    continue;
                }
                mesh_data::morph_vertex& out = deltas[ first_vertex + i ];
                const glm::vec3 dp = place.linear * to_glm( t.shape->position_offsets.data[ offset ] );
                std::copy_n( &dp.x, 3, out.position );
                if( offset < t.shape->normal_offsets.count )
                {
                    const glm::vec3 dn = place.normal_matrix * to_glm( t.shape->normal_offsets.data[ offset ] );
                    std::copy_n( &dn.x, 3, out.normal );
                }
            }
        }
    }

    // ノードごとのマテリアル(インスタンスで違ってよい)、無ければメッシュのもの、どちらも無ければ既定のマテリアル
    u32 mesh_reader::material_for( const ufbx_node& node, const ufbx_mesh& source, u32 part_material )
    {
        const ufbx_material* material = part_material < node.materials.count     ? node.materials.data[ part_material ]
                                        : part_material < source.materials.count ? source.materials.data[ part_material ]
                                                                                 : nullptr;
        if( material != nullptr && material->typed_id < material_remap.size() )
        {
            return material_remap[ material->typed_id ];
        }
        return default_material_slot( mesh, default_material_index );
    }
}
