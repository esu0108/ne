#include "ne/terrain/lod_tree.h"

#include <algorithm>
#include <limits>

namespace ne::terrain
{
    namespace
    {
        bool in_frustum( const math::frustum& frustum, const math::box& b ) noexcept
        {
            for( const glm::vec4& plane : frustum.planes )
            {
                // 平面の内側に一番出ている角(正の頂点)が外なら、箱は全部外
                const glm::vec3 p( plane.x >= 0.0f ? b.max.x : b.min.x, plane.y >= 0.0f ? b.max.y : b.min.y, plane.z >= 0.0f ? b.max.z : b.min.z );
                if( glm::dot( glm::vec3( plane ), p ) + plane.w < 0.0f )
                {
                    return false;
                }
            }
            return true;
        }

        bool touches_sphere( const math::box& b, const glm::vec3& center, float radius ) noexcept
        {
            const glm::vec3 nearest = glm::clamp( center, b.min, b.max );
            const glm::vec3 d = nearest - center;
            return glm::dot( d, d ) <= radius * radius;
        }
    }

    lod_range lod_range_of( const lod_settings& settings, u32 level ) noexcept
    {
        const float end = std::max( settings.detail_distance, 1.0f ) * float( 1u << std::min( level, 30u ) );
        const float ratio = std::clamp( settings.morph_ratio, 0.0f, 0.9f );
        return { end * ( 1.0f - ratio ), end };
    }

    void lod_tree::rebuild( const height_field& field )
    {
        m_levels.clear();
        if( field.empty() )
        {
            return;
        }
        m_origin = field.origin();
        m_size = field.size();
        m_tile_size = float( tile_cells ) * field.spacing();

        level_data leaves{ field.tiles_x(), field.tiles_z(), {}, {} };
        leaves.ranges.resize( std::size_t( leaves.nodes_x ) * leaves.nodes_z );
        leaves.wet.resize( leaves.ranges.size(), 0 );
        m_levels.push_back( std::move( leaves ) );
        while( m_levels.back().nodes_x > 1 || m_levels.back().nodes_z > 1 )
        {
            const level_data& child = m_levels.back();
            level_data parent{ ( child.nodes_x + 1 ) / 2, ( child.nodes_z + 1 ) / 2, {}, {} };
            parent.ranges.resize( std::size_t( parent.nodes_x ) * parent.nodes_z );
            parent.wet.resize( parent.ranges.size(), 0 );
            m_levels.push_back( std::move( parent ) );
        }

        std::vector<u32> all( std::size_t( field.tiles_x() ) * field.tiles_z() );
        for( u32 i = 0; i < all.size(); ++i )
        {
            all[ i ] = i;
        }
        update( field, all );
    }

    void lod_tree::update( const height_field& field, std::span<const u32> tiles )
    {
        if( m_levels.empty() )
        {
            return;
        }
        level_data& leaves = m_levels[ 0 ];
        for( const u32 tile : tiles )
        {
            const sample_rect r = field.tile_samples( tile );
            float lo = std::numeric_limits<float>::max();
            float hi = std::numeric_limits<float>::lowest();
            bool wet = false;
            const std::span<const float> heights = field.heights();
            const std::span<const float> surfaces = field.surface();
            for( u32 z = r.z0; z < r.z1; ++z )
            {
                const std::size_t row_start = std::size_t( z ) * field.samples_x();
                for( u32 x = r.x0; x < r.x1; ++x )
                {
                    const float ground = heights[ row_start + x ];
                    const float water = surfaces[ row_start + x ];
                    lo = std::min( lo, ground );
                    hi = std::max( { hi, ground, water } );
                    wet = wet || water > ground;
                }
            }
            leaves.ranges[ tile ] = { lo, hi };
            leaves.wet[ tile ] = wet ? 1 : 0;
        }
        for( const u32 tile : tiles )
        {
            update_parents( 0, tile % leaves.nodes_x, tile / leaves.nodes_x );
        }
    }

    void lod_tree::update_parents( u32 level, u32 x, u32 z )
    {
        while( level + 1 < m_levels.size() )
        {
            const level_data& child = m_levels[ level ];
            level_data& parent = m_levels[ level + 1 ];
            const u32 px = x / 2;
            const u32 pz = z / 2;
            glm::vec2 range( std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest() );
            u8 wet = 0;
            for( u32 cz = pz * 2; cz < std::min( pz * 2 + 2, child.nodes_z ); ++cz )
            {
                for( u32 cx = px * 2; cx < std::min( px * 2 + 2, child.nodes_x ); ++cx )
                {
                    const glm::vec2 c = child.ranges[ cx + cz * child.nodes_x ];
                    range = { std::min( range.x, c.x ), std::max( range.y, c.y ) };
                    wet = static_cast<u8>( wet | child.wet[ cx + cz * child.nodes_x ] );
                }
            }
            const std::size_t index = px + pz * parent.nodes_x;
            if( parent.ranges[ index ] == range && parent.wet[ index ] == wet )
            {
                return;   // 先祖も変わらない
            }
            parent.ranges[ index ] = range;
            parent.wet[ index ] = wet;
            ++level;
            x = px;
            z = pz;
        }
    }

