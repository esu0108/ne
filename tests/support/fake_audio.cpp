#include "support/fake_audio.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace ne::audio
{
    namespace
    {
        constexpr u32 index_bits = 24;
        constexpr u32 index_mask = ( 1u << index_bits ) - 1;
    }

    class fake_audio_device final : public audio_device
    {
    public:
        voice_id play( const sound_asset& sound, const voice_params& params ) override;
        void stop( voice_id voice ) override;
        void set_volume( voice_id voice, float volume ) override;
        void set_pitch( voice_id voice, float pitch ) override;
        void set_pan( voice_id voice, float pan ) override;
        void set_paused( voice_id voice, bool paused ) override;
        std::optional<u64> position( voice_id voice ) const override;
        void set_bus_volume( audio_bus bus, float volume ) override;
        float bus_volume( audio_bus bus ) const override;
        bool playing( voice_id voice ) const override;
        void update() override;
        void release_stopped() override;
        u32 active_voices() const override;
        u32 stream_underruns() const override;
        u32 output_sample_rate() const override;
        u32 output_channels() const override;

        struct impl;
        std::unique_ptr<impl> m_impl = std::make_unique<impl>();
    };

    namespace
    {
        bool fail_create = false;   // test::fail_audio_device_create()
    }

    struct fake_audio_device::impl
    {
        enum class voice_state : u8
        {
            free,
            playing,
            ended,   // 止めた / 鳴り終わった
        };

        struct slot
        {
            sound_asset sound;
            voice_params params;
            u64 advanced = 0;
            bool paused = false;
            u8 generation = 0;
            voice_state state = voice_state::free;
        };

        slot* find( voice_id id )
        {
            const u32 index = id.value & index_mask;
            if( !id || index >= slots.size() )
            {
                return nullptr;
            }
            slot& s = slots[ index ];
            return s.generation == static_cast<u8>( id.value >> index_bits ) ? &s : nullptr;
        }

        std::vector<slot> slots;
        std::array<float, audio_bus_count> buses{ 1.0f, 1.0f, 1.0f, 1.0f };
        u32 updates = 0;
    };

    result<std::unique_ptr<audio_device>> audio_device::create( const device_desc& )
    {
        if( fail_create )
        {
            return make_error( "音の出力のデバイスがありません(テスト)" );
        }
        return std::unique_ptr<audio_device>( std::make_unique<fake_audio_device>() );
    }

    voice_id fake_audio_device::play( const sound_asset& sound, const voice_params& params )
    {
        if( sound.get() == nullptr )
        {
            return {};
        }
        impl& d = *m_impl;
        auto it = std::find_if( d.slots.begin(), d.slots.end(), []( const impl::slot& s ) { return s.state == impl::voice_state::free; } );
        if( it == d.slots.end() )
        {
            d.slots.emplace_back();
            it = d.slots.end() - 1;
        }
        it->sound = sound;
        it->params = params;
        it->params.bus = params.bus == audio_bus::master ? audio_bus::sfx : params.bus;
        it->advanced = 0;
        it->paused = false;
        it->state = impl::voice_state::playing;
        const u32 index = static_cast<u32>( it - d.slots.begin() );
        return { index | ( static_cast<u32>( it->generation ) << index_bits ) };
    }

    void fake_audio_device::stop( voice_id voice )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->state = impl::voice_state::ended;
        }
    }

    void fake_audio_device::set_volume( voice_id voice, float volume )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->params.volume = volume;
        }
    }

    void fake_audio_device::set_pitch( voice_id voice, float pitch )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->params.pitch = pitch;
        }
    }

    void fake_audio_device::set_pan( voice_id voice, float pan )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->params.pan = pan;
        }
    }

    void fake_audio_device::set_paused( voice_id voice, bool paused )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->paused = paused;
        }
    }

    std::optional<u64> fake_audio_device::position( voice_id voice ) const
    {
        const impl::slot* s = m_impl->find( voice );
        if( s == nullptr || s->state != impl::voice_state::playing )
        {
            return std::nullopt;
        }
        return advance_position( *s->sound.get(), s->params.start_frame, s->advanced, s->params.loop );
    }

    void fake_audio_device::set_bus_volume( audio_bus bus, float volume ) { m_impl->buses[ static_cast<u32>( bus ) ] = volume; }
    float fake_audio_device::bus_volume( audio_bus bus ) const { return m_impl->buses[ static_cast<u32>( bus ) ]; }
    u32 fake_audio_device::stream_underruns() const { return 0; }

    bool fake_audio_device::playing( voice_id voice ) const
    {
        const impl::slot* s = m_impl->find( voice );
        return s != nullptr && s->state == impl::voice_state::playing;
    }

    void fake_audio_device::update()
    {
        ++m_impl->updates;
        for( impl::slot& s : m_impl->slots )
        {
            if( s.state == impl::voice_state::ended )
            {
                s.state = impl::voice_state::free;
                s.sound = {};
                ++s.generation;
            }
        }
    }

    void fake_audio_device::release_stopped() { update(); }

    u32 fake_audio_device::active_voices() const
    {
        return static_cast<u32>( std::count_if( m_impl->slots.begin(), m_impl->slots.end(),
                                                []( const impl::slot& s ) { return s.state == impl::voice_state::playing; } ) );
    }

    u32 fake_audio_device::output_sample_rate() const { return 48000; }
    u32 fake_audio_device::output_channels() const { return 2; }

    // テストの関数が中身を見るためのエントリポイント(偽物でないデバイスなら止める)
    struct audio_device_access
    {
        using impl = fake_audio_device::impl;

        static const impl& of( const audio_device& device )
        {
            const auto* fake = dynamic_cast<const fake_audio_device*>( &device );
            NE_ASSERT( fake != nullptr );
            return *fake->m_impl;
        }
        static impl& of( audio_device& device ) { return const_cast<impl&>( of( std::as_const( device ) ) ); }

        static std::vector<test::fake_voice> voices( const audio_device& device )
        {
            const impl& d = of( device );
            std::vector<test::fake_voice> found;
            for( std::size_t i = 0; i < d.slots.size(); ++i )
            {
                const impl::slot& s = d.slots[ i ];
                if( s.state == impl::voice_state::free )
                {
                    continue;
                }
                found.push_back( { .id = { static_cast<u32>( i ) | ( static_cast<u32>( s.generation ) << index_bits ) },
                                   .sound = s.sound.get() != nullptr ? s.sound.get()->id : guid{},
                                   .volume = s.params.volume,
                                   .pitch = s.params.pitch,
                                   .loop = s.params.loop,
                                   .pan = s.params.pan,
                                   .start_frame = s.params.start_frame,
                                   .bus = s.params.bus,
                                   .paused = s.paused,
                                   .playing = s.state == impl::voice_state::playing } );
            }
            return found;
        }

        static void finish( audio_device& device, voice_id voice )
        {
            if( impl::slot* s = of( device ).find( voice ); s != nullptr && s->state == impl::voice_state::playing )
            {
                s->state = impl::voice_state::ended;
            }
        }

        static void advance( audio_device& device, voice_id voice, u64 frames )
        {
            if( impl::slot* s = of( device ).find( voice ); s != nullptr && s->state == impl::voice_state::playing && !s->paused )
            {
                s->advanced += frames;
            }
        }

        static u32 updates( const audio_device& device ) { return of( device ).updates; }
    };
}

namespace ne::test
{
    std::vector<fake_voice> fake_voices( const audio::audio_device& device ) { return audio::audio_device_access::voices( device ); }
    void finish_voice( audio::audio_device& device, audio::voice_id voice ) { audio::audio_device_access::finish( device, voice ); }
    void advance_voice( audio::audio_device& device, audio::voice_id voice, u64 frames ) { audio::audio_device_access::advance( device, voice, frames ); }
    u32 fake_update_count( const audio::audio_device& device ) { return audio::audio_device_access::updates( device ); }
    void fail_audio_device_create( bool fail ) { audio::fail_create = fail; }
}
