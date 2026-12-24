// ui::document: 描く(node_painter)、スクロールバー、当たり判定、画面の座標への変換

#include "ne/ui/document.h"

#include "ui/document_nodes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace ne::ui
{
    namespace
    {
        // 枠の中で画像を描く四角と、画像のうちその四角に出る部分(元の uv の中)
        struct placed_image
        {
            rect box;
            rect uv;
        };

        // object-fit と object-position。natural は画像の元の大きさ(物理ピクセル。分からなければ枠いっぱい)。
        // はみ出す分は uv を狭めて省くので、切り抜きは要らない
        placed_image place_image( const rect& content, glm::vec2 natural, const rect& uv, object_fit fit, const offset_2d& position, float scale )
        {
            const glm::vec2 room = content.size();
            if( fit == object_fit::fill || natural.x <= 0.0f || natural.y <= 0.0f || room.x <= 0.0f || room.y <= 0.0f )
            {
                return { content, uv };
            }
            const glm::vec2 ratio = room / natural;
            float zoom = 1.0f;
            switch( fit )
            {
            case object_fit::contain: zoom = std::min( ratio.x, ratio.y ); break;
            case object_fit::cover: zoom = std::max( ratio.x, ratio.y ); break;
            case object_fit::scale_down: zoom = std::min( { ratio.x, ratio.y, 1.0f } ); break;
            case object_fit::none:
            case object_fit::fill: break;
            }
            const glm::vec2 size = natural * zoom;
            const rect whole = rect::from_size( content.min + position.resolve( room - size, scale ), size );
            const rect shown{ glm::max( whole.min, content.min ), glm::max( glm::min( whole.max, content.max ), glm::max( whole.min, content.min ) ) };
            const auto uv_at = [ & ]( glm::vec2 p ) { return uv.min + ( p - whole.min ) / size * uv.size(); };
            return { shown, { uv_at( shown.min ), uv_at( shown.max ) } };
        }
    }

    // --- 描く ---

    // スクロールバーの溝とつまみ。box は要素の枠の外側、thickness はつまみの太さ(論理ピクセル)
    std::optional<scrollbar_parts> document::bar_parts( const node_data& n, const rect& box, int axis, float thickness ) const noexcept
    {
        const scrollbar_style& s = n.visual.scrollbar;
        if( !n.layout.overflow.scrolls( axis ) || !s.visible )
        {
            return std::nullopt;
        }
        const glm::vec2 range = scroll_room( n.layout.overflow, n.content_extent, n.size );
        if( range[ axis ] < 0.5f )
        {
            return std::nullopt;
        }
        const int other = 1 - axis;
        const float margin = s.margin * m_scale;
        const rect inner = inset_rect( box, border_edges( n.visual, m_scale ) );
        rect track;
        track.max[ other ] = inner.max[ other ] - margin;
        track.min[ other ] = track.max[ other ] - thickness * m_scale;
        track.min[ axis ] = inner.min[ axis ] + margin;
        // 両方の向きにずらせるなら、角をもう一方のスクロールバーに空ける
        track.max[ axis ] = inner.max[ axis ] - margin - ( range[ other ] >= 0.5f ? ( s.hover_width * m_scale + margin ) : 0.0f );
        const float length = track.max[ axis ] - track.min[ axis ];
        if( length <= 0.0f )
        {
            return std::nullopt;
        }
        const float view = n.size[ axis ];
        const float thumb_length = std::min( length, std::max( length * view / ( view + range[ axis ] ), s.min_length * m_scale ) );
        const float t = std::clamp( n.scroll[ axis ] * m_scale / range[ axis ], 0.0f, 1.0f );
        rect thumb = track;
        thumb.min[ axis ] = track.min[ axis ] + ( length - thumb_length ) * t;
        thumb.max[ axis ] = thumb.min[ axis ] + thumb_length;
        return scrollbar_parts{ track, thumb };
    }

    std::optional<scrollbar_parts> document::scrollbar( node n, int axis ) const noexcept
    {
        const node_data* d = get( n );
        if( !d || axis < 0 || axis > 1 )
        {
            return std::nullopt;
        }
        return bar_parts( *d, bounds( n ), axis, d->visual.scrollbar.hover_width );
    }

    void document::set_scrollbar_state( node n, int axis, scrollbar_state bar_state ) noexcept
    {
        if( node_data* d = get( n ); d && axis >= 0 && axis <= 1 && d->scrollbar_states[ static_cast<std::size_t>( axis ) ] != bar_state )
        {
            d->scrollbar_states[ static_cast<std::size_t>( axis ) ] = bar_state;
            touch_paint( n.index );
        }
    }

    scrollbar_state document::scrollbar_state_of( node n, int axis ) const noexcept
    {
        const node_data* d = get( n );
        return d && axis >= 0 && axis <= 1 ? d->scrollbar_states[ static_cast<std::size_t>( axis ) ] : scrollbar_state::normal;
    }

    scrollbar_hit document::hit_test_scrollbar( glm::vec2 point ) const noexcept
    {
        struct tester
        {
            const document& doc;
            glm::vec2 screen_point;

            scrollbar_hit test( u32 index, glm::vec2 origin, transform_2d to_screen, bool inherited_visible ) const
            {
                const node_data& n = doc.m_nodes[ index ];
                const visual_style& v = n.shown_visual();
                if( n.layout.display == display::none )
                {
                    return {};
                }
                const bool shown = v.visible.value_or( inherited_visible );
                const rect box = rect::from_size( origin + n.position, n.size );
                if( !v.shown_transform().identity() )
                {
                    to_screen = to_screen.then( doc.local_transform( v, box ) );
                }
                const glm::vec2 point = to_screen.inverse().apply( screen_point );   // 変形の前の座標
                if( n.layout.overflow.clips() && !box.contains( point ) )
                {
                    return {};
                }
                // 自分のスクロールバーは子より手前(見えない要素のものは描かないので選ばない)
                for( int axis = 1; axis >= 0 && shown; --axis )
                {
                    if( const auto parts = doc.bar_parts( n, box, axis, n.visual.scrollbar.hover_width ); parts && parts->track.contains( point ) )
                    {
                        return { .target = doc.handle( index ), .axis = axis, .thumb = parts->thumb.contains( point ) };
                    }
                }
                const glm::vec2 child_origin = box.min - n.scroll * doc.m_scale;
                scrollbar_hit hit;
                doc.visit_children( n, true, [ & ]( u32 child ) {
                    hit = test( child, child_origin, to_screen, shown );
                    return hit.target.valid();
                } );
                return hit;
            }
        };
        return tester{ *this, point }.test( m_root.index, glm::vec2( 0.0f ), {}, true );
    }

    // 木を順にたどって draw_list に図形を足す(要素の順 = 描く順)
    struct document::node_painter
    {
        const document& doc;
        draw_list& list;
        float scale;
        paint_cache* cache = nullptr;           // 使い回すなら(list は cache の今の命令、previous は前の命令)
        const draw_list* previous = nullptr;
        std::vector<text_style> styles = {};   // 作業用(リッチテキストの範囲ごとのスタイル)

        // スクロールバー(子より手前、自分の切り抜きの中)
        void paint_scrollbars( const node_data& n, const rect& box, float opacity )
        {
            const scrollbar_style& s = n.visual.scrollbar;
            for( int axis = 0; axis < 2; ++axis )
            {
                const scrollbar_state state = n.scrollbar_states[ static_cast<std::size_t>( axis ) ];
                const float thickness = state == scrollbar_state::normal ? s.width : s.hover_width;
                const auto parts = doc.bar_parts( n, box, axis, thickness );
                if( !parts )
                {
                    continue;
                }
                const corner_radii round = corner_radii::all( thickness * scale * 0.5f );
                if( state != scrollbar_state::normal )
                {
                    list.add_box( parts->track, { .fill = s.track.with_alpha( opacity ), .radius = round } );
                }
                const color c = state == scrollbar_state::dragging ? s.thumb_active : state == scrollbar_state::hovered ? s.thumb_hover : s.thumb;
                list.add_box( parts->thumb, { .fill = c.with_alpha( opacity ), .radius = round } );
            }
        }

        // 字のスタイルを描く倍率と不透明度にする
        text_style painted( text_style s, color fill, float opacity ) const
        {
            s.fill = fill.with_alpha( opacity );
            s.shadow = s.shadow.with_alpha( opacity );
            s.shadow_offset *= scale;
            s.outline = s.outline.with_alpha( opacity );
            s.outline_width *= scale;
            s.glow = s.glow.with_alpha( opacity );
            s.glow_radius *= scale;
            s.decoration = s.decoration.with_alpha( opacity );
            return s;
        }

        // 文字(スタイル付きなら範囲ごとのスタイルで。0 番は要素のスタイル)と、文の中の画像
        void paint_text( const text_node& t, const text_style& element_style, glm::vec2 origin, float opacity, color fill )
        {
            const text_layout& layout = t.entries[ t.final_entry ].layout;
            styles.clear();
            styles.push_back( painted( element_style, fill, opacity ) );
            for( const text_node::span_format& f : t.formats )
            {
                styles.push_back( painted( f.style, f.fill ? *f.fill : fill, opacity ) );
            }
            list.add_text( origin, layout, styles );
            for( const text_object& o : layout.objects() )
            {
                if( o.span < t.formats.size() && t.formats[ o.span ].texture != shader::invalid_index )
                {
                    list.add_image( o.bounds.translated( origin ), t.formats[ o.span ].texture, { .tint = color::white().with_alpha( opacity ) } );
                }
            }
        }

        // 描く要素の枠(物理ピクセル)、角の丸み、枠の太さ、重ねた不透明度、見えるか(visibility。子へ受け継ぐ)
        struct node_frame
        {
            rect box;
            corner_radii radius;
            edges border;   // 辺ごとの枠線の太さ
            float opacity = 1.0f;
            bool visible = true;
        };

        // 要素と子孫を描く。その命令を次の paint() で使い回せるなら true(canvas は外の値を読んで描くので使い回さない)
        bool paint( u32 index, glm::vec2 origin, float inherited_opacity, const std::optional<color>& inherited_text_color, bool inherited_visible )
        {
            const node_data& n = doc.m_nodes[ index ];
            const visual_style& v = n.shown_visual();   // アニメーションの値を重ねたもの
            const std::optional<color>& text_color = v.text_color ? v.text_color : inherited_text_color;
            if( n.layout.display == display::none )
            {
                return true;
            }
            const float opacity = inherited_opacity * std::clamp( v.opacity, 0.0f, 1.0f );
            if( opacity <= 0.0f )
            {
                return true;
            }
            const node_frame frame{ .box = rect::from_size( origin + n.position, n.size ),
                                    .radius = v.background.radius.scaled( scale ),
                                    .border = border_edges( v, scale ),
                                    .opacity = opacity,
                                    .visible = v.visible.value_or( inherited_visible ) };
            paint_cache::record* record = cache && list.can_replay() ? &cache->records[ index ] : nullptr;
            const draw_list::replay_state clip = record ? list.current_replay_state() : draw_list::replay_state{};
            if( record && reusable( *record, n, frame.box, inherited_opacity, inherited_text_color, inherited_visible, clip ) )
            {
                const draw_list::marker begin = list.mark();
                list.replay( *previous, record->begin, record->end );
                record->begin = begin;
                record->end = list.mark();
                record->painted = cache->painted;
                return true;
            }
            const draw_list::marker begin = record ? list.mark() : draw_list::marker{};
            const bool transformed = !v.shown_transform().identity();
            if( transformed )
            {
                list.push_transform( doc.local_transform( v, frame.box ) );
            }
            if( frame.visible )
            {
                paint_box( v, frame );
            }
            const rect content = paint_content( n, frame, text_color );
            const bool replayable = paint_inside( n, frame, content, text_color );
            if( transformed )
            {
                list.pop_transform();
            }
            if( record )
            {
                *record = { .generation = n.generation,
                            .painted = replayable ? cache->painted : 0,
                            .box = frame.box,
                            .opacity = inherited_opacity,
                            .text_color = inherited_text_color,
                            .visible = inherited_visible,
                            .scale = scale,
                            .clip = clip,
                            .begin = begin,
                            .end = list.mark() };
            }
            return replayable;
        }

        // 前の paint() の区間をコピーしてよいか: 前の命令にあり、それから描く中身が変わっておらず、入るときの条件も同じ
        bool reusable( const paint_cache::record& r, const node_data& n, const rect& box, float inherited_opacity,
                       const std::optional<color>& inherited_text_color, bool inherited_visible, const draw_list::replay_state& clip ) const noexcept
        {
            return previous && r.painted != 0 && r.painted == cache->previous_painted && r.generation == n.generation && n.paint_version <= r.painted &&
                   r.box == box && r.opacity == inherited_opacity && r.text_color == inherited_text_color && r.visible == inherited_visible &&
                   r.scale == scale && r.clip == clip;
        }

        // 影(前に書いたものほど手前)。inset なら内側の影だけ、そうでなければ外側の影だけ。box と radius は影を落とす四角
        void paint_shadows( const visual_style& v, const rect& box, const corner_radii& radius, float opacity, bool inset )
        {
            for( std::size_t i = v.shadows.size(); i-- > 0; )
            {
                if( v.shadows[ i ].inset != inset )
                {
                    continue;
                }
                shadow_style s = v.shadows[ i ];
                s.shadow = s.shadow.with_alpha( opacity );
                s.offset *= scale;
                s.blur *= scale;
                s.spread *= scale;
                s.radius = radius;
                list.add_shadow( box, s );
            }
        }

        // 枠線の内側の角の丸み。隣の辺の太い方だけ縮める(シェーダーの枠線と同じ)
        static corner_radii inner_radius( const node_frame& frame ) noexcept { return inner_radius( frame.radius, frame.border ); }

        // 角の半径 radius の四角を、辺ごとに inset だけ内側へ縮めたときの角の半径
        static corner_radii inner_radius( const corner_radii& radius, const edges& inset ) noexcept
        {
            return { std::max( radius.top_left - std::max( inset.top, inset.left ), 0.0f ), std::max( radius.top_right - std::max( inset.top, inset.right ), 0.0f ),
                     std::max( radius.bottom_right - std::max( inset.bottom, inset.right ), 0.0f ),
                     std::max( radius.bottom_left - std::max( inset.bottom, inset.left ), 0.0f ) };
        }

        static corner_radii larger_radii( const corner_radii& a, const corner_radii& b ) noexcept
        {
            return { std::max( a.top_left, b.top_left ), std::max( a.top_right, b.top_right ), std::max( a.bottom_right, b.bottom_right ),
                     std::max( a.bottom_left, b.bottom_left ) };
        }

        // 後ろのぼかし、影、背景(塗り・グラデーション・枠)
        void paint_box( const visual_style& v, const node_frame& frame )
        {
            const rect& box = frame.box;
            const corner_radii& radius = frame.radius;
            const float opacity = frame.opacity;
            if( v.backdrop.visible() )
            {
                backdrop_style s = v.backdrop;
                s.blur *= scale;
                list.add_backdrop( box, s, radius, opacity );   // 自分の影は混ぜないので、影より先
            }
            paint_shadows( v, box, radius, opacity, false );
            const document::inline_image* background = drawable( v.background_image.image );
            const document::inline_image* border_image = drawable( v.border_image.image );
            const border_style border = border_image ? border_style{} : v.background.border.scaled( scale ).with_alpha( opacity );   // 画像の枠は枠線の代わり
            const box_style& bg = v.background;
            if( bg.fill.visible() || bg.gradient || ( border.visible() && !background ) )
            {
                box_style s = bg;
                s.fill = s.fill.with_alpha( opacity );
                s.border = background ? border_style{} : border;
                s.radius = radius;
                if( s.gradient )
                {
                    s.gradient = s.gradient->scaled( scale ).with_alpha( opacity );
                }
                list.add_box( box, s );
            }
            if( background )
            {
                paint_background_image( v.background_image, *background, frame );
                if( border.visible() )
                {
                    list.add_box( box, { .radius = radius, .border = border } );   // 枠線は背景の画像より手前
                }
            }
            paint_shadows( v, inset_rect( box, frame.border ), inner_radius( frame ), opacity, true );   // 枠線の内側なので、枠線の後でよい
            if( border_image )
            {
                paint_border_image( v.border_image, *border_image, frame );
            }
        }

        // 描ける画像(登録されていて、テクスチャがある)
        const document::inline_image* drawable( image_name name ) const noexcept
        {
            const document::inline_image* image = name ? doc.find_inline_image( name ) : nullptr;
            return image && image->texture != shader::invalid_index ? image : nullptr;
        }

        // 背景の画像: 枠線の内側を基準に置き、要素全体(枠線の下も)に描く。繰り返しはシェーダーがするので、図形は 1 つ
        void paint_background_image( const background_image_style& s, const document::inline_image& image, const node_frame& frame )
        {
            const rect& box = frame.box;
            const rect area = inset_rect( box, frame.border );
            const glm::vec2 room = glm::max( area.size(), glm::vec2( 0.0f ) );
            const bool sized = image.size.x > 0.0f && image.size.y > 0.0f;
            const glm::vec2 natural = sized ? image.size * scale : room;   // 大きさの分からない画像は枠線の内側いっぱい
            glm::vec2 size = natural;
            if( s.size.kind == background_size::mode::lengths )
            {
                const auto given = [ & ]( const length& l, float reference ) {
                    return l.is_auto() ? std::nullopt : std::optional( l.resolve( reference, scale ) );
                };
                const std::optional<float> width = given( s.size.width, room.x );
                const std::optional<float> height = given( s.size.height, room.y );
                size.x = width ? *width : height && natural.y > 0.0f ? *height * natural.x / natural.y : natural.x;
                size.y = height ? *height : width && natural.x > 0.0f ? *width * natural.y / natural.x : natural.y;
            }
            else if( natural.x > 0.0f && natural.y > 0.0f )
            {
                const glm::vec2 ratio = room / natural;
                size = natural * ( s.size.kind == background_size::mode::cover ? std::max( ratio.x, ratio.y ) : std::min( ratio.x, ratio.y ) );
            }
            if( size.x <= 0.0f || size.y <= 0.0f )
            {
                return;
            }
            const rect tile = rect::from_size( area.min + s.position.resolve( room - size, scale ), size );
            rect target = box;
            const std::array<bool, 2> repeats = { s.repeat.x, s.repeat.y };
            for( int axis = 0; axis < 2; ++axis )
            {
                if( !repeats[ static_cast<std::size_t>( axis ) ] )
                {
                    target.min[ axis ] = std::max( target.min[ axis ], tile.min[ axis ] );
                    target.max[ axis ] = std::min( target.max[ axis ], tile.max[ axis ] );
                }
            }
            if( target.empty() )
            {
                return;
            }
            const rect uv{ ( target.min - tile.min ) / size, ( target.max - tile.min ) / size };
            image_style style{ .tint = color::white().with_alpha( frame.opacity ), .uv = uv };
            // 1 枚に収まる向きは繰り返さない(端で反対側の色が混ざらない)
            constexpr float slack = 1e-4f;
            style.repeat_x = s.repeat.x && ( uv.min.x < -slack || uv.max.x > 1.0f + slack );
            style.repeat_y = s.repeat.y && ( uv.min.y < -slack || uv.max.y > 1.0f + slack );
            const bool whole = target == box;
            const bool clips = !whole && frame.radius.any();   // 一部だけに描くときは、要素の角の丸みで切り抜く
            if( whole )
            {
                style.radius = frame.radius;
            }
            if( clips )
            {
                list.push_clip( box, frame.radius );
            }
            list.add_image( target, image.texture, style );
            if( clips )
            {
                list.pop_clip();
            }
        }

        // 枠の画像(9 分割)
        void paint_border_image( const border_image_style& s, const document::inline_image& image, const node_frame& frame )
        {
            if( image.size.x <= 0.0f || image.size.y <= 0.0f )
            {
                return;   // 切る位置が決まらない
            }
            const glm::vec4 image_size( image.size, image.size );
            const glm::vec4 slice = glm::clamp( glm::vec4( s.slice.left.resolve( image.size.x, 1.0f ), s.slice.top.resolve( image.size.y, 1.0f ),
                                                           s.slice.right.resolve( image.size.x, 1.0f ), s.slice.bottom.resolve( image.size.y, 1.0f ) ),
                                                glm::vec4( 0.0f ), image_size );   // 左・上・右・下。画像のピクセル
            const glm::vec4 widths( s.width.left.resolve( frame.border.left, scale ), s.width.top.resolve( frame.border.top, scale ),
                                    s.width.right.resolve( frame.border.right, scale ), s.width.bottom.resolve( frame.border.bottom, scale ) );
            // 並べる枚数: 辺の画像は、枠の太さに合わせた倍率で並べる(CSS と同じ。上下・左右で違えば上・左の倍率)
            const auto zoom_of = [ & ]( int near, int far ) {
                return slice[ near ] > 0.0f && widths[ near ] > 0.0f ? widths[ near ] / slice[ near ]
                       : slice[ far ] > 0.0f && widths[ far ] > 0.0f ? widths[ far ] / slice[ far ]
                                                                     : scale;
            };
            const auto tiles_of = [ & ]( slice_repeat mode, int axis, float zoom ) {
                const float middle = ( image.size[ axis ] - slice[ axis ] - slice[ axis + 2 ] ) * zoom;
                const float room = frame.box.size()[ axis ] - widths[ axis ] - widths[ axis + 2 ];
                if( mode == slice_repeat::stretch || middle <= 0.0f || room <= 0.0f )
                {
                    return 0.0f;
                }
                const float count = room / middle;
                return mode == slice_repeat::round ? std::max( std::round( count ), 1.0f ) : count;
            };
            list.add_nine_slice( frame.box, image.texture,
                                 { .tint = color::white().with_alpha( frame.opacity ),
                                   .widths = widths,
                                   .source = slice / image_size,
                                   .tiles = { tiles_of( s.repeat.x, 0, zoom_of( 1, 3 ) ), tiles_of( s.repeat.y, 1, zoom_of( 0, 2 ) ) },
                                   .fill = s.fill } );
        }

        // 中身の矩形(padding と枠の内側)に画像と文字を描き、その矩形を返す
        rect paint_content( const node_data& n, const node_frame& frame, const std::optional<color>& text_color )
        {
            const rect& box = frame.box;
            const edges& border = frame.border;
            const float opacity = frame.opacity;
            const edges& p = n.layout.padding;
            const edges content_inset{ p.left * scale + border.left, p.top * scale + border.top, p.right * scale + border.right, p.bottom * scale + border.bottom };
            const rect content = inset_rect( box, content_inset );
            if( !frame.visible )
            {
                return content;
            }
            if( n.image )
            {
                image_style s = n.image->style;
                s.tint = s.tint.with_alpha( opacity );
                s.border = s.border.scaled( scale ).with_alpha( opacity );
                s.radius = s.radius.scaled( scale );
                const visual_style& v = n.shown_visual();
                const placed_image placed = place_image( content, n.image->size * scale, s.uv, v.object_fit, v.object_position, scale );
                s.uv = placed.uv;
                if( placed.box.width() > 0.0f && placed.box.height() > 0.0f )
                {
                    // border-radius は画像の角も丸める(CSS と同じく、枠線と余白の分だけ小さい丸みで中身の四角を切り抜く)。
                    // 画像が中身の四角いっぱいなら、図形の角の半径だけで済む
                    const corner_radii rounded = inner_radius( frame.radius, content_inset );
                    const bool fills = glm::all( glm::lessThan( glm::abs( placed.box.min - content.min ) + glm::abs( placed.box.max - content.max ), glm::vec2( 0.01f ) ) );
                    const bool clips = !fills && rounded.any();
                    if( clips )
                    {
                        list.push_clip( content, rounded );
                    }
                    else if( fills )
                    {
                        s.radius = larger_radii( s.radius, rounded );
                    }
                    list.add_image( placed.box, n.image->texture, s );
                    if( clips )
                    {
                        list.pop_clip();
                    }
                }
            }
            if( n.text )
            {
                // overflow が visible でなければ、文字も枠の内側で切り抜く(CSS と同じ。はみ出す 1 行の文字を切る)
                const bool clips = n.layout.overflow.clips();
                if( clips )
                {
                    list.push_clip( inset_rect( box, border ), {} );
                }
                paint_text( *n.text, n.text_format.style, content.min, opacity, text_color ? *text_color : n.text_format.style.fill );
                if( clips )
                {
                    list.pop_clip();
                }
            }
            return content;
        }

        // 切り抜きの中: canvas、子、スクロールバー(overflow が visible でなければ角の丸みの内側で切り抜く)
        // 子と canvas を描く。命令を使い回せるなら true
        bool paint_inside( const node_data& n, const node_frame& frame, const rect& content, const std::optional<color>& text_color )
        {
            const rect& box = frame.box;
            const edges& border = frame.border;
            const float opacity = frame.opacity;
            const bool clips = n.layout.overflow.clips();
            if( clips )
            {
                list.push_clip( inset_rect( box, border ), inner_radius( frame ) );
            }
            if( n.canvas && *n.canvas && frame.visible )
            {
                ( *n.canvas )( list, canvas_context{ .content = content, .scale = scale, .opacity = opacity,
                                                        .text_color = text_color ? *text_color : color::white() } );
            }
            bool replayable = !n.canvas;
            const glm::vec2 child_origin = box.min - n.scroll * scale;
            doc.visit_children( n, false, [ & ]( u32 child ) {
                replayable = paint( child, child_origin, opacity, text_color, frame.visible ) && replayable;
                return false;
            } );
            if( frame.visible )
            {
                paint_scrollbars( n, box, opacity );
            }
            if( clips )
            {
                list.pop_clip();
            }
            return replayable;
        }
    };

    void document::paint( draw_list& list ) const
    {
        paint_cache& cache = *m_paint_cache;
        if( !list.can_replay() || list.clip_depth() != 0 )
        {
            // 切り抜き・変形の中へは直接描く(前の命令の切り抜きの番号・省き方が合わない)
            node_painter{ *this, list, m_scale }.paint( m_root.index, glm::vec2( 0.0f ), 1.0f, std::nullopt, true );
        }
        else
        {
            // 何か変わったら描き直す(変わらない部分木は前の命令をコピーする)。何も変わらなければ前の命令をそのまま使う
            const node_data& root_data = m_nodes[ m_root.index ];
            if( cache.painted == 0 || root_data.paint_version > cache.painted || cache.scale != m_scale || !cache.replayable )
            {
                const u32 previous = cache.current;
                cache.current ^= 1u;
                draw_list& next = cache.lists[ cache.current ];
                next.clear();
                cache.list_begin[ cache.current ] = next.mark();
                cache.previous_painted = cache.painted;
                cache.painted = cache.clock++;   // これより後に変えた要素は、この番号より大きいマークを持つ
                cache.scale = m_scale;
                cache.records.resize( m_nodes.size() );
                node_painter painter{ *this, next, m_scale, &cache, &cache.lists[ previous ] };
                cache.replayable = painter.paint( m_root.index, glm::vec2( 0.0f ), 1.0f, std::nullopt, true );   // canvas があれば毎回描く
            }
            const draw_list& painted = cache.lists[ cache.current ];
            list.replay( painted, cache.list_begin[ cache.current ], painted.mark() );
        }
        for( const document_component* c : m_components )
        {
            c->paint_overlay( list );
        }
    }

    node document::hit_test( glm::vec2 point ) const noexcept
    {
        struct tester
        {
            const document& doc;
            glm::vec2 screen_point;
            float scale;

            u32 test( u32 index, glm::vec2 origin, transform_2d to_screen, bool inherited_visible ) const
            {
                const node_data& n = doc.m_nodes[ index ];
                const visual_style& v = n.shown_visual();
                if( n.layout.display == display::none )
                {
                    return no_node;
                }
                const bool shown = v.visible.value_or( inherited_visible );
                const rect box = rect::from_size( origin + n.position, n.size );
                if( !v.shown_transform().identity() )
                {
                    to_screen = to_screen.then( doc.local_transform( v, box ) );
                }
                const glm::vec2 point = to_screen.inverse().apply( screen_point );   // 変形の前の座標
                const bool inside = box.contains( point );
                if( n.layout.overflow.clips() && !inside )
                {
                    return no_node;   // 切り抜いた外の子は選ばない
                }
                // 手前(描く順の後)から
                const glm::vec2 child_origin = box.min - n.scroll * scale;
                u32 hit = no_node;
                doc.visit_children( n, true, [ & ]( u32 child ) {
                    hit = test( child, child_origin, to_screen, shown );
                    return hit != no_node;
                } );
                if( hit != no_node )
                {
                    return hit;
                }
                return inside && shown && n.visual.hit_testable ? index : no_node;
            }
        };
        return handle( tester{ *this, point, m_scale }.test( m_root.index, glm::vec2( 0.0f ), {}, true ) );
    }

    transform_2d document::local_transform( const visual_style& v, const rect& box ) const noexcept
    {
        const glm::vec2 center = box.min + box.size() * v.transform_origin;
        const transform_style shape = v.shown_transform();
        return transform_2d::around( center, shape.scale, shape.translate.resolve( box.size(), m_scale ), shape.rotate );
    }

    transform_2d document::screen_transform( node n ) const noexcept
    {
        // 先祖から順に合わせる(子の変形を後に掛ける)
        u32 chain[ 64 ];
        u32 depth = 0;
        for( u32 i = get( n ) ? n.index : no_node; i != no_node && depth < std::size( chain ); i = m_nodes[ i ].parent )
        {
            chain[ depth++ ] = i;
        }
        transform_2d out;
        for( u32 k = depth; k-- > 0; )
        {
            const node_data& d = m_nodes[ chain[ k ] ];
            const visual_style& v = d.shown_visual();
            if( !v.shown_transform().identity() )
            {
                out = out.then( local_transform( v, bounds( handle( chain[ k ] ) ) ) );
            }
        }
        return out;
    }
}
