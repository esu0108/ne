// audio::audio_device の XAudio2 2.9(Windows 10 以降に標準で入っている)による実装。
//
// - ボイス(IXAudio2SourceVoice)は形式(サンプリングレート・チャンネル数)・バス・ストリーミングかどうかごとに使い回す。止めたボイスは
//   Stop と FlushSourceBuffers の後、XAudio2 がバッファを手放した(BuffersQueued が 0 になった)ことを update() で確認してから
//   空きに戻し、音の参照を手放す(XAudio2 のスレッドがデータを読み終えるまで解放しない)。
// - 変更は operation set に入れ、update() の CommitChanges でまとめて反映する。
// - バスは submix のボイス(music・sfx・voice)で、どれも mastering のボイスへ出す。master の音量は mastering のボイスの音量。
// - 左右(パン)は出力のマトリクスで決める。前の左右(出力のチャンネル 0 と 1)だけに出し、他のスピーカーには出さない。
//   ボイスを使い回すので、パンしない音でも毎回マトリクスを書く(モノラルは左右に 1、ステレオはそのまま)。
// - PCM の音は 1 つのバッファで鳴らす(ループの範囲は XAUDIO2_BUFFER の LoopBegin / LoopLength)。
// - ストリーミングの音はボイスごとに buffer_count 個のバッファを回す。OnBufferEnd でデバイスのスレッド(worker)を起こし、空いた
//   バッファへ sound_stream で次をデコードして渡す。ストリームの状態は mutex で守る(ゲームスレッドの play / stop / update と worker)。
//   ボイスの並び(slots)を変えるのはゲームスレッドだけで、変えるときも mutex を持つ。
// - 再生の位置: update() ごとに SamplesPlayed の増えた分を足していく(Start や音の終わりで 0 に戻っても数え直せるように)。

#include "ne/audio/audio_device.h"

#include "ne/audio/sound_stream.h"
#include "ne/audio/spatial.h"
#include "ne/core/log.h"
#include "rhi/com_ptr.h"

#include <objbase.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <format>
#include <mutex>
#include <thread>
#include <vector>

namespace ne::audio
{
    namespace
    {
        constexpr u32 index_bits = 24;
        constexpr u32 index_mask = ( 1u << index_bits ) - 1;
        constexpr float min_pitch = 0.25f;
        constexpr float max_pitch = 4.0f;   // ボイスを作るときの最大の周波数の比
        constexpr u32 buffer_count = 4;     // ストリーミングのボイスごとのバッファ(1 つ 0.2 秒。先に 0.8 秒まで用意する)
        constexpr u32 prefill_count = 2;    // play() でその場でデコードする数(残りは worker)
        constexpr u32 bus_submix_count = audio_bus_count - 1;   // master 以外

        std::string hresult_text( HRESULT hr ) { return std::format( "0x{:08X}", static_cast<u32>( hr ) ); }

        // 出力のマトリクス([出力のチャンネル][音のチャンネル]、XAudio2 の並び)
        void set_output_matrix( IXAudio2SourceVoice* voice, u32 source_channels, u32 output_channels, std::optional<float> pan,
                                u32 operation_set )
        {
            std::array<float, 2 * XAUDIO2_MAX_AUDIO_CHANNELS> matrix = {};
            const stereo_gains gains = pan ? pan_gains( *pan ) : stereo_gains{ 1.0f, 1.0f };
            if( output_channels == 1 )
            {
                const float mono = pan ? 1.0f : 1.0f / static_cast<float>( source_channels );
                for( u32 c = 0; c < source_channels; ++c )
                {
                    matrix[ c ] = mono;
                }
            }
            else if( source_channels == 1 )
            {
                matrix[ 0 ] = gains.left;    // 左 ← モノラル
                matrix[ 1 ] = gains.right;   // 右 ← モノラル
            }
            else
            {
                matrix[ 0 ] = gains.left;                   // 左 ← 左
                matrix[ source_channels + 1 ] = gains.right;   // 右 ← 右
            }
            voice->SetOutputMatrix( nullptr, source_channels, output_channels, matrix.data(), operation_set );
        }

        audio_bus output_bus( audio_bus bus ) noexcept { return bus == audio_bus::master ? audio_bus::sfx : bus; }

