#pragma once

// シーンの音。シーンごとに1つ持ち、ゲームスレッドで使う(アプリでは app::audio_module が持ち、ステージに登録する)。
//
//   audio::audio_world audio( device, scene );
//   registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sounds.load( hum ) } );   // ループして鳴り続ける音
//   registry.emplace<audio::audio_listener>( camera );
//   audio.play_one_shot( sounds.load( hit ), { .volume = 0.5f, .position = point } );               // 一回だけ鳴らす音
//   audio.music().play( sounds.load( bgm ), { .crossfade = 2.0f } );                                 // BGM(music_source を置いてもよい)
//   ...
//   audio::register_systems( runtime.schedule(), audio );   // audio のステージで audio.update( frame.delta_time ) を呼ぶ
//   (描画のフレームの経過時間。補間した transform の動きから速さを求める)
//
// - 音源(audio_source のエンティティ)はリスナーからの距離・左右・ドップラー効果を毎フレーム計算してボイスに反映する
//   (計算は audio/spatial.h)。聞こえないほど遠い音源はボイスを持たず、再生の位置だけを進める
// - ボイスの数が上限(既定 64)に達したら、小さい音から止める。止められた音源は空きが出たら(か、十分に大きくなったら)途中から鳴る。
//   一回だけ鳴らす音は、上限で止められたらそこで終わる
// - 読み込み中の音: 音源は読み終わってから鳴り始める。一回だけ鳴らす音は鳴らさない(遅れて鳴ると不自然なので捨てる)
// - BGM: music() の music_player(ボイスの数の上限に数えない)。シーンに music_source があれば、その曲を鳴らす
//   (曲が変われば crossfade 秒で入れ替え、music_source を外すと crossfade 秒で消える。music_source が無い間は music() を直接使える)
//
// コンポーネントの変化の受け取り方: 変化はその場ではボイスに反映せず、記録だけする(シグナルの中で音のデバイスに触らない)。
//   | 変化                         | 記録 / 後片付け                    | 反映                                   |
//   | audio_source の patch        | 鳴らし直すもの                     | update() の最初の段(ボイスを止め、最初から鳴らし直す) |
//   | audio_source の削除          | (その場で後片付け)ボイスの状態を外す | ―                                      |
//   | ボイスの状態の削除               | (その場で後片付け)ボイスを止める     | ―                                      |
// 位置(transform)とリスナーは毎フレーム update() が読むので、記録しない。
//
// シーンは audio_world より長く生きている必要がある。audio_world は内部のコンポーネント(ボイスの状態)をシーンに置く。

#include "ne/audio/audio_device.h"
#include "ne/audio/components.h"
#include "ne/audio/music_player.h"
#include "ne/audio/sound.h"
#include "ne/audio/spatial.h"
#include "ne/core/types.h"
#include "ne/scene/frame_schedule.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>

namespace ne::scene
{
    class scene;
}

namespace ne::audio
{
    struct world_desc
    {
        u32 max_voices = 64;
    };

    struct play_desc
    {
        float volume = 1.0f;
        float pitch = 1.0f;
        std::optional<glm::vec3> position;   // 音を出す位置(有れば位置を持つ音にする。減衰と左右だけで、ドップラー効果は無し)
        spatial_desc spatial;
        audio_bus bus = audio_bus::sfx;
    };

    // update() / play_one_shot() で数えたもの(作ってからの合計)
    struct audio_statistics
    {
        u32 started = 0;     // 鳴らした回数(音源が途中から鳴り直したものを含む)
        u32 stolen = 0;      // ボイスの数の上限のために止めた回数
        u32 dropped = 0;     // 一回だけ鳴らす音のうち、上限・読み込み中・遠すぎて鳴らさなかった
    };

    class audio_world final : non_copyable
    {
    public:
        audio_world( audio_device& device, scene::scene& world, const world_desc& desc = {} );
        ~audio_world();   // 鳴っているボイスをすべて止めて壊す

        // 一回だけ鳴らす。鳴らせたら true。位置は直前の update() のリスナーから計算する
        bool play_one_shot( const sound_asset& sound, const play_desc& play = {} );

        // 音源とリスナーを読んでボイスに反映し、デバイスに変更を送る(1 フレームに 1 回)
        void update( float delta_time );

        void stop_all();   // 一回だけ鳴らす音と BGM を止め、音源を鳴り終わったことにする(patch で鳴らし直せる)

        music_player& music() noexcept;

        u32 playing_count() const noexcept;   // ボイスを持って鳴っている音の数
        u32 virtual_count() const noexcept;   // 聞こえる所にあるのにボイスを持たない音源(直前の update())
        const listener_pose& listener() const noexcept;
        const audio_statistics& statistics() const noexcept;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };

    // audio のステージに world.update( frame.delta_time ) を登録する(world は schedule.clear() まで生かしておく)。
    // 時間が止まっている間(delta_time が 0。エディタの編集中・一時停止)は呼ばない(音源は鳴り始めず、鳴っているボイスはそのまま)
    void register_systems( scene::frame_schedule& schedule, audio_world& world );
}
