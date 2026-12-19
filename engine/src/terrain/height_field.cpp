#include "ne/terrain/height_field.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace ne::terrain
{
    namespace
    {
        // revision() はどの height_field でも重ならない(入れ替えた地形を、前の地形と取り違えない)
        u64 next_revision() noexcept
        {
            static std::atomic<u64> counter = 0;
            return counter.fetch_add( 1, std::memory_order_relaxed ) + 1;
        }

        u32 tile_count( u32 cells ) noexcept { return ( cells + tile_cells - 1 ) / tile_cells; }

        // サンプル [s0, s1) を含むタイルの範囲 [t0, t1](サンプルはタイルの両端に入るので、境目のサンプルは両隣のタイル)
        void tile_range( u32 s0, u32 s1, u32 tiles, u32& t0, u32& t1 ) noexcept
        {
            t0 = s0 > 0 ? ( s0 - 1 ) / tile_cells : 0;
            t1 = std::min( ( s1 - 1 ) / tile_cells, tiles - 1 );
        }

        // 描く水面を作るときの塊(サンプル)。塊ごとに周り range までの窓で一番近い水の中のサンプルを探す
        constexpr u32 shape_chunk = 128;

        // 描く水面の岸の作り方の range をサンプルの数に
        u32 shore_reach( const shore_settings& settings, float spacing ) noexcept
        {
            return spacing > 0.0f ? u32( std::ceil( std::max( settings.range, 0.0f ) / spacing ) ) : 0u;
        }
    }

    void shape_water( std::span<const float> ground, std::span<const float> water, std::span<float> out, u32 samples_x, u32 samples_z,
                      float spacing, const shore_settings& settings, sample_rect rect )
    {
        const std::size_t count = std::size_t( samples_x ) * samples_z;
        NE_ASSERT( ground.size() == count && water.size() == count && out.size() == count );
        if( ground.size() != count || water.size() != count || out.size() != count )
        {
            return;
        }
        rect.x1 = std::min( rect.x1, samples_x );
        rect.z1 = std::min( rect.z1, samples_z );
        if( rect.empty() )
        {
            return;
        }
        const u32 reach = shore_reach( settings, spacing );
        // 速さのため(Debug ビルドの添字の確認を通さない)、ポインタで読み書きする
        const float* ground_data = ground.data();
        const float* water_data = water.data();
        float* out_data = out.data();
        const float range = std::max( settings.range, 1e-3f );
        const i64 reach2 = i64( reach ) * reach;
        NE_ASSERT( reach2 < i64( std::numeric_limits<i32>::max() / 4 ) );

        // 窓の中の一番近い水の中のサンプル(dead reckoning: 前と後ろから 2 回なめて、隣の答えの位置との距離を比べる)。
        // 窓の周りに 1 サンプルの枠を足して、端の判定をしない(枠は「水が無い」のまま)
        constexpr i32 none = std::numeric_limits<i32>::max();
        std::vector<i32> seed_x;   // 一番近い水の中のサンプルの窓の中の位置
        std::vector<i32> seed_z;
        std::vector<i32> distance2;
        for( u32 cz0 = rect.z0; cz0 < rect.z1; cz0 += shape_chunk )
        {
            for( u32 cx0 = rect.x0; cx0 < rect.x1; cx0 += shape_chunk )
            {
                const u32 cx1 = std::min( cx0 + shape_chunk, rect.x1 );
                const u32 cz1 = std::min( cz0 + shape_chunk, rect.z1 );
                const u32 wx0 = cx0 > reach ? cx0 - reach : 0u;
                const u32 wz0 = cz0 > reach ? cz0 - reach : 0u;
                const u32 wx1 = std::min( cx1 + reach, samples_x );
                const u32 wz1 = std::min( cz1 + reach, samples_z );
                const std::size_t stride = wx1 - wx0 + 2;   // 枠を含む
                const std::size_t rows = wz1 - wz0 + 2;
                seed_x.assign( stride * rows, 0 );
                seed_z.assign( stride * rows, 0 );
                distance2.assign( stride * rows, none );
                std::size_t wet = 0;
                for( u32 z = wz0; z < wz1; ++z )
                {
                    const float* ground_row = ground_data + std::size_t( z ) * samples_x;
                    const float* water_row = water_data + std::size_t( z ) * samples_x;
                    for( u32 x = wx0; x < wx1; ++x )
                    {
                        if( water_row[ x ] > ground_row[ x ] )
                        {
                            const std::size_t l = std::size_t( z - wz0 + 1 ) * stride + ( x - wx0 + 1 );
                            seed_x[ l ] = i32( x - wx0 + 1 );
                            seed_z[ l ] = i32( z - wz0 + 1 );
                            distance2[ l ] = 0;
                            ++wet;
                        }
                    }
                }
                // 窓に水の中と外の両方があるときだけ探す(陸だけ・海の中だけの塊はすぐ決まる)
                const std::size_t inside = std::size_t( wx1 - wx0 ) * ( wz1 - wz0 );
                if( wet > 0 && wet < inside )
                {
                    i32* sx = seed_x.data();
                    i32* sz = seed_z.data();
                    i32* d2 = distance2.data();
                    const i32 limit = i32( reach2 );
                    const auto relax = [ & ]( std::size_t l, std::size_t from, i32 x, i32 z ) {
                        if( d2[ from ] == none )
                        {
                            return;
                        }
                        const i32 dx = sx[ from ] - x;
                        const i32 dz = sz[ from ] - z;
                        const i32 d = dx * dx + dz * dz;
                        if( d < d2[ l ] && d <= limit )
                        {
                            d2[ l ] = d;
                            sx[ l ] = sx[ from ];
                            sz[ l ] = sz[ from ];
                        }
                    };
                    for( std::size_t z = 1; z + 1 < rows; ++z )
                    {
                        for( std::size_t x = 1; x + 1 < stride; ++x )
                        {
                            const std::size_t l = z * stride + x;
                            if( d2[ l ] == 0 )
                            {
                                continue;
                            }
                            relax( l, l - stride - 1, i32( x ), i32( z ) );
                            relax( l, l - stride, i32( x ), i32( z ) );
                            relax( l, l - stride + 1, i32( x ), i32( z ) );
                            relax( l, l - 1, i32( x ), i32( z ) );
                        }
                    }
                    for( std::size_t z = rows - 2; z >= 1; --z )
                    {
                        for( std::size_t x = stride - 2; x >= 1; --x )
                        {
                            const std::size_t l = z * stride + x;
                            if( d2[ l ] == 0 )
                            {
                                continue;
                            }
                            relax( l, l + stride + 1, i32( x ), i32( z ) );
                            relax( l, l + stride, i32( x ), i32( z ) );
                            relax( l, l + stride - 1, i32( x ), i32( z ) );
                            relax( l, l + 1, i32( x ), i32( z ) );
                        }
                    }
                }
                const i32* d2 = distance2.data();
                const i32* found_x = seed_x.data();
                const i32* found_z = seed_z.data();
                for( u32 z = cz0; z < cz1; ++z )
                {
                    const std::size_t row = std::size_t( z ) * samples_x;
                    for( u32 x = cx0; x < cx1; ++x )
                    {
                        const std::size_t g = row + x;
                        if( water_data[ g ] > ground_data[ g ] )
                        {
                            out_data[ g ] = water_data[ g ];
                            continue;
                        }
                        float level = ground_data[ g ] - settings.max_depth;
                        const std::size_t l = std::size_t( z - wz0 + 1 ) * stride + ( x - wx0 + 1 );
                        if( d2[ l ] != none )
                        {
                            const std::size_t sg = std::size_t( wz0 + u32( found_z[ l ] ) - 1 ) * samples_x + wx0 + u32( found_x[ l ] ) - 1;
                            const float d = std::sqrt( float( d2[ l ] ) ) * spacing;
                            if( d <= range )
                            {
                                const float depth = settings.min_depth + ( settings.max_depth - settings.min_depth ) * ( d / range );
                                level = std::min( water_data[ sg ], ground_data[ g ] - depth );
                            }
                        }
                        out_data[ g ] = level;
                    }
                }
            }
        }
    }

    height_field::height_field( const height_field_desc& field_desc, float initial_height ) : m_desc( field_desc )
    {
        NE_ASSERT( field_desc.cells_x > 0 && field_desc.cells_z > 0 && field_desc.spacing > 0.0f );
        m_heights.assign( std::size_t( samples_x() ) * samples_z(), initial_height );
        m_water.assign( m_heights.size(), no_water );
        m_surface.assign( m_heights.size(), initial_height - field_desc.shore.max_depth );   // 水が無い: どこも地面の max_depth 下
        m_dirty.assign( std::size_t( tiles_x() ) * tiles_z(), 0 );
        m_reset = true;
        m_revision = next_revision();
    }

    glm::vec2 height_field::size() const noexcept
    {
        return glm::vec2( float( m_desc.cells_x ), float( m_desc.cells_z ) ) * m_desc.spacing;
    }

    u32 height_field::tiles_x() const noexcept { return tile_count( m_desc.cells_x ); }
    u32 height_field::tiles_z() const noexcept { return tile_count( m_desc.cells_z ); }

    sample_rect height_field::tile_samples( u32 tile ) const noexcept
    {
        const u32 tx = tile % tiles_x();
        const u32 tz = tile / tiles_x();
        const u32 x0 = tx * tile_cells;
        const u32 z0 = tz * tile_cells;
        return { x0, z0, std::min( x0 + tile_cells + 1, samples_x() ), std::min( z0 + tile_cells + 1, samples_z() ) };
    }

    float height_field::sample( u32 x, u32 z ) const noexcept
    {
        if( m_heights.empty() )
        {
            return 0.0f;
        }
        x = std::min( x, samples_x() - 1 );
        z = std::min( z, samples_z() - 1 );
        return m_heights[ std::size_t( z ) * samples_x() + x ];
    }

    float height_field::water_sample( u32 x, u32 z ) const noexcept
    {
        if( m_water.empty() )
        {
            return no_water;
        }
        x = std::min( x, samples_x() - 1 );
        z = std::min( z, samples_z() - 1 );
        return m_water[ std::size_t( z ) * samples_x() + x ];
    }

    float height_field::surface_sample( u32 x, u32 z ) const noexcept
    {
        if( m_surface.empty() )
        {
            return no_water;
        }
        x = std::min( x, samples_x() - 1 );
        z = std::min( z, samples_z() - 1 );
        return m_surface[ std::size_t( z ) * samples_x() + x ];
    }

    float height_field::water_at( glm::vec2 world_xz ) const noexcept
    {
        if( m_surface.empty() )
        {
            return no_water;
        }
        return bilinear( m_surface, world_xz );
    }

    float height_field::water_depth_at( glm::vec2 world_xz ) const noexcept
    {
        return m_surface.empty() ? 0.0f : std::max( water_at( world_xz ) - height_at( world_xz ), 0.0f );
    }

    glm::vec2 height_field::to_sample( glm::vec2 world_xz ) const noexcept { return ( world_xz - m_desc.origin ) / m_desc.spacing; }
    glm::vec2 height_field::to_world( glm::vec2 sample_xz ) const noexcept { return m_desc.origin + sample_xz * m_desc.spacing; }

    float height_field::height_at( glm::vec2 world_xz ) const noexcept
    {
        return m_heights.empty() ? 0.0f : bilinear( m_heights, world_xz );
    }

    float height_field::bilinear( std::span<const float> values, glm::vec2 world_xz ) const noexcept
    {
        const glm::vec2 s = glm::clamp( to_sample( world_xz ), glm::vec2( 0.0f ), glm::vec2( float( m_desc.cells_x ), float( m_desc.cells_z ) ) );
        const u32 x = std::min( u32( s.x ), m_desc.cells_x - 1 );
        const u32 z = std::min( u32( s.y ), m_desc.cells_z - 1 );
        const float fx = s.x - float( x );
        const float fz = s.y - float( z );
        const std::size_t i = std::size_t( z ) * samples_x() + x;
        const float h00 = values[ i ];
        const float h10 = values[ i + 1 ];
        const float h01 = values[ i + samples_x() ];
        const float h11 = values[ i + samples_x() + 1 ];
        return glm::mix( glm::mix( h00, h10, fx ), glm::mix( h01, h11, fx ), fz );
    }

    glm::vec3 height_field::normal_at( glm::vec2 world_xz ) const noexcept
    {
        const float d = m_desc.spacing;
        const float dx = height_at( world_xz + glm::vec2( d, 0.0f ) ) - height_at( world_xz - glm::vec2( d, 0.0f ) );
        const float dz = height_at( world_xz + glm::vec2( 0.0f, d ) ) - height_at( world_xz - glm::vec2( 0.0f, d ) );
        return glm::normalize( glm::vec3( -dx, 2.0f * d, -dz ) );
    }

    void height_field::set( u32 x, u32 z, float height )
    {
        if( x >= samples_x() || z >= samples_z() )
        {
            return;
        }
        m_heights[ std::size_t( z ) * samples_x() + x ] = height;
        mark( { x, z, x + 1, z + 1 } );
    }

    void height_field::assign( std::span<const float> new_heights )
    {
        NE_ASSERT( new_heights.size() == m_heights.size() );
        if( new_heights.size() != m_heights.size() )
        {
            return;
        }
        std::ranges::copy( new_heights, m_heights.begin() );
        mark( bounds() );
    }

    void height_field::assign_water( std::span<const float> new_water )
    {
        NE_ASSERT( new_water.size() == m_water.size() );
        if( new_water.size() != m_water.size() )
        {
            return;
        }
        std::ranges::copy( new_water, m_water.begin() );
        mark( bounds() );
    }

    void height_field::assign( std::span<const float> new_heights, std::span<const float> new_water )
    {
        NE_ASSERT( new_heights.size() == m_heights.size() && new_water.size() == m_water.size() );
        if( new_heights.size() != m_heights.size() || new_water.size() != m_water.size() )
        {
            return;
        }
        std::ranges::copy( new_heights, m_heights.begin() );
        std::ranges::copy( new_water, m_water.begin() );
        mark( bounds() );
    }

    sample_rect height_field::grow( sample_rect rect, u32 by ) const noexcept
    {
        rect.x0 = rect.x0 > by ? rect.x0 - by : 0u;
        rect.z0 = rect.z0 > by ? rect.z0 - by : 0u;
        rect.x1 = std::min( rect.x1 + by, samples_x() );
        rect.z1 = std::min( rect.z1 + by, samples_z() );
        return rect;
    }

    sample_rect height_field::shape( sample_rect rect )
    {
        rect = clip( rect );
        if( rect.empty() )
        {
            return {};
        }
        if( rect.x0 == 0 && rect.z0 == 0 && rect.x1 == samples_x() && rect.z1 == samples_z() )
        {
            shape_water( m_heights, m_water, m_surface, samples_x(), samples_z(), m_desc.spacing, m_desc.shore, rect );
            return rect;
        }
        // 作り直して、値が変わったサンプルを囲む長方形を返す(水から遠い所は地面が変わった所しか変わらない)
        std::vector<float> before;
        before.reserve( std::size_t( rect.x1 - rect.x0 ) * ( rect.z1 - rect.z0 ) );
        for( u32 z = rect.z0; z < rect.z1; ++z )
        {
            const float* row = m_surface.data() + std::size_t( z ) * samples_x();
            before.insert( before.end(), row + rect.x0, row + rect.x1 );
        }
        shape_water( m_heights, m_water, m_surface, samples_x(), samples_z(), m_desc.spacing, m_desc.shore, rect );
        sample_rect changed{ rect.x1, rect.z1, rect.x0, rect.z0 };
        std::size_t i = 0;
        for( u32 z = rect.z0; z < rect.z1; ++z )
        {
            const float* row = m_surface.data() + std::size_t( z ) * samples_x();
            for( u32 x = rect.x0; x < rect.x1; ++x, ++i )
            {
                if( row[ x ] != before[ i ] )
                {
                    changed = { std::min( changed.x0, x ), std::min( changed.z0, z ), std::max( changed.x1, x + 1 ), std::max( changed.z1, z + 1 ) };
                }
            }
        }
        return changed;
    }

    sample_rect height_field::clip( sample_rect rect ) const noexcept
    {
        rect.x1 = std::min( rect.x1, samples_x() );
        rect.z1 = std::min( rect.z1, samples_z() );
        if( m_heights.empty() || rect.empty() )
        {
            return {};
        }
        return rect;
    }

    void height_field::mark( sample_rect rect )
    {
        // 描く水面は周り range までが変わりうる(変わった所もタイルに記録する)
        const sample_rect changed = shape( grow( rect, shore_reach( m_desc.shore, m_desc.spacing ) ) );
        if( !changed.empty() )
        {
            rect = { std::min( rect.x0, changed.x0 ), std::min( rect.z0, changed.z0 ), std::max( rect.x1, changed.x1 ), std::max( rect.z1, changed.z1 ) };
        }
        m_revision = next_revision();
        if( m_reset )
        {
            return;   // 全部を送り直すので、タイルを数えなくてよい
        }
        u32 tx0 = 0;
        u32 tx1 = 0;
        u32 tz0 = 0;
        u32 tz1 = 0;
        tile_range( rect.x0, rect.x1, tiles_x(), tx0, tx1 );
        tile_range( rect.z0, rect.z1, tiles_z(), tz0, tz1 );
        for( u32 tz = tz0; tz <= tz1; ++tz )
        {
            for( u32 tx = tx0; tx <= tx1; ++tx )
            {
                const u32 tile = tx + tz * tiles_x();
                if( m_dirty[ tile ] == 0 )
                {
                    m_dirty[ tile ] = 1;
                    m_dirty_list.push_back( tile );
                }
            }
        }
    }

    height_field_changes height_field::take_changes()
    {
        height_field_changes changes;
        changes.reset = m_reset;
        if( !m_reset )
        {
            std::ranges::sort( m_dirty_list );
            changes.tiles = std::move( m_dirty_list );
        }
        for( const u32 tile : changes.tiles )
        {
            m_dirty[ tile ] = 0;
        }
        m_dirty_list.clear();
        m_reset = false;
        return changes;
    }
}
