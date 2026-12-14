#include "ne/app/game_input.h"

#include "ne/app/application.h"
#include "ne/app/runtime.h"
#include "ne/app/runtime_settings.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <format>
#include <utility>

namespace ne::app
{
    result<std::unique_ptr<game_input>> game_input::create( game_input_desc desc )
    {
        const asset::asset_entry* entry = desc.assets.find_by_source( desc.source );
        if( entry == nullptr )
        {
            return make_error( std::format( "入力の割り当てがアセットにありません: {}", desc.source ) );
        }
        std::unique_ptr<game_input> made( new game_input( std::move( desc ), *entry ) );
        if( !made->read() )
        {
            return make_error( std::format( "入力の割り当てを読めません: {}", made->m_source ) );
        }
        return made;
    }

    result<std::unique_ptr<game_input>> game_input::create( runtime& rt, std::string_view source )
    {
        return create( game_input_desc{ .assets = rt.assets(), .source = std::string( source ), .reloader = rt.reloader() } );
    }

    result<std::string> runtime_input_source( const asset::asset_database& database )
    {
        auto settings = read_runtime_settings( database );
        if( !settings )
        {
            return settings.error();
        }
        if( !settings->input.valid() )
        {
            return make_error( "ランタイム設定に入力の割り当てがありません" );
        }
        const asset::asset_entry* chosen = database.find( settings->input );
        if( chosen == nullptr || chosen->type != input_asset_type )
        {
            return make_error( std::format( "ランタイム設定の入力の割り当てがありません: {}", settings->input.to_string() ) );
        }
        return chosen->source;
    }

    result<std::unique_ptr<game_input>> game_input::create( runtime& rt )
    {
        auto source = runtime_input_source( rt.assets() );
        if( !source )
        {
            return source.error();
        }
        return create( game_input_desc{ .assets = rt.assets(), .source = std::move( source ).value(), .reloader = rt.reloader() } );
    }

    game_input::game_input( game_input_desc desc, const asset::asset_entry& entry )
        : m_reloader( desc.reloader ), m_source( std::move( desc.source ) ), m_entry( entry )
    {
        if( m_reloader != nullptr )
        {
            m_watch = asset_watch( *m_reloader, m_entry, [ this ] { m_dirty = true; } );
        }
    }

    bool game_input::read()
    {
        const std::filesystem::path path = asset_file( m_reloader, m_entry );
        const result<std::string> text = read_text_file( path );
        if( !text )
        {
            log_warning( "入力の割り当て {} を読めません", path_to_generic_utf8( path ) );
            return false;
        }
        platform::input_map_parse_result parsed = platform::parse_input_map( *text, m_source );
        m_messages = std::move( parsed.messages );
        m_actions.set_bindings( std::move( parsed.bindings ) );
        return true;
    }

    void game_input::update( frame_context& frame )
    {
        if( m_dirty )
        {
            m_dirty = false;
            (void)read();
        }
        const platform::input_state input = frame.focus.game_input();
        const platform::gamepad_states pads = frame.focus.game_gamepads();
        m_actions.update( input, pads );
    }
}
