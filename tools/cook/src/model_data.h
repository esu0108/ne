#pragma once

#include "mesh_data.h"

#include "ne/asset/animation_format.h"
#include "ne/asset/material_format.h"
#include "ne/asset/texture_format.h"
#include "ne/core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ne::cook
{
    // モデルの読み込みの設定(メタファイルから)
    struct model_import_options
    {
        float scale = 1.0f;
        float animation_rate = 30.0f;   // アニメーションをサンプルし直す間隔(1 秒あたりのフレーム)
    };

    // スキンから作るスケルトン(ジョイントは親が先。変換時の拡大は移動に焼き込み済み)
    struct skeleton_data
    {
        struct joint
        {
            i32 parent = -1;
            glm::vec3 translation = glm::vec3( 0.0f );
            glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
            glm::vec3 scale = glm::vec3( 1.0f );
            std::string name;
        };
        std::vector<joint> joints;
        std::vector<u32> skin_joints;          // スキンのジョイント → joints の番号
        std::vector<glm::mat4> inverse_bind;   // skin_joints と同じ数
    };

    // アニメーションを等間隔にサンプルし直したもの
    struct animation_data
    {
        struct channel
        {
            u16 joint = 0;   // ジョイントの番号(morph_weight ならブレンドシェイプのターゲットの番号)
            asset::animation_format::property target = asset::animation_format::property::translation;
            std::vector<float> values;   // frame_count × 成分の数
        };
        std::string name;
        float duration = 0.0f;
        u32 frame_count = 0;
        std::vector<channel> channels;
    };

    // モデルのファイル(glTF・FBX)1 つから読んだもの。読み込み側が作り、以降(最適化・LOD・書き出し)は形式によらない
    struct model_data
    {
        mesh_data mesh;
        std::vector<std::string> material_names;   // 元ファイルのマテリアルの名前(mesh_data::material_sources の番号。無名は空)
        std::optional<skeleton_data> skeleton;   // スキンがあるとき
        std::vector<animation_data> animations;  // スケルトンのジョイントかブレンドシェイプの重みを動かすもの
    };

    // モデルのファイルのマテリアルと画像(取り込みだけが read_model_materials() で読み、.nmat と画像のアセットにする。ne/cook/model_folder.h。
    // cook はスロットと名前だけを読む: model_data)。マテリアルはファイルの並び(既定のマテリアルは足さない)
    struct model_materials
    {
        // マテリアルが使うテクスチャ(画像の番号の組 × 用途ごとに1つ。同じ組は共有する。texture_for())
        struct texture_ref
        {
            asset::texture_format::usage usage = asset::texture_format::usage::base_color;
            i32 image = -1;             // 画像の番号。ORM では metallic-roughness の画像(-1 なら G・B は 1)
            i32 occlusion_image = -1;   // ORM の occlusion の画像(R を使う。-1 なら R は 1)
        };
        struct material_textures
        {
            i32 base_color = -1;   // textures の番号
            i32 normal = -1;
            i32 orm = -1;
            i32 emissive = -1;
            i32 model = -1;   // シェーディングモデルのテクスチャ
        };
        struct material
        {
            std::string name;   // ファイルの名前(無ければ空)
            asset::material_format::material values;   // テクスチャの GUID は空
            material_textures textures;
            std::vector<std::string> warnings;   // 値とテクスチャにできなかったもの(1 文ずつ。取り込みがこのマテリアルの .nmat を書くときに知らせる)
        };
        struct image
        {
            std::string name;                           // ファイルの名前(無ければ空)
            std::optional<std::filesystem::path> file;  // 外の画像(見つかったもの。.gltf の URI はモデルのフォルダから)
            std::string uri;                            // .gltf の URI(% から戻したもの。外の画像のときだけ)
            std::vector<std::byte> bytes;               // 埋め込みの中身(data:・bufferView・FBX の中身)
        };
        std::vector<material> materials;
        std::vector<texture_ref> textures;
        std::vector<image> images;
    };
}
