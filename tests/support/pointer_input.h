#pragma once

// UI のテストで使う1フレーム分のポインタの入力(platform::input_state)。位置はクライアント領域のピクセル

#include "ne/platform/input.h"

namespace ne::test
{
    // カーソルだけ動かした
    inline platform::input_state at( glm::vec2 p )
    {
        platform::input_state s;
        s.cursor = p;
        s.cursor_inside = true;
        return s;
    }

    // 左のボタンを押した(押したまま)
    inline platform::input_state press_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { platform::mouse_button::left, true, p } );
        s.buttons_down.set( static_cast<u8>( platform::mouse_button::left ) );
        return s;
    }

    // 左のボタンを押している(押したのは前のフレーム)
    inline platform::input_state held_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.buttons_down.set( static_cast<u8>( platform::mouse_button::left ) );
        return s;
    }

    // 左のボタンを離した
    inline platform::input_state release_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { platform::mouse_button::left, false, p } );
        return s;
    }

    // 1 フレームの中で押して離した
    inline platform::input_state click_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { platform::mouse_button::left, true, p } );
        s.pointer_events.push_back( { platform::mouse_button::left, false, p } );
        return s;
    }
}
