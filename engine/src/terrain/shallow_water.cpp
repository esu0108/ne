#include "ne/terrain/shallow_water.h"

#include "ne/core/assert.h"
#include "ne/job/job.h"

#include "interop/shallow_water.h"

#include <algorithm>
#include <cmath>

namespace ne::terrain
{
    namespace
    {
        // 並べられるなら jobs で、無ければこのスレッドで(range ごと)
        template <typename Fn>
        void for_each_range( job::scheduler* jobs, u32 count, Fn&& fn )
        {
            if( jobs != nullptr && count > 1 )
            {
                jobs->parallel_for( count, 1, [ & ]( job::range range, u32 ) { fn( range.begin, range.end ); } );
            }
            else
            {
                fn( 0u, count );
            }
        }
    }

    shallow_water::shallow_water( const height_field& field, const shallow_water_settings& water_settings )
        : m_settings( water_settings ), m_tiles( field.samples_x(), field.samples_z() ), m_spacing( field.spacing() )
    {
    }

    void shallow_water::set_sources( std::span<const water_source> sources )
    {
        m_source.clear();
        std::vector<u32> source_tiles;
        for( const water_source& s : sources )
        {
            if( s.x >= samples_x() || s.z >= samples_z() || s.flow <= 0.0f )
            {
                continue;
            }
            if( m_source.empty() )
            {
                m_source.assign( std::size_t( samples_x() ) * samples_z(), 0.0f );
            }
            m_source[ std::size_t( s.z ) * samples_x() + s.x ] += s.flow;
            source_tiles.push_back( m_tiles.tile_of( s.x, s.z ) );
        }
        m_tiles.set_source_tiles( std::move( source_tiles ) );   // 湧く量が変わった(全部起こす)
    }

    void shallow_water::set_source_scale( float scale )
    {
        scale = std::max( scale, 0.0f );
        if( scale != m_source_scale )
        {
            m_source_scale = scale;
            m_tiles.wake_all();
        }
    }

    void shallow_water::set_fixed( std::vector<u8> mask, float level )
    {
        NE_ASSERT( mask.empty() || mask.size() == std::size_t( samples_x() ) * samples_z() );
        m_fixed = mask.size() == std::size_t( samples_x() ) * samples_z() ? std::move( mask ) : std::vector<u8>{};
        m_fixed_level = level;
        std::vector<u8> excluded;
        if( !m_fixed.empty() )
        {
            excluded.assign( m_tiles.tile_count(), 1 );
            for( u32 z = 0; z < samples_z(); ++z )
            {
                for( u32 x = 0; x < samples_x(); ++x )
                {
                    if( !is_fixed( x, z ) )
                    {
                        excluded[ m_tiles.tile_of( x, z ) ] = 0;
                    }
                }
            }
        }
        m_tiles.set_excluded( std::move( excluded ) );
    }

    void shallow_water::set_edges( std::span<const water_edge> edges, float distance )
    {
        const std::size_t count = 2 * ( std::size_t( samples_x() ) + samples_z() );
        NE_ASSERT( edges.empty() || edges.size() == count );
        m_edges.assign( edges.size() == count ? edges.begin() : edges.end(), edges.end() );
        m_edge_distance = distance;
        m_tiles.wake_all();
    }

    water_edge shallow_water::edge_at( u32 x, u32 z ) const noexcept
    {
        if( m_edges.empty() )
        {
            return {};
        }
        // 角は両方の縁の水面の低いほう(低いほうへ流れ出る)
        const u32 a = shader::shallow_water::edge_index_z( x, z, samples_x(), samples_z() );
        const u32 b = shader::shallow_water::edge_index_x( x, z, samples_x(), samples_z() );
        if( a == shader::invalid_index )
        {
            return b == shader::invalid_index ? water_edge{} : m_edges[ b ];
        }
        return b == shader::invalid_index || m_edges[ a ].level <= m_edges[ b ].level ? m_edges[ a ] : m_edges[ b ];
    }

