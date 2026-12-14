#pragma once

// インスペクタのパネル(scene_tab が持つ): 選んだエンティティのコンポーネントを、型の情報(scene::component_registry)
// から作った入力のウィジェット(ui::checkbox / number_field / dropdown / text_field)で見せて直す。外枠の document の、インスペクタの
// パネルの中身に作る。型ごとのパーツは inspector_fields.h(field_editor)、プレハブの上書きの一覧は prefab_marks。パネルは
// 行(名前・字下げ・コンテナの中身)・見出し・メニュー・ドラッグの受け渡し・いくつか選んだときのコピーを受け持つ。
//
// - 上: 名前のフィールド(Enter か外を押すと決める)と番号。いくつか選んでいれば「n 個を選択(主: 名前)」
// - コンポーネントごとに見出し(押すと畳む。右クリックで外す)と項目。一番下に「コンポーネントを追加」
// - 型ごと: bool はチェック、整数と小数は数のフィールド(ドラッグか打ち込み)、vec は X Y Z W の数のフィールド、quat はオイラー角(度)、列挙型は
//   ドロップダウン、文字列は入力フィールド、構造体は字下げした項目、optional はチェックと中身、variant は選択肢と中身、GUID は見せるだけ
// - 配列: 「n 個」と「＋」(最後に足す)。要素は [0] [1] …。要素の名前を右クリックで 上へ・下へ・複製・削除
// - ウィジェットの名前のある項目(reflect::field_info::editor)はそのウィジェットが中身も見せる(mesh_renderer::materials はサブメッシュの数のフィールド)。
//   edited のある項目を直したら、同じ操作で所有者を直す(メッシュを替えるとマテリアルの差し替えを外す)
// - アセットのフィールド: アイコン・ファイル名(読み込み中・失敗のマーク)・×(空にする)。押すと同じ種類のアセットの一覧。アセットのパネルから
//   ドラッグして離しても入る(種類が合うフィールドだけ。ドラッグ中は入るフィールドの枠を光らせる)
// - エンティティのフィールド: 名前と ×。ダブルクリックで指す先を選ぶ。ヒエラルキーの行をドラッグして離すと入る
// - プレハブ: インスタンスのルートなら名前・上書きの数と 作り直す・上書きをすべて戻す・解除。パーツなら「プレハブのパーツ」と ルートを選択。
//   上書きした項目は名前を太く、左に青いマーク。足したコンポーネントは見出しにマーク。項目・見出しの右クリックで プレハブに戻す。
//   外したコンポーネントは一番下に 付け直す
// - 作り直すのは、選んだもの・見せるコンポーネント・optional の有無・variant の選択肢が変わったときだけ。値は毎フレーム、
//   人が直しているフィールドを除いて、変わった所だけコピーする
// - いくつか選んでいれば、全部が持つコンポーネント(名前を除く)だけ。直した一番上の項目をほかにもコピーする(entity_state_codec::
//   copy_field())。コンポーネントの付け外しは 1 つのときだけ
// - registry と document はこれより長く生きること

