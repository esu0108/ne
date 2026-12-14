#pragma once

// 音のモジュール(runtime_module.h)。ne_app に置き、ne_audio を PRIVATE でリンクする
// (audio は scene の上だけで動き、アプリを知らない。audio のヘッダーを使うゲームは ne_audio をリンクする)。
//
//     desc.modules.push_back( &ne::app::audio_module::type );
//     app::audio_module& sound = rt.module<app::audio_module>();
//     registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sound.sounds().load( hum ) } );
//     sound.world().play_one_shot( sound.sounds().load( hit ), { .position = point } );
//
// - audio のコンポーネント(audio_source、audio_listener、music_source)と、音(.nsound)を読む関数を runtime::components() に
//   登録する(エディタのメニューに出て、シーンのファイルに保存・読み込みできる)
// - 音を鳴らすデバイス(audio::audio_device)は runtime_desc::audio_output があればそれを使い(エディタが試聴と分け合う。止めるのは
//   自分のボイスだけ)、無ければ作る。音の出力のデバイスが無ければ、警告をログに出して何も鳴らさないデバイスで動かす(audio_device::create_or_null())
// - 音のアセットの置き場(audio::sound_assets)と、シーンの audio::audio_world を持ち、
//   audio のステージで進める。時間が止まっている間(frame_context::advance_scene が false。エディタの編集中・一時停止)は進めない
//   (音源は鳴り始めず、鳴っているボイスはそのまま)
// - シーンを空にしたら(runtime::clear_scene()。閉じる・切り替える・エディタの再生を止める)一回だけの音と BGM も止める(clear_scene())
// - シーンより先に audio_world を壊す(release_scene()。ボイスの状態をシーンに置いている)

#include "ne/app/runtime_module.h"

#include <memory>

namespace ne::asset
{
    template <class T>
    class file_assets;
}

namespace ne::audio
{
    class audio_device;
    class audio_world;
    struct sound;
}

namespace ne::app
{
    class audio_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit audio_module( runtime& rt );
        ~audio_module() override;

        audio::audio_device& device() noexcept;
        asset::file_assets<audio::sound>& sounds() noexcept;   // 音のアセット(audio::sound_assets と同じ)
        audio::audio_world& world() noexcept;

        void update_assets() override;
        u32 loading_count() const override;
        u64 asset_revision() const override;
        void clear_scene() override;
        void release_scene() override;

    private:
        struct impl;   // 音の置き場・デバイス・audio_world(audio のヘッダーを ne_app の外へ出さない)
        std::unique_ptr<impl> m_impl;
    };
}
