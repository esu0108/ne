#pragma once

// 128bit の GUID(アセットの識別子)と、その文字列への変換。

#include "ne/core/types.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ne
{
    // 128bit の GUID。アセットの識別子に使う(メタファイルに保存し、移動や改名でも変わらない)
    //
    // 文字列表現は小文字の16進数32桁(区切りなし)。例: 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071
    struct guid
    {
        u64 high = 0;
        u64 low = 0;

        // 新しい GUID を作る
        static guid generate();

        static std::optional<guid> parse( std::string_view text ) noexcept;
        std::string to_string() const;

        constexpr bool valid() const noexcept { return high != 0 || low != 0; }
        constexpr explicit operator bool() const noexcept { return valid(); }

        friend constexpr bool operator==( const guid&, const guid& ) noexcept = default;
        friend constexpr auto operator<=>( const guid&, const guid& ) noexcept = default;
    };
    static_assert( sizeof( guid ) == 16 );
}

template <>
struct std::hash<ne::guid>
{
    std::size_t operator()( const ne::guid& g ) const noexcept
    {
        return static_cast<std::size_t>( g.high ^ ( g.low * 0x9E3779B97F4A7C15ull ) );
    }
};
