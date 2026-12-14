#include "ne/render/lightmap_atlas.h"

#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace ne::render
{
    namespace
    {
        constexpr u32 block = 4;

        u32 round_up_to_block( u32 value ) noexcept { return ( value + block - 1 ) / block * block; }

        u32 page_size_of( const lightmap_atlas_settings& settings ) noexcept { return std::max( round_up_to_block( settings.page_size ), block ); }

        // 1 ページの空き: 左から並ぶ段(x から width の幅は高さ y まで埋まっている)
        class skyline
        {
        public:
            explicit skyline( u32 size ) : m_size( size ), m_segments{ { 0, 0, size } } {}

            // size × size を置ける最も低い(同じなら左の)場所に置く。置けなければ無し
            std::optional<glm::uvec2> place( u32 size )
            {
                std::optional<std::size_t> best;
                u32 best_y = std::numeric_limits<u32>::max();
                for( std::size_t i = 0; i < m_segments.size(); ++i )
                {
                    const std::optional<u32> y = fit( i, size );
                    if( y && *y < best_y )
                    {
                        best = i;
                        best_y = *y;
                    }
                }
                if( !best )
                {
                    return std::nullopt;
                }
                const u32 x = m_segments[ *best ].x;
                raise( *best, size, best_y + size );
                return glm::uvec2( x, best_y );
            }

        private:
            struct segment
            {
                u32 x;
                u32 y;
                u32 width;
            };

            // 段 first の左端から size の幅に置くときの下端(はみ出すなら無し)
            std::optional<u32> fit( std::size_t first, u32 size ) const
            {
                if( m_segments[ first ].x + size > m_size )
                {
                    return std::nullopt;
                }
                u32 y = 0;
                u32 covered = 0;
                for( std::size_t i = first; covered < size; ++i )
                {
                    y = std::max( y, m_segments[ i ].y );
                    covered += m_segments[ i ].width;
                }
                return y + size <= m_size ? std::optional<u32>( y ) : std::nullopt;
            }

            // 段 first の左端から size の幅を高さ top にする(覆った段は縮めるか消す)
            void raise( std::size_t first, u32 size, u32 top )
            {
                const u32 x = m_segments[ first ].x;
                m_segments.insert( m_segments.begin() + static_cast<std::ptrdiff_t>( first ), { x, top, size } );
                const u32 end = x + size;
                std::size_t i = first + 1;
                while( i < m_segments.size() && m_segments[ i ].x < end )
                {
                    segment& s = m_segments[ i ];
                    const u32 s_end = s.x + s.width;
                    if( s_end <= end )
                    {
                        m_segments.erase( m_segments.begin() + static_cast<std::ptrdiff_t>( i ) );
                        continue;
                    }
                    s.width = s_end - end;
                    s.x = end;
                    break;
                }
                merge();
            }

            // 同じ高さで隣り合う段をつなぐ
            void merge()
            {
                for( std::size_t i = 0; i + 1 < m_segments.size(); )
                {
                    if( m_segments[ i ].y == m_segments[ i + 1 ].y )
                    {
                        m_segments[ i ].width += m_segments[ i + 1 ].width;
                        m_segments.erase( m_segments.begin() + static_cast<std::ptrdiff_t>( i + 1 ) );
                    }
                    else
                    {
                        ++i;
                    }
                }
            }

            u32 m_size;
            std::vector<segment> m_segments;
        };
    }

    u32 lightmap_size( const lightmap_request& request, const lightmap_atlas_settings& settings ) noexcept
    {
        const u32 page = page_size_of( settings );
        const u32 smallest = std::clamp( round_up_to_block( settings.min_size ), block, page );
        const float side = std::sqrt( std::max( request.surface_area, 0.0f ) ) * settings.texels_per_meter * std::max( request.scale, 0.0f );
        if( !( side < static_cast<float>( page ) ) )   // 大きすぎる・NaN
        {
            return page;
        }
        return std::clamp( round_up_to_block( static_cast<u32>( std::ceil( side ) ) ), smallest, page );
    }

    lightmap_atlas pack_lightmaps( std::span<const lightmap_request> requests, const lightmap_atlas_settings& settings )
    {
        lightmap_atlas atlas;
        atlas.placements.resize( requests.size() );
        std::vector<u32> sizes( requests.size() );
        for( std::size_t i = 0; i < requests.size(); ++i )
        {
            sizes[ i ] = lightmap_size( requests[ i ], settings );
        }
        std::vector<std::size_t> order( requests.size() );
        std::iota( order.begin(), order.end(), std::size_t{ 0 } );
        std::stable_sort( order.begin(), order.end(), [ & ]( std::size_t a, std::size_t b ) { return sizes[ a ] > sizes[ b ]; } );

        const u32 page_size = page_size_of( settings );
        const float inverse = 1.0f / static_cast<float>( page_size );
        std::vector<skyline> pages;
        for( const std::size_t i : order )
        {
            std::optional<glm::uvec2> at;
            u32 page = 0;
            while( page < pages.size() && !( at = pages[ page ].place( sizes[ i ] ) ) )
            {
                ++page;
            }
            if( !at )
            {
                at = pages.emplace_back( page_size ).place( sizes[ i ] );   // 大きさは page_size 以下なので必ず入る
            }
            const float scale = static_cast<float>( sizes[ i ] ) * inverse;
            atlas.placements[ i ] = { .page = page, .x = at->x, .y = at->y, .size = sizes[ i ],
                                      .scale_offset = glm::vec4( scale, scale, static_cast<float>( at->x ) * inverse, static_cast<float>( at->y ) * inverse ) };
        }
        atlas.page_count = static_cast<u32>( pages.size() );
        return atlas;
    }
}
