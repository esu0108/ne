#pragma once

// 文字列をキーにする表(std::string を持ち、std::string_view でも引ける。作り直さずに探せる)。
// エディタのインデックス(アセットの一覧の行、ローカライズのキー、使われ方の数)と、レンダーグラフのフレームをまたぐリソースの表が使う。
//
//   string_map<std::size_t> index;
//   index.find( std::string_view( "screen.title" ) );

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ne
{
    struct string_hash
    {
        using is_transparent = void;
        std::size_t operator()( std::string_view s ) const noexcept { return std::hash<std::string_view>{}( s ); }
    };

    template<typename T>
    using string_map = std::unordered_map<std::string, T, string_hash, std::equal_to<>>;
}
