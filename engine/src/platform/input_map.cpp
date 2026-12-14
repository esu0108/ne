#include "ne/platform/input_map.h"

#include "ne/core/log.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <utility>

namespace ne::platform
{
    namespace
    {
        constexpr std::array<std::pair<std::string_view, key>, 18> named_keys = { {
            { "space", key::space },       { "enter", key::enter },         { "escape", key::escape }, { "tab", key::tab },
            { "shift", key::shift },       { "control", key::control },     { "alt", key::alt },       { "backspace", key::backspace },
            { "left", key::left },         { "right", key::right },         { "up", key::up },         { "down", key::down },
            { "page_up", key::page_up },   { "page_down", key::page_down }, { "home", key::home },     { "end", key::end },
            { "delete", key::delete_key }, { "apps", key::apps },
        } };

        constexpr std::array<std::pair<std::string_view, gamepad_button>, 14> pad_buttons = { {
            { "a", gamepad_button::a },
            { "b", gamepad_button::b },
            { "x", gamepad_button::x },
            { "y", gamepad_button::y },
            { "start", gamepad_button::start },
            { "back", gamepad_button::back },
            { "left_shoulder", gamepad_button::left_shoulder },
            { "right_shoulder", gamepad_button::right_shoulder },
            { "left_thumb", gamepad_button::left_thumb },
            { "right_thumb", gamepad_button::right_thumb },
            { "dpad_up", gamepad_button::dpad_up },
            { "dpad_down", gamepad_button::dpad_down },
            { "dpad_left", gamepad_button::dpad_left },
            { "dpad_right", gamepad_button::dpad_right },
        } };

        std::optional<key> key_named( std::string_view name )
        {
            if( name.size() == 1 && name[ 0 ] >= 'a' && name[ 0 ] <= 'z' )
            {
                return static_cast<key>( name[ 0 ] - 'a' + 'A' );
            }
            if( name.size() == 7 && name.starts_with( "digit_" ) && name[ 6 ] >= '0' && name[ 6 ] <= '9' )
            {
                return static_cast<key>( name[ 6 ] );
            }
            if( name.size() >= 2 && name.size() <= 3 && name[ 0 ] == 'f' )
            {
                int n = 0;
                const auto [ end, ec ] = std::from_chars( name.data() + 1, name.data() + name.size(), n );
                if( ec == std::errc() && end == name.data() + name.size() && n >= 1 && n <= 12 )
                {
                    return static_cast<key>( static_cast<int>( key::f1 ) + n - 1 );
                }
            }
            for( const auto& [ text, k ] : named_keys )
            {
                if( text == name )
                {
                    return k;
                }
            }
            return std::nullopt;
        }

        // "key.w" など(修飾は含まない)
        std::optional<input_binding> source_named( std::string_view source )
        {
            input_binding b;
            if( source.starts_with( "key." ) )
            {
                const std::optional<key> k = key_named( source.substr( 4 ) );
                if( !k )
                {
                    return std::nullopt;
                }
                b.kind = input_kind::key;
                b.code = static_cast<u16>( *k );
                return b;
            }
            if( source.starts_with( "mouse." ) )
            {
                const std::string_view name = source.substr( 6 );
                constexpr std::pair<std::string_view, mouse_button> buttons[] = {
                    { "left", mouse_button::left }, { "right", mouse_button::right }, { "middle", mouse_button::middle } };
                for( const auto& [ text, button ] : buttons )
                {
                    if( text == name )
                    {
                        b.kind = input_kind::mouse_button;
                        b.code = static_cast<u16>( button );
                        return b;
                    }
                }
                if( name == "delta" )
                {
                    b.kind = input_kind::mouse_delta;
                    return b;
                }
                if( name == "wheel" )
                {
                    b.kind = input_kind::mouse_wheel;
                    return b;
                }
                return std::nullopt;
            }
            if( source.starts_with( "pad." ) )
            {
                const std::string_view name = source.substr( 4 );
                constexpr std::pair<std::string_view, input_kind> analog[] = { { "left_stick", input_kind::pad_left_stick },
                                                                               { "right_stick", input_kind::pad_right_stick },
                                                                               { "left_trigger", input_kind::pad_left_trigger },
                                                                               { "right_trigger", input_kind::pad_right_trigger } };
                for( const auto& [ text, kind ] : analog )
                {
                    if( text == name )
                    {
                        b.kind = kind;
                        return b;
                    }
                }
                for( const auto& [ text, button ] : pad_buttons )
                {
                    if( text == name )
                    {
                        b.kind = input_kind::pad_button;
                        b.code = static_cast<u16>( button );
                        return b;
                    }
                }
            }
            return std::nullopt;
        }

