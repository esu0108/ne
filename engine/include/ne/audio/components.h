#pragma once

// 音のコンポーネント(audio::audio_world が毎フレーム読む)。
//
//   registry.emplace<audio::audio_source>( e, audio::audio_source{ .sound = sounds.load( id ) } );   // 付けると鳴り始める
//   registry.remove<audio::audio_source>( e );                                                       // 外すと止まる
//   registry.emplace<audio::audio_listener>( camera );                                               // 聞く位置(1 つだけ)
//   registry.emplace<audio::music_source>( e, audio::music_source{ .music = sounds.load( bgm ) } );   // シーンの BGM(1 つだけ)
//
// - 位置は scene::transform から読む(親があればワールドの位置。無ければリスナーの位置)。速さは transform の変化から求める(ドップラー効果)
// - 中身を変えて鳴らし直すときは registry.patch<audio_source>()(最初から鳴らす。ループしない音を再び鳴らすのにも使う)
// - ボイスの数が足りないときや遠すぎるときは、ボイスを持たずに再生の位置だけを進める(聞こえる所へ来たら途中から鳴る)
// - music_source は audio_world の music_player が鳴らす(曲が変われば crossfade 秒で入れ替え、外すと crossfade 秒で消える)

#include "ne/audio/audio_device.h"
#include "ne/audio/sound.h"
#include "ne/audio/spatial.h"

namespace ne::scene
{
    class component_registry;
}

namespace ne::audio
{
    struct audio_source
    {
        sound_asset sound;            // 鳴らす音(読み込み中なら、読み終わってから鳴り始める)
        float volume = 1.0f;
        float pitch = 1.0f;
        bool loop = true;
        bool positional = true;       // false: 位置を持たない(減衰・左右・ドップラー効果が無い)
        spatial_desc spatial;
        audio_bus bus = audio_bus::sfx;
    };

    // シーンの BGM。シーンに1つ(複数あれば最初のもの)。ボイスは music のバスに出す
    struct music_source
    {
        sound_asset music;            // 鳴らす曲(読み込み中なら、読み終わってから鳴り始める)
        float volume = 1.0f;
        bool loop = true;
        float fade_in = 0.0f;         // 最初の曲のフェードインの時間(秒)
        float crossfade = 1.0f;       // 曲を変えたとき・外したときのクロスフェードの時間(秒)
    };

    // リスナー。シーンに1つ(複数あれば最初のもの。無ければ原点で -Z を向く)
    struct audio_listener
    {
        float volume = 1.0f;          // 全体の音量(1 で元の大きさ)
    };

    // シーンのファイルに保存するコンポーネント(audio_source、audio_listener、music_source)。音を読む関数は、音を持つ側が登録する
    // (components.types().asset_loader<sound>())
    void register_components( scene::component_registry& components );
}
