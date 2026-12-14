#include "audio_preview.h"

#include <algorithm>

namespace ne::editor
{
    audio_preview::~audio_preview()
    {
        if( m_settings_dirty && m_settings_changed )   // ドラッグの途中で閉じた
        {
            m_settings_changed( m_volume, m_muted );
        }
        m_device.stop( m_voice );
        m_device.release_stopped();   // デバイスはこれより長く生きるので、ボイスが持つ音の参照をここで手放す(m_sounds より先に)
        m_sound = {};
    }

    audio::sound_asset audio_preview::make( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start, u64 loop_end )
    {
        m_sounds.collect();
        return m_sounds.add( audio::make_pcm_sound( sample_rate, channels, samples, loop_start, loop_end ) );
    }

    bool audio_preview::play( const void* owner, const audio::sound_asset& sound, u64 start_frame, bool loop )
    {
        if( ( m_game_playing && m_game_playing() ) || !sound.ready() )
        {
            return false;
        }
        m_device.stop( m_voice );
        m_voice = m_device.play( sound, { .volume = effective_volume(), .loop = loop, .start_frame = start_frame, .bus = audio::audio_bus::music } );
        m_owner = owner;
        m_sound = sound;
        m_device.update();   // すぐに鳴らし始める
        return static_cast<bool>( m_voice );
    }

    void audio_preview::stop( const void* owner )
    {
        if( m_owner == owner )
        {
            m_device.stop( m_voice );
            m_voice = {};
            m_owner = nullptr;
        }
    }

    bool audio_preview::playing( const void* owner ) const { return m_owner == owner && m_device.playing( m_voice ); }

    std::optional<u64> audio_preview::position( const void* owner ) const
    {
        return m_owner == owner ? m_device.position( m_voice ) : std::nullopt;
    }

    void audio_preview::load_settings( float level, bool on )
    {
        m_volume = std::clamp( level, 0.0f, 1.0f );
        m_muted = on;
    }

    void audio_preview::set_volume( float level )
    {
        level = std::clamp( level, 0.0f, 1.0f );
        if( level == m_volume )
        {
            return;
        }
        m_volume = level;
        m_settings_dirty = true;
        m_device.set_volume( m_voice, effective_volume() );
    }

    void audio_preview::set_muted( bool on )
    {
        if( on == m_muted )
        {
            return;
        }
        m_muted = on;
        m_settings_dirty = true;
        m_device.set_volume( m_voice, effective_volume() );
    }

    void audio_preview::update()
    {
        if( m_settings_dirty && !m_settings_held )
        {
            m_settings_dirty = false;
            if( m_settings_changed )
            {
                m_settings_changed( m_volume, m_muted );
            }
        }
        m_settings_held = false;
        if( m_game_playing && m_game_playing() )
        {
            m_device.stop( m_voice );
        }
        m_device.update();
        if( !m_device.playing( m_voice ) )
        {
            m_voice = {};
            m_owner = nullptr;
            m_sound = {};
        }
        m_sounds.collect();
    }
}