        std::vector<std::string_view> words_of( std::string_view line )
        {
            std::vector<std::string_view> out;
            std::size_t k = 0;
            while( k < line.size() )
            {
                while( k < line.size() && ( line[ k ] == ' ' || line[ k ] == '\t' || line[ k ] == '\r' ) )
                {
                    ++k;
                }
                const std::size_t from = k;
                while( k < line.size() && line[ k ] != ' ' && line[ k ] != '\t' && line[ k ] != '\r' )
                {
                    ++k;
                }
                if( k > from )
                {
                    out.push_back( line.substr( from, k - from ) );
                }
            }
            return out;
        }

        // 入力と修飾(words[ 0 ] が入力)。読めなければ理由
        std::optional<std::string> read_binding( std::span<const std::string_view> words, input_binding& out )
        {
            if( words.empty() )
            {
                return std::string( "入力がありません" );
            }
            const std::optional<input_binding> source = source_named( words[ 0 ] );
            if( !source )
            {
                return std::format( "知らない入力 {}", words[ 0 ] );
            }
            const std::string action = std::move( out.action );
            const u32 line = out.line;
            out = *source;
            out.action = action;
            out.line = line;
            for( const std::string_view w : words.subspan( 1 ) )
            {
                if( w == "+x" || w == "-x" || w == "+y" || w == "-y" )
                {
                    out.component = w[ 1 ] == 'x' ? 0 : 1;
                    out.sign = w[ 0 ] == '-' ? -1.0f : 1.0f;
                }
                else if( w == "+" || w == "-" )
                {
                    out.sign = w[ 0 ] == '-' ? -1.0f : 1.0f;
                }
                else if( w.starts_with( "scale=" ) )
                {
                    const std::string_view number = w.substr( 6 );
                    float value = 0.0f;
                    const auto [ end, ec ] = std::from_chars( number.data(), number.data() + number.size(), value );
                    if( ec != std::errc() || end != number.data() + number.size() )
                    {
                        return std::format( "scale の値を読めません({})", number );
                    }
                    out.scale = value;
                }
                else
                {
                    return std::format( "知らない修飾 {}", w );
                }
            }
            return std::nullopt;
        }

        bool is_digital( input_kind kind ) noexcept
        {
            return kind == input_kind::key || kind == input_kind::mouse_button || kind == input_kind::pad_button;
        }
        bool is_mouse_motion( input_kind kind ) noexcept { return kind == input_kind::mouse_delta || kind == input_kind::mouse_wheel; }
        bool is_pad( input_kind kind ) noexcept { return kind >= input_kind::pad_button; }
        bool is_two_values( input_kind kind ) noexcept
        {
            return kind == input_kind::mouse_delta || kind == input_kind::pad_left_stick || kind == input_kind::pad_right_stick;
        }

        glm::vec2 clamp_length( glm::vec2 v ) noexcept
        {
            const float length = glm::length( v );
            return length > 1.0f ? v / length : v;
        }
    }

    std::string input_source_name( input_kind kind, u16 code )
    {
        switch( kind )
        {
        case input_kind::key:
        {
            const char c = static_cast<char>( code );
            if( c >= 'A' && c <= 'Z' )
            {
                return std::string( "key." ) + static_cast<char>( c - 'A' + 'a' );
            }
            if( c >= '0' && c <= '9' )
            {
                return std::string( "key.digit_" ) + c;
            }
            if( code >= static_cast<u16>( key::f1 ) && code <= static_cast<u16>( key::f12 ) )
            {
                return std::format( "key.f{}", code - static_cast<u16>( key::f1 ) + 1 );
            }
            for( const auto& [ text, k ] : named_keys )
            {
                if( static_cast<u16>( k ) == code )
                {
                    return "key." + std::string( text );
                }
            }
            return {};
        }
        case input_kind::mouse_button:
            return code == static_cast<u16>( mouse_button::left )    ? "mouse.left"
                   : code == static_cast<u16>( mouse_button::right ) ? "mouse.right"
                                                                      : "mouse.middle";
        case input_kind::mouse_delta: return "mouse.delta";
        case input_kind::mouse_wheel: return "mouse.wheel";
        case input_kind::pad_button:
            for( const auto& [ text, button ] : pad_buttons )
            {
                if( static_cast<u16>( button ) == code )
                {
                    return "pad." + std::string( text );
                }
            }
            return {};
        case input_kind::pad_left_stick: return "pad.left_stick";
        case input_kind::pad_right_stick: return "pad.right_stick";
        case input_kind::pad_left_trigger: return "pad.left_trigger";
        case input_kind::pad_right_trigger: return "pad.right_trigger";
        }
        return {};
    }

