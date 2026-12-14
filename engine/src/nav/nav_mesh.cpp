#include "ne/nav/nav_mesh.h"

#include "nnav_tiles.h"
#include "tile_cache.h"


#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

namespace ne::nav
{
    namespace
    {
        constexpr u32 ref_bits = 22;   // dtPolyRef 32 bit のうち、タイルと多角形に使う bit
        constexpr u32 max_tile_bits = 14;

        namespace nf = nav_format;

        nf::nav_info info_of( const agent_type& a, const build_settings& s, const glm::vec3& origin, u32 max_tiles ) noexcept
        {
            return { .radius = a.radius,
                     .height = a.height,
                     .max_climb = a.max_climb,
                     .max_slope = a.max_slope,
                     .cell_size = s.cell_size,
                     .cell_height = s.cell_height,
                     .tile_size = s.tile_size,
                     .max_edge_length = s.max_edge_length,
                     .max_simplification = s.max_simplification,
                     .min_region_cells = s.min_region_cells,
                     .merge_region_cells = s.merge_region_cells,
                     .detail_sample_distance = s.detail_sample_distance,
                     .detail_max_error = s.detail_max_error,
                     .dynamic_obstacles = s.dynamic_obstacles ? 1u : 0u,
                     .max_obstacles = s.max_obstacles,
                     .origin = { origin.x, origin.y, origin.z },
                     .max_tiles = max_tiles };
        }

        nav_mesh_desc desc_of( const nf::nav_info& i, std::string name )
        {
            nav_mesh_desc d;
            d.agent = { .name = std::move( name ), .radius = i.radius, .height = i.height, .max_climb = i.max_climb, .max_slope = i.max_slope };
            d.settings = { .cell_size = i.cell_size,
                           .cell_height = i.cell_height,
                           .tile_size = i.tile_size,
                           .max_edge_length = i.max_edge_length,
                           .max_simplification = i.max_simplification,
                           .min_region_cells = i.min_region_cells,
                           .merge_region_cells = i.merge_region_cells,
                           .detail_sample_distance = i.detail_sample_distance,
                           .detail_max_error = i.detail_max_error,
                           .dynamic_obstacles = i.dynamic_obstacles != 0,
                           .max_obstacles = i.max_obstacles };
            d.origin = glm::vec3( i.origin[ 0 ], i.origin[ 1 ], i.origin[ 2 ] );
            d.max_tiles = i.max_tiles;
            return d;
        }

        nf::link_record record_of( const off_mesh_link& l ) noexcept
        {
            return { .start = { l.start.x, l.start.y, l.start.z },
                     .end = { l.end.x, l.end.y, l.end.z },
                     .radius = l.radius,
                     .bidirectional = l.bidirectional ? 1u : 0u,
                     .area = l.area,
                     .kind = static_cast<u32>( l.kind ) };
        }

        std::optional<off_mesh_link> link_of( const nf::link_record& r ) noexcept
        {
            if( r.area >= area_count || r.kind > static_cast<u32>( link_kind::climb ) )
            {
                return std::nullopt;
            }
            return off_mesh_link{ .start = glm::vec3( r.start[ 0 ], r.start[ 1 ], r.start[ 2 ] ),
                                  .end = glm::vec3( r.end[ 0 ], r.end[ 1 ], r.end[ 2 ] ),
                                  .radius = r.radius,
                                  .bidirectional = r.bidirectional != 0,
                                  .area = static_cast<area_id>( r.area ),
                                  .kind = static_cast<link_kind>( r.kind ) };
        }

        // チャンクを T の並びとして読む(無ければ空。大きさが合わなければ無し)
        template <class T>
        std::optional<std::span<const T>> records( const asset::chunk_file::view& v, u32 id ) noexcept
        {
            const std::span<const std::byte> bytes = v.bytes( id );
            if( bytes.empty() )
            {
                return std::span<const T>();
            }
            const std::span<const T> out = v.chunk<T>( id );
            return out.empty() ? std::nullopt : std::optional( out );
        }

        // タイルの持ち方(焼いたものか中間データか)の、持っているほうに f を
        template <class Mesh, class F>
        decltype( auto ) with_tiles( Mesh& m, F&& f )
        {
            return m.obstacles != nullptr ? f( *m.obstacles ) : f( *m.baked );
        }
    }

    nav_mesh::nav_mesh( std::unique_ptr<impl> m ) : m_impl( std::move( m ) ) {}
    nav_mesh::nav_mesh( nav_mesh&& ) noexcept = default;
    nav_mesh& nav_mesh::operator=( nav_mesh&& ) noexcept = default;
    nav_mesh::~nav_mesh() = default;

