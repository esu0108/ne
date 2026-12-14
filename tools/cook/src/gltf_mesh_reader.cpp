// glTF のメッシュを mesh_data に足す

#include "gltf_mesh_reader.h"

#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>

#include <algorithm>
#include <format>

namespace ne::cook::gltf
{
    namespace mf = asset::mesh_format;

    bool is_drawable( const fastgltf::Primitive& primitive )
    {
        return primitive.type == fastgltf::PrimitiveType::Triangles && primitive.findAttribute( "POSITION" ) != primitive.attributes.end();
    }

    bool is_drawable( const fastgltf::Mesh& mesh )
    {
        return std::ranges::any_of( mesh.primitives, []( const fastgltf::Primitive& primitive ) { return is_drawable( primitive ); } );
    }

    u32 mesh_reader::material_for( const fastgltf::Primitive& primitive )
    {
        if( primitive.materialIndex && *primitive.materialIndex < material_remap.size() )
        {
            return material_remap[ *primitive.materialIndex ];
        }
        return default_material_slot( mesh, default_material_index );
    }

    // skinned: スキンのあるメッシュ(world は単位行列。頂点はバインドポーズのメッシュ空間)
    void mesh_reader::add_skin( const fastgltf::Primitive& primitive, u32 first_vertex, u32 vertex_count )
    {
        mf::skin_vertex rigid = {};
        rigid.weights[ 0 ] = 65535;
        mesh.skin.resize( first_vertex + vertex_count, rigid );
        const auto joints_it = primitive.findAttribute( "JOINTS_0" );
        const auto weights_it = primitive.findAttribute( "WEIGHTS_0" );
        if( joints_it == primitive.attributes.end() || weights_it == primitive.attributes.end() )
        {
            ++unweighted_primitives;
            return;
        }
        std::vector<glm::u16vec4> joints( vertex_count, glm::u16vec4( 0 ) );
        fastgltf::iterateAccessorWithIndex<glm::u16vec4>( asset, asset.accessors[ joints_it->accessorIndex ],
                                                          [ & ]( glm::u16vec4 j, std::size_t i ) { joints[ i ] = j; } );
        fastgltf::iterateAccessorWithIndex<glm::vec4>( asset, asset.accessors[ weights_it->accessorIndex ], [ & ]( glm::vec4 w, std::size_t i ) {
            const glm::u16vec4& j = joints[ i ];
            const joint_weight influences[] = { { j.x, w.x }, { j.y, w.y }, { j.z, w.z }, { j.w, w.w } };
            mesh.skin[ first_vertex + i ] = pack_skin( influences, skin_joint_count, invalid_joints );
        } );
    }

    // ブレンドシェイプのターゲットを足し、その最初の番号を返す(ノードごと。同じメッシュを別のノードで使えば別のターゲット)
    u32 mesh_reader::add_morph_targets( const fastgltf::Mesh& source, std::size_t mesh_index, const fastgltf::Node* node )
    {
        std::size_t count = source.weights.size();
        for( const fastgltf::Primitive& primitive : source.primitives )
        {
            count = std::max( count, primitive.targets.size() );
        }
        const u32 first = static_cast<u32>( mesh.morphs.size() );
        const std::string prefix = source.name.empty() ? std::format( "mesh{}", mesh_index ) : std::string( source.name );
        const std::vector<std::string>* names = mesh_index < target_names.size() ? &target_names[ mesh_index ] : nullptr;
        for( std::size_t t = 0; t < count; ++t )
        {
            mesh_data::morph_target target;
            const bool named = names && t < names->size() && !( *names )[ t ].empty();
            target.name = prefix + "." + ( named ? ( *names )[ t ] : std::to_string( t ) );
            // 既定の重み: ノードの weights、無ければメッシュの weights
            if( node && t < node->weights.size() )
            {
                target.default_weight = node->weights[ t ];
            }
            else if( t < source.weights.size() )
            {
                target.default_weight = source.weights[ t ];
            }
            target.deltas.resize( mesh.vertex_count(), mesh_data::morph_vertex{} );
            mesh.morphs.push_back( std::move( target ) );
        }
        if( node && count > 0 )
        {
            const std::size_t node_index = static_cast<std::size_t>( node - asset.nodes.data() );
            if( node_morphs.size() <= node_index )
            {
                node_morphs.resize( asset.nodes.size() );
            }
            node_morphs[ node_index ] = { first, static_cast<u32>( count ) };
        }
        return first;
    }

