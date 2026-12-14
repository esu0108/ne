#pragma once

// 音楽(BGM)を鳴らす。曲の切り替えのクロスフェード、フェードイン・アウト、一時停止、音量の変化を受け持つ。ゲームスレッドで使う。
//
//   audio::music_player music( device );
//   music.play( sounds.load( title ), { .fade_in = 1.0f } );
//   music.play( sounds.load( battle ), { .crossfade = 2.0f } );   // 今の曲を 2 秒で消しながら次を鳴らす
//   music.update( delta_time );                                    // 1 フレームに 1 回(audio_world が持つものは audio_world が呼ぶ)
//
// - ボイスは music のバスに出す。長い曲は cook のメタファイルで stream=true にする(鳴らしながらデコードする)
// - ループの範囲(loop_start / loop_end)があれば、イントロの後はその範囲を繰り返す
// - 読み込み中の曲は、読み終わってから鳴らし始める(フェードもそこから)
// - 鳴っている曲と同じ曲を play() しても最初には戻らない(音量だけ変える)。最初から鳴らすなら restart

#include "ne/audio/audio_device.h"
#include "ne/audio/sound.h"
#include "ne/core/types.h"

#include <optional>
#include <vector>

namespace ne::audio
{
    struct music_play
    {
        float volume = 1.0f;
        bool loop = true;
        float fade_in = 0.0f;     // フェードインの時間(秒。0 ならすぐ volume にする)
        float crossfade = 0.0f;   // 今の曲をフェードアウトする時間(秒。0 ならすぐ止める)
        u64 start_frame = 0;      // 鳴らし始める位置(フレーム)
        bool restart = false;     // 同じ曲が鳴っていても最初から(start_frame から)鳴らし直す
    };

    class music_player final : non_copyable
    {
    public:
        explicit music_player( audio_device& device );
        ~music_player();   // 鳴っている曲をすぐに止めて壊す

        void play( const sound_asset& music, const music_play& request = {} );
        void stop( float fade_seconds = 0.0f );
        void set_paused( bool on );                       // 一時停止する・続ける(フェードも止まる)
        void set_volume( float volume, float time = 0.0f );   // 今の曲の音量を time 秒かけて変える

        // フェードを進め、読み終わった曲を鳴らし始め、音量をボイスに反映する
        void update( float delta_time );

        const sound_asset& current() const noexcept;   // 今の曲(止めた・鳴り終わったら空)
        bool paused() const noexcept { return m_paused; }
        bool fading_out() const noexcept { return !m_fading.empty(); }   // フェードアウトしている曲がある
        // 今の曲の再生の位置(フレーム。読み込み中・鳴っていなければ無し)
        std::optional<u64> position() const;
        std::optional<double> position_seconds() const;

    private:
        struct track
        {
            sound_asset sound;
            voice_id voice;
            float volume = 1.0f;
            float volume_target = 1.0f;
            float volume_rate = 0.0f;   // 1 秒あたりの volume の変化(大きさ)
            float fade = 0.0f;        // 0〜1(volume に掛ける)
            float fade_rate = 0.0f;   // 1 秒あたりの fade の変化(+ で大きく、- で小さく)
            bool loop = true;
            u64 start_frame = 0;
            bool started = false;     // ボイスを作った(読み込み中なら false)
        };

        void fade_out( track& t, float time );
        bool advance( track& t, float delta_time );   // 続けるなら true

        audio_device& m_device;
        std::optional<track> m_current;
        std::vector<track> m_fading;   // 消えていく曲
        bool m_paused = false;
    };
}