        // SamplesPlayed の増えた分(0 に戻っていたら、戻ってからの分)
        u64 samples_since( u64 now, u64 last ) noexcept { return now >= last ? now - last : now; }

        class xaudio2_device final : public audio_device
        {
        public:
            xaudio2_device();
            ~xaudio2_device() override;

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
            std::unique_ptr<impl> m_impl;
        };
    }

    struct xaudio2_device::impl
    {
        enum class voice_state : u8
        {
            free,       // 使っていない(ボイスは作ってあり、止まっている)
            playing,    // 鳴っている(か、次の update() で鳴り始める)
            draining,   // 止めた。XAudio2 がバッファを手放すのを待っている
        };

        // ストリーミングのボイスのバッファとデコーダー(mutex で守る)
        struct stream_state
        {
            std::unique_ptr<sound_stream> decoder;
            std::array<std::vector<i16>, buffer_count> buffers;
            u64 submitted = 0;    // 渡したバッファの数(次に使うのは submitted % buffer_count)
            bool loop = false;
            bool ended = false;   // 最後のバッファ(END_OF_STREAM)を渡した
        };

        struct slot
        {
            IXAudio2SourceVoice* voice = nullptr;
            u32 sample_rate = 0;
            u32 channels = 0;
            audio_bus bus = audio_bus::sfx;
            bool streaming = false;
            u8 generation = 0;
            voice_state state = voice_state::free;
            bool paused = false;
            sound_asset sound;   // 鳴っている間、データを生かしておく
            bool loop = false;
            u64 start_frame = 0;
            u64 advanced = 0;       // 鳴らし始めてから進んだフレーム(update() で足す)
            u64 last_samples = 0;   // 直前に読んだ SamplesPlayed
            std::unique_ptr<stream_state> stream;
        };

        // ストリーミングのボイスのバッファが空いたら worker を起こす
        struct stream_callback final : IXAudio2VoiceCallback
        {
            impl* owner = nullptr;
            void STDMETHODCALLTYPE OnBufferEnd( void* ) override { owner->wake(); }
            void STDMETHODCALLTYPE OnVoiceProcessingPassStart( UINT32 ) override {}
            void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
            void STDMETHODCALLTYPE OnStreamEnd() override {}
            void STDMETHODCALLTYPE OnBufferStart( void* ) override {}
            void STDMETHODCALLTYPE OnLoopEnd( void* ) override {}
            void STDMETHODCALLTYPE OnVoiceError( void*, HRESULT ) override {}
        };

        ~impl()
        {
            {
                std::scoped_lock lock( mutex );
                quitting = true;
            }
            wake();
            if( worker.joinable() )
            {
                worker.join();
            }
            for( slot& s : slots )
            {
                if( s.voice != nullptr )
                {
                    s.voice->DestroyVoice();   // XAudio2 のスレッドが使い終わるまで待つ
                }
            }
            slots.clear();
            for( IXAudio2SubmixVoice* bus : buses )
            {
                if( bus != nullptr )
                {
                    bus->DestroyVoice();
                }
            }
            if( master != nullptr )
            {
                master->DestroyVoice();
            }
            xaudio.reset();
            if( com_initialized )
            {
                CoUninitialize();
            }
        }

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
        const slot* find( voice_id id ) const { return const_cast<impl*>( this )->find( id ); }

        voice_id id_of( u32 index ) const { return { index | ( static_cast<u32>( slots[ index ].generation ) << index_bits ) }; }

        IXAudio2SubmixVoice* bus_voice( audio_bus bus ) const { return buses[ static_cast<u32>( output_bus( bus ) ) - 1 ]; }

        void wake()
        {
            {
                std::scoped_lock lock( wake_mutex );
                woken = true;
            }
            wake_signal.notify_one();
        }

