#include "feature_picker.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr float panel_width = 320.0f;
        constexpr float panel_max_height = 440.0f;
        constexpr float edge_margin = 6.0f;

        constexpr std::string_view style = R"nss(
.fp-panel { padding: 8px; gap: 6px; background: #232737f8; border: 1px #ffffff26; border-radius: 8px; box-shadow: 0 6px 18px #00000080; }
.fp-search { gap: 6px; height: 30px; padding: 0 8px; border-radius: 6px; background: $field; border: 1px $border; }
.fp-search-icon { width: 14px; height: 14px; color: $text-muted; }
.fp-field { height: 28px; }
.fp-list { gap: 1px; }
.fp-group { height: 22px; padding: 0 6px; margin-top: 4px; font-size: 11px; color: $text-faint; white-space: nowrap; }
.fp-row { gap: 10px; height: 42px; padding: 0 8px 0 6px; border-radius: 6px; cursor: pointer; }
.fp-row:selected { background: $accent-33; }
.fp-tile { width: 28px; height: 28px; border-radius: 6px; justify-content: center; }
.fp-tile-icon { width: 16px; height: 16px; }
.fp-texts { gap: 1px; }
.fp-title { font-size: 12px; color: $text; white-space: nowrap; overflow: hidden; }
.fp-summary { font-size: 11px; color: $text-muted; white-space: nowrap; overflow: hidden; }
.fp-badge { height: 18px; padding: 0 6px; border-radius: 4px; background: $hover; font-size: 10px; color: $text-label; white-space: nowrap; }
.fp-empty { height: 48px; justify-content: center; font-size: 12px; color: $text-faint; }
)nss";

        bool matches( const feature_look& look, std::string_view query )
        {
            if( query.empty() )
            {
                return true;
            }
            return ascii_lower( look.title ).find( query ) != std::string::npos || ascii_lower( look.type ).find( query ) != std::string::npos ||
                   ascii_lower( look.summary ).find( query ) != std::string::npos;
        }
    }

    std::vector<picker_section> arrange_features( std::span<const feature_choice> choices, std::string_view query, const text_catalog& texts )
    {
        const std::string lowered = ascii_lower( query );
        std::vector<picker_section> sections;
        for( u32 g = 0; g < feature_group_count; ++g )
        {
            sections.push_back( { .group = static_cast<feature_group>( g ) } );
        }
        for( const feature_choice& c : choices )
        {
            feature_look look = describe_feature( c.type, texts );
            if( matches( look, lowered ) )
            {
                sections[ static_cast<std::size_t>( look.group ) ].entries.push_back( { .look = std::move( look ), .used = c.used } );
            }
        }
        std::erase_if( sections, []( const picker_section& s ) { return s.entries.empty(); } );
        return sections;
    }

    std::string_view feature_picker::style_text() noexcept { return style; }

    feature_picker::feature_picker( ui::ui_root& root, const text_catalog& texts, ui::clipboard* board )
        : m_root( root ), m_doc( root.popup_document() ), m_texts( texts ), m_board( board )
    {
        m_sheet = shared_style_sheet( m_root.popup_document(), "editor_feature_picker.nss", style );
        m_group_sheet = shared_style_sheet( m_root.popup_document(), "editor_feature_groups.nss", feature_group_style() );
        m_root.add_popup( *this );
        m_doc.add_component( *this );
    }

    feature_picker::~feature_picker()
    {
        close();
        m_doc.remove_component( *this );
        m_root.remove_popup( *this );
    }

    void feature_picker::open( std::vector<feature_choice> choices, std::string_view phase, const ui::rect& anchor )
    {
        close();
        m_choices = std::move( choices );
        m_anchor = anchor;
        m_place.reset();

        ui::layout_style layer;
        layer.position = ui::position::absolute;
        layer.width = ui::length::px( 0.0f );
        layer.height = ui::length::px( 0.0f );
        ui::visual_style none;
        none.hit_testable = false;
        m_layer = m_doc.create( m_doc.root(), "fp-layer", layer, none );

        const float scale = std::max( m_doc.scale(), 1e-6f );
        const float viewport_height = m_doc.bounds( m_doc.root() ).height() / scale;
        ui::layout_style box = column_layout();
        box.position = ui::position::absolute;
        box.width = ui::length::px( panel_width );
        box.max_height = ui::length::px( viewport_height > 0.0f ? std::clamp( viewport_height - edge_margin * 2.0f, 80.0f, panel_max_height )
                                                                 : panel_max_height );
        box.inset = { anchor.min.x / scale, anchor.max.y / scale, 0.0f, 0.0f };
        ui::visual_style look;
        look.visible = false;   // 置くまで見せない(after_layout)
        m_panel = m_doc.create( m_layer, "fp-panel", box, look );

        const ui::node search_row = m_doc.create( m_panel, "fp-search", row_layout( 30.0f ) );
        m_doc.set_classes( m_doc.create_icon( search_row, "search", fixed_size( 14.0f ) ), "fp-search-icon" );
        ui::layout_style field = grow_layout();
        field.height = ui::length::px( 28.0f );
        m_search = std::make_unique<ui::text_field>( m_doc, m_root.popup_interaction(), search_row,
                                                    editor_field_options( 12.0f, m_board, m_texts.format( "pipeline.add_to", phase ) ), field );
        m_doc.add_class( m_search->box(), "fp-field" );

        ui::layout_style list = scroll_column();
        list.flex_shrink = 1.0f;
        m_list = m_doc.create( m_panel, "fp-list", list );
        rebuild_list();
        m_root.popup_interaction().set_focus( m_search->box() );
    }

    void feature_picker::close()
    {
        m_search.reset();   // 要素より先にウィジェットを外す
        if( m_layer.valid() && m_doc.alive( m_layer ) )
        {
            m_doc.destroy( m_layer );
        }
        m_layer = {};
        m_panel = {};
        m_list = {};
        m_rows.clear();
        m_types.clear();
        m_choices.clear();
        m_active = -1;
    }

    void feature_picker::rebuild_list()
    {
        destroy_children( m_doc, m_list );
        m_rows.clear();
        m_types.clear();
        const std::vector<picker_section> sections = arrange_features( m_choices, m_search ? m_search->text() : std::string_view{}, m_texts );
        for( const picker_section& section : sections )
        {
            m_doc.set_classes( m_doc.create_text( m_doc.create( m_list, "fp-group", row_layout( 22.0f ) ), group_title( section.group, m_texts ) ),
                               "fp-group-text" );
            for( const picker_entry& entry : section.entries )
            {
                const ui::node r = m_doc.create( m_list, "fp-row", row_layout( 42.0f ) );
                const ui::node tile = m_doc.create( r, "fp-tile", square_layout( 28.0f ) );
                m_doc.add_class( tile, group_class( entry.look.group ) );
                m_doc.set_classes( m_doc.create_icon( tile, entry.look.icon, fixed_size( 16.0f ) ), "fp-tile-icon" );
                ui::layout_style texts = grow_layout();
                texts.direction = ui::flex_direction::column;
                texts.justify_content = ui::justify::center;
                const ui::node column = m_doc.create( r, "fp-texts", texts );
                m_doc.set_classes( m_doc.create_text( column, entry.look.title ), "fp-title" );
                m_doc.set_classes( m_doc.create_text( column, entry.look.summary.empty() ? entry.look.type : entry.look.summary ), "fp-summary" );
                if( entry.used )
                {
                    const ui::node badge = m_doc.create( r, "fp-badge", row_layout( 18.0f ) );
                    m_doc.create_text( badge, m_texts( "pipeline.feature_in_use" ) );
                }
                m_rows.push_back( r );
                m_types.push_back( entry.look.type );
            }
        }
        if( m_rows.empty() )
        {
            ui::layout_style empty = row_layout( 48.0f );
            const ui::node box = m_doc.create( m_list, "fp-empty", empty );
            m_doc.create_text( box, m_texts( "pipeline.no_match" ) );
        }
        m_active = -1;
        set_active( m_rows.empty() ? -1 : 0, true );
    }

    void feature_picker::set_active( int index, bool reveal )
    {
        if( m_active >= 0 && static_cast<std::size_t>( m_active ) < m_rows.size() )
        {
            m_doc.set_state( m_rows[ static_cast<std::size_t>( m_active ) ], ui::state_bit::selected, false );
        }
        m_active = index;
        if( m_active >= 0 && static_cast<std::size_t>( m_active ) < m_rows.size() )
        {
            m_doc.set_state( m_rows[ static_cast<std::size_t>( m_active ) ], ui::state_bit::selected, true );
            m_reveal = m_reveal || reveal;
        }
    }

    void feature_picker::choose( int index )
    {
        if( index < 0 || static_cast<std::size_t>( index ) >= m_types.size() )
        {
            return;
        }
        m_chosen = m_types[ static_cast<std::size_t>( index ) ];
        close();
    }

    void feature_picker::process()
    {
        m_chosen.reset();
        if( !is_open() )
        {
            return;
        }
        if( !m_doc.alive( m_layer ) )
        {
            close();
            return;
        }
        ui::interaction& input = m_root.popup_interaction();
        m_search->process();
        if( m_search->changed() )
        {
            rebuild_list();
        }
        for( const ui::event& e : input.events() )
        {
            for( std::size_t i = 0; i < m_rows.size(); ++i )
            {
                if( !m_doc.within( e.target, m_rows[ i ] ) )
                {
                    continue;
                }
                if( e.type == ui::event_type::pointer_enter )
                {
                    set_active( static_cast<int>( i ), false );
                }
                else if( e.type == ui::event_type::click )
                {
                    choose( static_cast<int>( i ) );
                    return;
                }
                break;
            }
        }
        handle_keys();
    }

    void feature_picker::handle_keys()
    {
        const platform::input_state& input = m_root.input( m_root.popup_layer() );
        for( std::size_t i = 0; i < input.text_events.size() && is_open(); ++i )
        {
            const platform::text_event& e = input.text_events[ i ];
            if( e.type != platform::text_event::kind::key )
            {
                continue;
            }
            const int count = static_cast<int>( m_rows.size() );
            switch( e.pressed_key )
            {
            case platform::key::up:
                if( count > 0 )
                {
                    set_active( m_active <= 0 ? count - 1 : m_active - 1, true );
                }
                m_root.handle_key( i );
                break;
            case platform::key::down:
                if( count > 0 )
                {
                    set_active( m_active < 0 || m_active + 1 >= count ? 0 : m_active + 1, true );
                }
                m_root.handle_key( i );
                break;
            case platform::key::enter:
                m_root.handle_key( i );
                choose( m_active );
                break;
            case platform::key::escape:
                m_root.handle_key( i );
                close();
                break;
            default: break;
            }
        }
    }

    bool feature_picker::after_layout()
    {
        if( !is_open() || !m_doc.alive( m_panel ) )
        {
            return false;
        }
        bool moved = false;
        const float scale = std::max( m_doc.scale(), 1e-6f );
        // 選んだ行が見えるように、一覧をずらす
        if( m_reveal && m_active >= 0 && static_cast<std::size_t>( m_active ) < m_rows.size() )
        {
            m_reveal = false;
            const ui::rect view = m_doc.bounds( m_list );
            const ui::rect r = m_doc.bounds( m_rows[ static_cast<std::size_t>( m_active ) ] );
            glm::vec2 offset = m_doc.scroll( m_list );
            if( r.min.y < view.min.y )
            {
                offset.y -= ( view.min.y - r.min.y ) / scale;
            }
            else if( r.max.y > view.max.y )
            {
                offset.y += ( r.max.y - view.max.y ) / scale;
            }
            if( offset != m_doc.scroll( m_list ) )
            {
                m_doc.set_scroll( m_list, offset );
                moved = true;
            }
        }
        // 「＋」の下(入らなければ上)。それでも出るなら画面の中へずらす
        moved = m_place.place( m_doc, m_layer, m_panel, m_anchor, 0.0f, edge_margin ) || moved;
        return moved;
    }
}
