#pragma once

// UI のファイル(.nui)のプレビュー(ui_layout_document が作る)。ゲームと同じ ui::document に作り、エディタの canvas の要素に
// 縮めて描く(エディタのスタイルシートと混ざらない)。
//
// - load(): .nui と、その <stylesheet src> の .nss(.nui からの相対パス)を読む。poll() で変わったら読み直す(外のエディタで書き換えた)
// - 解像度(物理ピクセル)・UI の倍率・言語で並べ、canvas の内側に縦横比を保って入るように縮めて真ん中に描く(外は暗い色)
// - pick(): エディタの点の下の要素(markup::elements() の番号。作った要素の先祖をたどる)
// - 選んだ要素の四角を重ねる(枠と、外側に余白・内側に padding の薄い色)。上に大きさの札、乗っている要素は細い枠
// - 画面は周りに余白と影を付けて置き(外は格子)、下に解像度・倍率・言語の札(見た目は style_text())
// - 入力のウィジェットは最初の値(value)で見せる(操作はできない)。tabs のページの中の要素を選ぶと、そのページを出す
// - <slot> の要素は点線の枠と名前を重ねる(アプリが C++ のウィジェットを置く所)
// - .nui とスタイルシートの文字は手元に持つ(markup_text()・sheets())。set_markup_text()・set_sheet_text() で書き換えると
//   すぐ見た目に効き、save() で書く。書き換えたものがある間は、外で書き換えられても読み直さない
// - force_state(): 選んだ要素に状態(:hover など)を付けて見る
// - テンプレートの中の要素を選ぶと、そのテンプレートを 1 個作って見せる
// - 文字の "@キー" は sources.strings_folder の <言語>.ntxt で訳す(言語は settings().language、空なら sources.languages の最初。
//   無いキーは書いたまま出し、赤い点線の枠。missing_keys())。.ntxt を外で書き換えたら poll() で読み直す。
//   ローカライズのタブで直して保存していない文字(sources.drafts)はファイルの代わりに読む(変わればすぐ)
// - <image src> と .nss の @font-face は、sources(アセットの一覧とテクスチャ・ジョブ)があれば読んで出す
//   (ゲームの ui_screen と同じ app::ui_images・app::ui_font_faces。フォントはエディタの系統をコピーしたものに足す)

#include "asset_files.h"
#include "asset_path.h"
#include "watched_file.h"
#include "ne/app/ui_font_faces.h"
#include "ne/app/ui_images.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/localization.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/markup_widgets.h"
#include "ne/ui/string_table.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/ui_root.h"

