#pragma once

// テストの待ち: 条件が満たされるまで step を呼ぶ。時間切れなら FAIL にする(壊れたときに止まったままにしない)

#include <doctest/doctest.h>

#include <chrono>

namespace ne::test
{
    inline constexpr std::chrono::seconds wait_timeout{ 30 };   // サニタイザーのビルドでも十分な長さ

    template <class Done, class Step>
    void pump_until( Done&& done, Step&& step, std::chrono::milliseconds timeout = wait_timeout )
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while( !done() )
        {
            if( std::chrono::steady_clock::now() > deadline )
            {
                FAIL( "待ちが時間切れになりました" );
            }
            step();
        }
    }
}
