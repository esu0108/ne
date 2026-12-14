#pragma once

// 自分で描くタイトルバー(window_desc::custom_title_bar)の当たり判定。
//
// UI が並べた結果(帯の高さ、最小化・最大化・閉じるのボタン、帯の中で UI として押せる所)を title_bar_layout にして
// window::set_title_bar_layout() に渡すと、メインスレッドが WM_NCHITTEST でこれを読み、
// 帯の空いた所は Windows のタイトルバー(ドラッグ、ダブルクリックで最大化、右クリックのメニュー)として扱う。
// 分け方は classify_title_bar_point()(Win32 を使わないのでテストできる)。

#include "ne/core/types.h"

#include <vector>

namespace ne::platform
{
    // クライアント領域の物理ピクセルの四角([left, right) × [top, bottom))
    struct pixel_rect
    {
        i32 left = 0;
        i32 top = 0;
        i32 right = 0;
        i32 bottom = 0;

        bool empty() const noexcept { return right <= left || bottom <= top; }
        bool contains( i32 x, i32 y ) const noexcept { return x >= left && x < right && y >= top && y < bottom; }
        friend bool operator==( const pixel_rect&, const pixel_rect& ) = default;
    };

    struct title_bar_layout
    {
        i32 height = 0;                       // タイトルバーの帯の高さ(クライアント領域の上端から。物理ピクセル)
        pixel_rect minimize;                  // 最小化のボタンの場所(空ならボタンが無い)
        pixel_rect maximize;                  // 最大化・元に戻すのボタンの場所(空ならボタンが無い。Windows 11 のスナップレイアウトが出る)
        pixel_rect close;
        std::vector<pixel_rect> interactive;  // 帯の中で UI として扱う所(タブ、メニューなど。ドラッグでウィンドウを動かさない)

        friend bool operator==( const title_bar_layout&, const title_bar_layout& ) = default;
    };

    enum class title_bar_hit : u8
    {
        client,     // UI(帯の外、帯の中の UI、最小化・閉じるのボタンも UI として押す)
        caption,    // 帯の空いた所(Windows のタイトルバーとして扱う。ドラッグで動かす)
        minimize,
        maximize,
        close,
        top,        // 上の縁(ドラッグで大きさを変える)
        top_left,
        top_right,
    };

    // クライアント領域の点を分ける。width はクライアント領域の幅、resize_border は上の縁の太さ
    // (最大化しているときは 0。左右と下の縁はクライアント領域の外にあり、Windows が判定する)
    constexpr title_bar_hit classify_title_bar_point( const title_bar_layout& layout, i32 x, i32 y, i32 width, i32 resize_border ) noexcept
    {
        if( y < 0 || x < 0 || x >= width )
        {
            return title_bar_hit::client;
        }
        if( y < resize_border )
        {
            // 角は左右の縁と同じ太さ
            return x < resize_border ? title_bar_hit::top_left : x >= width - resize_border ? title_bar_hit::top_right : title_bar_hit::top;
        }
        if( layout.close.contains( x, y ) )
        {
            return title_bar_hit::close;
        }
        if( layout.maximize.contains( x, y ) )
        {
            return title_bar_hit::maximize;
        }
        if( layout.minimize.contains( x, y ) )
        {
            return title_bar_hit::minimize;
        }
        for( const pixel_rect& r : layout.interactive )
        {
            if( r.contains( x, y ) )
            {
                return title_bar_hit::client;
            }
        }
        return y < layout.height ? title_bar_hit::caption : title_bar_hit::client;
    }
}
