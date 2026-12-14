#pragma once

// ヒエラルキーのパネル(scene_tab が持つ): シーンのエンティティの親子の木。外枠(editor_shell)の document の、ヒエラルキーの
// パネルの中身に作る。
//
// - 並べ方: 開いている所だけを 1 列にした行(字下げ・▸ / ▾・名前)。見えている行だけを要素にする(ui::virtual_list)。ルートはルートの並び(scene::roots())の順、
//   子は親子の並びの順。検索のフィールドに文字を入れている間は、名前に含むもの(英字は大文字と小文字を区別しない)を平らに並べ、親の名前を添える
// - 作り直すのは、親子・名前・エンティティの作成と破棄が変わったときだけ(registry のシグナル。毎フレームは作らない)。
//   親子の付け替えと並べ替えは transform の patch で知る(set_parent() / move_to_index() が patch する)。親と前の兄弟が同じなら作り直さない
// - 操作: クリックで選ぶ(空いた所は選択を外す)、▸ で開閉、ダブルクリックか F2 で名前を変える(Enter で決める、Esc でやめる、
//   外を押すと決める)、右クリックのメニュー(子を作成・アセットを配置・名前を変更・削除。空いた所なら作成・アセットを配置)、
//   「＋」で作成のメニュー、行のドラッグで親を付け替える・並べ替える(行の上下 1/4 なら兄弟としてその前か後に入れ、行の間に線を出す。
//   真ん中なら子に、空いた所ならルートに。ワールドのトランスフォームは保つ。自分と子孫の横や中には落とせない。ルートの並びは作った順なので、ルートの行と
//   検索中は子にするだけ)。パネルを最後に押していれば、↑↓ で選択を移し、← → で閉じる・開く(閉じていれば親へ)、Delete で子ごと消す、
//   Ctrl+D で子ごと複製する(元の直後。名前に番号を付ける。entity_duplicate.h)
// - コピー・切り取り・貼り付け: 下の copy() / cut() / paste()。右クリックのメニューにも(空いた所では貼り付けだけ)
// - 複数選択: Ctrl+クリックで足す・外す、Shift+クリック・Shift+↑↓ で起点からの範囲。削除・複製・ドラッグは選んだもの全部
//   (先祖を選んでいるものは先祖と一緒に)。選んでいる行を押してドラッグ・右クリックしても選びは変えない
// - 選んだものが外(シーンのクリックなど)で変わったら、親を開き、その行が見える所までスクロールする
// - registry と document はこれより長く生きること(シグナルにつなぐ。破棄で外す)

#include "ne/core/types.h"
#include "asset_services.h"
#include "editor_frame.h"
#include "field_commit.h"
#include "shared_style_sheet.h"
#include "ne/editor/selection.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/scene/component_registry.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/virtual_list.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ne::asset
{
    class asset_database;
    struct asset_entry;
}

namespace ne::editor
{
    struct hierarchy_row
    {
        entt::entity entity = entt::null;
        u32 depth = 0;             // 字下げ(検索中は 0)
        bool has_children = false;
        bool expanded = false;
    };

