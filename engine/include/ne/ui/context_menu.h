#pragma once

// ui::context_menu: 右クリックのメニュー(エンジンの UI で描く)。ui::ui_root のポップアップのレイヤー(一番手前の document)に出す。
// 開いている間のポインタ・キーボードは ui_root がポップアップのレイヤーに渡し、外を押したら ui_root が閉じる。
//
//   ui::context_menu menu( root );
//   if( const auto request = ui.context_requested( card ) )                  // 右クリック・Shift+F10・アプリケーションキー
//   {
//       menu.open( { menu_item::action( use, "使う" ), menu_item::divider(), menu_item::action( drop, "捨てる", "Del" ) }, *request );
//   }
//   menu.process();   // root.begin_frame() の後
//   if( const auto id = menu.selected() ) { ... }
//   // 並べる・置き直すのは root.end_frame()
//
// - 項目: 文字、ショートカットの表示(右に薄く。表示だけ)、使えない、チェック(左にマーク)、区切り線、子のメニュー(入れ子)。
// - 置き方: 開いた位置の右下。画面からはみ出す向きは反対側(左・上)へ。それでも入らなければ高さを縮めてスクロールする。
//   子のメニューは所有者の行の右(入らなければ左)に、行の上端に揃えて出す。
// - マウス: 乗ると強調し、離すと選ぶ(左・右のどちらのボタンでも。Windows と同じ)。子のメニューは submenu_delay 秒乗ると開き
//   (押せばすぐ)、別の行へ動かすと強調はすぐ移り、子のメニューは submenu_close_delay 秒たってから閉じる。開いた子のメニューへ
//   斜めに動かしている間(前のフレームのカーソルと子のメニューの近い辺の2つの角の三角形の中を進んでいる間)は、途中の行に
//   触れても切り替えない(安全な三角形)。三角形の中で止まったら、そこから submenu_close_delay 秒で切り替える。
// - キーボード(一番奥のメニュー): ↑↓ は区切り線と使えない項目を飛ばして回る、Home / End、→ で子のメニューを開いて先頭へ、
//   ← で子のメニューを閉じる、Enter / Space で決める(子のメニューなら開く)、Esc で1段戻る(一番外なら閉じる)。
//   ゲームパッド: 十字キー・左スティック(押し続けると繰り返す)、A で決める、B で戻る。キーボードで開いた(source が keyboard / gamepad)なら
//   先頭の項目を選んだ状態で出す。
// - 閉じる: 選ぶ、外を押す(どの UI の上でも)、Esc。外を押した操作は、そのまま下の UI にも届く(ボタンを押す・別の所で右クリック
//   して開き直す。context_menu_style::block_outside なら閉じるだけ)。メニューを出した UI のフォーカスは元の要素のまま。
// - アクセスキー: 文字の "&F" の F(Windows と同じ。"&&" は & そのもの)。開いている間に文字キーを押すと、その字の項目を決める
//   (同じ字が2つ以上なら順に選ぶだけ)。アクセスキーの無い項目は、先頭の字が同じ項目を順に選ぶ(英数字だけ)。下線は
//   キーボード・ゲームパッドで開いたとき(か set_show_access_keys)だけ出す。
// - 見た目: 組み込みのスタイルシート(builtin_style()。ポップアップのレイヤーのウィジェットのレイヤーに足す)。アプリは ui_root::add_style_sheet() で
//   同じクラスの規則を足して変える(同じ詳しさならアプリが勝つ)。クラス menu(パネル)、menu-item(行。子のメニューを持てば
//   submenu。状態 :selected(強調)・:disabled・:checked)、menu-separator、menu-mark(チェックのマーク。文字の色で描く)、
//   menu-label、menu-shortcut、menu-arrow(子のメニューのマーク。文字の色)。直接書くのは位置・開く演出・スクロールバーだけ。
//   開くときは open_time 秒で薄い・少し小さい状態から広がる。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/repeat_timer.h"
#include "ne/ui/ui_root.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ne::ui
{
    // 項目の文字のアクセスキー("ファイル(&F)" → 文字 "ファイル(F)"、下線付きのスタイル "ファイル(<u>F</u>)"、キー 'F')
    struct access_label
    {
        std::string text;     // & を除いた文字列
        std::string markup;   // アクセスキーの字に下線を付けたリッチテキスト(ne/ui/rich_text.h。無ければ text をスタイルの形にしたもの)
        u32 key = 0;          // アクセスキー(大文字の英字か数字。無ければ 0)
    };
    access_label parse_access_label( std::string_view label );

    struct menu_item
    {
        u32 id = 0;              // 選んだときに context_menu::selected() が返す
        std::string label;
        std::string shortcut;    // 右に薄く出すショートカットの文字(表示だけ。キーは呼ぶ側が扱う)
        bool enabled = true;
        bool checked = false;    // チェックしている(左にマークを出す)
        bool separator = false;  // 区切り線にする(ほかの値は使わない)
        std::vector<menu_item> children;   // 子のメニューの項目(あれば子のメニューを開く。id は使わない)

        static menu_item action( u32 item_id, std::string item_label, std::string item_shortcut = {}, bool is_enabled = true );
        static menu_item check( u32 item_id, std::string item_label, bool is_checked, bool is_enabled = true );
        static menu_item submenu( std::string item_label, std::vector<menu_item> child_items, bool is_enabled = true );
        static menu_item divider();

        bool has_submenu() const noexcept { return !children.empty() && !separator; }
        bool selectable() const noexcept { return enabled && !separator; }
        friend bool operator==( const menu_item&, const menu_item& ) = default;
    };

    // 動き(見た目は組み込みのスタイルシート context_menu::builtin_style() と、アプリのスタイルシートの規則)
    struct context_menu_style
    {
        float edge_margin = 6.0f;           // 画面の端から空ける幅(論理ピクセル)
        float submenu_delay = 0.3f;         // 子のメニューを開くまでの時間(秒)
        float submenu_close_delay = 0.15f;  // 別の行へ動かしてから子のメニューを閉じるまで(秒。Windows と同じく少し残す)
        float open_time = 0.12f;      // 開くときのアニメーションの時間(秒。0 ならすぐ)
        float repeat_delay = 0.35f;   // ゲームパッドの十字キー・左スティックを押し続けたとき、繰り返し始めるまでの時間(秒)
        float repeat_interval = 0.1f;
        bool block_outside = false;   // 外を押したら閉じるだけで、下の要素には届けない
    };

    class context_menu final : public ui_popup, public document_component, non_copyable
    {
    public:
        explicit context_menu( ui_root& root, const context_menu_style& style = {} );
        ~context_menu();

        // position は物理ピクセル(画面の左上が原点)。開いていれば閉じてから開く
        // avoid を渡すと、その四角(メニューバーの項目など)に重ならないよう、入らなければその上に出す
        void open( std::vector<menu_item> items, glm::vec2 position, input_source source = input_source::pointer, const rect& avoid = {} );
        void open( std::vector<menu_item> items, const event& request ) { open( std::move( items ), request.position, request.source ); }
        // 開いているメニューの、id の項目を選んだ状態にする(キーで開いたドロップダウンを、今の値から始める)。無いか使えない項目なら何もしない
        void set_active_item( u32 item_id );
        // 開いている間に中身を替える(同じなら何もしない。違えば作り直し、子のメニューは閉じる)
        void set_items( std::vector<menu_item> items );
        void close();
        bool is_open() const noexcept { return !m_panels.empty(); }

        // 1 フレーム: ui_root::begin_frame() の後に呼ぶ(選んだ・キー。入力はポップアップのレイヤーのもの)
        void process();

        std::optional<u32> selected() const noexcept { return m_selected; }   // このフレームに選んだ項目の id(無ければ無し)
        // このフレームに、一番外のメニューで ← を押した(-1)か、子のメニューの無い項目で → を押した(+1)。メニューバーが隣へ移る
        int horizontal_request() const noexcept { return m_horizontal; }
        // アクセスキーの下線を出す(次に開くときから。キーボード・ゲームパッドで開けば出す)
        void set_show_access_keys( bool show ) noexcept { m_show_access_keys = show; }
        bool dismissed() const noexcept { return m_dismissed; }                // このフレームに、選ばずに閉じた(外を押した・Esc)
        bool dismissed_outside() const noexcept { return m_dismissed && m_outside; }   // 外を押して閉じた(ui_root が閉じた)
        bool animating() const noexcept;
        // 点(物理ピクセル)がメニューのパネルの上(直前のレイアウト)
        bool contains( glm::vec2 point ) const noexcept;
        document& doc() noexcept { return m_doc; }   // ポップアップのレイヤー(テスト・調べる用)
        const document& doc() const noexcept { return m_doc; }

        // 開いている(ui_popup の実装)
        bool popup_open() const noexcept override { return is_open(); }
        void popup_dismiss() override;
        bool popup_blocks_outside() const noexcept override { return m_style.block_outside; }
        bool popup_animating() const noexcept override { return animating(); }

        // 組み込みの見た目(初めて使うときに1回だけ読む。読んだ後は書き換えない)
        static const style_sheet& builtin_style();

        // 調べる・テスト用
        std::size_t depth() const noexcept { return m_panels.size(); }   // 開いているパネルの数(子のメニューを含む)
        node panel( std::size_t level ) const noexcept { return level < m_panels.size() ? m_panels[ level ].box : node{}; }
        node row( std::size_t level, std::size_t index ) const noexcept;
        int active( std::size_t level ) const noexcept { return level < m_panels.size() ? m_panels[ level ].active : -1; }
        node layer() const noexcept { return m_layer; }

    private:
        struct panel_state
        {
            const std::vector<menu_item>* items = nullptr;
            node box;
            std::vector<node> rows;   // items と同じ数(区切り線も)
            int active = -1;
            int owner = -1;           // 親のパネルの行(一番外は -1)
            glm::vec2 anchor = glm::vec2( 0.0f );   // 一番外: 開いた位置(物理ピクセル)
            glm::vec2 placed_at = glm::vec2( -1e9f );   // 置いた位置(論理ピクセル。layer の中)
            bool placed = false;
            bool reveal_active = false;   // キーで選んだ行が見えるよう、次に並べた後でずらす
            bool flip_x = false;      // 左へ出した
            bool flip_y = false;      // 上へ出した(一番外だけ)
            float age = 0.0f;         // 置いてからの時間(開く演出)
        };
        struct location
        {
            int level = -1;
            int row = -1;   // パネルの中でも行でなければ -1
        };

        bool after_layout() override;   // document_component: ポップアップのレイヤーを並べた後。置き直したら true
        void build( panel_state& p );
        void open_submenu( std::size_t level, int index, bool keyboard );
        void close_from( std::size_t level );   // level から奥のパネルを閉じる
        void set_active( std::size_t level, int index );
        void apply_animation( panel_state& p );
        void select( const menu_item& item );
        void activate( std::size_t level, int index, bool keyboard );   // 決める(子のメニューなら開く)
        void move_active( std::size_t level, int step );                // ↑↓(回る)
        void jump_active( std::size_t level, bool last );
        int first_selectable( const panel_state& p, bool last = false ) const noexcept;
        location locate( node n ) const noexcept;
        bool heading_to( std::size_t level, glm::vec2 from, glm::vec2 to ) const noexcept;   // level のパネルへ向かっている
        // process() の段
        void advance_animations( float delta_time );
        bool handle_releases();
        bool handle_keys( const platform::input_state& input );
        void handle_gamepads( std::span<const platform::gamepad_state> gamepads, float delta_time );
        void handle_pointer( glm::vec2 cursor, float delta_time );
        void leave_panels( location at, bool moved );
        void hover_row( location at, bool moved, glm::vec2 from, glm::vec2 cursor, float delta_time );
        bool wait_to_close_child( location at, bool changed, bool heading_to_child, float delta_time );
        void handle_key( platform::key k );
        void handle_access_key( std::size_t level, u32 key );

        ui_root& m_root;
        document& m_doc;          // ポップアップのレイヤー
        interaction& m_input;
        context_menu_style m_style;
        std::vector<menu_item> m_items;
        std::vector<panel_state> m_panels;
        node m_layer;
        std::optional<u32> m_selected;
        bool m_dismissed = false;
        bool m_outside = false;           // 外を押して閉じた
        bool m_dismiss_pending = false;   // ui_root が閉じた(次の process() で dismissed にする)
        int m_horizontal = 0;
        bool m_show_access_keys = false;
        bool m_access_keys_shown = false;   // 今のメニューで下線を出しているか
        rect m_avoid;
        bool m_keyboard = false;   // キーボード・ゲームパッドで動かしている(乗っている行で選び直さない)
        glm::vec2 m_last_cursor = glm::vec2( -1e9f );
        location m_hover;
        // 子のメニューを開く・閉じるのを待っている行
        location m_pending;
        float m_pending_time = 0.0f;
        // ゲームパッドの十字キーの繰り返し
        int m_pad_held = 0;   // 0: なし、1〜4: 上下左右
        repeat_timer m_pad_repeat;
    };
}
