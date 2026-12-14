#include "ne/ui/ui_root.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <limits>

namespace ne::ui
{
    popup_axis fit_popup_axis( float wanted, float flipped, float length, float view_min, float view_max, float margin ) noexcept
    {
        popup_axis out{ .position = wanted };
        if( wanted + length > view_max - margin && flipped >= view_min + margin )
        {
            out.position = flipped;
            out.flipped = true;
        }
        out.position = std::max( std::min( out.position, view_max - margin - length ), view_min + margin );
        return out;
    }

    const platform::input_state ui_root::s_empty = [] {
        platform::input_state s;
        s.cursor = glm::vec2( -1.0f );
        return s;
    }();

    namespace
    {
        // ポインタの入力を外す(カーソルは外にいる)
        void strip_pointer( platform::input_state& s )
        {
            s.pointer_events.clear();
            s.buttons_down.reset();
            s.buttons_pressed.reset();
            s.mouse_delta = glm::vec2( 0.0f );
            s.wheel = 0.0f;
            s.wheel_horizontal = 0.0f;
            s.cursor = glm::vec2( -1.0f );
            s.cursor_inside = false;
        }

        // キーボードの入力を外す(押しているキーも渡さない)
        void strip_keyboard( platform::input_state& s )
        {
            s.keys_down.reset();
            s.keys_pressed.reset();
            s.text_events.clear();
            s.composition = {};
        }
    }

    ui_root::ui_root( text_system& text )
        : m_popup_doc( text ), m_popup_ui( m_popup_doc, { .keyboard_navigation = false, .gamepad_navigation = false } )
    {
        m_popup_doc.edit_visual( m_popup_doc.root() ).hit_testable = false;   // ポップアップの外は選ばない
        m_popup_doc.edit_layout( m_popup_doc.root() ).align_items = align::start;
        m_popup_layer = add_layer( m_popup_doc, m_popup_ui, { .order = std::numeric_limits<int>::max(), .takes_focus = false } );
    }

    ui_root::~ui_root() = default;

    ui_layer ui_root::add_layer( document& doc, interaction& interactor, ui_layer_options options )
    {
        const ui_layer id = m_next_id++;
        m_layers.push_back( { .id = id, .doc = &doc, .input = &interactor, .options = std::move( options ), .sequence = m_sequence++ } );
        m_layers.back().routed = s_empty;
        sort_layers();
        return id;
    }

    void ui_root::remove_layer( ui_layer layer )
    {
        if( layer == m_popup_layer )
        {
            return;
        }
        std::erase_if( m_layers, [ & ]( const layer_entry& l ) { return l.id == layer; } );
        for( ui_layer* l : { &m_pointer_owner, &m_keyboard_owner, &m_focus, &m_keyboard_capture } )
        {
            if( *l == layer )
            {
                *l = no_layer;
            }
        }
    }

    void ui_root::sort_layers()
    {
        std::stable_sort( m_layers.begin(), m_layers.end(), []( const layer_entry& a, const layer_entry& b ) {
            return a.options.order != b.options.order ? a.options.order > b.options.order : a.sequence > b.sequence;
        } );
    }

    ui_root::layer_entry* ui_root::find( ui_layer layer ) noexcept
    {
        const auto it = std::find_if( m_layers.begin(), m_layers.end(), [ & ]( const layer_entry& l ) { return l.id == layer; } );
        return it != m_layers.end() ? &*it : nullptr;
    }

    const ui_root::layer_entry* ui_root::find( ui_layer layer ) const noexcept
    {
        return const_cast<ui_root*>( this )->find( layer );
    }

    document& ui_root::document_of( ui_layer layer ) noexcept
    {
        layer_entry* l = find( layer );
        NE_ASSERT( l );
        return *l->doc;
    }

    interaction& ui_root::interaction_of( ui_layer layer ) noexcept
    {
        layer_entry* l = find( layer );
        NE_ASSERT( l );
        return *l->input;
    }

    const platform::input_state& ui_root::input( ui_layer layer ) const noexcept
    {
        const layer_entry* l = find( layer );
        return l ? l->routed : s_empty;
    }

    std::span<const platform::gamepad_state> ui_root::gamepads( ui_layer layer ) const noexcept
    {
        return has_keyboard( layer ) ? std::span<const platform::gamepad_state>( m_gamepads ) : std::span<const platform::gamepad_state>();
    }

