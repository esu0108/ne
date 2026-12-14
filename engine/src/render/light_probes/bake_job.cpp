#include "render/light_probes/bake_job.h"

namespace ne::render::light_probe_detail
{
    void bake_job::fail() noexcept
    {
        m_status.failed = true;
        m_status.finished = true;
    }

    std::vector<std::pair<u32, u32>> bake_job::fill( std::span<const volume_state> volumes, u32 slot_count )
    {
        std::vector<std::pair<u32, u32>> forced;
        if( m_status.finished )
        {
            return forced;
        }
        const auto it = std::ranges::find( volumes, m_status.key, &volume_state::key );
        if( it == volumes.end() || ( m_started && it->generation != m_generation ) )
        {
            if( m_started || it != volumes.end() )
            {
                fail();   // ボリュームが無くなった・作り直した
            }
            return forced;   // まだボリュームが無い(インデックスの読み込み中など)なら待つ
        }
        const u32 vi = static_cast<u32>( it - volumes.begin() );
        if( !m_started )
        {
            m_started = true;
            m_generation = it->generation;
            m_status.total = it->shape.brick_count();
            m_batched = m_status.total > slot_count;
        }
        if( !m_batched )
        {
            for( u32 brick = 0; brick < m_status.total; ++brick )
            {
                forced.push_back( { vi, brick } );
            }
            return forced;
        }
        // 2 巡目へは、1 巡目の値がすべて返ってから(粗い代わりがそろってから)
        if( m_round == 1 && m_next == m_status.total && m_batch.empty() && m_awaiting == 0 && !m_first_round.empty() )
        {
            m_round = 2;
            m_next = 0;
            for( const auto& [ brick, bytes ] : m_first_round )
            {
                m_second.push_back( brick );
            }
        }
        while( m_batch.size() < slot_count && m_next < round_end() )
        {
            m_batch.push_back( m_round == 1 ? m_next : m_second[ m_next ] );
            ++m_next;
        }
        for( const u32 brick : m_batch )
        {
            forced.push_back( { vi, brick } );
        }
        std::ranges::sort( forced );
        return forced;
    }

    void bake_job::attach( std::span<volume_state> volumes, std::span<const std::pair<u32, u32>> forced, const light_probe_settings& settings )
    {
        for( const auto& [ vi, brick ] : forced )
        {
            const auto it = volumes[ vi ].active.find( brick );
            if( it == volumes[ vi ].active.end() || it->second.job.active )
            {
                continue;
            }
            brick_state& b = it->second;
            b.job.active = true;
            b.job.baked = false;
            if( m_round != 2 )
            {
                continue;
            }
            if( const auto first = m_first_round.find( brick ); first != m_first_round.end() )
            {
                if( b.residency.placed )
                {
                    // 待機のスロットから戻した: スロットに 1 巡目の値が残っているので、そこから残りの bounces を
                    rebake( b, settings, false );
                    b.bake.schedule.set_repeats( settings.bounces > 1 ? settings.bounces - 2 : 0 );
                }
                else
                {
                    b.job.preset = std::move( first->second );
                    b.residency.skip_file();
                }
                m_first_round.erase( first );
            }
        }
    }

    void bake_job::limit( std::span<volume_state> volumes ) const
    {
        if( m_status.finished )
        {
            return;
        }
        for( volume_state& v : volumes )
        {
            for( auto& [ brick_index, b ] : v.active )
            {
                if( !b.job.active )
                {
                    continue;
                }
                b.job.baked = b.job.baked || !b.clean();
                if( m_batched && m_round == 1 )
                {
                    b.bake.drop_repeats();
                }
            }
        }
    }

    void bake_job::report( std::span<volume_state> volumes, const light_probe_settings& settings, std::vector<light_probe_bake_brick>& out )
    {
        if( m_status.finished || !m_started )
        {
            return;
        }
        const auto it = std::ranges::find( volumes, m_status.key, &volume_state::key );
        if( it == volumes.end() )
        {
            return;
        }
        volume_state& v = *it;
        const auto emit = [ & ]( brick_state& b, bool final ) {
            out.push_back( { .index = b.index, .slot = b.residency.slot, .final = final, .accepted = b.contents.accepted, .lighting = b.contents.lighting } );
            ( final ? m_status.done : m_awaiting ) += 1;
            b.job.active = false;
        };
        if( !m_batched )
        {
            // 全部を同時に置いている: 全部が終わってから全部を読み戻す
            if( v.active.size() == m_status.total && std::ranges::all_of( v.active, []( const auto& e ) { return e.second.finished(); } ) )
            {
                for( auto& [ brick_index, b ] : v.active )
                {
                    emit( b, true );
                }
                m_status.finished = true;
            }
            return;
        }
        for( auto brick = m_batch.begin(); brick != m_batch.end(); )
        {
            const auto found = v.active.find( *brick );
            if( found == v.active.end() || !found->second.finished() )
            {
                ++brick;
                continue;
            }
            brick_state& b = found->second;
            emit( b, m_round == 2 || !b.job.baked || settings.bounces <= 1 );
            brick = m_batch.erase( brick );
        }
        if( m_batch.empty() && m_next == round_end() && m_awaiting == 0 && ( m_round == 2 || m_first_round.empty() ) )
        {
            m_status.finished = true;
        }
    }

    bool bake_job::deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes )
    {
        if( m_status.request != request || m_status.key != key || m_round != 1 )
        {
            return false;
        }
        m_first_round[ brick ].assign( probes.begin(), probes.end() );
        m_awaiting -= m_awaiting > 0 ? 1u : 0u;
        return true;
    }
}
