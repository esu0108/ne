#pragma once

// ランタイム設定(runtime.nrs。ne/asset/runtime_settings_file.h)を editor_document として開く(ランタイム設定のワークスペースのタブ)。
//
// - 項目ごとの行(ラベル・アセットのフィールド asset_slot・その元ファイルを持ち場のワークスペースで開く「開く」(take_link()))。
//   「レンダーパイプライン」(.nrp。空なら標準のパイプライン)と「入力の割り当て」(.ninput。空なら無し)
// - 直すとファイルの中身を書き直す(serialize_runtime_settings())。元に戻せ、保存でファイルに書いて変換を頼み、ランタイム設定
//   (editor_runtime_settings)を読み直す(ほかのワークスペースのパネルのパイプラインが替わる)。ファイルが無ければ空で開き、保存で作る
// - 外で書き換えたら(パイプラインのタブの「ゲームで使う」など)読み直す(直していない間だけ)。未保存の間は editor_runtime_settings に
//   知らせる(「ゲームで使う」は押せない)
// - 書き間違いのあるファイルは理由を出す(直すと書き直して直る)。格納先は決まっているので動かせない

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include "asset_slot.h"
#include "editor_runtime_settings.h"
#include "shared_style_sheet.h"
#include "text_file_document.h"
#include "watched_file.h"

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ne::editor
{
    struct runtime_settings_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;                    // runtime.nrs
        editor_runtime_settings& runtime;
        const asset_services* assets = nullptr;        // フィールドの一覧と名前
        cook_request saved;                            // 保存した(エディタが変換し直す)
    };

    class runtime_settings_document final : public text_file_document
    {
    public:
        explicit runtime_settings_document( runtime_settings_document_desc desc );
        ~runtime_settings_document() override;
        runtime_settings_document( runtime_settings_document&& ) = delete;
        runtime_settings_document& operator=( runtime_settings_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string file_name() const override;
        bool can_save() const override { return modified() || !on_disk(); }   // 無ければ保存で作る
        std::string status() const override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool can_move_file() const override { return false; }
        std::optional<document_link> take_link() override { return std::exchange( m_link, std::nullopt ); }

        // 項目(行の並び)
        enum class item : u8
        {
            pipeline,
            input,
        };

        // 調べる・テスト用
        const asset::runtime_settings& settings() const noexcept { return m_settings; }
        bool valid() const noexcept { return m_problem.empty(); }
        asset_slot& slot( item i ) noexcept { return *m_rows[ static_cast<std::size_t>( i ) ].slot; }
        ui::node open_button( item i ) const noexcept { return m_rows[ static_cast<std::size_t>( i ) ].open; }
        ui::node problem_text() const noexcept { return m_problem_text; }

        void set( item i, const guid& id );   // 直す(フィールドと同じ。元に戻せる)

    private:
        struct row
        {
            std::string_view asset_type;            // フィールドの一覧と、開くワークスペース
            guid asset::runtime_settings::*member;  // 設定のどの値か
            std::string_view undo_name;             // 元に戻すときの名前(文字の表のキー)
            std::unique_ptr<asset_slot> slot;
            ui::node open;
        };

        void text_changed() override;
        bool read_failed( std::string_view reason ) override;
        void after_save() override;
        void refresh_names();   // フィールドの名前と「開く」

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        editor_runtime_settings& m_runtime;
        const asset_services* m_assets;
        std::vector<std::string> m_panels;
        asset::runtime_settings m_settings;   // 文字を読んだもの(読めなければ前の値)
        std::string m_problem;                // 読めない理由(読めれば空)
        poll_timer m_names_poll;              // フィールドの名前を見直す
        shared_style_sheet m_sheet;
        ui::node m_column;
        std::array<row, 2> m_rows;
        ui::node m_problem_text;
        std::optional<document_link> m_link;
    };
}
