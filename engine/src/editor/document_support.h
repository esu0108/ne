#pragma once

// タブで開く対象の種類(document_kinds.h)が分け合うもの(editor_app.cpp が持つ): 編集しているパイプラインのプレビュー・
// マテリアルの確認の描く先・ゲームが対応する言語・ローカライズの下書きと文字の使われ方・音の試聴。
//
// - add_kinds() で種類を document_manager に登録する(種類はここにあるものを指して持つ)
// - 開いている対象より長く生かす(エディタが document_manager より先に作る)

#include "ne/app/runtime.h"

#include "audio_preview.h"
#include "document_manager.h"
#include "editor_project.h"
#include "editor_runtime_settings.h"
#include "pipeline_preview.h"
#include "strings_drafts.h"
#include "strings_usage.h"
#include "view_target_pool.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ne::editor
{
    struct document_support_desc
    {
        app::runtime& rt;
        const editor_project& project;
        const text_catalog& texts;
        std::string game_pipeline;            // ゲームのパイプラインの定義(runtime_desc::pipeline。ランタイム設定のもの)
        std::vector<std::string> languages;   // ゲームが対応する言語(最初が頼りの言語)
        audio::audio_device& audio_output;    // 音の試聴が使うデバイス(エディタが作り、プレイするシーンの app::audio_module と分け合う)
        float preview_volume = 1.0f;          // 音の試聴の音量とミュート(ユーザー設定。変えたら書き戻す)
        bool preview_muted = false;
    };

    class document_support final : non_copyable
    {
    public:
        explicit document_support( document_support_desc desc );

        pipeline_preview& preview() noexcept { return m_preview; }
        editor_runtime_settings& runtime_settings() noexcept { return m_runtime; }
        // アセットの一覧(asset_services)をつなぐ(アセットのパネルを作った後。ランタイム設定とタブが使う)
        void connect( asset_services asset_access );
        const asset_services& services() const noexcept { return m_asset_services; }   // つなぐ前から指してよい(後でつながる)
        // 毎フレーム(preview の exchange() の前): ランタイム設定が替わったら、ほかのワークスペースのパネルのパイプラインを替える
        void update();
        view_target_pool& preview_targets() noexcept { return m_preview_targets; }
        audio_preview& audio() noexcept { return m_audio; }
        std::filesystem::path strings_folder() const;   // ゲームの文字の表(元の assets/strings。元のアセットのフォルダが分からなければ空)

        // saved: 変換が要るもの(マテリアル)を保存した
        void add_kinds( document_manager& documents, cook_request saved );

    private:
        app::runtime& m_rt;
        const editor_project& m_project;
        asset_services m_asset_services;          // アセットの一覧(connect() まで空。m_runtime より先)
        pipeline_preview m_preview;               // 編集しているパイプラインをパネルに映す
        editor_runtime_settings m_runtime;        // ランタイム設定(ほかのワークスペースのパネルのパイプライン)
        u64 m_runtime_revision = 0;               // preview の base に映したランタイム設定
        std::vector<std::string> m_languages;     // ゲームが対応する言語(UI のプレビュー)
        strings_drafts m_strings_drafts;          // ローカライズのタブの保存していない文字(UI のプレビューが読む)
        strings_usage m_strings_usage;            // プロジェクトでの文字の表のキーの使われ方(ローカライズのタブが見えている間だけ見直す)
        view_target_pool m_preview_targets;       // マテリアルの確認の球の描く先
        audio_preview m_audio;                    // 音のタブの試聴
    };
}
