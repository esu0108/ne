#include "mesh_builder.h"
#include "lightmap_unwrap.h"

#include "ne/asset/chunk_file.h"

#include <glm/glm.hpp>
#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

namespace ne::cook
{
    namespace mf = asset::mesh_format;

    namespace
    {
        // オーバードロー最適化で許す頂点キャッシュ効率の悪化(meshoptimizer の推奨値)
        constexpr float overdraw_threshold = 1.05f;

        void remap_mesh( mesh_data& mesh, const std::vector<u32>& remap, std::size_t new_vertex_count )
        {
            std::vector<float> positions( new_vertex_count * 3 );
            std::vector<mf::vertex_attributes> attributes( new_vertex_count );
            std::vector<mf::skin_vertex> skin( mesh.skin.empty() ? 0 : new_vertex_count );
            std::vector<float> lightmap_uvs( mesh.lightmap_uvs.empty() ? 0 : new_vertex_count * 2 );
            meshopt_remapVertexBuffer( positions.data(), mesh.positions.data(), mesh.vertex_count(), sizeof( float ) * 3,
                                       remap.data() );
            meshopt_remapVertexBuffer( attributes.data(), mesh.attributes.data(), mesh.vertex_count(),
                                       sizeof( mf::vertex_attributes ), remap.data() );
            if( !mesh.skin.empty() )
            {
                meshopt_remapVertexBuffer( skin.data(), mesh.skin.data(), mesh.vertex_count(), sizeof( mf::skin_vertex ), remap.data() );
            }
            if( !mesh.lightmap_uvs.empty() )
            {
                meshopt_remapVertexBuffer( lightmap_uvs.data(), mesh.lightmap_uvs.data(), mesh.vertex_count(), sizeof( float ) * 2, remap.data() );
            }
            for( mesh_data::morph_target& target : mesh.morphs )
            {
                std::vector<mesh_data::morph_vertex> deltas( new_vertex_count );
                meshopt_remapVertexBuffer( deltas.data(), target.deltas.data(), mesh.vertex_count(), sizeof( mesh_data::morph_vertex ), remap.data() );
                target.deltas = std::move( deltas );
            }
            meshopt_remapIndexBuffer( mesh.indices.data(), mesh.indices.data(), mesh.indices.size(), remap.data() );
            mesh.positions = std::move( positions );
            mesh.attributes = std::move( attributes );
            mesh.skin = std::move( skin );
            mesh.lightmap_uvs = std::move( lightmap_uvs );
        }

        // 頂点ごとの、全ターゲットの差分の 64bit のハッシュ(FNV-1a。統合で比べる流れの数には上限があるので1つにまとめる)
        std::vector<u64> morph_keys( const mesh_data& mesh )
        {
            std::vector<u64> keys( mesh.vertex_count(), 0xcbf29ce484222325ull );
            for( const mesh_data::morph_target& target : mesh.morphs )
            {
                for( u32 v = 0; v < mesh.vertex_count(); ++v )
                {
                    const auto* bytes = reinterpret_cast<const unsigned char*>( &target.deltas[ v ] );
                    for( std::size_t b = 0; b < sizeof( mesh_data::morph_vertex ); ++b )
                    {
                        keys[ v ] = ( keys[ v ] ^ bytes[ b ] ) * 0x100000001b3ull;
                    }
                }
            }
            return keys;
        }

