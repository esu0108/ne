#include "ne/platform/window.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "window_win32.h"

#include <windows.h>
#include <imm.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <format>
#include <initializer_list>
#include <string>
#include <utility>

namespace ne::platform
{
    using detail::default_procedure;
    using detail::message_cancel_composition;
    using detail::message_frame_change;
    using detail::message_fullscreen;
    using detail::message_set_cursor;
    using detail::message_set_title;
    using detail::message_text_input;
    using detail::message_wake;

    namespace
    {
        constexpr const wchar_t* window_class_name = L"ne.window";

        HCURSOR system_cursor( cursor_shape shape )
        {
            const auto load = []( LPCWSTR id ) { return LoadCursorW( nullptr, id ); };
            // cursor_shape の順
            static const HCURSOR cursors[] = { load( IDC_ARROW ),  load( IDC_HAND ),     load( IDC_IBEAM ),    load( IDC_SIZEALL ),
                                               load( IDC_SIZEWE ), load( IDC_SIZENS ),   load( IDC_SIZENWSE ), load( IDC_SIZENESW ),
                                               load( IDC_NO ),     nullptr };
            static_assert( std::size( cursors ) == static_cast<std::size_t>( cursor_shape::hidden ) + 1 );
            const auto index = static_cast<std::size_t>( shape );
            return index < std::size( cursors ) ? cursors[ index ] : cursors[ 0 ];
        }

        // UTF-16 の位置(文字の単位)を、UTF-8 にしたときのバイトの位置にする
        u32 utf8_offset( std::wstring_view utf16, std::size_t position )
        {
            position = std::min( position, utf16.size() );
            return static_cast<u32>( wide_to_utf8( utf16.substr( 0, position ) ).size() );
        }

        std::wstring composition_string( HIMC context, DWORD kind )
        {
            const LONG bytes = ImmGetCompositionStringW( context, kind, nullptr, 0 );
            if( bytes <= 0 )
            {
                return {};
            }
            std::wstring text( static_cast<std::size_t>( bytes ) / sizeof( wchar_t ), L'\0' );
            ImmGetCompositionStringW( context, kind, text.data(), static_cast<DWORD>( bytes ) );
            return text;
        }

        bool key_down( int virtual_key )
        {
            return ( GetKeyState( virtual_key ) & 0x8000 ) != 0;
        }

        LRESULT CALLBACK window_procedure( HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam )
        {
            if( message == WM_NCCREATE )
            {
                const auto* create = reinterpret_cast<const CREATESTRUCTW*>( lparam );
                auto* self = static_cast<window*>( create->lpCreateParams );
                SetWindowLongPtrW( hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>( self ) );
            }

            auto* self = reinterpret_cast<window*>( GetWindowLongPtrW( hwnd, GWLP_USERDATA ) );
            if( self && self->native_handle() == hwnd )
            {
                return static_cast<LRESULT>( self->handle_message( message, static_cast<std::uintptr_t>( wparam ),
                                                                   static_cast<std::intptr_t>( lparam ) ) );
            }
            return DefWindowProcW( hwnd, message, wparam, lparam );
        }

        // 位置で届く Raw Input(MOUSE_MOVE_ABSOLUTE)の前の位置(ピクセル)。メインスレッドだけが使う
        glm::vec2 g_absolute_mouse( 0.0f );
        bool g_absolute_mouse_valid = false;

        // マウスの移動量を Raw Input で受け取る(カーソルの加速や画面の端に左右されない)。
        // hwndTarget を指定しないので、WM_INPUT はキーボードのフォーカスを持つウィンドウに届く
        void register_raw_mouse()
        {
            static bool registered = false;
            if( registered )
            {
                return;
            }
            const RAWINPUTDEVICE device = { .usUsagePage = 0x01, .usUsage = 0x02, .dwFlags = 0, .hwndTarget = nullptr };
            if( !RegisterRawInputDevices( &device, 1, sizeof( device ) ) )
            {
                log_warning( "RegisterRawInputDevices に失敗しました ({})。マウスの移動量は取れません", GetLastError() );
            }
            registered = true;
        }

