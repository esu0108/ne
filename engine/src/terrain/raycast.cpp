#include "ne/terrain/raycast.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ne::terrain
{
    namespace
    {
        constexpr float no_hit = std::numeric_limits<float>::max();

        // 光線と箱が重なる区間 [t0, t1](重ならなければ false)
        bool ray_box( const glm::vec3& origin, const glm::vec3& inverse, const glm::vec3& min, const glm::vec3& max, float t_max, float& t0, float& t1 )
        {
            t0 = 0.0f;
            t1 = t_max;
            for( int axis = 0; axis < 3; ++axis )
            {
                float a = ( min[ axis ] - origin[ axis ] ) * inverse[ axis ];
                float b = ( max[ axis ] - origin[ axis ] ) * inverse[ axis ];
                if( std::isnan( a ) || std::isnan( b ) )
                {
                    // 向きが 0 の軸で面の上にある(0 × ∞)。その軸では中にいるとみなす
                    if( origin[ axis ] < min[ axis ] || origin[ axis ] > max[ axis ] )
                    {
                        return false;
                    }
                    continue;
                }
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
        }

        // 三角形との交差(Möller–Trumbore。両面)。当たれば t
        float ray_triangle( const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c )
        {
            const glm::vec3 e1 = b - a;
            const glm::vec3 e2 = c - a;
            const glm::vec3 p = glm::cross( direction, e2 );
            const float det = glm::dot( e1, p );
            if( std::abs( det ) < 1e-12f )
            {
                return no_hit;
            }
            const float inv = 1.0f / det;
            const glm::vec3 s = origin - a;
            const float u = glm::dot( s, p ) * inv;
            if( u < -1e-6f || u > 1.0f + 1e-6f )
            {
                return no_hit;
            }
            const glm::vec3 q = glm::cross( s, e1 );
            const float v = glm::dot( direction, q ) * inv;
            if( v < -1e-6f || u + v > 1.0f + 1e-6f )
            {
                return no_hit;
            }
            const float t = glm::dot( e2, q ) * inv;
            return t >= 0.0f ? t : no_hit;
        }

        struct search
        {
            const height_field& field;
            const lod_tree& tree;
            glm::vec3 origin;
            glm::vec3 direction;
            glm::vec3 inverse;
            float best = no_hit;
            terrain_hit hit;

            // セル (x, z) の 2 つの三角形(描くときと同じ分け方: (0,0)(0,1)(1,0) と (1,0)(0,1)(1,1))
            void test_cell( u32 x, u32 z )
            {
                const auto corner = [ & ]( u32 cx, u32 cz ) {
                    const glm::vec2 w = field.to_world( glm::vec2( float( cx ), float( cz ) ) );
                    return glm::vec3( w.x, field.sample( cx, cz ), w.y );
                };
                const glm::vec3 p00 = corner( x, z );
                const glm::vec3 p01 = corner( x, z + 1 );
                const glm::vec3 p10 = corner( x + 1, z );
                const glm::vec3 p11 = corner( x + 1, z + 1 );
                const std::array<std::array<glm::vec3, 3>, 2> triangles = { { { p00, p01, p10 }, { p10, p01, p11 } } };
                for( const auto& tri : triangles )
                {
                    const float t = ray_triangle( origin, direction, tri[ 0 ], tri[ 1 ], tri[ 2 ] );
                    if( t < best )
                    {
                        best = t;
                        glm::vec3 n = glm::normalize( glm::cross( tri[ 1 ] - tri[ 0 ], tri[ 2 ] - tri[ 0 ] ) );
                        hit = { origin + direction * t, n.y < 0.0f ? -n : n, t, x, z };
                    }
                }
            }

            // タイルの中のセルを、光線が通る順にたどる(2D の DDA)
            void test_tile( u32 tile_x, u32 tile_z, float t0, float t1 )
            {
                const u32 x0 = tile_x * tile_cells;
                const u32 z0 = tile_z * tile_cells;
                const u32 x1 = std::min( x0 + tile_cells, field.cells_x() );
                const u32 z1 = std::min( z0 + tile_cells, field.cells_z() );

                const glm::vec3 start = origin + direction * t0;
                const glm::vec2 s = field.to_sample( { start.x, start.z } );
                const glm::vec2 d = glm::vec2( direction.x, direction.z ) / field.spacing();   // t あたりのサンプルの座標の変化
                i32 cx = std::clamp( i32( std::floor( s.x ) ), i32( x0 ), i32( x1 ) - 1 );
                i32 cz = std::clamp( i32( std::floor( s.y ) ), i32( z0 ), i32( z1 ) - 1 );
                const i32 step_x = d.x > 0.0f ? 1 : -1;
                const i32 step_z = d.y > 0.0f ? 1 : -1;
                // 次のセルの境目までの t
                const auto next = [ & ]( float sample, i32 cell, i32 step, float delta ) {
                    if( delta == 0.0f )
                    {
                        return no_hit;
                    }
                    const float boundary = float( step > 0 ? cell + 1 : cell );
                    return t0 + ( boundary - sample ) / delta;
                };
                float next_x = next( s.x, cx, step_x, d.x );
                float next_z = next( s.y, cz, step_z, d.y );
                const float delta_x = d.x != 0.0f ? std::abs( 1.0f / d.x ) : no_hit;
                const float delta_z = d.y != 0.0f ? std::abs( 1.0f / d.y ) : no_hit;

                for( ;; )
                {
                    test_cell( u32( cx ), u32( cz ) );
                    const float leave = std::min( next_x, next_z );
                    if( best <= leave || leave > t1 )
                    {
                        return;   // このセルで当たった(先のセルはもっと遠い)か、タイルを出た
                    }
                    if( next_x < next_z )
                    {
                        cx += step_x;
                        next_x += delta_x;
                    }
                    else
                    {
                        cz += step_z;
                        next_z += delta_z;
                    }
                    if( cx < i32( x0 ) || cx >= i32( x1 ) || cz < i32( z0 ) || cz >= i32( z1 ) )
                    {
                        return;
                    }
                }
            }

            void visit( u32 level, u32 x, u32 z, float max_t )
            {
                glm::vec3 min;
                glm::vec3 max;
                tree.node_bounds( level, x, z, min, max );
                float t0 = 0.0f;
                float t1 = 0.0f;
                if( !ray_box( origin, inverse, min, max, std::min( max_t, best ), t0, t1 ) )
                {
                    return;
                }
                if( level == 0 )
                {
                    test_tile( x, z, t0, t1 );
                    return;
                }
                // 子を光線が入る順に
                struct child
                {
                    u32 x;
                    u32 z;
                    float t;
                };
                std::array<child, 4> children{};
                u32 count = 0;
                for( u32 cz = z * 2; cz < std::min( z * 2 + 2, tree.nodes_z( level - 1 ) ); ++cz )
                {
                    for( u32 cx = x * 2; cx < std::min( x * 2 + 2, tree.nodes_x( level - 1 ) ); ++cx )
                    {
                        glm::vec3 cmin;
                        glm::vec3 cmax;
                        tree.node_bounds( level - 1, cx, cz, cmin, cmax );
                        float c0 = 0.0f;
                        float c1 = 0.0f;
                        if( ray_box( origin, inverse, cmin, cmax, std::min( max_t, best ), c0, c1 ) )
                        {
                            children[ count++ ] = { cx, cz, c0 };
                        }
                    }
                }
                std::sort( children.begin(), children.begin() + count, []( const child& a, const child& b ) { return a.t < b.t; } );
                for( u32 i = 0; i < count; ++i )
                {
                    if( children[ i ].t > best )
                    {
                        break;
                    }
                    visit( level - 1, children[ i ].x, children[ i ].z, max_t );
                }
            }
        };
    }

    std::optional<terrain_hit> raycast( const height_field& field, const lod_tree& tree, const glm::vec3& origin, const glm::vec3& direction,
                                        float max_distance )
    {
        if( field.empty() || tree.empty() || direction == glm::vec3( 0.0f ) )
        {
            return std::nullopt;
        }
        search s{ field, tree, origin, direction, 1.0f / direction };
        s.visit( tree.level_count() - 1, 0, 0, max_distance );
        if( s.best == no_hit || s.best > max_distance )
        {
            return std::nullopt;
        }
        return s.hit;
    }
}
