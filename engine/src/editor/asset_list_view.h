#pragma once

// アセットのパネルの一覧の見せ方(assets_panel が使う): asset_catalog を木かセルで並べ、選ぶ。
//
// - 木   : フォルダの下に、子フォルダとアセットを字下げして 1 つの木に並べる(▸ かダブルクリックで開閉。ルートの assets は開いている)
// - セル : 今いるフォルダの子フォルダとアセットをセルで並べる(ui::virtual_grid)。上のパンくずを押すとそのフォルダへ、
//          フォルダをダブルクリックすると中へ。木で選んでいたフォルダ(アセットならその置き場)から始める
// - 検索の文字があれば、名前に含むアセットを平らに並べる(木では置き場のフォルダを添える)。種類でも絞れる
// - 選んでいるものは名前で持つ(並びを作り直しても、一覧の項目が置き換わっても残る)。いくつでも選べる: クリックで 1 つ、
//   Ctrl+クリックで足す・外す、Shift+クリックで起点からその行まで、select_all() で並んでいるもの全部。最後に選んだものが「主」
//   (selected()・下のフィールド・名前の変更)。下のフィールドは 1 つなら種類・元ファイル・GUID、いくつもなら数
// - 作る要素(parent の子に、この順): パンくず・木・セル・空のときの文字・下のフィールド
// - 押した・右クリック・ドラッグは process() が返す(何をするかはパネルが決める。フォルダの開閉と移動、選ぶことはここでする)

