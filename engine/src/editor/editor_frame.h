#pragma once

// エディタの 1 フレームの共通の情報(editor_app.cpp が作り、パネルの process() に渡す)
//
// - raw はウィンドウの入力そのまま、input は外枠のレイヤーの入力(UI が受けるもの)
// - drag はフレームの始めにコピーした「ドラッグしているもの」(アセットのパネルのアセット、ヒエラルキーの行)。離したフレームも
//   まだ持っている。パネルを呼ぶ順序で見えるものが変わらないように、パネルは自分以外のドラッグをここから読む

#include "ne/asset/asset_database.h"
#include "ne/asset/source_types.h"
#include "ne/editor/selection.h"
#include "ne/platform/input.h"
#include "ne/scene/scene_file.h"

#include <entt/entity/entity.hpp>

#include <span>

namespace ne::editor
{
    struct drag_payload
    {
        const asset::asset_entry* asset = nullptr;   // アセットのパネルから
        entt::entity entity = entt::null;            // ヒエラルキーから

        bool empty() const noexcept { return asset == nullptr && entity == entt::null; }
    };

    struct editor_frame
    {
        const platform::input_state& raw;
        const platform::input_state& input;
        float delta_time = 0.0f;
        selection& selected;
        drag_payload drag;
        std::span<const platform::gamepad_state> gamepads;          // ゲームパッドそのまま
        const platform::input_state* game_input = nullptr;          // ゲームに渡した入力(プレイしていてゲームのパネルが受けている間。前のフレーム)
        std::span<const platform::gamepad_state> game_gamepads;     // ゲームに渡したゲームパッド
    };

    // プレハブ(シーンのファイル)
    inline bool is_prefab( const asset::asset_entry* entry ) noexcept
    {
        return entry != nullptr && entry->type == scene::scene_document::asset_type;
    }

    // モデルの元ファイル(.gltf・.glb・.fbx。子アセットは除く)。開くとモデルのタブ、シーンには 1 つのメッシュとして置く
    inline bool is_model( const asset::asset_entry* entry )
    {
        return entry != nullptr && entry->source.find( '#' ) == std::string::npos && asset::source_type_of( entry->source ) == "model";
    }

    // タブを開くときの種類(document_manager::add_kind() の種類): モデルは "model"、ほかはインデックスの種類
    inline std::string_view document_kind_of( const asset::asset_entry& entry )
    {
        return is_model( &entry ) ? std::string_view( "model" ) : std::string_view( entry.type );
    }
}
