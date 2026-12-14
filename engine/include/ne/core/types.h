#pragma once

// 基本の型の別名(u8・u32・i64 など)と、コピーもムーブもできない基底クラス non_copyable。

#include <cstddef>
#include <cstdint>

namespace ne
{
    using u8  = std::uint8_t;
    using u16 = std::uint16_t;
    using u32 = std::uint32_t;
    using u64 = std::uint64_t;
    using i8  = std::int8_t;
    using i16 = std::int16_t;
    using i32 = std::int32_t;
    using i64 = std::int64_t;

#if defined( NE_DEBUG )
    inline constexpr bool is_debug_build = true;
#else
    inline constexpr bool is_debug_build = false;
#endif

    // コピーもムーブも禁止する基底クラス
    class non_copyable
    {
    protected:
        non_copyable() = default;
        ~non_copyable() = default;

    public:
        non_copyable( const non_copyable& ) = delete;
        non_copyable& operator=( const non_copyable& ) = delete;
        non_copyable( non_copyable&& ) = delete;
        non_copyable& operator=( non_copyable&& ) = delete;
    };
}
