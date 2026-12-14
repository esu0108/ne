#pragma once

// ローカライズのタブの表(strings_document が持つ)。中身(strings_table)と使われ方(strings_usage)を読んで見せるだけで、直すのは
// strings_document。
//
// - キーの状態(表にある・足しただけ・未訳・未使用・表に無い・使っている数)と、見えるキーの並びを、refresh() と絞り込みを
//   変えたときだけ作る(key_state・キー → 番号の表・shown_keys())。絞り込み・切り替えの数・行とキーのマーク・隣の所はそれを読む
// - 見出し(言語ごとの未訳・食い違いの数)、行(キーの所 + 言語の所)、下の理由の帯(書き間違い・食い違い。テキストはエディタの言葉)
// - 上の帯の「未訳」「未使用」「表に無い」の切り替え(作る所は strings_document の帯。押したもののどれかに当たる行だけ)
// - 選んだ所のマークと、見えるようにずらす。入力フィールドの置き場(begin_editing())。入力フィールドの間は表を作り直さない
// - refresh(): キーの並びが同じなら所の文字とマークだけ替える(押している要素を消さない)。違えば次の update() で作り直す

#include "ne/core/string_map.h"
#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"

#include "shared_style_sheet.h"
#include "strings_table.h"
#include "strings_usage.h"
#include "ne/editor/text_catalog.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::editor
{
    // 上の帯の切り替え(押したもののどれかに当たる行だけ)
    enum class strings_filter : u8
    {
        untranslated,   // どれかの言語に訳が無い
        unused,         // 表にあるがプロジェクトで使っていない
        unlisted,       // 使っているが表に無い
    };
    inline constexpr std::size_t strings_filter_count = 3;

    // 表の所(language が無ければキーの列)
    struct strings_cell
    {
        std::string key;
        std::optional<std::size_t> language;
        friend bool operator==( const strings_cell&, const strings_cell& ) = default;
    };

    enum class strings_move : u8
    {
        down,       // 下の行の同じ列
        next,       // 右の言語(キーの所からは最初の言語)
        previous,   // 左(最初の言語からはキーの所)
    };

    struct strings_table_view_desc
    {
        ui::document& doc;
        const text_catalog& texts;
        ui::node box;                      // 見出し・行・理由の帯を作る所(縦に並べる)
        ui::node bar;                      // 切り替えのボタンを足す所(上の帯)
        const strings_table& table;
        const strings_usage* usage = nullptr;   // 無ければ未使用・表に無いは分からない
    };

    class strings_table_view final : non_copyable
    {
    public:
        explicit strings_table_view( const strings_table_view_desc& desc );
        ~strings_table_view();
        strings_table_view( strings_table_view&& ) = delete;
        strings_table_view& operator=( strings_table_view&& ) = delete;

        static std::string_view style_text() noexcept;   // ローカライズのタブ全体の見た目(上の帯・入力フィールドも)
        static constexpr float key_width = 220.0f;

        // 中身・使われ方が変わった
        void refresh();
        void reload();   // 言語の並びも変わった(すぐ作り直す)
        void update();   // 待っている作り直しとスクロール

        // 絞り込み
        void set_text_filter( std::string_view text );   // キーと文字(大文字・小文字を区別しない)
        void set_filter_on( strings_filter f, bool on );
        bool filter_on( strings_filter f ) const noexcept { return m_filters[ static_cast<std::size_t>( f ) ]; }
        void clear_filters();
        ui::node filter_button( strings_filter f ) const noexcept { return m_buttons[ static_cast<std::size_t>( f ) ].box; }
        std::optional<strings_filter> filter_button_at( ui::node target ) const;
        const std::vector<std::string>& shown_keys() const noexcept { return m_shown; }   // 表の行の順(覚えたもの)
        bool shows( std::string_view key ) const;

        // 所
        ui::node cell( const strings_cell& at ) const noexcept;   // 表に無ければ空
        std::optional<strings_cell> cell_at( ui::node target ) const;
        std::optional<strings_cell> neighbor( const strings_cell& from, strings_move direction ) const;
        bool inside( glm::vec2 position ) const;   // 見出しか行の上(物理ピクセル)
        void select( std::optional<strings_cell> at );
        const std::optional<strings_cell>& selected() const noexcept { return m_selected; }
        ui::node begin_editing( const strings_cell& at );   // その所を空にして返す(入力フィールドを作る所。無ければ空)
        void end_editing();                                  // 文字に戻す(入力フィールドは先に壊しておく)
        const std::optional<strings_cell>& editing() const noexcept { return m_editing; }

    private:
        struct key_state
        {
            std::string key;
            bool listed = false;         // 表にある
            bool pending = false;        // 足しただけ(どのファイルにも無い)
            bool untranslated = false;   // 表に無い、またはどれかの言語に訳が無い
            bool unused = false;         // 表にあるが使っていない(使われ方が分かるときだけ)
            std::size_t uses = 0;
            bool in( strings_filter f ) const noexcept;
        };
        struct row_entry
        {
            std::string key;
            ui::node box;
            ui::node key_cell;
            std::vector<ui::node> cells;   // 言語の順
        };
        struct button_nodes
        {
            ui::node box;
            ui::node count;
        };

        void rebuild_states();
        void rebuild_shown();
        const key_state* state_of( std::string_view key ) const;
        bool passes_filters( const key_state& s ) const;
        std::string describe( const strings_table::placeholder_issue& issue ) const;
        std::string describe( const ntxt_line& line ) const;
        void rebuild_header();
        void rebuild_rows();
        void fill_cell( ui::node n, const strings_cell& at );
        void refresh_cells();
        void refresh_key_mark( ui::node key_cell, std::string_view key );
        void mark( const std::optional<strings_cell>& at, bool on );
        void scroll_to_selected();

        ui::document& m_doc;
        const text_catalog& m_texts;
        const strings_table& m_table;
        const strings_usage* m_usage;
        shared_style_sheet m_sheet;
        std::array<button_nodes, strings_filter_count> m_buttons{};
        ui::node m_header;
        ui::node m_body;
        ui::node m_messages;

        std::vector<key_state> m_states;
        string_map<std::size_t> m_state_index;   // キー → m_states の番号
        std::vector<std::string> m_shown;   // 見えるキー(rebuild_shown())
        std::array<std::size_t, strings_filter_count> m_filter_counts{};
        std::array<bool, strings_filter_count> m_filters{};
        std::string m_text_filter;
        std::vector<row_entry> m_rows;
        std::optional<strings_cell> m_selected;
        std::optional<strings_cell> m_editing;
        bool m_dirty = true;   // 行を作り直す
        bool m_scroll_pending = false;
    };
}