        void optimize_mesh( mesh_data& mesh )
        {
            // 1. 位置と属性(スキン、ブレンドシェイプの差分)がまったく同じ頂点を統合する
            {
                const std::vector<u64> keys = mesh.morphs.empty() ? std::vector<u64>() : morph_keys( mesh );
                std::vector<meshopt_Stream> streams = {
                    { mesh.positions.data(), sizeof( float ) * 3, sizeof( float ) * 3 },
                    { mesh.attributes.data(), sizeof( mf::vertex_attributes ), sizeof( mf::vertex_attributes ) },
                };
                if( !mesh.skin.empty() )
                {
                    streams.push_back( { mesh.skin.data(), sizeof( mf::skin_vertex ), sizeof( mf::skin_vertex ) } );
                }
                if( !mesh.lightmap_uvs.empty() )
                {
                    streams.push_back( { mesh.lightmap_uvs.data(), sizeof( float ) * 2, sizeof( float ) * 2 } );
                }
                if( !keys.empty() )
                {
                    streams.push_back( { keys.data(), sizeof( u64 ), sizeof( u64 ) } );
                }
                std::vector<u32> remap( mesh.vertex_count() );
                const std::size_t unique = meshopt_generateVertexRemapMulti( remap.data(), mesh.indices.data(), mesh.indices.size(), mesh.vertex_count(),
                                                                             streams.data(), streams.size() );
                remap_mesh( mesh, remap, unique );
            }

            // 2. サブメッシュごとに、頂点キャッシュとオーバードローを最適化する
            std::vector<u32> scratch;
            for( const mesh_data::part& part : mesh.parts )
            {
                u32* indices = mesh.indices.data() + part.index_offset;
                scratch.assign( indices, indices + part.index_count );
                meshopt_optimizeVertexCache( indices, scratch.data(), part.index_count, mesh.vertex_count() );
                scratch.assign( indices, indices + part.index_count );
                meshopt_optimizeOverdraw( indices, scratch.data(), part.index_count, mesh.positions.data(),
                                          mesh.vertex_count(), sizeof( float ) * 3, overdraw_threshold );
            }

            // 3. 頂点を参照される順に並べ替える(頂点フェッチの最適化。使われない頂点はここで消える)
            {
                std::vector<u32> remap( mesh.vertex_count() );
                const std::size_t used =
                    meshopt_optimizeVertexFetchRemap( remap.data(), mesh.indices.data(), mesh.indices.size(), mesh.vertex_count() );
                remap_mesh( mesh, remap, used );
            }
        }

        struct lod_result
        {
            std::vector<mf::lod> levels;          // LOD 0(元のメッシュ)を含む
            std::vector<mf::lod_range> ranges;    // LOD 1 から、LOD ごとにサブメッシュの順
        };

        // LOD を作る: 元のサブメッシュのインデックスから、三角形を reduction^( LOD の番号 ) の数まで減らす(LOD ごとに元から減らすので、
        // 誤差は元のメッシュとの差)。法線と UV の変化も見る(meshopt_simplifyWithAttributes)。サブメッシュの境目の頂点は
        // 動かさない(つなぎ目に隙間ができないように)。前の LOD より 15% 以上減らせなくなったら止める。
        // 減らしたインデックスは mesh.indices の続きに足す(頂点はすべての LOD で共有する)
        // 形を減らすときに守る頂点の値: 法線と UV、ライトマップの UV(形が同じでも、光り方や模様が崩れないように)。
        // ライトマップの UV が無ければ 0 にしておく(どの頂点も同じなので効かない)
        constexpr std::size_t simplify_attribute_count = 7;
        constexpr float simplify_attribute_weights[ simplify_attribute_count ] = { 0.5f, 0.5f, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f };

        std::vector<float> simplify_attributes( const mesh_data& mesh )
        {
            std::vector<float> attributes( mesh.vertex_count() * simplify_attribute_count, 0.0f );
            for( std::size_t v = 0; v < mesh.vertex_count(); ++v )
            {
                const mf::vertex_attributes& a = mesh.attributes[ v ];
                float* o = &attributes[ v * simplify_attribute_count ];
                o[ 0 ] = a.normal[ 0 ];
                o[ 1 ] = a.normal[ 1 ];
                o[ 2 ] = a.normal[ 2 ];
                o[ 3 ] = a.uv[ 0 ];
                o[ 4 ] = a.uv[ 1 ];
                if( !mesh.lightmap_uvs.empty() )
                {
                    o[ 5 ] = mesh.lightmap_uvs[ v * 2 ];
                    o[ 6 ] = mesh.lightmap_uvs[ v * 2 + 1 ];
                }
            }
            return attributes;
        }

