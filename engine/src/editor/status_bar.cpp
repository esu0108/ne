#include "status_bar.h"

#include "panel_helpers.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace ne::editor
{
    status_bar::status_bar( ui::document& doc, ui::node parent, const text_catalog& texts ) : m_doc( doc ), m_texts( texts )
    {
        const ui::node bar = m_doc.create( parent, "status-bar", row_layout( height ) );
        ui::layout_style grow;
        grow.flex_grow = 1.0f;
        m_selection = m_doc.create_text( bar, m_texts( "status.none" ), {}, grow );
        m_doc.set_classes( m_selection, "status-text" );
        m_document = m_doc.create_text( bar, "" );
        m_doc.set_classes( m_document, "status-text" );
        ui::layout_style box = row_layout( height - 4.0f );
        for( auto [ c, name ] : { std::pair{ &m_warnings, "warning" }, std::pair{ &m_errors, "error" } } )
        {
            c->box = m_doc.create( bar, "status-count", box );
            m_doc.add_class( c->box, name );
            m_doc.add_class( c->box, "status-hidden" );
            m_doc.create_icon( c->box, name, fixed_size( 12.0f ) );
            c->text = m_doc.create_text( c->box, "" );
            m_doc.set_classes( c->text, "status-text" );
        }
        m_fps = m_doc.create_text( bar, "" );
        m_doc.set_classes( m_fps, "status-text" );
        // 右端に文字・バーの順で置く(バーの位置がファイル名の長さや警告の数で動かない)
        m_progress = m_doc.create( bar, "status-progress status-hidden", row_layout( height - 4.0f ) );
        m_progress_text = m_doc.create_text( m_progress, "" );
        m_doc.set_classes( m_progress_text, "status-text" );
        ui::layout_style track = row_layout( progress_track_height );
        track.width = ui::length::px( progress_track_width );
        track.align_items = ui::align::stretch;
        const ui::node track_node = m_doc.create( m_progress, "status-progress-track", track );
        ui::layout_style fill;
        fill.width = ui::length::percent( 0.0f );
        m_progress_fill = m_doc.create( track_node, "status-progress-fill", fill );
    }

    void status_bar::set_text( ui::node n, std::string_view text )
    {
        if( m_doc.text( n ) != text )
        {
            m_doc.set_text( n, text );
        }
    }

    void status_bar::set_selection( std::string_view selection )
    {
        set_text( m_selection, selection.empty() ? std::string( m_texts( "status.none" ) ) : m_texts.format( "status.selected", selection ) );
    }

    void status_bar::set_fps( std::optional<float> rate )
    {
        if( m_doc.has_class( m_fps, "status-hidden" ) == rate.has_value() )
        {
            m_doc.toggle_class( m_fps, "status-hidden", !rate );
        }
        if( rate )
        {
            set_text( m_fps, m_texts.format( "status.fps", static_cast<int>( std::lround( *rate ) ) ) );
        }
    }

    void status_bar::set_document( std::string_view text ) { set_text( m_document, text ); }

    void status_bar::set_progress( std::optional<float> fraction, std::string_view text )
    {
        if( m_doc.has_class( m_progress, "status-hidden" ) == fraction.has_value() )
        {
            m_doc.toggle_class( m_progress, "status-hidden", !fraction );
        }
        if( !fraction )
        {
            return;
        }
        const float percent = std::clamp( *fraction, 0.0f, 1.0f ) * 100.0f;
        if( percent != m_progress_percent )
        {
            m_progress_percent = percent;
            m_doc.edit_layout( m_progress_fill ).width = ui::length::percent( percent );
        }
        set_text( m_progress_text, text );
    }

    void status_bar::show( count& c, u64 value )
    {
        if( value == c.shown )
        {
            return;
        }
        c.shown = value;
        m_doc.toggle_class( c.box, "status-hidden", value == 0 );
        m_doc.set_text( c.text, std::format( "{}", value ) );
    }

    void status_bar::set_log_counts( u64 warning_count, u64 error_count )
    {
        show( m_warnings, warning_count );
        show( m_errors, error_count );
    }
}
