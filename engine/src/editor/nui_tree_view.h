#pragma once

// UI のファイル(.nui)の要素の木とウィジェットの帯(ui_layout_document の左の列)。見せて、押す・ドラッグを「直し方」(nui_tree_action)にして返す。
// .nui を書き換えるのは呼ぶ側(返したら rebuild() で作り直す)。
//
// - ウィジェットの帯(左の縦の列。見出しは「要素」「ウィジェット」「ひな形」): nui_parts の並び。押すと選んだ要素の所(nui_place_for_new())に足す。ドラッグして落とすとそこに足す
// - 要素の木: タグ・#id・.class(入れ子は字下げ)。押すと選ぶ。右クリックでメニュー。ドラッグで動かす。
//   一番外の要素の後に、テンプレートごとの見出しとその中の要素
// - 落とす所: 木の行の上 1/4 は前、下 1/4 は後、真ん中は子の最後(子を持てない要素なら前か後)、行の無い所は一番外の最後。
//   プレビューは点の下の要素の子の最後(子を持てなければ後ろ)。テクスチャ(アセットのパネルから)は <image> の上なら当てる(src を替える)
// - キー(最後に押したのが左の列かプレビューで、入力フィールドに打っていないとき): ↑↓ で前後の行、← で親、→ で最初の子を選ぶ。
//   Delete で消す、Ctrl+D で複製、Ctrl+C・Ctrl+X でコピーする・切り取る(.nui の文字のまま)、Ctrl+V で貼る(nui_place_for_new() の所)、
//   F2 で id を直す
// - .nui を直せない間(ui_preview::editable() でない)は、帯は灰色で、ドラッグ・落とす・直すキーはしない(選ぶ・コピーするはする)
// - 下に書き間違いの数と最初の 1 つ

