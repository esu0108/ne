#pragma once

// std::visit に渡す、型ごとの関数をまとめたもの。
//
//   std::visit( ne::overloaded{ []( const box& b ) { … }, []( const sphere& s ) { … } }, shape );

namespace ne
{
    template <class... F>
    struct overloaded : F...
    {
        using F::operator()...;
    };
    template <class... F>
    overloaded( F... ) -> overloaded<F...>;
}