    // プリミティブのブレンドシェイプの差分(メッシュ空間へ。位置は linear × 拡大、法線は法線の行列、接線は linear)
    void mesh_reader::add_morph_deltas( const fastgltf::Primitive& primitive, u32 first_target, u32 first_vertex, const glm::mat3& linear,
                           const glm::mat3& normal_matrix )
    {
        for( mesh_data::morph_target& target : mesh.morphs )
        {
            target.deltas.resize( mesh.vertex_count(), mesh_data::morph_vertex{} );
        }
        for( std::size_t t = 0; t < primitive.targets.size() && first_target + t < mesh.morphs.size(); ++t )
        {
            std::vector<mesh_data::morph_vertex>& deltas = mesh.morphs[ first_target + t ].deltas;
            const auto read = [ & ]( std::string_view name, const glm::mat3& m, float factor, std::size_t member ) {
                const auto it = primitive.findTargetAttribute( t, name );
                if( it == primitive.targets[ t ].end() )
                {
                    return;
                }
                fastgltf::iterateAccessorWithIndex<glm::vec3>( asset, asset.accessors[ it->accessorIndex ], [ & ]( glm::vec3 d, std::size_t i ) {
                    const glm::vec3 w = m * d * factor;
                    mesh_data::morph_vertex& v = deltas[ first_vertex + i ];
                    float* out = member == 0 ? v.position : ( member == 1 ? v.normal : v.tangent );
                    out[ 0 ] = w.x;
                    out[ 1 ] = w.y;
                    out[ 2 ] = w.z;
                } );
            };
            read( "POSITION", linear, scale, 0 );
            read( "NORMAL", normal_matrix, 1.0f, 1 );
            read( "TANGENT", linear, 1.0f, 2 );
        }
    }

    void mesh_reader::add_mesh( const fastgltf::Mesh& source, std::size_t mesh_index, const glm::mat4& world, const fastgltf::Node* node, bool skinned )
    {
        const mesh_placement place{ .world = world };
        const u32 first_target = add_morph_targets( source, mesh_index, node );
        for( const fastgltf::Primitive& primitive : source.primitives )
        {
            add_primitive( primitive, place, first_target, skinned );
        }
    }

    // 三角形のプリミティブを1つ足す(三角形でないか POSITION が無ければ読み飛ばす)
    void mesh_reader::add_primitive( const fastgltf::Primitive& primitive, const mesh_placement& place, u32 first_target, bool skinned )
    {
        if( !is_drawable( primitive ) )
        {
            ++skipped_primitives;
            return;
        }
        const auto position_it = primitive.findAttribute( "POSITION" );
        const fastgltf::Accessor& position_accessor = asset.accessors[ position_it->accessorIndex ];
        const u32 first_vertex = mesh.vertex_count();
        const u32 vertex_count = static_cast<u32>( position_accessor.count );
        const u32 first_index = static_cast<u32>( mesh.indices.size() );

        mesh.positions.resize( ( first_vertex + vertex_count ) * 3 );
        mf::vertex_attributes blank = {};
        blank.tangent[ 3 ] = 1.0f;
        mesh.attributes.resize( first_vertex + vertex_count, blank );
        if( skinned )
        {
            add_skin( primitive, first_vertex, vertex_count );
        }
        add_morph_deltas( primitive, first_target, first_vertex, place.linear, place.normal_matrix );
        read_positions( position_accessor, first_vertex, place );
        const bool has_normals = read_normals( primitive, first_vertex, place );
        const bool turned_uvs = read_uvs( primitive, first_vertex );
        const bool has_tangents = !turned_uvs && read_tangents( primitive, first_vertex, place );   // UV の向きが変われば求め直す
        const u32 index_count = read_indices( primitive, first_vertex, vertex_count, first_index, place.flip_winding );
        if( !has_normals )
        {
            compute_normals( mesh, first_vertex, vertex_count, first_index, index_count );
        }
        if( !has_tangents )
        {
            compute_tangents( mesh, first_vertex, vertex_count, first_index, index_count );
        }
        if( index_count > 0 )
        {
            mesh.parts.push_back( { first_index, index_count, material_for( primitive ) } );
        }
    }

    void mesh_reader::read_positions( const fastgltf::Accessor& accessor, u32 first_vertex, const mesh_placement& place )
    {
        fastgltf::iterateAccessorWithIndex<glm::vec3>( asset, accessor, [ & ]( glm::vec3 p, std::size_t i ) {
            const glm::vec3 w = glm::vec3( place.world * glm::vec4( p, 1.0f ) ) * scale;
            float* out = &mesh.positions[ ( first_vertex + i ) * 3 ];
            out[ 0 ] = w.x;
            out[ 1 ] = w.y;
            out[ 2 ] = w.z;
        } );
    }

    // 法線があれば読んで true(無ければ後で三角形から求める)
    bool mesh_reader::read_normals( const fastgltf::Primitive& primitive, u32 first_vertex, const mesh_placement& place )
    {
        const auto it = primitive.findAttribute( "NORMAL" );
        if( it == primitive.attributes.end() )
        {
            return false;
        }
        fastgltf::iterateAccessorWithIndex<glm::vec3>( asset, asset.accessors[ it->accessorIndex ], [ & ]( glm::vec3 n, std::size_t i ) {
            glm::vec3 w = place.normal_matrix * n;
            const float length = glm::length( w );
            w = length > 1e-20f ? w / length : glm::vec3( 0, 1, 0 );
            auto& attr = mesh.attributes[ first_vertex + i ];
            attr.normal[ 0 ] = w.x;
            attr.normal[ 1 ] = w.y;
            attr.normal[ 2 ] = w.z;
        } );
        return true;
    }

