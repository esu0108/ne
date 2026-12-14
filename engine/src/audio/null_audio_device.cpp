// 何も鳴らさない音のデバイス(audio_device::create_null())と、作れなければそれに切り替える audio_device::create_or_null()。
// 音の出力のデバイスが無い PC でも、app::audio_module とエディタの試聴を同じ道筋で動かすために使う。
//
// - 操作はすべて受け付けて何もしない。play() はボイスを作らない(無効な番号)ので、playing() はいつも false、position() は無し
// - バスの音量だけは覚えておく(設定画面が読み返せるように)。統計(ボイスの数・途切れた回数・出力の形式)は 0

#include "ne/audio/audio_device.h"

#include "ne/core/log.h"

#include <array>
#include <utility>

namespace ne::audio
{
    namespace
    {
        class null_audio_device final : public audio_device
        {
        public:
            voice_id play( const sound_asset&, const voice_params& ) override { return {}; }
            void stop( voice_id ) override {}
            void set_volume( voice_id, float ) override {}
            void set_pitch( voice_id, float ) override {}
            void set_pan( voice_id, float ) override {}
            void set_paused( voice_id, bool ) override {}
            std::optional<u64> position( voice_id ) const override { return std::nullopt; }
            void set_bus_volume( audio_bus bus, float volume ) override { m_buses[ static_cast<u32>( bus ) ] = volume; }
            float bus_volume( audio_bus bus ) const override { return m_buses[ static_cast<u32>( bus ) ]; }
            bool playing( voice_id ) const override { return false; }
            void update() override {}
            void release_stopped() override {}
            u32 active_voices() const override { return 0; }
            u32 stream_underruns() const override { return 0; }
            u32 output_sample_rate() const override { return 0; }
            u32 output_channels() const override { return 0; }

        private:
            std::array<float, audio_bus_count> m_buses{ 1.0f, 1.0f, 1.0f, 1.0f };
        };
    }

    std::unique_ptr<audio_device> audio_device::create_null() { return std::make_unique<null_audio_device>(); }

    std::unique_ptr<audio_device> audio_device::create_or_null( const device_desc& desc )
    {
        auto made = create( desc );
        if( !made )
        {
            log_warning( "オーディオ: 音の出力のデバイスを使えないので、音を出さずに動かします({})", made.error().message );
            return create_null();
        }
        return std::move( made ).value();
    }
}
