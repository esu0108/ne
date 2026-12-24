// 自分で描くタイトルバー: 上の枠を消し、タイトルバーの当たり判定を返し、最大化のボタンの上の入力を普段のポインタの入力にする
#include "ne/platform/window.h"
#include "window_win32.h"

#include <windows.h>
#include <windowsx.h>

#include <mutex>

namespace ne::platform
{
    namespace
    {
        // 大きさを変える縁の太さ(物理ピクセル。見えない部分も含む)
        i32 frame_thickness( UINT dpi )
        {
            return GetSystemMetricsForDpi( SM_CYSIZEFRAME, dpi ) + GetSystemMetricsForDpi( SM_CXPADDEDBORDER, dpi );
        }

        LRESULT hit_code( title_bar_hit hit )
        {
            switch( hit )
            {
            case title_bar_hit::caption: return HTCAPTION;
            case title_bar_hit::maximize: return HTMAXBUTTON;   // スナップレイアウトを出す
            case title_bar_hit::top: return HTTOP;
            case title_bar_hit::top_left: return HTTOPLEFT;
            case title_bar_hit::top_right: return HTTOPRIGHT;
            default: return HTCLIENT;   // 最小化・閉じるのボタンは UI として押す
            }
        }

        glm::vec2 screen_to_client( HWND hwnd, LPARAM lparam )
        {
            POINT p = { GET_X_LPARAM( lparam ), GET_Y_LPARAM( lparam ) };
            ScreenToClient( hwnd, &p );
            return glm::vec2( static_cast<float>( p.x ), static_cast<float>( p.y ) );
        }

        bool is_maximize_button( std::uintptr_t hit ) noexcept { return hit == static_cast<std::uintptr_t>( HTMAXBUTTON ); }
    }

    using detail::default_procedure;
    using detail::message_frame_change;

