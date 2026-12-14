#pragma once

// glTF のスケルトンとアニメーションを読む(src だけが読む)

#include "model_data.h"

#include <fastgltf/types.hpp>

#include <vector>

namespace ne::cook::gltf
{
    // ノードのブレンドシェイプ(出力のターゲットの範囲。アニメーションの weights のチャンネルが指す)
    struct morph_range
    {
        u32 first = 0;
        u32 count = 0;
    };

    // スキンのジョイントとその先祖(ルートまで)を、親が先になる順に並べる。node_to_joint: glTF のノードの番号 → ジョイントの番号
    skeleton_data import_skeleton( const fastgltf::Asset& document, const fastgltf::Skin& skin, float scale, std::vector<i32>& node_to_joint );

    // スケルトンのジョイントとブレンドシェイプの重みを動かすアニメーションを、等間隔(rate)にサンプルし直す。
    // それ以外のチャンネルは読み飛ばし、skipped に数える
    std::vector<animation_data> import_animations( const fastgltf::Asset& document, const std::vector<i32>& node_to_joint,
                                                   const std::vector<morph_range>& node_morphs, float scale, float rate, u32& skipped );
}