    // 接線があれば読んで true(無ければ後で UV から求める)。法線に直交させるので、read_normals() の後に呼ぶ
    // (glTF では接線があれば法線もある)
    bool mesh_reader::read_tangents( const fastgltf::Primitive& primitive, u32 first_vertex, const mesh_placement& place )
    {
        const auto it = primitive.findAttribute( "TANGENT" );
        if( it == primitive.attributes.end() )
        {
            return false;
        }
        fastgltf::iterateAccessorWithIndex<glm::vec4>( asset, asset.accessors[ it->accessorIndex ], [ & ]( glm::vec4 t, std::size_t i ) {
            auto& attr = mesh.attributes[ first_vertex + i ];
            const glm::vec3 n( attr.normal[ 0 ], attr.normal[ 1 ], attr.normal[ 2 ] );
            const glm::vec3 w = orthogonal_tangent( place.linear * glm::vec3( t ), n );
            attr.tangent[ 0 ] = w.x;
            attr.tangent[ 1 ] = w.y;
            attr.tangent[ 2 ] = w.z;
            attr.tangent[ 3 ] = ( t.w < 0.0f ? -1.0f : 1.0f ) * ( place.flip_winding ? -1.0f : 1.0f );
        } );
        return true;
    }

    bool mesh_reader::read_uvs( const fastgltf::Primitive& primitive, u32 first_vertex )
    {
        const uv_transform transform = primitive.materialIndex && *primitive.materialIndex < material_uv_transforms.size()
                                           ? material_uv_transforms[ *primitive.materialIndex ]
                                           : uv_transform{};
        bool turned = false;
        if( const auto it = primitive.findAttribute( "TEXCOORD_0" ); it != primitive.attributes.end() )
        {
            turned = transform.changes_tangents();
            fastgltf::iterateAccessorWithIndex<glm::vec2>( asset, asset.accessors[ it->accessorIndex ], [ & ]( glm::vec2 uv, std::size_t i ) {
                const glm::vec2 baked = transform.apply( uv );
                auto& attr = mesh.attributes[ first_vertex + i ];
                attr.uv[ 0 ] = baked.x;
                attr.uv[ 1 ] = baked.y;
            } );
        }
        // 2 つ目の UV(ライトマップ用)。どれかのプリミティブにあれば、無いプリミティブは 0 にする
        const auto uv2 = primitive.findAttribute( "TEXCOORD_1" );
        if( uv2 == primitive.attributes.end() && mesh.lightmap_uvs.empty() )
        {
            return turned;
        }
        mesh.lightmap_uvs.resize( static_cast<std::size_t>( mesh.vertex_count() ) * 2, 0.0f );
        if( uv2 != primitive.attributes.end() )   // ライトマップの UV には変換をかけない(テクスチャの変換ではない)
        {
            fastgltf::iterateAccessorWithIndex<glm::vec2>( asset, asset.accessors[ uv2->accessorIndex ], [ & ]( glm::vec2 uv, std::size_t i ) {
                mesh.lightmap_uvs[ ( first_vertex + i ) * 2 ] = uv.x;
                mesh.lightmap_uvs[ ( first_vertex + i ) * 2 + 1 ] = uv.y;
            } );
        }
        return turned;
    }

    // インデックス(Options::GenerateMeshIndices により、元に無くても生成されている)。余りの頂点(3の倍数でない分)は捨て、
    // 負のスケールでは表裏が反転するので三角形の向きを戻す。インデックスの数を返す
    u32 mesh_reader::read_indices( const fastgltf::Primitive& primitive, u32 first_vertex, u32 vertex_count, u32 first_index, bool flip_winding )
    {
        if( primitive.indicesAccessor )
        {
            const fastgltf::Accessor& index_accessor = asset.accessors[ *primitive.indicesAccessor ];
            mesh.indices.reserve( mesh.indices.size() + index_accessor.count );
            fastgltf::iterateAccessor<std::uint32_t>( asset, index_accessor, [ & ]( std::uint32_t index ) { mesh.indices.push_back( first_vertex + index ); } );
        }
        else
        {
            for( u32 i = 0; i < vertex_count; ++i )
            {
                mesh.indices.push_back( first_vertex + i );
            }
        }
        const u32 index_count = ( static_cast<u32>( mesh.indices.size() ) - first_index ) / 3 * 3;
        mesh.indices.resize( first_index + index_count );
        const auto outside = [ & ]( u32 index ) { return index - first_vertex >= vertex_count; };   // 頂点より前は回り込んで大きくなる
        if( std::any_of( mesh.indices.begin() + first_index, mesh.indices.end(), outside ) )
        {
            ++invalid_index_primitives;
            mesh.indices.resize( first_index );
            return 0;
        }
        if( flip_winding )
        {
            for( u32 i = first_index; i + 2 < first_index + index_count; i += 3 )
            {
                std::swap( mesh.indices[ i + 1 ], mesh.indices[ i + 2 ] );
            }
        }
        return index_count;
    }
}