        // 同じ形式・バス・種類の空いたボイス(無ければ作る。mutex を持って呼ぶ)
        std::optional<u32> acquire( const sound& data, audio_bus bus )
        {
            const bool streaming = data.streamed();
            for( u32 i = 0; i < slots.size(); ++i )
            {
                const slot& s = slots[ i ];
                if( s.state == voice_state::free && s.voice != nullptr && s.sample_rate == data.sample_rate && s.channels == data.channels &&
                    s.bus == bus && s.streaming == streaming )
                {
                    return i;
                }
            }
            // ボイスを壊した空き(release_stopped())があれば、そこに作る
            const auto empty = std::ranges::find_if( slots, []( const slot& s ) { return s.voice == nullptr; } );
            if( empty == slots.end() && slots.size() > index_mask )
            {
                return std::nullopt;
            }
            WAVEFORMATEX format = {};
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = static_cast<WORD>( data.channels );
            format.nSamplesPerSec = data.sample_rate;
            format.wBitsPerSample = 16;
            format.nBlockAlign = static_cast<WORD>( data.channels * 2 );
            format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
            XAUDIO2_SEND_DESCRIPTOR send = { 0, bus_voice( bus ) };
            const XAUDIO2_VOICE_SENDS sends = { 1, &send };
            IXAudio2SourceVoice* voice = nullptr;
            if( const HRESULT hr = xaudio->CreateSourceVoice( &voice, &format, 0, max_pitch, streaming ? &callback : nullptr, &sends ); FAILED( hr ) )
            {
                log_warning( "オーディオ: ボイスを作れません({})", hresult_text( hr ) );
                return std::nullopt;
            }
            const u32 index = empty != slots.end() ? static_cast<u32>( empty - slots.begin() ) : static_cast<u32>( slots.size() );
            slot& added = empty != slots.end() ? *empty : slots.emplace_back();
            added.voice = voice;
            added.sample_rate = data.sample_rate;
            added.channels = data.channels;
            added.bus = bus;
            added.streaming = streaming;
            return index;
        }

        // 空いたバッファへ次をデコードして、limit 個まで渡す(mutex を持って呼ぶ)。渡せなかったら false
        bool refill( slot& s, u32 limit )
        {
            stream_state& st = *s.stream;
            XAUDIO2_VOICE_STATE state = {};
            s.voice->GetState( &state, XAUDIO2_VOICE_NOSAMPLESPLAYED );
            if( state.BuffersQueued == 0 && st.submitted != 0 && !st.ended && !s.paused )
            {
                ++underruns;   // 鳴らす物が無くなっていた(デコードが間に合わなかった)
            }
            u32 queued = state.BuffersQueued;
            u32 added = 0;
            while( !st.ended && queued < buffer_count && added < limit )
            {
                std::vector<i16>& buffer = st.buffers[ st.submitted % buffer_count ];
                u32 frames = st.decoder->read( buffer, st.loop );
                XAUDIO2_BUFFER submit = {};
                if( frames < buffer.size() / s.channels )
                {
                    submit.Flags = XAUDIO2_END_OF_STREAM;
                    st.ended = true;
                    if( frames == 0 )   // ちょうど終わっていた: 無音の 1 フレームで終わりを知らせる
                    {
                        std::fill_n( buffer.begin(), s.channels, i16( 0 ) );
                        frames = 1;
                    }
                }
                submit.AudioBytes = frames * s.channels * static_cast<u32>( sizeof( i16 ) );
                submit.pAudioData = reinterpret_cast<const BYTE*>( buffer.data() );
                if( const HRESULT hr = s.voice->SubmitSourceBuffer( &submit ); FAILED( hr ) )
                {
                    log_warning( "オーディオ: ストリーミングの音を渡せません({})", hresult_text( hr ) );
                    st.ended = true;
                    return false;
                }
                ++st.submitted;
                ++queued;
                ++added;
            }
            return true;
        }

        // ストリーミングのボイスのデコーダーとバッファ(開けなければ空)
        static std::unique_ptr<stream_state> open_stream( const sound_asset& sound, u64 start, bool loop )
        {
            auto decoder = sound_stream::open( sound, start );
            if( !decoder )
            {
                log_warning( "オーディオ: {}", decoder.error().message );
                return nullptr;
            }
            const audio::sound& data = *sound.get();
            auto stream = std::make_unique<stream_state>();
            stream->decoder = std::move( decoder ).value();
            stream->loop = loop;
            for( std::vector<i16>& buffer : stream->buffers )
            {
                buffer.resize( static_cast<std::size_t>( std::max( data.sample_rate / 5, 1u ) ) * data.channels );   // 0.2 秒
            }
            return stream;
        }

