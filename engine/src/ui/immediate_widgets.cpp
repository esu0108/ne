// ui::immediate のウィジェット: 文字、ボタン、チェック、スライダー、入力フィールド、コンボ、表、色見本

#include "ui/immediate_parts.h"

#include "ne/ui/text_field.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace ne::ui
{
    node immediate::combo_list() const noexcept
    {
        return m_combo->box();
    }

    node immediate::combo_row( std::size_t index ) const noexcept
    {
        return m_combo->row( index );
    }

    // --- ウィジェット ---

    void immediate::text( std::string_view content )
    {
        if( !can_place() )
        {
            return;
        }
        if( widget* w = use( auto_id( kind::text ), kind::text, [ & ]( widget& item, node parent ) { item.root = create_text( parent, content, "t text" ); } ) )
        {
            m_doc.set_text( w->root, content );   // 同じなら何もしない
            m_doc.toggle_class( w->root, "muted", false );   // text_muted() と同じ位置で替わったとき
        }
    }

    void immediate::text_muted( std::string_view content )
    {
        if( !can_place() )
        {
            return;
        }
        if( widget* w = use( auto_id( kind::text ), kind::text, [ & ]( widget& item, node parent ) { item.root = create_text( parent, content, "t text muted" ); } ) )
        {
            m_doc.set_text( w->root, content );
            m_doc.add_class( w->root, "muted" );   // text() と同じ位置で替わったとき
        }
    }

    void immediate::label_value( std::string_view label, std::string_view value )
    {
        if( !can_place() )
        {
            return;
        }
        widget* w = use( auto_id( kind::label_value ), kind::label_value, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 12.0f );
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "field", l );
            layout_style grow;
            grow.flex_grow = 1.0f;
            item.parts[ 0 ] = m_doc.create_text( item.root, label, {}, grow );
            m_doc.set_classes( item.parts[ 0 ], "t muted" );
            item.parts[ 1 ] = create_text( item.root, value, "t" );
        } );
        if( w )
        {
            m_doc.set_text( w->parts[ 0 ], label );
            m_doc.set_text( w->parts[ 1 ], value );
        }
    }

    bool immediate::button( std::string_view label )
    {
        if( !can_place() )
        {
            return false;
        }
        widget* w = use( make_id( label ), kind::button, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout();
            l.justify_content = justify::center;
            visual_style v;
            v.focusable = true;
            item.root = m_doc.create( parent, "button", l, v );
            item.parts[ 0 ] = create_text( item.root, display_label( label ), "t" );
        } );
        if( !w )
        {
            return false;
        }
        m_doc.set_text( w->parts[ 0 ], display_label( label ) );
        return m_ui.clicked( w->root );
    }

    bool immediate::checkbox( std::string_view label, bool& value )
    {
        if( !can_place() )
        {
            return false;
        }
        widget* w = use( make_id( label ), kind::checkbox, [ & ]( widget& item, node parent ) {
            visual_style v;
            v.focusable = true;
            item.root = m_doc.create( parent, "checkbox", detail::row_layout(), v );
            const node root_node = item.root;
            const node box = m_doc.create_canvas(
                root_node,
                [ this, root_node ]( draw_list& list, const canvas_context& c ) {
                    if( ( m_doc.state( root_node ) & state_bit::checked ) == 0 )
                    {
                        return;
                    }
                    const rect r = c.content;
                    const glm::vec2 points[] = { r.min + r.size() * glm::vec2( 0.22f, 0.52f ), r.min + r.size() * glm::vec2( 0.42f, 0.72f ),
                                                 r.min + r.size() * glm::vec2( 0.78f, 0.3f ) };
                    list.add_polyline( points, { .stroke = color::white().with_alpha( c.opacity ), .width = 2.0f * c.scale, .cap = line_cap::round } );
                },
                detail::fixed_size( 14.0f, 14.0f ) );
            m_doc.add_class( box, "check-box" );
            item.parts[ 0 ] = create_text( root_node, display_label( label ), "t" );
        } );
        if( !w )
        {
            return false;
        }
        bool changed = false;
        if( m_ui.clicked( w->root ) )
        {
            value = !value;
            changed = true;
        }
        m_doc.set_text( w->parts[ 0 ], display_label( label ) );
        m_doc.set_state( w->root, state_bit::checked, value );
        return changed;
    }

    void immediate::finish_edit( bool apply, float& value, float min, float max )
    {
        if( apply )
        {
            const std::string& content = m_edit.field->text();
            const char* begin = content.data();
            const char* end = content.data() + content.size();
            while( begin != end && ( *begin == ' ' || *begin == '+' ) )
            {
                ++begin;
            }
            float parsed = 0.0f;
            if( const auto r = std::from_chars( begin, end, parsed ); r.ec == std::errc() && std::isfinite( parsed ) )
            {
                value = std::clamp( parsed, std::min( min, max ), std::max( min, max ) );
            }
        }
        if( m_ui.focus() == m_edit.field->box() )
        {
            m_ui.set_focus( {} );
        }
        m_edit.field.reset();   // フィールドの要素も消える
        m_edit.id = 0;
    }

    bool immediate::slider( std::string_view label, float& value, float min, float max, int decimals )
    {
        if( !can_place() )
        {
            return false;
        }
        const widget_id id = make_id( label );
        widget* w = use( id, kind::slider, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 8.0f );
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "slider", l );
            layout_style track_layout = detail::row_layout();
            track_layout.justify_content = justify::center;
            track_layout.flex_grow = 1.0f;
            track_layout.height = length::px( 20.0f );
            track_layout.min_width = length::px( 40.0f );
            track_layout.overflow = overflow::hidden;
            visual_style track_look;
            track_look.focusable = true;
            item.parts[ 0 ] = m_doc.create( item.root, "slider-track", track_layout, track_look );
            layout_style fill;
            fill.position = position::absolute;
            fill.width = length::percent( 0.0f );
            fill.height = length::percent( 100.0f );
            item.parts[ 1 ] = m_doc.create( item.parts[ 0 ], "slider-fill", fill );
            item.parts[ 2 ] = create_text( item.parts[ 0 ], "", "t slider-value" );
            item.parts[ 3 ] = create_text( item.root, display_label( label ), "t" );
        } );
        if( !w )
        {
            return false;
        }
        const node track = w->parts[ 0 ];
        const float before = value;

        if( m_edit.field && m_edit.id == id )
        {
            process_slider_edit( value, min, max );
        }
        else
        {
            drag_slider( id, track, value, min, max );
        }

        // 表示(変わったときだけ書き換える)
        const float t = max != min ? std::clamp( ( value - min ) / ( max - min ), 0.0f, 1.0f ) : 0.0f;
        if( std::abs( t - w->shown ) > 1e-5f )
        {
            m_doc.edit_layout( w->parts[ 1 ] ).width = length::percent( t * 100.0f );
            w->shown = t;
        }
        m_doc.set_text( w->parts[ 2 ], std::format( "{:.{}f}", value, std::clamp( decimals, 0, 9 ) ) );
        m_doc.set_text( w->parts[ 3 ], display_label( label ) );
        return value != before;
    }

    // 数値の入力(作ったフレームの入力は、作るきっかけの Ctrl+クリックなので渡さない)。Esc でやめ、Enter かフォーカスを外して決める
    void immediate::process_slider_edit( float& value, float min, float max )
    {
        if( m_edit.created_frame != m_frame )
        {
            m_edit.field->process();
            bool escape = false;
            for( const platform::text_event& e : m_input->text_events )
            {
                escape |= e.type == platform::text_event::kind::key && e.pressed_key == platform::key::escape;
            }
            if( escape )
            {
                finish_edit( false, value, min, max );
            }
            else if( m_edit.field->submitted() || !m_edit.field->focused() )
            {
                finish_edit( true, value, min, max );
            }
        }
    }

    // 押した・押している位置の値にする。Ctrl+クリックで数値の入力を始める
    void immediate::drag_slider( widget_id id, node track, float& value, float min, float max )
    {
        // このフレームに押した(押して離したのも含む)か、押している
        bool pressed_now = false;
        glm::vec2 press_position( 0.0f );
        for( const event& e : m_ui.events() )
        {
            if( e.type == event_type::press && e.button == platform::mouse_button::left && m_doc.within( e.target, track ) )
            {
                pressed_now = true;
                press_position = e.position;
            }
        }
        const bool held = m_ui.pressed( track );
        const bool start_edit = pressed_now && m_input->down( platform::key::control );
        if( start_edit )
        {
            begin_slider_edit( id, track, value );
        }
        else if( pressed_now || held )
        {
            const rect area = m_doc.content_bounds( track );
            const float x = held ? m_input->cursor.x : press_position.x;
            if( area.width() > 0.0f )
            {
                const float t = std::clamp( ( x - area.min.x ) / area.width(), 0.0f, 1.0f );
                value = min + ( max - min ) * t;
            }
        }
    }

    // 溝の上に数値の入力フィールドを作る(ほかのスライダーの入力はやめる)
    void immediate::begin_slider_edit( widget_id id, node track, float value )
    {
        if( m_edit.field )
        {
            m_edit.field.reset();   // ほかのスライダーの入力はやめる(フィールドの要素も消える)
        }
        layout_style box;
        box.position = position::absolute;
        box.width = length::percent( 100.0f );
        box.height = length::percent( 100.0f );
        box.align_items = align::center;
        text_field_options options;
        options.text.size = 12.0f;
        options.text.wrap = false;
        options.text.style.fill = color::rgb( 0xE8E8EE );
        options.board = m_settings.text_clipboard;
        m_edit.field = std::make_unique<text_field>( m_doc, m_ui, track, options, box );
        m_doc.add_class( m_edit.field->box(), "slider-input" );
        m_edit.field->set_text( std::format( "{}", value ) );
        m_edit.field->select_all();
        m_ui.set_focus( m_edit.field->box() );
        m_edit.id = id;
        m_edit.created_frame = m_frame;
    }

    bool immediate::slider( std::string_view label, int& value, int min, int max )
    {
        float v = static_cast<float>( value );
        slider( label, v, static_cast<float>( min ), static_cast<float>( max ), 0 );
        const int rounded = static_cast<int>( std::lround( v ) );
        const bool changed = rounded != value;
        value = rounded;
        return changed;
    }

    bool immediate::drag_float( std::string_view label, float& value, float speed, int decimals )
    {
        return drag_number( label, value, speed, decimals, false );
    }

    bool immediate::drag_int( std::string_view label, int& value, float speed )
    {
        float v = static_cast<float>( value );
        drag_number( label, v, speed, 0, true );
        const int rounded = static_cast<int>( std::lround( v ) );
        const bool changed = rounded != value;
        value = rounded;
        return changed;
    }

    bool immediate::drag_number( std::string_view label, float& value, float speed, int decimals, bool integer )
    {
        if( !can_place() )
        {
            return false;
        }
        const widget_id id = make_id( label );
        widget* w = use( id, kind::drag, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 8.0f );
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "slider", l );
            layout_style track_layout = detail::row_layout();
            track_layout.justify_content = justify::center;
            track_layout.flex_grow = 1.0f;
            track_layout.height = length::px( 20.0f );
            track_layout.min_width = length::px( 40.0f );
            track_layout.overflow = overflow::hidden;
            visual_style track_look;
            track_look.focusable = true;
            item.parts[ 0 ] = m_doc.create( item.root, "slider-track", track_layout, track_look );
            item.parts[ 2 ] = create_text( item.parts[ 0 ], "", "t slider-value" );
            item.parts[ 3 ] = create_text( item.root, display_label( label ), "t" );
        } );
        if( !w )
        {
            return false;
        }
        const float before = value;
        if( m_edit.field && m_edit.id == id )
        {
            process_slider_edit( value, std::numeric_limits<float>::lowest(), std::numeric_limits<float>::max() );
        }
        else
        {
            drag_value( *w, id, value, speed, integer );
        }
        m_doc.set_text( w->parts[ 2 ], std::format( "{:.{}f}", value, std::clamp( decimals, 0, 9 ) ) );
        m_doc.set_text( w->parts[ 3 ], display_label( label ) );
        return value != before;
    }

    // 押した位置を覚え、押している間はポインタの横の移動量 × speed だけ動かす。Ctrl+クリックで数値の入力を始める
    void immediate::drag_value( widget& w, widget_id id, float& value, float speed, bool integer )
    {
        const node track = w.parts[ 0 ];
        bool pressed_now = false;
        for( const event& e : m_ui.events() )
        {
            if( e.type == event_type::press && e.button == platform::mouse_button::left && m_doc.within( e.target, track ) )
            {
                pressed_now = true;
            }
        }
        if( pressed_now && m_input->down( platform::key::control ) )
        {
            begin_slider_edit( id, track, value );
            return;
        }
        if( pressed_now )
        {
            w.shown = m_input->cursor.x;
            w.drag_remainder = 0.0f;
            return;
        }
        if( !m_ui.pressed( track ) )
        {
            return;
        }
        const float moved = ( m_input->cursor.x - w.shown ) * speed;
        w.shown = m_input->cursor.x;
        if( integer )
        {
            w.drag_remainder += moved;
            const float whole = std::trunc( w.drag_remainder );
            value += whole;
            w.drag_remainder -= whole;
        }
        else
        {
            value += moved;
        }
    }

    // --- 入力フィールド・選択肢 ---

    bool immediate::input_text( std::string_view label, std::string& value, const input_text_options& options )
    {
        if( !can_place() )
        {
            return false;
        }
        widget* w = use( make_id( label ), kind::input, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 8.0f );
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "input", l );
            layout_style box;
            box.flex_grow = 1.0f;
            box.height = length::px( 22.0f );
            box.min_width = length::px( 40.0f );
            box.align_items = align::center;
            text_field_options o;
            o.max_length = options.max_length;
            o.placeholder = std::string( options.placeholder );
            o.text.size = 12.0f;
            o.text.wrap = false;
            o.text.style.fill = color::rgb( 0xE8E8EE );
            o.board = m_settings.text_clipboard;
            item.field = std::make_unique<text_field>( m_doc, m_ui, item.root, o, box );
            m_doc.add_class( item.field->box(), "input-box" );
            item.field->set_text( value );
            item.parts[ 0 ] = create_text( item.root, display_label( label ), "t" );
        } );
        if( !w || !w->field )
        {
            return false;
        }
        text_field& field = *w->field;
        field.process();
        bool changed = false;
        if( field.changed() )
        {
            value = field.text();
            changed = true;
        }
        else if( !field.focused() && field.text() != value )
        {
            field.set_text( value );   // ゲームが値を変えた
        }
        m_doc.set_text( w->parts[ 0 ], display_label( label ) );
        return changed;
    }

    bool immediate::combo( std::string_view label, int& index, std::span<const std::string_view> items )
    {
        if( !can_place() )
        {
            return false;
        }
        const widget_id id = make_id( label );
        widget* w = use( id, kind::combo, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 8.0f );
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "combo", l );
            layout_style box = detail::row_layout();
            box.flex_grow = 1.0f;
            box.height = length::px( 22.0f );
            box.min_width = length::px( 40.0f );
            visual_style look;
            look.focusable = true;
            item.parts[ 0 ] = m_doc.create( item.root, "combo-box", box, look );
            layout_style grow;
            grow.flex_grow = 1.0f;
            item.parts[ 1 ] = m_doc.create_text( item.parts[ 0 ], "", {}, grow );
            m_doc.set_classes( item.parts[ 1 ], "t" );
            m_doc.create_canvas(
                item.parts[ 0 ],
                []( draw_list& list, const canvas_context& c ) {
                    const rect r = c.content;
                    const glm::vec2 m = ( r.min + r.max ) * 0.5f;
                    const float k = std::min( r.width(), r.height() ) * 0.3f;
                    const glm::vec2 points[] = { m + glm::vec2( -k, -k * 0.5f ), m + glm::vec2( 0, k * 0.5f ), m + glm::vec2( k, -k * 0.5f ) };
                    list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.5f * c.scale, .cap = line_cap::round } );
                },
                detail::fixed_size( 10.0f, 10.0f ) );
            item.parts[ 2 ] = create_text( item.root, display_label( label ), "t" );
        } );
        if( !w )
        {
            return false;
        }
        const node box = w->parts[ 0 ];
        bool changed = false;
        if( m_combo->open_for( id ) )
        {
            // 一覧の行を押したら選ぶ。Esc なら閉じる(外を押したら ui_root が閉じる)
            if( const auto k = m_combo->clicked(); k && *k < items.size() )
            {
                changed = index != static_cast<int>( *k );
                index = static_cast<int>( *k );
                m_combo->close();
            }
            else if( m_combo->escape() || items.empty() )
            {
                m_combo->close();
            }
        }
        else if( m_ui.clicked( box ) && !items.empty() && !m_combo->dismissed() )
        {
            m_combo->open( id );   // 押して開いたままの一覧を、同じ箱を押して閉じたフレームには開き直さない
        }
        if( m_combo->open_for( id ) )
        {
            m_combo->update( items, index, m_doc.bounds( box ), m_scale );
        }

        const bool valid = index >= 0 && static_cast<std::size_t>( index ) < items.size();
        m_doc.set_text( w->parts[ 1 ], valid ? items[ static_cast<std::size_t>( index ) ] : std::string_view() );
        m_doc.set_text( w->parts[ 2 ], display_label( label ) );
        return changed;
    }

    // --- 表・色 ---

    void immediate::begin_table( std::string_view id, std::span<const float> weights )
    {
        if( !can_place() )
        {
            m_containers.push_back( {} );
            m_tables.emplace_back();
            return;
        }
        const widget_id table_id = make_id( id );
        widget* w = use( table_id, kind::table, [ & ]( widget& item, node parent ) {
            layout_style l;
            l.direction = flex_direction::column;
            l.align_self = align::stretch;
            item.root = m_doc.create( parent, "table", l );
        } );
        if( !w )
        {
            m_containers.push_back( {} );
            m_tables.emplace_back();
            return;
        }
        m_containers.push_back( { .parent = w->root, .next = m_doc.first_child( w->root ), .id = table_id } );
        m_tables.push_back( { .weights = std::vector<float>( weights.begin(), weights.end() ) } );
    }

    void immediate::table_row( std::span<const std::string_view> cells, bool header )
    {
        if( !can_place() || m_tables.empty() )
        {
            return;
        }
        const u32 row_index = header ? 0 : m_tables.back().rows++;
        widget* w = use( auto_id( kind::table_row ), kind::table_row, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout( 8.0f );
            item.root = m_doc.create( parent, "table-row", l );
        } );
        if( !w )
        {
            return;
        }
        const std::vector<float>& weights = m_tables.back().weights;
        if( w->items.size() != cells.size() )
        {
            for( const node c : w->items )
            {
                m_doc.destroy( m_doc.parent( c ) );
            }
            w->items.clear();
            for( std::size_t k = 0; k < cells.size(); ++k )
            {
                layout_style cell;
                cell.flex_grow = k < weights.size() ? weights[ k ] : 1.0f;
                cell.flex_basis = length::px( 0.0f );
                cell.min_width = length::px( 0.0f );
                cell.overflow = overflow::hidden;   // 長い文字は切る
                const node box = m_doc.create( w->root, "table-cell", cell );
                w->items.push_back( create_text( box, "", "t" ) );
            }
        }
        for( std::size_t k = 0; k < cells.size(); ++k )
        {
            m_doc.set_text( w->items[ k ], cells[ k ] );
        }
        m_doc.toggle_class( w->root, "header", header );
        m_doc.toggle_class( w->root, "odd", !header && ( row_index % 2 ) == 1 );
    }

    void immediate::end_table()
    {
        NE_ASSERT( m_containers.size() > 1 && !m_tables.empty() );
        if( m_containers.size() > 1 )
        {
            m_containers.pop_back();
        }
        if( !m_tables.empty() )
        {
            m_tables.pop_back();
        }
    }

    void immediate::color_swatch( std::string_view label, color value )
    {
        if( !can_place() )
        {
            return;
        }
        widget* w = use( auto_id( kind::swatch ), kind::swatch, [ & ]( widget& item, node parent ) {
            item.root = m_doc.create( parent, "swatch", detail::row_layout( 8.0f ) );
            item.parts[ 0 ] = m_doc.create( item.root, "swatch-box", detail::fixed_size( 28.0f, 14.0f ) );
            item.parts[ 1 ] = create_text( item.root, label, "t" );
            item.shown_color = color{ 1, 2, 3, 4 };   // 初めは必ず書く
        } );
        if( !w )
        {
            return;
        }
        if( w->shown_color != value )
        {
            m_doc.edit_visual( w->parts[ 0 ] ).background.fill = value;
            w->shown_color = value;
        }
        m_doc.set_text( w->parts[ 1 ], label );
    }
}
