#include "ne/nav/scene_input.h"

#include "ne/asset/asset_database.h"
#include "ne/asset/mesh_file.h"
#include "ne/nav/components.h"
#include "ne/physics/components.h"
#include "ne/platform/platform.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <glm/gtc/constants.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <format>

namespace ne::nav
{
    namespace
    {
        // 形の三角形を足していく(ワールドのトランスフォームを掛ける)
        class shape_writer
        {
        public:
            shape_writer( build_input& out, const glm::mat4& world ) : m_out( out ), m_world( world ) {}

            u32 vertex( const glm::vec3& local )
            {
                m_out.vertices.push_back( glm::vec3( m_world * glm::vec4( local, 1.0f ) ) );
                return static_cast<u32>( m_out.vertices.size() - 1 );
            }
            void triangle( u32 a, u32 b, u32 c ) { m_out.indices.insert( m_out.indices.end(), { a, b, c } ); }
            void quad( u32 a, u32 b, u32 c, u32 d )
            {
                triangle( a, b, c );
                triangle( a, c, d );
            }

        private:
            build_input& m_out;
            glm::mat4 m_world;
        };

        void add_box( build_input& out, const glm::mat4& world, const glm::vec3& h )
        {
            shape_writer w( out, world );
            u32 v[ 8 ];
            for( u32 i = 0; i < 8; ++i )
            {
                v[ i ] = w.vertex( { ( i & 1 ) ? h.x : -h.x, ( i & 2 ) ? h.y : -h.y, ( i & 4 ) ? h.z : -h.z } );
            }
            // 外向き(上から見て反時計回りが上の面)
            w.quad( v[ 2 ], v[ 6 ], v[ 7 ], v[ 3 ] );   // +Y
            w.quad( v[ 0 ], v[ 1 ], v[ 5 ], v[ 4 ] );   // -Y
            w.quad( v[ 1 ], v[ 3 ], v[ 7 ], v[ 5 ] );   // +X
            w.quad( v[ 0 ], v[ 4 ], v[ 6 ], v[ 2 ] );   // -X
            w.quad( v[ 4 ], v[ 5 ], v[ 7 ], v[ 6 ] );   // +Z
            w.quad( v[ 0 ], v[ 2 ], v[ 3 ], v[ 1 ] );   // -Z
        }

        // 球(half_height > 0 ならカプセル。赤道の輪を上下 2 つにして、間を円柱にする)。ローカルの Y が縦
        void add_round( build_input& out, const glm::mat4& world, float radius, float half_height )
        {
            constexpr u32 segments = 12;
            constexpr u32 rings = 8;   // 偶数(赤道に輪がある)
            const u32 rows = half_height > 0.0f ? rings + 2 : rings + 1;
            shape_writer w( out, world );
            std::vector<u32> grid;
            for( u32 row = 0; row < rows; ++row )
            {
                const bool upper = row <= rings / 2;
                const u32 r = upper || rows == rings + 1 ? row : row - 1;
                const float phi = glm::pi<float>() * static_cast<float>( r ) / static_cast<float>( rings );
                const float y = std::cos( phi ) * radius + ( upper ? half_height : -half_height );
                const float ring = std::sin( phi ) * radius;
                for( u32 s = 0; s < segments; ++s )
                {
                    const float theta = glm::two_pi<float>() * static_cast<float>( s ) / static_cast<float>( segments );
                    grid.push_back( w.vertex( { std::cos( theta ) * ring, y, std::sin( theta ) * ring } ) );
                }
            }
            for( u32 row = 0; row + 1 < rows; ++row )
            {
                for( u32 s = 0; s < segments; ++s )
                {
                    const u32 n = ( s + 1 ) % segments;
                    w.quad( grid[ row * segments + s ], grid[ row * segments + n ], grid[ ( row + 1 ) * segments + n ], grid[ ( row + 1 ) * segments + s ] );
                }
            }
        }