        // ストリーミングのボイス: 最初のバッファを渡す(mutex を持って呼ぶ)
        bool start_stream( slot& s, std::unique_ptr<stream_state> stream )
        {
            s.stream = std::move( stream );
            if( refill( s, prefill_count ) )
            {
                return true;
            }
            s.voice->FlushSourceBuffers();
            s.stream.reset();
            return false;
        }

        // PCM のボイス: 音全体を 1 つのバッファで渡す(途中からとループの範囲は XAUDIO2_BUFFER で)
        static bool submit_pcm( slot& s, const audio::sound& data, u64 start, bool loop )
        {
            XAUDIO2_BUFFER buffer = {};
            buffer.Flags = XAUDIO2_END_OF_STREAM;
            buffer.AudioBytes = static_cast<UINT32>( data.samples.size_bytes() );
            buffer.pAudioData = reinterpret_cast<const BYTE*>( data.samples.data() );
            if( start != 0 )
            {
                // 途中から: 再生の範囲を指定する(PlayLength が 0 だと PlayBegin も 0 でなければならない)
                buffer.PlayBegin = static_cast<UINT32>( start );
                buffer.PlayLength = static_cast<UINT32>( data.frame_count - start );
            }
            if( loop )
            {
                buffer.LoopBegin = static_cast<UINT32>( data.loop_start );
                buffer.LoopLength = static_cast<UINT32>( data.loop_end - data.loop_start );
                buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
            }
            if( const HRESULT hr = s.voice->SubmitSourceBuffer( &buffer ); FAILED( hr ) )
            {
                log_warning( "オーディオ: 音を渡せません({})", hresult_text( hr ) );
                return false;
            }
            return true;
        }

        // バッファを渡したボイスの位置・音量・高さ・左右を決めて鳴らし始める(次の update() の CommitChanges で)
        void start_voice( slot& s, const sound_asset& sound, u64 start, const voice_params& params )
        {
            XAUDIO2_VOICE_STATE state = {};
            s.voice->GetState( &state );
            s.last_samples = state.SamplesPlayed;
            s.advanced = 0;
            s.start_frame = start;
            s.loop = params.loop;
            s.paused = false;
            s.voice->SetVolume( params.volume, operation_set );
            s.voice->SetFrequencyRatio( std::clamp( params.pitch, min_pitch, max_pitch ), operation_set );
            set_output_matrix( s.voice, s.channels, output_channels, params.pan, operation_set );
            s.voice->Start( 0, operation_set );
            s.state = voice_state::playing;
            s.sound = sound;
            ++active;
        }

        void run_worker()
        {
            for( ;; )
            {
                {
                    std::unique_lock lock( wake_mutex );
                    wake_signal.wait_for( lock, std::chrono::milliseconds( 50 ), [ this ] { return woken; } );
                    woken = false;
                }
                std::scoped_lock lock( mutex );
                if( quitting )
                {
                    return;
                }
                for( slot& s : slots )
                {
                    if( s.state == voice_state::playing && s.stream )
                    {
                        (void)refill( s, buffer_count );
                    }
                }
            }
        }

        rhi::com_ptr<IXAudio2> xaudio;
        IXAudio2MasteringVoice* master = nullptr;
        std::array<IXAudio2SubmixVoice*, bus_submix_count> buses = {};
        std::array<float, audio_bus_count> bus_volumes = { 1.0f, 1.0f, 1.0f, 1.0f };
        bool com_initialized = false;
        u32 output_rate = 0;
        u32 output_channels = 0;
        u32 operation_set = 1;
        u32 active = 0;
        std::vector<slot> slots;

        stream_callback callback;
        std::mutex mutex;
        std::mutex wake_mutex;
        std::condition_variable wake_signal;
        bool woken = false;
        bool quitting = false;
        std::atomic<u32> underruns = 0;
        std::thread worker;
    };

    xaudio2_device::xaudio2_device() : m_impl( std::make_unique<impl>() ) {}
    xaudio2_device::~xaudio2_device() = default;

