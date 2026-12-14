#include "mesh_settings_panel.h"

#include "editor_theme.h"
#include "mesh_panel_style.h"
#include "panel_helpers.h"

#include "ne/ui/style_sheet.h"

#include <array>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        // ドロップダウンの並び(番号 ↔ 作り方)。元ファイルは選べるときだけ最後に並ぶ
        constexpr std::array<cook::lightmap_uv_mode, 3> lightmap_order = { cook::lightmap_uv_mode::none, cook::lightmap_uv_mode::automatic,
                                                                         cook::lightmap_uv_mode::source };
        constexpr std::array<std::string_view, 3> lightmap_keys = { "mesh.lightmap_none", "mesh.lightmap_auto", "mesh.lightmap_source" };

        u32 lightmap_index( cook::lightmap_uv_mode mode ) noexcept
        {
            for( u32 i = 0; i < lightmap_order.size(); ++i )
            {
                if( lightmap_order[ i ] == mode )
                {
                    return i;
                }
            }
            return 0;
        }
    }

    mesh_settings_panel::mesh_settings_panel( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts,
                                              ui::clipboard* clipboard, ui::node parent )
        : m_doc( doc ), m_input( input ), m_texts( texts ), m_clipboard( clipboard ),
          m_section( doc, parent, texts( "mesh.section_settings" ), mesh_section_style, false )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_mesh_panel.nss", mesh_panel_style );
        const ui::node body = m_section.body();
        m_optimize = std::make_unique<ui::checkbox>( m_doc, m_input, body, m_texts( "mesh.optimize" ) );
        const auto number_row = [ & ]( std::string_view label, ui::number_field_options options ) {
            const ui::node row = m_doc.create( body, "mesh-row", row_layout() );
            m_doc.add_class( m_doc.create_text( row, label ), "mesh-label" );
            options.board = m_clipboard;
            return std::make_unique<ui::number_field>( m_doc, m_input, row, options, grow_layout() );
        };
        m_lod_count = number_row( m_texts( "mesh.lod_count" ), { .min = static_cast<double>( cook::min_lod_count ),
                                                                 .max = static_cast<double>( cook::max_lod_count ),
                                                                 .step = 0.05,
                                                                 .decimals = 0,
                                                                 .integer = true } );
        m_lod_reduction = number_row( m_texts( "mesh.lod_reduction" ), { .min = static_cast<double>( cook::min_lod_reduction ),
                                                                         .max = static_cast<double>( cook::max_lod_reduction ),
                                                                         .step = 0.005,
                                                                         .decimals = 2 } );
        const ui::node uv_row = m_doc.create( body, "mesh-row", row_layout() );
        m_doc.add_class( m_doc.create_text( uv_row, m_texts( "mesh.lightmap_uv" ) ), "mesh-label" );
        m_lightmap_uv = std::make_unique<ui::dropdown>( m_doc, m_input, root, uv_row, lightmap_items(), grow_layout() );
        m_lightmap_resolution = number_row( m_texts( "mesh.lightmap_resolution" ), { .min = static_cast<double>( cook::min_lightmap_resolution ),
                                                                                     .max = static_cast<double>( cook::max_lightmap_resolution ),
                                                                                     .step = 1.0,
                                                                                     .decimals = 0,
                                                                                     .integer = true } );
        m_note = m_doc.create_text( body, "" );
        m_doc.set_classes( m_note, "mesh-note mesh-hidden" );
        m_apply = m_doc.create( body, "mesh-button mesh-apply", row_layout() );
        m_doc.create_text( m_apply, m_texts( "mesh.save_apply" ) );
        m_doc.set_state( m_apply, ui::state_bit::disabled, true );
    }

    mesh_settings_panel::~mesh_settings_panel()
    {
        m_lod_count.reset();
        m_lod_reduction.reset();
        m_lightmap_uv.reset();
        m_lightmap_resolution.reset();
    }

    bool mesh_settings_panel::source_selectable() const noexcept
    {
        return m_limits.source_uv.value_or( false ) || m_shown.lightmap_uv == cook::lightmap_uv_mode::source;
    }

    std::vector<std::string> mesh_settings_panel::lightmap_items() const
    {
        std::vector<std::string> items;
        const std::size_t count = source_selectable() ? lightmap_keys.size() : lightmap_keys.size() - 1;
        for( std::size_t i = 0; i < count; ++i )
        {
            items.emplace_back( m_texts( lightmap_keys[ i ] ) );
        }
        return items;
    }

    void mesh_settings_panel::show( const cook::mesh_settings& settings, const mesh_settings_limits& limits, bool can_apply )
    {
        m_shown = settings;
        m_limits = limits;
        m_doc.set_state( m_apply, ui::state_bit::disabled, !can_apply );
        m_optimize->set_checked( settings.optimize );
        m_lod_count->set_value( settings.lod_count );
        m_lod_reduction->set_value( settings.lod_reduction );
        m_lod_reduction->set_enabled( settings.lod_count > 1 );
        m_lightmap_uv->set_items( lightmap_items() );
        m_lightmap_uv->set_selected( lightmap_index( settings.lightmap_uv ) );
        m_lightmap_resolution->set_value( settings.lightmap_resolution );
        m_lightmap_uv->set_enabled( limits.lightmap_allowed );   // スキンのあるメッシュには作れない
        m_lightmap_resolution->set_enabled( limits.lightmap_allowed && settings.lightmap_uv != cook::lightmap_uv_mode::none );
        std::string note;
        if( !limits.lightmap_allowed )
        {
            note = m_texts( "mesh.lightmap_skinned" );
        }
        else if( limits.source_uv && !*limits.source_uv )
        {
            note = m_texts( settings.lightmap_uv == cook::lightmap_uv_mode::source ? "mesh.lightmap_no_source" : "mesh.lightmap_source_hint" );
        }
        m_doc.set_text( m_note, note );
        m_doc.toggle_class( m_note, "mesh-hidden", note.empty() );
    }

    bool mesh_settings_panel::typing() const
    {
        return m_lod_count->editing() || m_lod_reduction->editing() || m_lightmap_resolution->editing();
    }

    bool mesh_settings_panel::dragging() const
    {
        return m_lod_count->dragging() || m_lod_reduction->dragging() || m_lightmap_resolution->dragging();
    }

    void mesh_settings_panel::process()
    {
        m_edited.reset();
        (void)m_section.process( m_input );
        m_apply_requested = apply_enabled() && m_input.clicked( m_apply );
        const auto edit = [ & ]( auto change, std::string_view key ) {
            cook::mesh_settings next = m_edited ? m_edited->settings : m_shown;
            change( next );
            m_edited = mesh_settings_edit{ next, m_texts( key ) };
        };
        m_optimize->process();
        if( m_optimize->changed() )
        {
            edit( [ & ]( cook::mesh_settings& s ) { s.optimize = m_optimize->checked(); }, "mesh.undo_optimize" );
        }
        m_lod_count->process();
        if( m_lod_count->changed() )
        {
            edit( [ & ]( cook::mesh_settings& s ) { s.lod_count = static_cast<u32>( std::lround( m_lod_count->value() ) ); }, "mesh.undo_lods" );
        }
        m_lod_reduction->process();
        if( m_lod_reduction->changed() )
        {
            edit( [ & ]( cook::mesh_settings& s ) { s.lod_reduction = static_cast<float>( m_lod_reduction->value() ); }, "mesh.undo_lods" );
        }
        m_lightmap_uv->process();
        if( m_lightmap_uv->changed() && m_lightmap_uv->selected() < lightmap_order.size() )
        {
            edit( [ & ]( cook::mesh_settings& s ) { s.lightmap_uv = lightmap_order[ m_lightmap_uv->selected() ]; }, "mesh.undo_lightmap" );
        }
        m_lightmap_resolution->process();
        if( m_lightmap_resolution->changed() )
        {
            edit( [ & ]( cook::mesh_settings& s ) { s.lightmap_resolution = static_cast<u32>( std::lround( m_lightmap_resolution->value() ) ); },
                  "mesh.undo_lightmap" );
        }
    }
}
