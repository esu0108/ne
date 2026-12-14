#include "editor_commands.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        key_modifiers held( const platform::input_state& input ) noexcept
        {
            return { .control = input.down( platform::key::control ), .shift = input.down( platform::key::shift ), .alt = input.down( platform::key::alt ) };
        }

        // その所でキーを見るか、見るならどの入力で
        const platform::input_state* source( const key_state& keys, key_scope scope, key_stage stage ) noexcept
        {
            if( ( scope == key_scope::editing ) != ( stage == key_stage::history ) )
            {
                return nullptr;
            }
            switch( scope )
            {
            case key_scope::viewport: return &keys.viewport;
            case key_scope::scene: return keys.scene_active && !keys.hierarchy_active ? &keys.viewport : nullptr;
            case key_scope::scene_or_hierarchy: return keys.scene_active || keys.hierarchy_active ? &keys.viewport : nullptr;
            case key_scope::window: return keys.blocked ? nullptr : &keys.window;
            case key_scope::editing: break;
            }
            return keys.blocked || keys.typing ? nullptr : &keys.window;   // editing
        }
    }

    void editor_commands::add( editor_command command, action action_fn, predicate is_enabled )
    {
        if( auto it = std::ranges::find( m_entries, command, &entry::command ); it != m_entries.end() )
        {
            *it = { command, std::move( action_fn ), std::move( is_enabled ) };
            return;
        }
        m_entries.push_back( { command, std::move( action_fn ), std::move( is_enabled ) } );
    }

    void editor_commands::bind( editor_action bound, key_chord chord, key_scope scope )
    {
        m_bindings.push_back( { std::move( bound ), chord, scope } );
    }

    const editor_commands::entry* editor_commands::find( editor_command command ) const noexcept
    {
        const auto it = std::ranges::find( m_entries, command, &entry::command );
        return it != m_entries.end() ? &*it : nullptr;
    }

    bool editor_commands::enabled( editor_command command ) const
    {
        const entry* e = find( command );
        return e != nullptr && e->run && ( !e->enabled || e->enabled() );
    }

    bool editor_commands::run( const editor_action& a )
    {
        if( !enabled( a.command ) )
        {
            return false;
        }
        find( a.command )->run( a );
        return true;
    }

    void editor_commands::run( std::span<const editor_action> actions )
    {
        for( const editor_action& a : actions )
        {
            (void)run( a );
        }
    }

    std::vector<editor_command> editor_commands::pressed( const key_state& keys, key_stage stage ) const
    {
        std::vector<editor_command> out;
        for( const binding& b : m_bindings )
        {
            const platform::input_state* input = source( keys, b.scope, stage );
            if( input != nullptr && input->pressed( b.chord.key ) && held( *input ) == b.chord.modifiers )
            {
                out.push_back( b.action.command );
            }
        }
        return out;
    }

    void editor_commands::handle_keys( const key_state& keys, key_stage stage )
    {
        for( const binding& b : m_bindings )
        {
            const platform::input_state* input = source( keys, b.scope, stage );
            if( input != nullptr && input->pressed( b.chord.key ) && held( *input ) == b.chord.modifiers )
            {
                (void)run( b.action );
            }
        }
    }
}
