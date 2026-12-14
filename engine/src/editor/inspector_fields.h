#pragma once

// インスペクタの項目のウィジェット(inspector_panel が使う): 型ごとに、入力のウィジェットを作り(作るとき)、値を見せ(show)、人が変えたら
// 値に書く(apply)。ドラッグで受け取れる型(アセット・エンティティ)は accepts() / drop()。
//
//   std::unique_ptr<field_editor> editor = make_field_editor( type, services, row );   // 構造体は nullptr(中身は項目)
//   editor->show( value );                     // 毎フレーム、人が変えなかったとき
//   if( editor->apply( value, frame ) ) { … }   // 書いたら true。形が変わったら reshaped()
//
// 型ごと: bool はチェック、整数・小数は数のフィールド(整数は型の大きさの範囲)、vec は X Y Z W、quat はオイラー角(度。外で変わった
// ときだけ求め直す)、文字列は入力フィールド、列挙型はドロップダウン、optional はチェック(有無)、variant は選択肢のドロップダウン、配列は
// 「n 個」と「＋」、アセットはアイコン・ファイル名・×(押すと同じ種類の一覧)、エンティティは名前と ×(ダブルクリックで選ぶ)、
// GUID は見せるだけ。optional・variant・配列の中身は inspector_panel が続けて作る。
// 項目にウィジェットの名前(reflect::field_info::editor)があればそのウィジェット: scene::field_editors::material_slots は mesh_renderer::materials を
// メッシュのマテリアルのスロットの数だけのフィールドで見せる(増やせない。空のフィールドは既定のマテリアル。所有者は set_owner() で渡す)。
// field_editors::color は色見本(押すと color_picker。vec4 は不透明度も)、hdr_color は色見本と「強さ」(値 = 色 × 強さ)、
// "range:<最小>:<最大>" はスライダー(押した所の値。ドラッグで続けて)と数のフィールド

#include "asset_services.h"
#include "editor_frame.h"
#include "shared_style_sheet.h"
#include "ne/core/reflect.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/widgets.h"

#include <entt/entity/registry.hpp>

#include <memory>

namespace ne::editor
{
    class color_picker;
    class field_editor;

    // ウィジェットが使うもの(パネルが持ち、ウィジェットより長く生きる)
    struct field_services
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;   // ドロップダウンとメニュー
        const text_catalog& texts;
        const entt::registry& registry;
        const asset_services* assets = nullptr;   // アセットのフィールドの名前と一覧(無ければ GUID)
        ui::clipboard* clipboard = nullptr;
    };

    struct field_frame
    {
        entt::entity select = entt::null;      // ウィジェットが選び直してほしいもの(エンティティのフィールドのダブルクリック)
    };

    // ウィジェットの見た目(.insp-field・.insp-ref・.insp-color・.insp-slider など)。ウィジェットは作ると自分で登録する。ウィジェットの無いときにも
    // 同じ見た目を使う所(インスペクタの名前のフィールドなど)は持ち物にする
    shared_style_sheet field_editor_sheet( ui::document& doc );

    // type のウィジェットを parent(項目の行の右側)に作る。構造体は nullptr。editor は項目のウィジェットの名前(reflect::field_info::editor。空なら型のウィジェット)
    std::unique_ptr<field_editor> make_field_editor( const reflect::type_info& type, const field_services& services, ui::node parent,
                                                     std::string_view editor_name = {} );

    class field_editor : non_copyable
    {
    public:
        virtual ~field_editor() = default;

        virtual void show( const void* value ) = 0;
        virtual bool apply( void* value, field_frame& frame ) = 0;
        virtual void set_owner( const void* owner ) { (void)owner; }   // 項目の所有者(show / apply の前。所有者を見るウィジェットだけが使う)
        bool reshaped() const noexcept { return m_reshaped; }   // 直前の apply() で形(optional の有無・variant・配列の数)が変わった

        virtual bool typing() const noexcept { return false; }        // 入力フィールドに打っている
        virtual bool interacting() const noexcept { return typing(); }   // ドラッグか打ち込みの間(元に戻すで 1 つにまとめる)

        // ドラッグで入れる(アセットのパネル・ヒエラルキー)。mark_drop() はドラッグの間のマーク(ok: 入れられる。cursor の下のフィールドを光らせ、
        // あれば true)。drop() は cursor の下のフィールドに入れる
        virtual bool accepts( const drag_payload& ) const noexcept { return false; }
        virtual bool mark_drop( bool ok, glm::vec2 cursor )
        {
            (void)ok;
            (void)cursor;
            return false;
        }
        virtual bool drop( void* value, const drag_payload& drag, glm::vec2 cursor )
        {
            (void)value;
            (void)drag;
            (void)cursor;
            return false;
        }

        // 調べる用
        virtual ui::node box() const noexcept = 0;                 // 主なウィジェット(数のフィールドが並ぶなら最初のもの)
        virtual ui::node clear_box() const noexcept { return {}; }   // アセット・エンティティの ×
        virtual ui::node add_box() const noexcept { return {}; }     // 配列の「＋」
        virtual field_editor* slot( std::size_t index ) noexcept   // フィールドの並ぶウィジェット(material_slots)の index 番目のフィールドのウィジェット
        {
            (void)index;
            return nullptr;
        }
        virtual ui::dropdown* dropdown() noexcept { return nullptr; }
        virtual ui::context_menu* menu() noexcept { return nullptr; }   // 自分で出すメニュー(アセットの一覧)
        virtual color_picker* picker() noexcept { return nullptr; }     // 色のフィールドのポップアップ(開いたことがあれば)
        virtual ui::number_field* number() noexcept { return nullptr; }   // スライダー・「強さ」の数のフィールド

    protected:
        explicit field_editor( ui::document& doc );   // ウィジェットの見た目(field_editor_sheet())を登録する

        bool m_reshaped = false;

    private:
        shared_style_sheet m_sheet;
    };
}