    void window::set_custom_title_bar( bool enabled )
    {
        if( m_custom_title_bar.exchange( enabled, std::memory_order_acq_rel ) == enabled || !m_hwnd )
        {
            return;
        }
        if( GetCurrentThreadId() == m_thread_id )
        {
            apply_frame_change();
        }
        else
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_frame_change, 0, 0 );
        }
    }

    void window::apply_frame_change()
    {
        const bool custom = m_custom_title_bar.load( std::memory_order_acquire );
        if( custom == m_frame_custom )
        {
            return;
        }
        m_frame_custom = custom;
        // 非クライアント領域を計算し直させる(WM_NCCALCSIZE)。ウィンドウの大きさは変えず、クライアント領域が変わる
        SetWindowPos( static_cast<HWND>( m_hwnd ), nullptr, 0, 0, 0, 0,
                      SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE );
        update_client_size();
        m_redraw_requested = true;
        m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
    }

    void window::set_title_bar_layout( const title_bar_layout& layout )
    {
        std::scoped_lock lock( m_title_bar_mutex );
        if( !m_title_bar_set || m_title_bar != layout )
        {
            m_title_bar = layout;
            m_title_bar_set = true;
        }
    }

    i32 window::top_resize_border() const noexcept
    {
        return IsZoomed( static_cast<HWND>( m_hwnd ) ) ? 0 : frame_thickness( m_dpi.load( std::memory_order_relaxed ) );
    }

    title_bar_hit window::hit_test_title_bar( i32 x, i32 y )
    {
        const i32 pixel_width = static_cast<i32>( client_size().width );
        const i32 border = top_resize_border();
        std::scoped_lock lock( m_title_bar_mutex );
        if( !m_title_bar_set )
        {
            // UI がまだ渡していなければ、標準のタイトルバーの高さを帯とみなす(動かせなくならないように)
            const UINT dpi = m_dpi.load( std::memory_order_relaxed );
            title_bar_layout fallback;
            fallback.height = GetSystemMetricsForDpi( SM_CYCAPTION, dpi ) + frame_thickness( dpi );
            return classify_title_bar_point( fallback, x, y, pixel_width, border );
        }
        return classify_title_bar_point( m_title_bar, x, y, pixel_width, border );
    }

    // カーソルがクライアント領域の UI の上(か最大化のボタンの上)にあるか(WM_MOUSELEAVE / WM_NCMOUSELEAVE で、
    // 最大化のボタンとの行き来を「外へ出た」としないため)
    bool window::cursor_in_client_or_maximize_button()
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        POINT p = {};
        if( !GetCursorPos( &p ) || WindowFromPoint( p ) != hwnd || !ScreenToClient( hwnd, &p ) )
        {
            return false;
        }
        RECT client = {};
        if( !GetClientRect( hwnd, &client ) || !PtInRect( &client, p ) )
        {
            return false;
        }
        if( !m_frame_custom || m_windowed )
        {
            return true;
        }
        const title_bar_hit hit = hit_test_title_bar( p.x, p.y );
        return hit == title_bar_hit::client || hit == title_bar_hit::minimize || hit == title_bar_hit::maximize || hit == title_bar_hit::close;
    }

    // タイトルバーを自分で描くときの枠と当たり判定(platform/title_bar.h)
    // 自分で描くタイトルバー: 上の枠を消し、タイトルバーの当たり判定を返し、最大化のボタンの上の入力を普段のポインタの入力にする
    window::message_result window::handle_title_bar_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        if( !m_frame_custom || m_windowed )   // 全画面の間は、枠もタイトルバーも無い
        {
            return std::nullopt;
        }
        HWND hwnd = static_cast<HWND>( m_hwnd );
        switch( message )
        {
        case WM_NCCALCSIZE:
            return wparam ? calculate_client_area( wparam, lparam ) : std::nullopt;

        case WM_NCHITTEST:
        {
            if( const std::intptr_t original = default_procedure( hwnd, message, wparam, lparam ); original != HTCLIENT )
            {
                return original;   // 左右と下の縁、ウィンドウの外
            }
            const glm::vec2 p = screen_to_client( hwnd, static_cast<LPARAM>( lparam ) );
            return static_cast<std::intptr_t>( hit_code( hit_test_title_bar( static_cast<i32>( p.x ), static_cast<i32>( p.y ) ) ) );
        }

        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCLBUTTONUP:
            return handle_maximize_button_pointer( message, wparam, lparam );

        default:
            return std::nullopt;
        }
    }

    // 左右と下の縁は Windows に計算させ(大きさを変える縁と影が残る)、上の枠とタイトルバーだけを消す
    window::message_result window::calculate_client_area( std::uintptr_t wparam, std::intptr_t lparam )
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>( lparam );
        const LONG top = params->rgrc[ 0 ].top;
        if( const std::intptr_t r = default_procedure( hwnd, WM_NCCALCSIZE, wparam, lparam ); r != 0 )
        {
            return r;
        }
        params->rgrc[ 0 ].top = top;
        if( IsZoomed( hwnd ) )
        {
            params->rgrc[ 0 ].top += frame_thickness( m_dpi.load( std::memory_order_relaxed ) );   // 画面の外にはみ出す分
        }
        return 0;
    }

    // 最大化のボタン(HTMAXBUTTON)の上の入力は非クライアント領域のメッセージで来るので、普段のポインタの入力にする
    window::message_result window::handle_maximize_button_pointer( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        switch( message )
        {
        case WM_NCMOUSEMOVE:
            if( is_maximize_button( wparam ) )
            {
                m_input.cursor_moved( screen_to_client( hwnd, static_cast<LPARAM>( lparam ) ) );
                if( !m_tracking_leave_nonclient )
                {
                    TRACKMOUSEEVENT track = { .cbSize = sizeof( TRACKMOUSEEVENT ), .dwFlags = TME_LEAVE | TME_NONCLIENT, .hwndTrack = hwnd, .dwHoverTime = 0 };
                    m_tracking_leave_nonclient = TrackMouseEvent( &track ) != FALSE;
                }
            }
            return std::nullopt;   // DefWindowProc がスナップレイアウトを出す

        case WM_NCMOUSELEAVE:
            m_tracking_leave_nonclient = false;
            if( !cursor_in_client_or_maximize_button() )
            {
                m_input.cursor_left();
            }
            return std::nullopt;

        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if( !is_maximize_button( wparam ) )
            {
                return std::nullopt;
            }
            // DefWindowProc に渡すと古い形のボタンを描いて押し続けを待つので、自分で処理する
            m_input.button_changed( mouse_button::left, true, screen_to_client( hwnd, static_cast<LPARAM>( lparam ) ) );
            SetCapture( hwnd );   // 離したときは WM_LBUTTONUP で届く
            return 0;

        case WM_NCLBUTTONUP:
            if( !is_maximize_button( wparam ) )
            {
                return std::nullopt;
            }
            m_input.button_changed( mouse_button::left, false, screen_to_client( hwnd, static_cast<LPARAM>( lparam ) ) );
            return 0;

        default:
            return std::nullopt;
        }
    }
}
