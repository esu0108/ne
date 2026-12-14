#include "ne/audio/music_player.h"

#include <algorithm>
#include <cmath>

namespace ne::audio
{
    namespace
    {
        const sound_asset no_sound;
    }

    music_player::music_player( audio_device& device ) : m_device( device ) {}

    music_player::~music_player()
    {
        if( m_current )
        {
            m_device.stop( m_current->voice );
        }
        for( const track& t : m_fading )
        {
            m_device.stop( t.voice );
        }
    }

    void music_player::play( const sound_asset& music, const music_play& request )
    {
        if( m_current && m_current->sound == music && !request.restart )
        {
            set_volume( request.volume );
            return;
        }
        // 消えかけている同じ曲があれば、始めからにせずその場から戻す
        std::optional<track> back;
        if( const auto fading = std::ranges::find( m_fading, music, &track::sound ); fading != m_fading.end() && !request.restart )
        {
            back = std::move( *fading );
            m_fading.erase( fading );
        }
        if( m_current )
        {
            fade_out( *m_current, request.crossfade );
            m_current.reset();
        }
        if( back )
        {
            back->volume_target = std::max( request.volume, 0.0f );
            back->volume_rate = 0.0f;
            back->volume = back->volume_target;
            back->fade_rate = request.fade_in > 0.0f ? 1.0f / request.fade_in : 0.0f;
            if( request.fade_in <= 0.0f )
            {
                back->fade = 1.0f;
            }
            m_current = std::move( back );
            m_device.set_volume( m_current->voice, m_current->volume * m_current->fade );
            return;
        }
        m_current = track{ .sound = music,
                           .volume = std::max( request.volume, 0.0f ),
                           .volume_target = std::max( request.volume, 0.0f ),
                           .fade = request.fade_in > 0.0f ? 0.0f : 1.0f,
                           .fade_rate = request.fade_in > 0.0f ? 1.0f / request.fade_in : 0.0f,
                           .loop = request.loop,
                           .start_frame = request.start_frame };
        update( 0.0f );   // 読み込んであればすぐ鳴らす
    }

    void music_player::stop( float fade_out_time )
    {
        if( m_current )
        {
            fade_out( *m_current, fade_out_time );
            m_current.reset();
        }
    }

    void music_player::set_paused( bool on )
    {
        m_paused = on;
        if( m_current )
        {
            m_device.set_paused( m_current->voice, on );
        }
        for( const track& t : m_fading )
        {
            m_device.set_paused( t.voice, on );
        }
    }

    void music_player::set_volume( float volume, float time )
    {
        if( !m_current )
        {
            return;
        }
        track& t = *m_current;
        t.volume_target = std::max( volume, 0.0f );
        t.volume_rate = time > 0.0f ? std::abs( t.volume_target - t.volume ) / time : 0.0f;
        if( time <= 0.0f )
        {
            t.volume = t.volume_target;
        }
    }

    void music_player::update( float delta_time )
    {
        const float dt = m_paused ? 0.0f : std::max( delta_time, 0.0f );
        if( m_current && !advance( *m_current, dt ) )
        {
            m_current.reset();
        }
        std::erase_if( m_fading, [ & ]( track& t ) { return !advance( t, dt ); } );
    }

    const sound_asset& music_player::current() const noexcept { return m_current ? m_current->sound : no_sound; }

    std::optional<u64> music_player::position() const
    {
        return m_current && m_current->started ? m_device.position( m_current->voice ) : std::nullopt;
    }

    std::optional<double> music_player::position_seconds() const
    {
        const std::optional<u64> frame = position();
        const sound* data = m_current ? m_current->sound.get() : nullptr;
        if( !frame || data == nullptr )
        {
            return std::nullopt;
        }
        return static_cast<double>( *frame ) / data->sample_rate;
    }

    void music_player::fade_out( track& t, float time )
    {
        if( !t.started || time <= 0.0f )
        {
            m_device.stop( t.voice );   // 鳴っていない(読み込み中)ならそのまま捨てる
            return;
        }
        t.fade_rate = -1.0f / time;
        m_fading.push_back( std::move( t ) );
    }

    bool music_player::advance( track& t, float delta_time )
    {
        if( !t.started )
        {
            if( t.sound.failed() )   // 空か読めなかった
            {
                return false;
            }
            if( !t.sound.ready() || m_paused )
            {
                return true;   // 読み込み中: 読み終わってから鳴らす
            }
            t.voice = m_device.play( t.sound, { .volume = t.volume * t.fade, .loop = t.loop, .start_frame = t.start_frame, .bus = audio_bus::music } );
            t.started = true;
            return static_cast<bool>( t.voice );
        }
        if( !m_device.playing( t.voice ) )
        {
            return false;   // 最後まで鳴った(か止めた)
        }
        const float step = t.volume_rate * delta_time;
        t.volume = t.volume < t.volume_target ? std::min( t.volume + step, t.volume_target ) : std::max( t.volume - step, t.volume_target );
        t.fade = std::clamp( t.fade + t.fade_rate * delta_time, 0.0f, 1.0f );
        if( t.fade_rate < 0.0f && t.fade <= 0.0f )
        {
            m_device.stop( t.voice );
            return false;
        }
        if( t.fade_rate > 0.0f && t.fade >= 1.0f )
        {
            t.fade_rate = 0.0f;
        }
        m_device.set_volume( t.voice, t.volume * t.fade );
        return true;
    }
}
