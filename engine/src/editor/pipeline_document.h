#pragma once

// レンダーパイプラインの定義(.nrp)を editor_document として編集する(document_manager が開く)。
//
// レンダーパイプラインのワークスペースのタブに開く。上に帯(「ゲームで使う」)、その下を 2 つの列に分ける(ui::split_view。間の線を
// ドラッグして幅を変える):
// - 左の列: pipeline_outline(フェーズと機能。足す・並べ替え・外す)
// - 右の列: pipeline_properties(選んだ機能の id・種類・フェーズ・パラメータ)
// - GPU プロファイラ(下のパネル): profile_source としてレポートと時間を出し、測る・機能を選ぶの頼みを受ける(pipeline_workspace が結ぶ)
// 列は頼みを返すだけで、定義(pipeline_model)を変えるのはこのクラス。
//
// - 映す: 選んでいる対象になったら pipeline_preview の券で、シーンとゲームのパネルにこの定義を映す。パラメータは作り直さずに渡し、
//   ほかの変更は作り直す。選ばなくなったら(ほかのタブ・ほかのワークスペース)・閉じたら映すのをやめる(ランタイム設定のパイプラインに
//   戻る)。レポートは選んだとき・変えたときだけ頼む(描かずに返る)
// - ゲームで使う: 帯のボタンでこの .nrp をランタイム設定に書く(editor_runtime_settings。元に戻せる)。設定のものは題にマークを付け、
//   ボタンは押せない。ランタイム設定のタブに未保存の変更があれば押せない(上書きしない。理由を横に出す)
// - GPU 時間: 選んだとき・作り直したとき・パラメータを変えて 0.5 秒止まったときに測る(描画スレッドがゲームのパネルを続けて描き、
//   中央値のフレームを返す)。プロファイラの「GPU 時間の再計測」でも測る。作り直したら届くまで未計測
// - パラメータの値: 機能の説明(render::feature_info)を手元に持ち、値を書いたらすぐ手元も書き換える。レポートが届いたらレポートで
//   置き換えるが、そのレポートを頼んだ後に書いた値は手元のまま(古いレポートが新しい値を戻さない)
// - 元に戻す: 定義の文字の前と後(snapshot_history)。数のフィールドのドラッグと入力の間はまとめる
// - 保存: file に書く。ランタイム設定のものなら preview の base にする
// - 機能の種類は描画スレッドに登録してあるもの(レポートで届く)。エディタだけの種類(is_editor_feature_type())は足せない

#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/split_view.h"
#include "ne/ui/style_sheet.h"

#include "edit_history.h"
#include "editor_document.h"
#include "editor_runtime_settings.h"
#include "pipeline_model.h"
#include "pipeline_outline.h"
#include "pipeline_preview.h"
#include "pipeline_properties.h"
#include "shared_style_sheet.h"

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ne::editor
{
    struct pipeline_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
        std::string text;             // 初めの定義
        pipeline_preview& preview;
        editor_runtime_settings* runtime = nullptr;   // ランタイム設定(無ければ「ゲームで使う」は無し)
    };

    class pipeline_document final : public file_document, private profile_source
    {
    public:

        explicit pipeline_document( pipeline_document_desc desc );
        ~pipeline_document() override;
        pipeline_document( pipeline_document&& ) = delete;
        pipeline_document& operator=( pipeline_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        std::string file_name() const override;
        bool modified() const override { return m_history.modified(); }
        bool can_save() const override { return true; }
        result<void> save() override;
        bool can_revert() const override;
        void revert() override;
        std::string status() const override;
        edit_history& history() override { return m_history; }
        void set_active( bool active ) override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override { return m_properties.typing(); }
        bool interacting() const override { return m_properties.typing() || m_properties.interacting(); }
        profile_source* profile() noexcept override { return this; }
        void assets_cooked( std::span<const asset::asset_entry> cooked ) override;

        // 調べる・テスト用
        pipeline_model& model() noexcept { return m_model; }
        const std::string& selected() const noexcept { return m_selected; }
        void select( std::string_view id );
        pipeline_outline& outline() noexcept { return m_outline; }
        pipeline_properties& properties() noexcept { return m_properties; }
        ui::split_view& columns() noexcept { return m_split; }
        ui::node use_button() const noexcept { return m_use_button; }
        bool in_use() const noexcept;   // ランタイム設定のパイプライン
        const render::feature_info* described( std::string_view id ) const noexcept;   // 手元の機能の説明(種類が定義と同じもの)

    private:
        void apply( const outline_request& request );
        void apply( const properties_request& request );
        void edit_structure( std::string_view undo_key, std::string_view argument = {} );   // 定義を変えた: 作り直して映す
        void edit_parameter( std::string_view id, std::string_view name, const std::string& value );
        void restore( std::string_view text );
        void take_report();
        std::vector<render::feature_type_info> addable_types() const;
        void show_message( std::string message );
        void changed_profile() noexcept;   // レポートか時間が変わった(profile_revision() を進める)
        void use_for_game();
        void show_use();   // 帯のボタンとタブの題(ランタイム設定が替わったら)

        // profile_source
        const app::pipeline_report* profile_report() const noexcept override { return m_preview.report(); }
        const std::vector<render::rg_pass_timing>* profile_timings() const noexcept override { return m_timings ? &*m_timings : nullptr; }
        u64 profile_revision() const noexcept override { return m_profile_revision; }
        bool profile_measuring() const noexcept override { return m_preview.measuring(); }
        std::string_view profile_feature() const noexcept override { return m_selected; }
        void request_measure() override { m_preview.measure(); }
        void select_feature( std::string_view id ) override { select( id ); }

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        std::vector<std::string> m_panels;
        editor_runtime_settings* m_runtime;
        std::optional<guid> m_id;              // この .nrp の GUID(メタファイル。無ければ変換し終えたら読み直す)
        u64 m_runtime_revision = 0;            // 帯に映したランタイム設定
        pipeline_preview::client m_preview;   // 映す券(壊れたらランタイム設定のパイプラインに戻る)
        shared_style_sheet m_sheet;
        ui::node m_bar;
        ui::node m_use_button;
        ui::node m_use_label;
        ui::node m_use_note;           // 押せない理由(ランタイム設定のタブに未保存の変更)
        bool m_use_blocked = false;
        pipeline_model m_model;
        snapshot_history m_history;
        ui::split_view m_split;   // 2 つの列(タブの中身)
        pipeline_outline m_outline;
        pipeline_properties m_properties;
        std::string m_selected;
        std::string m_message;
        float m_message_time = 0.0f;
        static constexpr float measure_delay = 0.5f;   // パラメータを変えてから測り直すまで(秒。変え続けている間は待つ)
        float m_measure_delay = 0.0f;
        u64 m_profile_revision = 0;
        u64 m_report_revision = 0;
        std::optional<std::vector<render::rg_pass_timing>> m_timings;   // 測った GPU 時間(作り直したら消す)
        std::vector<render::feature_info> m_features;                       // 手元の機能の説明(レポートと、書いた値)
        std::map<std::pair<std::string, std::string>, u64> m_written;        // 値を書いたパケット(機能, パラメータ)
        std::vector<render::feature_type_info> m_types;                     // 足せる種類と置けるフェーズ(レポートから。名前の順)
    };
}
