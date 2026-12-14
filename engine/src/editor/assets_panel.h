#pragma once

// アセットのパネル(editor_assets が持つ): アセットの一覧(asset_catalog。変換を待たない)を、元ファイルのフォルダごとに見せる。
// 外枠(editor_shell)の document の、アセットのパネルの中身に作る。
//
// - 2 つの見せ方(上のフィールドの右のボタンで切り替える。set_view()):
//   木   : フォルダの下に、子フォルダとアセットを字下げして 1 つの木に並べる(▸ かダブルクリックで開閉。ルートの assets は開いている)
//   セル : 今いるフォルダの子フォルダとアセットを、大きなアイコンと名前のセルで並べる(ui::virtual_grid)。上のパンくずを押すと
//          そのフォルダへ、フォルダをダブルクリックすると中へ。木で選んでいたフォルダ(アセットならその置き場)から始める
//   どちらも見えている分だけを要素にする。検索のフィールドに文字を入れている間は、名前に含むアセット(英字は大文字と小文字を区別しない)を
//   平らに並べる(木では置き場のフォルダを添える)
// - 上のフィールド: 検索、種類の絞り込み(メニュー)、見せ方の切り替え
// - クリックで選び、下のフィールドに種類・元ファイル・GUID(変換していないものは「変換待ち」)。右クリックのメニュー(GUID と元ファイルのパスをコピー、エクスプローラーで表示、
//   置けるものならシーンに置く、開けるものなら開く)。パネルを最後に押していれば Ctrl+C で GUID をコピー
// - 右クリックの「新規作成」: UI・スタイルシート・入力の割り当て・レンダーパイプライン・マテリアルの元ファイル(と .nmeta)を、そのフォルダに作って
//   一覧に足し、開く(new_asset.h)。行の上ならその置き場、フォルダの上ならそのフォルダ、何も無い所なら今のフォルダ
// - 取り込む(asset_import.h): 右クリックの「インポート…」で選んだファイル(行の上ならその置き場、フォルダの上なら
//   そのフォルダ、何も無い所なら今のフォルダへ)と、エクスプローラーから落としたファイル(パネルの中なら同じく落とした所、外なら今のフォルダへ)。
//   取り込んだものを選ぶ。元に戻すは 1 回。作った・取り込んだものはエディタがその場で変換し(cook → asset_cooker)、終わったら cooked() で映す
// - 画像のテクスチャの右クリックの「用途」: メタファイルの usage を変えて変換し直す
// - 右クリックの「名前の変更」(下のフィールドに名前の入力フィールド。Enter で決める、Esc か外を押すとやめる。F2 でも)・「削除」(元に戻せるので確認しない)。フォルダも同じ(新規作成 ▸ フォルダ、名前の変更、削除。ルートは変えない)
// - いくつも選べる(Ctrl+クリック・Shift+クリック・Ctrl+A。asset_list_view)。選んでいるものの上で右クリックすると「n 件を削除」、
//   Delete キーでも削除、選んでいるものをドラッグしてフォルダの上で離すとまとめて動かす(フォルダも中身ごと。どれも元に戻すは 1 回)
// - アセットやフォルダ(中身ごと)をドラッグしてフォルダの上で離すと、そのフォルダへ動かす。アセットをパネルの外で離したら requests() に drop
// - 操作は元に戻せる(history()。削除は trash_root へ退避し、エディタを閉じると消える)
// - 置けるもの(プレハブとメッシュ。ne/editor/asset_placement.h): ダブルクリックで置く(モデルはタブで開く)、行(セル)をドラッグして離した所に置く。置くのはエディタ(requests() を読む。このパネルはシーンを持たない)
//
// 分け方: 一覧は asset_catalog(asset_database を初めにコピーする)、ファイルの操作は asset_operations、木とセルの並びと選ぶことは
// asset_list_view。このクラスは上のフィールド・メニュー・名前のフィールド・ドラッグ

#include "asset_catalog.h"
#include "asset_list_view.h"
#include "asset_operations.h"
#include "editor_frame.h"
#include "field_commit.h"
#include "shared_style_sheet.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    struct world_camera;
}

namespace ne::asset
{
    class asset_database;
    struct asset_entry;
}

