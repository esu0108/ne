#pragma once

// 音を鳴らすデバイス(ボイス = 再生中の音の1つ)のインターフェース。実装は 3 つ:
// - create(): 音の出力のデバイス。Windows では XAudio2(engine/src/audio/xaudio2_device.cpp)、テストでは偽物
//   (tests/support/fake_audio.cpp)。rhi と同じく、create() の定義はリンクで選ぶ
// - create_null(): 何も鳴らさないデバイス(engine/src/audio/null_audio_device.cpp)。操作は受け付け、ボイスは作らない(統計は 0)
// - create_or_null(): create() し、作れなければ(出力のデバイスの無い PC)警告をログに出して create_null()。
//   app::audio_module とエディタ(試聴とプレイするシーンで 1 つを分け合う)が使う
//
// 操作はすべてゲームスレッドから。変更(開始、止める、音量、ピッチ)は update() でまとめて反映する
// (XAudio2 の operation set。同じフレームに始めたボイスは同時に鳴り始める)。音を混ぜる処理は XAudio2 のスレッドで動く。
//
// ボイスの数の上限や優先度は持たない(audio::audio_world が決める)。
//
// - ストリーミングの音(sound::streamed())は、ボイスごとに数個のバッファを回し、デバイスのスレッドで鳴らしながら次をデコードする
//   (audio/sound_stream.h)。間に合わなかった回数は stream_underruns()
// - ボイスはバス(audio_bus)に出す。バスごとに音量を変えられる(設定画面の「BGM」「効果音」など)。master はすべての出力先
// - ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る(sound.h)

#include "ne/audio/sound.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <memory>
#include <optional>

namespace ne::audio
{
    // ボイスの番号(番号 24 bit + 世代 8 bit。止まったボイスの番号は使い回すので、古い番号の操作は無視される)
    struct voice_id
    {
        u32 value = 0xFFFFFFFFu;

        explicit operator bool() const noexcept { return value != 0xFFFFFFFFu; }
        friend bool operator==( voice_id, voice_id ) = default;
    };

    // 音の出力先のまとまり。音量はバスの音量 × master の音量が掛かる
    enum class audio_bus : u8
    {
        master,   // 全体(ボイスの出力先にはしない。set_bus_volume() で全体の音量)
        music,    // BGM のバス
        sfx,      // 効果音・環境音のバス
        voice,    // 台詞のバス
    };
    inline constexpr u32 audio_bus_count = 4;

    struct voice_params
    {
        float volume = 1.0f;   // 音量(1 で元の大きさ)
        float pitch = 1.0f;    // 再生の速さ(1 で元の高さ。2 で 1 オクターブ上)。0.25〜4
        bool loop = false;
        std::optional<float> pan;   // -1(左)〜 1(右)の等パワーのパン。無ければ元のチャンネルのまま(モノラルは左右に同じ大きさ)
        u64 start_frame = 0;        // 鳴らし始める位置(フレーム。ループでは loop_end の後 loop_start に戻る)
        audio_bus bus = audio_bus::sfx;   // 出力先のバス(master を指定すると sfx に出す)
    };

    struct device_desc
    {
        bool debug = false;   // XAudio2 のデバッグの出力(エラーと警告をデバッガーに出す)
    };

    class audio_device : non_copyable
    {
    public:
        static result<std::unique_ptr<audio_device>> create( const device_desc& desc = {} );
        static std::unique_ptr<audio_device> create_null();
        static std::unique_ptr<audio_device> create_or_null( const device_desc& desc = {} );
        virtual ~audio_device() = default;

        // sound(ready のもの)を鳴らすボイスを作る。次の update() で鳴り始める。作れなければ無効な番号
        virtual voice_id play( const sound_asset& sound, const voice_params& params ) = 0;
        virtual void stop( voice_id voice ) = 0;
        virtual void set_volume( voice_id voice, float volume ) = 0;
        virtual void set_pitch( voice_id voice, float pitch ) = 0;
        virtual void set_pan( voice_id voice, float pan ) = 0;   // ボイスの左右の位置を変える(-1 左〜1 右。元のチャンネルのままのボイスも、パンした出力に変わる)
        virtual void set_paused( voice_id voice, bool paused ) = 0;   // 一時停止する・止めた所から続ける(ストリーミングの音も)

        // 再生の位置(音のフレーム。ループは loop_start に戻った後の位置)。鳴っていなければ無し
        virtual std::optional<u64> position( voice_id voice ) const = 0;

        // バスの音量(1 で元の大きさ)。すぐに反映する
        virtual void set_bus_volume( audio_bus bus, float volume ) = 0;
        virtual float bus_volume( audio_bus bus ) const = 0;

        // 鳴っている(か、次の update() で鳴り始める)。止めたボイスと、最後まで鳴ったボイスは false
        virtual bool playing( voice_id voice ) const = 0;

        // 変更をまとめて反映し、鳴り終わったボイスを片付ける(1 フレームに 1 回。デバイスを分け合うなら、使う側がそれぞれ呼んでよい)
        virtual void update() = 0;

        // 止めたボイスが持つ音の参照を、その場で手放す(update() を待たない)。デバイスを分け合っていて、デバイスより先に音の置き場を壊すときに、
        // 自分のボイスを止めた後で呼ぶ(app::audio_module・エディタの試聴)。鳴っているボイスはそのまま
        virtual void release_stopped() = 0;

        virtual u32 active_voices() const = 0;          // 鳴っているボイスの数
        virtual u32 stream_underruns() const = 0;       // ストリーミングの音のデコードが間に合わず、途切れた回数(作ってから)
        virtual u32 output_sample_rate() const = 0;     // 出力のデバイスのサンプリングレート(Hz)
        virtual u32 output_channels() const = 0;

    protected:
        audio_device() = default;
    };
}