        // 2 つ以上のサブメッシュが使う頂点は動かさない(境目に隙間を作らない)
        std::vector<unsigned char> shared_vertex_locks( const mesh_data& mesh )
        {
            std::vector<u32> owner( mesh.vertex_count(), ~0u );
            std::vector<unsigned char> locked( mesh.vertex_count(), 0 );
            for( u32 s = 0; s < mesh.parts.size(); ++s )
            {
                const mesh_data::part& part = mesh.parts[ s ];
                for( u32 i = 0; i < part.index_count; ++i )
                {
                    const u32 v = mesh.indices[ part.index_offset + i ];
                    if( owner[ v ] == ~0u )
                    {
                        owner[ v ] = s;
                    }
                    else if( owner[ v ] != s )
                    {
                        locked[ v ] = 1;
                    }
                }
            }
            return locked;
        }

        // LOD の 1 つ: サブメッシュごとに三角形を ratio まで減らす
        struct lod_level
        {
            std::vector<mf::lod_range> ranges;
            std::vector<u32> indices;
            float error = 0.0f;   // メッシュ空間の距離
        };
        struct lod_simplifier
        {
            const mesh_data& mesh;
            std::span<const u32> base;   // 元のインデックス
            std::vector<float> attributes = simplify_attributes( mesh );
            std::vector<unsigned char> locked = shared_vertex_locks( mesh );
            float scale = meshopt_simplifyScale( mesh.positions.data(), mesh.vertex_count(), sizeof( float ) * 3 );
            std::vector<u32> simplified;   // 作業領域

            lod_level simplify( float ratio, u32 first_index )
            {
                lod_level level;
                for( const mesh_data::part& part : mesh.parts )
                {
                    const u32* source = base.data() + part.index_offset;
                    const std::size_t target = std::max<std::size_t>( static_cast<std::size_t>( static_cast<float>( part.index_count ) * ratio ) / 3 * 3, 3 );
                    simplified.resize( part.index_count );
                    float error = 0.0f;
                    const std::size_t count = meshopt_simplifyWithAttributes(
                        simplified.data(), source, part.index_count, mesh.positions.data(), mesh.vertex_count(), sizeof( float ) * 3,
                        attributes.data(), sizeof( float ) * simplify_attribute_count, simplify_attribute_weights, simplify_attribute_count, locked.data(),
                        target, 1.0f, 0, &error );
                    simplified.resize( count );
                    meshopt_optimizeVertexCache( simplified.data(), simplified.data(), count, mesh.vertex_count() );
                    level.ranges.push_back( { .index_offset = first_index + static_cast<u32>( level.indices.size() ), .index_count = static_cast<u32>( count ) } );
                    level.indices.insert( level.indices.end(), simplified.begin(), simplified.end() );
                    level.error = std::max( level.error, error * scale );   // 相対の誤差 → メッシュ空間の距離
                }
                return level;
            }
        };

        // LOD ごとに三角形の数を reduction 倍にした LOD を作り、インデックスの後ろに足す。もう減らせなければそこで止める
        lod_result build_lods( mesh_data& mesh, u32 lod_count, float reduction )
        {
            lod_result out;
            const u32 base_index_count = static_cast<u32>( mesh.indices.size() );
            out.levels.push_back( { .error = 0.0f, .index_count = base_index_count, .padding = {} } );
            if( lod_count <= 1 || reduction <= 0.0f || reduction >= 1.0f )
            {
                return out;
            }
            const std::vector<u32> base( mesh.indices.begin(), mesh.indices.end() );   // 足す間に動くのでコピーする
            lod_simplifier simplifier{ .mesh = mesh, .base = base };
            u32 previous_count = base_index_count;
            for( u32 level = 1; level < lod_count; ++level )
            {
                lod_level made = simplifier.simplify( std::pow( reduction, static_cast<float>( level ) ), static_cast<u32>( mesh.indices.size() ) );
                const u32 level_count = static_cast<u32>( made.indices.size() );
                if( level_count == 0 || static_cast<float>( level_count ) > static_cast<float>( previous_count ) * 0.85f )
                {
                    break;   // もう減らせない
                }
                const float error = std::max( made.error, out.levels.back().error );   // LOD が進むほど粗い(選ぶときに前提にする)
                mesh.indices.insert( mesh.indices.end(), made.indices.begin(), made.indices.end() );
                out.levels.push_back( { .error = error, .index_count = level_count, .padding = {} } );
                out.ranges.insert( out.ranges.end(), made.ranges.begin(), made.ranges.end() );
                previous_count = level_count;
            }
            return out;
        }

