#pragma once

// 世代付きハンドル(handle<Tag>)。プール(ne/core/pool.h)の要素を指す。

#include "ne/core/assert.h"
#include "ne/core/types.h"

#include <functional>

namespace ne
{
    // 世代付きハンドル(32bit: インデックス20bit / 世代12bit)
    //
    // Tag で型を区別する。例: using pipeline_handle = handle<struct pipeline_tag>;
    // 全ビットが1の値を無効値とする。プールは世代が最大値に達したスロットを退役させるので、
    // 有効なハンドルが無効値と一致することはない。
    template <class Tag>
    class handle
    {
    public:
        static constexpr u32 index_bits = 20;
        static constexpr u32 generation_bits = 12;
        static constexpr u32 index_mask = ( 1u << index_bits ) - 1;
        static constexpr u32 generation_mask = ( 1u << generation_bits ) - 1;
        static constexpr u32 max_generation = generation_mask - 1;   // 使う世代の最大値(世代がこれに達した番号は、もう使わない)
        static constexpr u32 invalid_value = 0xFFFFFFFFu;

        constexpr handle() noexcept = default;

        // index は index_mask まで、generation は max_generation まで(超えると切り詰められて別のハンドルになる。
        // 両方とも最大だと無効な値と同じになる)。Debug では範囲を確認する
        constexpr handle( u32 slot_index, u32 slot_generation ) noexcept
            : m_value( ( ( slot_generation & generation_mask ) << index_bits ) | ( slot_index & index_mask ) )
        {
            NE_ASSERT( slot_index <= index_mask );
            NE_ASSERT( slot_generation <= max_generation );
        }

        static constexpr handle from_value( u32 packed ) noexcept
        {
            handle h;
            h.m_value = packed;
            return h;
        }

        constexpr u32 index() const noexcept { return m_value & index_mask; }
        constexpr u32 generation() const noexcept { return ( m_value >> index_bits ) & generation_mask; }
        constexpr u32 value() const noexcept { return m_value; }
        constexpr bool valid() const noexcept { return m_value != invalid_value; }
        constexpr explicit operator bool() const noexcept { return valid(); }

        friend constexpr bool operator==( const handle&, const handle& ) noexcept = default;

    private:
        u32 m_value = invalid_value;
    };
}

template <class Tag>
struct std::hash<ne::handle<Tag>>
{
    std::size_t operator()( ne::handle<Tag> h ) const noexcept { return std::hash<ne::u32>{}( h.value() ); }
};