    bool ui_root::hits( const layer_entry& layer, glm::vec2 point ) const
    {
        if( layer.options.hit )
        {
            return layer.options.hit( point );
        }
        const node n = layer.doc->hit_test( point );
        return ( n.valid() && n != layer.doc->root() ) || layer.doc->hit_test_scrollbar( point ).target.valid();
    }

    ui_layer ui_root::layer_at( glm::vec2 point ) const
    {
        for( const layer_entry& l : m_layers )
        {
            if( l.id != m_popup_layer && hits( l, point ) )
            {
                return l.id;
            }
        }
        return no_layer;
    }

    bool ui_root::popup_open() const noexcept
    {
        return std::any_of( m_popups.begin(), m_popups.end(), []( const ui_popup* p ) { return p->popup_open(); } );
    }

    void ui_root::close_popups()
    {
        for( ui_popup* p : m_popups )
        {
            if( p->popup_open() )
            {
                p->popup_dismiss();
            }
        }
    }

    void ui_root::add_popup( ui_popup& popup )
    {
        if( std::find( m_popups.begin(), m_popups.end(), &popup ) == m_popups.end() )
        {
            m_popups.push_back( &popup );
        }
    }

    void ui_root::remove_popup( ui_popup& popup ) noexcept
    {
        std::erase( m_popups, &popup );
    }

    void ui_root::handle_key( std::size_t index ) noexcept
    {
        if( index < m_keys_handled.size() )
        {
            m_keys_handled[ index ] = 1;
        }
    }

    void ui_root::release_keyboard( ui_layer layer ) noexcept
    {
        if( m_keyboard_capture == layer )
        {
            m_keyboard_capture = no_layer;
        }
    }

    void ui_root::report_text_input( ui_layer layer, const rect& caret )
    {
        m_text_inputs.push_back( { .layer = layer, .caret = caret } );
    }

    std::optional<rect> ui_root::text_input() const noexcept
    {
        for( const text_input_report& r : m_text_inputs )
        {
            if( r.layer == m_keyboard_owner )
            {
                return r.caret;
            }
        }
        return std::nullopt;
    }

    bool ui_root::keyboard_free() const noexcept
    {
        if( m_keyboard_owner == m_popup_layer || m_keyboard_capture != no_layer )
        {
            return false;
        }
        const layer_entry* owner = find( m_keyboard_owner );
        if( !owner )
        {
            return true;
        }
        const node focus = owner->input->focus();
        return owner->input->blur_pending() || !( focus.valid() && owner->doc->alive( focus ) && owner->doc->visual( focus ).text_input );
    }

    platform::cursor_shape ui_root::cursor() const noexcept
    {
        const layer_entry* owner = find( m_pointer_owner );
        return owner ? owner->input->cursor() : platform::cursor_shape::arrow;
    }

    bool ui_root::animating() const noexcept
    {
        return m_popup_doc.animating() || std::any_of( m_popups.begin(), m_popups.end(), []( const ui_popup* p ) { return p->popup_animating(); } );
    }

    // --- 1 フレーム ---

    void ui_root::begin_frame( const platform::input_state& raw, std::span<const platform::gamepad_state> pads, float dt )
    {
        m_raw = raw;
        m_keys_handled.assign( raw.text_events.size(), 0 );
        m_gamepads.assign( pads.begin(), pads.end() );
        m_delta_time = dt;
        m_text_inputs.clear();

        platform::input_state shared = raw;
        drop_swallowed_releases( shared );
        const ui_layer captured = captured_layer();
        close_popups_on_outside_press( shared, captured );
        const bool open = popup_open();
        const bool pressed = choose_pointer_owner( shared, captured, open );
        if( pressed && captured == no_layer && m_pointer_owner != m_popup_layer )
        {
            move_focus_to_pointer_owner();
        }
        choose_keyboard_owner( open );
        route_input( shared );

        // ポップアップのレイヤーの入力を処理する(ポップアップのウィジェットはこの後 interaction のイベントを読む)
        m_popup_ui.process( input( m_popup_layer ), gamepads( m_popup_layer ), dt );
    }

    // 閉じるだけにしたボタンを離したイベントは届けない
    void ui_root::drop_swallowed_releases( platform::input_state& shared )
    {
        std::erase_if( shared.pointer_events, [ & ]( const platform::pointer_event& e ) {
            const u8 bit = static_cast<u8>( 1u << static_cast<u8>( e.button ) );
            if( !e.down && ( m_swallowed_buttons & bit ) != 0 )
            {
                m_swallowed_buttons &= static_cast<u8>( ~bit );
                return true;
            }
            return false;
        } );
    }