        bool add_mesh( build_input& out, const glm::mat4& world, const guid& id, const asset::asset_database* assets, std::vector<std::string>* warnings )
        {
            const asset::asset_entry* entry = assets != nullptr ? assets->find( id ) : nullptr;
            auto bytes = entry != nullptr ? platform::read_file( entry->path ) : result<std::vector<std::byte>>( make_error( "アセットがありません" ) );
            auto file = bytes ? asset::mesh_file_view::open( *bytes ) : result<asset::mesh_file_view>( bytes.error() );
            if( !file )
            {
                if( warnings != nullptr )
                {
                    warnings->push_back( std::format( "メッシュコライダー {} を読めません: {}", id.to_string(), file.error().message ) );
                }
                return false;
            }
            const u32 base = static_cast<u32>( out.vertices.size() );
            for( const auto& p : file->positions() )
            {
                out.vertices.push_back( glm::vec3( world * glm::vec4( p[ 0 ], p[ 1 ], p[ 2 ], 1.0f ) ) );
            }
            // 裏返す拡大(鏡コピー)なら面の向きを戻す。戻さないと上の面が下向きになり、歩けない所になる
            const bool mirrored = glm::determinant( glm::mat3( world ) ) < 0.0f;
            const std::span<const u32> indices = file->indices();
            for( std::size_t i = 0; i + 2 < indices.size(); i += 3 )
            {
                const u32 b = indices[ mirrored ? i + 2 : i + 1 ];
                const u32 c = indices[ mirrored ? i + 1 : i + 2 ];
                out.indices.insert( out.indices.end(), { base + indices[ i ], base + b, base + c } );
            }
            return true;
        }
    }

    build_input collect_build_input( const entt::registry& registry, const asset::asset_database* assets, std::vector<std::string>* warnings )
    {
        build_input out;
        for( const auto [ e, c ] : registry.view<const physics::collider>().each() )
        {
            if( c.sensor || registry.all_of<physics::rigid_body>( e ) || !registry.all_of<scene::transform>( e ) )
            {
                continue;
            }
            const scene::transform pose = scene::world_pose( registry, e );
            const glm::mat4 rigid = scene::transform{ .position = pose.position, .rotation = pose.rotation, .scale = glm::vec3( 1.0f ) }.matrix();
            const float uniform = std::max( { std::abs( pose.scale.x ), std::abs( pose.scale.y ), std::abs( pose.scale.z ) } );
            if( const auto* box = std::get_if<physics::box_shape>( &c.shape ) )
            {
                add_box( out, rigid, box->half_extents * glm::abs( pose.scale ) );
            }
            else if( const auto* sphere = std::get_if<physics::sphere_shape>( &c.shape ) )
            {
                add_round( out, rigid, sphere->radius * uniform, 0.0f );
            }
            else if( const auto* capsule = std::get_if<physics::capsule_shape>( &c.shape ) )
            {
                const physics::capsule_shape scaled = physics::scaled_capsule( *capsule, pose.scale );
                add_round( out, rigid, scaled.radius, scaled.half_height );
            }
            else if( const auto* mesh = std::get_if<physics::mesh_shape>( &c.shape ) )
            {
                (void)add_mesh( out, scene::world_matrix( registry, e ), mesh->mesh, assets, warnings );
            }
        }
        for( const auto [ e, m ] : registry.view<const nav_modifier>().each() )
        {
            if( registry.all_of<scene::transform>( e ) )
            {
                out.volumes.push_back( { .world = scene::world_matrix( registry, e ), .half_extents = m.half_extents, .area = m.area } );
            }
        }
        out.links = collect_links( registry );
        return out;
    }

    std::vector<off_mesh_link> collect_links( const entt::registry& registry )
    {
        std::vector<off_mesh_link> out;
        for( const auto [ e, link ] : registry.view<const nav_link>().each() )
        {
            if( !registry.all_of<scene::transform>( e ) )
            {
                continue;
            }
            const bool has_end = link.end != entt::null && registry.valid( link.end ) && registry.all_of<scene::transform>( link.end );
            out.push_back( { .start = scene::world_pose( registry, e ).position,
                             .end = has_end ? scene::world_pose( registry, link.end ).position
                                            : glm::vec3( scene::world_matrix( registry, e ) * glm::vec4( link.end_offset, 1.0f ) ),
                             .radius = link.radius,
                             .bidirectional = link.bidirectional,
                             .area = link.area,
                             .kind = link.kind } );
        }
        return out;
    }
}
