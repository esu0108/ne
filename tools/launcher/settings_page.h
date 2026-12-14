#pragma once

// ランチャーの「設定」のページ(ランチャーの settings_store を変えて、すぐ保存する)。項目はカードに分け、保存した行の右にマークを少し出す。
//
// - 表示: 言語(自動 + 翻訳のある言語。それぞれの言語の字形で)、UI の大きさ
// - プロジェクト: 新しいプロジェクトを置く場所の既定(空なら自動)
// - コードエディタ: プロジェクト一覧の「… で開く」の IDE(ide_choices の順)。それぞれ見つかったか(実行ファイルのパス)を添える。
//   探すのは作るときに別のスレッドで 1 回(vswhere は少し時間がかかる)
//
// 選択肢の要素は markup の template "choice" から作る。1 フレームの順: interaction::process() → process() → document::update()。

#include "ne/editor/text_catalog.h"
#include "ne/editor/user_settings.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/text_field.h"

#include "launcher_view.h"

#include <array>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace launcher
{
    class settings_page final : ne::non_copyable
    {
    public:
        // view の中の id(language-choices・scale-choices・folder-slot・folder-choose・ide-visual-studio・ide-vscode・saved-*)に作る。
        // settings はランチャーが持つ。choose_folder は「参照…」で出すダイアログ(ランチャーは platform::choose_folder。テストでは代わりのもの)
        using folder_chooser = std::function<std::optional<std::filesystem::path>( std::string_view title, const std::filesystem::path& start )>;
        settings_page( const page_context& context, settings_store& settings, folder_chooser choose_folder );
        bool ides_found() const noexcept { return m_found.has_value(); }   // IDE を探し終えた(調べる用)
        ~settings_page();

        void process();
        bool language_changed() const noexcept { return m_language_changed; }   // このフレームに言語を変えた
        void refresh_texts();   // UI の言語が変わった(入力フィールドの薄い字・IDE が見つかったかの文)

    private:
        enum class row : ne::u8
        {
            language,
            scale,
            folder,
            ide,
        };
        struct saved_mark
        {
            ne::ui::node node;
            float time = 0.0f;   // 残りの見せる時間(0 なら隠す)
        };
        struct ide_option
        {
            ne::ui::node root, status;
        };
        using ide_paths = std::array<std::optional<std::filesystem::path>, ide_choices.size()>;   // ide_choices の順。無ければ空

        void refresh();   // 選択肢の見た目を settings に合わせる
        void refresh_ides();   // IDE が見つかったかの文
        void save( row changed );
        void update_marks( float delta_time );

        ne::ui::document& m_doc;
        ne::ui::interaction& m_input;
        const ne::editor::text_catalog& m_texts;
        settings_store& m_settings;
        folder_chooser m_choose_folder;
        std::vector<std::string> m_language_tags;   // 選択肢の順(先頭は自動 = 空)
        std::unique_ptr<choice_group> m_languages;
        std::unique_ptr<choice_group> m_scales;
        std::array<ide_option, ide_choices.size()> m_ides;   // ide_choices の順
        std::future<ide_paths> m_finding;   // IDE を探している(終わったら m_found)
        std::optional<ide_paths> m_found;
        std::array<saved_mark, 4> m_marks;   // row の順
        std::unique_ptr<ne::ui::text_field> m_folder;
        ne::ui::node m_folder_choose;
        bool m_folder_dirty = false;   // 入力フィールドで変えて、まだ保存していない(フォーカスが外れたら保存する)
        bool m_language_changed = false;
    };
}
