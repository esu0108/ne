#pragma once

// GPU のプローブのバッファのスロット(64 個のプローブ)の空き。外したブリックのスロットは「待機」として値を残し、
// 空きが無くなったら待機の古い順に取り上げる(取り上げるまでは、同じブリックを送り直さずに戻せる)

#include "render/light_probes/common.h"

namespace ne::render::light_probe_detail
{
    class slot_allocator
    {
    public:
        // 待機しているスロット
        struct parked_slot
        {
            u32 slot = no_slot;
            u64 key = 0;      // ボリューム
            u32 brick = 0;
            u64 frame = 0;    // 待機に入ったフレーム
            bool locked = false;   // 待機に入ったフレームのうちは取り上げない(値を読み戻す)
        };

        // 新しく使うスロット。reclaimed なら、そのブリックの待機を取り上げた
        struct acquired
        {
            u32 slot = no_slot;
            std::optional<parked_slot> reclaimed;
        };

        // すべてを空ける(番号の小さい方から使う)
        void reset( u32 count )
        {
            m_capacity = count;
            m_free.clear();
            m_parked.clear();
            for( u32 i = count; i-- > 0; )
            {
                m_free.push_back( i );
            }
        }

        // フレームの初め(locked で待機に入ったスロットは、そのフレームのうちは取り上げない。読み戻しより先に上書きしない)
        void begin_frame() noexcept { ++m_frame; }

        u32 capacity() const noexcept { return m_capacity; }

        // 空きか、待機のスロット(古い順。このフレームに locked で入ったものは除く)。どちらも無ければ nullopt
        std::optional<acquired> acquire()
        {
            if( !m_free.empty() )
            {
                const u32 slot = m_free.back();
                m_free.pop_back();
                return acquired{ slot, std::nullopt };
            }
            const auto it = std::ranges::find_if( m_parked, [ this ]( const parked_slot& p ) { return !p.locked || p.frame < m_frame; } );
            if( it == m_parked.end() )
            {
                return std::nullopt;
            }
            const parked_slot reclaimed = *it;
            m_parked.erase( it );
            return acquired{ reclaimed.slot, reclaimed };
        }

        // slot を空けて no_slot にする(no_slot なら何もしない)
        void release( u32& slot )
        {
            if( slot != no_slot )
            {
                m_free.push_back( slot );
                slot = no_slot;
            }
        }

        // 外したブリックのスロットを待機にする(値を残す)。locked: このフレームに値を読み戻す
        void park( u32 slot, u64 key, u32 brick, bool locked ) { m_parked.push_back( { slot, key, brick, m_frame, locked } ); }

        // 待機しているブリックのスロットを戻す(無ければ nullopt)
        std::optional<u32> unpark( u64 key, u32 brick )
        {
            const auto it = std::ranges::find_if( m_parked, [ & ]( const parked_slot& p ) { return p.key == key && p.brick == brick; } );
            if( it == m_parked.end() )
            {
                return std::nullopt;
            }
            const u32 slot = it->slot;
            m_parked.erase( it );
            return slot;
        }

        // ボリューム key の待機をすべて空ける(ボリュームを外した・作り直した)
        void forget( u64 key )
        {
            for( auto it = m_parked.begin(); it != m_parked.end(); )
            {
                if( it->key == key )
                {
                    m_free.push_back( it->slot );
                    it = m_parked.erase( it );
                }
                else
                {
                    ++it;
                }
            }
        }

    private:
        u32 m_capacity = 0;
        std::vector<u32> m_free;            // 後ろから使う
        std::vector<parked_slot> m_parked;  // 待機に入った順
        u64 m_frame = 0;
    };
}
