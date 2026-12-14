#pragma once

// マテリアルのファイル(.nmat。ne/asset/material_file.h)を editor_document として開く(シーンのワークスペースのゲームのパネルの右のタブ)。
//
// - 左に確認の球、右に値の列(ui::split_view。間の線で大きさを変える。タブが狭い(620 論理ピクセル未満)と縦に積む)。
//   確認の球は material_preview_view(編集中の値をそのまま描く。左ドラッグで回り、ホイールで近づく。区画に収まる距離から)。
//   targets と textures が無ければ球も分割も作らず、値の列だけ
// - 値の列は畳める段に分け、テクスチャはその値の隣に置く: 表面(シェーディングモデル・基本色・そのテクスチャ・金属・粗さ・
//   AO の強さ・ORM)、法線(法線マップ・強さ)、発光(色・テクスチャ)、透明・面(アルファ・しきい値・両面)、モデルの値(今のモデルの
//   値とテクスチャ。値の無いモデルでは段ごと隠す)。行は名前の列(固定幅)とウィジェット(幅に上限)
// - ウィジェットはインスペクタと同じ(make_field_editor())。色は色見本(押すと色を選ぶ。発光は色と強さ)、0〜1 の数はスライダー。
//   モデルを替えると、モデルの値はそのモデルの既定になる(asset::set_shading_model())
// - テクスチャの行: asset_slot(種類 texture。名前と ×、押すと一覧、アセットのパネルから落としても入る)。テクスチャの用途
//   (.ntex のヘッダー)が行に合わなければ注意を出す(色の行に sRGB でない・法線の行に法線でない など。見た目が崩れる)
// - 直すと文字を書き直す(serialize_material())。元に戻せ、保存でファイルに書いて saved を呼ぶ(エディタが変換し直し、
//   描いているマテリアルを読み直す)。外で書き換えたら読み直す(直していない間だけ)。読めないファイルは中身の代わりに理由を出す
// - 直した値は保存しなくてもシーンに見せる(materials の replace()。1 フレームに 1 回、読める文字だけ)。保存せずに閉じたら
//   ファイルの値に戻す(reload())。マテリアルの GUID は隣のメタファイルから(無ければ見せない)

#include "ne/asset/material_format.h"
#include "ne/asset/shading_models.h"
#include "ne/asset/texture_format.h"
#include "ne/core/reflect.h"
#include "ne/render/material_assets.h"
#include "ne/ui/style_sheet.h"

#include "ne/ui/split_view.h"

#include "asset_slot.h"
#include "foldable_section.h"
#include "inspector_fields.h"
#include "material_preview_view.h"
#include "shared_style_sheet.h"
#include "text_file_document.h"

