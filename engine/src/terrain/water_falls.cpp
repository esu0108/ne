#include "ne/terrain/water_falls.h"

#include <algorithm>
#include <array>
#include <tuple>
#include <unordered_map>

#include <glm/glm.hpp>

namespace ne::terrain
{
    std::vector<waterfall> merge_fall_faces( std::span<const water_fall_face> faces, glm::vec2 origin, float spacing )
    {
        constexpr std::array<glm::ivec2, 4> steps = { glm::ivec2( 1, 0 ), glm::ivec2( -1, 0 ), glm::ivec2( 0, 1 ), glm::ivec2( 0, -1 ) };
        const auto key = []( i64 x, i64 z, u32 direction ) { return u64( x & 0xFFFFFF ) | u64( z & 0xFFFFFF ) << 24 | u64( direction ) << 48; };
        std::unordered_map<u64, std::size_t> at;
        at.reserve( faces.size() * 2 );
        for( std::size_t i = 0; i < faces.size(); ++i )
        {
            at.emplace( key( faces[ i ].x, faces[ i ].z, faces[ i ].direction & 3u ), i );
        }
        const auto find = [ & ]( i64 x, i64 z, u32 direction ) -> const water_fall_face* {
            if( x < 0 || z < 0 )
            {
                return nullptr;
            }
            const auto it = at.find( key( x, z, direction ) );
            return it == at.end() ? nullptr : &faces[ it->second ];
        };

        // 流れの向きに続く面を 1 つに(先頭 = 上流に同じ向きの面が無い面)
        struct chain
        {
            u32 x, z, direction;
            float top, drop, flow;
            u32 count;
        };
        std::vector<chain> chains;
        for( const water_fall_face& f : faces )
        {
            const u32 direction = f.direction & 3u;
            const glm::ivec2 step = steps[ direction ];
            if( find( i64( f.x ) - step.x, i64( f.z ) - step.y, direction ) != nullptr )
            {
                continue;   // 上流の面の続き
            }
            chain c{ f.x, f.z, direction, f.top, f.drop, f.flow, 1 };
            i64 x = f.x;
            i64 z = f.z;
            while( const water_fall_face* next = find( x + step.x, z + step.y, direction ) )
            {
                c.drop += next->drop;
                ++c.count;
                x += step.x;
                z += step.y;
                if( c.count > 64 )
                {
                    break;   // 輪にならない(水面は下がり続ける)が、念のため
                }
            }
            chains.push_back( c );
        }

        // 横に並ぶ、同じ向き・同じ上端の列の滝を 1 つに
        const auto along = []( const chain& c ) { return c.direction < 2 ? c.x : c.z; };
        const auto across = []( const chain& c ) { return c.direction < 2 ? c.z : c.x; };
        std::ranges::sort( chains, [ & ]( const chain& a, const chain& b ) {
            return std::tuple( a.direction, along( a ), across( a ) ) < std::tuple( b.direction, along( b ), across( b ) );
        } );
        std::vector<waterfall> out;
        for( std::size_t i = 0; i < chains.size(); )
        {
            std::size_t j = i + 1;
            while( j < chains.size() && chains[ j ].direction == chains[ i ].direction && along( chains[ j ] ) == along( chains[ i ] ) &&
                   across( chains[ j ] ) == across( chains[ j - 1 ] ) + 1 )
            {
                ++j;
            }
            const chain& first = chains[ i ];
            const glm::vec2 direction( steps[ first.direction ] );
            float top = 0.0f;
            float drop = 0.0f;
            float flow = 0.0f;
            u32 count = 0;
            for( std::size_t k = i; k < j; ++k )
            {
                top += chains[ k ].top;
                flow += chains[ k ].flow;
                drop = std::max( drop, chains[ k ].drop );
                count = std::max( count, chains[ k ].count );
            }
            const float n = float( j - i );
            const float middle = float( across( first ) ) + ( n - 1.0f ) * 0.5f;   // 横の真ん中(サンプル)
            const float face = float( along( first ) ) + 0.5f * ( first.direction == 0 || first.direction == 2 ? 1.0f : -1.0f );   // 滝の上端の面
            const glm::vec2 sample = first.direction < 2 ? glm::vec2( face, middle ) : glm::vec2( middle, face );
            const glm::vec2 xz = origin + sample * spacing;
            out.push_back( { .top = { xz.x, top / n, xz.y },
                             .direction = direction,
                             .width = n * spacing,
                             .height = drop,
                             .run = float( count - 1 ) * spacing,
                             .flow = flow / n } );
            i = j;
        }
        return out;
    }
}