    // 押したままの UI(前のフレームの状態)
    ui_layer ui_root::captured_layer() const
    {
        for( const layer_entry& l : m_layers )
        {
            if( l.input->capturing() )
            {
                return l.id;
            }
        }
        return no_layer;
    }

    // ポップアップの外を押したら閉じる(押した操作は、閉じるだけにするポップアップでなければ下の UI に届ける)
    void ui_root::close_popups_on_outside_press( platform::input_state& shared, ui_layer captured )
    {
        if( captured != m_popup_layer && popup_open() )
        {
            for( auto it = shared.pointer_events.begin(); it != shared.pointer_events.end(); ++it )
            {
                if( !it->down || hits( *find( m_popup_layer ), it->position ) )
                {
                    continue;
                }
                const bool blocks = std::any_of( m_popups.begin(), m_popups.end(),
                                                 []( const ui_popup* p ) { return p->popup_open() && p->popup_blocks_outside(); } );
                close_popups();
                if( blocks )
                {
                    m_swallowed_buttons |= static_cast<u8>( 1u << static_cast<u8>( it->button ) );
                    shared.pointer_events.erase( it );
                }
                break;
            }
        }
    }

    // ポインタの所有者: 押したまま → ポップアップ → 押した位置(無ければカーソル)の下の一番手前の UI。押したら true
    bool ui_root::choose_pointer_owner( const platform::input_state& shared, ui_layer captured, bool popup )
    {
        glm::vec2 point = shared.cursor;
        bool pressed = false;
        for( const platform::pointer_event& e : shared.pointer_events )
        {
            if( e.down )
            {
                point = e.position;
                pressed = true;
                break;
            }
        }
        if( captured != no_layer )
        {
            m_pointer_owner = captured;
        }
        else if( popup )
        {
            m_pointer_owner = m_popup_layer;
        }
        else
        {
            m_pointer_owner = shared.cursor_inside || pressed ? layer_at( point ) : no_layer;
        }
        return pressed;
    }

    // 押したらキーボードの所有者が替わる(ほかの UI を押したらキーボードを取ったのも外れる)
    void ui_root::move_focus_to_pointer_owner()
    {
        const layer_entry* owner = find( m_pointer_owner );
        if( !owner )
        {
            m_focus = no_layer;
        }
        else if( owner->options.takes_focus )
        {
            m_focus = owner->id;
        }
        if( !owner || owner->options.takes_focus )
        {
            // ほかの UI のフォーカスを外す(入力フィールドの編集を終える)
            for( layer_entry& l : m_layers )
            {
                if( l.id != m_pointer_owner && l.id != m_popup_layer )
                {
                    l.input->blur();
                }
            }
        }
        if( m_keyboard_capture != no_layer && m_keyboard_capture != m_pointer_owner )
        {
            m_keyboard_capture = no_layer;
        }
    }

    // キーボードの所有者: ポップアップ → キーボードを取った UI → 最後に押した UI(無ければ default_focus の UI)
    void ui_root::choose_keyboard_owner( bool popup )
    {
        if( m_focus != no_layer && !find( m_focus ) )
        {
            m_focus = no_layer;
        }
        ui_layer focus = m_focus;
        if( focus == no_layer )
        {
            for( const layer_entry& l : m_layers )
            {
                if( l.options.default_focus )
                {
                    focus = l.id;
                    break;
                }
            }
        }
        m_keyboard_owner = popup ? m_popup_layer : m_keyboard_capture != no_layer ? m_keyboard_capture : focus;
    }

    // UI ごとの入力(ポインタとキーボードは所有者にだけ渡す)
    void ui_root::route_input( const platform::input_state& shared )
    {
        for( layer_entry& l : m_layers )
        {
            l.routed = shared;
            if( l.id != m_pointer_owner )
            {
                strip_pointer( l.routed );
            }
            if( l.id != m_keyboard_owner )
            {
                strip_keyboard( l.routed );
            }
        }
    }

    void ui_root::end_frame( glm::vec2 viewport, float scale )
    {
        m_popup_doc.update( viewport, scale, m_delta_time );   // ウィジェットの置き直しは document_component として同じ update() の中で
    }
}
