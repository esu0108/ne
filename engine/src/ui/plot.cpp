#include "ne/ui/plot.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace ne::ui
{
    void waveform_summary::assign( std::span<const float> values )
    {
        m_samples.assign( values.begin(), values.end() );
        m_levels.clear();
        build_levels( 0 );
    }

    void waveform_summary::append( std::span<const float> values )
    {
        const std::size_t from = m_samples.size();
        m_samples.insert( m_samples.end(), values.begin(), values.end() );
        build_levels( from );
    }

    void waveform_summary::clear() noexcept
    {
        m_samples.clear();
        m_levels.clear();
    }

    void waveform_summary::build_levels( std::size_t )
    {
        // 各段の、まだ求めていない区切り(すべてのサンプルがそろったもの)だけを、下の段の2つから求める
        const std::size_t n = m_samples.size();
        for( std::size_t k = 1; ( std::size_t( 1 ) << k ) <= n; ++k )
        {
            if( m_levels.size() < k )
            {
                m_levels.emplace_back();
            }
            std::vector<glm::vec2>& level = m_levels[ k - 1 ];
            const std::size_t count = n >> k;
            level.reserve( count );
            for( std::size_t i = level.size(); i < count; ++i )
            {
                glm::vec2 a, b;
                if( k == 1 )
                {
                    const float x = m_samples[ 2 * i ];
                    const float y = m_samples[ 2 * i + 1 ];
                    a = glm::vec2( x );
                    b = glm::vec2( y );
                }
                else
                {
                    a = m_levels[ k - 2 ][ 2 * i ];
                    b = m_levels[ k - 2 ][ 2 * i + 1 ];
                }
                level.push_back( { std::min( a.x, b.x ), std::max( a.y, b.y ) } );
            }
        }
    }

    value_range waveform_summary::range( std::size_t begin, std::size_t end ) const noexcept
    {
        end = std::min( end, m_samples.size() );
        value_range r{ std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest() };
        while( begin < end )
        {
            // begin から始まり、end を越えない一番大きな区切り
            std::size_t k = begin == 0 ? 63 : static_cast<std::size_t>( std::countr_zero( begin ) );
            k = std::min( { k, static_cast<std::size_t>( std::bit_width( end - begin ) - 1 ), m_levels.size() } );
            if( k == 0 )
            {
                const float v = m_samples[ begin ];
                r.min = std::min( r.min, v );
                r.max = std::max( r.max, v );
                ++begin;
                continue;
            }
            const glm::vec2 v = m_levels[ k - 1 ][ begin >> k ];
            r.min = std::min( r.min, v.x );
            r.max = std::max( r.max, v.y );
            begin += std::size_t( 1 ) << k;
        }
        return r;
    }
}
