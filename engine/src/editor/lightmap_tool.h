#pragma once

// ライトマップのツール(シーンのワークスペース。editor_app.cpp が持つ)。メニューの「ライティング」から:
//
// - start(): シーンの scene::lightmaps(無ければ「Lightmaps」のエンティティを作って付ける)の設定で、静的な物にアトラスの領域を
//   割り当て(app::plan_lightmaps())、render::lightmap_bake を頼む
// - update(): 毎フレーム、シーンのビューの parameters に頼みを入れ(描き直しを頼む)、描き終えた結果(render::lightmap_bake_results)を
//   ページごとに集める。全部そろったら、シーンのファイルの隣の <シーン>.nlmap に書き(メタファイルが無ければ作る)、変換を頼む
// - assets_cooked(): 変換し終えたら、各エンティティの scene::lightmap_instance を書き(割り当てから外れた物のものは消す)、
//   scene::lightmaps::data にそれを入れる。割り当てはベイクした結果と一緒に変える(ベイクの途中・やめたときは前の結果と前の
//   割り当てのまま。ページの数や解像度を変えても、前の結果を新しい割り当てで読まない)。ベイクし直した同じ GUID の結果を
//   読み直すのは editor_assets(変換し終えたライトマップを reload する)
// - 割り当てと data はシーンの変化なので、元に戻すの記録に乗る
// - ベイクはシーンのパネルのビュー(エディタのパイプライン = ゲームのパイプライン)の ne.lightmaps と ne.scene_raytracing が行う。
//   結果が届かない・加速構造を待ち続けるときは、しばらくして諦める
// - 使えるのは、ゲームが app::lightmap_module を使うとき(scene::lightmaps が登録されている)だけ

#include "ne/app/application.h"
#include "ne/app/lightmap_module.h"
#include "ne/asset/asset_database.h"
#include "ne/core/result.h"
#include "ne/render/lightmaps.h"
#include "ne/scene/component_registry.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct lightmap_tool_desc
    {
        entt::registry& registry;
        const scene::component_registry& components;
        std::filesystem::path source_root;                // 元のアセットのフォルダ(.nlmap をこの中に書く)
        std::function<bool( std::string_view )> cook;     // 元ファイル(source_root からの相対)の変換を頼む(頼めなければ false)
        u32 max_silent_frames = 300;                      // 結果が届かないフレームがこれを超えたら諦める
        u32 max_waiting_frames = 1800;                    // 加速構造・メッシュを待つフレームがこれを超えたら諦める
    };

    struct lightmap_bake_plan
    {
        std::filesystem::path file;   // 書く .nlmap
        u32 targets = 0;              // 割り当てた物
        u32 pages = 0;
        u32 resolution = 0;
    };

    class lightmap_tool final : non_copyable
    {
    public:
        explicit lightmap_tool( lightmap_tool_desc desc );

        bool available() const;
        bool baking() const noexcept { return m_bake.request != 0; }
        std::optional<float> progress() const noexcept;   // ベイクしている間(0〜1)

        result<lightmap_bake_plan> start( const std::filesystem::path& scene_file );
        void cancel();

        // 毎フレーム(シーンのビューの parameters に。描き終えた結果を受け取ってから頼みを入れる)。描き直してほしいなら true
        bool update( std::span<const app::render_result> rendered, render::view_parameters& parameters );
        void assets_cooked( std::span<const asset::asset_entry> cooked );

    private:
        entt::entity settings_entity() const;
        void receive( const render::lightmap_bake_result& r );
        result<void> save();
        void fail( std::string_view message );

        lightmap_tool_desc m_desc;
        render::lightmap_bake m_bake;   // request が 0 ならベイクしていない
        u64 m_next = 1;
        std::filesystem::path m_file;
        std::vector<std::optional<render::lightmap_page_values>> m_pages;
        float m_progress = 0.0f;
        u32 m_silent = 0;    // 結果が届かなかったフレーム
        u32 m_waiting = 0;   // 待っている(waiting)と言われ続けたフレーム
        std::vector<app::lightmap_target> m_layout;    // ベイクしている割り当て
        guid m_pending;                                // 変換を待っている .nlmap
        std::vector<app::lightmap_target> m_pending_layout;   // その割り当て(変換し終えたら書く)
    };
}
