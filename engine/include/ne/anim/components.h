#pragma once

// アニメーションのコンポーネント(anim::animation_world が毎フレーム読み書きする)。
//
//   auto& a = registry.emplace<anim::animator>( fox, anim::animator{ .skeleton = skeletons.load( id ) } );
//   a.play( clips.load( walk ) );                       // 前のクリップから 0.25 秒でクロスフェードする
//   a.play( clips.load( run ), { .fade = 0.5f } );
//   ...
//   const anim::pose& p = registry.get<anim::pose>( fox );   // animation_world が作って書く
//
// animator は再生の状態をすべて持つ(保存して読み直せば同じポーズになる)。クリップは等間隔のフレームなので、
// キーフレームの位置などの実行時のキャッシュは要らない。

#include "ne/anim/clip.h"
#include "ne/anim/skeleton.h"
#include "ne/core/engine_component.h"

#include <glm/glm.hpp>

#include <span>
#include <vector>

namespace ne::scene
{
    class component_registry;
}

namespace ne::anim
{
    struct animation_layer
    {
        clip_asset clip;            // 再生するクリップ(読み込み中はポーズに加わらず、時間も進まない)
        float time = 0.0f;          // 再生している位置(クリップの先頭からの秒)
        float speed = 1.0f;
        float weight = 1.0f;        // このレイヤーの重み(全レイヤーの重みの比で混ぜる)
        bool loop = true;           // 最後まで再生したら先頭に戻る(false なら最後のフレームで止まる)
        float target_weight = 1.0f;
        float fade_speed = 0.0f;    // weight を target_weight へ近づける速さ(1 秒あたりの変化量。0 なら動かさない)。target_weight が 0 のレイヤーは、weight が 0 に着いたら消える
    };

    struct play_desc
    {
        float fade = 0.25f;         // 今のレイヤーから切り替える時間(秒)。0 なら他のレイヤーをすぐに消す
        float speed = 1.0f;
        bool loop = true;
        float start_time = 0.0f;
    };

    struct animator
    {
        skeleton_asset skeleton;    // 動かすスケルトン。読み込み中は何もしない(pose も作らない)。空ならスケルトンなし(ブレンドシェイプの重みだけを動かす)
        std::vector<animation_layer> layers;

        // clip を鳴らし始め、他のレイヤーを fade 秒で消す(同じクリップのレイヤーが既にあれば、それを fade 秒で戻して使う)
        void play( const clip_asset& clip, const play_desc& desc = {} );
        void stop( float fade = 0.25f );   // すべてのレイヤーを fade 秒で消す(消えると初期のポーズ)
    };

    namespace detail
    {
        struct pose_access;   // engine/src/anim/pose_access.h(anim の実装だけが使う)

        // ポーズの中身(pose の中に private で持つ。書くのは animation_world と揺れもの)
        struct pose_data
        {
            std::vector<joint_transform> local;   // ジョイントごとの親から見た変換(レイヤーを混ぜた結果。揺れものはここから求め直す)
            std::vector<glm::mat4> model;         // ジョイントごとのモデル空間の行列(エンティティの transform は含まない。揺れものが書き直す)
            std::vector<glm::mat4> skin;          // スキンの行列(skin_joints の順)
        };
    }

    // ポーズ(エンジンが持つコンポーネント。読むだけ。決まりは ne/core/engine_component.h)。
    // animation_world がスケルトンの読み終わった animator に付けて書き、揺れものが書き直す。
    // ブレンドシェイプの重みのトラックがあるクリップを鳴らすと、scene::morph_weights も付けて書く。
    // 外しても次の animation_world::update() で付け直す
    class pose final : pinned_component
    {
    public:
        explicit pose( engine_component_key<detail::pose_access> ) noexcept {}

        std::span<const joint_transform> local() const noexcept { return m_data.local; }   // ジョイントごとの、親から見た変換(移動・回転・拡大)
        std::span<const glm::mat4> model() const noexcept { return m_data.model; }         // ジョイントごとの、モデル空間の行列
        std::span<const glm::mat4> skin() const noexcept { return m_data.skin; }           // スキンの行列(モデル空間の行列 × バインドポーズの逆行列。skin_joints の順。GPU スキニングにそのまま渡す)

    private:
        friend struct detail::pose_access;
        detail::pose_data m_data;
    };

    // シーンのファイルに保存するコンポーネント(animator、spring_bones、joint_attachment。レイヤーの時間と重みも保存するので、読み直せば同じポーズになる)。
    // クリップとスケルトンを読む関数は、それらの置き場を持つ側が登録する(app::animation_module。components.types().asset_loader<clip>() など)。
    // pose は保存しない
    void register_components( scene::component_registry& components );
}
