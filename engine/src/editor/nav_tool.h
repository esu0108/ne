#pragma once

// ナビゲーションのツール(シーンのワークスペース。editor_app が 1 つ持つ)。メニューの「ナビゲーション」から:
//
// - bake(): シーンの静的なコライダーと nav_modifier から NavMesh を作り(nav::collect_build_input() → build_nav_mesh()。ジョブで
//   並列に)、シーンのファイルの隣の <シーン>.nnav に書く。メタファイルが無ければ作り、変換を頼む。nav_mesh_settings が無ければ
//   「NavMesh」のエンティティを作って付ける(作り方・エージェントは既定)。変換し終えたら(assets_cooked())、nav_mesh_settings::baked
//   にその NavMesh を入れる(どちらもシーンの変化なので、元に戻すの記録に乗る)
// - 表示: 焼いたもの(無ければシーンの baked)の多角形の輪郭を、エリアの色で
// - 経路を試す: シーンのパネルで NavMesh を左クリックすると始点、もう一度で終点。その間の経路を出す(3 回目で始点からやり直す)。
//   選んでいるもの(主)が nav_agent なら、クリックした所をその目的地にする(プレイしている間に動きを確認する)。
//   その間はクリックで選ぶ・矩形選択をしない
// - エージェントを表示: nav_agent の半径の輪(状態の色)・残りの経路・速度の矢印(nav::draw_nav_agents())と、障害物の形
// - プレイしている間は、ゲームの NavMesh(runtime_mesh。障害物の穴を含む)を表示し、経路を試す
// - 使えるのは、ゲームが app::nav_module を使うとき(nav のコンポーネントが登録されている)だけ

#include "ne/asset/asset_database.h"
#include "ne/editor/selection.h"
#include "ne/core/result.h"
#include "ne/nav/nav_builder.h"
#include "ne/nav/nav_query.h"
#include "ne/scene/component_registry.h"

#include "scene_viewport.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::editor
{
    struct nav_tool_desc
    {
        entt::registry& registry;
        const scene::component_registry& components;
        const asset::asset_database* assets = nullptr;   // メッシュのコライダーを読む
        job::scheduler& jobs;
        std::filesystem::path source_root;                // 元のアセットのフォルダ(.nnav をこの中に書く)
        std::function<void( std::string_view )> cook;     // 元ファイル(source_root からの相対)の変換を頼む
        const selection* selected = nullptr;               // 経路を試すとき、選んでいるエージェントの目的地にする
        std::function<const nav::nav_mesh*()> runtime_mesh;   // プレイしている間のゲームの NavMesh(無ければ nullptr)
    };

    struct nav_bake_report
    {
        std::filesystem::path file;          // 書いた .nnav
        nav::build_stats stats;
        std::vector<std::string> warnings;   // 読めなかったメッシュのコライダーなど
    };

    class nav_tool final : public viewport_tool
    {
    public:
        explicit nav_tool( nav_tool_desc desc );
        ~nav_tool() override;
        nav_tool( nav_tool&& ) = delete;
        nav_tool& operator=( nav_tool&& ) = delete;

        bool available() const;
        result<nav_bake_report> bake( const std::filesystem::path& scene_file );
        void assets_cooked( std::span<const asset::asset_entry> cooked );

        bool shown() const noexcept { return m_shown; }
        void set_shown( bool on ) noexcept { m_shown = on; }
        bool agents_shown() const noexcept { return m_agents_shown; }
        void set_agents_shown( bool on ) noexcept { m_agents_shown = on; }
        bool testing_path() const noexcept { return m_testing; }
        void set_testing_path( bool test_running );
        const nav::nav_path& path() const noexcept { return m_path; }   // 調べる用

        bool update( const platform::input_state& input, const ui::world_camera& camera, bool pointer ) override;
        void draw( scene::debug_draw& lines ) override;

    private:
        const nav::nav_mesh* mesh() const;   // 焼いたもの。無ければシーンの baked(読み終えていれば)
        entt::entity settings_entity() const;
        void find_path();

        nav_tool_desc m_desc;
        std::optional<nav::nav_mesh> m_baked;
        guid m_pending;   // 変換を待っている .nnav
        bool m_shown = false;
        bool m_agents_shown = false;
        bool m_testing = false;
        std::optional<glm::vec3> m_from;
        std::optional<glm::vec3> m_to;
        nav::nav_path m_path;
    };
}
