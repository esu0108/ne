#pragma once

// ランチャーの「新しいプロジェクト」のページ: 名前・置く場所・アイコン(画像を選ぶ。既定は ne のアイコン)・ゲームが対応する言語
// (language_picker.h。入るフォントと大きさを見せる)・追加モジュール(project::module_options()。押すたびに選ぶ・外す。
// 一緒に要るものは一緒に選び、外したものを要るものは一緒に外す。既定は何も選ばない)。書いている間に確認、作るフォルダを見せる(project::create() と同じ規則)。
//
// - フォルダと画像を選ぶダイアログはランチャーが出す(requests() の choose_parent / choose_icon。選んだら set_parent() / set_icon())
// - 作れたら requests() の created(folder)。作れなければページに理由を出す
// - 1 フレームの順: interaction::process() → process() → document::update() → place()(言語の一覧の位置)

#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include "language_picker.h"
#include "launcher_view.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace launcher
{
    enum class create_action : ne::u8
    {
        choose_parent,   // 置く場所をダイアログで選ぶ(今の場所から)
        choose_icon,     // アイコンの画像をダイアログで選ぶ
        created,         // folder に作った
    };

    struct create_request
    {
        create_action action = create_action::created;
        std::filesystem::path folder;   // choose_parent: 今の場所、choose_icon: 今の画像のフォルダ、created: 作ったフォルダ
    };

    class create_page final : ne::non_copyable
    {
    public:
        // initial_languages: 初めに選んでおく言語(表のタグ)
        create_page( const page_context& context, ne::ui::ui_root& root, ne::ui::document_localizer& popup_localizer, icon_source& icons,
                     std::vector<std::string> initial_languages );
        ~create_page();

        void process();
        std::span<const create_request> requests() const noexcept { return m_requests; }
        void place( glm::vec2 viewport, float scale ) { m_languages->place( viewport, scale ); }

        // 置く場所を自分で変えていなければ default_parent にする
        void use_default_parent( const std::filesystem::path& default_parent );
        // ページを出した。use_default_parent() をして、名前のフィールドにフォーカス
        void shown( const std::filesystem::path& default_parent );
        void hidden() { m_languages->close(); }
        void set_parent( const std::filesystem::path& folder );   // 選んだ場所(自分で変えたことにする)
        void set_icon( const std::filesystem::path& image_path );      // 空なら既定のアイコン
        void refresh_texts();                                     // UI の言語を変えた

        // 入力を確認、作るフォルダを見せる。作れるなら true
        bool validate();
        std::filesystem::path new_folder() const;
        const std::filesystem::path& icon() const noexcept { return m_icon; }
        bool icon_changed() const noexcept { return m_icon_changed; }   // このフレームにアイコンを替えた(使わないテクスチャを捨てる)

        // 調べる用
        ne::ui::text_field& name_field() noexcept { return *m_name; }
        const std::vector<std::string>& modules() const noexcept { return m_modules; }   // 表の順
        void toggle_module( std::string_view id );
        ne::ui::node node( std::string_view id ) const { return m_context.view.find( id ); }

    private:
        void create();
        void refresh_icon();
        void refresh_modules();

        page_context m_context;
        icon_source& m_icons;
        std::unique_ptr<ne::ui::text_field> m_name;
        std::unique_ptr<ne::ui::text_field> m_parent;
        std::unique_ptr<language_picker> m_languages;
        std::vector<create_request> m_requests;
        std::vector<ne::ui::node> m_module_nodes;   // project::module_options() の並び
        std::vector<std::string> m_modules;         // 選んだ追加モジュール(表の順)
        ne::ui::node m_name_error, m_choose, m_preview, m_create, m_message, m_fonts, m_language_error;
        ne::ui::node m_icon_preview, m_icon_name, m_icon_choose, m_icon_reset, m_icon_error;
        std::filesystem::path m_icon;     // アイコンにする画像(空なら既定のもの)
        bool m_icon_readable = true;      // m_icon を読めた(読めなければ作れない)
        bool m_icon_changed = false;
        bool m_parent_edited = false;     // 置く場所を自分で変えた(設定の既定で上書きしない)
    };
}