        mf::bounds compute_bounds( const mesh_data& mesh, const u32* indices, std::size_t index_count )
        {
            float lo[ 3 ] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max() };
            float hi[ 3 ] = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest() };
            for( std::size_t i = 0; i < index_count; ++i )
            {
                const float* p = &mesh.positions[ indices[ i ] * 3 ];
                for( int k = 0; k < 3; ++k )
                {
                    lo[ k ] = std::min( lo[ k ], p[ k ] );
                    hi[ k ] = std::max( hi[ k ], p[ k ] );
                }
            }

            mf::bounds b = {};
            if( index_count == 0 )
            {
                return b;
            }
            for( int k = 0; k < 3; ++k )
            {
                b.aabb_min[ k ] = lo[ k ];
                b.aabb_max[ k ] = hi[ k ];
                b.center[ k ] = ( lo[ k ] + hi[ k ] ) * 0.5f;
            }
            float radius_sq = 0.0f;
            for( std::size_t i = 0; i < index_count; ++i )
            {
                const float* p = &mesh.positions[ indices[ i ] * 3 ];
                const float dx = p[ 0 ] - b.center[ 0 ];
                const float dy = p[ 1 ] - b.center[ 1 ];
                const float dz = p[ 2 ] - b.center[ 2 ];
                radius_sq = std::max( radius_sq, dx * dx + dy * dy + dz * dz );
            }
            b.radius = std::sqrt( radius_sq );
            return b;
        }
        // スキンのジョイントごとの境界球: そのジョイントの重みが最も大きい頂点を囲む(頂点が無ければ radius = -1)
        std::vector<mf::joint_bounds> compute_joint_bounds( const mesh_data& mesh, u32 joint_count )
        {
            std::vector<glm::vec3> lo( joint_count, glm::vec3( std::numeric_limits<float>::max() ) );
            std::vector<glm::vec3> hi( joint_count, glm::vec3( std::numeric_limits<float>::lowest() ) );
            const auto position = [ & ]( std::size_t v ) { return glm::vec3( mesh.positions[ v * 3 ], mesh.positions[ v * 3 + 1 ], mesh.positions[ v * 3 + 2 ] ); };
            for( std::size_t v = 0; v < mesh.skin.size(); ++v )
            {
                const u32 j = mesh.skin[ v ].joints[ 0 ];   // 重みは大きい順
                if( j < joint_count )
                {
                    lo[ j ] = glm::min( lo[ j ], position( v ) );
                    hi[ j ] = glm::max( hi[ j ], position( v ) );
                }
            }
            std::vector<mf::joint_bounds> bounds( joint_count, mf::joint_bounds{ { 0.0f, 0.0f, 0.0f }, -1.0f } );
            for( u32 j = 0; j < joint_count; ++j )
            {
                if( lo[ j ].x > hi[ j ].x )
                {
                    continue;
                }
                const glm::vec3 center = ( lo[ j ] + hi[ j ] ) * 0.5f;
                bounds[ j ] = { { center.x, center.y, center.z }, 0.0f };
            }
            for( std::size_t v = 0; v < mesh.skin.size(); ++v )
            {
                const u32 j = mesh.skin[ v ].joints[ 0 ];
                if( j < joint_count )
                {
                    const glm::vec3 center( bounds[ j ].center[ 0 ], bounds[ j ].center[ 1 ], bounds[ j ].center[ 2 ] );
                    bounds[ j ].radius = std::max( bounds[ j ].radius, glm::length( position( v ) - center ) );
                }
            }
            return bounds;
        }
    }

    namespace
    {
        glm::vec3 vec( const float ( &v )[ 3 ] ) { return glm::vec3( v[ 0 ], v[ 1 ], v[ 2 ] ); }

        // 既定の重みを頂点に焼き込む(実行時は 重み − 既定の重み を掛ける。重みを付けないエンティティは既定の形のまま)
        void bake_default_weights( mesh_data& mesh )
        {
            for( const mesh_data::morph_target& target : mesh.morphs )
            {
                if( target.default_weight == 0.0f )
                {
                    continue;
                }
                for( u32 v = 0; v < mesh.vertex_count(); ++v )
                {
                    const mesh_data::morph_vertex& d = target.deltas[ v ];
                    for( int c = 0; c < 3; ++c )
                    {
                        mesh.positions[ v * 3 + c ] += d.position[ c ] * target.default_weight;
                        mesh.attributes[ v ].normal[ c ] += d.normal[ c ] * target.default_weight;
                        mesh.attributes[ v ].tangent[ c ] += d.tangent[ c ] * target.default_weight;
                    }
                }
            }
            if( std::any_of( mesh.morphs.begin(), mesh.morphs.end(), []( const mesh_data::morph_target& t ) { return t.default_weight != 0.0f; } ) )
            {
                for( mf::vertex_attributes& a : mesh.attributes )
                {
                    const glm::vec3 n = vec( a.normal );
                    const glm::vec3 t( a.tangent[ 0 ], a.tangent[ 1 ], a.tangent[ 2 ] );
                    const glm::vec3 nn = glm::length( n ) > 1e-20f ? glm::normalize( n ) : glm::vec3( 0.0f, 1.0f, 0.0f );
                    const glm::vec3 tn = glm::length( t ) > 1e-20f ? glm::normalize( t ) : glm::vec3( 1.0f, 0.0f, 0.0f );
                    a.normal[ 0 ] = nn.x;
                    a.normal[ 1 ] = nn.y;
                    a.normal[ 2 ] = nn.z;
                    a.tangent[ 0 ] = tn.x;
                    a.tangent[ 1 ] = tn.y;
                    a.tangent[ 2 ] = tn.z;
                }
            }
        }

        // 密な差分を頂点ごとの疎な並びにする(差分のほぼ無い頂点とターゲットは入れない)
        struct sparse_morphs
        {
            std::vector<mf::morph_target> targets;
            std::vector<char> names;
            std::vector<u32> ranges;
            std::vector<mf::morph_delta> deltas;
        };
        sparse_morphs make_sparse( const mesh_data& mesh )
        {
            constexpr float epsilon = 1e-7f;
            const auto zero = []( const float ( &v )[ 3 ] ) { return std::fabs( v[ 0 ] ) < epsilon && std::fabs( v[ 1 ] ) < epsilon && std::fabs( v[ 2 ] ) < epsilon; };
            sparse_morphs out;
            for( const mesh_data::morph_target& target : mesh.morphs )
            {
                mf::morph_target t = {};
                t.name_offset = static_cast<u32>( out.names.size() );
                t.name_length = static_cast<u32>( target.name.size() );
                t.default_weight = target.default_weight;
                for( const mesh_data::morph_vertex& d : target.deltas )
                {
                    t.max_displacement = std::max( t.max_displacement, glm::length( vec( d.position ) ) );
                }
                out.names.insert( out.names.end(), target.name.begin(), target.name.end() );
                out.targets.push_back( t );
            }
            out.ranges.reserve( mesh.vertex_count() + 1 );
            for( u32 v = 0; v < mesh.vertex_count(); ++v )
            {
                out.ranges.push_back( static_cast<u32>( out.deltas.size() ) );
                for( std::size_t t = 0; t < mesh.morphs.size(); ++t )
                {
                    const mesh_data::morph_vertex& d = mesh.morphs[ t ].deltas[ v ];
                    if( zero( d.position ) && zero( d.normal ) && zero( d.tangent ) )
                    {
                        continue;
                    }
                    mf::morph_delta delta = {};
                    delta.target = static_cast<u32>( t );
                    std::copy( std::begin( d.position ), std::end( d.position ), delta.position );
                    std::copy( std::begin( d.normal ), std::end( d.normal ), delta.normal );
                    std::copy( std::begin( d.tangent ), std::end( d.tangent ), delta.tangent );
                    out.deltas.push_back( delta );
                }
            }
            out.ranges.push_back( static_cast<u32>( out.deltas.size() ) );
            return out;
        }

        result<void> validate_mesh( const mesh_data& mesh )
        {
            if( mesh.parts.empty() || mesh.indices.empty() )
            {
                return make_error( "メッシュが空です" );
            }
            if( mesh.positions.size() != static_cast<std::size_t>( mesh.vertex_count() ) * 3 )
            {
                return make_error( "頂点の位置と属性の数が一致しません" );
            }
            if( mesh.skin_info.has_value() != !mesh.skin.empty() || ( !mesh.skin.empty() && mesh.skin.size() != mesh.vertex_count() ) )
            {
                return make_error( "スキンの頂点の数が一致しません" );
            }
            for( const mesh_data::morph_target& target : mesh.morphs )
            {
                if( target.deltas.size() != mesh.vertex_count() )
                {
                    return make_error( "ブレンドシェイプの差分の数が頂点の数と一致しません" );
                }
            }
            if( !mesh.lightmap_uvs.empty() && mesh.lightmap_uvs.size() != static_cast<std::size_t>( mesh.vertex_count() ) * 2 )
            {
                return make_error( "ライトマップの UV の数が頂点の数と一致しません" );
            }
            if( std::ranges::any_of( mesh.indices, [ & ]( u32 index ) { return index >= mesh.vertex_count(); } ) )
            {
                return make_error( "インデックスが頂点の数を超えています" );
            }
            for( const mesh_data::part& part : mesh.parts )
            {
                if( static_cast<u64>( part.index_offset ) + part.index_count > mesh.indices.size() || part.material_index >= std::max<std::size_t>( mesh.material_count(), 1 ) )
                {
                    return make_error( "サブメッシュの範囲かマテリアルの番号が範囲の外です" );
                }
            }
            return {};
        }

        // ライトマップの UV を用意し、並べた解像度を返す(作らなければ 0。mesh.lightmap_uvs は空にする)
        result<u32> prepare_lightmap_uvs( mesh_data& mesh, const mesh_build_options& options )
        {
            if( options.lightmap_uv == lightmap_uv_mode::none )
            {
                mesh.lightmap_uvs.clear();
                return 0u;
            }
            if( mesh.skin_info )
            {
                return make_error( "スキンのあるメッシュにはライトマップの UV を作れません" );
            }
            if( options.lightmap_uv == lightmap_uv_mode::automatic )
            {
                return unwrap_lightmap_uvs( mesh, options.lightmap_resolution );
            }
            if( mesh.lightmap_uvs.empty() )
            {
                return make_error( "元のファイルに 2 つ目の UV がありません(lightmap_uv = auto で作れます)" );
            }
            return options.lightmap_resolution;
        }

        float surface_area( const mesh_data& mesh, std::size_t index_count )
        {
            float area = 0.0f;
            const auto position = [ & ]( u32 v ) { return glm::vec3( mesh.positions[ v * 3 ], mesh.positions[ v * 3 + 1 ], mesh.positions[ v * 3 + 2 ] ); };
            for( std::size_t i = 0; i + 2 < index_count; i += 3 )
            {
                const glm::vec3 a = position( mesh.indices[ i ] );
                area += 0.5f * glm::length( glm::cross( position( mesh.indices[ i + 1 ] ) - a, position( mesh.indices[ i + 2 ] ) - a ) );
            }
            return area;
        }

        // サブメッシュの範囲・マテリアル・境界(LOD 0)
        std::vector<mf::submesh> describe_submeshes( const mesh_data& mesh )
        {
            std::vector<mf::submesh> submeshes;
            submeshes.reserve( mesh.parts.size() );
            for( const mesh_data::part& part : mesh.parts )
            {
                mf::submesh s = {};
                s.index_offset = part.index_offset;
                s.index_count = part.index_count;
                s.material_index = part.material_index;
                s.submesh_bounds = compute_bounds( mesh, mesh.indices.data() + part.index_offset, part.index_count );
                submeshes.push_back( s );
            }
            return submeshes;
        }

        // マテリアルのスロット(名前は MSLN につなげる)
        struct material_slots
        {
            std::vector<mf::material_slot> slots;
            std::vector<char> names;
        };
        material_slots make_material_slots( const mesh_data& mesh )
        {
            material_slots out;
            for( std::size_t m = 0; m < mesh.material_count(); ++m )
            {
                const std::string_view name = m < mesh.material_names.size() ? std::string_view( mesh.material_names[ m ] ) : std::string_view{};
                const guid material = m < mesh.material_ids.size() ? mesh.material_ids[ m ] : guid{};
                out.slots.push_back( { .material = material, .name_offset = static_cast<u32>( out.names.size() ), .name_length = static_cast<u32>( name.size() ) } );
                out.names.insert( out.names.end(), name.begin(), name.end() );
            }
            return out;
        }
    }

    // 確認する → 既定の重みを焼き込む → ライトマップの UV → 並べ替え → LOD → チャンクに書く(書き手は finish() まで中身を参照する)
    result<std::vector<std::byte>> build_mesh_file( mesh_data mesh, guid id, const mesh_build_options& options )
    {
        if( auto valid = validate_mesh( mesh ); !valid )
        {
            return valid.error();
        }
        bake_default_weights( mesh );
        const auto lightmap_resolution = prepare_lightmap_uvs( mesh, options );   // 頂点を分けるので並べ替えの前
        if( !lightmap_resolution )
        {
            return lightmap_resolution.error();
        }
        if( options.optimize )
        {
            optimize_mesh( mesh );
        }
        const u32 base_index_count = static_cast<u32>( mesh.indices.size() );
        const lod_result lods = build_lods( mesh, options.lod_count, options.lod_reduction );   // mesh.indices の続きに足す

        mf::mesh_info info = {};
        info.vertex_count = mesh.vertex_count();
        info.index_count = static_cast<u32>( mesh.indices.size() );
        info.submesh_count = static_cast<u32>( mesh.parts.size() );
        info.material_count = static_cast<u32>( mesh.material_count() );
        info.mesh_bounds = compute_bounds( mesh, mesh.indices.data(), base_index_count );
        const std::vector<mf::submesh> submeshes = describe_submeshes( mesh );

        asset::chunk_file::writer writer;
        writer.add_value( mf::chunk_info, info );
        writer.add( mf::chunk_positions, mesh.positions );
        writer.add( mf::chunk_attributes, mesh.attributes );
        writer.add( mf::chunk_indices, mesh.indices );
        writer.add( mf::chunk_submeshes, submeshes );
        const material_slots material_slots = make_material_slots( mesh );
        writer.add( mf::chunk_material_slots, material_slots.slots );
        writer.add( mf::chunk_material_names, material_slots.names );
        if( lods.levels.size() > 1 )
        {
            writer.add( mf::chunk_lods, lods.levels );
            writer.add( mf::chunk_lod_ranges, lods.ranges );
        }
        std::vector<mf::joint_bounds> joint_bounds;
        if( mesh.skin_info )
        {
            joint_bounds = compute_joint_bounds( mesh, mesh.skin_info->joint_count );
            writer.add_value( mf::chunk_skin_info, *mesh.skin_info );
            writer.add( mf::chunk_skin, mesh.skin );
            writer.add( mf::chunk_joint_bounds, joint_bounds );
        }
        mf::lightmap_info lightmap = {};
        if( !mesh.lightmap_uvs.empty() )
        {
            lightmap.resolution = lightmap_resolution.value();
            lightmap.surface_area = surface_area( mesh, base_index_count );
            writer.add_value( mf::chunk_lightmap_info, lightmap );
            writer.add( mf::chunk_lightmap_uvs, mesh.lightmap_uvs );
        }
        sparse_morphs morphs;
        mf::morph_info morph_info = {};
        if( !mesh.morphs.empty() )
        {
            morphs = make_sparse( mesh );
            morph_info.target_count = static_cast<u32>( morphs.targets.size() );
            morph_info.delta_count = static_cast<u32>( morphs.deltas.size() );
            writer.add_value( mf::chunk_morph_info, morph_info );
            writer.add( mf::chunk_morph_targets, morphs.targets );
            writer.add( mf::chunk_morph_names, morphs.names );
            writer.add( mf::chunk_morph_ranges, morphs.ranges );
            writer.add( mf::chunk_morph_deltas, morphs.deltas );
        }
        return writer.finish( mf::magic, mf::version, id );
    }
}
