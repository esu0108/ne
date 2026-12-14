#pragma once

// モデルのタブの変換の設定のフィールド(mesh_document が使う。見た目は mesh_panel_style.h)。
// 値と元に戻す・保存は mesh_document が持つ。フィールドは値を見せ、人が直したら edited() で知らせる。
//
//   panel.show( settings, { .lightmap_allowed = …, .source_uv = … }, can_apply );   // 値か、選べるもの・押せるものが変わったら
//   panel.process( frame );  if( const auto& e = panel.edited() ) document.set_settings( e->settings, e->undo_name );
//
// - ライトマップの UV はスキンのあるメッシュには作れない(フィールドを止め、注意を出す)
// - 「元ファイル」は元ファイルに 2 つ目の UV があるとき(と、今の値が元ファイルのとき)だけ選べる
// - 下に「保存して適用」。押せるときに押したら apply_requested()

#include "foldable_section.h"

#include "ne/cook/mesh_settings.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/widgets.h"

#include "shared_style_sheet.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    // 選べるもの
    struct mesh_settings_limits
    {
        bool lightmap_allowed = true;      // スキンが無い
        std::optional<bool> source_uv;     // 元ファイルに 2 つ目の UV がある(調べていなければ無し)
    };

    struct mesh_settings_edit
    {
        cook::mesh_settings settings;
        std::string_view undo_name;
    };

    class mesh_settings_panel final : non_copyable
    {
    public:
        mesh_settings_panel( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts, ui::clipboard* clipboard,
                             ui::node parent );
        ~mesh_settings_panel();

        void show( const cook::mesh_settings& settings, const mesh_settings_limits& limits, bool can_apply );
        void process();
        const std::optional<mesh_settings_edit>& edited() const noexcept { return m_edited; }
        bool apply_requested() const noexcept { return m_apply_requested; }
        bool typing() const;
        bool dragging() const;

        std::vector<std::string> lightmap_items() const;   // 今選べるもの(なし・自動・元ファイル)
        ui::number_field& lod_count_field() noexcept { return *m_lod_count; }
        ui::dropdown& lightmap_uv_menu() noexcept { return *m_lightmap_uv; }
        const foldable_section& section() const noexcept { return m_section; }
        ui::node apply_button() const noexcept { return m_apply; }
        bool apply_enabled() const noexcept { return ( m_doc.state( m_apply ) & ui::state_bit::disabled ) == 0; }

    private:
        bool source_selectable() const noexcept;

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        shared_style_sheet m_sheet;
        cook::mesh_settings m_shown;
        mesh_settings_limits m_limits;
        std::optional<mesh_settings_edit> m_edited;
        foldable_section m_section;
        std::unique_ptr<ui::checkbox> m_optimize;
        std::unique_ptr<ui::number_field> m_lod_count;
        std::unique_ptr<ui::number_field> m_lod_reduction;
        std::unique_ptr<ui::dropdown> m_lightmap_uv;
        std::unique_ptr<ui::number_field> m_lightmap_resolution;
        ui::node m_note;
        ui::node m_apply;
        bool m_apply_requested = false;
    };
}
