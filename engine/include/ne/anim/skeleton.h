#pragma once

// スケルトン(.nskel を読み込んだもの)。ジョイントの親子関係、初期のポーズ、スキンのジョイントとバインドポーズの逆行列。
//
// ジョイントは親が必ず子より前に並ぶ(先頭から順に 親の行列 × 自分の行列 を求めればモデル空間になる)。
// スキンのジョイント(skin_joints)は、メッシュの頂点が指す番号からジョイントの番号への対応。

#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::anim
{
    // ジョイントの、親から見た変換(移動・回転・拡大)
    struct joint_transform
    {
        glm::vec3 translation = glm::vec3( 0.0f );
        glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
        glm::vec3 scale = glm::vec3( 1.0f );

        glm::mat4 matrix() const noexcept;   // 移動・回転・拡大をまとめた行列(移動 × 回転 × 拡大の順に掛ける)
    };

    inline constexpr i32 no_parent = -1;

    struct skeleton
    {
        guid id;
        std::vector<i32> parents;              // ジョイントごとの親の番号(no_parent か、自分より前の番号)
        std::vector<joint_transform> rest;     // 初期のポーズ(アニメーションが動かさないジョイントはこのまま)
        std::vector<std::string> names;
        std::vector<u32> skin_joints;          // スキンのジョイントの番号 → ジョイントの番号の表(メッシュの頂点が指すのはスキンのジョイントの番号)
        std::vector<glm::mat4> inverse_bind;   // スキンのジョイントごとのバインドポーズの逆行列

        u32 joint_count() const noexcept { return static_cast<u32>( parents.size() ); }
        u32 skin_joint_count() const noexcept { return static_cast<u32>( skin_joints.size() ); }
        i32 find_joint( std::string_view name ) const noexcept;   // 名前が name のジョイントの番号(無ければ -1)

        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "skeleton";
        static constexpr std::string_view label = "スケルトン";
        static result<skeleton> load( std::vector<std::byte> file, const guid& asset_id );
    };

    using skeleton_asset = asset::asset<skeleton>;
    using skeleton_assets = asset::file_assets<skeleton>;

    // ジョイントごとの変換(親から見た)から、モデル空間の行列を求める(ルート × … × 親 × 自分)
    void local_to_model( const skeleton& skel, std::span<const joint_transform> local, std::span<glm::mat4> model ) noexcept;

    // スキンの行列(モデル空間の行列 × バインドポーズの逆行列。skin_joints の順)。GPU スキニングにそのまま渡す
    void skin_matrices( const skeleton& skel, std::span<const glm::mat4> model, std::span<glm::mat4> skin ) noexcept;
}