#include "ne/asset/asset_database.h"
#include "ne/core/types.h"
#include "editor_frame.h"
#include "field_commit.h"
#include "inspector_fields.h"
#include "shared_style_sheet.h"
#include "ne/editor/prefab_marks.h"
#include "ne/editor/selection.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/prefab.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/widgets.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace ne::editor
{
    struct inspector_panel_context
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;           // ドロップダウンとメニュー(ポップアップのレイヤー)
        ui::node content;            // パネルの中身の要素
        const text_catalog& texts;
        entt::registry& registry;
        const scene::component_registry& components;
        const asset_services* assets = nullptr;   // アセットのフィールド・プレハブの名前と一覧(無ければ GUID)
        ui::clipboard* clipboard = nullptr;
    };

    class inspector_panel final : non_copyable
    {
    public:
        explicit inspector_panel( const inspector_panel_context& context );
        ~inspector_panel();
        inspector_panel( inspector_panel&& ) = delete;
        inspector_panel& operator=( inspector_panel&& ) = delete;

        // 1 フレーム: 外枠の begin_frame() の後、document::update() の前。ドラッグしているもの(frame.drag)をフィールドに落とせる
        void process( const editor_frame& frame );

        bool typing() const noexcept;        // 入力フィールドに打っている(ゲームと 3D の画面にキーを渡さない)
        bool interacting() const noexcept;   // 数をドラッグしているか打っている(元に戻すで 1 つにまとめる)

        // 調べる用
        u32 rebuild_count() const noexcept { return m_rebuilds; }
        ui::node find_label( std::string_view label ) const;   // 項目の名前の文字の要素(最初のもの。無ければ空)
        ui::node editor_of( std::string_view label ) const;    // その項目の入力のウィジェットの要素(数のフィールドが並ぶなら最初のもの)
        ui::node section_header( std::string_view component ) const;
        ui::dropdown* dropdown_of( std::string_view label ) const;   // その項目のドロップダウン(無ければ nullptr)
        ui::node name_box() const noexcept { return m_name ? m_name->box() : ui::node{}; }
        ui::node add_button() const noexcept { return m_add; }
        ui::node button( std::string_view text ) const;       // 文字が text のボタン(プレハブの操作・付け直す)
        ui::node array_add( std::string_view label ) const;   // 配列の「＋」
        ui::node clear_of( std::string_view label ) const;    // アセット・エンティティのフィールドの ×
        ui::node label_box( std::string_view label ) const;   // 項目の名前の箱(右クリックのメニュー)
        bool overridden( std::string_view label ) const;      // 上書きのマークが付いている(一番上の項目)
        bool drop_target( std::string_view label ) const;     // ドラッグ中に入れられるフィールド
        ui::context_menu* menu_of( std::string_view label ) const;   // その項目のウィジェットが出すメニュー(アセットの一覧・ドロップダウン)
        field_editor* slot_of( std::string_view label, std::size_t index ) const;   // フィールドの並ぶウィジェット(mesh_renderer::materials)のフィールド
        bool added_mark( std::string_view component ) const;  // 見出しの「追加」のマークが見えている
        ui::context_menu& menu() noexcept { return m_menu; }
        bool collapsed( std::string_view component ) const { return m_collapsed.contains( std::string( component ) ); }

    private:
        struct step
        {
            enum class kind_t : u8
            {
                field,
                optional,
                variant,
                element,
            } kind = kind_t::field;
            const reflect::field_info* field = nullptr;
            const reflect::type_info* container = nullptr;
            std::size_t index = 0;   // element
        };

        // 1 つの項目の行: 名前と、型ごとのウィジェット(構造体の見出しならウィジェットは無し)
        struct binding
        {
            const scene::component_info* component = nullptr;
            std::optional<std::size_t> top_field;   // 一番上の項目の番号(ほかの選んだものへコピーする)
            std::vector<step> path;
            const reflect::type_info* type = nullptr;
            ui::node row;
            ui::node label;        // 名前の箱(右クリック)
            ui::node label_text;
            std::optional<std::size_t> element;   // 配列の要素の行なら番号
            std::unique_ptr<field_editor> editor;
            bool drop_ok = false;   // ドラッグしているものを入れられる(マークを付けた)
        };

        struct section
        {
            const scene::component_info* component = nullptr;
            ui::node header;
            ui::node body;
            ui::node added;   // 「追加」のマーク(プレハブに無いコンポーネント)
        };

        enum class button_action : u8
        {
            rebuild,
            revert_all,
            unpack,
            select_root,
            restore,
        };

        struct action_button
        {
            ui::node box;
            button_action action = button_action::rebuild;
            std::string component;   // restore
        };

        enum class menu_kind : u8
        {
            section,
            add,
            field,
        };

        std::string signature() const;
        void signature_of( std::string& out, const reflect::type_info& type, const void* value ) const;
        void rebuild();
        void clear();
        void build_header();
        void build_prefab();
        ui::node make_button( ui::node parent, std::string_view text, button_action action, std::string component = {} );
        void build_fields( ui::node parent, const scene::component_info& c, std::optional<std::size_t> top, std::vector<step> path,
                           const reflect::type_info& type, void* value, std::string_view label, u32 depth );
        binding& add_row( ui::node parent, const scene::component_info& c, std::optional<std::size_t> top, std::vector<step> path,
                          const reflect::type_info& type, std::string_view label, u32 depth );
        void* resolve( const scene::component_info& c, std::span<const step> path, entt::entity e ) const;   // e のコンポーネントの中の道のりの先
        void* address( const binding& b ) const { return resolve( *b.component, b.path, m_entity ); }
        // 項目の所有者(行の道のりの 1 つ前。field_editor::set_owner())
        const void* owner( const binding& b ) const
        {
            return b.path.empty() ? nullptr : resolve( *b.component, std::span( b.path ).first( b.path.size() - 1 ), m_entity );
        }
        void write_back( const binding& b );   // touch とほかの選んだものへのコピー
        void sync_name();
        void refresh_overrides();
        void mark_overrides();
        void process_fields();
        void handle_buttons();
        void handle_sections();
        void handle_drop( const editor_frame& frame );
        void handle_menu();
        void open_field_menu( std::size_t index, const ui::event& request );
        const binding* find_binding( std::string_view label ) const;

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        entt::registry& m_registry;
        const scene::component_registry& m_components;
        ui::clipboard* m_clipboard;
        field_services m_services;
        shared_style_sheet m_sheet;
        shared_style_sheet m_field_sheet;
        ui::node m_content;
        ui::node m_scroll;
        ui::node m_body;
        ui::node m_add;
        std::unique_ptr<ui::text_field> m_name;
        field_commit m_name_commit;   // Enter か外を押すと決める
        ui::context_menu m_menu;

        entt::entity m_entity = entt::null;          // 主
        std::vector<entt::entity> m_others;          // ほかに選んでいるもの
        std::string m_signature;
        std::vector<std::unique_ptr<binding>> m_bindings;
        std::vector<section> m_sections;
        std::set<std::string> m_collapsed;
        std::string m_menu_component;                // 右クリックした見出し
        std::vector<const scene::component_info*> m_menu_add;   // 追加のメニューの項目
        std::size_t m_menu_binding = 0;              // field のメニューを開いた項目
        menu_kind m_menu_kind = menu_kind::section;
        bool m_reshape = false;                      // 形が変わった(作り直す)
        entt::entity m_select = entt::null;          // 選び直す(エンティティのフィールドのダブルクリック・ルートを選択)

        std::vector<action_button> m_buttons;
        ui::node m_override_count;                   // 「上書き n 件」
        prefab_marks m_marks;                        // 選んだものがプレハブのルート・パーツなら、上書きの一覧
        float m_override_timer = 0.0f;
        bool m_drag_shown = false;
        u32 m_rebuilds = 0;
    };
}
