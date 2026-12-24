#include "support/fake_window.h"

#include "support/fake_platform.h"

#include "ne/platform/window.h"

#include <atomic>

namespace ne::platform
{
    namespace
    {
        // handle_message() で受けるテスト用のメッセージ
        enum fake_message : u32
        {
            message_resize = 0x7001,      // wparam: 幅、lparam: 高さ
            message_minimize = 0x7002,    // wparam: 最小化なら 1
            message_key = 0x7003,         // wparam: 仮想キー、lparam: 押したら 1
            message_title = 0x7004,       // 戻り値: タイトルの std::string*
            message_text_input = 0x7005,  // lparam: 書く先の std::optional<text_input_area>*
            message_pointer = 0x7006,     // lparam: test::pointer_action*
        };

        std::atomic<int> g_cancelled_compositions = 0;
    }

    struct window::windowed_state
    {
    };

    window::window() = default;

    result<std::unique_ptr<window>> window::create( const window_desc& desc )
    {
        std::unique_ptr<window> self( new window() );
        self->m_size = ( static_cast<u64>( desc.width ) << 32 ) | desc.height;
        self->m_custom_title_bar = desc.custom_title_bar;
        self->m_frame_custom = desc.custom_title_bar;
        self->m_fullscreen = desc.fullscreen;
        self->m_active = true;
        self->m_visible = desc.visible;
        return self;
    }

    window::~window() = default;

    void window::set_title( std::string_view title )
    {
        std::scoped_lock lock( m_title_mutex );
        m_pending_title.assign( title );
    }

    void window::set_cursor( cursor_shape shape ) { m_cursor.store( shape, std::memory_order_relaxed ); }

    void window::set_text_input( bool enabled, const text_input_area& area )
    {
        std::scoped_lock lock( m_text_input_mutex );
        m_text_input_enabled = enabled;
        m_text_input_area = area;
    }

    void window::cancel_composition() { ++g_cancelled_compositions; }
    void window::wake() {}
    void window::set_fullscreen( bool enabled ) { m_fullscreen.store( enabled, std::memory_order_release ); }
    void window::set_custom_title_bar( bool enabled ) { m_custom_title_bar.store( enabled, std::memory_order_release ); }

    void window::set_title_bar_layout( const title_bar_layout& layout )
    {
        std::scoped_lock lock( m_title_bar_mutex );
        m_title_bar = layout;
        m_title_bar_set = true;
    }

    void window::show() { m_visible.store( true, std::memory_order_release ); }
    void window::bring_to_front() { m_minimized.store( false, std::memory_order_release ); }
    void window::minimize() { m_minimized.store( true, std::memory_order_release ); }
    void window::toggle_maximize() { m_maximized.store( !m_maximized.load(), std::memory_order_release ); }

    void window::request_close()
    {
        m_close_requested.store( true, std::memory_order_release );
        test::allow_message_loop_to_end();
    }

    void window::clear_close_request()
    {
        m_close_requested.store( false, std::memory_order_release );
    }

    std::intptr_t window::handle_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        switch( message )
        {
        case message_resize:
            m_size.store( ( static_cast<u64>( wparam ) << 32 ) | static_cast<u32>( lparam ), std::memory_order_release );
            m_resized.store( true, std::memory_order_release );
            return 0;
        case message_minimize: m_minimized.store( wparam != 0, std::memory_order_release ); return 0;
        case message_key: m_input.key_changed( static_cast<u8>( wparam ), lparam != 0 ); return 0;
        case message_pointer:
        {
            const auto& a = *reinterpret_cast<const test::pointer_action*>( lparam );
            m_input.cursor_moved( a.position );
            if( a.press )
            {
                m_input.button_changed( mouse_button::left, true, a.position );
            }
            if( a.release )
            {
                m_input.button_changed( mouse_button::left, false, a.position );
            }
            if( a.wheel != 0.0f )
            {
                m_input.wheel_rotated( a.wheel );
            }
            return 0;
        }
        case message_title: return reinterpret_cast<std::intptr_t>( &m_pending_title );
        case message_text_input:
        {
            std::scoped_lock lock( m_text_input_mutex );
            auto& out = *reinterpret_cast<std::optional<text_input_area>*>( lparam );
            out = m_text_input_enabled ? std::optional( m_text_input_area ) : std::nullopt;
            return 0;
        }
        default: return 0;
        }
    }
}

namespace ne::test
{
    void resize_window( platform::window& window, u32 width, u32 height )
    {
        (void)window.handle_message( platform::message_resize, width, height );
    }

    void set_window_minimized( platform::window& window, bool minimized )
    {
        (void)window.handle_message( platform::message_minimize, minimized ? 1 : 0, 0 );
    }

    void set_key( platform::window& window, u8 virtual_key, bool down )
    {
        (void)window.handle_message( platform::message_key, virtual_key, down ? 1 : 0 );
    }

    void pointer( platform::window& window, const pointer_action& action )
    {
        (void)window.handle_message( platform::message_pointer, 0, reinterpret_cast<std::intptr_t>( &action ) );
    }

    std::string window_title( platform::window& window )
    {
        return *reinterpret_cast<const std::string*>( window.handle_message( platform::message_title, 0, 0 ) );
    }

    std::optional<platform::text_input_area> window_text_input( platform::window& window )
    {
        std::optional<platform::text_input_area> area;
        (void)window.handle_message( platform::message_text_input, 0, reinterpret_cast<std::intptr_t>( &area ) );
        return area;
    }

    int cancelled_compositions() { return platform::g_cancelled_compositions.load(); }
}