#include "nss_source.h"
#include "nui_source.h"
#include "strings_drafts.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ne::editor
{
    // .nui の <stylesheet src>(.nui からの相対パス)を解いた .nss のパス(正規化する)
    std::filesystem::path resolve_stylesheet( const std::filesystem::path& nui, std::string_view src );
    // .nui のファイルを読み、使う .nss のパス(<stylesheet> の順)。読めなければ空
    std::vector<std::filesystem::path> stylesheets_of( const std::filesystem::path& nui );

    struct ui_preview_settings
    {
        glm::uvec2 resolution = glm::uvec2( 1920, 1080 );   // ゲームの画面(物理ピクセル)
        float scale = 1.0f;                                  // UI の倍率(DPI)
        std::string language;                                // 空ならフォントの今の言語
        friend bool operator==( const ui_preview_settings&, const ui_preview_settings& ) = default;
    };

    // プレビューが読むもの(どれも無ければ <image src> と @font-face は出さない)
    struct ui_preview_sources
    {
        const asset::asset_database* assets = nullptr;
        render::texture_assets* textures = nullptr;   // <image src>
        job::scheduler* jobs = nullptr;               // @font-face
        std::vector<std::string> languages;           // ゲームが対応する言語(言語のメニュー。最初が頼りの言語)
        std::filesystem::path strings_folder;         // <言語>.ntxt を読む所(空なら "@キー" は書いたまま)
        const strings_drafts* drafts = nullptr;       // 保存していない .ntxt の文字(あればファイルの代わりに読む)
    };

    class ui_preview final : non_copyable
    {
    public:
        struct sheet_file
        {
            std::string src;              // <stylesheet src> に書いたもの
            std::filesystem::path path;
            std::string text;             // 今の文字(書き換えたもの)
            std::string saved;            // ファイルの文字
            nss_source source;            // text を書き戻せる形で読んだもの
            std::unique_ptr<ui::style_sheet> sheet;
            std::vector<std::string> messages;
            bool modified() const noexcept { return text != saved; }
        };

        // host: エディタの document(字と描く先)。canvas を parent の子に作る
        ui_preview( ui::document& host, ui::node parent, const ui::layout_style& layout = {}, const ui_preview_sources& sources = {} );
        static std::string_view style_text() noexcept;   // 札の見た目(エディタのテーマの変数で書く。作る側がスタイルシートに足す)
        ~ui_preview();
        ui_preview( ui_preview&& ) = delete;
        ui_preview& operator=( ui_preview&& ) = delete;

        // 読む(読めなければ前のまま。書き間違いは messages())。読んだら true
        bool load( const std::filesystem::path& file );
        // interval 秒ごとに .nui と .nss の更新の時刻を見て、変わっていれば読み直す。読み直したら true
        bool poll( float delta_time, float interval = 0.5f );

        void set_settings( const ui_preview_settings& next );
        const ui_preview_settings& settings() const noexcept { return m_settings; }
        // 選ぶ。テンプレートの中の要素なら、そのテンプレートを 1 個作って見せる(ほかは一番外の要素)
        void select( std::optional<u32> element );
        const std::string& shown_template() const noexcept { return m_template; }   // 見せているテンプレート(空なら一番外)
        std::optional<u32> selected() const noexcept { return m_selected; }

        // 毎フレーム(エディタの document::update() の前。前のフレームの canvas の大きさで並べる)
        void update( float delta_time );
        std::optional<u32> pick( glm::vec2 point ) const;   // エディタの点(物理ピクセル)の下の要素
        void set_hover( std::optional<glm::vec2> point );   // ポインタ(エディタの点)。canvas の上なら、その下の要素に細い枠
        std::optional<u32> hovered() const noexcept { return m_hover; }
        // 文字の表(ゲームが対応する言語)
        const ui::string_table& strings() const noexcept { return m_strings; }
        std::span<const std::string> languages() const noexcept { return m_languages; }   // 最初が頼りの言語
        const std::filesystem::path& strings_folder() const noexcept { return m_strings_folder; }
        std::optional<std::string_view> key_of( u32 element ) const noexcept;             // "@キー" の文字の要素ならそのキー
        std::vector<std::pair<u32, std::string>> missing_keys() const;                     // 今の言語で訳の無い要素とキー
        // 選んだ要素の枠(エディタの物理ピクセル)。無ければ無し
        std::optional<ui::rect> selected_frame() const;
        float host_pixels_per_unit() const noexcept;   // プレビューの論理ピクセル 1 つがエディタの何ピクセルか
        // 大きさを変えるつまみ(右・下・右下)を出す、padding(緑)・margin(橙)を重ねる、大きさの札に添える文字
        enum class handles : u8
        {
            none,
            right_bottom,   // 右・下・右下(並ぶ要素)
            all_sides,      // 4 つの辺と角(position: absolute)
        };
        void show_handles( handles shown ) noexcept { m_handles = shown; }
        void show_box_model( bool on ) noexcept { m_box_model = on; }
        void set_badge_note( std::string note ) { m_badge_note = std::move( note ); }

        const ui::markup& markup() const noexcept { return m_markup; }
        const std::string& markup_text() const noexcept { return m_text; }
        const nui_source& markup_source() const noexcept { return m_source; }
        // 要素の木を直せる(.nui に書き間違いが無く、書き戻せる形の番号が markup と合う)
        bool editable() const noexcept;
        void set_markup_text( std::string text );   // 選んだ要素は同じ番号なら残す
        void force_state( ui::state_flags flags ) noexcept { m_forced = flags; }
        ui::state_flags forced_state() const noexcept { return m_forced; }
        std::vector<std::string> messages() const;   // .nui と .nss の書き間違い
        std::span<const sheet_file> sheets() const noexcept { return m_sheets; }
        void set_sheet_text( std::size_t index, std::string text );
        bool modified() const noexcept;
        result<void> save();   // 書き換えた .nui と .nss を書く
        // 元ファイルが動いた(アセットのパネル): .nui と .nss の置き場を替え、<stylesheet src> を直す(書き換えた文字は残す。
        // ファイルの文字は動いた先から読み直す)。.nui の文字が変わったら true
        bool files_moved( const std::filesystem::path& source_root, const asset_moves& moves );
        ui::node canvas() const noexcept { return m_canvas; }
        ui::document& preview() noexcept { return *m_preview; }
        const ui::document& preview() const noexcept { return *m_preview; }
        ui::node node_of( u32 element ) const noexcept { return m_instance.node_of( element ); }
        ui::transform_2d to_host() const noexcept;   // プレビューの点 → エディタの点

    private:
        void rebuild();   // プレビューの要素を作り直す
        void show_selected_page();   // 選んだ要素が tabs のページの中なら、そのページを出す
        void place_badges();
        void load_strings();
        std::vector<watched_file> strings_watch_list() const;
        void choose_language();
        void read_sheet( sheet_file& f );   // f.text を読む
        void request_resources();           // .nui と .nss が使う画像と @font-face を読み始める
        void apply_markup();   // m_text を読み、<stylesheet> の並びを合わせて作り直す
        void paint( ui::draw_list& list, const ui::canvas_context& context ) const;
        std::vector<watched_file> watch_list() const;

        ui::document& m_host;
        std::unique_ptr<app::ui_font_faces> m_font_faces;   // m_preview が参照する系統(m_preview より後に壊れる)
        std::unique_ptr<ui::document> m_preview;
        // ウィジェットを作るのに要るもの(入力は流さない)
        ui::interaction m_idle_input;
        ui::ui_root m_idle_popups;
        ui::markup_widgets m_widgets;
        ui::node m_canvas;
        ui::node m_root;   // プレビューの中で、作った要素の親
        std::filesystem::path m_file;
        ui::markup m_markup;
        std::string m_text;    // .nui の今の文字
        std::string m_saved;   // .nui のファイルの文字
        nui_source m_source;
        std::vector<sheet_file> m_sheets;
        ui::markup_instance m_instance;
        std::vector<std::string> m_messages;   // .nui の書き間違い
        std::vector<watched_file> m_watched;   // .nui と .nss
        poll_timer m_poll;
        ui_preview_settings m_settings;
        std::optional<u32> m_selected;
        ui::state_flags m_forced = 0;
        ui::node m_forced_node;   // 状態を付けている要素
        std::string m_template;
        std::optional<u32> m_hover;
        handles m_handles = handles::none;
        bool m_box_model = false;
        std::string m_badge_note;
        ui::node m_info;
        ui::node m_info_text;
        ui::node m_size;
        ui::node m_size_text;
        std::unique_ptr<app::ui_images> m_images;
        std::vector<std::string> m_languages;
        std::filesystem::path m_strings_folder;
        ui::string_table m_strings;
        std::vector<std::string> m_strings_messages;
        std::vector<watched_file> m_strings_watched;
        const strings_drafts* m_drafts;
        u64 m_drafts_version = 0;
        ui::document_localizer m_localizer;   // m_preview の "@キー"
    };
}
