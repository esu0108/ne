#pragma once

// テスト用のプレハブの置き場: シーンのファイルをアセットとして置き、scene_assets で読む。component_registry にプレハブを読む
// 関数を登録し、全部のパーツができるまで待つ build() を持つ(runtime と editor のテストが使う)。
//
//   test::prefab_library prefabs;
//   prefabs.add( lamp_id, "lamp.nscene", text );
//   prefabs.open( components );                       // 置き場を閉じて読めるようにし、components に読む関数を登録する
//   scene::place_prefab( registry, prefabs.load( lamp_id ) );
//   prefabs.build( registry, components );            // 読み終わるまで待って、入れ子も含めて全部のパーツを作る
//
// 参照(prefab_instance::source)を持つ registry は、この置き場より先に空にする

#include "ne/asset/asset_database.h"
#include "ne/job/job.h"
#include "ne/scene/scene_file.h"
#include "support/test_assets.h"

#include <entt/entity/registry.hpp>

#include <memory>
#include <optional>
#include <string_view>

namespace ne::test
{
    class prefab_library final
    {
    public:
        prefab_library();
        ~prefab_library();
        prefab_library( const prefab_library& ) = delete;
        prefab_library& operator=( const prefab_library& ) = delete;

        // open() の前に置く(file は置き場の中の名前。元ファイルの名前は "test/<file>")
        void add( const guid& id, std::string_view file, std::string_view text );
        void open( scene::component_registry& components );

        scene::scene_asset load( const guid& id );
        // 読み終わるまで待って、全部のパーツを作る(入れ子も。時間の上限は約 2 秒)
        void build( entt::registry& registry, const scene::component_registry& components );

        const asset::asset_database& database() const { return *m_database; }

    private:
        asset_folder m_folder;
        std::unique_ptr<job::scheduler> m_jobs;
        std::optional<asset::asset_database> m_database;
        std::optional<scene::scene_assets> m_scenes;
    };
}
