#pragma once

// ランチャーの画面の要素の木(.nui。launcher_view.cpp)と見た目(.nss。launcher_style.cpp)、ページが共有するもの(page_context・settings_store・
// choice_group・ide_choices)、アイコンの出どころ(icon_source)。
// ランチャーはアセットを持たないので、要素の木と見た目は C++ の文字列

#include "ne/editor/text_catalog.h"
#include "ne/editor/user_settings.h"
#include "ne/project/ide.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/style.h"
#include "ne/ui/text_field.h"

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace launcher
{
    std::string_view launcher_markup() noexcept;          // 要素の木(template "card"・"language-picker" などを含む)
    std::string_view launcher_style() noexcept;           // 本体とポップアップの見た目
    std::string_view window_buttons_style() noexcept;     // 右上のボタン(ui::title_bar)の見た目

    // ページが使うもの(ランチャーが持ち、ページより長く生きる)
    // ランチャーとエディタの設定(ne/editor/user_settings.h)と、その置き場。ランチャーが 1 つ持ち、ページは参照で受け取る。
    // 値を変えた所が save() を呼ぶ
    struct settings_store
    {
        ne::editor::user_settings values;
        std::filesystem::path file;   // 空なら保存しない(テスト)

        static settings_store load( std::filesystem::path file_path );   // 無いファイルは既定の設定
        bool save() const;   // 書けなければログに出して false
    };

    // 設定のコードエディタと、開く IDE(ne/project/ide.h)の対応。設定のページの選択肢はこの順
    struct ide_choice
    {
        ne::editor::code_editor setting;
        ne::project::ide ide;
    };
    inline constexpr std::array<ide_choice, 2> ide_choices = { { { ne::editor::code_editor::visual_studio, ne::project::ide::visual_studio },
                                                                 { ne::editor::code_editor::vscode, ne::project::ide::vscode } } };
    constexpr ne::project::ide to_ide( ne::editor::code_editor setting ) noexcept
    {
        for( const ide_choice& choice : ide_choices )
        {
            if( choice.setting == setting )
            {
                return choice.ide;
            }
        }
        return ide_choices.front().ide;
    }

    // ne_project の文(エラーとビルドの状態の行)を、ランチャーの今の言語で出すための値
    inline ne::project::messages project_messages( const ne::editor::text_catalog& texts ) { return ne::project::messages( texts.language() ); }

    struct page_context
    {
        ne::ui::document& doc;
        ne::ui::interaction& input;            // ページのウィジェットが作るときに受け取る(入力はここから読む)
        const ne::ui::markup& markup;
        const ne::ui::markup_instance& view;   // 要素の木の実体(ページは id で引く)
        ne::ui::document_localizer& localizer;
        const ne::editor::text_catalog& texts;
        ne::ui::clipboard* board = nullptr;    // 入力フィールドのコピー・貼り付け(nullptr ならしない)
    };

    // プロジェクトのアイコンのテクスチャ(icon_textures。テストでは代わりのもの)
    class icon_source
    {
    public:
        virtual ~icon_source() = default;
        // path のアイコン(空なら既定のもの)。読めなければ既定のものを返し、ok を false にする
        virtual ne::ui::image_content get( const std::filesystem::path& path, bool* ok = nullptr ) = 0;
        // paths に無いものを捨てる(既定のものは残す)
        virtual void keep_only( std::span<const std::filesystem::path> paths ) = 0;
    };

    // 押すと 1 つを選ぶ並び(ui の .segmented の中の .segment)
    class choice_group final : ne::non_copyable
    {
    public:
        // labels は "@キー"(document_localizer がテキストにする)か、そのまま出す文字。languages は選択肢ごとの字形の言語(空なら UI の言語)
        choice_group( ne::ui::document& doc, const ne::ui::markup& markup, ne::ui::node container, const std::vector<std::string>& labels,
                      const std::vector<std::string>& languages = {} );
        std::optional<std::size_t> clicked( const ne::ui::interaction& input ) const noexcept;   // このフレームに押された選択肢
        void select( std::size_t index );   // 選んでいる見た目にする

    private:
        ne::ui::document& m_doc;
        std::vector<ne::ui::markup_instance> m_items;
        std::vector<ne::ui::node> m_roots;
    };

    // ランチャーの入力フィールド(字 14px・色)。.field のクラスは呼ぶ側が付ける。board はコピー・貼り付け(nullptr ならしない)
    ne::ui::text_field_options launcher_field_options( ne::ui::clipboard* board, std::string_view placeholder = {} );
}