    glm::vec2 lod_tree::height_range( u32 level, u32 x, u32 z ) const noexcept
    {
        const level_data& l = m_levels[ level ];
        return l.ranges[ x + z * l.nodes_x ];
    }

    bool lod_tree::has_water( u32 level, u32 x, u32 z ) const noexcept
    {
        const level_data& l = m_levels[ level ];
        return l.wet[ x + z * l.nodes_x ] != 0;
    }

    void lod_tree::copy_tops( std::vector<float>& out ) const
    {
        out.clear();
        for( const level_data& level : m_levels )
        {
            for( const glm::vec2& range : level.ranges )
            {
                out.push_back( range.y );
            }
        }
    }

    u32 lod_tree::first_node( u32 level ) const noexcept
    {
        std::size_t first = 0;
        for( u32 i = 0; i < level; ++i )
        {
            first += m_levels[ i ].ranges.size();
        }
        return static_cast<u32>( first );
    }

    void lod_tree::node_bounds( u32 level, u32 x, u32 z, glm::vec3& min, glm::vec3& max ) const noexcept
    {
        const float size = m_tile_size * float( 1u << level );
        const glm::vec2 lo = m_origin + glm::vec2( float( x ), float( z ) ) * size;
        const glm::vec2 hi = glm::min( lo + size, m_origin + m_size );
        const glm::vec2 h = height_range( level, x, z );
        min = { lo.x, h.x, lo.y };
        max = { hi.x, h.y, hi.y };
    }

    struct lod_tree::select_state
    {
        const lod_query& query;
        std::vector<lod_node>& out;

        math::box bounds_of( const lod_tree& tree, u32 level, u32 x, u32 z ) const
        {
            math::box b;
            tree.node_bounds( level, x, z, b.min, b.max );
            return b;
        }

        // 穴の縁より内側に収まる(選ばない)
        bool in_hole( const math::box& b ) const
        {
            return b.min.x > query.hole_min.x && b.min.z > query.hole_min.y && b.max.x < query.hole_max.x && b.max.z < query.hole_max.y;
        }

        // 水のあるノード(木の水か、外から足したフラグ)
        bool wet( const lod_tree& tree, u32 level, u32 x, u32 z ) const
        {
            return tree.has_water( level, x, z ) || ( query.extra_water != nullptr && query.extra_water->has( level, x, z ) );
        }

        void add( const lod_tree& tree, u32 level, u32 x, u32 z ) const
        {
            const float size = tree.m_tile_size * float( 1u << level );
            out.push_back( { tree.m_origin + glm::vec2( float( x ), float( z ) ) * size, size, level } );
        }
    };

    void lod_tree::select( const lod_query& query, std::vector<lod_node>& out ) const
    {
        if( m_levels.empty() )
        {
            return;
        }
        select_state state{ query, out };
        const u32 root = level_count() - 1;
        select_node( state, root, 0, 0 );
    }

    void lod_tree::select_node( select_state& state, u32 level, u32 x, u32 z ) const
    {
        const math::box b = state.bounds_of( *this, level, x, z );
        if( !in_frustum( state.query.frustum, b ) || state.in_hole( b ) || ( state.query.water && !state.wet( *this, level, x, z ) ) )
        {
            return;
        }
        if( level == 0 )
        {
            state.add( *this, level, x, z );
            return;
        }
        // 1 つ細かい LOD の範囲にかからなければ、この LOD で描く
        const float finer = lod_range_of( state.query.settings, level - 1 ).morph_end;
        if( !touches_sphere( b, state.query.lod_position, finer ) )
        {
            state.add( *this, level, x, z );
            return;
        }
        const level_data& children = m_levels[ level - 1 ];
        for( u32 cz = z * 2; cz < std::min( z * 2 + 2, children.nodes_z ); ++cz )
        {
            for( u32 cx = x * 2; cx < std::min( x * 2 + 2, children.nodes_x ); ++cx )
            {
                const math::box cb = state.bounds_of( *this, level - 1, cx, cz );
                if( touches_sphere( cb, state.query.lod_position, finer ) )
                {
                    select_node( state, level - 1, cx, cz );
                }
                else if( in_frustum( state.query.frustum, cb ) && !state.in_hole( cb ) && ( !state.query.water || state.wet( *this, level - 1, cx, cz ) ) )
                {
                    // 範囲の外の子: 子の大きさで描く(頂点が全部寄って、この LOD の形になる)
                    state.add( *this, level - 1, cx, cz );
                }
            }
        }
    }
}