    float shallow_water::fixed_depth( const height_field& field, u32 x, u32 z ) const noexcept
    {
        return std::max( m_fixed_level - field.sample( x, z ), 0.0f );
    }

    shallow_water::tile_state& shallow_water::state_of( u32 slot )
    {
        if( slot >= m_states.size() )
        {
            m_states.resize( slot + 1 );
        }
        return m_states[ slot ];
    }

    void shallow_water::reset( u32 t )
    {
        tile_state& s = state_of( m_tiles.slot( t ) );
        s.depth.assign( tile * tile, 0.0f );
        s.east.assign( tile * tile, 0.0f );
        s.south.assign( tile * tile, 0.0f );
        s.east_old.assign( tile * tile, 0.0f );
        s.south_old.assign( tile * tile, 0.0f );
        s.limit.assign( tile * tile, 1.0f );
        s.west.assign( tile, 0.0f );
        s.north.assign( tile, 0.0f );
    }

    void shallow_water::fill_from( const height_field& field )
    {
        m_tiles.clear();
        m_outflow = 0.0;
        for( u32 z = 0; z < samples_z(); ++z )
        {
            for( u32 x = 0; x < samples_x(); ++x )
            {
                const float d = field.water_sample( x, z ) - field.sample( x, z );
                if( d <= 0.0f || is_fixed( x, z ) )
                {
                    continue;
                }
                const u32 t = m_tiles.tile_of( x, z );
                bool fresh = false;
                const u32 slot = m_tiles.take( t, &fresh );
                if( fresh )
                {
                    reset( t );
                }
                m_states[ slot ].depth[ local( x, z ) ] = d;
                water_tile_status& status = m_tiles.status( slot );
                status.wet = true;
                status.max_depth = std::max( status.max_depth, d );
            }
        }
        for( const u32 t : m_tiles.keep_ring() )
        {
            reset( t );
        }
    }

    shallow_water::tile_state* shallow_water::tile_at( u32 x, u32 z ) noexcept
    {
        const u32 slot = m_tiles.slot_at( x, z );
        return slot == water_tiles::no_slot ? nullptr : &m_states[ slot ];
    }

    const shallow_water::tile_state* shallow_water::tile_at( u32 x, u32 z ) const noexcept
    {
        const u32 slot = m_tiles.slot_at( x, z );
        return slot == water_tiles::no_slot ? nullptr : &m_states[ slot ];
    }

    bool shallow_water::asleep_at( u32 x, u32 z ) const noexcept
    {
        const u32 slot = m_tiles.slot_at( x, z );
        return slot != water_tiles::no_slot && m_tiles.asleep( slot );
    }

