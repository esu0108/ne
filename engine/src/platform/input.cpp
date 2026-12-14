// 入力の積み上げ(OS に依存しない。Win32 のメッセージからの変換は window.cpp、ゲームパッドは gamepad.cpp)

#include "ne/platform/input.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace ne::platform
{
    void input_accumulator::key_changed( u8 virtual_key, bool is_down )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        if( is_down && !m_state.keys_down[ virtual_key ] )
        {
            m_state.keys_pressed[ virtual_key ] = true;   // 押し続けたときの繰り返しは数えない
        }
        m_state.keys_down[ virtual_key ] = is_down;
    }

    void input_accumulator::files_dropped( file_drop drop )
    {
        if( drop.paths.empty() )
        {
            return;
        }
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.file_drops.push_back( std::move( drop ) );
    }

    void input_accumulator::text_typed( std::string_view utf8 )
    {
        if( utf8.empty() )
        {
            return;
        }
        std::scoped_lock lock( m_mutex );
        touched();
        std::vector<text_event>& events = m_state.text_events;
        if( !events.empty() && events.back().type == text_event::kind::text )
        {
            events.back().text += utf8;   // 続けて入力した文字はまとめる
            return;
        }
        events.push_back( { .type = text_event::kind::text, .text = std::string( utf8 ) } );
    }

    void input_accumulator::key_typed( u8 virtual_key, bool shift, bool control, bool alt )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.text_events.push_back(
            { .type = text_event::kind::key, .pressed_key = static_cast<key>( virtual_key ), .shift = shift, .control = control, .alt = alt } );
    }

    void input_accumulator::composition_changed( const ime_composition& composition )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.composition = composition;
    }

    void input_accumulator::button_changed( mouse_button button, bool is_down )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        const auto index = static_cast<u8>( button );
        if( is_down && !m_state.buttons_down[ index ] )
        {
            m_state.buttons_pressed[ index ] = true;
        }
        if( m_state.buttons_down[ index ] != is_down )
        {
            m_state.pointer_events.push_back( { button, is_down, m_state.cursor } );
        }
        m_state.buttons_down[ index ] = is_down;
    }

    void input_accumulator::button_changed( mouse_button button, bool is_down, glm::vec2 position )
    {
        {
            std::scoped_lock lock( m_mutex );
            touched();
            m_state.cursor = position;
            m_state.cursor_inside = true;
        }
        button_changed( button, is_down );
    }

    void input_accumulator::mouse_moved( glm::vec2 delta )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.mouse_delta += delta;
    }

    void input_accumulator::wheel_rotated( float notches )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.wheel += notches;
    }

    void input_accumulator::wheel_rotated_horizontal( float notches )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.wheel_horizontal += notches;
    }

    void input_accumulator::cursor_moved( glm::vec2 position )
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.cursor = position;
        m_state.cursor_inside = true;
    }

    void input_accumulator::cursor_left()
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.cursor_inside = false;
    }

    void input_accumulator::release_buttons_locked()
    {
        for( u8 i = 0; i < mouse_button_count; ++i )
        {
            if( m_state.buttons_down[ i ] )
            {
                m_state.pointer_events.push_back( { static_cast<mouse_button>( i ), false, m_state.cursor } );
            }
        }
        m_state.buttons_down.reset();
    }

    void input_accumulator::release_all()
    {
        std::scoped_lock lock( m_mutex );
        touched();
        m_state.keys_down.reset();
        release_buttons_locked();
    }

    void input_accumulator::release_buttons()
    {
        std::scoped_lock lock( m_mutex );
        touched();
        release_buttons_locked();
    }

    void input_accumulator::set_double_click( float seconds, float distance )
    {
        std::scoped_lock lock( m_mutex );
        m_state.double_click_time = seconds;
        m_state.double_click_distance = distance;
    }

    input_state input_accumulator::read()
    {
        std::scoped_lock lock( m_mutex );
        m_read_events = m_events;
        input_state out = m_state;
        m_state.keys_pressed.reset();
        m_state.buttons_pressed.reset();
        m_state.mouse_delta = glm::vec2( 0.0f );
        m_state.wheel = 0.0f;
        m_state.wheel_horizontal = 0.0f;
        m_state.pointer_events.clear();
        m_state.text_events.clear();
        m_state.file_drops.clear();
        return out;
    }

    void input_accumulator::wake()
    {
        std::scoped_lock lock( m_mutex );
        touched();
    }

    bool input_accumulator::wait( std::chrono::milliseconds timeout )
    {
        std::unique_lock lock( m_mutex );
        return m_changed.wait_for( lock, timeout, [ this ] { return m_events != m_read_events; } );
    }

    void input_accumulator::touched()
    {
        ++m_events;
        m_changed.notify_all();
        if( input_accumulator* other = m_forward.load( std::memory_order_acquire ) )
        {
            other->wake();   // 別のコンテナのロック(こちらを起こし返すことはない)
        }
    }

    // --- ゲームパッド ---

    void gamepad_accumulator::set( u32 index, const gamepad_reading& reading )
    {
        if( index >= max_gamepads )
        {
            return;
        }
        std::scoped_lock lock( m_mutex );
        gamepad_state& s = m_state[ index ];
        const u16 before = s.buttons;
        const u16 after = reading.connected ? reading.buttons : u16( 0 );
        s.pressed_buttons |= static_cast<u16>( after & ~before );
        s.released_buttons |= static_cast<u16>( before & ~after );
        static_cast<gamepad_reading&>( s ) = reading;
        s.buttons = after;
        if( !reading.connected )
        {
            s.left_stick = s.right_stick = glm::vec2( 0.0f );
            s.left_trigger = s.right_trigger = 0.0f;
        }
    }

    gamepad_states gamepad_accumulator::read()
    {
        std::scoped_lock lock( m_mutex );
        const gamepad_states out = m_state;
        for( gamepad_state& s : m_state )
        {
            s.pressed_buttons = 0;
            s.released_buttons = 0;
        }
        return out;
    }

    glm::vec2 apply_stick_deadzone( glm::vec2 raw, float deadzone ) noexcept
    {
        const float length = glm::length( raw );
        if( length <= deadzone || length <= 0.0f )
        {
            return glm::vec2( 0.0f );
        }
        const float scaled = std::min( ( length - deadzone ) / std::max( 1.0f - deadzone, 1e-6f ), 1.0f );
        return raw * ( scaled / length );
    }

    float apply_trigger_threshold( float raw, float threshold ) noexcept
    {
        if( raw <= threshold )
        {
            return 0.0f;
        }
        return std::min( ( raw - threshold ) / std::max( 1.0f - threshold, 1e-6f ), 1.0f );
    }
}
