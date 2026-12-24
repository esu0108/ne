#include "ne/ui/icons.h"

#include "ne/core/log.h"

#include <algorithm>
#include <charconv>
#include <deque>
#include <string>
#include <utility>

namespace ne::ui
{
    namespace
    {
        // 名前と形(24×24 の格子。自前で描いた形)
        constexpr std::pair<std::string_view, std::string_view> icon_table[] = {
            { "play", "M7 5 L18 12 L7 19 Z" },
            { "pencil", "M4 20 L8.5 19 L19 8.5 L15.5 5 L5 15.5 Z M13.5 7 L17 10.5" },
            { "hammer", "M13 4.5 L19.5 11 L16.5 14 L10 7.5 Z M12.5 10.5 L4.5 18.5 L5.5 19.5 L13.5 11.5" },
            { "x", "M6 6 L18 18 M18 6 L6 18" },
            { "plus", "M12 5 L12 19 M5 12 L19 12" },
            { "folder", "M3 6 L9 6 L11 8.5 L21 8.5 L21 19 L3 19 Z" },
            { "folder-open", "M3 19 L3 6 L9 6 L11 8.5 L19 8.5 L19 11 M3 19 L6 11 L22 11 L19 19 Z" },
            { "list", "M9 6 L20 6 M9 12 L20 12 M9 18 L20 18 M4.5 6 L4.51 6 M4.5 12 L4.51 12 M4.5 18 L4.51 18" },
            { "settings", "O 12 12 3 O 12 12 7 M19 12 L21.5 12 M16.95 16.95 L18.72 18.72 M12 19 L12 21.5 M7.05 16.95 L5.28 18.72 "
                          "M5 12 L2.5 12 M7.05 7.05 L5.28 5.28 M12 5 L12 2.5 M16.95 7.05 L18.72 5.28" },
            { "stop", "M7 7 L17 7 L17 17 L7 17 Z" },
            { "trash", "M4 7 L20 7 M9 7 L9 4 L15 4 L15 7 M6 7 L7 20 L17 20 L18 7 M10 11 L10 16 M14 11 L14 16" },
            { "check", "M5 12.5 L10 17.5 L19 7" },
            { "chevron-down", "M6 9 L12 15 L18 9" },
            { "chevron-right", "M9 6 L15 12 L9 18" },
            { "sun", "O 12 12 4 M12 2.5 L12 4.5 M12 19.5 L12 21.5 M2.5 12 L4.5 12 M19.5 12 L21.5 12 M5.3 5.3 L6.7 6.7 M17.3 17.3 L18.7 18.7 "
                     "M5.3 18.7 L6.7 17.3 M17.3 6.7 L18.7 5.3" },
            { "bulb", "M9.5 15.5 Q6 13 6 9.5 Q6 3.5 12 3.5 Q18 3.5 18 9.5 Q18 13 14.5 15.5 Z M9.5 18.5 L14.5 18.5 M10.5 21 L13.5 21" },
            { "spot", "M9 3.5 L15 3.5 L15 8 L9 8 Z M9 8 L4.5 19 M15 8 L19.5 19 M4.5 19 Q12 21.5 19.5 19" },
            { "camera", "M3 7.5 L15 7.5 L15 17.5 L3 17.5 Z M15 11 L21 8 L21 17 L15 14" },
            { "pause", "M8.5 6 L8.5 18 M15.5 6 L15.5 18" },
            { "move", "M12 3 L12 21 M3 12 L21 12 M9.5 5.5 L12 3 L14.5 5.5 M9.5 18.5 L12 21 L14.5 18.5 M5.5 9.5 L3 12 L5.5 14.5 M18.5 9.5 L21 12 L18.5 14.5" },
            { "rotate", "M19 12 Q19 19 12 19 Q5 19 5 12 Q5 5 12 5 L16 5 M13 2 L16 5 L13 8" },
            { "scale", "M4 11 L13 11 L13 20 L4 20 Z M12 4 L20 4 L20 12 M20 4 L13 11" },
            { "copy", "M9 9 L20 9 L20 20 L9 20 Z M15 9 L15 4 L4 4 L4 15 L9 15" },
            { "info", "O 12 12 9 M12 11 L12 16.5 M12 7.5 L12.01 7.5" },
            { "warning", "M12 3.5 L21.5 20 L2.5 20 Z M12 9.5 L12 14 M12 17 L12.01 17" },
            { "error", "O 12 12 9 M9 9 L15 15 M15 9 L9 15" },
            { "cube", "M12 3 L20 7.5 L20 16.5 L12 21 L4 16.5 L4 7.5 Z M4 7.5 L12 12 L20 7.5 M12 12 L12 21" },
            { "mesh", "M4 19 L12 4 L20 19 Z M8 11.5 L16 11.5 L12 19 Z" },
            { "material", "O 12 12 8.5 M3.8 13.5 Q12 18 20.2 13.5 O 9 8.5 1.5" },
            { "gamepad", "M7 8 L17 8 Q21 8 21.5 13 L22 17 Q22 19 20 18.5 L16.5 15 L7.5 15 L4 18.5 Q2 19 2 17 L2.5 13 Q3 8 7 8 Z M6 11.5 L10 11.5 M8 9.5 L8 13.5 O 15.5 10.5 0.6 O 17.5 12.5 0.6" },
            { "image", "M4 5 L20 5 L20 19 L4 19 Z M4 16 L9 11 L13 15 L16 12 L20 16 O 15.5 8.5 1.5" },
            { "bone", "M8.5 15.5 L15.5 8.5 O 7 17 2.2 O 17 7 2.2" },
            { "film", "M4 5 L20 5 L20 19 L4 19 Z M8 5 L8 19 M16 5 L16 19 M4 9.5 L8 9.5 M4 14.5 L8 14.5 M16 9.5 L20 9.5 M16 14.5 L20 14.5" },
            { "font", "M5 19 L12 5 L19 19 M8 14 L16 14" },
            { "volume", "M4 9.5 L8 9.5 L13 5 L13 19 L8 14.5 L4 14.5 Z M16.5 9 Q18.5 12 16.5 15 M19 6.5 Q23 12 19 17.5" },
            { "volume-off", "M4 9.5 L8 9.5 L13 5 L13 19 L8 14.5 L4 14.5 Z M16 9.5 L21 14.5 M21 9.5 L16 14.5" },
            { "globe", "O 12 12 9 M3 12 L21 12 M4.5 7.5 L19.5 7.5 M4.5 16.5 L19.5 16.5 M12 3 L9.3 7.5 L8.5 12 L9.3 16.5 L12 21 L14.7 16.5 L15.5 12 L14.7 7.5 Z" },
            { "file", "M6 3 L14 3 L19 8 L19 21 L6 21 Z M14 3 L14 8 L19 8" },
            { "grid", "M4 4 L10 4 L10 10 L4 10 Z M14 4 L20 4 L20 10 L14 10 Z M4 14 L10 14 L10 20 L4 20 Z M14 14 L20 14 L20 20 L14 20 Z" },
            { "layers", "M12 4 L21 8.5 L12 13 L3 8.5 Z M3 12.5 L12 17 L21 12.5 M3 16.5 L12 21 L21 16.5" },
            { "upload", "M12 16 L12 4 M7 9 L12 4 L17 9 M4 15 L4 20 L20 20 L20 15" },
            { "ray", "M3 20 L10 8 L14 14 L20 4 M16.5 4 L20 4 L20 7.5" },
            { "shadow", "O 9 9 5 M8 19.5 L21 19.5 M12 15.5 L21 15.5 M15 11.5 L21 11.5" },
            { "aperture", "O 12 12 9 M8.5 4 L13.5 8.6 M19.5 8 L15.4 13.4 M16 19.5 L10.5 15.4 M4.5 16 L8.6 10.5" },
            { "sparkles", "M11 3 Q11 11 19 12 Q11 13 11 21 Q11 13 3 12 Q11 11 11 3 Z M18.5 2.5 L18.5 6.5 M16.5 4.5 L20.5 4.5" },
            { "flame", "M12 3 Q18.5 9.5 18 15 Q17.5 21 12 21 Q6.5 21 6 15 Q6 11 9.5 7.5 Q9.5 12 12 13 Q14 9 12 3 Z" },
            { "sunrise", "M3 17 L21 17 M7 17 Q7 12 12 12 Q17 12 17 17 M12 5.5 L12 8.5 M5.5 9.5 L7.2 11.2 M18.5 9.5 L16.8 11.2 M6 20.5 L18 20.5" },
            { "wind", "M3 9 L14 9 Q17 9 17 6.5 Q17 4 14.5 4 M3 13 L18 13 Q21 13 21 15.5 Q21 18 18.5 18 M3 17 L10 17" },
            { "contrast", "O 12 12 9 M12 3 L12 21 M12 7.5 L19.5 7.5 M12 12 L21 12 M12 16.5 L19.5 16.5" },
            { "monitor", "M3 4 L21 4 L21 16 L3 16 Z M8 20 L16 20 M12 16 L12 20" },
            { "target", "O 12 12 7.5 O 12 12 2.5 M12 2 L12 5 M12 19 L12 22 M2 12 L5 12 M19 12 L22 12" },
            { "bug", "O 12 13.5 5 M12 9 L12 18.5 M7 13.5 L3.5 13.5 M17 13.5 L20.5 13.5 M7.5 10 L5 7.5 M16.5 10 L19 7.5 M7.5 17 L5 19.5 "
                     "M16.5 17 L19 19.5 M9.5 9 Q12 5 14.5 9" },
            { "mountain", "M2.5 19 L9 7 L13 14 L15.5 10 L21.5 19 Z M7 10.8 L9 12.5 L11 10.6" },
            { "road", "M8.5 4 L4 20 M15.5 4 L20 20 M12 5 L12 7.5 M12 11 L12 13.5 M12 17 L12 19.5" },
            { "home", "M3 12 L12 4 L21 12 M5.5 10 L5.5 20 L18.5 20 L18.5 10 M10 20 L10 14 L14 14 L14 20" },
            { "raise", "M3 20 L7 20 Q12 11 17 20 L21 20 M12 10 L12 3 M9 6 L12 3 L15 6" },
            { "lower", "M3 11 L7 11 Q12 21 17 11 L21 11 M12 3 L12 11 M9 8.5 L12 11.5 L15 8.5" },
            { "flatten", "M3 18 L21 18 M12 4 L12 13 M9 10.5 L12 13.5 L15 10.5 M4 13.5 L6.5 13.5 M17.5 13.5 L20 13.5" },
            { "smooth", "M3 9 Q7.5 3 12 9 Q16.5 15 21 9 M3 17 Q7.5 14.5 12 17 Q16.5 19.5 21 17" },
            { "search", "O 10.5 10.5 6.5 M15.5 15.5 L20.5 20.5" },
            { "code", "M8 7 L3 12 L8 17 M16 7 L21 12 L16 17 M13.5 5 L10.5 19" },
            { "grip", "M9 6 L9.01 6 M15 6 L15.01 6 M9 12 L9.01 12 M15 12 L15.01 12 M9 18 L9.01 18 M15 18 L15.01 18" },
        };

