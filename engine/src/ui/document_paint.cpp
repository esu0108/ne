// ui::document: 描く(node_painter)、スクロールバー、当たり判定、画面の座標への変換

#include "ne/ui/document.h"

#include "ui/document_nodes.h"

#include <algorithm>

namespace ne::ui
{
    // --- 描く ---

    // スクロールバーの溝とつまみ。box は要素の枠の外側、thickness はつまみの太さ(論理ピクセル)
    std::optional<scrollbar_parts> document::bar_parts( const node_data& n, const rect& box, int axis, float thickness ) const noexcept
    {
        const scrollbar_style& s = n.visual.scrollbar;
        if( n.layout.overflow != overflow::scroll || !s.visible )
        {
            return std::nullopt;
        }
        const glm::vec2 range = glm::max( n.content_extent - n.size, glm::vec2( 0.0f ) );   // 物理ピクセル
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
                if( n.layout.display == display::none || v.opacity <= 0.0f )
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
                if( n.layout.overflow != overflow::visible && !box.contains( point ) )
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
                for( u32 child = n.last_child; child != no_node; child = doc.m_nodes[ child ].previous )
                {
                    if( const scrollbar_hit hit = test( child, child_origin, to_screen, shown ); hit.target.valid() )
                    {
                        return hit;
                    }
                }
                return {};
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

        // 影と背景(塗り・グラデーション・枠)
        void paint_box( const visual_style& v, const node_frame& frame )
        {
            const rect& box = frame.box;
            const corner_radii& radius = frame.radius;
            const float opacity = frame.opacity;
            if( v.shadow )
            {
                shadow_style s = *v.shadow;
                s.shadow = s.shadow.with_alpha( opacity );
                s.offset *= scale;
                s.blur *= scale;
                s.spread *= scale;
                s.radius = radius;
                list.add_shadow( box, s );
            }
            const box_style& bg = v.background;
            if( bg.fill.visible() || bg.gradient || bg.border.visible() )
            {
                box_style s = bg;
                s.fill = s.fill.with_alpha( opacity );
                s.border = s.border.scaled( scale ).with_alpha( opacity );
                s.radius = radius;
                if( s.gradient )
                {
                    s.gradient->from = s.gradient->from.with_alpha( opacity );
                    s.gradient->to = s.gradient->to.with_alpha( opacity );
                }
                list.add_box( box, s );
            }
        }

        // 中身の矩形(padding と枠の内側)に画像と文字を描き、その矩形を返す
        rect paint_content( const node_data& n, const node_frame& frame, const std::optional<color>& text_color )
        {
            const rect& box = frame.box;
            const edges& border = frame.border;
            const float opacity = frame.opacity;
            const edges& p = n.layout.padding;
            const rect content = inset_rect( box, { p.left * scale + border.left, p.top * scale + border.top, p.right * scale + border.right,
                                               p.bottom * scale + border.bottom } );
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
                list.add_image( content, n.image->texture, s );
            }
            if( n.text )
            {
                // overflow が visible でなければ、文字も枠の内側で切り抜く(CSS と同じ。はみ出す 1 行の文字を切る)
                const bool clips = n.layout.overflow != overflow::visible;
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
            const corner_radii& radius = frame.radius;
            const edges& border = frame.border;
            const float opacity = frame.opacity;
            const bool clips = n.layout.overflow != overflow::visible;
            if( clips )
            {
                // 角の半径は隣の辺の太い方だけ縮める(シェーダーの枠線と同じ)
                const corner_radii inner{ std::max( radius.top_left - std::max( border.top, border.left ), 0.0f ),
                                          std::max( radius.top_right - std::max( border.top, border.right ), 0.0f ),
                                          std::max( radius.bottom_right - std::max( border.bottom, border.right ), 0.0f ),
                                          std::max( radius.bottom_left - std::max( border.bottom, border.left ), 0.0f ) };
                list.push_clip( inset_rect( box, border ), inner );
            }
            if( n.canvas && *n.canvas && frame.visible )
            {
                ( *n.canvas )( list, canvas_context{ .content = content, .scale = scale, .opacity = opacity,
                                                        .text_color = text_color ? *text_color : color::white() } );
            }
            bool replayable = !n.canvas;
            const glm::vec2 child_origin = box.min - n.scroll * scale;
            for( u32 child = n.first_child; child != no_node; child = doc.m_nodes[ child ].next )
            {
                replayable = paint( child, child_origin, opacity, text_color, frame.visible ) && replayable;
            }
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
                if( n.layout.display == display::none || v.opacity <= 0.0f )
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
                if( n.layout.overflow != overflow::visible && !inside )
                {
                    return no_node;   // 切り抜いた外の子は選ばない
                }
                // 手前(後の子)から
                const glm::vec2 child_origin = box.min - n.scroll * scale;
                for( u32 child = n.last_child; child != no_node; child = doc.m_nodes[ child ].previous )
                {
                    if( const u32 hit = test( child, child_origin, to_screen, shown ); hit != no_node )
                    {
                        return hit;
                    }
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
        return transform_2d::around( center, shape.scale, shape.translate * m_scale, shape.rotate );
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
