#pragma once

// エディタのタブで開ける対象の種類(document_manager::add_kind())をまとめて登録する(document_support::add_kinds() が使う)。
//
// - マテリアル(.nmat。種類 material): material_document。マテリアルのワークスペースのアセットの上。確認の球も描く
// - レンダーパイプライン(.nrp。種類 render_pipeline): pipeline_document。ゲームのパネルの左に開く(レンダーパイプラインの
//   ワークスペースで開く。editor_app が先に切り替える)。「ゲームで使う」はランタイム設定(runtime)に書く
// - UI(.nui。種類 ui)とスタイルシート(.nss。種類 style): 同じタブの並びに、UI のワークスペースのアセットの上。
// - 文字の表(.ntxt。種類 strings): strings_document(ローカライズ)。フォルダごとに 1 つのタブ。ローカライズのワークスペースの
//   アセットの上
// - 音(.wav・.flac・.mp3・.ogg。種類 sound): sound_document。オーディオのワークスペースのアセットの上(試聴は audio)
// - ランタイム設定(runtime.nrs。種類 runtime_settings): runtime_settings_document。ランタイム設定のワークスペースのアセットの上
// - モデル(.gltf・.glb・.fbx。種類 model): mesh_document。モデルのワークスペースのアセットの上(3D は meshes と preview_targets)
// - 入力の割り当て(.ninput。種類 input): input_document。入力のワークスペースのゲームのパネルの右(プレイしながら値を見る)
//
// open_workspace_files(): ワークスペースに入ったときに開く既定のファイル(ランタイム設定のパイプライン・ゲームの UI・文字の表)
// 種類ごとに開くワークスペースも決める(document_placement::workspace。editor_app が document_manager::workspace_of() で引き、
// 切り替えてから開く)

#include "audio_preview.h"
#include "document_manager.h"
#include "editor_runtime_settings.h"
#include "pipeline_preview.h"
#include "strings_drafts.h"
#include "strings_usage.h"
#include "view_target_pool.h"

#include "ne/asset/asset_database.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"

#include <filesystem>
#include <functional>
#include <string_view>

namespace ne::job
{
    class scheduler;
}

namespace ne::editor
{
    struct document_kinds_context
    {
        pipeline_preview& preview;
        editor_runtime_settings* runtime = nullptr;             // ランタイム設定(パイプラインのタブの「ゲームで使う」とランタイム設定のタブ)
        const asset_services* services = nullptr;               // アセットの一覧(asset_services。ランタイム設定・マテリアルのテクスチャのフィールド)
        const asset::asset_database* assets = nullptr;          // マテリアルのテクスチャの一覧
        cook_request saved;   // 変換が要るもの(マテリアル)を保存した(エディタが変換し直す)
        view_target_pool* preview_targets = nullptr;   // マテリアルの確認の球の描く先(両方あれば描く)
        render::texture_assets* textures = nullptr;
        render::material_assets* materials = nullptr;   // マテリアルの直した値をすぐシーンに見せる
        render::mesh_assets* meshes = nullptr;          // メッシュのタブの 3D
        job::scheduler* jobs = nullptr;                 // UI のプレビューの @font-face を読む
        const std::vector<std::string>* languages = nullptr;   // ゲームが対応する言語(UI のプレビューの言語と文字の表)
        std::filesystem::path strings_folder;                   // 元の assets/strings(.ntxt)
        strings_drafts* drafts = nullptr;                       // ローカライズの保存していない文字(UI のプレビューが読む)
        strings_usage* usage = nullptr;                         // プロジェクトでのキーの使われ方(ローカライズ)
        audio_preview* audio = nullptr;                         // 音の試聴(無ければ試聴しない)
    };

    void add_document_kinds( document_manager& documents, document_kinds_context context );

    // ワークスペースが開く既定のファイル(editor_app が持つ。ファイルが動けば editor_workspace が書き換える)
    struct workspace_files
    {
        std::filesystem::path pipeline;          // ランタイム設定のパイプライン(空なら開かない)
        const std::filesystem::path& ui;         // ゲームの UI(.nui。空なら開かない)
        std::filesystem::path strings = {};      // ゲームの assets/strings(空なら開かない)
        std::filesystem::path runtime = {};      // runtime.nrs(空なら開かない。ファイルが無くても開く: 保存で作る)
    };

    // ワークスペースに入った: そのワークスペースのタブを何も開いていなければ、既定のファイルを開いて選ぶ。閉じても入り直せばまた開く
    // - レンダーパイプライン: ランタイム設定のパイプライン
    // - UI: ゲームの UI と、その <stylesheet> の .nss(.nss のタブがあれば .nss は開かない)。.nui を選ぶ。
    //   ほかの .nui を開いているとき、UI のファイルが無いときは何もしない
    // - ローカライズ: ゲームの文字の表(フォルダが無くても開く。保存で作る)
    // - ランタイム設定: runtime.nrs(ファイルが無くても開く。保存で作る)
    // 開けないものはログに出る
    void open_workspace_files( document_manager& documents, std::string_view workspace, const workspace_files& files );
}
