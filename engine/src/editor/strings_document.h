#pragma once

// 文字の表のフォルダ(assets/strings の <言語>.ntxt)を 1 つの editor_document として開く(ローカライズのワークスペースの
// タブ。入ると開く)。どの .ntxt を開いてもこのタブ(file() はフォルダ。strings_folder_of())。
//
// - 表: 行はキー(頼りの言語のファイルの順、ほかの言語だけにあるものは後ろ)、列はキーとゲームの言語(フォルダのほかの
//   .ntxt の言語も後ろに)。訳の無い所は赤い下地、見出しに言語ごとの未訳の数
// - 上の帯: 絞り込み(キーと文字。大文字・小文字を区別しない)、「未訳」「未使用」「表に無い」(押したもののどれかに当たる行だけ。
//   数も出す)、キーを書いて Enter で足す(訳を書くまではファイルに書かない)
// - プロジェクトでの使われ方(strings_usage。エディタが 1 つ持ち、表が見えている間だけ見直す): キーの所に使っている数、使っていないキーは
//   「未使用」。使っているのに表に無いキーは上に赤い行で出し、訳を書けば表に入る。右クリックの「使っている所」で .nui を UI
//   レイアウトで開く(C++ はエクスプローラで見せる)
// - プレースホルダー({name}): 頼りの言語と食い違う所は黄色い枠、見出しに数、下に理由(strings_table::placeholder_issues())
// - 言語の所を押すとその場で直す(改行は \n と書く)。Enter で決めて下の行へ、Tab / Shift+Tab で決めて右・左の言語へ、Esc でやめる、
//   外を押すと決める。空にするとその言語の訳を消す。キーの所はダブルクリックか F2 で名前を変える(全部の言語の行)
// - キー(最後に押したのが表で、打っていないとき): ↑↓←→ 選ぶ所、Enter / F2 直す、Delete 訳を消す(キーの所ならキーを消す)
// - 右クリック: 名前を変える・複製・消す(全部の言語)
// 分け方: 中身(言語ごとの文字・キーの並び・索引)は strings_table、見せ方(キーの状態・絞り込み・見出し・行・マーク)は
// strings_table_view、その場で直す入力フィールドは strings_cell_editor。このタブはファイル・元に戻す・キー・メニューを受け持ち、操作を
// 中身の直し方にする(元に戻すは 1 操作ずつ。保存で変えたファイルを書き、無い言語のファイルは作る)。直していない間は外で書き換えた・足したファイルを読み直す。
// 保存していない文字は strings_drafts にコピーする(UI のプレビューがファイルの代わりに読む)。
// reveal( ファイル, キー ): その言語の列(ファイルの名前)とキーの所を選び、キーがあればそこを直し始める(無いキーは足す)

#include "ne/ui/context_menu.h"
#include "ne/ui/text_field.h"

#include "edit_history.h"
#include "editor_document.h"
#include "strings_cell_editor.h"
#include "strings_drafts.h"
#include "strings_table.h"
#include "strings_table_view.h"
#include "strings_usage.h"
#include "watched_file.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::editor
{
    inline constexpr std::string_view strings_asset_type = "strings";   // .ntxt(ne_cook の種類)

    // 開くファイル → タブのフォルダ(.ntxt ならその置き場、ほかはそのまま)
    std::filesystem::path strings_folder_of( const std::filesystem::path& file );

    struct strings_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path folder;
        std::vector<std::string> languages;   // ゲームの言語(列の順。最初が頼りの言語)
        strings_drafts* drafts = nullptr;
        strings_usage* usage = nullptr;   // プロジェクトでのキーの使われ方(無ければ未使用・表に無いは分からない)
    };

    class strings_document final : public file_document
    {
    public:
        explicit strings_document( strings_document_desc desc );
        ~strings_document() override;
        strings_document( strings_document&& ) = delete;
        strings_document& operator=( strings_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        std::string file_name() const override;
        bool modified() const override { return m_table.modified(); }
        bool can_save() const override { return modified(); }
        result<void> save() override;
        bool can_revert() const override { return true; }
        void revert() override;   // ファイルから読み直す
        bool can_move_file() const override { return false; }
        std::string status() const override;
        edit_history& history() override { return m_history; }
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;
        void reveal( const std::filesystem::path& file_path, std::string_view anchor ) override;
        std::optional<document_link> take_link() override { return std::exchange( m_link, std::nullopt ); }

        // 調べる・テスト用
        const strings_table& table() const noexcept { return m_table; }
        strings_table_view& view() noexcept { return m_view; }
        const strings_table_view& view() const noexcept { return m_view; }
        ui::text_field* editor() noexcept { return m_cell_editor.field(); }
        ui::text_field& filter() noexcept { return *m_filter; }
        ui::text_field& new_key() noexcept { return *m_new_key; }
        ui::context_menu& menu() noexcept { return m_menu; }

        // 直す(表・メニュー・テストが使う)。直せなければ何もしない。直したら元に戻すを 1 つ
        void begin_edit( const strings_cell& at );
        void set_value( std::size_t language, std::string_view entry_key, std::string_view value );   // 空なら訳を消す
        bool add_key( std::string_view entry_key );   // 足す(もうあればそれ)。見えるようにして最初の言語の所を選ぶ
        bool rename_key( std::string_view from, std::string_view to );
        void duplicate_key( std::string_view entry_key );
        void remove_key( std::string_view entry_key );
        void set_filter( std::string_view text );   // 絞り込みのフィールドと表

    private:
        // 中身
        std::vector<watched_file> watch_list() const;
        void load();
        void changed( std::string_view undo_name );   // 中身を直した: 元に戻すに残して見せ直す
        void table_changed();                         // 保存していない文字をコピー、表を見せ直す
        void publish_drafts();
        void forget_drafts();
        void show_key( std::string_view entry_key );   // 絞り込みで隠れていれば外す
        // 操作
        void finish_edit( bool commit );
        void apply( const strings_cell_editor::finished& done );   // 入力フィールドの結果を中身へ。続けて直す所があれば開く
        void process_events();
        void key( const platform::text_event& t );
        void open_menu( std::string_view entry_key, glm::vec2 position );
        void handle_menu();
        void open_use( const string_key_use& use );   // .nui は UI レイアウトで、ほかはエクスプローラで

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        strings_drafts* m_drafts;
        strings_usage* m_usage;
        std::vector<std::string> m_panels;
        std::vector<std::string> m_game_languages;
        strings_table m_table;
        std::vector<watched_file> m_watched;
        snapshot_history m_history;
        ui::node m_box;
        ui::node m_bar;
        std::unique_ptr<ui::text_field> m_filter;
        strings_table_view m_view;   // 帯の切り替え・見出し・行・理由の帯(m_filter の後、m_new_key の前に帯へ足す)
        std::unique_ptr<ui::text_field> m_new_key;
        strings_cell_editor m_cell_editor;   // 直している所の入力フィールド(m_view が空けた所の中。m_view より先に壊れる)
        bool m_active = false;   // 最後に押したのが表(キーを受ける)
        poll_timer m_poll;   // 外で書き換えた .ntxt
        u64 m_usage_version = 0;
        float m_usage_timer = 0.0f;
        ui::context_menu m_menu;
        std::string m_menu_key;
        std::vector<string_key_use> m_menu_uses;   // メニューの「使っている所」の並び
        std::optional<document_link> m_link;
    };
}
