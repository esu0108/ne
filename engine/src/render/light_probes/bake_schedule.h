#pragma once

// 1 つのブリックの、どのプローブをあと何回ベイクするか。プローブごとに「照らすベイク」を 1 回待つかと、その前に
// 「動かすベイク」(再配置)を何回するかを持つ。待つものが無くなったら、ブリックのすべてをもう一度照らす回数(repeats。bounces の残り)も持つ

#include "render/light_probes/common.h"

#include <bit>

namespace ne::render::light_probe_detail
{
    static_assert( brick_probes == 64, "プローブのマークは 64 ビットに入れる" );

    using probe_mask = u64;   // ブリックの中の番号ごとの 1 ビット

    // このフレームにベイクするプローブ
    struct probe_pass
    {
        u32 local = 0;
        bool relocate = false;   // 動かすベイク
    };

    class bake_schedule
    {
    public:
        // プローブ local を照らすベイクを 1 回待たせ、その前に relocations 回動かす(今より多ければ増やす)
        void mark( u32 local, u32 relocations ) noexcept
        {
            m_pending |= probe_mask{ 1 } << local;
            m_relocations[ local ] = static_cast<u8>( std::max<u32>( m_relocations[ local ], relocations ) );
        }

        void mark( probe_mask probes, u32 relocations ) noexcept
        {
            for( probe_mask rest = probes; rest != 0; rest &= rest - 1 )
            {
                mark( static_cast<u32>( std::countr_zero( rest ) ), relocations );
            }
        }

        // 待つものが無くなったら、ブリックのすべてをあと repeats 回照らす
        void set_repeats( u32 repeats ) noexcept { m_repeats = repeats; }

        u32 pending() const noexcept { return static_cast<u32>( std::popcount( m_pending ) ); }
        bool empty() const noexcept { return m_pending == 0 && m_repeats == 0; }

        // 前の位置から 1 巡だけ見て、待っているプローブを順に最大 limit 個 emit に渡す(1 フレームにプローブ 1 つは 1 回まで)。
        // 待つものが無く repeats が残っていれば、inside のすべてを先に待たせる。渡した数を返す
        template <class F>
        u32 sweep( probe_mask inside, u32 limit, F&& emit )
        {
            if( m_pending == 0 && m_repeats > 0 )
            {
                mark( inside, 0 );
                --m_repeats;
            }
            u32 taken = 0;
            for( u32 n = 0; n < brick_probes && m_pending != 0 && taken < limit; ++n )
            {
                const u32 i = m_cursor;
                m_cursor = ( m_cursor + 1 ) % brick_probes;
                const probe_mask bit = probe_mask{ 1 } << i;
                if( ( m_pending & bit ) == 0 )
                {
                    continue;
                }
                const bool relocate = m_relocations[ i ] > 0;
                if( relocate )
                {
                    --m_relocations[ i ];
                }
                else
                {
                    m_pending &= ~bit;
                }
                emit( probe_pass{ i, relocate } );
                ++taken;
            }
            return taken;
        }

    private:
        probe_mask m_pending = 0;                       // 照らすベイクを待つプローブ
        std::array<u8, brick_probes> m_relocations{};   // その前に動かす回数
        u32 m_repeats = 0;
        u32 m_cursor = 0;                               // 次に見るプローブ(順に回す)
    };
}