#include "asset_catalog.h"
#include "shared_style_sheet.h"
#include "ne/core/string_map.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/virtual_grid.h"
#include "ne/ui/virtual_list.h"
#include "ne/platform/input.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    enum class asset_view : u8
    {
        tree,    // フォルダとアセットの木
        icons,   // 今いるフォルダのセル
    };

    // 並べるもの(木の行かセル)
    struct asset_row
    {
        const asset::asset_entry* entry = nullptr;   // 無ければフォルダ
        std::string folder;                          // フォルダのパス(元ファイルの置き場からの相対。'/' で区切る。ルートは "")
        u32 depth = 0;                               // 木の字下げ(セルと検索中は 0)
        bool has_children = false;                   // 木: 開けるフォルダ
        bool expanded = false;
    };

    // 一覧で起きたこと(パネルが扱う)
    enum class asset_list_event_kind : u8
    {
        activate,       // アセットをダブルクリックした
        context_menu,   // 右クリック(index が無ければ何も無い所)
        drag_start,     // アセットをドラッグし始めた
        drag_end,       // 離した
    };

    struct asset_list_event
    {
        asset_list_event_kind kind = asset_list_event_kind::activate;
        std::optional<u32> index;   // rows() の番号
        glm::vec2 position = glm::vec2( 0.0f );
        ui::input_source source = ui::input_source::pointer;
    };

    struct asset_list_context
    {
        ui::document& doc;
        ui::interaction& input;
        ui::node parent;
        const asset_catalog& catalog;
        const text_catalog& texts;
        bool has_database = true;   // 無ければ空のとき「一覧がありません」
        asset_view view = asset_view::tree;
    };

    class asset_list_view final : non_copyable
    {
    public:
        explicit asset_list_view( const asset_list_context& context );
        ~asset_list_view();
        asset_list_view( asset_list_view&& ) = delete;
        asset_list_view& operator=( asset_list_view&& ) = delete;

        // 1 フレーム: パンくずと一覧のイベントを読む(パネルが扱うものを返す)。raw はウィンドウの入力(Ctrl・Shift を見る)
        std::vector<asset_list_event> process( const platform::input_state& raw );
        // 一覧が変わっていれば並びを作り直す(操作の後・フレームの終わり)
        void refresh();
        void update( ui::node focus );   // 見えている分の要素(フレームの終わり)

        // 見せ方
        asset_view view() const noexcept { return m_view; }
        void set_view( asset_view next_view );
        void set_query( std::string lower_query );   // 小文字
        const std::string& query() const noexcept { return m_query; }
        void set_type( std::string type_name );           // 空ならすべて
        const std::string& type() const noexcept { return m_type; }
        void open_folder( std::string_view path );    // 木なら先祖を開いてその行を選び、セルならそこへ移る(検索はやめる)
        void reveal( std::string_view path );         // 木で path の先祖を開く
        const std::string& current_folder() const noexcept { return m_folder; }   // 今いるフォルダ(セル)・選んだフォルダ(木)

        // 選ぶ
        enum class select_mode : u8
        {
            replace,   // それだけ
            toggle,    // 足す・外す(Ctrl)
            range,     // 起点からその行まで(Shift)
        };
        void choose( std::optional<std::string> source, std::optional<std::string> folder );   // それだけを選ぶ(両方無ければ選ばない)
        void select_row( std::optional<u32> index, select_mode mode = select_mode::replace );
        void select_all();
        void select_items( std::vector<asset_item> items );   // 最後が主・起点
        std::span<const asset_item> selection() const noexcept { return m_selection; }   // 選んだ順(最後が主)
        bool is_selected( const asset_item& item ) const noexcept;
        std::optional<u32> selected() const noexcept;   // 主の行
        const asset::asset_entry* chosen_entry() const;        // 主がアセットならそれ
        std::optional<std::string> chosen_folder() const;      // 主がフォルダならそれ
        // フォルダの名前が変わった・消えた: 開いている・今いる・選んでいるものを直す
        void folder_renamed( std::string_view from, std::string_view to );
        void folder_removed( std::string_view folder );

        // 点(物理ピクセル)の下の行(一覧の外・行の無い所なら空)
        std::optional<u32> row_at( glm::vec2 point ) const;
        std::optional<u32> row_of( const asset_item& item ) const noexcept;   // その項目の行(並んでいなければ空。表で引く)

        std::span<const asset_row> rows() const noexcept { return m_rows; }
        ui::node row_node( u32 index ) const noexcept;   // 木の行かセルの要素(作っていなければ空)
        ui::node crumb( std::size_t index ) const noexcept { return index < m_crumbs.size() ? m_crumbs[ index ] : ui::node{}; }
        ui::node info() const noexcept { return m_info; }

    private:
        void create_tree();
        void create_grid();
        static asset_item item_of( const asset_row& row );
        bool is_chosen( const asset_row& row ) const noexcept;
        void set_selection( std::vector<asset_item> next );
        void rebuild();
        void index_rows();   // m_rows から行の表を作る(m_rows を変えたら必ず)
        void add_tree_folder( const std::string& path, u32 depth );
        void add_folder_contents( const std::string& path, u32 depth );
        void add_matches();
        bool matches( const asset::asset_entry& entry ) const;
        void rebuild_crumbs();
        void bind_tree( ui::node item, u32 index );
        void bind_tile( ui::node item, u32 index );
        void bind_common( ui::node item, u32 index, ui::node icons_first, ui::node name, ui::node details );
        void update_info();
        void show_view();
        void toggle_folder( const std::string& path );
        void process_crumbs();
        std::optional<u32> index_in_list( ui::node n ) const;

        ui::document& m_doc;
        ui::interaction& m_input;
        const asset_catalog& m_catalog;
        const text_catalog& m_texts;
        bool m_has_database;
        shared_style_sheet m_sheet;
        ui::node m_crumb_bar;
        std::vector<ui::node> m_crumbs;
        ui::node m_tree_scroll;
        ui::node m_grid_scroll;
        ui::node m_empty;
        ui::node m_info;
        std::unique_ptr<ui::virtual_list> m_tree;
        std::unique_ptr<ui::virtual_grid> m_grid;

        asset_view m_view = asset_view::tree;
        u64 m_shown_revision = 0;   // 並びを作ったときの m_catalog.revision()
        std::vector<asset_row> m_rows;
        string_map<u32> m_entry_rows;    // 元ファイルの名前 → m_rows の番号(index_rows())
        string_map<u32> m_folder_rows;   // フォルダのパス → m_rows の番号
        std::set<std::string> m_expanded{ std::string() };
        std::string m_folder;
        std::vector<asset_item> m_selection;   // 選んだ順(最後が主)
        std::optional<asset_item> m_anchor;    // Shift+クリックの起点
        std::string m_query;
        std::string m_type;
    };
}