    result<nav_mesh> nav_mesh::create( const nav_mesh_desc& desc )
    {
        if( !( desc.settings.cell_size > 0.0f ) || !( desc.settings.cell_height > 0.0f ) || desc.settings.tile_size < 8 )
        {
            return make_error( "NavMesh の作り方が正しくありません(cell_size・cell_height は正、tile_size は 8 以上)" );
        }
        if( !( desc.agent.radius >= 0.0f ) || !( desc.agent.height > 0.0f ) || !( desc.agent.max_climb >= 0.0f ) )
        {
            return make_error( "エージェントの大きさが正しくありません" );
        }
        const u32 tile_count = std::bit_ceil( std::max( desc.max_tiles, 1u ) );
        const u32 tile_bits = static_cast<u32>( std::countr_zero( tile_count ) );
        if( tile_bits > max_tile_bits )
        {
            return make_error( std::format( "NavMesh のタイルが多すぎます({} 枚。上限 {} 枚)", desc.max_tiles, 1u << max_tile_bits ) );
        }
        auto m = std::make_unique<impl>();
        m->mesh.reset( dtAllocNavMesh() );
        if( !m->mesh )
        {
            return make_error( "NavMesh のメモリを取れません" );
        }
        const float width = desc.settings.cell_size * static_cast<float>( desc.settings.tile_size );
        dtNavMeshParams params{};
        params.orig[ 0 ] = desc.origin.x;
        params.orig[ 1 ] = desc.origin.y;
        params.orig[ 2 ] = desc.origin.z;
        params.tileWidth = width;
        params.tileHeight = width;
        params.maxTiles = static_cast<int>( tile_count );
        params.maxPolys = 1 << ( ref_bits - tile_bits );
        if( dtStatusFailed( m->mesh->init( &params ) ) )
        {
            return make_error( "NavMesh を初期化できません" );
        }
        m->agent = desc.agent;
        m->settings = desc.settings;
        m->origin = desc.origin;
        m->max_tiles = tile_count;
        if( desc.settings.dynamic_obstacles )
        {
            auto parts = create_tile_cache( desc, tile_count );
            if( !parts )
            {
                return parts.error();
            }
            m->obstacles.reset( new obstacle_tiles( *m, std::move( *parts ) ) );
        }
        else
        {
            m->baked.reset( new baked_tiles( *m ) );
        }
        return nav_mesh( std::move( m ) );
    }

    result<nav_mesh> nav_mesh::from_layers( const nav_mesh_desc& desc, std::span<const tile_layer> layers, std::span<const off_mesh_link> link_list )
    {
        if( !desc.settings.dynamic_obstacles )
        {
            return make_error( "中間データから作る NavMesh は動く障害物を使います(build_settings::dynamic_obstacles)" );
        }
        auto mesh = create( desc );
        if( !mesh )
        {
            return mesh;
        }
        obstacle_tiles& target = *mesh->m_impl->obstacles;
        for( const tile_layer& l : layers )
        {
            if( auto added = target.add_layer( l.at, l.layer, l.data ); !added )
            {
                return added.error();
            }
        }
        mesh->set_links( link_list );   // タイルを作る前に
        if( auto built = target.build(); !built )
        {
            return built.error();
        }
        return mesh;
    }

    result<nav_mesh> nav_mesh::clone() const
    {
        auto copy = create( { m_impl->agent, m_impl->settings, m_impl->origin, m_impl->max_tiles } );
        if( !copy )
        {
            return copy;
        }
        copy->m_impl->id = m_impl->id;
        copy->set_links( m_impl->links );   // 中間データからタイルを作る前に
        const result<void> copied = m_impl->obstacles != nullptr ? copy->m_impl->obstacles->copy_from( *m_impl->obstacles )
                                                                 : copy->m_impl->baked->copy_from( *m_impl->baked );
        if( !copied )
        {
            return copied.error();
        }
        return copy;
    }

    baked_tiles* nav_mesh::baked() noexcept { return m_impl->baked.get(); }
    const baked_tiles* nav_mesh::baked() const noexcept { return m_impl->baked.get(); }
    obstacle_tiles* nav_mesh::obstacles() noexcept { return m_impl->obstacles.get(); }
    const obstacle_tiles* nav_mesh::obstacles() const noexcept { return m_impl->obstacles.get(); }

    // --- タイル ---