namespace ne::editor
{
    struct assets_context
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;           // 右クリックと種類のメニュー(ポップアップのレイヤー)
        ui::node content;            // パネルの中身の要素
        const text_catalog& texts;
        const asset::asset_database* assets = nullptr;   // 無ければ「一覧がありません」
        ui::clipboard* clipboard = nullptr;
        std::filesystem::path source_root;               // 元ファイルの置き場(空ならパスは相対で、エクスプローラーで表示できない)
        std::function<bool( const std::filesystem::path& )> reveal;   // エクスプローラーで表示(無ければ出さない)
        std::function<bool( const asset::asset_entry& )> openable;     // エディタのタブで開ける(ダブルクリック・メニューの「開く」)
        std::function<std::vector<std::filesystem::path>()> choose_imports;   // 取り込むファイルを選ぶ(OS のダイアログ。無ければ「インポート…」を出さない)
        std::function<void( std::string_view )> cook;   // 変換してほしい元ファイル(作った・取り込んだ・テクスチャの用途を変えた。エディタが変換する)
        asset_workspace* workspace = nullptr;                          // 開いているタブ(エディタ。無ければタブは無いものとする)
        std::filesystem::path trash_root;                // 削除したものの退避の場所(空なら削除できない。asset_operations)
        asset_view view = asset_view::tree;              // 初めの見せ方
    };

    // エディタに頼むこと(そのフレームだけ)
    enum class asset_request_kind : u8
    {
        place,   // ルートの最後に置く(置けるもの。ダブルクリック・メニュー)
        open,    // タブで開く(openable なもの。ダブルクリック・メニュー)
        drop,    // position(物理ピクセル)に落とした
    };

    struct asset_request
    {
        const asset::asset_entry* entry = nullptr;
        asset_request_kind kind = asset_request_kind::place;
        glm::vec2 position = glm::vec2( 0.0f );
    };

    // シーンのパネルに落としたアセットを置く位置: 画面の点(シーンのパネルの中の物理ピクセル)の下の地面(y = 0 の面。前方 500 m まで)。
    // 当たらなければカメラの前 5 m
    glm::vec3 drop_point( const ui::world_camera& camera, glm::vec2 pixel ) noexcept;

    class assets_panel final : non_copyable
    {
    public:
        explicit assets_panel( const assets_context& context );
        ~assets_panel();
        assets_panel( assets_panel&& ) = delete;
        assets_panel& operator=( assets_panel&& ) = delete;

        // 1 フレーム: 外枠の begin_frame() の後、document::update() の前。raw はウィンドウの入力そのまま、input は外枠のレイヤーの入力
        void process( const editor_frame& frame );

        bool typing() const noexcept;
        // ドラッグしているアセット(無ければ null。フォルダのドラッグも null。どの種類も。シーンに置けるのはプレハブとメッシュ)。パネルの外で離したら
        // requests() に drop。名前で持つ(ドラッグの途中で元に戻して無くなれば、ドラッグはやめる)
        const asset::asset_entry* dragging() const noexcept { return m_drag && !m_drag->folder ? m_catalog.find( m_drag->path ) : nullptr; }
        std::span<const asset_request> requests() const noexcept { return m_requests; }

        // 見せ方。変えたフレームに view_changed()(エディタが設定に残す)
        asset_view view() const noexcept { return m_list->view(); }
        void set_view( asset_view next_view );
        bool view_changed() const noexcept { return m_view_changed; }
        // フォルダを選ぶ: 木なら先祖を開いてその行を選び、セルならそこへ移る(検索はやめる)
        void open_folder( std::string_view path );
        const std::string& type_filter() const noexcept { return m_list->type(); }
        void set_type_filter( std::string filter );

        // 操作(右クリックのメニュー・名前のフィールド・ドラッグと同じ。確認せずに。できなければログに出して false)
        // folder に kind(new_asset_kinds() の番号)の新しいアセットを作り、選んで開く頼みを出す
        void create( std::string_view folder, std::size_t kind );
        // 外のファイルを folder へ取り込み、取り込んだものを選ぶ(取り込めないものはログに出して飛ばす)。1 つでも取り込めたら true
        bool import_files( std::string_view folder, std::span<const std::filesystem::path> files );
        // エディタが変換したもの(asset_cooker::poll())を一覧に映す(元ファイルが無くなっていれば飛ばす)
        void cooked( std::span<const asset::asset_entry> entries );
        bool rename( const asset::asset_entry& entry, std::string_view new_name );
        bool move( const asset::asset_entry& entry, std::string_view folder );
        bool remove( const asset::asset_entry& entry );
        bool create_folder( std::string_view parent );   // 続けて名前のフィールドを出す
        // 元ファイルに中身を書き、変換を頼む(asset_operations::write_file()。元に戻せる)
        bool write_file( std::string_view source, std::string_view contents, std::string_view undo_name = {} );
        // 選んでいるものをまとめて(1 つの操作。元に戻すも 1 回): 削除・別のフォルダへ動かす(どちらもフォルダも)
        bool remove_selection();
        bool move_selection( std::string_view folder );   // アセットもフォルダも
        bool rename_folder( std::string_view folder, std::string_view new_name );
        bool remove_folder( std::string_view folder );
        // 下のフィールドに名前の入力フィールドを出す
        void begin_rename( const asset::asset_entry& entry );
        void begin_rename_folder( std::string_view folder );
        ui::text_field* rename_field() noexcept { return m_renaming ? m_rename.get() : nullptr; }
        // 操作の元に戻す・やり直す(パネルを最後に押していれば、エディタが Ctrl+Z と編集メニューに使う)。戻ってきたものを選ぶ
        edit_history& history() noexcept { return m_operations.history(); }

        // 調べる用
        const asset_catalog& catalog() const noexcept { return m_catalog; }
        asset_list_view& list() noexcept { return *m_list; }
        std::span<const asset_row> rows() const noexcept { return m_list->rows(); }
        const std::string& current_folder() const noexcept { return m_list->current_folder(); }
        std::optional<u32> selected() const noexcept { return m_list->selected(); }
        ui::node row_node( u32 index ) const noexcept { return m_list->row_node( index ); }
        ui::node crumb( std::size_t index ) const noexcept { return m_list->crumb( index ); }
        ui::node info() const noexcept { return m_list->info(); }
        bool active() const noexcept { return m_active; }
        ui::text_field& search() noexcept { return *m_search; }
        ui::node type_button() const noexcept { return m_type_button; }
        ui::node view_button() const noexcept { return m_view_button; }
        ui::context_menu& menu() noexcept { return m_menu; }

    private:
        enum class menu_kind : u8
        {
            none,
            item,
            folder,      // フォルダの行・何も無い所
            selection,   // いくつも選んでいるもの
            type,
        };

        struct rename_target
        {
            std::string path;   // 元ファイルかフォルダの名前
            bool folder = false;
        };

        void create_top_bar();
        void create_rename_bar();
        void show_view_button();
        void show_focus( const asset_focus& focus );   // 元に戻す・やり直すで戻ってきたものを選ぶ

        void handle_list( const std::vector<asset_list_event>& events, const platform::input_state& raw );
        void activate( const asset::asset_entry& entry );   // ダブルクリック
        bool drop_on_folder( const asset_item& dragged, glm::vec2 cursor );
        std::string folder_at( glm::vec2 point ) const;   // 取り込む所: パネルの中ならその行の置き場(何も無い所・外なら今のフォルダ)
        bool move_items( const std::vector<asset_item>& items, std::string_view folder );
        void handle_keys( const platform::input_state& input );
        void copy_text( std::string_view text );
        std::string source_path( const asset::asset_entry& entry ) const;

        void begin_rename_bar( std::string_view text, std::size_t select_end );
        void end_rename();
        void process_rename( const editor_frame& frame );

        void open_item_menu( const asset::asset_entry& entry, glm::vec2 position, ui::input_source source );
        void open_folder_menu( std::string_view folder, glm::vec2 position, ui::input_source source );
        void open_selection_menu( glm::vec2 position, ui::input_source source );
        void open_type_menu();
        ui::menu_item new_submenu() const;
        void add_import_item( std::vector<ui::menu_item>& entries ) const;
        void handle_menu();
        void handle_item_menu( u32 id );
        void handle_folder_menu( u32 id );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        std::function<bool( const std::filesystem::path& )> m_reveal;
        std::function<bool( const asset::asset_entry& )> m_openable;
        std::function<std::vector<std::filesystem::path>()> m_choose_imports;
        asset_catalog m_catalog;
        asset_operations m_operations;

        shared_style_sheet m_sheet;
        ui::node m_content;
        ui::node m_type_button;
        ui::node m_type_label;
        ui::node m_view_button;
        ui::node m_tree_icon;     // 切り替えのボタンの中: 次に替わる見せ方のアイコン
        ui::node m_grid_icon;
        std::unique_ptr<ui::text_field> m_search;
        std::unique_ptr<asset_list_view> m_list;
        ui::node m_rename_bar;
        std::unique_ptr<ui::text_field> m_rename;
        ui::context_menu m_menu;

        bool m_view_changed = false;
        bool m_active = false;
        std::optional<rename_target> m_renaming;
        field_commit m_rename_commit;   // 外を押すとやめる
        menu_kind m_menu_kind = menu_kind::none;
        std::string m_menu_source;   // 右クリックしたアセット
        std::string m_menu_folder;   // 右クリックしたフォルダ(アセットならその置き場。新規作成で作る所)
        std::vector<std::string> m_menu_types;   // 種類のメニューの並び
        std::optional<asset_item> m_drag;   // ドラッグしているもの(アセットかフォルダ)
        std::vector<asset_request> m_requests;
    };
}
