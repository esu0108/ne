// インスペクタの色のフィールドとスライダー(inspector_fields.h の field_editors::color・hdr_color・range)

#include "inspector_field_parts.h"

#include "ne/scene/component_registry.h"

#include "color_picker.h"
#include "panel_helpers.h"
#include "shared_style_sheet.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <utility>

namespace ne::editor::field_detail
{
    namespace
    {
        using reflect::kind;
        using reflect::type_info;

        // 色のフィールドとスライダーの見た目(ウィジェットの共通の見た目 field_editor_sheet() に重ねる)
        constexpr std::string_view value_style = R"nss(
.insp-color { height: 22px; border-radius: 4px; border: 1px $border; cursor: pointer; overflow: hidden; justify-content: center; }
.insp-color:hover { border-color: #3a404c; }
.insp-color.insp-open { border-color: $accent; }
.insp-color-text { font-size: 11px; white-space: nowrap; color: #ffffffdd; }
.insp-color.insp-light .insp-color-text { color: #000000cc; }
.insp-color-alpha { background: #000000; }
.insp-color-alpha-fill { background: #ffffff; }
.insp-intensity { width: 96px; flex-shrink: 0; }
.insp-slider { height: 22px; border-radius: 4px; background: $field; border: 1px $border; cursor: pointer; overflow: hidden; }
.insp-slider:hover { border-color: #3a404c; }
.insp-slider-fill { background: $accent-33; }
.insp-slider-number { width: 64px; flex-shrink: 0; }
)nss";



        // 色のフィールド(vec3・vec4。hdr なら vec3 を色と強さに分ける)
        class color_editor final : public field_editor
        {
        public:
            color_editor( const field_services& s, ui::node parent, const type_info& type, bool hdr )
                : field_editor( s.doc ), m_s( s ), m_sheet( s.doc, "editor_inspector_value_fields.nss", value_style ), m_alpha( !hdr && type.components == 4 ), m_hdr( hdr )
            {
                NE_ASSERT( type.kind == kind::vector && ( type.components == 3 || type.components == 4 ) );
                ui::layout_style swatch = grow_layout();
                swatch.position = ui::position::relative;
                swatch.direction = ui::flex_direction::row;
                swatch.align_items = ui::align::center;
                m_swatch = s.doc.create( parent, "insp-color", swatch );
                m_text = s.doc.create_text( m_swatch, "" );
                s.doc.set_classes( m_text, "insp-color-text" );
                if( m_alpha )
                {
                    // 下の細い帯: 不透明度
                    ui::layout_style strip;
                    strip.position = ui::position::absolute;
                    strip.inset_specified = { .left = true, .right = true, .bottom = true };   // 下の辺に、左右いっぱい
                    strip.height = ui::length::px( 3.0f );
                    ui::visual_style none;
                    none.hit_testable = false;
                    const ui::node back = s.doc.create( m_swatch, "insp-color-alpha", strip, none );
                    ui::layout_style fill;
                    fill.height = ui::length::percent( 100.0f );
                    m_alpha_fill = s.doc.create( back, "insp-color-alpha-fill", fill, none );
                }
                if( m_hdr )
                {
                    // 幅と縮まないことはクラス(insp-intensity)で決める(C++ で flex を書くとクラスに勝つ)
                    m_intensity = std::make_unique<ui::number_field>(
                        s.doc, s.input, parent,
                        ui::number_field_options{ .min = 0.0, .step = 0.01, .label = std::string( s.texts( "field.intensity" ) ), .board = s.clipboard } );
                    s.doc.add_class( m_intensity->box(), "insp-intensity" );
                }
            }

            void show( const void* value ) override
            {
                const float* values = static_cast<const float*>( value );
                const glm::vec4 v( values[ 0 ], values[ 1 ], values[ 2 ], m_alpha ? values[ 3 ] : 1.0f );
                if( m_hdr )
                {
                    const float strength = std::max( { v.r, v.g, v.b } );
                    if( strength > 0.0f )
                    {
                        m_color = glm::vec4( glm::vec3( v ) / strength, 1.0f );   // 黒なら前の色を残す
                    }
                    m_strength = strength;
                    if( !m_intensity->editing() )
                    {
                        m_intensity->set_value( strength );
                    }
                }
                else
                {
                    m_color = v;
                }
                show_swatch();
                if( m_picker && m_picker->is_open() )
                {
                    m_picker->set_value( m_color );
                }
            }

            bool apply( void* value, field_frame& ) override
            {
                float* values = static_cast<float*>( value );
                bool changed = false;
                if( m_s.input.clicked( m_swatch ) )
                {
                    if( !m_picker )
                    {
                        m_picker = std::make_unique<color_picker>( m_s.root, m_s.texts, m_s.clipboard );
                    }
                    m_picker->toggle( m_color, { .alpha = m_alpha }, m_s.doc, m_swatch );
                }
                if( m_picker )
                {
                    m_picker->process();
                    if( const std::optional<glm::vec4> next = m_picker->changed() )
                    {
                        m_color = *next;
                        if( m_hdr && m_strength <= 0.0f )
                        {
                            m_strength = 1.0f;   // 黒から色を選んだ: 見えるように
                        }
                        changed = true;
                    }
                    m_s.doc.toggle_class( m_swatch, "insp-open", m_picker->is_open() );
                }
                if( m_intensity )
                {
                    m_intensity->process();
                    if( m_intensity->changed() )
                    {
                        m_strength = static_cast<float>( m_intensity->value() );
                        changed = true;
                    }
                }
                if( !changed )
                {
                    return false;
                }
                const glm::vec3 rgb = m_hdr ? glm::vec3( m_color ) * m_strength : glm::vec3( m_color );
                values[ 0 ] = rgb.r;
                values[ 1 ] = rgb.g;
                values[ 2 ] = rgb.b;
                if( m_alpha )
                {
                    values[ 3 ] = m_color.a;
                }
                show_swatch();
                return true;
            }

            bool typing() const noexcept override { return ( m_picker && m_picker->typing() ) || ( m_intensity && m_intensity->editing() ); }
            bool interacting() const noexcept override
            {
                return typing() || ( m_picker && m_picker->dragging() ) || ( m_intensity && m_intensity->dragging() );
            }
            ui::node box() const noexcept override { return m_swatch; }
            color_picker* picker() noexcept override { return m_picker.get(); }
            ui::number_field* number() noexcept override { return m_intensity.get(); }

        private:
            // 見本: 色(HDR は強さを掛けない色)と 16 進。字は明るさで白か黒
            void show_swatch()
            {
                const glm::vec4 shown = m_hdr && m_strength <= 0.0f ? glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f ) : m_color;
                if( m_swatch_shown == shown )
                {
                    return;   // 変わったときだけ書き直す(毎フレーム呼ばれる)
                }
                m_swatch_shown = shown;
                const ui::color fill = to_ui_color( glm::vec4( glm::vec3( shown ), 1.0f ) );
                if( m_s.doc.visual( m_swatch ).background.fill != fill )
                {
                    m_s.doc.edit_visual( m_swatch ).background.fill = fill;
                    const float luma = 0.2126f * fill.r + 0.7152f * fill.g + 0.0722f * fill.b;
                    m_s.doc.toggle_class( m_swatch, "insp-light", luma > 140.0f );
                }
                set_text_if_changed( m_s.doc, m_text, color_hex( shown, m_alpha ) );
                if( m_alpha_fill.valid() )
                {
                    const ui::length width = ui::length::percent( std::clamp( m_color.a, 0.0f, 1.0f ) * 100.0f );
                    if( m_s.doc.layout( m_alpha_fill ).width != width )
                    {
                        m_s.doc.edit_layout( m_alpha_fill ).width = width;
                    }
                }
            }

            field_services m_s;
            shared_style_sheet m_sheet;
            bool m_alpha;
            bool m_hdr;
            ui::node m_swatch;
            ui::node m_text;
            ui::node m_alpha_fill;
            std::unique_ptr<ui::number_field> m_intensity;
            std::unique_ptr<color_picker> m_picker;   // 初めて押したときに作る
            glm::vec4 m_color = glm::vec4( 1.0f );    // 線形(HDR は一番明るい成分が 1)
            float m_strength = 1.0f;                  // HDR の強さ
            std::optional<glm::vec4> m_swatch_shown;  // 見本に出している色
        };

        // スライダー(float。押した所の値、押したままドラッグで続けて)と数のフィールド
        class range_editor final : public field_editor
        {
        public:
            range_editor( const field_services& s, ui::node parent, const type_info& type, float low, float high )
                : field_editor( s.doc ), m_s( s ), m_sheet( s.doc, "editor_inspector_value_fields.nss", value_style ), m_type( type ), m_low( low ), m_high( high )
            {
                ui::layout_style track = grow_layout();
                track.position = ui::position::relative;
                m_track = s.doc.create( parent, "insp-slider", track );
                ui::layout_style fill;
                fill.position = ui::position::absolute;
                fill.height = ui::length::percent( 100.0f );
                ui::visual_style none;
                none.hit_testable = false;
                m_fill = s.doc.create( m_track, "insp-slider-fill", fill, none );
                // 幅と縮まないことはクラス(insp-slider-number)で決める(C++ で flex を書くとクラスに勝つ)
                m_number = std::make_unique<ui::number_field>(
                    s.doc, s.input, parent,
                    ui::number_field_options{ .min = low, .max = high, .step = ( high - low ) / 200.0, .board = s.clipboard } );
                s.doc.add_class( m_number->box(), "insp-slider-number" );
            }

            void show( const void* value ) override
            {
                const float v = static_cast<float>( read_number( m_type, value ) );
                if( !m_number->editing() )
                {
                    m_number->set_value( v );
                }
                show_fill( v );
            }

            bool apply( void* value, field_frame& ) override
            {
                bool pressed_now = false;
                glm::vec2 at( 0.0f );
                for( const ui::event& e : m_s.input.events() )
                {
                    if( e.type == ui::event_type::press && e.button == platform::mouse_button::left && m_s.doc.within( e.target, m_track ) )
                    {
                        pressed_now = true;
                        at = e.position;
                    }
                }
                m_held = pressed_now || ( m_held && m_s.input.pressed( m_track ) );
                std::optional<float> next;
                if( m_held )
                {
                    const ui::rect area = m_s.doc.bounds( m_track );
                    const float x = pressed_now ? at.x : m_s.input.frame_input().cursor.x;
                    if( area.width() > 0.0f )
                    {
                        next = m_low + ( m_high - m_low ) * std::clamp( ( x - area.min.x ) / area.width(), 0.0f, 1.0f );
                    }
                }
                m_number->process();
                if( m_number->changed() )
                {
                    next = static_cast<float>( m_number->value() );
                }
                if( !next || static_cast<float>( read_number( m_type, value ) ) == *next )
                {
                    return false;
                }
                write_number( m_type, value, *next );
                if( !m_number->editing() )
                {
                    m_number->set_value( *next );
                }
                show_fill( *next );
                return true;
            }

            bool typing() const noexcept override { return m_number->editing(); }
            bool interacting() const noexcept override { return m_held || m_number->editing() || m_number->dragging(); }
            ui::node box() const noexcept override { return m_track; }
            ui::number_field* number() noexcept override { return m_number.get(); }

        private:
            void show_fill( float v )
            {
                const float t = m_high > m_low ? std::clamp( ( v - m_low ) / ( m_high - m_low ), 0.0f, 1.0f ) : 0.0f;
                const ui::length width = ui::length::percent( t * 100.0f );
                if( m_s.doc.layout( m_fill ).width != width )
                {
                    m_s.doc.edit_layout( m_fill ).width = width;
                }
            }

            field_services m_s;
            shared_style_sheet m_sheet;
            const type_info& m_type;
            float m_low;
            float m_high;
            ui::node m_track;
            ui::node m_fill;
            std::unique_ptr<ui::number_field> m_number;
            bool m_held = false;
        };

        // "range:<最小>:<最大>" を読む
        std::optional<std::pair<float, float>> parse_range( std::string_view name )
        {
            name.remove_prefix( scene::field_editors::range_prefix.size() );
            const std::size_t colon = name.find( ':' );
            if( colon == std::string_view::npos )
            {
                return std::nullopt;
            }
            float low = 0.0f;
            float high = 0.0f;
            const std::string_view first = name.substr( 0, colon );
            const std::string_view second = name.substr( colon + 1 );
            if( std::from_chars( first.data(), first.data() + first.size(), low ).ec != std::errc() ||
                std::from_chars( second.data(), second.data() + second.size(), high ).ec != std::errc() || !( low < high ) )
            {
                return std::nullopt;
            }
            return std::pair( low, high );
        }
    }

    std::unique_ptr<field_editor> make_color_editor( const field_services& services, ui::node parent, const reflect::type_info& type, bool hdr )
    {
        return std::make_unique<color_editor>( services, parent, type, hdr );
    }

    std::unique_ptr<field_editor> make_range_editor( const field_services& services, ui::node parent, const reflect::type_info& type,
                                                     std::string_view editor_name )
    {
        const std::optional<std::pair<float, float>> range = parse_range( editor_name );
        NE_ASSERT( range );
        return range ? std::make_unique<range_editor>( services, parent, type, range->first, range->second ) : nullptr;
    }
}
