#pragma once

// ドッキング: パネルを左右・上下に分けて並べ、同じ場所のパネルはタブにまとめる。
//
// - ui::dock_layout: 配置の木(データだけ。描かない、入力も読まない)。節は「分割」(左右か上下、1 つ目の割合、子 2 つ)か
//   「タブの集まり」(パネルの名前の並びと、選んでいるタブ)。パネルは名前(英小文字・数字・_ . -)で呼ぶ。文字列に保存して読める。
// - ui::dock_space: 配置を ui::document に描き、タブを押して選ぶ・ドラッグで動かす・境界線で大きさを変える・× で閉じる。
//   パネルの中身はアプリが add_panel() の返す要素に作る(配置が変わっても中身の要素は消さずに動かす)。3D の画面のように
//   要素でない中身は content_bounds() の四角に描く。
//
//   ui::dock_space dock( doc, input, parent );
//   const ui::node inspector = dock.add_panel( "inspector", "インスペクタ" );   // 中身を inspector の子に作る
//   ui::dock_layout layout;
//   layout.dock( "scene", ui::dock_layout::none, ui::dock_side::center );
//   layout.dock( "inspector", ui::dock_layout::none, ui::dock_side::right, 0.25f );
//   dock.set_layout( std::move( layout ) );
//   // 毎フレーム: input.process() の後(入力は作るときに渡した interaction から読む)
//   dock.process();
//   if( dock.changed() ) { save( dock.saved_layout().save() ); }
//
// 開いたファイルのように後から足して消すパネルは add_panel( id, title, { .confirm_close = true, .saved = false } ) で足し、show_beside()
// で出す。× は close_requests() に出るので、確認してから remove_panel() する。
//
// ドラッグして落とす先: パネルの中身の上下左右の端(edge_zone の割合)はその側に分けて入れる、真ん中はタブとして足す、
// タブの列はその位置にタブとして入れる、全体の端(root_edge)は全体を分けて入れる。落とすと入る所を半透明の四角で見せる。Esc でやめる。
// 見た目は組み込みのスタイルシート(builtin_style()。背景はパネルの中身とタブの列だけに塗る: 中身を透明にすると後ろが見える)。クラス: dock-space、dock-split(.horizontal / .vertical)、dock-splitter、
// dock-group、dock-tabs、dock-tab(.active。乗ると :hover)、dock-tab-title、dock-tab-close、dock-body、dock-panel、dock-preview。
//
// スレッド: ゲームスレッドで使う。

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::ui
{
    enum class dock_side : u8
    {
        left,
        right,
        top,
        bottom,
        center,   // タブとして足す(真ん中)
    };

    class dock_layout
    {
    public:
        using node_id = u32;
        static constexpr node_id none = ~0u;

        enum class node_kind : u8
        {
            split,
            tabs,
        };

        struct dock_node
        {
            node_kind kind = node_kind::tabs;
            node_id parent = none;
            // 分割
            bool vertical = false;   // false: 左右に並べる、true: 上下に並べる
            float ratio = 0.5f;      // 1 つ目(左・上)の大きさの割合
            node_id first = none;
            node_id second = none;
            // タブの集まりのとき: パネルの名前(タブの順)
            std::vector<std::string> panels;
            u32 active = 0;
        };

        // 閉じたパネルを戻す所(remove() が返す): neighbor のある集まりから depth 段上の節(隣にあった部分木)の side に
        // share の割合で(center ならその集まりにタブとして)。beside() で節を引く
        struct placement
        {
            std::string neighbor;
            dock_side side = dock_side::center;
            float share = 0.5f;
            u32 depth = 0;
            friend bool operator==( const placement&, const placement& ) = default;
        };

        static constexpr float min_ratio = 0.05f;
        static constexpr float max_ratio = 0.95f;

        bool empty() const noexcept { return m_root == none; }
        node_id root() const noexcept { return m_root; }
        const dock_node& at( node_id id ) const noexcept { return m_nodes[ id ]; }
        bool alive( node_id id ) const noexcept { return id < m_nodes.size() && m_alive[ id ]; }

        node_id group_of( std::string_view panel ) const noexcept;   // パネルがいるタブの集まり(無ければ none)
        bool contains( std::string_view panel ) const noexcept { return group_of( panel ) != none; }
        std::vector<std::string> panels() const;                     // パネルの名前を木の順に返す(左・上から)
        std::vector<node_id> groups() const;                         // タブの集まりのノードを木の順に返す
        std::string_view active_panel( node_id group ) const noexcept;
        bool is_active( std::string_view panel ) const noexcept;     // パネルが、自分の集まりで選ばれている(見えている)

        // placement の節(neighbor が無ければ none)
        node_id beside( const placement& where ) const noexcept;

        // panel を target(節。none なら全体。center のときはタブの集まり)の side に入れる。share は新しい側の割合。center ならタブとして最後に足して選ぶ。
        // panel が既にあれば動かす(自分 1 つだけの集まりの端には動かせない: 何もしない)。名前が使えなければ何もせず false
        bool dock( std::string_view panel, node_id target, dock_side side, float share = 0.5f );
        // タブとして group の index の前に入れて選ぶ(同じ集まりの中なら並べ替え)
        bool insert_tab( std::string_view panel, node_id group, std::size_t index );
        // 外す(集まりが空になれば分割を畳む)。戻す所を返す(最後の 1 つなら無し)
        std::optional<placement> remove( std::string_view panel );
        void activate( std::string_view panel );
        void set_ratio( node_id split, float ratio );   // 分割の割合を変える(min_ratio〜max_ratio に収める)

        // 保存: "(split h 0.2 (tabs 0 hierarchy) (tabs 1 scene game))"。空なら ""
        std::string save() const;
        static result<dock_layout> load( std::string_view text );

        static bool valid_name( std::string_view panel ) noexcept;

        friend bool operator==( const dock_layout& a, const dock_layout& b ) { return a.save() == b.save(); }

    private:
        node_id allocate( dock_node n );
        void release( node_id id ) noexcept;
        void replace_child( node_id parent, node_id from, node_id to ) noexcept;   // parent が none ならルート
        std::string first_panel( node_id id ) const;
        void collect( node_id id, std::vector<node_id>& out ) const;
        void save_node( node_id id, std::string& out ) const;

        std::vector<dock_node> m_nodes;
        std::vector<u8> m_alive;
        std::vector<node_id> m_free;
        node_id m_root = none;
    };

    // パネルごとの扱い(add_panel())
    struct dock_panel_options
    {
        bool closable = true;        // タブに × を出す
        bool confirm_close = false;  // × ですぐ閉じず、close_requests() に出す(アプリが確認して remove_panel() / hide())
        bool saved = true;           // saved_layout() に入れる(開いたファイルのように、次に起動したときに無いものは false)
    };

    struct dock_space_options
    {
        float tab_height = 28.0f;    // タブの列の高さ(論理ピクセル)
        float splitter = 5.0f;       // 境界線の当たり判定の太さ(論理ピクセル。線は 1px で描く)
        float min_size = 80.0f;      // 境界線のドラッグで縮められる最小の大きさ(論理ピクセル)
        float edge_zone = 0.25f;     // ドラッグでパネルの端とみなす範囲(パネルの大きさに対する割合)
        float root_edge = 24.0f;     // ドラッグで全体の端とみなす幅(論理ピクセル)
        float root_share = 0.25f;    // 全体の端に落としたときに分ける割合
    };

    class dock_space final : non_copyable
    {
    public:
        dock_space( document& doc, interaction& input, node parent, const dock_space_options& options = {} );
        ~dock_space();
        dock_space( dock_space&& ) = delete;
        dock_space& operator=( dock_space&& ) = delete;

        // パネルを登録して中身の要素を返す(縦に並べるコンテナ。配置に入るまでは見えない)。同じ名前は 2 度登録しない
        node add_panel( std::string_view id, std::string_view title, const dock_panel_options& options = {} );
        // 登録を消す(配置から外し、中身の要素も消す。戻す所も忘れる)
        void remove_panel( std::string_view id );
        void set_title( std::string_view id, std::string_view title );
        node content( std::string_view id ) const noexcept;

        // 配置を替える(登録していないパネルは外す)
        void set_layout( dock_layout next );
        const dock_layout& layout() const noexcept { return m_layout; }

        void show( std::string_view id );   // 閉じたパネルを前の場所(無ければ右)に出して選ぶ。出ていれば選ぶだけ
        void hide( std::string_view id );   // パネルを閉じる(戻す所を覚える)
        // neighbor のいるタブの集まりにタブとして出して選ぶ(neighbor が出ていなければ show() と同じ)
        void show_beside( std::string_view id, std::string_view neighbor );
        bool shown( std::string_view id ) const noexcept { return m_layout.contains( id ); }
        bool visible( std::string_view id ) const noexcept;        // パネルが出ていて、自分の集まりで選ばれている
        rect content_bounds( std::string_view id ) const noexcept; // 中身の四角(物理ピクセル。直前のレイアウト。見えなければ空)
        std::string_view panel_at( glm::vec2 point ) const noexcept;   // 点(物理ピクセル)の下の、見えているパネルの中身(無ければ空)

        // interaction::process() の後に呼ぶ(タブ・× の押下、境界線とタブのドラッグ)
        void process();
        bool changed() const noexcept { return m_changed; }        // このフレームに、使う人が配置を変えた(保存するとよい)
        // このフレームに × を押した、confirm_close のパネル
        std::span<const std::string> close_requests() const noexcept { return m_close_requests; }
        // 保存する配置(saved でないパネルを外したもの)
        dock_layout saved_layout() const;
        bool dragging_tab() const noexcept { return !m_drag.panel.empty(); }
        bool animating() const noexcept { return dragging_tab(); }

        node root() const noexcept { return m_root; }
        node tab( std::string_view id ) const noexcept;            // タブの要素(テスト・調べる用)
        node splitter( dock_layout::node_id split ) const noexcept;
        node preview() const noexcept { return m_preview; }

        static const style_sheet& builtin_style();

    private:
        struct panel_entry
        {
            std::string id;
            std::string title;
            node content;
            node tab;     // 今の配置のタブ(無ければ空)
            node title_text;
            node close;
            dock_panel_options options;
        };
        struct group_nodes
        {
            dock_layout::node_id id = dock_layout::none;
            node box;
            node strip;
            node body;
        };
        struct split_nodes
        {
            dock_layout::node_id id = dock_layout::none;
            node box;
            node first;
            node bar;
            node second;
        };
        struct drop_target
        {
            dock_layout::node_id group = dock_layout::none;   // none なら全体
            dock_side side = dock_side::center;
            std::optional<std::size_t> tab_index;             // タブの列に落とす
            rect area;                                         // 見せる四角(物理ピクセル)
            bool valid = false;
        };
        struct tab_drag
        {
            std::string panel;
            drop_target target;
        };

        panel_entry* find( std::string_view id ) noexcept;
        const panel_entry* find( std::string_view id ) const noexcept;
        void rebuild();
        node build( dock_layout::node_id id, node parent );
        void apply_ratio( const split_nodes& s );
        void refresh_tabs();   // 選んでいるタブと見える中身
        void handle_clicks();
        void handle_splitters();
        void handle_tab_drag();
        drop_target find_target( glm::vec2 point ) const;
        void show_preview( const drop_target& target );
        void apply_drop( const std::string& panel, const drop_target& target );
        const group_nodes* group_at( glm::vec2 point ) const noexcept;
        std::string_view panel_of_tab( node n ) const noexcept;

        document& m_doc;
        interaction& m_input;
        dock_space_options m_options;
        node m_root;      // 全体の要素
        node m_tree;      // 配置の木のルートの要素
        node m_parking;   // 配置に無いパネルの中身を置く(見えない)
        node m_preview;   // 落とす先の四角
        dock_layout m_layout;
        std::vector<panel_entry> m_panels;
        std::vector<group_nodes> m_groups;
        std::vector<split_nodes> m_splits;
        std::unordered_map<std::string, dock_layout::placement> m_hints;   // 閉じたパネルを戻す所
        tab_drag m_drag;
        std::vector<std::string> m_close_requests;
        bool m_changed = false;
    };
}
