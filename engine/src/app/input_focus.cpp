#include "ne/app/input_focus.h"

#include "ne/core/assert.h"

#include <cmath>

namespace ne::app
{
    void input_focus::begin_frame( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads )
    {
        m_input = &input;
        m_gamepads = {};
        std::copy_n( gamepads.begin(), std::min<std::size_t>( gamepads.size(), m_gamepads.size() ), m_gamepads.begin() );
        m_layers.clear();
        m_pointer_owner = -1;
        m_keyboard_owner = -1;
        m_gamepad_owner = -1;
    }

    void input_focus::add( const layer_ref& layer, bool pointer, bool keyboard, bool gamepad )
    {
        const int index = static_cast<int>( m_layers.size() );
        m_layers.push_back( layer );
        if( pointer && m_pointer_owner < 0 )
        {
            m_pointer_owner = index;
        }
        if( keyboard && m_keyboard_owner < 0 )
        {
            m_keyboard_owner = index;
        }
        if( gamepad && m_gamepad_owner < 0 )
        {
            m_gamepad_owner = index;
        }
    }

    platform::gamepad_states input_focus::game_gamepads() const
    {
        platform::gamepad_states out = m_gamepads;
        if( !gamepad_free() )
        {
            for( platform::gamepad_state& pad : out )
            {
                const bool connected = pad.connected;
                pad = {};
                pad.connected = connected;
            }
        }
        return out;
    }

    platform::input_state input_focus::game_input() const
    {
        NE_ASSERT( m_input != nullptr && "game_input() は begin_frame() の後に呼びます" );
        if( m_input == nullptr )
        {
            return {};
        }
        platform::input_state input = *m_input;
        if( !pointer_free() )
        {
            input.buttons_down.reset();
            input.buttons_pressed.reset();
            input.mouse_delta = glm::vec2( 0.0f );
            input.wheel = 0.0f;
            input.wheel_horizontal = 0.0f;
            input.pointer_events.clear();
            input.file_drops.clear();
        }
        if( !keyboard_free() )
        {
            input.keys_down.reset();
            input.keys_pressed.reset();
            input.text_events.clear();
        }
        return input;
    }

    void input_focus::apply( platform::window& window )
    {
        if( m_layers.empty() && !m_sent_cursor )
        {
            return;   // レイヤーを使わないアプリ(カーソルと IME を自分で決める)には触らない
        }
        const platform::cursor_shape cursor =
            pointer_free() ? platform::cursor_shape::arrow : m_layers[ m_pointer_owner ].cursor( m_layers[ m_pointer_owner ].object );
        if( m_sent_cursor != cursor )
        {
            window.set_cursor( cursor );
            m_sent_cursor = cursor;
        }

        std::optional<platform::text_input_area> text_input;
        if( !keyboard_free() )
        {
            const layer_ref& owner = m_layers[ m_keyboard_owner ];
            if( const std::optional<ui::rect> area = owner.text_input_area( owner.object ) )
            {
                text_input = platform::text_input_area{ .x = static_cast<i32>( area->min.x ),
                                                        .y = static_cast<i32>( area->min.y ),
                                                        .width = static_cast<i32>( std::ceil( area->width() ) ),
                                                        .height = static_cast<i32>( std::ceil( area->height() ) ) };
            }
        }
        if( m_sent_text_input != text_input )
        {
            window.set_text_input( text_input.has_value(), text_input.value_or( platform::text_input_area{} ) );
            m_sent_text_input = text_input;
        }

        for( const layer_ref& layer : m_layers )
        {
            if( layer.committed_composition( layer.object ) )
            {
                window.cancel_composition();   // 確定した文字列は元のフィールドにある。IME に残ったものを次のフィールドに入れない
                break;
            }
        }
        m_layers.clear();   // レイヤーはこのフレームだけ(次の begin_frame() まで触らない)
    }
}