    struct hierarchy_context
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;         // 右クリックのメニュー(ポップアップのレイヤー)
        ui::node content;          // パネルの中身の要素
        const text_catalog& texts;
        entt::registry& registry;
        const scene::component_registry& components;
        const asset_services* assets = nullptr;   // あればプレハブとメッシュを置ける
        ui::clipboard* clipboard = nullptr;              // 検索と名前の入力フィールドのコピー・貼り付け
    };

    // ドラッグで落とす所
    enum class drop_place : u8
    {
        inside,   // 子にする(target が null ならルートへ)
        before,   // target の前の兄弟に
        after,    // target の後の兄弟に
    };

    struct drop_spot
    {
        entt::entity target = entt::null;
        drop_place place = drop_place::inside;
        friend bool operator==( const drop_spot&, const drop_spot& ) = default;
    };

    class hierarchy_panel final : non_copyable
    {
    public:
        explicit hierarchy_panel( const hierarchy_context& context );
        ~hierarchy_panel();
        hierarchy_panel( hierarchy_panel&& ) = delete;
        hierarchy_panel& operator=( hierarchy_panel&& ) = delete;

        // 1 フレーム: 外枠の begin_frame()(interaction::process() と ui_root::begin_frame())の後、document::update() の前。
        // raw はウィンドウの入力そのまま(パネルを最後に押したかを見る)、input は外枠のレイヤーの入力
        void process( const editor_frame& frame );

        // 入力フィールドに文字を打っている(ゲームと 3D の画面にキーを渡さない)
        bool typing() const noexcept;

        // ほかのパネル(アセット)からのドラッグ: frame.drag が置けるもの(プレハブとメッシュ)なら、カーソルの所に落とす所のマークを出す。
        // 離したら place_external(): 作ったエンティティ e を、そこ(行の上なら子、行の間なら兄弟、空いた所ならルートの最後)に入れて選ぶ。
        // ローカルのトランスフォームはそのまま。そこがパネルの上でなければ false(何もしない)
        bool place_external( entt::entity e, glm::vec2 cursor, selection& selected );

        // コピー・切り取り・貼り付け(Ctrl+C / Ctrl+X / Ctrl+V、Ctrl+Shift+V で子として。シーンのパネルと編集メニューからも)。
        // クリップボードにはシーンのファイルの形の文字(scene::save_entities())を置く。貼る所は選んでいるもの(主)の直後の兄弟か、
        // as_child なら主の子の最後、選んでいなければルートの最後。貼ったもの(ファイルのルート)を選ぶ。読めなければ警告を出して false
        bool copy( const selection& selected );
        bool cut( selection& selected );
        bool paste( selection& selected, bool as_child );
        // 選んでいるもの(と子)を消す(Delete。編集メニューからも)
        void destroy_selection( selection& selected );

        // 選んでいるもの(いくつかなら全部)を子ごと複製して選ぶ(Ctrl+D。シーンのパネルからも)。主をコピーしたもの(選んでいなければ null)
        entt::entity duplicate( selection& selected );

        // 調べる用
        std::span<const hierarchy_row> rows() const noexcept { return m_rows; }
        std::optional<u32> row_of( entt::entity e ) const noexcept;
        bool expanded( entt::entity e ) const { return m_expanded.contains( e ); }
        void set_expanded( entt::entity e, bool open );
        bool renaming() const noexcept { return m_renaming != entt::null; }
        bool active() const noexcept { return m_active; }
        u32 rebuild_count() const noexcept { return m_rebuilds; }
        ui::virtual_list& list() noexcept { return *m_list; }
        ui::text_field& search() noexcept { return *m_search; }
        ui::text_field& rename_field() noexcept { return *m_rename; }
        ui::node add_button() const noexcept { return m_add; }
        ui::context_menu& menu() noexcept { return m_menu; }
        std::optional<drop_spot> drop_spot_now() const noexcept { return m_drop; }
        entt::entity dragging() const noexcept { return m_drag; }   // ドラッグしている行(無ければ null。インスペクタのエンティティのフィールドに落とせる)
        ui::node drop_line() const noexcept { return m_drop_line; }

    private:
        struct row_nodes;   // 項目の要素の中(hierarchy_panel.cpp)

        void connect();
        void on_change( entt::registry&, entt::entity ) noexcept { m_dirty = true; }
        void on_transform( entt::registry&, entt::entity e ) { m_moved.push_back( e ); }
        bool parents_changed();
        void rebuild();
        void add_subtree( entt::entity e, u32 depth );
        void bind( ui::node item, u32 index );

        void reveal( entt::entity e );   // 先祖を開き、作り直した後にその行までスクロールする
        void select( selection& selected, entt::entity e, bool scroll = false );
        void refresh_entity( entt::entity e );   // その行を bind し直す(並んでいれば)
        void handle_events( const platform::input_state& input, selection& selected );
        void click_row( const platform::input_state& input, selection& selected, entt::entity e );
        void select_range( selection& selected, entt::entity to );
        std::vector<entt::entity> acting( const selection& selected, entt::entity row ) const;   // 消す・複製する・ドラッグするもの
        void handle_keys( const platform::input_state& input, selection& selected );
        void handle_key( const platform::text_event& t, selection& selected );
        void step_selection( selection& selected, std::optional<u32> row, bool down, bool extend );
        void collapse_or_select_parent( selection& selected, std::optional<u32> row );
        void expand_or_select_child( selection& selected, std::optional<u32> row );
        void handle_menu( selection& selected );
        void open_menu( std::optional<entt::entity> row, glm::vec2 position, ui::input_source source );
        void update_drag( const platform::input_state& input );
        std::optional<drop_spot> spot_at( glm::vec2 cursor ) const;
        void move_to( entt::entity dragged, const drop_spot& where, bool keep_world );
        void place_drop_line();
        void drop( selection& selected );

        entt::entity create_entity( entt::entity parent );
        void begin_rename( entt::entity e );
        void end_rename( bool commit );
        void place_rename_field();
        void destroy( std::span<const entt::entity> entities, selection& selected );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        entt::registry& m_registry;
        const scene::component_registry& m_components;
        const asset_services* m_assets;
        ui::clipboard* m_clipboard;
        shared_style_sheet m_sheet;
        ui::node m_content;
        ui::node m_add;
        ui::node m_scroll;
        ui::node m_empty;
        std::unique_ptr<ui::text_field> m_search;
        std::unique_ptr<ui::virtual_list> m_list;
        std::unique_ptr<ui::text_field> m_rename;
        ui::context_menu m_menu;

        // 行
        std::vector<hierarchy_row> m_rows;
        std::unordered_map<entt::entity, u32> m_row_index;
        std::unordered_set<entt::entity> m_expanded;
        std::string m_query;          // 検索の文字(小文字にしたもの)
        u64 m_shown_revision = ~u64( 0 );        // 行の見た目に付けている選択の revision()
        const selection* m_view = nullptr;       // 行の見た目に付ける選択(process() の間)
        entt::entity m_anchor = entt::null;      // Shift で範囲を選ぶときの起点(最後に普通に押した・Ctrl で押した行)
        u64 m_seen_revision = ~u64( 0 );         // 最後に見た selection::revision()
        entt::entity m_scroll_to = entt::null;   // 作り直した後にスクロールして見せる
        u32 m_rebuilds = 0;

        // 変化(registry のシグナル)
        std::vector<entt::scoped_connection> m_connections;
        bool m_dirty = true;
        std::vector<entt::entity> m_moved;                              // transform を patch したもの(親が変わったかを見る)
        struct placement
        {
            entt::entity parent = entt::null;
            entt::entity previous = entt::null;
            double order = 0.0;   // ルートの並びのキー
            friend bool operator==( const placement&, const placement& ) = default;
        };
        placement placement_of( entt::entity e ) const noexcept;
        std::unordered_map<entt::entity, placement> m_parents;          // 前に並べたときの親と前の兄弟(ルートなら並びのキー)

        // 操作
        bool m_active = false;                 // パネルを最後に押した(キーで動かす)
        entt::entity m_renaming = entt::null;
        field_commit m_rename_commit;           // 名前のフィールド(Enter か外を押すと決める)
        std::optional<entt::entity> m_menu_row;   // 開いているメニューの行(空いた所なら null のエンティティ)
        std::vector<const asset::asset_entry*> m_menu_assets;   // メニューの置けるアセットの項目(プレハブ、メッシュ)
        entt::entity m_drag = entt::null;      // ドラッグしている行
        std::vector<entt::entity> m_dragged;   // 一緒に動かすもの(選んだもののうち先祖を選んでいないもの。行の順)
        std::optional<drop_spot> m_drop;       // 落とす所
        std::optional<glm::vec2> m_external;   // ほかのパネルからのドラッグのカーソル
        ui::node m_drop_line;                  // 兄弟の間に入れるときの線
    };
}
