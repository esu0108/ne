#include "ui_resize_handles.h"

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        // 引いた量(論理ピクセル)を足す項目
        struct change
        {
            std::string_view property;
            float from = 0.0f;
            float delta = 0.0f;
            bool clamp = true;   // 0 より小さくしない(位置は負でもよい)
        };

        std::vector<change> changes_of( const resize_start& s, glm::vec2 moved )
        {
            std::vector<change> out;
            if( s.edge == resize_edge::move )
            {
                out.push_back( s.inset_right ? change{ "right", s.inset.right, -moved.x, false } : change{ "left", s.inset.left, moved.x, false } );
                out.push_back( s.inset_bottom ? change{ "bottom", s.inset.bottom, -moved.y, false } : change{ "top", s.inset.top, moved.y, false } );
                return out;
            }
            const resize_sides sides = sides_of( s.edge );
            if( s.part != resize_part::size )
            {
                const bool padding = s.part == resize_part::padding;
                const ui::edges& e = padding ? s.padding : s.margin;
                if( sides.left )
                {
                    out.push_back( { padding ? "padding-left" : "margin-left", e.left, -moved.x } );
                }
                if( sides.right )
                {
                    out.push_back( { padding ? "padding-right" : "margin-right", e.right, moved.x } );
                }
                if( sides.top )
                {
                    out.push_back( { padding ? "padding-top" : "margin-top", e.top, -moved.y } );
                }
                if( sides.bottom )
                {
                    out.push_back( { padding ? "padding-bottom" : "margin-bottom", e.bottom, moved.y } );
                }
                return out;
            }
            // 横: 右の辺は幅を足し、左の辺は幅を引いて位置を動かす(基準の側の位置だけ書く)
            if( sides.right || sides.left )
            {
                const float dx = sides.right ? moved.x : -moved.x;
                out.push_back( { "width", s.size.x, dx } );
                if( s.absolute && sides.left && !s.inset_right )
                {
                    out.push_back( { "left", s.inset.left, moved.x, false } );
                }
                if( s.absolute && sides.right && s.inset_right )
                {
                    out.push_back( { "right", s.inset.right, -moved.x, false } );
                }
            }
            if( sides.bottom || sides.top )
            {
                const float dy = sides.bottom ? moved.y : -moved.y;
                out.push_back( { "height", s.size.y, dy } );
                if( s.absolute && sides.top && !s.inset_bottom )
                {
                    out.push_back( { "top", s.inset.top, moved.y, false } );
                }
                if( s.absolute && sides.bottom && s.inset_bottom )
                {
                    out.push_back( { "bottom", s.inset.bottom, -moved.y, false } );
                }
            }
            return out;
        }
    }

    resize_sides sides_of( resize_edge edge ) noexcept
    {
        switch( edge )
        {
        case resize_edge::right: return { .right = true };
        case resize_edge::bottom: return { .bottom = true };
        case resize_edge::corner: return { .right = true, .bottom = true };
        case resize_edge::left: return { .left = true };
        case resize_edge::top: return { .top = true };
        case resize_edge::top_left: return { .left = true, .top = true };
        case resize_edge::top_right: return { .top = true, .right = true };
        case resize_edge::bottom_left: return { .left = true, .bottom = true };
        case resize_edge::move: break;
        }
        return {};
    }

    std::optional<resize_edge> ui_resize_handles::hit( const ui::rect& frame, glm::vec2 point, float grip, bool absolute ) noexcept
    {
        const bool near_right = std::abs( point.x - frame.max.x ) <= grip;
        const bool near_bottom = std::abs( point.y - frame.max.y ) <= grip;
        const bool near_left = absolute && std::abs( point.x - frame.min.x ) <= grip;
        const bool near_top = absolute && std::abs( point.y - frame.min.y ) <= grip;
        const bool along_x = point.x >= frame.min.x - grip && point.x <= frame.max.x + grip;
        const bool along_y = point.y >= frame.min.y - grip && point.y <= frame.max.y + grip;
        if( near_right && near_bottom )
        {
            return resize_edge::corner;
        }
        if( near_left && near_top )
        {
            return resize_edge::top_left;
        }
        if( near_right && near_top )
        {
            return resize_edge::top_right;
        }
        if( near_left && near_bottom )
        {
            return resize_edge::bottom_left;
        }
        if( near_right && along_y )
        {
            return resize_edge::right;
        }
        if( near_bottom && along_x )
        {
            return resize_edge::bottom;
        }
        if( near_left && along_y )
        {
            return resize_edge::left;
        }
        if( near_top && along_x )
        {
            return resize_edge::top;
        }
        if( absolute && point.x > frame.min.x && point.x < frame.max.x && point.y > frame.min.y && point.y < frame.max.y )
        {
            return resize_edge::move;
        }
        return std::nullopt;
    }

    platform::cursor_shape ui_resize_handles::cursor( resize_edge edge ) noexcept
    {
        switch( edge )
        {
        case resize_edge::right:
        case resize_edge::left: return platform::cursor_shape::resize_horizontal;
        case resize_edge::bottom:
        case resize_edge::top: return platform::cursor_shape::resize_vertical;
        case resize_edge::top_right:
        case resize_edge::bottom_left: return platform::cursor_shape::resize_antidiagonal;
        case resize_edge::move: return platform::cursor_shape::move;
        case resize_edge::corner:
        case resize_edge::top_left: break;
        }
        return platform::cursor_shape::resize_diagonal;
    }

    std::vector<std::string_view> ui_resize_handles::properties( const resize_start& start )
    {
        std::vector<std::string_view> out;
        for( const change& c : changes_of( start, glm::vec2( 0.0f ) ) )
        {
            out.push_back( c.property );
        }
        return out;
    }

    std::vector<resize_value> ui_resize_handles::values( const resize_start& start, glm::vec2 pointer, bool snap )
    {
        std::vector<resize_value> out;
        const glm::vec2 moved = ( pointer - start.pointer ) / std::max( start.pixels_per_unit, 1e-6f );
        for( const change& c : changes_of( start, moved ) )
        {
            float v = c.from + c.delta;
            v = ( snap ? std::round( v / snap_step ) * snap_step : std::round( v ) ) + 0.0f;   // -0 を 0 に
            out.push_back( { c.property, c.clamp ? std::max( v, 0.0f ) : v } );
        }
        return out;
    }
}
