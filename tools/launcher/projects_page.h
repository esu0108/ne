#pragma once

// ランチャーの「プロジェクト」のページ: 最近開いたもの(%LOCALAPPDATA%\ne\recent_projects.txt)のカード。上の検索フィールドで名前とパスを
// 絞り込み(大文字と小文字は区別しない)、並べ方(最近使った順・名前順。設定の project_order。選んだらここで保存する)を選ぶ。押して選ぶと、その下に
// ゲームを実行・エディタを開く・ビルド・IDE で開く(設定のコードエディタ)・一覧から外す が出る。ビルドはいつも Release。最後の行の「開く…」と、空のときの
// 「新しいプロジェクト」「開く」。
//
// - 押されたものは requests() で返す(ビルド・ダイアログ・ページの切り替えはランチャーが動かす)。一覧から外すのはここ
// - カードは開けるものだけ(フォルダが無くなったものは出さず、ファイルからは消さない)
// - 1 フレームの順: interaction::process() → process( ビルド中か )(入力は page_context の interaction から読む) → refresh( ビルド中か ) → document::update()

#include "ne/editor/user_settings.h"
#include "ne/project/build.h"
#include "ne/project/ide.h"
#include "ne/project/project.h"
#include "ne/ui/text_field.h"

#include "launcher_view.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace launcher
{
    enum class projects_action : ne::u8
    {
        start,           // project をビルドし、after を起動する(after が無ければビルドだけ)
        open_in_ide,     // project を設定のコードエディタで開く(ビルド中でもよい)
        open_existing,   // 既存のフォルダを選んで足す
        create,          // 「新しいプロジェクト」のページへ
    };

    struct projects_request
    {
        projects_action action = projects_action::start;
        const ne::project::project_info* project = nullptr;
        std::optional<ne::project::executable_kind> after;
    };

    // 検索に当たるか(名前かフォルダのパスに query を含む。ASCII の大文字と小文字は区別しない。空なら全部)
    bool matches_search( const ne::project::project_info& info, std::string_view query );

    class projects_page final : ne::non_copyable
    {
    public:
        // settings はランチャーが持つ(並べ方を変えたら保存する。IDE のボタンの文字にも使う)。recent_file が空なら覚えない(最近のものは空)
        projects_page( const page_context& context, settings_store& settings, icon_source& icons, std::filesystem::path recent_file );
        ~projects_page();

        void process( bool building );
        std::span<const projects_request> requests() const noexcept { return m_requests; }
        // カードの選択・ボタンの状態(ビルドの間は実行とビルドを押せない)と、並べ方・IDE のボタンの文字を設定に合わせる
        void refresh( bool building );
        void refresh_texts();   // UI の言語を変えた(検索フィールドの薄い字と、当たらないときの文)

        // folder を一覧の先頭にして保存し、選ぶ
        void remember( const std::filesystem::path& folder );
        const std::vector<std::filesystem::path>& recent() const noexcept { return m_recent; }
        const std::filesystem::path& selected() const noexcept { return m_selected; }

        // 出しているカードのアイコンのパス(使わないテクスチャを捨てるため)。カードを作り直したフレームに icons_changed()
        std::vector<std::filesystem::path> icons_in_use() const;
        bool icons_changed() const noexcept { return m_icons_changed; }

        std::size_t card_count() const noexcept { return m_cards.size(); }
        std::vector<std::string> shown_names() const;   // 検索に当たって出しているカードの名前(並んでいる順。調べる用)
        ne::ui::text_field& search() noexcept { return *m_search; }
        ne::ui::node card_button( std::size_t index, std::string_view id ) const;   // 調べる用(run・editor・build・ide・remove・card)

    private:
        struct card
        {
            ne::project::project_info info;
            ne::ui::markup_instance view;
            ne::ui::node root, run, editor, build, ide, ide_label, remove;
        };

        void rebuild_cards();
        void arrange();   // 検索で隠し、並べ方の順にカードを置く
        void save_recent();

        page_context m_context;
        settings_store& m_settings;
        icon_source& m_icons;
        std::filesystem::path m_recent_file;
        std::vector<std::filesystem::path> m_recent;
        std::vector<card> m_cards;
        std::filesystem::path m_selected;
        std::vector<projects_request> m_requests;
        ne::ui::node m_list, m_open_row, m_empty, m_empty_create, m_empty_open, m_tools, m_no_match;
        std::unique_ptr<ne::ui::text_field> m_search;
        std::unique_ptr<choice_group> m_order_choices;
        ne::editor::project_order m_order = ne::editor::project_order::recent;   // 出している並べ方
        std::vector<std::size_t> m_shown;   // 検索に当たったカードの m_cards の番号(並んでいる順)
        // カードの IDE のボタンに出している文字の元(設定のコードエディタと言語。カードを作り直したら空にして書き直す)
        std::optional<ne::editor::code_editor> m_label_ide;
        std::string m_label_language;
        bool m_icons_changed = false;
    };
}
