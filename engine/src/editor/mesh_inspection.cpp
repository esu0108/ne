#include "mesh_inspection.h"

#include "mesh_edges.h"

#include "ne/asset/skeleton_file.h"


#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <utility>

namespace ne::editor
{
    namespace
    {
        namespace mf = asset::mesh_format;

        glm::vec3 vec3_of( const float ( &v )[ 3 ] ) noexcept { return { v[ 0 ], v[ 1 ], v[ 2 ] }; }

        // ジョイントの初期のポーズ(親から見た移動・回転・拡大)
        glm::mat4 local_matrix( const asset::skeleton_format::joint& j ) noexcept
        {
            const glm::quat rotation( j.rotation[ 3 ], j.rotation[ 0 ], j.rotation[ 1 ], j.rotation[ 2 ] );
            return glm::translate( glm::mat4( 1.0f ), vec3_of( j.translation ) ) * glm::mat4_cast( rotation ) *
                   glm::scale( glm::mat4( 1.0f ), vec3_of( j.scale ) );
        }
    }

    result<mesh_inspection> mesh_inspection::read( std::vector<std::byte> mesh_bytes, std::span<const std::byte> skeleton_bytes )
    {
        mesh_inspection out;
        out.m_bytes = std::move( mesh_bytes );
        auto view = asset::mesh_file_view::open( out.m_bytes );
        if( !view )
        {
            return view.error();
        }
        out.m_view = view.value();
        const asset::mesh_file_view& contents = out.m_view;
        const u64 vertices = contents.info().vertex_count;

        // バッファ(gpu_mesh と同じもの)
        out.m_buffers.push_back( { mesh_buffer::positions, vertices * sizeof( float ) * 3 } );
        out.m_buffers.push_back( { mesh_buffer::attributes, vertices * sizeof( mf::vertex_attributes ) } );
        out.m_buffers.push_back( { mesh_buffer::indices, contents.indices().size_bytes() } );
        if( !contents.skin().empty() )
        {
            out.m_buffers.push_back( { mesh_buffer::skin, contents.skin().size_bytes() } );
        }
        if( !contents.morph_deltas().empty() )
        {
            out.m_buffers.push_back( { mesh_buffer::morphs, contents.morph_ranges().size_bytes() + contents.morph_deltas().size_bytes() } );
        }
        if( !contents.lightmap_uvs().empty() )
        {
            out.m_buffers.push_back( { mesh_buffer::lightmap_uvs, contents.lightmap_uvs().size_bytes() } );
        }

        out.m_tangents = std::ranges::any_of( contents.attributes(), []( const mf::vertex_attributes& a ) {
            return a.tangent[ 0 ] != 0.0f || a.tangent[ 1 ] != 0.0f || a.tangent[ 2 ] != 0.0f;
        } );

        for( const mf::submesh& s : contents.submeshes() )
        {
            out.m_submeshes.push_back( { .material_index = s.material_index, .index_offset = s.index_offset, .index_count = s.index_count } );
        }
        for( u32 slot = 0; slot < contents.material_slots().size(); ++slot )
        {
            out.m_slots.emplace_back( contents.material_slot_name( slot ) );
            out.m_default_materials.push_back( contents.material_slot_default( slot ) );
        }
        const auto levels = contents.lods();
        out.m_lods.push_back( { .triangles = out.triangle_count(), .error = 0.0f } );
        for( std::size_t level = 1; level < levels.size(); ++level )
        {
            out.m_lods.push_back( { .triangles = levels[ level ].index_count / 3, .error = levels[ level ].error } );
        }

        // ブレンドシェイプ: ターゲットごとに差分のある頂点を数える
        const auto targets = contents.morph_targets();
        for( const mf::morph_target& t : targets )
        {
            out.m_morphs.push_back( { .name = std::string( contents.morph_name( t ) ), .default_weight = t.default_weight, .vertices = 0 } );
        }
        for( const mf::morph_delta& d : contents.morph_deltas() )
        {
            if( d.target < out.m_morphs.size() )
            {
                ++out.m_morphs[ d.target ].vertices;   // 差分は頂点ごとにターゲット 1 つにつき 1 つ
            }
        }

        if( const std::optional<mf::skin_info>& skinning = contents.skin_info() )
        {
            mesh_skin_info info{ .skeleton = skinning->skeleton, .bone_count = skinning->joint_count };
            u64 total = 0;
            for( const mf::skin_vertex& v : contents.skin() )
            {
                u32 count = 0;
                for( const u16 w : v.weights )
                {
                    count += w > 0 ? 1u : 0u;
                }
                info.max_influences = std::max( info.max_influences, count );
                total += count;
            }
            info.average_influences = contents.skin().empty() ? 0.0f : static_cast<float>( static_cast<double>( total ) / static_cast<double>( contents.skin().size() ) );
            out.m_skin = info;
            out.m_skeleton = skeleton_state::missing;
            if( !skeleton_bytes.empty() )
            {
                out.read_skeleton( skeleton_bytes );
            }
        }
        return out;
    }