    bool nav_mesh::has_tile( tile_coord at ) const
    {
        return with_tiles( *m_impl, [ & ]( const auto& t ) { return t.has( at ); } );
    }

    std::vector<tile_coord> nav_mesh::tiles() const
    {
        return with_tiles( *m_impl, []( const auto& t ) { return t.coords(); } );
    }

    // --- off-mesh link ---

    void nav_mesh::set_links( std::span<const off_mesh_link> all )
    {
        m_impl->links.assign( all.begin(), all.end() );
        if( obstacle_tiles* o = obstacles() )   // 中間データから作るタイルに足す(焼いたタイルはデータに入っている)
        {
            o->set_links( m_impl->links );
        }
    }

    std::span<const off_mesh_link> nav_mesh::links() const noexcept { return m_impl->links; }

    u32 nav_mesh::polygon_count() const
    {
        u32 count = 0;
        const dtNavMesh& mesh = *m_impl->mesh;
        for( int i = 0; i < mesh.getMaxTiles(); ++i )
        {
            if( const dtMeshTile* t = mesh.getTile( i ); t != nullptr && t->header != nullptr )
            {
                count += static_cast<u32>( t->header->polyCount - t->header->offMeshConCount );
            }
        }
        return count;
    }

    tile_coord nav_mesh::tile_of( const glm::vec3& position ) const noexcept
    {
        const float width = tile_width();
        return { static_cast<i32>( std::floor( ( position.x - m_impl->origin.x ) / width ) ),
                 static_cast<i32>( std::floor( ( position.z - m_impl->origin.z ) / width ) ) };
    }

    float nav_mesh::tile_width() const noexcept { return m_impl->settings.cell_size * static_cast<float>( m_impl->settings.tile_size ); }
    const agent_type& nav_mesh::agent() const noexcept { return m_impl->agent; }
    const build_settings& nav_mesh::settings() const noexcept { return m_impl->settings; }
    glm::vec3 nav_mesh::origin() const noexcept { return m_impl->origin; }
    const guid& nav_mesh::id() const noexcept { return m_impl->id; }

    std::optional<glm::vec3> nav_mesh::intersect( const glm::vec3& origin_point, const glm::vec3& direction, float max_distance ) const
    {
        // 光線と箱(slab)。当たる範囲 [near, far] が best より手前にあるか
        const auto hits_box = [ & ]( const float* lo, const float* hi, float best ) {
            float t0 = 0.0f;
            float t1 = best;
            for( int axis = 0; axis < 3; ++axis )
            {
                const float d = direction[ axis ];
                const float o = origin_point[ axis ];
                if( std::abs( d ) < 1e-8f )
                {
                    if( o < lo[ axis ] || o > hi[ axis ] )
                    {
                        return false;
                    }
                    continue;
                }
                float a = ( lo[ axis ] - o ) / d;
                float b = ( hi[ axis ] - o ) / d;
                if( a > b )
                {
                    std::swap( a, b );
                }
                t0 = std::max( t0, a );
                t1 = std::min( t1, b );
                if( t0 > t1 )
                {
                    return false;
                }
            }
            return true;
        };
        // 光線と三角形(Möller–Trumbore。裏からも当てる)
        const auto hits_triangle = [ & ]( const glm::vec3& a, const glm::vec3& b, const glm::vec3& c ) -> std::optional<float> {
            const glm::vec3 e1 = b - a;
            const glm::vec3 e2 = c - a;
            const glm::vec3 p = glm::cross( direction, e2 );
            const float det = glm::dot( e1, p );
            if( std::abs( det ) < 1e-10f )
            {
                return std::nullopt;
            }
            const float inv = 1.0f / det;
            const glm::vec3 s = origin_point - a;
            const float u = glm::dot( s, p ) * inv;
            const glm::vec3 q = glm::cross( s, e1 );
            const float v = glm::dot( direction, q ) * inv;
            if( u < 0.0f || v < 0.0f || u + v > 1.0f )
            {
                return std::nullopt;
            }
            const float t = glm::dot( e2, q ) * inv;
            return t >= 0.0f ? std::optional<float>( t ) : std::nullopt;
        };

        const dtNavMesh& mesh = *m_impl->mesh;
        float best = max_distance;
        bool found = false;
        for( int i = 0; i < mesh.getMaxTiles(); ++i )
        {
            const dtMeshTile* t = mesh.getTile( i );
            if( t == nullptr || t->header == nullptr || !hits_box( t->header->bmin, t->header->bmax, best ) )
            {
                continue;
            }
            for( int p = 0; p < t->header->polyCount; ++p )
            {
                const dtPoly& poly = t->polys[ p ];
                if( poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION )
                {
                    continue;
                }
                const auto vertex = [ & ]( int v ) { return glm::make_vec3( &t->verts[ poly.verts[ v ] * 3 ] ); };
                for( int v = 2; v < poly.vertCount; ++v )
                {
                    if( const auto hit = hits_triangle( vertex( 0 ), vertex( v - 1 ), vertex( v ) ); hit && *hit < best )
                    {
                        best = *hit;
                        found = true;
                    }
                }
            }
        }
        return found ? std::optional<glm::vec3>( origin_point + direction * best ) : std::nullopt;
    }