    float shallow_water::step( const height_field& field, float max_dt, job::scheduler* jobs )
    {
        NE_ASSERT( field.samples_x() == samples_x() && field.samples_z() == samples_z() );
        if( field.samples_x() != samples_x() || field.samples_z() != samples_z() || max_dt <= 0.0f )
        {
            return 0.0f;
        }
        for( const u32 t : m_tiles.keep_ring() )
        {
            reset( t );
        }
        m_tiles.take_released();   // write_water() は全部のタイルを見る
        m_tiles.collect_awake();
        const std::span<const u32> awake = m_tiles.awake();
        const u32 count = static_cast<u32>( awake.size() );
        // 眠っているタイルは、眠る前の速さで縁から流れ出ている(落ち着いた流れ)
        const double sleeping_drain = m_tiles.sleeping_drain();
        if( count == 0 )
        {
            m_outflow += sleeping_drain * max_dt;
            return max_dt;   // 全部が眠っている(落ち着いた)
        }

        // 1 ステップの時間: 起きているタイルの水深と、前のステップの面の水深(眠っているタイルと海は数えない)
        float deepest = 0.01f;
        for( const u32 t : awake )
        {
            const water_tile_status& status = m_tiles.status( m_tiles.slot( t ) );
            deepest = std::max( { deepest, status.face_depth, status.max_depth } );
        }
        const float g = m_settings.gravity;
        const float l = m_spacing;
        const float area = l * l;
        const float dt = std::min( { m_settings.courant * l / std::sqrt( g * deepest ), m_settings.max_step, max_dt } );
        const float n2 = m_settings.manning * m_settings.manning;
        const u32 sx = samples_x();
        const u32 sz = samples_z();

        // サンプルの水深(海は水面を保つ高さ。持っていないタイルは海か水の無い所)
        const auto depth_of = [ & ]( u32 x, u32 z ) {
            if( is_fixed( x, z ) )
            {
                return fixed_depth( field, x, z );
            }
            const tile_state* s = tile_at( x, z );
            return s == nullptr ? 0.0f : s->depth[ local( x, z ) ];
        };
        // 面の流量(慣性形式)。面の水深 = 2 つの水面の高いほう − 2 つの地面の高いほう。両側が海なら流れない。
        // q はステップの始めの値、around はその前後(同じ向き)の面の値の平均
        const float theta = std::clamp( m_settings.theta, 0.0f, 1.0f );
        const auto face = [ & ]( float q, float around, u32 x0, u32 z0, u32 x1, u32 z1, float& face_depth ) {
            if( is_fixed( x0, z0 ) && is_fixed( x1, z1 ) )
            {
                return 0.0f;
            }
            const shader::shallow_water::face_result r =
                shader::shallow_water::face_flux( q, around, field.sample( x0, z0 ), field.sample( x1, z1 ), field.sample( x0, z0 ) + depth_of( x0, z0 ),
                                                  field.sample( x1, z1 ) + depth_of( x1, z1 ), dt, l, g, n2, theta, m_settings.max_froude );
            face_depth = std::max( face_depth, r.depth );
            return r.flux;
        };
        // セル (x, z) の西と北の面(西・北のタイルを持っていればそのタイルの東・南の面、無ければこのタイルの縁の面。地図の縁は無い)
        const auto west_face = [ this ]( u32 x, u32 z ) -> float* {
            if( x == 0 )
            {
                return nullptr;
            }
            if( tile_state* w = tile_at( x - 1, z ) )
            {
                return &w->east[ local( x - 1, z ) ];
            }
            tile_state* s = tile_at( x, z );
            return s != nullptr && x % tile == 0 ? &s->west[ z % tile ] : nullptr;
        };
        const auto north_face = [ this ]( u32 x, u32 z ) -> float* {
            if( z == 0 )
            {
                return nullptr;
            }
            if( tile_state* n = tile_at( x, z - 1 ) )
            {
                return &n->south[ local( x, z - 1 ) ];
            }
            tile_state* s = tile_at( x, z );
            return s != nullptr && z % tile == 0 ? &s->north[ x % tile ] : nullptr;
        };
        const auto limit_of = [ this ]( u32 x, u32 z ) {
            const tile_state* s = tile_at( x, z );
            return s == nullptr || asleep_at( x, z ) || is_fixed( x, z ) ? 1.0f : s->limit[ local( x, z ) ];
        };
        // タイルのサンプルを順に
        const auto each_sample = [ & ]( u32 t, auto&& fn ) {
            const u32 x0 = ( t % m_tiles.tiles_x() ) * tile;
            const u32 z0 = ( t / m_tiles.tiles_x() ) * tile;
            for( u32 z = z0; z < std::min( z0 + tile, sz ); ++z )
            {
                for( u32 x = x0; x < std::min( x0 + tile, sx ); ++x )
                {
                    fn( x, z );
                }
            }
        };
        const auto state = [ & ]( u32 i ) -> tile_state& { return m_states[ m_tiles.slot( awake[ i ] ) ]; };

        // 0. ステップの始めの面の流量をコピーする(1. で前後の面を読む。眠っているタイルは変わらないので、そのまま読む)
        for_each_range( jobs, count, [ & ]( u32 begin, u32 end ) {
            for( u32 i = begin; i < end; ++i )
            {
                tile_state& s = state( i );
                s.east_old = s.east;
                s.south_old = s.south;
            }
        } );
        const auto old_east = [ this ]( u32 x, u32 z, float fallback ) {
            const tile_state* s = tile_at( x, z );
            return s == nullptr ? fallback : asleep_at( x, z ) ? s->east[ local( x, z ) ] : s->east_old[ local( x, z ) ];
        };
        const auto old_south = [ this ]( u32 x, u32 z, float fallback ) {
            const tile_state* s = tile_at( x, z );
            return s == nullptr ? fallback : asleep_at( x, z ) ? s->south[ local( x, z ) ] : s->south_old[ local( x, z ) ];
        };

        // 1. 面の流量: タイルの東と南の面と、西・北のタイルを持っていなければ(海)縁の面
        for_each_range( jobs, count, [ & ]( u32 begin, u32 end ) {
            for( u32 i = begin; i < end; ++i )
            {
                const u32 t = awake[ i ];
                tile_state& s = state( i );
                float face_depth = 0.0f;
                each_sample( t, [ & ]( u32 x, u32 z ) {
                    const u32 c = local( x, z );
                    if( x + 1 < sx )
                    {
                        const float q = s.east_old[ c ];
                        const float around = 0.5f * ( ( x > 0 ? old_east( x - 1, z, q ) : q ) + ( x + 2 < sx ? old_east( x + 1, z, q ) : q ) );
                        s.east[ c ] = face( q, around, x, z, x + 1, z, face_depth );
                    }
                    else
                    {
                        s.east[ c ] = 0.0f;
                    }
                    if( z + 1 < sz )
                    {
                        const float q = s.south_old[ c ];
                        const float around = 0.5f * ( ( z > 0 ? old_south( x, z - 1, q ) : q ) + ( z + 2 < sz ? old_south( x, z + 1, q ) : q ) );
                        s.south[ c ] = face( q, around, x, z, x, z + 1, face_depth );
                    }
                    else
                    {
                        s.south[ c ] = 0.0f;
                    }
                    // 海との縁の面は前後と混ぜない
                    if( x % tile == 0 && x > 0 && tile_at( x - 1, z ) == nullptr )
                    {
                        float& q = s.west[ z % tile ];
                        q = face( q, q, x - 1, z, x, z, face_depth );
                    }
                    if( z % tile == 0 && z > 0 && tile_at( x, z - 1 ) == nullptr )
                    {
                        float& q = s.north[ x % tile ];
                        q = face( q, q, x, z - 1, x, z, face_depth );
                    }
                } );
                m_tiles.status( m_tiles.slot( t ) ).face_depth = face_depth;
            }
        } );

        // 2. 出ていく水がセルの水より多ければ、出ていく流量に掛ける割合を求め(セルごと)、面ごとに水の出ていく側のセルの割合を掛ける
        //    (面を書くのは面を持つタイルだけなので、並べても同じ値を 2 つのスレッドが書かない)
        for_each_range( jobs, count, [ & ]( u32 begin, u32 end ) {
            for( u32 i = begin; i < end; ++i )
            {
                tile_state& s = state( i );
                each_sample( awake[ i ], [ & ]( u32 x, u32 z ) {
                    const u32 c = local( x, z );
                    if( is_fixed( x, z ) )
                    {
                        s.limit[ c ] = 1.0f;   // 海はいくらでも出せる
                        return;
                    }
                    const float* west = west_face( x, z );
                    const float* north = north_face( x, z );
                    const float out = ( std::max( s.east[ c ], 0.0f ) + std::max( s.south[ c ], 0.0f ) + ( west != nullptr ? std::max( -*west, 0.0f ) : 0.0f ) +
                                        ( north != nullptr ? std::max( -*north, 0.0f ) : 0.0f ) ) *
                                      l * dt;
                    const float source = m_source.empty() ? 0.0f : m_source[ std::size_t( z ) * sx + x ] * m_source_scale;
                    const float have = s.depth[ c ] * area + source * dt;
                    s.limit[ c ] = out > have && out > 0.0f ? have / out : 1.0f;
                } );
            }
        } );
        for_each_range( jobs, count, [ & ]( u32 begin, u32 end ) {
            for( u32 i = begin; i < end; ++i )
            {
                tile_state& s = state( i );
                each_sample( awake[ i ], [ & ]( u32 x, u32 z ) {
                    const u32 c = local( x, z );
                    if( s.east[ c ] != 0.0f )
                    {
                        s.east[ c ] *= s.east[ c ] > 0.0f ? s.limit[ c ] : limit_of( x + 1, z );
                    }
                    if( s.south[ c ] != 0.0f )
                    {
                        s.south[ c ] *= s.south[ c ] > 0.0f ? s.limit[ c ] : limit_of( x, z + 1 );
                    }
                    if( x % tile == 0 && x > 0 && tile_at( x - 1, z ) == nullptr && s.west[ z % tile ] != 0.0f )
                    {
                        float& q = s.west[ z % tile ];
                        q *= q > 0.0f ? limit_of( x - 1, z ) : s.limit[ c ];
                    }
                    if( z % tile == 0 && z > 0 && tile_at( x, z - 1 ) == nullptr && s.north[ x % tile ] != 0.0f )
                    {
                        float& q = s.north[ x % tile ];
                        q *= q > 0.0f ? limit_of( x, z - 1 ) : s.limit[ c ];
                    }
                } );
            }
        } );

        // 3. 水深(面の出入りと湧く水)。海は計算しない(水面を保つ)。縁は外へ流れ出る
        std::vector<double> drained( count, 0.0 );
        for_each_range( jobs, count, [ & ]( u32 begin, u32 end ) {
            for( u32 i = begin; i < end; ++i )
            {
                tile_state& s = state( i );
                bool wet = false;
                float change = 0.0f;
                float deepest_here = 0.0f;
                each_sample( awake[ i ], [ & ]( u32 x, u32 z ) {
                    const u32 c = local( x, z );
                    if( is_fixed( x, z ) )
                    {
                        s.depth[ c ] = 0.0f;
                        return;
                    }
                    const float* west = west_face( x, z );
                    const float* north = north_face( x, z );
                    const float in = ( west != nullptr ? *west : 0.0f ) - s.east[ c ] + ( north != nullptr ? *north : 0.0f ) - s.south[ c ];
                    const float source = m_source.empty() ? 0.0f : m_source[ std::size_t( z ) * sx + x ] * m_source_scale;
                    float d = std::max( s.depth[ c ] + dt * ( in / l + source / area ), 0.0f );
                    if( m_settings.open_edges && ( x == 0 || z == 0 || x + 1 == sx || z + 1 == sz ) )
                    {
                        // 縁の外との出入り(外の水があればその水面との差、無ければ内側の隣からの地面の傾きで流れ出る)
                        const u32 ix = x == 0 ? 1u : x + 1 == sx ? x - 1 : x;
                        const u32 iz = z == 0 ? 1u : z + 1 == sz ? z - 1 : z;
                        const float ground = field.sample( x, z );
                        const float slope = ( field.sample( ix, iz ) - ground ) / l;
                        const water_edge edge = edge_at( x, z );
                        const float out = shader::shallow_water::edge_outflow( d, ground, edge.level, edge.standing, m_edge_distance, slope, m_settings.manning, dt, l );
                        drained[ i ] += double( out ) * area;
                        d -= out;
                    }
                    if( std::max( d, s.depth[ c ] ) >= m_settings.wet_depth )   // 斜面の薄い膜の揺れは数えない
                    {
                        change = std::max( change, std::fabs( d - s.depth[ c ] ) );
                    }
                    s.depth[ c ] = d;
                    wet = wet || d > 0.0f;
                    deepest_here = std::max( deepest_here, d );
                } );
                water_tile_status& status = m_tiles.status( m_tiles.slot( awake[ i ] ) );
                status.wet = wet;
                status.change = change / dt;
                status.max_depth = deepest_here;
                status.drain = float( drained[ i ] / dt );
            }
        } );
        for( const double d : drained )
        {
            m_outflow += d;
        }
        m_outflow += sleeping_drain * dt;
        m_tiles.finish_step( dt, m_settings.sleep );
        return dt;
    }