        result<void> register_window_class()
        {
            static bool registered = false;
            if( registered )
            {
                return {};
            }

            WNDCLASSEXW wc = {};
            wc.cbSize = sizeof( wc );
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = window_procedure;
            wc.hInstance = GetModuleHandleW( nullptr );
            wc.hCursor = LoadCursorW( nullptr, IDC_ARROW );
            // 実行ファイルのアイコン(リソースの ID 1。ne_add_icon())。無ければ Windows の既定。大と小を、それぞれに近い大きさの項目から読む
            wc.hIcon = static_cast<HICON>( LoadImageW( wc.hInstance, MAKEINTRESOURCEW( 1 ), IMAGE_ICON, GetSystemMetrics( SM_CXICON ),
                                                       GetSystemMetrics( SM_CYICON ), LR_DEFAULTCOLOR ) );
            wc.hIconSm = static_cast<HICON>( LoadImageW( wc.hInstance, MAKEINTRESOURCEW( 1 ), IMAGE_ICON, GetSystemMetrics( SM_CXSMICON ),
                                                         GetSystemMetrics( SM_CYSMICON ), LR_DEFAULTCOLOR ) );
            wc.hbrBackground = nullptr;   // 背景は自分で描く(ちらつき防止)
            wc.lpszClassName = window_class_name;

            if( !RegisterClassExW( &wc ) )
            {
                const DWORD error_code = GetLastError();
                return make_error( std::format( "RegisterClassEx に失敗しました ({})", error_code ),
                                   static_cast<i32>( error_code ) );
            }
            registered = true;
            return {};
        }
    }

    struct window::windowed_state
    {
        LONG_PTR frame = 0;   // 枠のスタイル(WS_OVERLAPPEDWINDOW の分)
        WINDOWPLACEMENT placement = { .length = sizeof( WINDOWPLACEMENT ) };
    };

    window::window() = default;

    result<std::unique_ptr<window>> window::create( const window_desc& desc )
    {
        if( auto r = register_window_class(); !r )
        {
            return r.error();
        }
        register_raw_mouse();

        std::unique_ptr<window> self( new window() );

        const DWORD style = desc.resizable ? WS_OVERLAPPEDWINDOW : ( WS_OVERLAPPEDWINDOW & ~( WS_THICKFRAME | WS_MAXIMIZEBOX ) );
        const DWORD ex_style = desc.owner ? 0 : WS_EX_APPWINDOW;   // 持ち物のウィンドウはタスクバーに出さない
        const std::wstring title = utf8_to_wide( desc.title );

        // まず仮のサイズで作成し、表示先モニターの DPI が分かってから実際のサイズにする
        HWND hwnd = CreateWindowExW( ex_style, window_class_name, title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                                     static_cast<int>( desc.width ), static_cast<int>( desc.height ), static_cast<HWND>( desc.owner ), nullptr,
                                     GetModuleHandleW( nullptr ), self.get() );
        if( !hwnd )
        {
            const DWORD error_code = GetLastError();
            return make_error( std::format( "CreateWindowEx に失敗しました ({})", error_code ),
                               static_cast<i32>( error_code ) );
        }
        self->m_hwnd = hwnd;
        self->m_thread_id = GetCurrentThreadId();
        self->m_dpi = GetDpiForWindow( hwnd );
        self->m_custom_title_bar = desc.custom_title_bar;
        self->m_frame_custom = desc.custom_title_bar;

        // 論理ピクセルで指定されたクライアント領域のサイズを、DPI に合わせたウィンドウサイズに変換する
        const u32 dpi = self->m_dpi.load();
        RECT rect = { 0, 0, MulDiv( static_cast<int>( desc.width ), static_cast<int>( dpi ), 96 ),
                      MulDiv( static_cast<int>( desc.height ), static_cast<int>( dpi ), 96 ) };
        AdjustWindowRectExForDpi( &rect, style, FALSE, ex_style, dpi );
        if( desc.custom_title_bar )
        {
            rect.top = 0;   // 上の枠とタイトルバーは無い(クライアント領域が上端から)
        }
        SetWindowPos( hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | ( desc.custom_title_bar ? SWP_FRAMECHANGED : 0 ) );

        self->set_fullscreen( desc.fullscreen );
        self->update_client_size();
        self->update_double_click();
        self->m_resized = false;   // 作成時のサイズはスワップチェーンの作成に使うので、リサイズ扱いにしない
        ImmAssociateContextEx( hwnd, nullptr, 0 );   // IME は set_text_input() で有効にするまで使わない
        if( desc.accept_files )
        {
            DragAcceptFiles( hwnd, TRUE );   // WM_DROPFILES
            // 管理者として動いていても、ふつうのエクスプローラーから落とせるように(UIPI。0x0049 は WM_COPYGLOBALDATA)
            for( const UINT allowed : { static_cast<UINT>( WM_DROPFILES ), static_cast<UINT>( WM_COPYDATA ), 0x0049u } )
            {
                ChangeWindowMessageFilterEx( hwnd, allowed, MSGFLT_ALLOW, nullptr );
            }
        }

        if( desc.visible )
        {
            self->show();
        }
        return self;
    }