        struct named_icon
        {
            std::string name;
            icon_shape shape;
        };

        // 組み込みのものと、add_icons() で足したもの(描く関数が形を指すので、足しても場所の変わらない deque に持つ)
        class icon_library
        {
        public:
            icon_library()
            {
                for( const auto& [ name, path ] : icon_table )
                {
                    m_icons.push_back( { std::string( name ), parse_icon_path( path ) } );
                }
                m_built_in = m_icons.size();
                refresh_names();
            }

            void add( std::span<const icon_source> icons )
            {
                for( const icon_source& i : icons )
                {
                    const auto found = std::ranges::find( m_icons, i.name, &named_icon::name );
                    if( found == m_icons.end() )
                    {
                        m_icons.push_back( { std::string( i.name ), parse_icon_path( i.path ) } );
                    }
                    else if( static_cast<std::size_t>( found - m_icons.begin() ) < m_built_in )
                    {
                        log_warning( "組み込みのアイコンと同じ名前は足せません: {}", i.name );
                    }
                    else
                    {
                        found->shape = parse_icon_path( i.path );
                    }
                }
                refresh_names();
            }

            const icon_shape* find( std::string_view name ) const noexcept
            {
                const auto found = std::ranges::find( m_icons, name, &named_icon::name );
                return found == m_icons.end() ? nullptr : &found->shape;
            }
            std::span<const std::string_view> names() const noexcept { return m_names; }