    u32 shallow_water::advance( const height_field& field, float seconds, job::scheduler* jobs )
    {
        u32 steps = 0;
        while( seconds > 1e-6f )
        {
            const float dt = step( field, seconds, jobs );
            if( dt <= 0.0f )
            {
                break;
            }
            seconds -= dt;
            ++steps;
        }
        return steps;
    }

    float shallow_water::depth( u32 x, u32 z ) const noexcept
    {
        if( x >= samples_x() || z >= samples_z() )
        {
            return 0.0f;
        }
        const tile_state* s = tile_at( x, z );
        return s == nullptr ? 0.0f : s->depth[ local( x, z ) ];
    }

    glm::vec2 shallow_water::flow( u32 x, u32 z ) const noexcept
    {
        if( x >= samples_x() || z >= samples_z() )
        {
            return glm::vec2( 0.0f );
        }
        const tile_state* s = tile_at( x, z );
        if( s == nullptr )
        {
            return glm::vec2( 0.0f );
        }
        const tile_state* west = x > 0 ? tile_at( x - 1, z ) : nullptr;
        const tile_state* north = z > 0 ? tile_at( x, z - 1 ) : nullptr;
        // 西・北のタイルを持っていなければ(海)、このタイルの縁の面
        const float w = west != nullptr ? west->east[ local( x - 1, z ) ] : x > 0 && x % tile == 0 ? s->west[ z % tile ] : 0.0f;
        const float n = north != nullptr ? north->south[ local( x, z - 1 ) ] : z > 0 && z % tile == 0 ? s->north[ x % tile ] : 0.0f;
        return glm::vec2( 0.5f * ( w + s->east[ local( x, z ) ] ), 0.5f * ( n + s->south[ local( x, z ) ] ) );
    }

