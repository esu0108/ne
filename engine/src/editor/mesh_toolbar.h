#pragma once

// メッシュのタブの上の帯(mesh_document が使う)。3D と UV の切り替え、3D の見せ方・重ねる線・LOD・「全体を映す」、
// UV の組(2 つあるときだけ)と背景。値は mesh_document が持ち、帯は見せて、人が変えたら events() で知らせる。
//
//   bar.show( state );   bar.set_lods( inspected->lods() );
//   bar.process();  const mesh_toolbar_events& e = bar.events();   // 次の process() で消える

#include "mesh_inspection.h"
#include "mesh_uv_view.h"
#include "shared_style_sheet.h"

#include "ne/editor/text_catalog.h"
#include "ne/render/mesh_preview.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/widgets.h"

#include <memory>
#include <optional>
#include <span>

namespace ne::editor
{
    enum class mesh_view_mode : u8
    {
        model,   // 3D
        uv,      // UV
    };

    // 3D に重ねる線
    struct mesh_overlays
    {
        bool wireframe = false;
        bool bounds = false;
        bool bones = true;
        friend bool operator==( const mesh_overlays&, const mesh_overlays& ) = default;
    };

    // 帯に見せるもの
    struct mesh_toolbar_state
    {
        mesh_view_mode mode = mesh_view_mode::model;
        render::mesh_preview_mode display = render::mesh_preview_mode::material;
        mesh_overlays overlays;
        u32 lod = 0;
        u32 uv_set = 0;
        uv_background background = uv_background::checker;
        bool two_uv_sets = false;   // UV の組を選ばせる
        bool has_bones = false;     // ボーンの線を選ばせる
    };

    struct mesh_toolbar_events
    {
        std::optional<mesh_view_mode> mode;
        std::optional<render::mesh_preview_mode> display;
        std::optional<mesh_overlays> overlays;
        std::optional<u32> lod;
        std::optional<u32> uv_set;
        std::optional<uv_background> background;
        bool frame_all = false;
    };

    class mesh_toolbar final : non_copyable
    {
    public:
        mesh_toolbar( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts, ui::node parent );
        ~mesh_toolbar();

        void show( const mesh_toolbar_state& state );
        void set_lods( std::span<const mesh_lod_info> lods );   // LOD の選択肢(空なら LOD 0 だけ)
        void process();
        const mesh_toolbar_events& events() const noexcept { return m_events; }

        ui::node model_button() const noexcept { return m_model_button; }
        ui::node uv_button() const noexcept { return m_uv_button; }
        ui::dropdown& display_menu() noexcept { return *m_display_menu; }
        ui::dropdown& lod_menu() noexcept { return *m_lod_menu; }

    private:
        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        shared_style_sheet m_sheet;
        mesh_toolbar_state m_shown;
        mesh_toolbar_events m_events;
        ui::node m_model_button;
        ui::node m_uv_button;
        ui::node m_model_tools;
        ui::node m_uv_tools;
        std::unique_ptr<ui::dropdown> m_display_menu;
        std::unique_ptr<ui::checkbox> m_wire_box;
        std::unique_ptr<ui::checkbox> m_bounds_box;
        std::unique_ptr<ui::checkbox> m_bones_box;
        std::unique_ptr<ui::dropdown> m_lod_menu;
        ui::node m_frame_button;
        std::unique_ptr<ui::dropdown> m_uv_set_menu;
        std::unique_ptr<ui::dropdown> m_background_menu;
    };
}
