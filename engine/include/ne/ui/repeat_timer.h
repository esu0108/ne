#pragma once

// 押し続けたときの繰り返しの時計(キー・十字キー・スクロールバーの溝など)。
// 押した瞬間の 1 回は呼ぶ側が行い、start() で最初の待ちを始める。押している間は毎フレーム advance() を呼び、
// 返った回数だけ繰り返す(最初の待ち delay の後、interval ごと)。
//
//   if( pressed ) { act(); m_repeat.start( settings.repeat_delay ); }
//   else if( held ) { for( u32 i = m_repeat.advance( delta_time, settings.repeat_interval ); i > 0; --i ) act(); }
//
// 使う所: ui::interaction のフォーカスの移動とスクロールバーの溝、ui::context_menu の十字キー

#include "ne/core/types.h"

#include <algorithm>

namespace ne::ui
{
    class repeat_timer
    {
    public:
        // 最短の間隔(秒)。interval が 0 以下でも 1 フレームに回り続けないように
        static constexpr float min_interval = 0.01f;

        // 押し始めた(最初の繰り返しまで delay 秒待つ)
        constexpr void start( float delay ) noexcept { m_remaining = delay; }

        // 押し続けている: delta_time 秒進め、このフレームに繰り返す回数を返す
        constexpr u32 advance( float delta_time, float interval ) noexcept
        {
            const float step = std::max( interval, min_interval );
            u32 count = 0;
            m_remaining -= delta_time;
            while( m_remaining <= 0.0f )
            {
                ++count;
                m_remaining += step;
            }
            return count;
        }

    private:
        float m_remaining = 0.0f;   // 次の繰り返しまで(秒)
    };
}
