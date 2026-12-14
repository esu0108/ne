#pragma once

// 偽の rhi の上でアセットを読むテストの土台: ジョブ・偽の device・アセットのフォルダとインデックス、テクスチャ・メッシュ・マテリアルの読み込み。
// 派生したテストが folder に足してから load() を呼ぶ(マニフェストを書いてインデックスを読み、読み込みの部品を作る)。
// マテリアル・メッシュのタブのプレビュー、マテリアルのスロット、マテリアルの読み込みのテストが使う

#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/core/types.h"
#include "ne/job/job.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/gpu_texture.h"
#include "ne/rhi/device.h"

#include <memory>

namespace ne::test
{
    struct gpu_assets_fixture
    {
        explicit gpu_assets_fixture( u32 worker_threads = 1 );
        virtual ~gpu_assets_fixture();   // 読み込みの部品を作った逆の順に壊す
        gpu_assets_fixture( const gpu_assets_fixture& ) = delete;
        gpu_assets_fixture& operator=( const gpu_assets_fixture& ) = delete;

        void load();
        // 読み込み中が無くなるまで回す(終わったもの・失敗したものも渡し終える)
        void update_until_loaded();

        std::unique_ptr<job::scheduler> jobs;
        std::unique_ptr<rhi::device> device;
        asset_folder folder;
        asset::asset_database database;
        std::unique_ptr<render::texture_assets> textures;
        std::unique_ptr<render::mesh_assets> meshes;
        std::unique_ptr<render::material_assets> materials;
    };
}
