#include "ne/audio/components.h"

#include "ne/scene/component_registry.h"

namespace ne::audio
{
    void register_components( scene::component_registry& components )
    {
        reflect::type_registry& types = components.types();
        types.enumeration<rolloff>( "rolloff", { { "inverse", rolloff::inverse }, { "linear", rolloff::linear }, { "none", rolloff::none } } );
        types.enumeration<audio_bus>( "audio_bus",
                                      { { "master", audio_bus::master }, { "music", audio_bus::music }, { "sfx", audio_bus::sfx }, { "voice", audio_bus::voice } } );
        types.structure<spatial_desc>( "spatial_desc" )
            .field<&spatial_desc::min_distance>( "min_distance" )
            .field<&spatial_desc::max_distance>( "max_distance" )
            .field<&spatial_desc::curve>( "curve" )
            .field<&spatial_desc::doppler>( "doppler" );
        components.component<audio_source>( "audio_source", { .marker = true } )
            .field<&audio_source::sound>( "sound" )
            .field<&audio_source::volume>( "volume" )
            .field<&audio_source::pitch>( "pitch" )
            .field<&audio_source::loop>( "loop" )
            .field<&audio_source::positional>( "positional" )
            .field<&audio_source::spatial>( "spatial" )
            .field<&audio_source::bus>( "bus" );
        components.component<audio_listener>( "audio_listener", { .marker = true } ).field<&audio_listener::volume>( "volume" );
        components.component<music_source>( "music_source", { .marker = true } )
            .field<&music_source::music>( "music" )
            .field<&music_source::volume>( "volume" )
            .field<&music_source::loop>( "loop" )
            .field<&music_source::fade_in>( "fade_in" )
            .field<&music_source::crossfade>( "crossfade" );
    }
}