    std::string format_input_binding( const input_binding& binding )
    {
        std::string out = input_source_name( binding.kind, binding.code );
        if( binding.component >= 0 )
        {
            out += binding.sign < 0.0f ? ( binding.component == 0 ? " -x" : " -y" ) : ( binding.component == 0 ? " +x" : " +y" );
        }
        else if( binding.sign < 0.0f )
        {
            out += " -";
        }
        if( binding.scale != 1.0f )
        {
            out += std::format( " scale={}", binding.scale );
        }
        return out;
    }

    std::optional<input_binding> first_pressed_input( const input_state& input, std::span<const gamepad_state> gamepads )
    {
        for( u16 code = 0; code < input.keys_pressed.size(); ++code )
        {
            if( input.keys_pressed[ code ] && !input_source_name( input_kind::key, code ).empty() )
            {
                return input_binding{ .kind = input_kind::key, .code = code };
            }
        }
        for( const pointer_event& e : input.pointer_events )   // このフレームの中で押して離しても拾う
        {
            if( e.down )
            {
                return input_binding{ .kind = input_kind::mouse_button, .code = static_cast<u16>( e.button ) };
            }
        }
        for( u16 code = 0; code < input.buttons_pressed.size(); ++code )
        {
            if( input.buttons_pressed[ code ] )
            {
                return input_binding{ .kind = input_kind::mouse_button, .code = code };
            }
        }
        for( const gamepad_state& pad : gamepads )
        {
            if( !pad.connected )
            {
                continue;
            }
            for( const auto& [ text, button ] : pad_buttons )
            {
                if( pad.pressed( button ) )
                {
                    return input_binding{ .kind = input_kind::pad_button, .code = static_cast<u16>( button ) };
                }
            }
            if( glm::length( pad.left_stick ) >= 0.5f )
            {
                return input_binding{ .kind = input_kind::pad_left_stick };
            }
            if( glm::length( pad.right_stick ) >= 0.5f )
            {
                return input_binding{ .kind = input_kind::pad_right_stick };
            }
            if( pad.left_trigger >= 0.5f )
            {
                return input_binding{ .kind = input_kind::pad_left_trigger };
            }
            if( pad.right_trigger >= 0.5f )
            {
                return input_binding{ .kind = input_kind::pad_right_trigger };
            }
        }
        return std::nullopt;
    }

    input_map_parse_result parse_input_map( std::string_view text, std::string_view file_name )
    {
        input_map_parse_result parsed;
        u32 line_number = 0;
        std::size_t k = 0;
        while( k <= text.size() )
        {
            const std::size_t nl = text.find( '\n', k );
            std::string_view line = text.substr( k, nl == std::string_view::npos ? std::string_view::npos : nl - k );
            ++line_number;
            if( const std::size_t hash = line.find( '#' ); hash != std::string_view::npos )
            {
                line = line.substr( 0, hash );
            }
            const std::vector<std::string_view> words = words_of( line );
            if( !words.empty() )
            {
                input_binding b{ .action = std::string( words[ 0 ] ), .line = line_number };
                if( const std::optional<std::string> why = read_binding( std::span( words ).subspan( 1 ), b ) )
                {
                    parsed.messages.push_back( std::format( "{}:{}: {}", file_name, line_number, *why ) );
                    log_warning( "入力の割り当て: {}", parsed.messages.back() );
                    ++parsed.errors;
                }
                else
                {
                    parsed.bindings.push_back( std::move( b ) );
                }
            }
            if( nl == std::string_view::npos )
            {
                break;
            }
            k = nl + 1;
        }
        return parsed;
    }

    void input_actions::set_bindings( std::vector<input_binding> list )
    {
        m_bindings = std::move( list );
        rebuild_states();
    }

    bool input_actions::bind( std::string_view action, std::string_view source )
    {
        input_binding b{ .action = std::string( action ) };
        const std::vector<std::string_view> words = words_of( source );
        if( const std::optional<std::string> why = read_binding( words, b ) )
        {
            log_warning( "入力の割り当て {}: {}", action, *why );
            return false;
        }
        m_bindings.push_back( std::move( b ) );
        rebuild_states();
        return true;
    }

    void input_actions::rebuild_states()
    {
        std::vector<state> next;
        for( const input_binding& b : m_bindings )
        {
            if( std::ranges::none_of( next, [ & ]( const state& s ) { return s.action == b.action; } ) )
            {
                state s{ .action = b.action };
                if( const state* old = find( b.action ) )
                {
                    s = *old;   // 押している状態を残す(読み直しで pressed() が出ないように)
                }
                next.push_back( std::move( s ) );
            }
        }
        m_states = std::move( next );
    }