#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include "editor_frame.h"
#include "nui_source.h"
#include "ui_preview.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ne::editor
{
    // 帯の見出しごとのまとまり
    enum class nui_part_group : u8
    {
        element,
        widget,   // 入力のウィジェット
        preset,   // ひな形
    };

    // 足せるもの(帯とメニューの並び)。snippet の {} に text_key の訳を入れる(文字のあるもの)
    struct nui_part
    {
        std::string_view name;
        std::string_view snippet;
        std::string_view text_key;
        std::string_view icon;   // ne/ui/icons.h
        nui_part_group group = nui_part_group::element;
    };
    inline constexpr std::array<nui_part, 17> nui_parts = { {
        { "box", "<box/>", {}, "cube" },
        { "text", "<text>{}</text>", "ui_layout.new_text", "font" },
        { "image", "<image/>", {}, "image" },
        { "icon", "<icon name=\"play\"/>", {}, "sparkles" },
        { "slot", "<slot/>", {}, "grid" },
        { "checkbox", "<checkbox>{}</checkbox>", "ui_layout.new_text", "check", nui_part_group::widget },
        { "slider", "<slider max=\"100\" step=\"1\" value=\"50\" style=\"width: 160px\"/>", {}, "move", nui_part_group::widget },
        { "number-field", "<number-field style=\"width: 80px\"/>", {}, "pencil", nui_part_group::widget },
        { "text-field", "<text-field placeholder=\"{}\" style=\"width: 160px; height: 28px; padding: 0 8px; border: 1px #ffffff40; border-radius: 4px\"/>",
          "ui_layout.new_text", "font", nui_part_group::widget },
        { "dropdown", "<dropdown style=\"width: 160px\"><option>{}</option></dropdown>", "ui_layout.new_option", "chevron-down", nui_part_group::widget },
        { "radio-group", "<radio-group><option>{}</option></radio-group>", "ui_layout.new_option", "target", nui_part_group::widget },
        { "tabs", "<tabs><page label=\"{}\"/></tabs>", "ui_layout.new_page", "layers", nui_part_group::widget },
        { "progress-bar", "<progress-bar value=\"0.5\" style=\"width: 160px\"/>", {}, "contrast", nui_part_group::widget },
        { "button", "<box class=\"button\"><text>{}</text></box>", "ui_layout.new_button", "target", nui_part_group::preset },
        { "row", "<box style=\"flex-direction: row\"/>", {}, "layers", nui_part_group::preset },
        { "column", "<box style=\"flex-direction: column\"/>", {}, "list", nui_part_group::preset },
        { "panel", "<box class=\"panel\"/>", {}, "file", nui_part_group::preset },
    } };
    // 木の行のアイコンと色のマーク(ul-kind-<kind>)
    struct nui_tag_look
    {
        std::string_view icon;
        std::string_view kind;
    };
    nui_tag_look nui_look_of( const ui::markup_element& e ) noexcept;
    const nui_part* find_nui_part( std::string_view name ) noexcept;
    std::string nui_part_snippet( const nui_part& part, const text_catalog& texts );
    // 新しい要素を足す所: 選んだ要素の子の最後(子を持てなければ後ろ)、選んでいなければ一番外の最後
    nui_place nui_place_for_new( const nui_source& source, std::optional<u32> selected );

    // 木で決めた直し(1 フレームに 1 つ)
    struct nui_tree_select
    {
        u32 element = 0;
    };
    struct nui_tree_insert
    {
        std::string snippet;   // 1 つの要素
        std::string name;      // 元に戻すの名前(ウィジェット・タグ)
        nui_place place;
    };
    struct nui_tree_move
    {
        u32 element = 0;
        nui_place place;   // 今の並びでの番号
    };
    struct nui_tree_set_source   // <image> の src を替える
    {
        u32 element = 0;
        std::string source;
    };
    struct nui_tree_menu   // 右クリック
    {
        u32 element = 0;
        glm::vec2 position = glm::vec2( 0.0f );
    };
    struct nui_tree_remove
    {
        u32 element = 0;
    };
    struct nui_tree_duplicate
    {
        u32 element = 0;
    };
    struct nui_tree_copy
    {
        u32 element = 0;
        bool cut = false;
    };
    struct nui_tree_paste
    {
        nui_place place;
    };
    struct nui_tree_rename   // id を直す(インスペクタのフィールドへ)
    {
        u32 element = 0;
    };
    struct nui_tree_translate   // 下の帯の「訳の無いキー」を押した(最初のキーをローカライズのタブで直す)
    {
        std::string key;
    };
    using nui_tree_action = std::variant<nui_tree_select, nui_tree_insert, nui_tree_move, nui_tree_set_source, nui_tree_menu, nui_tree_remove,
                                         nui_tree_duplicate, nui_tree_copy, nui_tree_paste, nui_tree_rename, nui_tree_translate>;

    class nui_tree_view final : non_copyable
    {
    public:
        // parent の子に帯・木・書き間違いを作る。preview は読むだけ(並び・直せるか・プレビューの点の下の要素)
        nui_tree_view( ui::document& doc, const text_catalog& texts, ui::node parent, const ui_preview& preview );
        ~nui_tree_view();
        nui_tree_view( nui_tree_view&& ) = delete;
        nui_tree_view& operator=( nui_tree_view&& ) = delete;

        static std::string_view style_text() noexcept;

        void rebuild();   // preview の .nui が変わった(行・帯・書き間違い。選んだ要素のマークも)
        void show_selected( std::optional<u32> element );
        // 訳の無い "@キー" の要素(行にマーク、書き間違いが無ければ下の帯に数)。同じなら何もしない
        void show_missing( std::vector<std::pair<u32, std::string>> missing );
        // このフレームのイベント(input.events())、アセットのパネルから持ってきているもの(frame.drag)、キー(frame.input。keys: 入力フィールドに
        // 打っていない・メニューが開いていない)
        std::optional<nui_tree_action> process( const ui::interaction& input, const editor_frame& frame, bool keys );
        // 押した所を覚える(最後に押したのが左の列かプレビューならキーを受ける)。呼ぶ側が早く戻ることがあるので process() とは別
        void note_press( const platform::input_state& raw );
        bool active() const noexcept { return m_active; }

        ui::node row( u32 element ) const noexcept;
        ui::node message() const noexcept { return m_message; }   // 下の帯(書き間違い・訳の無いキー)
        ui::node palette() const noexcept { return m_palette; }
        ui::node part( std::string_view name ) const noexcept;

    private:
        enum class drop_place : u8
        {
            before,
            after,
            inside,
            onto,   // その要素に当てる(テクスチャを <image> に)
        };
        struct drop_spot
        {
            std::optional<u32> target;   // 無ければ一番外の最後
            drop_place place = drop_place::inside;
        };
        // 持っているもの: 木の行、ウィジェット、テクスチャ(アセットのパネルから)
        using held = std::variant<u32, const nui_part*, const asset::asset_entry*>;
        struct row_entry
        {
            u32 element = 0;
            ui::node box;
        };

        void add_rows( u32 element, u32 depth );
        void refresh_message();
        std::optional<u32> row_at( ui::node target ) const;
        const nui_part* part_at( ui::node target ) const;
        std::optional<drop_spot> spot_at( glm::vec2 point, const held& item ) const;
        nui_place place_of( const drop_spot& spot ) const;
        void show_drop( std::optional<drop_spot> spot );
        std::optional<nui_tree_action> drop( const held& item, glm::vec2 point ) const;
        void show_ghost( const std::optional<held>& item, glm::vec2 point );   // 持っているものの札(カーソルの横)
        std::optional<nui_tree_action> key( const platform::text_event& t ) const;

        ui::document& m_doc;
        const text_catalog& m_texts;
        const ui_preview& m_preview;
        ui::node m_pane;
        ui::node m_palette;
        std::vector<std::pair<const nui_part*, ui::node>> m_parts;
        ui::node m_tree;
        ui::node m_message;
        ui::node m_message_text;
        bool m_message_links = false;   // 下の帯が訳の無いキー(押せる)
        ui::node m_ghost;   // 持っているものの札(document の一番外。当たり判定しない)
        ui::node m_ghost_text;
        std::vector<row_entry> m_rows;
        std::optional<held> m_held;   // この木で始めたドラッグ(行・ウィジェット)
        bool m_showing = false;       // 落とす所を出している
        bool m_active = false;
        std::vector<std::pair<u32, std::string>> m_missing;
    };
}
