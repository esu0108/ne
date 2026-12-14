#include "color_picker.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/image.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace ne::editor
{
    namespace
    {
        constexpr float plane_width = 212.0f;
        constexpr float plane_height = 150.0f;
        constexpr float bar_height = 12.0f;
        constexpr float marker_size = 12.0f;   // 四角のマーク(丸)
        constexpr float bar_marker_width = 6.0f;
        constexpr std::string_view channel_names[] = { "R", "G", "B", "A" };

        constexpr std::string_view style = R"nss(
.cp-panel { padding: 10px; gap: 8px; background: #232737f8; border: 1px #ffffff26; border-radius: 8px; box-shadow: 0 6px 18px #00000080; }
.cp-plane { border-radius: 4px; cursor: pointer; }
.cp-plane-white { border-radius: 4px; background: linear-gradient( 90deg, #ffffff, #ffffff00 ); }
.cp-plane-black { border-radius: 4px; background: linear-gradient( 180deg, #00000000, #000000 ); }
.cp-plane-marker { border-radius: 6px; border: 2px #ffffff; box-shadow: 0 0 2px #000000c0; }
.cp-bar { border-radius: 3px; cursor: pointer; }
.cp-alpha-back { border-radius: 3px; background: #6b6f78; }
.cp-bar-marker { border-radius: 2px; border: 1px #ffffff; background: #ffffff40; box-shadow: 0 0 2px #000000c0; }
.cp-hex-row { gap: 6px; }
.cp-swatch { width: 26px; height: 26px; border-radius: 4px; border: 1px $border; flex-shrink: 0; }
.cp-hex { height: 26px; padding: 0 6px; border-radius: 4px; background: $field; border: 1px $border; }
.cp-hex:focus { border-color: $accent; }
.cp-channels { gap: 4px; }
.cp-title { font-size: 11px; color: $text-muted; white-space: nowrap; }
.cp-names { flex-direction: row; flex-wrap: wrap; gap: 4px; }
.cp-name { height: 20px; gap: 4px; padding: 0 7px 0 4px; border-radius: 10px; border: 1px $border; cursor: pointer; }
.cp-name:hover { background: $hover; }
.cp-name-swatch { width: 12px; height: 12px; border-radius: 6px; flex-shrink: 0; }
.cp-name-label { font-size: 11px; color: $text-body; white-space: nowrap; }
)nss";

        // 色相の帯の 6 つの区間(赤 → 黄 → 緑 → 水色 → 青 → 紫 → 赤)
        constexpr u32 hue_stops[] = { 0xff0000, 0xffff00, 0x00ff00, 0x00ffff, 0x0000ff, 0xff00ff, 0xff0000 };

        float clamp01( float v ) noexcept { return std::clamp( v, 0.0f, 1.0f ); }

        u8 to_byte( float v ) noexcept { return static_cast<u8>( std::lround( clamp01( v ) * 255.0f ) ); }

        ui::layout_style absolute_box( float left, float top, float width, float height )
        {
            ui::layout_style l;
            l.position = ui::position::absolute;
            l.inset = { left, top, 0.0f, 0.0f };
            l.width = ui::length::px( width );
            l.height = ui::length::px( height );
            return l;
        }

        ui::layout_style fill_box()
        {
            ui::layout_style l;
            l.position = ui::position::absolute;
            l.width = ui::length::percent( 100.0f );
            l.height = ui::length::percent( 100.0f );
            return l;
        }

        // 16 進の桁の数(# と空白を除く)
        std::size_t hex_digits( std::string_view text ) noexcept
        {
            return static_cast<std::size_t>( std::ranges::count_if( text, []( char c ) { return c != '#' && c != ' '; } ) );
        }

        ui::visual_style no_hits()
        {
            ui::visual_style v;
            v.hit_testable = false;
            return v;
        }
    }

    glm::vec3 hsv_to_rgb( glm::vec3 hsv ) noexcept
    {
        const float h = ( hsv.x - std::floor( hsv.x ) ) * 6.0f;
        const float s = clamp01( hsv.y );
        const float v = clamp01( hsv.z );
        const auto channel = [ & ]( float n ) {
            const float k = std::fmod( n + h, 6.0f );
            return v - v * s * std::clamp( std::min( k, 4.0f - k ), 0.0f, 1.0f );
        };
        return { channel( 5.0f ), channel( 3.0f ), channel( 1.0f ) };
    }

    glm::vec3 rgb_to_hsv( glm::vec3 rgb ) noexcept
    {
        const float high = std::max( { rgb.r, rgb.g, rgb.b } );
        const float low = std::min( { rgb.r, rgb.g, rgb.b } );
        const float range = high - low;
        float h = 0.0f;
        if( range > 0.0f )
        {
            if( high == rgb.r )
            {
                h = ( rgb.g - rgb.b ) / range;
            }
            else if( high == rgb.g )
            {
                h = 2.0f + ( rgb.b - rgb.r ) / range;
            }
            else
            {
                h = 4.0f + ( rgb.r - rgb.g ) / range;
            }
            h /= 6.0f;
            if( h < 0.0f )
            {
                h += 1.0f;
            }
        }
        return { h, high > 0.0f ? range / high : 0.0f, high };
    }

    glm::vec4 linear_to_srgb( glm::vec4 linear ) noexcept
    {
        return { image::linear_to_srgb( linear.r ), image::linear_to_srgb( linear.g ), image::linear_to_srgb( linear.b ), clamp01( linear.a ) };
    }

    glm::vec4 srgb_to_linear( glm::vec4 srgb ) noexcept
    {
        return { image::srgb_to_linear( clamp01( srgb.r ) ), image::srgb_to_linear( clamp01( srgb.g ) ), image::srgb_to_linear( clamp01( srgb.b ) ),
                 clamp01( srgb.a ) };
    }

    ui::color to_ui_color( glm::vec4 linear ) noexcept
    {
        const glm::vec4 s = linear_to_srgb( linear );
        return { to_byte( s.r ), to_byte( s.g ), to_byte( s.b ), to_byte( s.a ) };
    }

    glm::vec4 from_ui_color( ui::color c ) noexcept { return srgb_to_linear( glm::vec4( c.r, c.g, c.b, c.a ) / 255.0f ); }

    std::string color_hex( glm::vec4 linear, bool alpha )
    {
        const ui::color c = to_ui_color( linear );
        return alpha ? std::format( "#{:02X}{:02X}{:02X}{:02X}", c.r, c.g, c.b, c.a ) : std::format( "#{:02X}{:02X}{:02X}", c.r, c.g, c.b );
    }

    std::optional<glm::vec4> parse_color_hex( std::string_view text )
    {
        while( !text.empty() && text.front() == ' ' )
        {
            text.remove_prefix( 1 );
        }
        while( !text.empty() && text.back() == ' ' )
        {
            text.remove_suffix( 1 );
        }
        if( text.starts_with( '#' ) )
        {
            text.remove_prefix( 1 );
        }
        if( text.size() != 6 && text.size() != 8 )
        {
            return std::nullopt;
        }
        u32 packed = 0;
        const auto [ end, error ] = std::from_chars( text.data(), text.data() + text.size(), packed, 16 );
        if( error != std::errc() || end != text.data() + text.size() )
        {
            return std::nullopt;
        }
        return from_ui_color( text.size() == 6 ? ui::color::rgb( packed ) : ui::color::rgba( packed ) );
    }

    color_picker::color_picker( ui::ui_root& root, const text_catalog& texts, ui::clipboard* board )
        : m_root( root ), m_doc( root.popup_document() ), m_texts( texts ), m_board( board )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_color_picker.nss", style );
        m_root.add_popup( *this );
        m_doc.add_component( *this );
    }

    color_picker::~color_picker()
    {
        close();
        m_doc.remove_component( *this );
        m_root.remove_popup( *this );
    }

    void color_picker::open( glm::vec4 linear, color_picker_options options, const ui::document& anchor_doc, ui::node anchor )
    {
        close();
        m_options = std::move( options );
        m_anchor_doc = &anchor_doc;
        m_anchor = anchor;
        m_anchor_rect = anchor_doc.bounds( anchor );
        m_place.reset();
        m_dismissed = false;
        m_value = m_options.alpha ? linear : glm::vec4( glm::vec3( linear ), 1.0f );
        m_hsv = rgb_to_hsv( glm::vec3( linear_to_srgb( m_value ) ) );

        ui::layout_style layer;
        layer.position = ui::position::absolute;
        layer.width = ui::length::px( 0.0f );
        layer.height = ui::length::px( 0.0f );
        m_layer = m_doc.create( m_doc.root(), "cp-layer", layer, no_hits() );

        ui::layout_style box = column_layout();
        box.position = ui::position::absolute;
        ui::visual_style look;
        look.opacity = 0.0f;   // 置くまで見せない(after_layout)
        m_panel = m_doc.create( m_layer, "cp-panel", box, look );
        if( !m_options.title.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_panel, m_options.title ), "cp-title" );
        }

        // 彩度・明度の四角: 色相の色の上に、左から白、下へ黒を重ねる
        ui::layout_style square;
        square.position = ui::position::relative;
        square.width = ui::length::px( plane_width );
        square.height = ui::length::px( plane_height );
        square.flex_shrink = 0.0f;
        m_plane = m_doc.create( m_panel, "cp-plane", square );
        m_doc.create( m_plane, "cp-plane-white", fill_box(), no_hits() );
        m_doc.create( m_plane, "cp-plane-black", fill_box(), no_hits() );
        m_plane_marker = m_doc.create( m_plane, "cp-plane-marker", absolute_box( 0.0f, 0.0f, marker_size, marker_size ), no_hits() );

        // 色相の帯
        ui::layout_style strip = row_layout();
        strip.height = ui::length::px( bar_height );
        strip.position = ui::position::relative;
        strip.width = ui::length::px( plane_width );
        m_hue = m_doc.create( m_panel, "cp-bar", strip );
        for( std::size_t i = 0; i + 1 < std::size( hue_stops ); ++i )
        {
            ui::visual_style segment = no_hits();
            segment.background.gradient = ui::linear_gradient{ ui::color::rgb( hue_stops[ i ] ), ui::color::rgb( hue_stops[ i + 1 ] ), 90.0f };
            ui::layout_style piece = grow_layout();
            piece.height = ui::length::percent( 100.0f );
            m_doc.create( m_hue, piece, segment );
        }
        m_hue_marker = m_doc.create( m_hue, "cp-bar-marker", absolute_box( 0.0f, -1.0f, bar_marker_width, bar_height + 2.0f ), no_hits() );

        // 不透明度の帯(灰色の上に、透明から今の色へ)
        if( m_options.alpha )
        {
            m_alpha_bar = m_doc.create( m_panel, "cp-bar", strip );
            m_doc.create( m_alpha_bar, "cp-alpha-back", fill_box(), no_hits() );
            m_alpha_fill = m_doc.create( m_alpha_bar, fill_box(), no_hits() );
            m_alpha_marker = m_doc.create( m_alpha_bar, "cp-bar-marker", absolute_box( 0.0f, -1.0f, bar_marker_width, bar_height + 2.0f ), no_hits() );
        }

        // 色見本と 16 進(大きさはクラス)
        const ui::node hex_row = m_doc.create( m_panel, "cp-hex-row", row_layout() );
        m_swatch = m_doc.create( hex_row, "cp-swatch" );
        m_hex = std::make_unique<ui::text_field>( m_doc, m_root.popup_interaction(), hex_row, editor_field_options( 12.0f, m_board ), grow_layout() );
        m_doc.add_class( m_hex->box(), "cp-hex" );

        // R G B (A)(線形)
        const ui::node channels = m_doc.create( m_panel, "cp-channels", row_layout() );
        for( std::size_t i = 0; i < ( m_options.alpha ? 4u : 3u ); ++i )
        {
            ui::layout_style each = grow_layout();
            each.width = ui::length::px( 0.0f );
            m_channels[ i ] = std::make_unique<ui::number_field>(
                m_doc, m_root.popup_interaction(), channels,
                ui::number_field_options{ .min = 0.0, .max = 1.0, .step = 0.005, .decimals = 3, .label = std::string( channel_names[ i ] ), .board = m_board },
                each );
        }

        // 名前付きの色
        if( !m_options.names.empty() )
        {
            const ui::node names = m_doc.create( m_panel, "cp-names", ui::layout_style{} );
            for( const named_color& n : m_options.names )
            {
                const ui::node chip = m_doc.create( names, "cp-name", row_layout() );
                const ui::node dot = m_doc.create( chip, "cp-name-swatch" );
                m_doc.edit_visual( dot ).background.fill = to_ui_color( n.linear );
                m_doc.set_classes( m_doc.create_text( chip, n.name ), "cp-name-label" );
                m_name_chips.push_back( chip );
            }
        }
        show();
    }

    void color_picker::toggle( glm::vec4 linear, color_picker_options options, const ui::document& anchor_doc, ui::node anchor )
    {
        const bool same = m_anchor_doc == &anchor_doc && m_anchor == anchor;
        if( same && ( is_open() || m_dismissed ) )
        {
            close();
            m_dismissed = false;
            return;
        }
        open( linear, std::move( options ), anchor_doc, anchor );
    }

    void color_picker::close()
    {
        m_hex.reset();   // 要素より先にウィジェットを外す
        for( auto& c : m_channels )
        {
            c.reset();
        }
        if( m_layer.valid() && m_doc.alive( m_layer ) )
        {
            m_doc.destroy( m_layer );
        }
        m_layer = m_panel = m_plane = m_plane_marker = m_hue = m_hue_marker = m_alpha_bar = m_alpha_fill = m_alpha_marker = m_swatch = {};
        m_name_chips.clear();
        m_held = part::none;
        m_was_dragging = false;
    }

    void color_picker::popup_dismiss()
    {
        close();
        m_dismissed = true;
    }

    bool color_picker::dragging() const noexcept
    {
        return m_held != part::none ||
               std::ranges::any_of( m_channels, []( const std::unique_ptr<ui::number_field>& c ) { return c && c->dragging(); } );
    }

    bool color_picker::typing() const noexcept
    {
        return ( m_hex && m_hex->focused() ) ||
               std::ranges::any_of( m_channels, []( const std::unique_ptr<ui::number_field>& c ) { return c && c->editing(); } );
    }

    void color_picker::set_value( glm::vec4 linear )
    {
        if( !m_options.alpha )
        {
            linear.a = 1.0f;
        }
        if( linear == m_value || dragging() )
        {
            return;   // 打ち込み中のフィールドは show() が替えない
        }
        take_value( linear );
        show();
    }

    void color_picker::take_value( glm::vec4 linear )
    {
        m_value = linear;
        const glm::vec3 next = rgb_to_hsv( glm::vec3( linear_to_srgb( linear ) ) );
        m_hsv.z = next.z;
        if( next.z > 0.0f )
        {
            m_hsv.y = next.y;   // 黒なら彩度を残す
        }
        if( next.y > 0.0f && next.z > 0.0f )
        {
            m_hsv.x = next.x;   // 灰色・黒なら色相を残す
        }
    }

    void color_picker::set_from_hsv() { m_value = srgb_to_linear( glm::vec4( hsv_to_rgb( m_hsv ), m_value.a ) ); }

    ui::node color_picker::area_of( part p ) const noexcept
    {
        switch( p )
        {
        case part::plane: return m_plane;
        case part::hue: return m_hue;
        case part::alpha: return m_alpha_bar;
        case part::none: break;
        }
        return {};
    }

    void color_picker::drag( part target, glm::vec2 cursor )
    {
        const ui::rect area = m_doc.bounds( area_of( target ) );
        if( area.width() <= 0.0f || area.height() <= 0.0f )
        {
            return;
        }
        const float x = clamp01( ( cursor.x - area.min.x ) / area.width() );
        const glm::vec4 before = m_value;
        switch( target )
        {
        case part::plane:
            m_hsv.y = x;
            m_hsv.z = 1.0f - clamp01( ( cursor.y - area.min.y ) / area.height() );
            set_from_hsv();
            break;
        case part::hue:
            m_hsv.x = std::min( x, 0.9999f );   // 右端も赤(1 は 0 と同じ)
            set_from_hsv();
            break;
        case part::alpha: m_value.a = x; break;
        case part::none: break;
        }
        if( m_value != before )
        {
            m_changed = m_value;
        }
        show();
    }

    void color_picker::press_areas()
    {
        ui::interaction& input = m_root.popup_interaction();
        for( const ui::event& e : input.events() )
        {
            if( e.type != ui::event_type::press || e.button != platform::mouse_button::left )
            {
                continue;
            }
            for( const part p : { part::plane, part::hue, part::alpha } )
            {
                const ui::node area = area_of( p );
                if( area.valid() && m_doc.within( e.target, area ) )
                {
                    m_held = p;
                    drag( p, e.position );
                }
            }
        }
        if( m_held != part::none )
        {
            if( input.pressed( area_of( m_held ) ) )
            {
                drag( m_held, input.frame_input().cursor );
            }
            else
            {
                m_held = part::none;
            }
        }
    }

    // 16 進: Enter か外へ出たときに読む(読めなければ今の値に戻す。6 桁なら不透明度はそのまま)
    void color_picker::read_hex()
    {
        const bool was_focused = m_hex->focused();
        m_hex->process();
        if( !m_hex->submitted() && !( was_focused && !m_hex->focused() ) )
        {
            return;
        }
        if( auto parsed = parse_color_hex( m_hex->text() ) )
        {
            if( !m_options.alpha )
            {
                parsed->a = 1.0f;
            }
            else if( hex_digits( m_hex->text() ) == 6 )
            {
                parsed->a = m_value.a;
            }
            if( *parsed != m_value )
            {
                take_value( *parsed );
                m_changed = m_value;
            }
        }
        m_hex->set_text( color_hex( m_value, m_options.alpha ) );
    }

    void color_picker::read_channels()
    {
        for( std::size_t i = 0; i < m_channels.size(); ++i )
        {
            if( !m_channels[ i ] )
            {
                continue;
            }
            m_channels[ i ]->process();
            if( m_channels[ i ]->changed() )
            {
                glm::vec4 next = m_value;
                next[ static_cast<int>( i ) ] = static_cast<float>( m_channels[ i ]->value() );
                take_value( next );
                m_changed = m_value;
            }
        }
    }

    void color_picker::read_names()
    {
        ui::interaction& input = m_root.popup_interaction();
        for( std::size_t i = 0; i < m_name_chips.size(); ++i )
        {
            if( input.clicked( m_name_chips[ i ] ) )
            {
                take_value( m_options.alpha ? m_options.names[ i ].linear : glm::vec4( glm::vec3( m_options.names[ i ].linear ), 1.0f ) );
                m_changed = m_value;
                m_chosen_name = m_options.names[ i ].name;
            }
        }
    }

    // Esc で閉じる(数のフィールドの打ち込み中は、そのフィールドが Esc でやめる)
    void color_picker::close_on_escape()
    {
        if( std::ranges::any_of( m_channels, []( const std::unique_ptr<ui::number_field>& c ) { return c && c->editing(); } ) )
        {
            return;
        }
        const platform::input_state& keys = m_root.input( m_root.popup_layer() );
        for( std::size_t i = 0; i < keys.text_events.size(); ++i )
        {
            const platform::text_event& e = keys.text_events[ i ];
            if( e.type == platform::text_event::kind::key && e.pressed_key == platform::key::escape && !m_root.key_handled( i ) )
            {
                m_root.handle_key( i );
                close();
                return;
            }
        }
    }

    void color_picker::process()
    {
        m_changed.reset();
        m_chosen_name.reset();
        m_drag_ended = false;
        if( m_dismissed )
        {
            // 外を押して閉じた: 離したフレームの次から、色見本のクリックで開き直せる
            const platform::input_state& raw = m_root.raw_input();
            const bool releasing = std::ranges::any_of( raw.pointer_events, []( const platform::pointer_event& e ) { return !e.down; } );
            if( !raw.down( platform::mouse_button::left ) && !releasing )
            {
                m_dismissed = false;
            }
        }
        if( is_open() && m_anchor_doc && !m_anchor_doc->alive( m_anchor ) )
        {
            close();   // 色見本が消えた(作り直して追わなかった)
        }
        if( !is_open() )
        {
            m_drag_ended = m_was_dragging;
            m_was_dragging = false;
            return;
        }
        press_areas();
        read_hex();
        read_channels();
        read_names();
        if( m_changed )
        {
            show();
        }
        const bool now = dragging();
        m_drag_ended = m_was_dragging && !now;
        m_was_dragging = now;
        close_on_escape();
    }

    void color_picker::show()
    {
        if( !is_open() )
        {
            return;
        }
        const ui::color hue = to_ui_color( srgb_to_linear( glm::vec4( hsv_to_rgb( glm::vec3( m_hsv.x, 1.0f, 1.0f ) ), 1.0f ) ) );
        if( m_doc.visual( m_plane ).background.fill != hue )
        {
            m_doc.edit_visual( m_plane ).background.fill = hue;
        }
        const auto place = [ & ]( ui::node marker, float left, float top ) {
            const ui::layout_style& now = m_doc.layout( marker );
            if( now.inset.left != left || now.inset.top != top )
            {
                ui::layout_style& l = m_doc.edit_layout( marker );
                l.inset.left = left;
                l.inset.top = top;
            }
        };
        place( m_plane_marker, m_hsv.y * plane_width - marker_size * 0.5f, ( 1.0f - m_hsv.z ) * plane_height - marker_size * 0.5f );
        place( m_hue_marker, m_hsv.x * plane_width - bar_marker_width * 0.5f, -1.0f );
        const ui::color opaque = to_ui_color( glm::vec4( glm::vec3( m_value ), 1.0f ) );
        if( m_options.alpha )
        {
            const ui::linear_gradient fade{ opaque.with_alpha( 0.0f ), opaque, 90.0f };
            if( m_doc.visual( m_alpha_fill ).background.gradient != fade )
            {
                m_doc.edit_visual( m_alpha_fill ).background.gradient = fade;
            }
            place( m_alpha_marker, m_value.a * plane_width - bar_marker_width * 0.5f, -1.0f );
        }
        const ui::color swatch = to_ui_color( m_value );
        if( m_doc.visual( m_swatch ).background.fill != swatch )
        {
            m_doc.edit_visual( m_swatch ).background.fill = swatch;
        }
        if( m_hex && !m_hex->focused() )
        {
            const std::string hex = color_hex( m_value, m_options.alpha );
            if( m_hex->text() != hex )
            {
                m_hex->set_text( hex );
            }
        }
        for( std::size_t i = 0; i < m_channels.size(); ++i )
        {
            if( m_channels[ i ] && !m_channels[ i ]->editing() )
            {
                m_channels[ i ]->set_value( m_value[ static_cast<int>( i ) ] );
            }
        }
    }

    bool color_picker::after_layout()
    {
        if( !is_open() || !m_doc.alive( m_panel ) )
        {
            return false;
        }
        // 色見本を追う(作り直した直後は大きさ 0: 前の四角のまま)
        if( m_anchor_doc && m_anchor_doc->alive( m_anchor ) )
        {
            const ui::rect r = m_anchor_doc->bounds( m_anchor );
            if( r.width() > 0.0f || r.height() > 0.0f )
            {
                m_anchor_rect = r;
            }
        }
        return m_place.place( m_doc, m_layer, m_panel, m_anchor_rect, 2.0f );
    }
}
