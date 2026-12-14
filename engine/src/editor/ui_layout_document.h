#pragma once

// UI のファイル(.nui)を editor_document として開く(document_manager が開く。UI のワークスペースのタブ)。
//
// タブの中を 3 つの列に分ける(ui::split_view):
// - 左の列: ウィジェットの帯と要素の木(nui_tree_view)。押す・ドラッグ・テクスチャを落とすと直し方を返すので、ここで .nui を書き換える。
//   右クリックで子を足す・複製・消す
// - 真ん中の列: 上にツールの列(解像度・UI の倍率・言語・状態。押すとメニュー)、プレビュー(ui_preview。押すとその要素を選ぶ)。
//   状態は選んだ要素に :hover・:pressed・:focus を付けて見る
// - 右の列: インスペクタ(nui_inspector。要素のフィールド・合う規則・計算した大きさ。直し方を返すので、ここで書き換える)
// 直すと .nui と <stylesheet> の .nss の文字を書き換え(変えた所だけ。nui_source・nss_source)、すぐプレビューに効く。
// 元に戻せ、保存で書く。要素の木を直せるのは .nui に書き間違いが無いときだけ(ui_preview::editable())。
// ファイルを外で書き換えたら読み直す(直していない間だけ。選んだ要素は同じ番号なら残す)
// プレビューの選んだ要素の右・下・右下のつまみを引くと幅・高さ(Alt で padding、Ctrl で margin、Shift で 8px ごと)。
// position: absolute の要素は 4 つの辺と角で位置も、枠の中を引くと動かす(動き出すまでは選ぶクリック)。
// 書く先はその項目を今決めているもの(style 属性 → 一番強い規則 → 無ければ style 属性に足す)。引いている間はプレビューにだけ効かせ、
// 離して 1 つの元に戻すにする。Esc で引く前に戻す
// 訳(インスペクタの翻訳のカードの行・木の下の「訳の無いキー」)を押すと、ローカライズのワークスペースのタブでそのキーを直す(take_link())

#include "ne/ui/context_menu.h"
#include "ne/ui/split_view.h"
#include "ne/ui/text_field.h"

#include "edit_history.h"
#include "nui_inspector.h"
#include "editor_document.h"
#include "nui_tree_view.h"
#include "shared_style_sheet.h"
#include "ui_preview.h"
#include "ui_resize_session.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ne::editor
{
    inline constexpr std::string_view ui_asset_type = "ui";   // .nui(ne_cook の種類)

    struct ui_layout_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
        ui_preview_sources sources;   // <image src> の画像と @font-face のフォント(無ければ出さない)
    };

    class ui_layout_document final : public file_document
    {
    public:
        explicit ui_layout_document( ui_layout_document_desc desc );
        ~ui_layout_document() override;
        ui_layout_document( ui_layout_document&& ) = delete;
        ui_layout_document& operator=( ui_layout_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        void references_moved( const std::filesystem::path& source_root, const asset_moves& moves ) override;
        std::string file_name() const override;
        bool modified() const override { return m_preview.modified(); }
        bool can_save() const override { return m_preview.modified(); }
        result<void> save() override;
        bool can_revert() const override { return true; }
        void revert() override;   // ファイルから読み直す
        std::string status() const override;
        edit_history& history() override { return m_history; }
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;
        bool interacting() const override;   // 規則の数・色をドラッグしている(元に戻すを 1 つにまとめる)
        std::optional<document_link> take_link() override { return std::exchange( m_link, std::nullopt ); }

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        ui_preview& preview() noexcept { return m_preview; }
        std::optional<u32> selected() const noexcept { return m_preview.selected(); }
        void select( std::optional<u32> element );
        ui::node resolution_button() const noexcept { return m_resolution; }
        ui::node language_button() const noexcept { return m_language; }
        ui::node state_button() const noexcept { return m_state; }
        const nui_tree_view& tree() const noexcept { return m_tree; }
        nui_inspector& inspector() noexcept { return m_inspector; }

        // 要素の木を直す(ウィジェットの帯・キー・右クリックのメニュー・ドラッグが使う)。直したら選んで true、直せなければ何もせず false
        bool add_child( u32 parent, std::string_view part );   // nui_parts の名前
        bool add_part( std::string_view part );   // ウィジェットの帯を押したのと同じ(nui_place_for_new())
        bool set_image_source( u32 element, std::string_view src );
        bool copy( u32 element, bool cut );   // .nui の文字をコピーする。cut なら消す(消したら true)
        bool paste( nui_place at );           // コピーした要素 1 つを足す(有る id は消す)
        bool duplicate( u32 element );
        bool remove( u32 element );
        bool move( u32 element, const nui_place& to );   // 今の並びでの番号
        ui::context_menu& menu() noexcept { return m_menu; }

    private:
        enum class menu_kind : u8
        {
            none,
            resolution,
            scale,
            language,
            state,
            element,
        };

        void rebuild_tree();
        void refresh_toolbar();
        void open_menu( menu_kind kind, ui::node button );
        std::vector<std::string> language_choices() const;
        void open_element_menu( u32 element, glm::vec2 position );
        void handle_menu();
        void edit_markup( std::string text, std::string_view undo_name, std::optional<u32> chosen );
        void commit_field( const nui_field_edit& edit );
        bool insert( std::string_view snippet, nui_place at, std::string_view undo_name );
        bool apply_tree( const nui_tree_action& action );   // .nui を書き換えたら true
        resize_target resize_target_of( u32 element, std::string_view property );   // 合う規則を今の要素で計算し直すことがある
        bool process_resize( const editor_frame& frame );   // つまみを押した・引いている・離したら true
        bool press_resize( const editor_frame& frame, const ui::rect& selected_rect, bool absolute, float grip );
        bool drag_resize( const editor_frame& frame );
        void begin_resize( resize_edge edge, resize_part part, glm::vec2 pointer );
        void end_resize( bool commit );
        ui_resize_session::texts current_texts() const;
        void show_texts( const ui_resize_session::texts& next );
        void focus_id_field( u32 element );
        void open_translation( std::string_view key, std::string_view language );   // 空ならプレビューの言語
        static std::optional<u32> element_at( std::string_view text, const nui_place& at );
        void apply( const matched_rule& target, const nss_rule_edit& edit );
        std::string capture() const;   // 元に戻すの状態(.nui と .nss の文字)
        void restore( std::string_view state );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        std::vector<std::string> m_panels;
        snapshot_history m_history;   // <stylesheet> の .nss の文字
        shared_style_sheet m_sheet;
        ui::node m_resolution;
        ui::node m_scale;
        ui::node m_language;
        ui::node m_state;
        ui::split_view m_split;
        ui_preview m_preview;
        shared_style_sheet m_tree_sheet;   // nui_tree_view の見た目
        shared_style_sheet m_preview_sheet;   // ui_preview の札
        nui_tree_view m_tree;
        nui_inspector m_inspector;
        ui::context_menu m_menu;
        menu_kind m_menu_kind = menu_kind::none;
        u32 m_menu_element = 0;   // 右クリックした要素
        std::optional<ui_resize_session> m_resize;   // つまみを引いている間
        u64 m_strings_version = 0;                   // 翻訳のカードを作り直す
        std::optional<document_link> m_link;
    };
}