    result<std::unique_ptr<audio_device>> audio_device::create( const device_desc& desc )
    {
        auto device = std::make_unique<xaudio2_device>();
        xaudio2_device::impl& d = *device->m_impl;

        const HRESULT com = CoInitializeEx( nullptr, COINIT_MULTITHREADED );
        d.com_initialized = SUCCEEDED( com );   // RPC_E_CHANGED_MODE(既に STA)でも XAudio2 は使える

        if( const HRESULT hr = XAudio2Create( d.xaudio.put() ); FAILED( hr ) )
        {
            return make_error( "XAudio2 を初期化できません(" + hresult_text( hr ) + ")" );
        }
        if( desc.debug )
        {
            XAUDIO2_DEBUG_CONFIGURATION debug = {};
            debug.TraceMask = XAUDIO2_LOG_ERRORS | XAUDIO2_LOG_WARNINGS;
            debug.BreakMask = XAUDIO2_LOG_ERRORS;
            d.xaudio->SetDebugConfiguration( &debug, nullptr );
        }
        if( const HRESULT hr = d.xaudio->CreateMasteringVoice( &d.master ); FAILED( hr ) )
        {
            return make_error( "音の出力のデバイスを開けません(" + hresult_text( hr ) + ")" );
        }

        XAUDIO2_VOICE_DETAILS details = {};
        d.master->GetVoiceDetails( &details );
        d.output_rate = details.InputSampleRate;
        d.output_channels = details.InputChannels;
        for( IXAudio2SubmixVoice*& bus : d.buses )
        {
            if( const HRESULT hr = d.xaudio->CreateSubmixVoice( &bus, d.output_channels, d.output_rate ); FAILED( hr ) )
            {
                return make_error( "音のバスを作れません(" + hresult_text( hr ) + ")" );
            }
        }
        d.callback.owner = &d;
        d.worker = std::thread( [ &d ] { d.run_worker(); } );
        log_info( "オーディオ: XAudio2、出力 {} Hz / {} ch", d.output_rate, d.output_channels );
        return std::unique_ptr<audio_device>( std::move( device ) );
    }

    voice_id xaudio2_device::play( const sound_asset& sound, const voice_params& params )
    {
        impl& d = *m_impl;
        const audio::sound* data = sound.get();
        if( data == nullptr || data->frame_count == 0 || ( data->samples.empty() && !data->streamed() ) )
        {
            return {};
        }
        u64 start = params.start_frame % data->frame_count;
        if( params.loop && start >= data->loop_end )
        {
            start = advance_position( *data, start, 0, true );   // ループの後ろから: ループの中の同じ位置へ
        }
        std::unique_ptr<impl::stream_state> stream;
        if( data->streamed() )
        {
            stream = impl::open_stream( sound, start, params.loop );   // デコーダーを開くのは mutex の外で
            if( !stream )
            {
                return {};
            }
        }

        std::scoped_lock lock( d.mutex );
        const std::optional<u32> index = d.acquire( *data, output_bus( params.bus ) );
        if( !index )
        {
            return {};
        }
        impl::slot& s = d.slots[ *index ];
        const bool queued = stream ? d.start_stream( s, std::move( stream ) ) : d.submit_pcm( s, *data, start, params.loop );
        if( !queued )
        {
            return {};
        }
        d.start_voice( s, sound, start, params );
        return d.id_of( *index );
    }

    void xaudio2_device::stop( voice_id voice )
    {
        impl& d = *m_impl;
        std::scoped_lock lock( d.mutex );
        impl::slot* s = d.find( voice );
        if( s == nullptr || s->state != impl::voice_state::playing )
        {
            return;
        }
        s->voice->Stop( 0 );   // すぐに止める(operation set に入れると、同じフレームの Start と順が前後する)
        s->voice->FlushSourceBuffers();
        s->state = impl::voice_state::draining;
        --d.active;
    }