#include <entt/entity/registry.hpp>

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ne::editor
{
    inline constexpr std::string_view material_asset_type = "material";   // .nmat(ne_cook の種類)

    struct material_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
        const asset_services* assets = nullptr;                         // テクスチャの一覧と名前(無ければ GUID を出す)
        cook_request saved;     // 保存した(エディタが変換し直す)
        view_target_pool* targets = nullptr;                            // 確認の球(両方あれば描く。無ければ球の枠を作らない)
        render::texture_assets* textures = nullptr;
        render::material_assets* materials = nullptr;                   // 直した値をすぐシーンに見せる(無ければ保存してから)
    };

    class material_document final : public text_file_document
    {
    public:
        // テクスチャの行
        enum class texture_slot : u8
        {
            base_color,
            normal,
            orm,
            emissive,
            model,   // シェーディングモデルのテクスチャ(sheen・clearcoat・subsurface だけ。行の名前はモデルごと)
        };
        static constexpr std::size_t texture_slot_count = 5;

        // 値の列の段
        enum class section : u8
        {
            surface,
            normal,
            emission,
            alpha,
            model,   // 今のモデルの値(無いモデルでは隠す)
        };
        static constexpr std::size_t section_count = 5;

        explicit material_document( material_document_desc desc );
        ~material_document() override;
        material_document( material_document&& ) = delete;
        material_document& operator=( material_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string file_name() const override;
        bool can_save() const override { return modified() && m_valid; }
        result<void> save() override;
        std::string status() const override;
        void update( float delta_time ) override;
        void assets_cooked( std::span<const asset::asset_entry> cooked ) override;
        void submit_views( app::frame_context& frame, bool visible ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;
        bool interacting() const override;

        // 直す(テストとメニューが使う)
        const asset::material_format::material& value() const noexcept { return m_value; }
        void set_value( const asset::material_format::material& next, std::string_view undo_name );
        void set_texture( texture_slot slot, guid id );   // 無効な GUID で外す

        // 調べる・テスト用
        bool valid() const noexcept { return m_valid; }
        std::size_t field_count() const noexcept { return m_fields.size(); }
        field_editor& field( std::size_t index ) noexcept { return *m_fields[ index ].editor; }
        std::string_view field_name( std::size_t index ) const noexcept { return m_fields[ index ].name; }
        std::size_t model_row_count() const noexcept { return m_model_rows.size(); }   // すべてのモデルの値の行(表の順)
        std::string_view model_row_key( std::size_t index ) const noexcept { return m_model_rows[ index ].parameter->key; }
        ui::node model_row_line( std::size_t index ) const noexcept { return m_model_rows[ index ].row; }
        field_editor& model_field( std::size_t index ) noexcept { return *m_model_rows[ index ].editor; }
        asset_slot& texture( texture_slot slot ) noexcept { return *m_textures[ static_cast<std::size_t>( slot ) ].slot; }
        ui::node texture_line( texture_slot slot ) const noexcept { return m_textures[ static_cast<std::size_t>( slot ) ].row; }
        ui::node texture_title( texture_slot slot ) const noexcept { return m_textures[ static_cast<std::size_t>( slot ) ].label; }
        const material_preview_view* preview() const noexcept { return m_preview.get(); }
        const ui::split_view* split() const noexcept { return m_split.get(); }
        ui::node preview_box() const noexcept { return m_preview_box; }
        ui::node values_column() const noexcept { return m_column; }
        ui::node section_heading( section s ) const noexcept { return m_sections[ static_cast<std::size_t>( s ) ].heading(); }
        ui::node section_body( section s ) const noexcept { return m_sections[ static_cast<std::size_t>( s ) ].body(); }

    private:
        struct field_row
        {
            std::string_view name;                 // material_fields の項目
            const reflect::field_info* field = nullptr;
            std::unique_ptr<field_editor> editor;
        };
        // モデルの値の行(asset::shading_model_parameters() の 1 つ。そのモデルのときだけ出す)
        struct model_row
        {
            asset::material_format::shading_model model;
            const asset::model_parameter* parameter = nullptr;
            ui::node row;
            std::unique_ptr<field_editor> editor;
        };
        struct texture_row
        {
            ui::node row;
            ui::node label;     // 行の名前(モデルのテクスチャはモデルで変わる)
            std::unique_ptr<asset_slot> slot;   // 用途が合わなければ注意を出す
        };

        void text_changed() override;
        bool read_failed( std::string_view reason ) override;
        void build();                       // 行を作る(読めたファイルだけ)
        void show_value();      // 値が変わった(モデルの行・テクスチャの行・確認の球)
        void show_model_rows();
        void show_textures();
        std::optional<asset::texture_format::usage> usage_of( const guid& id );   // 変換済みのファイルのヘッダー(読めなければ無し。覚えておく)
        void process_textures( const editor_frame& frame );
        void fit_split();   // タブの幅で、横に並べるか縦に積むか

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        const asset_services* m_assets;
        std::vector<std::string> m_panels;
        asset::material_format::material m_value = {};
        bool m_valid = false;
        std::string m_problem;   // 読めない理由
        render::material_assets* m_materials = nullptr;
        std::optional<guid> m_id;     // このファイルのマテリアル(メタファイルの GUID)
        std::string m_shown;          // シーンに見せている文字(初めはファイルのもの)

        reflect::type_registry m_types;   // 値の行の型(material_fields)
        entt::registry m_no_entities;     // ウィジェットの決まり(エンティティのフィールドは無い)
        field_services m_services;
        shared_style_sheet m_sheet;
        ui::node m_view;
        std::unique_ptr<ui::split_view> m_split;   // 確認の球があるときだけ
        std::array<foldable_section, section_count> m_sections;
        ui::node m_column;
        ui::node m_message;
        std::vector<field_row> m_fields;
        std::vector<model_row> m_model_rows;
        std::array<texture_row, texture_slot_count> m_textures;
        std::unordered_map<guid, std::optional<asset::texture_format::usage>> m_usages;
        std::unique_ptr<material_preview_view> m_preview;
        ui::node m_preview_box;
        ui::node m_preview_image;
        u32 m_preview_texture = 0;   // 画像に入れたもの
    };
}
