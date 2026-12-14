#pragma once

// physics::context の中身(engine/src/physics だけが読む)

#include "ne/asset/file_assets.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/physics/context.h"

#include "jolt.h"

#include <memory>
#include <mutex>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>

namespace ne::physics
{
    enum class mesh_status : u8
    {
        loading,
        ready,
        failed,
    };

    // メッシュコライダーの形を問い合わせた結果
    struct mesh_lookup
    {
        mesh_status status = mesh_status::failed;
        JPH::RefConst<JPH::Shape> shape;   // ready のとき
    };

    // メッシュコライダーの形(.nmesh から作る Jolt の MeshShape)。asset::file_assets で読む
    struct collision_mesh
    {
        static constexpr std::string_view asset_type = "mesh";
        static constexpr std::string_view label = "メッシュコライダー";
        static result<collision_mesh> load( std::vector<std::byte> file, const guid& id );   // ワーカーで動く

        JPH::RefConst<JPH::Shape> shape;
    };

    struct context::impl
    {
        ~impl();

        // GUID のメッシュの形。初めて問い合わせたときに読み込みを始める(ワーカーで読む。どのスレッドから呼んでもよい)。
        // 一度読んだ形は context が持ち続ける
        mesh_lookup find_mesh( const guid& id );

        std::unique_ptr<JPH::JobSystemThreadPool> jobs;
        u32 worker_threads = 0;

        std::mutex mesh_mutex;   // meshes と、mesh_assets の update() を守る
        std::unique_ptr<asset::file_assets<collision_mesh>> mesh_assets;   // context_desc の assets と jobs があるとき
        std::unordered_map<guid, asset::asset<collision_mesh>> meshes;
    };
}