    void xaudio2_device::set_volume( voice_id voice, float volume )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->voice->SetVolume( volume, m_impl->operation_set );
        }
    }

    void xaudio2_device::set_pitch( voice_id voice, float pitch )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            s->voice->SetFrequencyRatio( std::clamp( pitch, min_pitch, max_pitch ), m_impl->operation_set );
        }
    }

    void xaudio2_device::set_pan( voice_id voice, float pan )
    {
        if( impl::slot* s = m_impl->find( voice ); s != nullptr && s->state == impl::voice_state::playing )
        {
            set_output_matrix( s->voice, s->channels, m_impl->output_channels, pan, m_impl->operation_set );
        }
    }

    void xaudio2_device::set_paused( voice_id voice, bool paused )
    {
        impl& d = *m_impl;
        std::scoped_lock lock( d.mutex );
        impl::slot* s = d.find( voice );
        if( s == nullptr || s->state != impl::voice_state::playing || s->paused == paused )
        {
            return;
        }
        s->paused = paused;
        if( paused )
        {
            s->voice->Stop( 0, d.operation_set );   // バッファと位置は残る
        }
        else
        {
            s->voice->Start( 0, d.operation_set );
        }
    }

    std::optional<u64> xaudio2_device::position( voice_id voice ) const
    {
        const impl::slot* s = m_impl->find( voice );
        if( s == nullptr || s->state != impl::voice_state::playing )
        {
            return std::nullopt;
        }
        XAUDIO2_VOICE_STATE state = {};
        s->voice->GetState( &state );
        return advance_position( *s->sound.get(), s->start_frame, s->advanced + samples_since( state.SamplesPlayed, s->last_samples ), s->loop );
    }

    void xaudio2_device::set_bus_volume( audio_bus bus, float volume )
    {
        impl& d = *m_impl;
        d.bus_volumes[ static_cast<u32>( bus ) ] = volume;
        if( bus == audio_bus::master )
        {
            d.master->SetVolume( volume );
        }
        else
        {
            d.bus_voice( bus )->SetVolume( volume );
        }
    }

    float xaudio2_device::bus_volume( audio_bus bus ) const { return m_impl->bus_volumes[ static_cast<u32>( bus ) ]; }

    bool xaudio2_device::playing( voice_id voice ) const
    {
        const impl::slot* s = m_impl->find( voice );
        return s != nullptr && s->state == impl::voice_state::playing;
    }

    void xaudio2_device::update()
    {
        impl& d = *m_impl;
        d.xaudio->CommitChanges( d.operation_set );
        d.operation_set = d.operation_set == 0xFFFFFFFEu ? 1 : d.operation_set + 1;   // 0 と XAUDIO2_COMMIT_ALL は使わない

        std::scoped_lock lock( d.mutex );
        for( impl::slot& s : d.slots )
        {
            if( s.state == impl::voice_state::free )
            {
                continue;
            }
            XAUDIO2_VOICE_STATE state = {};
            s.voice->GetState( &state );
            s.advanced += samples_since( state.SamplesPlayed, s.last_samples );
            s.last_samples = state.SamplesPlayed;
            const bool decoding = s.state == impl::voice_state::playing && s.stream && !s.stream->ended;   // まだ続きを渡す
            if( state.BuffersQueued != 0 || decoding )
            {
                continue;
            }
            // 最後まで鳴った(playing)か、止めた後にバッファを手放した(draining)
            if( s.state == impl::voice_state::playing )
            {
                s.voice->Stop( 0 );
                --d.active;
            }
            s.state = impl::voice_state::free;
            s.sound = {};
            s.stream.reset();
            ++s.generation;   // 古い番号の操作を無視する
        }
    }

    void xaudio2_device::release_stopped()
    {
        update();   // 手放し終えたボイスは、ボイスを残したまま空きに戻す
        impl& d = *m_impl;
        std::scoped_lock lock( d.mutex );
        for( impl::slot& s : d.slots )
        {
            if( s.state != impl::voice_state::draining )
            {
                continue;
            }
            // まだバッファを手放していないボイスは壊す(XAudio2 のスレッドが使い終わるまで待つ)。空きは次の acquire() で作り直す
            s.voice->DestroyVoice();
            s.voice = nullptr;
            s.state = impl::voice_state::free;
            s.sound = {};
            s.stream.reset();
            ++s.generation;
        }
    }

    u32 xaudio2_device::active_voices() const { return m_impl->active; }
    u32 xaudio2_device::stream_underruns() const { return m_impl->underruns.load(); }
    u32 xaudio2_device::output_sample_rate() const { return m_impl->output_rate; }
    u32 xaudio2_device::output_channels() const { return m_impl->output_channels; }
}
