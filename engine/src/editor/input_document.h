#pragma once

// 入力の割り当てのファイル(.ninput)を editor_document として開く(入力のワークスペースのゲームのパネルの右のタブ)。
//
// タブの中を 2 つの列に分ける(ui::split_view):
// - 左の列: アクションの一覧(名前と割り当ての数。押すと選ぶ、右クリックで名前を変える・消す)。一番下のフィールドに名前を書いて Enter で足す
//   (割り当てを足すまではファイルに書かない)
// - 右の列: 選んだアクション。名前のフィールド(変えるとそのアクションの行を全部書き換える)、割り当ての行(入力のフィールド・向き・scale・×)、
//   「押して割り当てる」(次に押したキー・マウスのボタン・ゲームパッドのボタン、倒したスティック、引いたトリガー。Esc でやめる)、
//   入力の名前を書いて足すフィールド、今の値(プレイしていてゲームのパネルが入力を受けている間。ゲームに渡した入力から同じ割り当てで計算する)
// 直すと文字の変えた所だけを書き換える(ninput_source)。元に戻せ、保存でファイルに書く。外で書き換えたら読み直す(直していない間だけ)。
// 読めない行は警告の色で出す

#include "ne/app/game_input.h"
#include "ne/platform/input_map.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/split_view.h"
#include "ne/ui/text_field.h"

#include "field_commit.h"
#include "ninput_source.h"
#include "shared_style_sheet.h"
#include "text_file_document.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    using app::input_asset_type;

    struct input_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
    };

    class input_document final : public text_file_document
    {
    public:
        explicit input_document( input_document_desc desc );
        ~input_document() override;
        input_document( input_document&& ) = delete;
        input_document& operator=( input_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string file_name() const override;
        std::string status() const override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        const ninput_source& source() const noexcept { return m_source; }
        std::vector<std::string> actions() const;   // ファイルのものと、足したがまだ割り当ての無いもの
        const std::string& selected() const noexcept { return m_selected; }
        void select( std::string_view action );
        ui::node action_row( std::string_view action ) const noexcept;
        ui::text_field& new_action() noexcept { return *m_new_action; }
        ui::text_field* name_field() noexcept { return m_name.get(); }
        std::size_t binding_count() const noexcept { return m_rows.size(); }
        ui::text_field& binding_source( std::size_t row ) noexcept { return *m_rows[ row ].source; }
        ui::node binding_direction( std::size_t row ) const noexcept { return m_rows[ row ].direction; }
        ui::node binding_remove( std::size_t row ) const noexcept { return m_rows[ row ].remove; }
        ui::node binding_row( std::size_t row ) const noexcept { return m_rows[ row ].box; }
        ui::node capture_button() const noexcept { return m_capture; }
        bool capturing() const noexcept { return m_capturing; }
        ui::text_field* add_field() noexcept { return m_add.get(); }
        ui::node live_text() const noexcept { return m_live_text; }
        ui::context_menu& menu() noexcept { return m_menu; }

        // 直す(テストとメニューが使う)
        void add_binding( std::string_view input );   // 選んだアクションに足す
        void rename( std::string_view from, std::string_view to );
        void remove_action( std::string_view action );

    private:
        struct row_entry
        {
            u32 line = 0;   // ninput_source::lines の番号
            ui::node box;
            std::unique_ptr<ui::text_field> source;
            std::string source_original;
            field_commit source_commit;
            ui::node direction;
            std::unique_ptr<ui::text_field> scale;
            std::string scale_original;
            field_commit scale_commit;
            ui::node remove;
        };
        enum class menu_kind : u8
        {
            none,
            action,
            direction,
        };

        void text_changed() override;
        void rebuild_list();
        void rebuild_detail();
        void open_direction_menu( std::size_t row );
        void handle_menu();
        void process_capture( const editor_frame& frame );
        bool process_fields();   // 決めて書き換えたら true
        void refresh_live( const editor_frame& frame );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        std::vector<std::string> m_panels;
        ninput_source m_source;
        shared_style_sheet m_sheet;
        ui::split_view m_split;
        ui::node m_list;
        std::unique_ptr<ui::text_field> m_new_action;
        ui::node m_detail;
        std::unique_ptr<ui::text_field> m_name;
        std::string m_name_original;
        field_commit m_name_commit;   // Enter か外を押すと決める
        std::vector<row_entry> m_rows;
        ui::node m_capture;
        std::unique_ptr<ui::text_field> m_add;
        ui::node m_live_text;
        std::vector<std::pair<std::string, ui::node>> m_action_rows;
        std::vector<std::string> m_pending;   // 足したが割り当ての無いアクション
        std::string m_selected;
        bool m_capturing = false;
        bool m_detail_dirty = false;
        bool m_refocus_add = false;
        platform::input_actions m_live;
        ui::context_menu m_menu;
        menu_kind m_menu_kind = menu_kind::none;
        std::string m_menu_action;
        std::size_t m_menu_row = 0;
    };
}
