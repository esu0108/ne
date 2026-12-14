#include "sound_waveform.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.snd-wave { draggable: true; background: $field; border-radius: 4px; cursor: pointer; }
)nss";

        constexpr float handle_reach = 6.0f;   // 論理ピクセル
        // 色はエディタのテーマ($text-muted・$accent-33・$accent・$text・$border)
        constexpr ui::color wave_color = theme::text_muted;
        constexpr ui::color loop_color = theme::accent_33;
        constexpr ui::color handle_color = theme::accent;
        constexpr ui::color playhead_color = theme::text;
        constexpr ui::color center_color = theme::border;
    }

    sound_waveform::sound_waveform( ui::document& doc, ui::interaction& input, ui::node parent ) : m_doc( doc ), m_input( input )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_sound_waveform.nss", style );
        m_canvas = m_doc.create_canvas( parent, [ this ]( ui::draw_list& list, const ui::canvas_context& context ) { paint( list, context ); },
                                        grow_layout() );
        m_doc.add_class( m_canvas, "snd-wave" );
    }

    sound_waveform::~sound_waveform() = default;

    void sound_waveform::set_samples( u32 channels, std::span<const i16> samples )
    {
        m_channels.clear();
        const u32 count = std::max( channels, 1u );
        m_frames = samples.size() / count;
        std::vector<float> channel( m_frames );
        for( u32 c = 0; c < count; ++c )
        {
            for( u64 f = 0; f < m_frames; ++f )
            {
                channel[ f ] = static_cast<float>( samples[ f * count + c ] ) / 32768.0f;
            }
            m_channels.emplace_back( channel );
        }
        m_view.set_content_end( static_cast<float>( std::max<u64>( m_frames, 1 ) ) );
        m_view.fit( false );
    }

    void sound_waveform::set_loop( u64 start, u64 end ) noexcept
    {
        m_loop_start = start;
        m_loop_end = end;
    }

    double sound_waveform::frame_at( float x ) const noexcept
    {
        const ui::rect area = m_doc.content_bounds( m_canvas );
        const float width = std::max( area.width(), 1.0f );
        return static_cast<double>( m_view.start() ) + static_cast<double>( ( x - area.min.x ) / width ) * m_view.span();
    }

    float sound_waveform::x_of( double frame ) const noexcept
    {
        const ui::rect area = m_doc.content_bounds( m_canvas );
        return area.min.x + static_cast<float>( ( frame - m_view.start() ) / m_view.span() ) * area.width();
    }

    u64 sound_waveform::clamp_frame( double frame ) const noexcept
    {
        return static_cast<u64>( std::clamp( std::round( frame ), 0.0, static_cast<double>( m_frames ) ) );
    }

    void sound_waveform::process( const platform::input_state& raw, float delta_time )
    {
        m_seek.reset();
        m_loop_edit.reset();
        const float reach = handle_reach * m_doc.scale();
        for( const ui::event& e : m_input.events() )
        {
            if( e.target != m_canvas )
            {
                continue;
            }
            switch( e.type )
            {
            case ui::event_type::press:
                m_press = e.position;
                break;
            case ui::event_type::click:
                if( e.button == platform::mouse_button::left )
                {
                    m_seek = clamp_frame( frame_at( e.position.x ) );
                }
                break;
            case ui::event_type::double_click:
                m_view.fit( true );
                break;
            case ui::event_type::drag_start:
                if( std::abs( m_press.x - x_of( static_cast<double>( m_loop_start ) ) ) <= reach )
                {
                    m_drag = drag_kind::loop_start;
                }
                else if( std::abs( m_press.x - x_of( static_cast<double>( m_loop_end ) ) ) <= reach )
                {
                    m_drag = drag_kind::loop_end;
                }
                else
                {
                    m_drag = drag_kind::pan;
                }
                break;
            case ui::event_type::drag:
                if( m_drag == drag_kind::pan )
                {
                    const float width = std::max( m_doc.content_bounds( m_canvas ).width(), 1.0f );
                    m_view.pan( -e.delta.x / width * m_view.span() );
                }
                break;
            case ui::event_type::drag_end:
                if( m_drag == drag_kind::loop_start || m_drag == drag_kind::loop_end )
                {
                    m_loop_edit = loop_edit{ .start = m_loop_start, .end = m_loop_end, .finished = true };
                }
                m_drag = drag_kind::none;
                break;
            default:
                break;
            }
        }
        if( m_drag == drag_kind::loop_start || m_drag == drag_kind::loop_end )
        {
            const u64 frame = clamp_frame( frame_at( raw.cursor.x ) );
            if( m_drag == drag_kind::loop_start )
            {
                m_loop_start = std::min( frame, m_loop_end > 0 ? m_loop_end - 1 : 0 );
            }
            else
            {
                m_loop_end = std::max( frame, m_loop_start + 1 );
            }
            if( !m_loop_edit )
            {
                m_loop_edit = loop_edit{ .start = m_loop_start, .end = m_loop_end, .finished = false };
            }
        }
        const ui::rect area = m_doc.bounds( m_canvas );
        if( raw.wheel != 0.0f && area.contains( raw.cursor ) )
        {
            m_view.zoom( ( raw.cursor.x - area.min.x ) / std::max( area.width(), 1.0f ), raw.wheel );
        }
        (void)m_view.advance( delta_time );
    }

    void sound_waveform::paint( ui::draw_list& list, const ui::canvas_context& context ) const
    {
        const ui::rect& area = context.content;
        if( m_frames == 0 || area.empty() )
        {
            return;
        }
        const auto x_at = [ & ]( double frame ) { return area.min.x + static_cast<float>( ( frame - m_view.start() ) / m_view.span() ) * area.width(); };
        const float loop_left = std::max( x_at( static_cast<double>( m_loop_start ) ), area.min.x );
        const float loop_right = std::min( x_at( static_cast<double>( m_loop_end ) ), area.max.x );
        if( loop_right > loop_left )
        {
            list.add_box( { { loop_left, area.min.y }, { loop_right, area.max.y } }, { .fill = loop_color.with_alpha( context.opacity ) } );
        }
        const float lane = area.height() / static_cast<float>( m_channels.size() );
        for( std::size_t c = 0; c < m_channels.size(); ++c )
        {
            const ui::rect bounds{ { area.min.x, area.min.y + lane * static_cast<float>( c ) }, { area.max.x, area.min.y + lane * static_cast<float>( c + 1 ) } };
            const float middle = ( bounds.min.y + bounds.max.y ) * 0.5f;
            list.add_line( { bounds.min.x, middle }, { bounds.max.x, middle }, { .stroke = center_color.with_alpha( context.opacity ) } );
            list.add_plot( bounds, m_channels[ c ],
                           { .line = wave_color.with_alpha( context.opacity ), .line_width = context.scale, .first = m_view.start(), .count = m_view.span() } );
        }
        const auto vertical = [ & ]( double frame, ui::color c, float width ) {
            const float x = x_at( frame );
            if( x >= area.min.x - width && x <= area.max.x + width )
            {
                list.add_line( { x, area.min.y }, { x, area.max.y }, { .stroke = c.with_alpha( context.opacity ), .width = width } );
            }
        };
        vertical( static_cast<double>( m_loop_start ), handle_color, 2.0f * context.scale );
        vertical( static_cast<double>( m_loop_end ), handle_color, 2.0f * context.scale );
        if( m_playhead )
        {
            vertical( static_cast<double>( *m_playhead ), playhead_color, 1.5f * context.scale );
        }
    }
}