    void mesh_inspection::read_skeleton( std::span<const std::byte> bytes )
    {
        auto opened = asset::skeleton_file_view::open( bytes );
        if( !opened )
        {
            m_skeleton = skeleton_state::unreadable;
            m_skeleton_problem = opened.error().message;
            return;
        }
        m_skeleton = skeleton_state::loaded;
        const auto joints = opened->joints();
        const auto names = opened->names();
        const auto skin_joints = opened->skin_joints();
        const auto inverse_bind = opened->inverse_bind();
        m_bones.resize( joints.size() );
        for( std::size_t s = 0; s < skin_joints.size(); ++s )
        {
            if( skin_joints[ s ] < m_bones.size() )
            {
                m_bones[ skin_joints[ s ] ].skin = static_cast<i32>( s );
            }
        }
        // 親は自分より前にある: 前から 1 回でポーズが決まる。スキンのジョイントはバインドポーズ(逆バインド行列の逆)、
        // ほかのジョイントは親から初期のポーズをたどる
        std::vector<glm::mat4> world( joints.size(), glm::mat4( 1.0f ) );
        for( std::size_t i = 0; i < joints.size(); ++i )
        {
            mesh_bone& bone = m_bones[ i ];
            bone.parent = joints[ i ].parent;
            if( i < names.size() )
            {
                const char* text = names[ i ].text;
                bone.name.assign( text, strnlen( text, sizeof( names[ i ].text ) ) );
            }
            const bool has_parent = bone.parent >= 0 && static_cast<std::size_t>( bone.parent ) < i;
            const std::size_t parent = has_parent ? static_cast<std::size_t>( bone.parent ) : 0;
            bone.depth = has_parent ? m_bones[ parent ].depth + 1 : 0;
            if( bone.skin >= 0 && static_cast<std::size_t>( bone.skin ) < inverse_bind.size() )
            {
                world[ i ] = glm::inverse( glm::make_mat4( inverse_bind[ static_cast<std::size_t>( bone.skin ) ].m ) );
            }
            else
            {
                world[ i ] = has_parent ? world[ parent ] * local_matrix( joints[ i ] ) : local_matrix( joints[ i ] );
            }
            bone.position = glm::vec3( world[ i ][ 3 ] );
        }
    }

    u32 mesh_inspection::triangle_count() const noexcept
    {
        u32 indices = 0;
        for( const mf::submesh& s : m_view.submeshes() )
        {
            indices += s.index_count;
        }
        return indices / 3;
    }

    u64 mesh_inspection::gpu_bytes() const noexcept
    {
        u64 total = 0;
        for( const mesh_buffer_size& b : m_buffers )
        {
            total += b.bytes;
        }
        return total;
    }

    u32 mesh_inspection::vertex_stride() const noexcept
    {
        u32 stride = sizeof( float ) * 3 + sizeof( mf::vertex_attributes );
        stride += m_view.skin().empty() ? 0u : static_cast<u32>( sizeof( mf::skin_vertex ) );
        stride += m_view.lightmap_uvs().empty() ? 0u : static_cast<u32>( sizeof( float ) * 2 );
        return stride;
    }

    std::optional<u32> mesh_inspection::lightmap_resolution() const noexcept
    {
        const std::optional<mf::lightmap_info>& info = m_view.lightmap_info();
        return info && !m_view.lightmap_uvs().empty() ? std::optional<u32>( info->resolution ) : std::nullopt;
    }