    void window::update_double_click()
    {
        // SM_CXDOUBLECLK は1回目の位置を真ん中にした四角の幅(DPI ごと)
        const int pixel_width = GetSystemMetricsForDpi( SM_CXDOUBLECLK, m_dpi.load() );
        const int pixel_height = GetSystemMetricsForDpi( SM_CYDOUBLECLK, m_dpi.load() );
        m_input.set_double_click( static_cast<float>( GetDoubleClickTime() ) / 1000.0f, static_cast<float>( std::max( pixel_width, pixel_height ) ) * 0.5f );
    }

    window::~window()
    {
        if( m_hwnd )
        {
            HWND hwnd = static_cast<HWND>( m_hwnd );
            SetWindowLongPtrW( hwnd, GWLP_USERDATA, 0 );
            DestroyWindow( hwnd );
            m_hwnd = nullptr;
        }
    }

    void window::set_title( std::string_view title )
    {
        if( GetCurrentThreadId() == m_thread_id )
        {
            SetWindowTextW( static_cast<HWND>( m_hwnd ), utf8_to_wide( title ).c_str() );
            return;
        }
        bool post = false;
        {
            std::scoped_lock lock( m_title_mutex );
            post = m_pending_title.empty();   // 未処理のものがあれば、上書きするだけでよい
            m_pending_title.assign( title );
            if( m_pending_title.empty() )
            {
                m_pending_title = " ";
            }
        }
        if( post )
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_set_title, 0, 0 );
        }
    }

    void window::set_fullscreen( bool enabled )
    {
        if( m_fullscreen.exchange( enabled, std::memory_order_acq_rel ) == enabled || !m_hwnd )
        {
            return;
        }
        if( GetCurrentThreadId() == m_thread_id )
        {
            apply_fullscreen();
        }
        else
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_fullscreen, 0, 0 );
        }
    }

    void window::apply_fullscreen()
    {
        const HWND hwnd = static_cast<HWND>( m_hwnd );
        const bool enabled = m_fullscreen.load( std::memory_order_acquire );
        if( enabled == ( m_windowed != nullptr ) )
        {
            return;   // 送られている間に元へ戻された
        }
        const LONG_PTR style = GetWindowLongPtrW( hwnd, GWL_STYLE );
        if( enabled )
        {
            if( IsIconic( hwnd ) )
            {
                ShowWindow( hwnd, SW_RESTORE );
            }
            auto before = std::make_unique<windowed_state>();
            before->frame = style & static_cast<LONG_PTR>( WS_OVERLAPPEDWINDOW );
            GetWindowPlacement( hwnd, &before->placement );
            m_windowed = std::move( before );
            SetWindowLongPtrW( hwnd, GWL_STYLE, style & ~static_cast<LONG_PTR>( WS_OVERLAPPEDWINDOW ) );
            cover_monitor();
        }
        else
        {
            const std::unique_ptr<windowed_state> before = std::move( m_windowed );   // 下のメッセージの処理から、もう全画面でないと分かるように先に外す
            SetWindowLongPtrW( hwnd, GWL_STYLE, style | before->frame );
            SetWindowPlacement( hwnd, &before->placement );
            SetWindowPos( hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED );
        }
        update_client_size();
        m_redraw_requested = true;
        m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
    }

    void window::cover_monitor()
    {
        const HWND hwnd = static_cast<HWND>( m_hwnd );
        MONITORINFO monitor = { .cbSize = sizeof( MONITORINFO ) };
        if( GetMonitorInfoW( MonitorFromWindow( hwnd, MONITOR_DEFAULTTONEAREST ), &monitor ) )
        {
            const RECT& area = monitor.rcMonitor;
            SetWindowPos( hwnd, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED );
        }
    }

    void window::update_client_size()
    {
        RECT rect = {};
        GetClientRect( static_cast<HWND>( m_hwnd ), &rect );
        const u32 new_width = static_cast<u32>( rect.right - rect.left );
        const u32 new_height = static_cast<u32>( rect.bottom - rect.top );
        const u64 packed = ( static_cast<u64>( new_width ) << 32 ) | new_height;
        if( m_size.exchange( packed, std::memory_order_acq_rel ) != packed )
        {
            m_resized.store( true, std::memory_order_release );
            m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
        }
    }

    void window::set_cursor( cursor_shape shape )
    {
        if( m_cursor.exchange( shape, std::memory_order_relaxed ) != shape && m_hwnd )
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_set_cursor, 0, 0 );
        }
    }

    void window::set_text_input( bool enabled, const text_input_area& area )
    {
        bool post = false;
        {
            std::scoped_lock lock( m_text_input_mutex );
            if( m_text_input_enabled == enabled && ( !enabled || m_text_input_area == area ) )
            {
                return;
            }
            m_text_input_enabled = enabled;
            m_text_input_area = area;
            post = !std::exchange( m_text_input_posted, true );   // 未処理のものがあれば、上書きするだけでよい
        }
        if( post && m_hwnd )
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_text_input, 0, 0 );
        }
    }

    void window::cancel_composition()
    {
        m_input.composition_changed( {} );   // 次の read_input() から(IME が取り消すのを待たない)
        if( m_hwnd )
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_cancel_composition, 0, 0 );
        }
    }

    void window::wake()
    {
        m_redraw_requested.store( true, std::memory_order_release );
        m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
        if( m_hwnd )
        {
            PostMessageW( static_cast<HWND>( m_hwnd ), message_wake, 0, 0 );
        }
    }

    void window::show()
    {
        if( m_visible.exchange( true, std::memory_order_acq_rel ) )
        {
            return;
        }
        const HWND hwnd = static_cast<HWND>( m_hwnd );
        if( GetCurrentThreadId() == m_thread_id )
        {
            ShowWindow( hwnd, SW_SHOWNORMAL );
        }
        else
        {
            ShowWindowAsync( hwnd, SW_SHOWNORMAL );
        }
    }

    void window::bring_to_front()
    {
        const HWND hwnd = static_cast<HWND>( m_hwnd );
        if( IsIconic( hwnd ) )
        {
            ShowWindowAsync( hwnd, SW_RESTORE );
        }
        SetForegroundWindow( hwnd );
    }

    void window::minimize()
    {
        PostMessageW( static_cast<HWND>( m_hwnd ), WM_SYSCOMMAND, SC_MINIMIZE, 0 );
    }

    void window::toggle_maximize()
    {
        PostMessageW( static_cast<HWND>( m_hwnd ), WM_SYSCOMMAND, maximized() ? SC_RESTORE : SC_MAXIMIZE, 0 );
    }

    void window::request_close()
    {
        m_close_requested.store( true, std::memory_order_release );
        m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
        wake();
    }

    void window::clear_close_request()
    {
        m_close_requested.store( false, std::memory_order_release );
    }

    namespace detail
    {
        void notify_device_change();   // gamepad.cpp(ゲームパッドがつながった・外れたかもしれない)
    }

    namespace
    {
        glm::vec2 client_point( std::intptr_t lparam )
        {
            return glm::vec2( static_cast<float>( GET_X_LPARAM( lparam ) ), static_cast<float>( GET_Y_LPARAM( lparam ) ) );
        }

        // IME の変換中の文字列(キャレットと、変換の対象の文節。属性が ATTR_TARGET_* の範囲)
        ime_composition read_composition( HIMC context )
        {
            ime_composition composition;
            const std::wstring text = composition_string( context, GCS_COMPSTR );
            composition.text = wide_to_utf8( text );
            const LONG cursor = ImmGetCompositionStringW( context, GCS_CURSORPOS, nullptr, 0 );
            composition.caret = utf8_offset( text, cursor >= 0 ? static_cast<std::size_t>( cursor ) : text.size() );
            std::string attributes( static_cast<std::size_t>( std::max<LONG>( ImmGetCompositionStringW( context, GCS_COMPATTR, nullptr, 0 ), 0 ) ), '\0' );
            if( !attributes.empty() )
            {
                ImmGetCompositionStringW( context, GCS_COMPATTR, attributes.data(), static_cast<DWORD>( attributes.size() ) );
            }
            std::size_t begin = attributes.size();
            std::size_t end = attributes.size();
            for( std::size_t i = 0; i < attributes.size(); ++i )
            {
                if( attributes[ i ] == ATTR_TARGET_CONVERTED || attributes[ i ] == ATTR_TARGET_NOTCONVERTED )
                {
                    begin = std::min( begin, i );
                    end = i + 1;
                }
            }
            if( begin < end )
            {
                composition.target_begin = utf8_offset( text, begin );
                composition.target_end = utf8_offset( text, end );
            }
            return composition;
        }
    }

    // メッセージを種類ごとの処理に振り分ける。どれも値を返さなければ(処理しない、か DefWindowProc にも渡す)DefWindowProc に渡す
    std::intptr_t window::handle_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        using handler = message_result ( window::* )( u32, std::uintptr_t, std::intptr_t );
        static constexpr handler handlers[] = { &window::handle_window_message, &window::handle_title_bar_message, &window::handle_keyboard_message,
                                                &window::handle_ime_message, &window::handle_mouse_message };
        for( const handler h : handlers )
        {
            if( const message_result r = ( this->*h )( message, wparam, lparam ) )
            {
                return *r;
            }
        }
        return default_procedure( static_cast<HWND>( m_hwnd ), message, wparam, lparam );
    }

    // ウィンドウの状態と、ほかのスレッドから送られた頼み
    window::message_result window::handle_window_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        switch( message )
        {
        case WM_CLOSE:
            m_close_requested = true;   // ウィンドウはすぐには壊さず、アプリ側に判断を任せる
            m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
            return 0;

        case WM_SIZE:
            m_minimized = wparam == SIZE_MINIMIZED;
            if( !m_minimized )
            {
                m_maximized = wparam == SIZE_MAXIMIZED;
                update_client_size();
                m_redraw_requested = true;
                m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
            }
            return 0;

        case WM_PAINT:
        {
            // 無効領域を検証済みにしないと WM_PAINT が送られ続ける
            PAINTSTRUCT ps;
            BeginPaint( hwnd, &ps );
            EndPaint( hwnd, &ps );
            m_redraw_requested = true;
            m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;   // 背景の消去はしない(ちらつき防止)

        case WM_DROPFILES:
        {
            HDROP drop = reinterpret_cast<HDROP>( wparam );
            file_drop dropped;
            const UINT count = DragQueryFileW( drop, 0xFFFFFFFF, nullptr, 0 );
            for( UINT i = 0; i < count; ++i )
            {
                std::wstring name( DragQueryFileW( drop, i, nullptr, 0 ), L'\0' );
                DragQueryFileW( drop, i, name.data(), static_cast<UINT>( name.size() + 1 ) );
                dropped.paths.emplace_back( std::move( name ) );
            }
            POINT point{};
            DragQueryPoint( drop, &point );   // クライアント領域
            DragFinish( drop );
            dropped.position = glm::vec2( static_cast<float>( point.x ), static_cast<float>( point.y ) );
            m_input.files_dropped( std::move( dropped ) );
            return 0;
        }

        case WM_ACTIVATE:
            m_active = LOWORD( wparam ) != WA_INACTIVE;
            m_redraw_requested = true;
            m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
            return std::nullopt;   // フォーカスを移すため DefWindowProc にも渡す

        case WM_SETTINGCHANGE:
            update_double_click();   // ダブルクリックの速さを変えたとき
            return std::nullopt;

        case WM_DPICHANGED:
        {
            m_dpi = HIWORD( wparam );
            update_double_click();
            if( m_windowed )
            {
                cover_monitor();   // 全画面のまま、倍率の違うモニターへ移った
            }
            else
            {
                const auto* suggested = reinterpret_cast<const RECT*>( lparam );
                SetWindowPos( hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                              suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE );
            }
            m_redraw_requested = true;
            m_input.wake();   // 眠って待っているゲームスレッドを起こす(wait_for_events())
            return 0;
        }

        case WM_DISPLAYCHANGE:   // モニターの解像度か並びが変わった
            if( m_windowed )
            {
                cover_monitor();
            }
            return std::nullopt;

        case WM_DEVICECHANGE:
            detail::notify_device_change();
            return std::nullopt;

        case message_set_title:
        {
            std::string title;
            {
                std::scoped_lock lock( m_title_mutex );
                title.swap( m_pending_title );
            }
            SetWindowTextW( hwnd, utf8_to_wide( title ).c_str() );
            return 0;
        }

        case message_frame_change:
            apply_frame_change();
            return 0;

        case message_fullscreen:
            apply_fullscreen();
            return 0;

        case message_wake:
            return 0;   // 起こすだけ(メッセージの待機から戻る)

        default:
            return std::nullopt;
        }
    }

    window::message_result window::handle_keyboard_message( u32 message, std::uintptr_t wparam, std::intptr_t )
    {
        switch( message )
        {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
        {
            const bool is_down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
            m_input.key_changed( static_cast<u8>( wparam ), is_down );
            if( is_down && wparam != VK_PROCESSKEY )   // IME が使うキーは文字の入力に渡さない
            {
                m_input.key_typed( static_cast<u8>( wparam ), key_down( VK_SHIFT ), key_down( VK_CONTROL ), key_down( VK_MENU ) );
            }
            if( wparam == VK_F10 || wparam == VK_MENU )
            {
                // DefWindowProc に渡すと(F10、Alt だけを押して離す)メニューのモードに入り、次のキーが取られる。
                // F10 と Alt はメニューバー(ui::menu_bar)、Shift+F10 は右クリックのメニューに使う。Alt+F4・Alt+Space は渡す
                return 0;
            }
            return std::nullopt;   // Alt+F4 や WM_CHAR のために DefWindowProc にも渡す
        }

        case WM_SYSCHAR:
            if( wparam == ' ' )
            {
                return std::nullopt;   // Alt+Space: システムメニュー
            }
            return 0;   // Alt+文字: メニューの無いウィンドウでは DefWindowProc が鳴らす(メニューバーは WM_SYSKEYDOWN の key_typed で読む)

        case WM_CHAR:
            character_typed( static_cast<wchar_t>( wparam ) );
            return 0;

        default:
            return std::nullopt;
        }
    }

    // WM_CHAR の1単位(UTF-16)。サロゲートペアは後半が来てから入れる。制御文字(Enter、Tab、Backspace、Ctrl+文字)はキーとして扱う
    void window::character_typed( wchar_t unit )
    {
        if( unit >= 0xD800 && unit <= 0xDBFF )
        {
            m_high_surrogate = static_cast<u16>( unit );
            return;
        }
        std::wstring text;
        if( unit >= 0xDC00 && unit <= 0xDFFF )
        {
            if( m_high_surrogate != 0 )
            {
                text = { static_cast<wchar_t>( m_high_surrogate ), unit };
            }
        }
        else if( unit >= 0x20 && unit != 0x7F )
        {
            text = { unit };
        }
        m_high_surrogate = 0;
        if( !text.empty() )
        {
            m_input.text_typed( wide_to_utf8( text ) );
        }
    }

    // IME(変換中の文字列は自分で描くので、既定のウィンドウは出さない。候補ウィンドウは出す)
    window::message_result window::handle_ime_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        switch( message )
        {
        case WM_IME_SETCONTEXT:
            return default_procedure( hwnd, message, wparam, lparam & ~static_cast<std::intptr_t>( ISC_SHOWUICOMPOSITIONWINDOW ) );

        case WM_IME_STARTCOMPOSITION:
            return 0;

        case WM_IME_COMPOSITION:
        {
            HIMC context = ImmGetContext( hwnd );
            if( !context )
            {
                return std::nullopt;
            }
            if( lparam & GCS_RESULTSTR )
            {
                m_input.text_typed( wide_to_utf8( composition_string( context, GCS_RESULTSTR ) ) );
            }
            m_input.composition_changed( ( lparam & GCS_COMPSTR ) ? read_composition( context ) : ime_composition{} );
            ImmReleaseContext( hwnd, context );
            return 0;   // DefWindowProc に渡すと WM_IME_CHAR(と WM_CHAR)が来て、確定した文字が2回入る
        }

        case WM_IME_ENDCOMPOSITION:
            m_input.composition_changed( {} );
            return 0;

        case message_cancel_composition:
            if( HIMC context = ImmGetContext( hwnd ) )
            {
                ImmNotifyIME( context, NI_COMPOSITIONSTR, CPS_CANCEL, 0 );
                ImmReleaseContext( hwnd, context );
            }
            m_input.composition_changed( {} );
            return 0;

        case message_text_input:
            apply_text_input();
            return 0;

        default:
            return std::nullopt;
        }
    }

    // set_text_input() で求められた状態にする(IME の有効・無効と、変換中の文字列・候補ウィンドウの位置)
    void window::apply_text_input()
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        bool enabled = false;
        text_input_area area;
        {
            std::scoped_lock lock( m_text_input_mutex );
            enabled = m_text_input_enabled;
            area = m_text_input_area;
            m_text_input_posted = false;
        }
        if( enabled != m_ime_enabled )
        {
            ImmAssociateContextEx( hwnd, nullptr, enabled ? IACE_DEFAULT : 0 );
            m_ime_enabled = enabled;
            if( !enabled )
            {
                m_input.composition_changed( {} );
            }
        }
        if( !enabled )
        {
            return;
        }
        if( HIMC context = ImmGetContext( hwnd ) )
        {
            COMPOSITIONFORM composition = {};
            composition.dwStyle = CFS_POINT;
            composition.ptCurrentPos = { area.x, area.y };
            ImmSetCompositionWindow( context, &composition );
            CANDIDATEFORM candidate = {};
            candidate.dwIndex = 0;
            candidate.dwStyle = CFS_EXCLUDE;
            candidate.ptCurrentPos = { area.x, area.y + area.height };
            candidate.rcArea = { area.x, area.y, area.x + std::max( area.width, 1 ), area.y + area.height };
            ImmSetCandidateWindow( context, &candidate );
            ImmReleaseContext( hwnd, context );
        }
    }

    // マウス(ボタン、ホイール、カーソル、Raw Input の移動量)
    window::message_result window::handle_mouse_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        switch( message )
        {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            handle_mouse_button( message, wparam, lparam );
            return 0;

        case WM_MOUSEWHEEL:
            m_input.wheel_rotated( static_cast<float>( GET_WHEEL_DELTA_WPARAM( wparam ) ) / WHEEL_DELTA );
            return 0;

        case WM_MOUSEHWHEEL:
            m_input.wheel_rotated_horizontal( static_cast<float>( GET_WHEEL_DELTA_WPARAM( wparam ) ) / WHEEL_DELTA );
            return 0;

        case WM_MOUSEMOVE:
            m_input.cursor_moved( client_point( lparam ) );
            if( !m_tracking_leave )
            {
                // ウィンドウの外へ出たら WM_MOUSELEAVE を受け取る
                TRACKMOUSEEVENT track = { .cbSize = sizeof( TRACKMOUSEEVENT ), .dwFlags = TME_LEAVE, .hwndTrack = static_cast<HWND>( m_hwnd ), .dwHoverTime = 0 };
                m_tracking_leave = TrackMouseEvent( &track ) != FALSE;
            }
            return 0;

        case WM_MOUSELEAVE:
            m_tracking_leave = false;
            if( !cursor_in_client_or_maximize_button() )   // 最大化のボタンへ移っただけなら外へ出ていない
            {
                m_input.cursor_left();
            }
            return 0;

        case WM_SETCURSOR:
            if( LOWORD( lparam ) != HTCLIENT )
            {
                return std::nullopt;   // 枠の上では既定の形(大きさを変える矢印など)
            }
            SetCursor( system_cursor( m_cursor.load( std::memory_order_relaxed ) ) );
            return TRUE;

        case message_set_cursor:
            apply_cursor_shape();
            return 0;

        case WM_INPUT:
            handle_raw_input( lparam );
            return std::nullopt;   // 後片付けのため DefWindowProc に渡す

        case WM_KILLFOCUS:
            m_input.release_all();   // フォーカスが外れると、離した通知が来ない
            g_absolute_mouse_valid = false;   // 戻ったときに、離れていた間の移動を足さない
            return std::nullopt;

        case WM_CAPTURECHANGED:
            m_input.release_buttons();   // 別のウィンドウにキャプチャを取られたら、ボタンの離した通知は来ない
            return std::nullopt;

        default:
            return std::nullopt;
        }
    }

    // どれかのボタンを押している間はキャプチャする(ウィンドウの外で離しても届く)
    void window::handle_mouse_button( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        const bool is_down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN;
        const mouse_button button = message == WM_LBUTTONDOWN || message == WM_LBUTTONUP   ? mouse_button::left
                                    : message == WM_RBUTTONDOWN || message == WM_RBUTTONUP ? mouse_button::right
                                                                                           : mouse_button::middle;
        m_input.button_changed( button, is_down, client_point( lparam ) );
        if( ( wparam & ( MK_LBUTTON | MK_RBUTTON | MK_MBUTTON ) ) != 0 )
        {
            SetCapture( static_cast<HWND>( m_hwnd ) );
        }
        else
        {
            ReleaseCapture();
        }
    }

    // カーソルの形が変わった(set_cursor): カーソルがクライアント領域の上にあれば、すぐに形を変える
    void window::apply_cursor_shape()
    {
        HWND hwnd = static_cast<HWND>( m_hwnd );
        POINT screen = {};
        if( GetCursorPos( &screen ) && WindowFromPoint( screen ) == hwnd )
        {
            POINT p = screen;
            RECT client = {};
            if( ScreenToClient( hwnd, &p ) && GetClientRect( hwnd, &client ) && PtInRect( &client, p ) )
            {
                SetCursor( system_cursor( m_cursor.load( std::memory_order_relaxed ) ) );
            }
        }
    }

    // Raw Input のマウスの移動量
    void window::handle_raw_input( std::intptr_t lparam )
    {
        RAWINPUT raw = {};
        UINT bytes = sizeof( raw );
        if( GetRawInputData( reinterpret_cast<HRAWINPUT>( lparam ), RID_INPUT, &raw, &bytes, sizeof( RAWINPUTHEADER ) ) == static_cast<UINT>( -1 ) ||
            raw.header.dwType != RIM_TYPEMOUSE )
        {
            return;
        }
        const RAWMOUSE& mouse = raw.data.mouse;
        if( ( mouse.usFlags & MOUSE_MOVE_ABSOLUTE ) == 0 )
        {
            m_input.mouse_moved( glm::vec2( static_cast<float>( mouse.lLastX ), static_cast<float>( mouse.lLastY ) ) );
            return;
        }
        // リモートデスクトップ・仮想マシン・ペンなどは、移動量ではなく画面の中の位置(0〜65535)を送ってくる。
        // ピクセルに直して、前の位置との差を移動量にする
        const bool virtual_desktop = ( mouse.usFlags & MOUSE_VIRTUAL_DESKTOP ) != 0;
        const glm::vec2 screen( static_cast<float>( GetSystemMetrics( virtual_desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN ) ),
                                static_cast<float>( GetSystemMetrics( virtual_desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN ) ) );
        const glm::vec2 position = glm::vec2( static_cast<float>( mouse.lLastX ), static_cast<float>( mouse.lLastY ) ) / 65535.0f * screen;
        if( g_absolute_mouse_valid )
        {
            m_input.mouse_moved( position - g_absolute_mouse );
        }
        g_absolute_mouse = position;
        g_absolute_mouse_valid = true;
    }
}
