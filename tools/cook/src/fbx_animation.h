#pragma once

// FBX のスケルトンとアニメーションを読む(src だけが読む)

#include "model_data.h"

#include <ufbx.h>

#include <span>
#include <vector>

namespace ne::cook::fbx
{
    // ブレンドシェイプのチャンネル → 出力のターゲット(メッシュのインスタンスごとに1つ。アニメーションの重みが動かす)
    struct morph_channel
    {
        const ufbx_blend_channel* channel = nullptr;
        u32 target = 0;
        float default_weight = 0.0f;
    };

    // スキン(typed_id)ごとの「クラスターの番号 → スキンのジョイントの番号」
    using skin_palette = std::vector<std::vector<u32>>;

    // ボーンのあるクラスターを持つスキンがあるか
    bool has_skin( const ufbx_scene& fbx_scene ) noexcept;

    // 全スキンのクラスターのボーンとその先祖(ルートの手前まで)を、親が先になる順に並べて1つのスケルトンにする。
    // スキンのジョイントは(ボーン, バインドの逆行列)の組ごとに1つ(同じ組を指すクラスターは同じジョイントを使う)。
    // node_to_joint: ufbx のノード(typed_id)→ ジョイントの番号(無ければ -1)
    skeleton_data import_skeleton( const ufbx_scene& fbx_scene, std::vector<i32>& node_to_joint, skin_palette& palette );

    // アニメーションのスタックごとに、スケルトンのジョイントの移動・回転・拡大とブレンドシェイプの重みを等間隔(rate)にサンプルする。
    // 初期のポーズ(既定の重み)から変わらないトラックは入れない。トラックの無いスタックは読み飛ばす
    std::vector<animation_data> import_animations( const ufbx_scene& fbx_scene, const skeleton_data* skeleton, const std::vector<i32>& node_to_joint,
                                                   std::span<const morph_channel> morphs, float rate );

    // 読まないアニメーション(スケルトンのジョイントでないノードの移動・回転・拡大。アニメーションのレイヤーとノードと値の組の数)。知らせるだけ
    u32 skipped_node_animations( const ufbx_scene& fbx_scene, const std::vector<i32>& node_to_joint );
}