    i32 mesh_inspection::bone_of_skin( i32 skin_index ) const noexcept
    {
        if( skin_index < 0 )
        {
            return -1;
        }
        const auto found = std::ranges::find( m_bones, skin_index, &mesh_bone::skin );
        return found != m_bones.end() ? static_cast<i32>( found - m_bones.begin() ) : -1;
    }

    std::span<const u32> mesh_inspection::lod_indices( u32 lod, u32 submesh ) const noexcept
    {
        const auto indices = m_view.indices();
        const auto parts = m_view.submeshes();
        if( submesh >= parts.size() || lod >= m_lods.size() )
        {
            return {};
        }
        u32 offset = parts[ submesh ].index_offset;
        u32 count = parts[ submesh ].index_count;
        if( lod > 0 )
        {
            const auto ranges = m_view.lod_ranges();
            const std::size_t at = ( lod - 1 ) * parts.size() + submesh;
            if( at >= ranges.size() )
            {
                return {};
            }
            offset = ranges[ at ].index_offset;
            count = ranges[ at ].index_count;
        }
        if( static_cast<std::size_t>( offset ) + count > indices.size() )
        {
            return {};
        }
        return indices.subspan( offset, count );
    }

    i32 mesh_inspection::material_slot( i32 submesh ) const noexcept
    {
        if( m_submeshes.empty() )
        {
            return -1;
        }
        const std::size_t shown = submesh >= 0 && static_cast<std::size_t>( submesh ) < m_submeshes.size() ? static_cast<std::size_t>( submesh ) : 0;
        return static_cast<i32>( m_submeshes[ shown ].material_index );
    }

    std::vector<glm::vec2> mesh_inspection::uvs( u32 set ) const
    {
        std::vector<glm::vec2> out;
        if( set == 0 )
        {
            out.reserve( m_view.attributes().size() );
            for( const mf::vertex_attributes& a : m_view.attributes() )
            {
                out.emplace_back( a.uv[ 0 ], a.uv[ 1 ] );
            }
        }
        else if( set == 1 )
        {
            out.reserve( m_view.lightmap_uvs().size() );
            for( const auto& uv : m_view.lightmap_uvs() )
            {
                out.emplace_back( uv[ 0 ], uv[ 1 ] );
            }
        }
        return out;
    }

    bool mesh_inspection::add_wireframe( scene::debug_draw& lines, u32 lod, const glm::vec4& color, std::size_t max_edges ) const
    {
        std::vector<std::span<const u32>> parts;
        for( u32 s = 0; s < m_submeshes.size(); ++s )
        {
            parts.push_back( lod_indices( lod, s ) );
        }
        const std::vector<mesh_edge> edges = unique_edges( parts );
        const auto positions = m_view.positions();
        const scene::debug_style style{ .color = color, .width = 1.0f };
        for( std::size_t e = 0; e < std::min( edges.size(), max_edges ); ++e )
        {
            if( edges[ e ].b < positions.size() )
            {
                lines.line( vec3_of( positions[ edges[ e ].a ] ), vec3_of( positions[ edges[ e ].b ] ), style );
            }
        }
        return edges.size() > max_edges;
    }

    void mesh_inspection::add_bounds( scene::debug_draw& lines, const glm::vec4& color ) const
    {
        const mf::bounds& b = bounds();
        const glm::vec3 low = vec3_of( b.aabb_min );
        const glm::vec3 high = vec3_of( b.aabb_max );
        lines.box( glm::translate( glm::mat4( 1.0f ), ( low + high ) * 0.5f ), ( high - low ) * 0.5f, { .color = color, .width = 1.5f } );
    }

    void mesh_inspection::add_bones( scene::debug_draw& lines, i32 selected_skin, const glm::vec4& color, const glm::vec4& selected_color ) const
    {
        const float marker = std::max( bounds().radius * 0.015f, 1e-4f );
        for( const mesh_bone& bone : m_bones )
        {
            const bool selected = selected_skin >= 0 && bone.skin == selected_skin;
            const scene::debug_style style{ .color = selected ? selected_color : color, .depth_test = false, .width = selected ? 3.0f : 1.5f };
            if( bone.parent >= 0 && static_cast<std::size_t>( bone.parent ) < m_bones.size() )
            {
                lines.line( m_bones[ static_cast<std::size_t>( bone.parent ) ].position, bone.position, style );
            }
            if( selected )
            {
                lines.sphere( bone.position, marker * 2.0f, style );
            }
        }
    }
}