        private:
            void refresh_names()
            {
                m_names.assign( m_icons.size(), {} );
                std::ranges::transform( m_icons, m_names.begin(), []( const named_icon& i ) { return std::string_view( i.name ); } );
            }

            std::deque<named_icon> m_icons;
            std::vector<std::string_view> m_names;
            std::size_t m_built_in = 0;   // 初めの方の、組み込みのものの数
        };

        icon_library& library()
        {
            static icon_library icons;
            return icons;
        }

        // 経路の字句(命令の字か数)
        class path_reader
        {
        public:
            explicit path_reader( std::string_view text ) : m_text( text ) {}

            void skip_space() noexcept
            {
                while( m_at < m_text.size() && ( m_text[ m_at ] == ' ' || m_text[ m_at ] == ',' || m_text[ m_at ] == '\t' || m_text[ m_at ] == '\n' ) )
                {
                    ++m_at;
                }
            }
            bool done() noexcept
            {
                skip_space();
                return m_at >= m_text.size();
            }
            char command() noexcept
            {
                skip_space();
                return m_at < m_text.size() ? m_text[ m_at++ ] : '\0';
            }
            bool number( float& out ) noexcept
            {
                skip_space();
                const char* begin = m_text.data() + m_at;
                const auto [ end, error ] = std::from_chars( begin, m_text.data() + m_text.size(), out );
                if( error != std::errc() )
                {
                    return false;
                }
                m_at += static_cast<std::size_t>( end - begin );
                return true;
            }
            bool point( glm::vec2& out ) noexcept { return number( out.x ) && number( out.y ); }

