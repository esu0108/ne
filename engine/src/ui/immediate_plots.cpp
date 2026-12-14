// ui::immediate のグラフ(折れ線・柱)と進み具合

#include "ui/immediate_parts.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace ne::ui
{
    // --- グラフ・進み具合 ---

    namespace
    {
        // 縦の範囲。options.min == max なら値から決める(少し余白を空ける。柱は 0 を含める)。値が無ければ nullopt
        std::optional<value_range> plot_range( std::span<const float> values, const waveform_summary* summary, const plot_options& o, bool histogram )
        {
            if( o.min != o.max )
            {
                return value_range{ o.min, o.max };
            }
            float lo = std::numeric_limits<float>::max();
            float hi = std::numeric_limits<float>::lowest();
            if( summary && !summary->empty() )
            {
                const value_range r = summary->range( 0, summary->size() );
                lo = r.min;
                hi = r.max;
            }
            for( const float v : values )
            {
                lo = std::min( lo, v );
                hi = std::max( hi, v );
            }
            if( lo > hi )
            {
                return std::nullopt;
            }
            if( histogram )
            {
                lo = std::min( lo, 0.0f );
            }
            const float margin = std::max( ( hi - lo ) * 0.05f, 1e-6f );
            return value_range{ histogram ? lo : lo - margin, hi + margin };
        }

        // 目盛り(点線)
        void paint_guides( draw_list& list, const canvas_context& c, const rect& area, std::span<const float> guides, value_range range )
        {
            for( const float g : guides )
            {
                if( g < range.min || g > range.max )
                {
                    continue;
                }
                const float y = std::round( area.max.y - ( g - range.min ) / ( range.max - range.min ) * area.height() ) + 0.5f;
                list.add_line( glm::vec2( area.min.x, y ), glm::vec2( area.max.x, y ),
                               { .stroke = color::rgba( 0xFFFFFF33 ).with_alpha( c.opacity * 0.2f ), .width = 1.0f, .dash = 4.0f * c.scale, .gap = 3.0f * c.scale } );
            }
        }

        // 柱(0 から値まで)
        void paint_columns( draw_list& list, const canvas_context& c, const rect& area, std::span<const float> values, value_range range, color fill )
        {
            const auto y_of = [ & ]( float v ) { return area.max.y - ( std::clamp( v, range.min, range.max ) - range.min ) / ( range.max - range.min ) * area.height(); };
            const float width = area.width() / static_cast<float>( std::max<std::size_t>( values.size(), 1 ) );
            const float gap = width >= 4.0f ? std::round( c.scale ) : 0.0f;
            const float zero = y_of( 0.0f );
            for( std::size_t i = 0; i < values.size(); ++i )
            {
                const float y = y_of( values[ i ] );
                const float x = area.min.x + width * static_cast<float>( i );
                list.add_box( rect{ glm::vec2( x, std::min( y, zero ) ), glm::vec2( x + width - gap, std::max( y, zero ) ) }, { .fill = fill } );
            }
        }

        void paint_plot( draw_list& list, const canvas_context& c, const detail::plot_data& p )
        {
            const rect area = c.content.expanded( -2.0f * c.scale );
            const std::optional<value_range> range = area.empty() ? std::nullopt : plot_range( p.values, p.summary, p.options, p.histogram );
            if( !range )
            {
                return;
            }
            paint_guides( list, c, area, p.guides, *range );
            if( p.histogram )
            {
                paint_columns( list, c, area, p.values, *range, p.options.line.with_alpha( c.opacity ) );
                return;
            }
            const plot_style style{ .line = p.options.line.with_alpha( c.opacity ),
                                    .line_width = 1.5f * c.scale,
                                    .fill = p.options.fill.with_alpha( c.opacity ),
                                    .baseline = range->min,
                                    .min_value = range->min,
                                    .max_value = range->max,
                                    .first = p.first,
                                    .count = p.count };
            if( p.summary )
            {
                list.add_plot( area, *p.summary, style );
            }
            else
            {
                list.add_plot( area, p.values, style );
            }
        }
    }

    void immediate::plot_lines( std::string_view label, std::span<const float> values, const plot_options& options )
    {
        if( !can_place() )
        {
            return;
        }
        const widget_id id = make_id( label );
        widget* w = use( id, kind::plot, [ & ]( widget& item, node parent ) {
            layout_style l;
            l.direction = flex_direction::column;
            l.align_self = align::stretch;
            l.gap = glm::vec2( 3.0f );
            item.root = m_doc.create( parent, "plot", l );
            item.parts[ 0 ] = create_text( item.root, display_label( label ), "t muted" );
            layout_style frame;
            frame.height = length::px( options.height );
            frame.flex_shrink = 0.0f;
            item.parts[ 1 ] = m_doc.create_canvas(
                item.root,
                [ this, id ]( draw_list& list, const canvas_context& c ) {
                    const auto it = m_widgets.find( id );
                    if( it != m_widgets.end() )
                    {
                        paint_plot( list, c, it->second.plot );
                    }
                },
                frame );
            m_doc.add_class( item.parts[ 1 ], "plot-frame" );
        } );
        if( !w )
        {
            return;
        }
        detail::plot_data& plot = w->plot;
        plot.values.assign( values.begin(), values.end() );
        plot.guides.assign( options.guides.begin(), options.guides.end() );
        plot.summary = nullptr;
        plot.first = 0.0;
        plot.count = 0.0;
        plot.options = options;
        plot.options.guides = {};   // コピーしたものを使う
        plot.histogram = false;
        m_doc.set_text( w->parts[ 0 ], display_label( label ) );
    }

    void immediate::plot_lines( std::string_view label, const waveform_summary& samples, double first, double count, const plot_options& options )
    {
        plot_lines( label, std::span<const float>(), options );
        if( m_last.valid() )
        {
            if( const auto it = m_widgets.find( make_id( label ) ); it != m_widgets.end() && it->second.type == kind::plot )
            {
                it->second.plot.summary = &samples;
                it->second.plot.first = first;
                it->second.plot.count = count;
            }
        }
    }

    void immediate::plot_histogram( std::string_view label, std::span<const float> values, const plot_options& options )
    {
        plot_lines( label, values, options );
        if( const auto it = m_widgets.find( make_id( label ) ); it != m_widgets.end() && it->second.type == kind::plot && it->second.frame == m_frame )
        {
            it->second.plot.histogram = true;
        }
    }

    void immediate::progress_bar( float fraction, std::string_view overlay )
    {
        if( !can_place() )
        {
            return;
        }
        widget* w = use( auto_id( kind::progress ), kind::progress, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout();
            l.justify_content = justify::center;
            l.align_self = align::stretch;
            l.height = length::px( 18.0f );
            l.flex_shrink = 0.0f;
            l.overflow = overflow::hidden;
            item.root = m_doc.create( parent, "progress", l );
            layout_style fill;
            fill.position = position::absolute;
            fill.width = length::percent( 0.0f );
            fill.height = length::percent( 100.0f );
            item.parts[ 0 ] = m_doc.create( item.root, "progress-fill", fill );
            item.parts[ 1 ] = create_text( item.root, "", "t" );
        } );
        if( !w )
        {
            return;
        }
        const float t = std::isfinite( fraction ) ? std::clamp( fraction, 0.0f, 1.0f ) : 0.0f;
        if( std::abs( t - w->shown ) > 1e-5f )
        {
            m_doc.edit_layout( w->parts[ 0 ] ).width = length::percent( t * 100.0f );
            w->shown = t;
        }
        m_doc.set_text( w->parts[ 1 ], overlay.empty() ? std::string_view( std::format( "{:.0f}%", t * 100.0f ) ) : overlay );
    }
}
