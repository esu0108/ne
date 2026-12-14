#include "mesh_toolbar.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <array>
#include <string>
#include <vector>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.mesh-bar { height: 28px; gap: 8px; }
.mesh-tools { gap: 8px; }
.mesh-mode { height: 24px; padding: 0 10px; border-radius: 4px; justify-content: center; cursor: pointer; color: $text-body; background: $hover-soft; font-size: 12px; white-space: nowrap; }
.mesh-mode:hover { background: $hover; }
.mesh-mode.mesh-on { background: $accent-33; color: $accent-text; }
.mesh-menu { width: 150px; }
.mesh-lod-menu { width: 170px; }
.mesh-bar-button { height: 22px; padding: 0 8px; border-radius: 4px; justify-content: center; cursor: pointer; color: $text-body; background: $hover-soft; font-size: 12px; white-space: nowrap; }
.mesh-bar-button:hover { background: $hover; }
.mesh-bar-hidden { display: none; }
)nss";

        constexpr std::array<std::string_view, 7> display_keys = { "mesh.display_material", "mesh.display_normals", "mesh.display_tangents",
                                                                    "mesh.display_uv_checker", "mesh.display_submeshes", "mesh.display_lods",
                                                                    "mesh.display_bone_weights" };
    }

    mesh_toolbar::mesh_toolbar( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts, ui::node parent )
        : m_doc( doc ), m_input( input ), m_texts( texts )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_mesh_toolbar.nss", style );
        const ui::node bar = m_doc.create( parent, "mesh-bar", row_layout() );
        m_model_button = m_doc.create( bar, "mesh-mode", row_layout() );
        m_doc.create_text( m_model_button, m_texts( "mesh.mode_model" ) );
        m_uv_button = m_doc.create( bar, "mesh-mode", row_layout() );
        m_doc.create_text( m_uv_button, m_texts( "mesh.mode_uv" ) );

        m_model_tools = m_doc.create( bar, "mesh-tools", row_layout() );
        std::vector<std::string> displays;
        for( const std::string_view key : display_keys )
        {
            displays.emplace_back( m_texts( key ) );
        }
        m_display_menu = std::make_unique<ui::dropdown>( m_doc, m_input, root, m_model_tools, std::move( displays ) );
        m_doc.add_class( m_display_menu->box(), "mesh-menu" );
        m_wire_box = std::make_unique<ui::checkbox>( m_doc, m_input, m_model_tools, m_texts( "mesh.overlay_wireframe" ) );
        m_bounds_box = std::make_unique<ui::checkbox>( m_doc, m_input, m_model_tools, m_texts( "mesh.overlay_bounds" ) );
        m_bones_box = std::make_unique<ui::checkbox>( m_doc, m_input, m_model_tools, m_texts( "mesh.overlay_bones" ) );
        m_lod_menu = std::make_unique<ui::dropdown>( m_doc, m_input, root, m_model_tools, std::vector<std::string>{} );
        m_doc.add_class( m_lod_menu->box(), "mesh-lod-menu" );
        set_lods( {} );
        m_frame_button = m_doc.create( m_model_tools, "mesh-bar-button", row_layout() );
        m_doc.create_text( m_frame_button, m_texts( "mesh.frame_all" ) );

        m_uv_tools = m_doc.create( bar, "mesh-tools", row_layout() );
        m_uv_set_menu = std::make_unique<ui::dropdown>(
            m_doc, m_input, root, m_uv_tools, std::vector<std::string>{ std::string( m_texts( "mesh.uv_set0" ) ), std::string( m_texts( "mesh.uv_set1" ) ) } );
        m_doc.add_class( m_uv_set_menu->box(), "mesh-menu" );
        m_background_menu = std::make_unique<ui::dropdown>(
            m_doc, m_input, root, m_uv_tools, std::vector<std::string>{ std::string( m_texts( "mesh.uv_checker" ) ), std::string( m_texts( "mesh.uv_base_color" ) ) } );
        m_doc.add_class( m_background_menu->box(), "mesh-menu" );
        show( m_shown );
    }

    mesh_toolbar::~mesh_toolbar()
    {
        m_display_menu.reset();
        m_lod_menu.reset();
        m_uv_set_menu.reset();
        m_background_menu.reset();
    }

    void mesh_toolbar::set_lods( std::span<const mesh_lod_info> lods )
    {
        std::vector<std::string> items;
        for( std::size_t i = 0; i < lods.size(); ++i )
        {
            items.push_back( m_texts.format( "mesh.lod_item", i, lods[ i ].triangles ) );
        }
        if( items.empty() )
        {
            items.push_back( m_texts.format( "mesh.lod_item", 0, 0 ) );
        }
        m_lod_menu->set_items( std::move( items ) );
        m_lod_menu->set_selected( m_shown.lod );
    }

    void mesh_toolbar::show( const mesh_toolbar_state& state )
    {
        m_shown = state;
        const bool model = state.mode == mesh_view_mode::model;
        m_doc.toggle_class( m_model_button, "mesh-on", model );
        m_doc.toggle_class( m_uv_button, "mesh-on", !model );
        m_doc.toggle_class( m_model_tools, "mesh-bar-hidden", !model );
        m_doc.toggle_class( m_uv_tools, "mesh-bar-hidden", model );
        m_doc.toggle_class( m_uv_set_menu->box(), "mesh-bar-hidden", !state.two_uv_sets );
        m_doc.toggle_class( m_bones_box->box(), "mesh-bar-hidden", !state.has_bones );
        m_display_menu->set_selected( static_cast<u32>( state.display ) );
        m_wire_box->set_checked( state.overlays.wireframe );
        m_bounds_box->set_checked( state.overlays.bounds );
        m_bones_box->set_checked( state.overlays.bones );
        m_lod_menu->set_selected( state.lod );
        m_uv_set_menu->set_selected( state.uv_set );
        m_background_menu->set_selected( static_cast<u32>( state.background ) );
    }

    void mesh_toolbar::process()
    {
        m_events = {};
        if( m_input.clicked( m_model_button ) )
        {
            m_events.mode = mesh_view_mode::model;
        }
        if( m_input.clicked( m_uv_button ) )
        {
            m_events.mode = mesh_view_mode::uv;
        }
        m_display_menu->process();
        if( m_display_menu->changed() )
        {
            m_events.display = static_cast<render::mesh_preview_mode>( m_display_menu->selected() );
        }
        m_wire_box->process();
        m_bounds_box->process();
        m_bones_box->process();
        if( m_wire_box->changed() || m_bounds_box->changed() || m_bones_box->changed() )
        {
            m_events.overlays = mesh_overlays{ .wireframe = m_wire_box->checked(), .bounds = m_bounds_box->checked(), .bones = m_bones_box->checked() };
        }
        m_lod_menu->process();
        if( m_lod_menu->changed() )
        {
            m_events.lod = m_lod_menu->selected();
        }
        m_events.frame_all = m_input.clicked( m_frame_button );
        m_uv_set_menu->process();
        if( m_uv_set_menu->changed() )
        {
            m_events.uv_set = m_uv_set_menu->selected();
        }
        m_background_menu->process();
        if( m_background_menu->changed() )
        {
            m_events.background = static_cast<uv_background>( m_background_menu->selected() );
        }
    }
}
