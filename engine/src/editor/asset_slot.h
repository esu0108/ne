#pragma once

// 種類を決めたアセットのフィールド(タブやインスペクタのウィジェット): [アイコン] ファイル名 × の箱と、その後ろの注意の文字。箱を押すとその種類の
// 一覧(先頭は「空」。元ファイルの名前)、アセットのパネルからその種類を落とすと入れる、× で空にする。値は所有者が持ち、フィールドは見せて、
// 人が変えたら changed() で知らせる(次の process() で消える)。
//
//   asset_slot slot( { .doc = doc, .input = input, .root = root, .parent = row, .type = "render_pipeline",
//                      .empty_text = texts( "runtime.standard" ), .missing_text = texts( "runtime.missing" ), .assets = &services } );
//   slot.show( id );                       // 置き場に無ければ「GUID(missing_text)」。note があれば名前の後ろに「(note)」
//   slot.set_fallback( mesh_default );     // 空のフィールドで代わりに使われるもの: 空のフィールドは「名前(fallback_note)」
//   slot.process( frame );   if( const auto next = slot.changed() ) { ...*next... }   // 無効な GUID は空に
//
// 落とすのを所有者が決めるとき(インスペクタ)は、引数の無い process() で押したものだけを受け、accepts() / mark_drop() を所有者が呼ぶ。

#include "ne/core/guid.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/ui_root.h"

#include "asset_services.h"
#include "editor_frame.h"
#include "shared_style_sheet.h"

#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    struct asset_slot_desc
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;
        ui::node parent;
        std::string type;           // 入れられるアセットの種類(asset_entry::type)
        std::string empty_text;     // 空のときの文字(一覧の先頭にも)
        std::string missing_text;   // GUID が一覧に無いときに GUID の後ろに付ける文字
        std::string fallback_note;  // 空のフィールドで代わりに使われるもの(set_fallback)の名前の後ろに付ける文字
        std::string icon;           // 名前の前のアイコン(空なら無し)
        const asset_services* assets = nullptr;   // 一覧と名前(無ければ一覧は空、名前は GUID)
        bool pickable = true;       // 一覧から選べ、落とせる(false: 見せて × で外すだけ)
    };

    class asset_slot final : non_copyable
    {
    public:
        explicit asset_slot( asset_slot_desc desc );
        ~asset_slot();

        void show( const guid& id, std::string_view note = {} );
        void set_warning( std::string_view text );   // 箱の後ろの注意(空で消す)
        // 空のフィールドで代わりに使われるもの(メッシュの既定のマテリアルなど)。あれば空のフィールドと一覧の先頭は「名前(fallback_note)」、無効なら empty_text
        void set_fallback( const guid& id );

        void process();                             // 一覧と × と箱を押したもの
        void process( const editor_frame& frame );  // 上と、アセットのパネルから落としたもの
        std::optional<guid> changed() const noexcept { return m_changed; }

        bool accepts( const drag_payload& drag ) const noexcept;   // 落とせるもの(種類が合う)
        bool mark_drop( bool ok, glm::vec2 cursor );                // ドラッグの間のマーク(ok: 入れられる)。cursor が箱の上なら光らせて true

        // 調べる・テスト用
        ui::node box() const noexcept { return m_box; }
        ui::node name() const noexcept { return m_name; }
        ui::node clear_box() const noexcept { return m_clear; }
        ui::node warning() const noexcept { return m_warning; }
        ui::context_menu& menu() noexcept { return m_menu; }
        bool missing() const noexcept { return m_missing; }   // 見せている GUID が一覧に無い

    private:
        void open_menu();
        std::string name_of( const guid& id ) const;   // ファイルの名前(一覧に無ければ「GUID(missing_text)」、アセットの一覧(asset_services)が無ければ GUID)
        std::string empty_label() const;
        void ignore_same();   // 見せているものと同じなら changed() を消す

        ui::document& m_doc;
        ui::interaction& m_input;
        std::string m_type;
        std::string m_empty_text;
        std::string m_missing_text;
        std::string m_fallback_note;
        const asset_services* m_assets;
        bool m_pickable;
        shared_style_sheet m_sheet;
        ui::node m_box;
        ui::node m_name;
        ui::node m_clear;
        ui::node m_warning;
        ui::context_menu m_menu;
        std::vector<guid> m_menu_ids;   // 一覧の項目(menu_first から)
        guid m_shown;
        std::string m_note;
        guid m_fallback;
        bool m_missing = false;
        std::optional<guid> m_changed;
    };
}