        private:
            std::string_view m_text;
            std::size_t m_at = 0;
        };
    }

    icon_shape parse_icon_path( std::string_view path )
    {
        using kind = icon_shape::segment::kind;
        icon_shape shape;
        path_reader reader( path );
        glm::vec2 start( 0.0f );
        glm::vec2 current( 0.0f );
        while( !reader.done() )
        {
            const char c = reader.command();
            glm::vec2 a( 0.0f );
            glm::vec2 b( 0.0f );
            float r = 0.0f;
            bool ok = true;
            switch( c )
            {
            case 'M':
                ok = reader.point( a );
                start = current = a;
                break;
            case 'L':
                ok = reader.point( a );
                if( ok )
                {
                    shape.segments.push_back( { .type = kind::line, .points = { current, a, {} } } );
                    current = a;
                }
                break;
            case 'Q':
                ok = reader.point( a ) && reader.point( b );
                if( ok )
                {
                    shape.segments.push_back( { .type = kind::quadratic, .points = { current, a, b } } );
                    current = b;
                }
                break;
            case 'Z':
                if( current != start )
                {
                    shape.segments.push_back( { .type = kind::line, .points = { current, start, {} } } );
                }
                current = start;
                break;
            case 'O':
                ok = reader.point( a ) && reader.number( r );
                if( ok )
                {
                    shape.segments.push_back( { .type = kind::circle, .points = { a, glm::vec2( r, 0.0f ), {} } } );
                }
                break;
            default: ok = false; break;
            }
            if( !ok )
            {
                log_warning( "アイコンの形が読めません: \"{}\"", path );
                break;
            }
        }
        return shape;
    }

    void add_icons( std::span<const icon_source> icons ) { library().add( icons ); }

    std::span<const std::string_view> icon_names() noexcept { return library().names(); }

    const icon_shape* find_icon( std::string_view name ) noexcept { return library().find( name ); }

    void paint_icon( draw_list& list, const icon_shape& icon, const rect& box, color stroke )
    {
        using kind = icon_shape::segment::kind;
        const float size = std::min( box.width(), box.height() );
        if( size <= 0.0f || stroke.a == 0 )
        {
            return;
        }
        const float s = size / icon_grid;
        const glm::vec2 origin = box.min + ( glm::vec2( box.width(), box.height() ) - glm::vec2( size ) ) * 0.5f;
        const auto at = [ & ]( glm::vec2 p ) { return origin + p * s; };
        const float width = icon_stroke_width * s;
        const line_style line{ .stroke = stroke, .width = width, .cap = line_cap::round };
        for( const icon_shape::segment& g : icon.segments )
        {
            switch( g.type )
            {
            case kind::line: list.add_line( at( g.points[ 0 ] ), at( g.points[ 1 ] ), line ); break;
            case kind::quadratic:
                list.add_quadratic( at( g.points[ 0 ] ), at( g.points[ 1 ] ), at( g.points[ 2 ] ),
                                    { .stroke = stroke, .width = width, .cap = line_cap::round } );
                break;
            case kind::circle:
            {
                const float r = g.points[ 1 ].x * s + width * 0.5f;   // 枠線は内側に描くので、線の外側の半径の四角
                const glm::vec2 c = at( g.points[ 0 ] );
                list.add_box( { c - glm::vec2( r ), c + glm::vec2( r ) },
                              { .radius = corner_radii::all( r ), .border = border_style::all( width, stroke ) } );
                break;
            }
            }
        }
    }

    canvas_painter icon_painter( std::string_view name )
    {
        const icon_shape* icon = find_icon( name );
        if( !icon )
        {
            log_warning( "知らないアイコンです: {}", name );
            return []( draw_list&, const canvas_context& ) {};
        }
        return [ icon ]( draw_list& list, const canvas_context& c ) { paint_icon( list, *icon, c.content, c.text_color.with_alpha( c.opacity ) ); };
    }

    node document::create_icon( node parent_node, std::string_view name, const layout_style& box_style, const visual_style& paint_style )
    {
        visual_style look = paint_style;
        look.hit_testable = false;   // 押すのは囲む要素(ボタン)
        return create_canvas( parent_node, icon_painter( name ), box_style, look );
    }
}