    double shallow_water::volume() const noexcept
    {
        double sum = 0.0;
        for( const u32 t : m_tiles.live() )
        {
            for( const float d : m_states[ m_tiles.slot( t ) ].depth )
            {
                sum += d;
            }
        }
        return sum * double( m_spacing ) * m_spacing;
    }

    void shallow_water::write_water( height_field& field ) const
    {
        NE_ASSERT( field.samples_x() == samples_x() && field.samples_z() == samples_z() );
        if( field.samples_x() != samples_x() || field.samples_z() != samples_z() )
        {
            return;
        }
        const float wet_depth = std::max( m_settings.wet_depth, 1e-6f );
        const auto level = [ & ]( u32 x, u32 z ) {
            if( is_fixed( x, z ) )
            {
                return m_fixed_level > field.sample( x, z ) ? m_fixed_level : no_water;
            }
            const float d = depth( x, z );
            return d >= wet_depth ? field.sample( x, z ) + d : no_water;
        };
        for( u32 tz = 0; tz < m_tiles.tiles_z(); ++tz )
        {
            for( u32 tx = 0; tx < m_tiles.tiles_x(); ++tx )
            {
                const sample_rect rect{ tx * tile, tz * tile, std::min( ( tx + 1 ) * tile, samples_x() ), std::min( ( tz + 1 ) * tile, samples_z() ) };
                bool changed = false;
                for( u32 z = rect.z0; z < rect.z1 && !changed; ++z )
                {
                    for( u32 x = rect.x0; x < rect.x1 && !changed; ++x )
                    {
                        const float now = field.water_sample( x, z );
                        const float next = level( x, z );
                        const bool wet_now = now > field.sample( x, z );
                        const bool wet_next = next != no_water;
                        changed = wet_now != wet_next || ( wet_next && std::fabs( now - next ) > 1e-3f );
                    }
                }
                if( changed )
                {
                    field.modify_water( rect, [ & ]( u32 x, u32 z, float& w ) { w = level( x, z ); } );
                }
            }
        }
    }
}