    void input_actions::update( const input_state& input, std::span<const gamepad_state> gamepads )
    {
        for( state& s : m_states )
        {
            s.was_down = s.down;
            s.down = false;
            s.pressed = false;
            s.axis = 0.0f;
            s.axis2 = glm::vec2( 0.0f );
            float bounded_axis = 0.0f;
            float unbounded_axis = 0.0f;
            glm::vec2 bounded = glm::vec2( 0.0f );
            glm::vec2 unbounded = glm::vec2( 0.0f );
            for( const input_binding& b : m_bindings )
            {
                if( b.action != s.action )
                {
                    continue;
                }
                glm::vec2 value = glm::vec2( 0.0f );   // 2 つの値(1 つなら x)
                bool button = false;
                bool button_pressed = false;
                switch( b.kind )
                {
                case input_kind::key:
                    button = input.down( static_cast<key>( b.code ) );
                    button_pressed = input.pressed( static_cast<key>( b.code ) );
                    break;
                case input_kind::mouse_button:
                    button = input.down( static_cast<mouse_button>( b.code ) );
                    button_pressed = input.pressed( static_cast<mouse_button>( b.code ) );
                    break;
                case input_kind::mouse_delta: value = input.mouse_delta; break;
                case input_kind::mouse_wheel: value.x = input.wheel; break;
                default:
                    for( u32 i = 0; i < gamepads.size(); ++i )
                    {
                        const gamepad_state& pad = gamepads[ i ];
                        if( !pad.connected || ( m_gamepad && *m_gamepad != i ) )
                        {
                            continue;
                        }
                        switch( b.kind )
                        {
                        case input_kind::pad_button:
                            button = button || pad.down( static_cast<gamepad_button>( b.code ) );
                            button_pressed = button_pressed || pad.pressed( static_cast<gamepad_button>( b.code ) );
                            break;
                        case input_kind::pad_left_stick: value += pad.left_stick; break;
                        case input_kind::pad_right_stick: value += pad.right_stick; break;
                        case input_kind::pad_left_trigger: value.x += pad.left_trigger; break;
                        case input_kind::pad_right_trigger: value.x += pad.right_trigger; break;
                        default: break;
                        }
                    }
                    break;
                }
                if( is_digital( b.kind ) )
                {
                    value.x = button ? 1.0f : 0.0f;
                    s.down = s.down || button;
                    s.pressed = s.pressed || button_pressed;
                }
                value *= b.sign * b.scale;
                // 1 つの軸: 2 つの値なら成分を選ぶ
                const float one = is_two_values( b.kind ) && b.component == 1 ? value.y : value.x;
                // 2 つの軸: 1 つの値は書いた成分(無ければ x)に、2 つの値はそのまま
                glm::vec2 two = value;
                if( !is_two_values( b.kind ) )
                {
                    two = b.component == 1 ? glm::vec2( 0.0f, value.x ) : glm::vec2( value.x, 0.0f );
                }
                else if( b.component >= 0 )
                {
                    two = b.component == 1 ? glm::vec2( 0.0f, value.y ) : glm::vec2( value.x, 0.0f );
                }
                if( is_mouse_motion( b.kind ) )
                {
                    unbounded_axis += one;
                    unbounded += two;
                }
                else
                {
                    bounded_axis += one;
                    bounded += two;
                    if( !is_digital( b.kind ) && is_pad( b.kind ) && std::abs( one ) >= 0.5f )
                    {
                        s.down = true;   // スティック・トリガーもボタンとして使える
                    }
                }
            }
            s.axis = std::clamp( bounded_axis, -1.0f, 1.0f ) + unbounded_axis;
            s.axis2 = clamp_length( bounded ) + unbounded;
            s.pressed = s.pressed || ( s.down && !s.was_down );
        }
    }

    const input_actions::state* input_actions::find( std::string_view action ) const noexcept
    {
        for( const state& s : m_states )
        {
            if( s.action == action )
            {
                return &s;
            }
        }
        return nullptr;
    }

    bool input_actions::down( std::string_view action ) const noexcept
    {
        const state* s = find( action );
        return s != nullptr && s->down;
    }

    bool input_actions::pressed( std::string_view action ) const noexcept
    {
        const state* s = find( action );
        return s != nullptr && s->pressed;
    }

    bool input_actions::released( std::string_view action ) const noexcept
    {
        const state* s = find( action );
        return s != nullptr && s->was_down && !s->down;
    }

    float input_actions::axis( std::string_view action ) const noexcept
    {
        const state* s = find( action );
        return s != nullptr ? s->axis : 0.0f;
    }

    glm::vec2 input_actions::axis2( std::string_view action ) const noexcept
    {
        const state* s = find( action );
        return s != nullptr ? s->axis2 : glm::vec2( 0.0f );
    }
}