    void nav_mesh::for_each_polygon( const std::function<void( std::span<const glm::vec3> points, area_id area )>& visit ) const
    {
        const dtNavMesh& mesh = *m_impl->mesh;
        std::vector<glm::vec3> points;
        for( int i = 0; i < mesh.getMaxTiles(); ++i )
        {
            const dtMeshTile* t = mesh.getTile( i );
            if( t == nullptr || t->header == nullptr )
            {
                continue;
            }
            for( int p = 0; p < t->header->polyCount; ++p )
            {
                const dtPoly& poly = t->polys[ p ];
                if( poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION )
                {
                    continue;
                }
                points.clear();
                for( int v = 0; v < poly.vertCount; ++v )
                {
                    const float* f = &t->verts[ poly.verts[ v ] * 3 ];
                    points.emplace_back( f[ 0 ], f[ 1 ], f[ 2 ] );
                }
                visit( points, poly.getArea() );
            }
        }
    }

    // --- .nnav ---

    std::vector<std::byte> nav_mesh::write() const
    {
        const nf::nav_info info = info_of( m_impl->agent, m_impl->settings, m_impl->origin, m_impl->max_tiles );
        std::vector<nf::link_record> link_rows;
        link_rows.reserve( m_impl->links.size() );
        for( const off_mesh_link& l : m_impl->links )
        {
            link_rows.push_back( record_of( l ) );
        }
        nnav_tile_writer tile_rows;
        with_tiles( *m_impl, [ & ]( const auto& t ) { t.write( tile_rows ); } );
        asset::chunk_file::writer w;
        w.add_value( nf::chunk_info, info );
        w.add( nf::chunk_name, std::span<const char>( m_impl->agent.name ) );
        w.add( nf::chunk_links, link_rows );
        w.add( nf::chunk_tiles, tile_rows.records );
        w.add( nf::chunk_data, tile_rows.data );
        return w.finish( nf::magic, nf::version, m_impl->id );
    }

    result<nav_mesh> nav_mesh::read( std::span<const std::byte> file )
    {
        auto v = asset::chunk_file::view::open( file, nf::magic, nf::version, "NavMesh" );
        if( !v )
        {
            return v.error();
        }
        const std::span<const nf::nav_info> info = v->chunk<nf::nav_info>( nf::chunk_info );
        const std::span<const std::byte> name = v->bytes( nf::chunk_name );
        const auto link_rows = records<nf::link_record>( *v, nf::chunk_links );
        const auto tile_rows = records<nf::tile_record>( *v, nf::chunk_tiles );
        if( info.size() != 1 || name.size() > 256 || !link_rows || !tile_rows )
        {
            return make_error( "NavMesh のファイルが壊れています" );
        }
        std::vector<off_mesh_link> all_links;
        for( const nf::link_record& r : *link_rows )
        {
            const std::optional<off_mesh_link> l = link_of( r );
            if( !l )
            {
                return make_error( "NavMesh のファイルの off-mesh link が壊れています" );
            }
            all_links.push_back( *l );
        }
        auto mesh = create( desc_of( info[ 0 ], std::string( reinterpret_cast<const char*>( name.data() ), name.size() ) ) );
        if( !mesh )
        {
            return mesh.error();
        }
        mesh->m_impl->id = v->asset_guid();
        mesh->set_links( all_links );   // 中間データからタイルを作る前に
        const nnav_tile_reader reader{ .records = *tile_rows, .data = v->bytes( nf::chunk_data ) };
        if( auto loaded = with_tiles( *mesh->m_impl, [ & ]( auto& t ) { return t.read( reader ); } ); !loaded )
        {
            return loaded.error();
        }
        return mesh;
    }

    result<nav_mesh> nav_mesh::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto mesh = read( file );
        if( mesh )
        {
            mesh->m_impl->id = asset_id;
        }
        return mesh;
    }
}
