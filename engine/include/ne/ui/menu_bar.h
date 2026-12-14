#pragma once

// ui::menu_bar: メニューバー(「ファイル」「表示」…を横に並べ、押すとその下に ui::context_menu を出す)。エンジンの UI で描く。
//
//   ui::menu_bar bar( root, layer, parent );   // layer(ui_root に登録した UI)の document の parent の子に横の並びを作る
//                                              // (自分で描くタイトルバーなら title_bar::content())。メニューは root のポップアップのレイヤーに出す
//   bar.set_items( { { "ファイル(&F)", { menu_item::action( quit, "終了", "Alt+F4" ) } }, ... } );
//   // 毎フレーム: root.begin_frame() → 帯の UI の interaction::process( root.input( layer ) ) → bar.process()
//   if( const auto id = bar.selected() ) { ... }
//
// - マウス: 項目を押すと開き、もう一度押すと閉じる。開いている間は、ほかの項目に乗るだけでそのメニューに替わる。
// - キーボード: Alt を押して離す・F10 でメニューバーを選んだ状態(アクセスキーに下線)。← → で項目を移り、↓ ↑ Enter Space で開く、
//   Esc で抜ける、文字キーでその項目を開く。Alt+文字でいつでもその項目を開く。開いたメニューの一番外で ← →(子のメニューの無い項目で →)
//   なら隣のメニューへ。メニューを Esc で閉じるとメニューバーを選んだ状態に戻る。選んだ状態の間は ui_root::capture_keyboard()
//   (ほかの UI にキーを渡さない。ほかの UI を押すと抜けて、押した操作はその UI に届く)。Alt・F10・Alt+文字は、どの UI が
//   キーボードを持っていても読む(ui_root::raw_input())。ほかのポップアップが開いている間は読まない。
// - 項目の文字は "&F" でアクセスキー(context_menu と同じ)。開いている間・選んだ状態の間は wants_keyboard()。
// - 見た目: 組み込みのスタイルシート(builtin_style()。帯を置いた document のウィジェットのレイヤーに足す)。クラス menu-bar、
//   menu-bar-item(状態 :selected(乗った・キーで選んだ)・:disabled、開いている間はクラス open)、menu-bar-label。
//   アプリは同じクラスの規則を自分のスタイルシートに書いて変える。メニューの見た目は context_menu と同じ。
//
// スレッド: ゲームスレッドで使う。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/ui_root.h"

#include <optional>
#include <string>
#include <vector>

namespace ne::ui
{
    struct menu_bar_item
    {
        std::string label;              // 題(& の次の字がアクセスキー。例: "ファイル(&F)")
        std::vector<menu_item> items;   // 開くメニューの中身
        bool enabled = true;
        friend bool operator==( const menu_bar_item&, const menu_bar_item& ) = default;
    };

    // 動き(見た目は組み込みのスタイルシート menu_bar::builtin_style() と、アプリのスタイルシートの規則)
    struct menu_bar_style
    {
        context_menu_style menu;
    };

    class menu_bar final : non_copyable
    {
    public:
        menu_bar( ui_root& host, ui_layer layer, node parent, const menu_bar_style& style = {} );
        ~menu_bar();

        void set_items( std::vector<menu_bar_item> entries );   // 項目を替える(同じなら作り直さない)
        const std::vector<menu_bar_item>& items() const noexcept { return m_items; }

        // 帯の UI の interaction::process() の後に呼ぶ(メニューを並べるのは ui_root::end_frame())
        void process();

        std::optional<u32> selected() const noexcept { return m_selected; }   // このフレームに選んだ項目の id(無ければ無し)
        bool is_open() const noexcept { return m_menu.is_open(); }
        bool active() const noexcept { return m_menu.is_open() || m_keyboard; }   // メニューが開いているか、キー(Alt)で選んでいる状態
        bool wants_keyboard() const noexcept { return active(); }
        bool animating() const noexcept { return m_menu.animating(); }
        bool contains( glm::vec2 point ) const noexcept;   // 点(物理ピクセル)がメニューバーか開いているメニューの上にある
        void close();   // メニューを閉じ、選んでいる状態からも抜ける

        // 調べる・テスト用
        node root() const noexcept { return m_bar; }
        node item( std::size_t index ) const noexcept { return index < m_nodes.size() ? m_nodes[ index ].box : node{}; }
        int open_index() const noexcept { return m_menu.is_open() ? m_open : -1; }
        int hot() const noexcept { return m_keyboard || m_menu.is_open() ? m_hot : -1; }
        bool showing_access_keys() const noexcept { return m_shown_keys; }
        context_menu& menu() noexcept { return m_menu; }

        // 組み込みのスタイルシート(初めて使うときに 1 回だけ読む)
        static const style_sheet& builtin_style();

    private:
        struct item_nodes
        {
            node box;
            node label;
        };

        void build();
        void open_menu( int index, input_source source );
        void enter_keyboard();
        void leave_keyboard();
        int item_at( glm::vec2 point ) const noexcept;
        int find_key( u32 key ) const noexcept;
        int step( int from, int direction ) const noexcept;   // 使える項目を回って探す
        void refresh();   // 見た目(乗った・開いている・下線)
        // process() の段
        int follow_menu();
        void handle_item_press( int was_index );
        void follow_hover( const platform::input_state& input );
        bool read_toggle( const platform::input_state& input );
        void handle_keys( const platform::input_state& input );
        void update_keyboard_capture();

        ui_root& m_root;
        ui_layer m_layer;
        document& m_doc;
        interaction& m_input;
        menu_bar_style m_style;
        context_menu m_menu;
        std::vector<menu_bar_item> m_items;
        std::vector<item_nodes> m_nodes;
        node m_bar;
        int m_open = -1;    // 開いているメニュー
        int m_hot = -1;     // キーで選んでいる項目
        bool m_keyboard = false;   // キーで選んだ状態(メニューは閉じている)
        bool m_shown_keys = false;
        bool m_open_by_keys = false;   // 開いているメニューはキーで開いた(下線を出したまま)
        bool m_alt_down = false;
        bool m_alt_armed = false;  // Alt だけを押している(離したら選んだ状態)
        std::optional<u32> m_selected;
        glm::vec2 m_last_cursor = glm::vec2( -1e9f );
    };
}
