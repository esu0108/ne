#pragma once

// シーンのファイル(scene_tab が使う): 開く・保存・元に戻す(読み直す)と、ステータスバーの文。プレイしている間は保存も読み直しもできない。
// 閉じる前の確認とウィンドウの題は document_manager が受け持つ。

#include "ne/core/result.h"
#include "ne/editor/selection.h"
#include "ne/editor/text_catalog.h"
#include "ne/scene/component_registry.h"

#include "scene_document.h"
#include "undo_history.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <utility>
#include <functional>
#include <string>

namespace ne::editor
{
    struct scene_session_desc
    {
        entt::registry& registry;
        const scene::component_registry& components;
        const text_catalog& texts;
        undo_history& history;
        std::filesystem::path file;   // 空なら保存できない
        std::function<void()> clear_scene;   // シーンを空にする(runtime::clear_scene()。空なら registry.clear())
        bool wanted = false;          // ゲームがシーンのファイルを使う(保存先が無ければステータスバーに出す)
    };

    class scene_session final : non_copyable
    {
    public:
        explicit scene_session( scene_session_desc desc );
        scene_session( scene_session&& ) = delete;
        scene_session& operator=( scene_session&& ) = delete;

        // ファイルがあれば読み、無ければ build で作る(空なら作らない)。元に戻すの記録はここから
        result<void> open( const std::function<result<void>()>& build );

        const std::filesystem::path& file() const noexcept { return m_document.file(); }
        void set_file( std::filesystem::path file_path ) noexcept { m_document.set_file( std::move( file_path ) ); }
        bool can_save( bool playing ) const noexcept { return m_document.can_save() && !playing; }
        bool can_revert( bool playing ) const { return m_document.exists() && !playing; }
        result<void> save( bool playing );   // 結果のログとステータスバーは document_manager::save() が出す
        void revert( bool playing, selection& selected );

        bool modified() const noexcept { return m_document.can_save() && m_document.modified(); }
        void check_now() { m_document.check_now(); }   // 待たずに比べる(閉じる前)

        // 毎フレーム: 変更を比べ(プレイしている間は比べない)、文を進める
        void update( float delta_time, bool playing );
        std::string status() const;

    private:
        entt::registry& m_registry;
        const text_catalog& m_texts;
        undo_history& m_history;
        scene_document m_document;
        bool m_wanted;
    };
}
