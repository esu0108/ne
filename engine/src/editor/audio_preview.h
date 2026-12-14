#pragma once

// エディタの試聴(オーディオのワークスペースの音のタブが使う)。音のデバイスはエディタが起動時に 1 つ作って貸す(プレイするシーンの
// app::audio_module と分け合う。runtime_desc::audio_output)。止めるのは自分のボイスだけ。出力のデバイスが無ければ null のデバイスで、何も鳴らない。
// 鳴らすのは 1 つだけ(新しく鳴らすと前のものを止める)。プレイしている間(playing が true)は止めて、鳴らさない。
// 音量とミュートはエディタ全体で 1 つ(どの音のタブも同じ。鳴っている間に変えてもすぐ効く)。変えたら次の update() で
// settings_changed を呼ぶ(エディタがユーザー設定に残す)。ただし音量のフィールドをドラッグしている間(hold_settings() を呼んだフレーム)は
// 待ち、離してから 1 度だけ呼ぶ(スプリッターの配置と同じ。ドラッグの間に何度もファイルを書かないように)
//
//   audio_preview preview( device );
//   const audio::sound_asset s = preview.make( 44100, 2, samples, loop_start, loop_end );   // 元ファイルをデコードしたもの
//   preview.play( this, s, start_frame, loop );
//   preview.hold_settings();             // 音量をドラッグしている間、毎フレーム(sound_document)
//   preview.update();                    // 1 フレームに 1 回(document_support)
//   preview.position( this );            // 自分が鳴らしているものの位置(フレーム)

#include "ne/asset/memory_assets.h"
#include "ne/audio/audio_device.h"
#include "ne/audio/sound.h"
#include "ne/core/types.h"

#include <functional>
#include <optional>
#include <span>

namespace ne::editor
{
    class audio_preview final : non_copyable
    {
    public:
        explicit audio_preview( audio::audio_device& rhi_device ) : m_device( rhi_device ) {}
        ~audio_preview();

        void set_playing_query( std::function<bool()> is_playing ) { m_game_playing = std::move( is_playing ); }
        void set_settings_changed( std::function<void( float volume, bool muted )> changed ) { m_settings_changed = std::move( changed ); }

        // 音量(0〜1)とミュート
        void set_volume( float level );
        void set_muted( bool on );
        float volume() const noexcept { return m_volume; }
        bool muted() const noexcept { return m_muted; }
        float effective_volume() const noexcept { return m_muted ? 0.0f : m_volume; }
        // 始めの値(ユーザー設定から。settings_changed は呼ばない)
        void load_settings( float level, bool on );
        // このフレームは settings_changed を呼ばない(音量をドラッグしている間、毎フレーム呼ぶ。次の update() まで効く)
        void hold_settings() noexcept { m_settings_held = true; }

        // 試聴する音(PCM)を作る
        audio::sound_asset make( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start, u64 loop_end );

        // owner は鳴らした側(position() と stop() で自分のものか確認する)。鳴らせたら true
        bool play( const void* owner, const audio::sound_asset& sound, u64 start_frame, bool loop );
        void stop( const void* owner );   // owner が鳴らしているものだけ止める
        bool playing( const void* owner ) const;
        std::optional<u64> position( const void* owner ) const;

        void update();

        audio::audio_device& device() noexcept { return m_device; }   // 調べる用

    private:
        asset::memory_assets<audio::sound> m_sounds;     // ボイスと m_sound が参照を持つので最初に宣言する(最後に壊す)
        audio::audio_device& m_device;                   // 借りている(これより長く生きる)
        audio::voice_id m_voice;
        const void* m_owner = nullptr;
        audio::sound_asset m_sound;                       // 鳴らしているもの
        std::function<bool()> m_game_playing;
        std::function<void( float, bool )> m_settings_changed;
        float m_volume = 1.0f;
        bool m_muted = false;
        bool m_settings_dirty = false;   // 変えたがまだ settings_changed を呼んでいない
        bool m_settings_held = false;    // このフレームは残さない(hold_settings())
    };
}
