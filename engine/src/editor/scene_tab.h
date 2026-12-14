#pragma once

// シーンを editor_document として包む(editor_documents が 1 つ持ち、document_manager に attach() する)。
//
// - 持つもの: シーンのファイル(scene_session)、元に戻す(undo_history)、ヒエラルキーとインスペクタのパネルの中身
//   (いつもシーンのもの)。タブはシーンとゲームのパネル(editor_shell が作る)
// - プレイしている間(playing())は保存・読み直し・元に戻すができない(記録は start / stop で play_controller が止めて付け替える)
// - 元に戻す・やり直すと、戻したエンティティを選ぶ

#include "ne/editor/selection.h"
#include "ne/scene/component_registry.h"

#include "editor_document.h"
#include "hierarchy_panel.h"
#include "inspector_panel.h"
#include "scene_session.h"
#include "undo_history.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ne::asset
{
    class asset_database;
}

namespace ne::editor
{
    struct scene_tab_desc
    {
        const document_host& host;   // view は使わない
        ui::node outline;            // ヒエラルキーのパネルの中身
        ui::node properties;         // インスペクタのパネルの中身
        entt::registry& registry;
        const scene::component_registry& components;
        const asset_services* assets = nullptr;
        selection& selected;
        std::function<bool()> playing;
        std::vector<std::string> panels;   // シーンとゲームのパネルの名前
        std::filesystem::path file;        // 空なら保存できない
        std::function<void()> clear_scene;   // シーンを空にする(runtime::clear_scene()。空なら registry.clear())
        bool wanted = false;               // ゲームがシーンのファイルを使う(保存先が無ければステータスバーに出す)
    };

    class scene_tab final : public editor_document
    {
    public:
        explicit scene_tab( scene_tab_desc desc );
        scene_tab( scene_tab&& ) = delete;
        scene_tab& operator=( scene_tab&& ) = delete;

        // ファイルがあれば読み、無ければ build で作る(空なら作らない)。元に戻すの記録はここから
        result<void> open( const std::function<result<void>()>& build ) { return m_session.open( build ); }

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        std::string file_name() const override;
        const std::filesystem::path& file() const noexcept override { return m_session.file(); }
        bool can_move_file() const override { return !m_playing(); }   // プレイしている間はプレイする前の状態と食い違わないように
        void file_moved( const std::filesystem::path& to ) override { m_session.set_file( to ); }
        bool modified() const override { return m_session.modified(); }
        void check_modified() override { m_session.check_now(); }
        bool can_save() const override { return m_session.can_save( m_playing() ); }
        result<void> save() override { return m_session.save( m_playing() ); }
        bool can_revert() const override { return m_session.can_revert( m_playing() ); }
        void revert() override { m_session.revert( m_playing(), m_selected ); }
        std::string status() const override { return m_session.status(); }
        edit_history& history() override { return m_edits; }
        void update( float delta_time ) override { m_session.update( delta_time, m_playing() ); }
        void process( const editor_frame& frame ) override;
        bool typing() const override { return m_hierarchy.typing() || m_inspector.typing(); }
        bool interacting() const override { return m_inspector.interacting(); }

        hierarchy_panel& hierarchy() noexcept { return m_hierarchy; }
        const hierarchy_panel& hierarchy() const noexcept { return m_hierarchy; }
        inspector_panel& inspector() noexcept { return m_inspector; }
        undo_history& undo() noexcept { return m_history; }   // 再生の始めと終わり(記録を止める・付け替える)

    private:
        // シーンの元に戻すを edit_history の形に(名前は操作の種類から。戻したら選ぶ)
        class scene_edits final : public edit_history
        {
        public:
            explicit scene_edits( scene_tab& owner ) : m_owner( owner ) {}
            void update( bool busy ) override { m_owner.m_history.update( busy ); }
            void commit() override { m_owner.m_history.commit(); }
            bool can_undo() const override { return !m_owner.m_playing() && m_owner.m_history.can_undo(); }
            bool can_redo() const override { return !m_owner.m_playing() && m_owner.m_history.can_redo(); }
            std::string undo_name() const override;
            std::string redo_name() const override;
            void undo() override;
            void redo() override;

        private:
            scene_tab& m_owner;
        };

        std::string operation_name( const undo_operation& operation ) const;

        const text_catalog& m_texts;
        selection& m_selected;
        std::function<bool()> m_playing;
        std::vector<std::string> m_panels;
        hierarchy_panel m_hierarchy;
        inspector_panel m_inspector;
        undo_history m_history;
        scene_session m_session;
        scene_edits m_edits;
    };
}
