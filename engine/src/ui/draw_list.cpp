#include "ne/ui/draw_list.h"

#include "ne/core/hash.h"

#include "ne/ui/bezier.h"

#include "ne/core/assert.h"
#include "ne/ui/plot.h"
#include "ne/ui/text.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace ne::ui
{
    namespace
    {
        constexpr float no_limit = std::numeric_limits<float>::max() * 0.25f;   // 切り抜きなしの範囲(足しても溢れない大きさ)

        glm::vec4 to_vec4( const rect& r ) noexcept { return { r.min.x, r.min.y, r.max.x, r.max.y }; }
        glm::vec4 to_vec4( const corner_radii& r ) noexcept { return { r.top_left, r.top_right, r.bottom_right, r.bottom_left }; }

        float max_radius( const corner_radii& r ) noexcept
        {
            return std::max( { r.top_left, r.top_right, r.bottom_right, r.bottom_left } );
        }

        // 影の形の角: 広げた分だけ半径も大きくする(半径 0 の角は尖ったまま。CSS と同じ)
        corner_radii spread_radii( const corner_radii& r, float spread ) noexcept
        {
            const auto grow = [ spread ]( float v ) { return v > 0.0f ? std::max( v + spread, 0.0f ) : 0.0f; };
            return { grow( r.top_left ), grow( r.top_right ), grow( r.bottom_right ), grow( r.bottom_left ) };
        }

        // 見えない辺(太さ 0 か透明)を太さ 0・透明にそろえる(4 辺同じかを比べられるように)
        border_style visible_sides( const border_style& b ) noexcept
        {
            const auto side = []( const border_side& s ) { return s.visible() ? s : border_side{}; };
            return { side( b.top ), side( b.right ), side( b.bottom ), side( b.left ) };
        }
    }

    // 変形を一時的に外す(変形した値で自分を呼び直すとき)
    struct draw_list_identity_scope
    {
        draw_list_identity_scope( transform_2d& t ) : target( t ), saved( t ) { t = {}; }
        ~draw_list_identity_scope() { target = saved; }
        transform_2d& target;
        transform_2d saved;
    };

    // 回った変形の中で図形を足す間、変形を外して図形を自分の座標のまま足させ、変形の番号を付けさせる
    // (今の変形が軸に沿っていれば何もしない。座標に掛けて足す)
    struct draw_list_frame_scope
    {
        explicit draw_list_frame_scope( draw_list& l ) : list( l )
        {
            if( l.m_frame != 0 || l.m_transform.axis_aligned() )
            {
                return;
            }
            active = true;
            l.m_frame = l.transform_index();
            l.m_frame_transform = l.m_transform;
            l.m_transform = {};
        }
        ~draw_list_frame_scope()
        {
            if( active )
            {
                list.m_transform = list.m_frame_transform;
                list.m_frame = 0;
            }
        }
        draw_list_frame_scope( const draw_list_frame_scope& ) = delete;
        draw_list_frame_scope& operator=( const draw_list_frame_scope& ) = delete;
        draw_list& list;
        bool active = false;
    };

    corner_radii fit_radii( const corner_radii& r, const glm::vec2& size ) noexcept
    {
        const corner_radii clamped{ std::max( r.top_left, 0.0f ), std::max( r.top_right, 0.0f ), std::max( r.bottom_right, 0.0f ),
                                    std::max( r.bottom_left, 0.0f ) };
        float scale = 1.0f;
        const auto limit = [ &scale ]( float side, float sum ) {
            if( sum > side && sum > 0.0f )
            {
                scale = std::min( scale, std::max( side, 0.0f ) / sum );
            }
        };
        limit( size.x, clamped.top_left + clamped.top_right );
        limit( size.x, clamped.bottom_left + clamped.bottom_right );
        limit( size.y, clamped.top_left + clamped.bottom_left );
        limit( size.y, clamped.top_right + clamped.bottom_right );
        return { clamped.top_left * scale, clamped.top_right * scale, clamped.bottom_right * scale, clamped.bottom_left * scale };
    }

    draw_list::draw_list()
    {
        clear();
    }

    void draw_list::clear() noexcept
    {
        m_primitives.clear();
        m_clip_stack.clear();
        m_transform = {};
        m_transform_index = 0;
        m_transform_stack.clear();
        m_transforms.clear();
        m_transforms.push_back( { .axes = glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ), .offsets = glm::vec4( 0.0f ), .inverse = glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ) } );
        m_frame = 0;
        m_frame_transform = {};
        m_clips.clear();
        m_plot_columns.clear();
        m_borders.clear();
        m_borders.push_back( { .widths = glm::vec4( 0.0f ), .colors = glm::uvec4( 0u ) } );   // 0 番: 使わない(4 辺同じ枠線)
        m_culled = 0;
        m_atlas = nullptr;
        const glm::vec4 everything( -no_limit, -no_limit, no_limit, no_limit );
        m_clips.push_back( { .rect = everything, .radii = glm::vec4( 0.0f ), .bounds = everything, .transform = 0, .reserved0 = 0, .reserved1 = 0,
                             .reserved2 = 0 } );   // 0 番: 切り抜きなし
    }

    void draw_list::reserve( std::size_t primitive_count )
    {
        m_primitives.reserve( primitive_count );
    }

    rect draw_list::to_list( const rect& drawn ) const noexcept
    {
        return m_frame != 0 ? m_frame_transform.apply( drawn ) : drawn;
    }

    u32 draw_list::transform_index()
    {
        if( m_transform_index == 0 )
        {
            const transform_2d inv = m_transform.inverse();
            m_transform_index = static_cast<u32>( m_transforms.size() );
            m_transforms.push_back( { .axes = glm::vec4( m_transform.x_axis, m_transform.y_axis ),
                                      .offsets = glm::vec4( m_transform.offset, inv.offset ),
                                      .inverse = glm::vec4( inv.x_axis, inv.y_axis ) } );
        }
        return m_transform_index;
    }

    bool draw_list::visible( const rect& local ) const noexcept
    {
        const rect drawn = to_list( local );
        if( drawn.empty() ||
            ( !m_clip_stack.empty() && ( m_clip_stack.back().bounds.empty() || !m_clip_stack.back().bounds.overlaps( drawn ) ) ) )
        {
            ++m_culled;
            return false;
        }
        return true;
    }

    rect draw_list::clip_bounds() const noexcept
    {
        if( m_clip_stack.empty() )
        {
            return rect{ glm::vec2( -no_limit ), glm::vec2( no_limit ) };
        }
        // 回った変形の中なら、切り抜きの範囲を図形の座標へ戻して囲む
        return m_frame != 0 ? m_frame_transform.inverse().apply( m_clip_stack.back().bounds ) : m_clip_stack.back().bounds;
    }

    u32 draw_list::clip_for( const rect& local ) const noexcept
    {
        const u32 frame = m_frame << shader::ui_transform_shift;
        if( m_clip_stack.empty() || m_clip_stack.back().inner.contains( to_list( local ) ) )
        {
            return frame;
        }
        return m_clip_stack.back().index | frame;
    }

    void draw_list::push_transform( const transform_2d& t )
    {
        m_transform_stack.push_back( { m_transform, m_transform_index } );
        m_transform = m_transform.then( t );
        m_transform_index = 0;   // 回っていれば、使うときに表へ足す
    }

    void draw_list::pop_transform()
    {
        NE_ASSERT( !m_transform_stack.empty() );
        if( !m_transform_stack.empty() )
        {
            m_transform = m_transform_stack.back().transform;
            m_transform_index = m_transform_stack.back().index;
            m_transform_stack.pop_back();
        }
    }

    void draw_list::add_box( const rect& original_bounds, const box_style& original_style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        const bool transformed = !m_transform.identity();
        const rect bounds = transformed ? m_transform.apply( original_bounds ) : original_bounds;
        box_style transformed_style;
        if( transformed )
        {
            const float k = m_transform.length_scale();
            transformed_style = original_style;
            transformed_style.radius = original_style.radius.scaled( k );
            transformed_style.border = original_style.border.scaled( k );
        }
        const box_style& style = transformed ? transformed_style : original_style;
        const bool bordered = style.border.visible();
        const bool filled = style.gradient ? ( style.gradient->from.visible() || style.gradient->to.visible() ) : style.fill.visible();
        if( ( !filled && !bordered ) || !visible( bounds.expanded( 1.0f ) ) )
        {
            if( !filled && !bordered )
            {
                ++m_culled;   // 何も描かない
            }
            return;
        }

        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( bounds );
        p.radii = to_vec4( fit_radii( style.radius, bounds.size() ) );
        p.extra = glm::vec4( 0.0f );
        p.color = style.fill.packed();
        p.color2 = 0;
        p.texture = shader::invalid_index;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_box;
        set_border( p, style.border );

        if( style.gradient )
        {
            // CSS の linear-gradient: 角度の向きの線上で、四角の角を通る長さだけ色を変える
            const float angle = glm::radians( style.gradient->angle );
            const glm::vec2 direction( std::sin( angle ), -std::cos( angle ) );
            const float length = std::abs( bounds.width() * direction.x ) + std::abs( bounds.height() * direction.y );
            const glm::vec2 center = ( bounds.min + bounds.max ) * 0.5f;
            const glm::vec2 start = center - direction * ( length * 0.5f );
            const glm::vec2 end = center + direction * ( length * 0.5f );
            p.extra = glm::vec4( start, end );
            p.color = style.gradient->from.packed();
            p.color2 = style.gradient->to.packed();
            p.kind = shader::ui_kind_gradient;
        }
    }

    void draw_list::add_image( const rect& original_bounds, u32 texture, const image_style& original_style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        const bool transformed = !m_transform.identity();
        const rect bounds = transformed ? m_transform.apply( original_bounds ) : original_bounds;
        image_style transformed_style;
        if( transformed )
        {
            const float k = m_transform.length_scale();
            transformed_style = original_style;
            transformed_style.radius = original_style.radius.scaled( k );
            transformed_style.border = original_style.border.scaled( k );
        }
        const image_style& style = transformed ? transformed_style : original_style;
        if( texture == shader::invalid_index || !visible( bounds.expanded( 1.0f ) ) )
        {
            if( texture == shader::invalid_index )
            {
                ++m_culled;
            }
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( bounds );
        p.radii = to_vec4( fit_radii( style.radius, bounds.size() ) );
        p.extra = to_vec4( style.uv );
        p.color = style.tint.packed();
        p.color2 = 0;
        p.texture = texture;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_image;
        set_border( p, style.border );
    }

    void draw_list::set_border( shader::ui_primitive& p, const border_style& original )
    {
        const border_style b = visible_sides( original );
        p.reserved = 0;
        if( b.uniform() )
        {
            p.border_width = b.top.width;
            p.border_color = b.top.fill.packed();
            return;
        }
        p.border_width = 0.0f;
        p.border_color = 0;
        p.reserved = static_cast<u32>( m_borders.size() );
        m_borders.push_back( { .widths = glm::vec4( b.top.width, b.right.width, b.bottom.width, b.left.width ),
                               .colors = glm::uvec4( b.top.fill.packed(), b.right.fill.packed(), b.bottom.fill.packed(), b.left.fill.packed() ) } );
    }

    void draw_list::add_shadow( const rect& original_box, const shadow_style& original_style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        const bool transformed = !m_transform.identity();
        const rect box = transformed ? m_transform.apply( original_box ) : original_box;
        shadow_style transformed_style;
        if( transformed )
        {
            const float k = m_transform.length_scale();
            transformed_style = original_style;
            transformed_style.offset = m_transform.linear( original_style.offset );
            transformed_style.blur *= k;
            transformed_style.spread *= k;
            transformed_style.radius = original_style.radius.scaled( k );
        }
        const shadow_style& style = transformed ? transformed_style : original_style;
        const float sigma = std::max( style.blur, 0.0f ) * 0.5f;
        const rect shape = box.translated( style.offset ).expanded( style.spread );
        if( !style.shadow.visible() || shape.empty() || !visible( shape.expanded( std::ceil( 3.0f * sigma ) + 1.0f ) ) )
        {
            if( !style.shadow.visible() || shape.empty() )
            {
                ++m_culled;
            }
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( shape );
        p.radii = to_vec4( fit_radii( spread_radii( style.radius, style.spread ), shape.size() ) );
        p.extra = glm::vec4( 0.0f );
        p.color = style.shadow.packed();
        p.color2 = 0;
        p.border_color = 0;
        p.texture = shader::invalid_index;
        p.border_width = sigma;
        p.clip = clip_for( shape.expanded( std::ceil( 3.0f * sigma ) + 1.0f ) );
        p.kind = shader::ui_kind_shadow;
        p.reserved = 0;
    }

    void draw_list::add_text( const glm::vec2& position, const text_layout& text, const text_style& style )
    {
        add_text( position, text, std::span<const text_style>( &style, 1 ) );
    }

    // 字の影 → 縁取りと光彩 → 下線・取り消し線と字の塗りの順に、文字列すべてを描く(隣の字の縁取りが字の本体に重ならない)。
    // 字のスタイルは styles[ text_glyph::style ](範囲の外なら styles[ 0 ])
    namespace
    {
        // 範囲ごとのスタイル(番号が範囲の外なら 0 番の要素のスタイル)
        const text_style& style_of( std::span<const text_style> styles, u32 index ) noexcept
        {
            return index < styles.size() ? styles[ index ] : styles[ 0 ];
        }
    }

    // 影 → 縁取りと光彩(distance_field) → 下線・取り消し線 → 字 の順に足す
    void draw_list::add_text( const glm::vec2& position, const text_layout& text, std::span<const text_style> styles )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( ( text.glyphs().empty() && text.runs().empty() ) || !text.atlas() || styles.empty() )
        {
            return;
        }
        NE_ASSERT( !m_atlas || m_atlas == text.atlas() );
        m_atlas = text.atlas();

        bool any_shadow = false;
        bool any_effects = false;
        for( const text_style& s : styles )
        {
            any_shadow = any_shadow || s.shadow.visible();
            any_effects = any_effects || s.has_effects();
        }
        if( any_shadow )
        {
            add_text_decorations( text, styles, position, true );
            for( const text_glyph& g : text.glyphs() )
            {
                const text_style& s = style_of( styles, g.style );
                if( s.shadow.visible() )
                {
                    add_glyph( g, position + s.shadow_offset, s.shadow );
                }
            }
        }
        if( any_effects )
        {
            add_glyph_effects( text, styles, position );
        }
        add_text_decorations( text, styles, position, false );
        for( const text_glyph& g : text.glyphs() )
        {
            const text_style& s = style_of( styles, g.style );
            if( s.fill.visible() )
            {
                add_glyph( g, position, s.fill );
            }
        }
    }

    // 字の四角(字の表の絵を c で塗る。変形を掛ける)
    void draw_list::add_glyph( const text_glyph& g, const glm::vec2& origin, const color& c )
    {
        const rect bounds = m_transform.apply( g.bounds.translated( origin ) );
        if( !visible( bounds.expanded( 1.0f ) ) )
        {
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( bounds );
        p.radii = glm::vec4( 0.0f );
        p.extra = g.em;
        p.color = c.packed();
        p.color2 = 0;
        p.border_color = 0;
        p.texture = g.data;
        p.border_width = 0.0f;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_glyph;
        p.reserved = 0;
    }

    // 下線・取り消し線(太さは 1 ピクセルより細くしない。変形は add_box が掛ける)。shadow なら影の色と位置で
    void draw_list::add_text_decorations( const text_layout& text, std::span<const text_style> styles, const glm::vec2& origin, bool shadow )
    {
        for( const text_run& r : text.runs() )
        {
            const text_style& s = style_of( styles, r.style );
            if( !s.underline && !s.strikeout )
            {
                continue;
            }
            const color c = shadow ? s.shadow : ( s.decoration.visible() ? s.decoration : s.fill );
            if( !c.visible() )
            {
                continue;
            }
            const glm::vec2 offset = origin + ( shadow ? s.shadow_offset : glm::vec2( 0.0f ) );
            const auto line = [ & ]( float y, float thickness ) {
                const float half = std::max( thickness, 1.0f ) * 0.5f;
                add_box( rect{ glm::vec2( r.x0, y - half ), glm::vec2( r.x1, y + half ) }.translated( offset ), box_style{ .fill = c } );
            };
            if( s.underline )
            {
                line( r.underline, r.underline_thickness );
            }
            if( s.strikeout )
            {
                line( r.strikeout, r.strikeout_thickness );
            }
        }
    }

    // 縁取りと光彩(distance_field で並べた字だけ。太さは表が持つ外への距離まで)
    void draw_list::add_glyph_effects( const text_layout& text, std::span<const text_style> styles, const glm::vec2& position )
    {
        const float k = m_transform.length_scale();
        for( const text_glyph& g : text.glyphs() )
        {
            const text_style& s = style_of( styles, g.style );
            if( g.field == shader::invalid_index || !s.has_effects() )
            {
                continue;   // distance_field で並べていない
            }
            const rect bounds = m_transform.apply( g.field_bounds.translated( position ) );
            if( !visible( bounds.expanded( 1.0f ) ) )
            {
                continue;
            }
            const color outline = s.outline_width > 0.0f ? s.outline : color::transparent();
            const color glow = s.glow_radius > 0.0f ? s.glow : color::transparent();
            const u32 width = g.field_size & 0xFFFF;
            const float pixels_per_texel = bounds.width() / static_cast<float>( std::max( width, 1u ) );
            const float reach = pixels_per_texel * static_cast<float>( distance_field_spread );   // 表が持つ外への距離
            const float outline_width = std::clamp( s.outline_width * k, 0.0f, reach );
            const float glow_radius = std::clamp( s.glow_radius * k, 0.0f, reach - outline_width );
            shader::ui_primitive& p = m_primitives.emplace_back();
            p.rect = to_vec4( bounds );
            p.radii = glm::vec4( glow_radius, pixels_per_texel, 0.0f, 0.0f );
            p.extra = glm::vec4( 0.0f );
            p.color = outline.packed();
            p.color2 = g.field_size;
            p.border_color = glow.packed();
            p.texture = g.field;
            p.border_width = outline_width;
            p.clip = clip_for( bounds.expanded( 1.0f ) );
            p.kind = shader::ui_kind_glyph_effect;
            p.reserved = 0;
        }
    }

    // --- 線とグラフ ---

    namespace
    {
        // 1 ピクセルより細い線は、1 ピクセルの太さで薄くする(細すぎると覆う割合が足りず、途切れて見える)
        std::pair<float, color> visible_width( float width, color c ) noexcept
        {
            if( width < 1.0f )
            {
                return { 0.5f, c.with_alpha( std::max( width, 0.0f ) ) };
            }
            return { width * 0.5f, c };
        }

        // サンプルの並び(add_plot の Source)
        struct span_samples
        {
            std::span<const float> samples;

            std::size_t size() const noexcept { return samples.size(); }
            float operator[]( std::size_t i ) const noexcept { return samples[ i ]; }
            value_range range( std::size_t begin, std::size_t end ) const noexcept
            {
                const auto [ lo, hi ] = std::minmax_element( samples.begin() + static_cast<std::ptrdiff_t>( begin ),
                                                             samples.begin() + static_cast<std::ptrdiff_t>( end ) );
                return { *lo, *hi };
            }
        };
    }

    void draw_list::push_line( const glm::vec2& from, const glm::vec2& to, const stroke_piece& piece )
    {
        const float half_width = piece.half_width;
        const rect drawn = rect{ glm::min( from, to ), glm::max( from, to ) }.expanded( half_width + 1.0f );
        if( !visible( drawn ) )
        {
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( rect{ glm::min( from, to ), glm::max( from, to ) }.expanded( half_width ) );
        const bool dashed = piece.gap > 0.0f;
        p.radii = glm::vec4( static_cast<float>( piece.start_cap ), static_cast<float>( piece.end_cap ), dashed ? std::max( piece.dash, 0.0f ) : 0.0f,
                             dashed ? piece.gap : 0.0f );
        p.extra = glm::vec4( from, to );
        p.color = piece.start.packed();
        p.color2 = std::bit_cast<u32>( piece.phase );
        p.border_color = 0;
        p.texture = shader::invalid_index;
        p.border_width = half_width;
        p.clip = clip_for( drawn );
        p.kind = shader::ui_kind_line;
        p.reserved = 0;
    }

    void draw_list::add_line( const glm::vec2& from, const glm::vec2& to, const line_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( !m_transform.identity() )
        {
            const float k = m_transform.length_scale();
            line_style s = style;
            s.width *= k;
            s.dash *= k;
            s.gap *= k;
            s.dash_offset *= k;
            const glm::vec2 a = m_transform.apply( from );
            const glm::vec2 b = m_transform.apply( to );
            draw_list_identity_scope identity( m_transform );
            add_line( a, b, s );
            return;
        }
        const auto [ half_width, stroke ] = visible_width( style.width, style.stroke );
        if( style.width <= 0.0f || !stroke.visible() )
        {
            ++m_culled;
            return;
        }
        push_line( from, to,
                   { .half_width = half_width,
                     .start = stroke,
                     .end = stroke,
                     .start_cap = static_cast<u32>( style.cap ),
                     .end_cap = static_cast<u32>( style.cap ),
                     .dash = style.dash,
                     .gap = style.gap,
                     .phase = style.dash_offset } );
    }

    void draw_list::add_polyline( std::span<const glm::vec2> points, const line_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( !m_transform.identity() )
        {
            const float k = m_transform.length_scale();
            line_style s = style;
            s.width *= k;
            s.dash *= k;
            s.gap *= k;
            s.dash_offset *= k;
            m_points.clear();
            for( const glm::vec2& p : points )
            {
                m_points.push_back( m_transform.apply( p ) );
            }
            draw_list_identity_scope identity( m_transform );
            add_polyline( m_points, s );
            return;
        }
        const auto [ half_width, stroke ] = visible_width( style.width, style.stroke );
        if( points.size() < 2 || style.width <= 0.0f || !stroke.visible() )
        {
            ++m_culled;
            return;
        }
        // つなぎ目は、後の線分の始点の半円で埋める(前の線分の終点は切る。重なりを少なくする)
        // 点線なら、つなぎ目は前の線分と同じ端の形にする(半円で埋めると隙間の所に点ができる)
        const bool dashed = style.gap > 0.0f;
        const line_cap joint = dashed ? style.cap : line_cap::round;
        const std::size_t last = points.size() - 2;
        float phase = style.dash_offset;   // 模様の位置は線分をまたいで続ける
        for( std::size_t i = 0; i <= last; ++i )
        {
            const float length = glm::length( points[ i + 1 ] - points[ i ] );
            if( points[ i ] == points[ i + 1 ] && i != 0 && i != last )
            {
                continue;
            }
            push_line( points[ i ], points[ i + 1 ],
                       { .half_width = half_width,
                         .start = stroke,
                         .end = stroke,
                         .start_cap = static_cast<u32>( i == 0 ? style.cap : joint ),
                         .end_cap = static_cast<u32>( i == last ? style.cap : ( dashed ? style.cap : line_cap::butt ) ),
                         .dash = style.dash,
                         .gap = style.gap,
                         .phase = phase } );
            phase += length;
        }
    }

    void draw_list::push_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const stroke_piece& piece, float length )
    {
        // 曲線は制御点の三角形の中にある。square の端は太さの半分だけ延びる
        const float half_width = piece.half_width;
        const bool square = piece.start_cap == shader::ui_cap_square || piece.end_cap == shader::ui_cap_square;
        const float reach = half_width * ( square ? 2.0f : 1.0f );
        const rect hull{ glm::min( glm::min( p0, p1 ), p2 ), glm::max( glm::max( p0, p1 ), p2 ) };
        const rect drawn = hull.expanded( reach + 1.0f );
        if( !visible( drawn ) )
        {
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( hull.expanded( reach ) );
        const bool dashed = piece.gap > 0.0f;
        p.radii = glm::vec4( p1, dashed ? std::max( piece.dash, 0.0f ) : 0.0f, dashed ? piece.gap : 0.0f );
        p.extra = glm::vec4( p0, p2 );
        p.color = piece.start.packed();
        p.color2 = std::bit_cast<u32>( piece.phase );
        p.border_color = piece.end.packed();
        p.texture = piece.start_cap | ( piece.end_cap << 8 ) | ( static_cast<u32>( piece.dash_cap ) << 16 );
        p.border_width = half_width;
        p.clip = clip_for( drawn );
        p.kind = shader::ui_kind_bezier;
        p.reserved = std::bit_cast<u32>( length );
    }

    void draw_list::add_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const bezier_style& style )
    {
        // 2次曲線は3次曲線で正確に書ける(制御点を 2/3 の所に)
        add_bezier( p0, p0 + ( p1 - p0 ) * ( 2.0f / 3.0f ), p2 + ( p1 - p2 ) * ( 2.0f / 3.0f ), p2, style );
    }

    void draw_list::add_bezier( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, const bezier_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( !m_transform.identity() )
        {
            // 変形は拡大・縮小と移動なので、制御点に掛ければ曲線にも正しく掛かる
            const float k = m_transform.length_scale();
            bezier_style s = style;
            s.width *= k;
            s.dash *= k;
            s.gap *= k;
            s.dash_offset *= k;
            const glm::vec2 a = m_transform.apply( p0 );
            const glm::vec2 b = m_transform.apply( p1 );
            const glm::vec2 c = m_transform.apply( p2 );
            const glm::vec2 d = m_transform.apply( p3 );
            draw_list_identity_scope identity( m_transform );
            add_bezier( a, b, c, d, s );
            return;
        }
        const auto [ half_width, stroke ] = visible_width( style.width, style.stroke );
        const color stroke_end = style.stroke_end ? visible_width( style.width, *style.stroke_end ).second : stroke;
        if( style.width <= 0.0f || ( !stroke.visible() && !stroke_end.visible() ) )
        {
            ++m_culled;
            return;
        }
        const cubic_bezier curve{ p0, p1, p2, p3 };
        if( !visible( curve.bounds().expanded( half_width * 2.0f + 1.0f ) ) )
        {
            return;   // 曲線全体が切り抜きの外(数は visible() が数える)
        }
        constexpr u32 max_pieces = 32;
        std::array<quadratic_bezier, max_pieces> pieces;
        const u32 count = quadratic_count( curve, style.tolerance, max_pieces );
        to_quadratics( curve, count, pieces );
        float phase = style.dash_offset;   // 模様の位置は2次曲線をまたいで続ける
        for( u32 i = 0; i < count; ++i )
        {
            const quadratic_bezier& q = pieces[ i ];
            const float length = q.length();
            const float t0 = static_cast<float>( i ) / static_cast<float>( count );
            const float t1 = static_cast<float>( i + 1 ) / static_cast<float>( count );
            // つなぎ目はピクセルを分け合う(ui_cap_joint。すき間も重なりもできない)
            push_quadratic( q.p0, q.p1, q.p2,
                            { .half_width = half_width,
                              .start = mix( stroke, stroke_end, t0 ),
                              .end = mix( stroke, stroke_end, t1 ),
                              .start_cap = i == 0 ? static_cast<u32>( style.cap ) : shader::ui_cap_joint,
                              .end_cap = i + 1 == count ? static_cast<u32>( style.cap ) : shader::ui_cap_joint,
                              .dash_cap = style.cap,
                              .dash = style.dash,
                              .gap = style.gap,
                              .phase = phase },
                            length );
            phase += length;
        }
    }

    void draw_list::add_plot( const rect& bounds, std::span<const float> samples, const plot_style& style )
    {
        add_plot_transformed( bounds, span_samples{ samples }, style );
    }

    void draw_list::add_plot( const rect& bounds, const waveform_summary& samples, const plot_style& style )
    {
        add_plot_transformed( bounds, samples, style );
    }

    template <class Source>
    void draw_list::add_plot_transformed( const rect& bounds, const Source& source, const plot_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( !m_transform.identity() )
        {
            // 変形した四角の物理ピクセルの列で表を作る(線の太さだけ倍率を掛ける)
            plot_style s = style;
            s.line_width *= m_transform.length_scale();
            const rect b = m_transform.apply( bounds );
            draw_list_identity_scope identity( m_transform );
            add_plot_impl( b, source, s );
            return;
        }
        add_plot_impl( bounds, source, style );
    }

    namespace
    {
        // 折れ線の座標の対応: サンプルの位置 s(x) = first + (x - 左端) / x_per_sample、値から y
        template <class Source>
        struct plot_mapping
        {
            const rect& bounds;
            const Source& source;
            const plot_style& style;
            std::size_t count;          // サンプルの数
            double x_per_sample;
            float value_scale;
            float pad;                  // 線の太さの分だけ外まで描く

            double sample_at( double x ) const { return style.first + ( x - static_cast<double>( bounds.min.x ) ) / x_per_sample; }
            double last_sample() const { return static_cast<double>( count - 1 ); }
            float value_at( double s ) const
            {
                const double c = std::clamp( s, 0.0, last_sample() );
                const std::size_t i = static_cast<std::size_t>( c );
                const std::size_t j = std::min( i + 1, count - 1 );
                const float t = static_cast<float>( c - static_cast<double>( i ) );
                return source[ i ] + ( source[ j ] - source[ i ] ) * t;
            }
            float y_of( float v ) const
            {
                return std::clamp( bounds.max.y - ( v - style.min_value ) * value_scale, bounds.min.y - pad, bounds.max.y + pad );
            }
            glm::vec2 point( double s, float v ) const
            {
                return glm::vec2( static_cast<float>( static_cast<double>( bounds.min.x ) + ( s - style.first ) * x_per_sample ), y_of( v ) );
            }
        };
    }

    template <class Source>
    void draw_list::add_plot_impl( const rect& bounds, const Source& source, const plot_style& style )
    {
        const std::size_t n = source.size();
        const bool has_line = style.line_width > 0.0f && style.line.visible();
        const bool has_fill = style.fill.visible();
        if( n == 0 || bounds.empty() || style.max_value == style.min_value || ( !has_line && !has_fill ) )
        {
            ++m_culled;
            return;
        }
        auto [ half_width, line_color ] = visible_width( style.line_width, style.line );
        if( !has_line )
        {
            half_width = 0.0f;
            line_color = color::transparent();
        }
        half_width = std::min( half_width, static_cast<float>( shader::ui_plot_max_reach ) );
        const float pad = std::ceil( half_width ) + 1.0f;
        if( !visible( bounds.expanded( pad ) ) )
        {
            return;
        }

        const double count = style.count > 0.0 ? style.count : static_cast<double>( n );
        const plot_mapping<Source> map{ .bounds = bounds,
                                        .source = source,
                                        .style = style,
                                        .count = n,
                                        .x_per_sample = static_cast<double>( bounds.width() ) / std::max( count - 1.0, 1e-9 ),
                                        .value_scale = bounds.height() / ( style.max_value - style.min_value ),
                                        .pad = pad };

        // 見えている列(切り抜きの外でも、線の太さの分は隣の列が効く)
        const rect clip = clip_bounds();
        const float xa = std::max( bounds.min.x, clip.min.x - pad );
        const float xb = std::min( bounds.max.x, clip.max.x + pad );
        if( xa >= xb )
        {
            ++m_culled;
            return;
        }
        const double sa = std::max( map.sample_at( xa ), 0.0 );
        const double sb = std::min( map.sample_at( xb ), map.last_sample() );
        const float column_begin = std::floor( xa );
        const u32 columns = static_cast<u32>( std::ceil( xb ) - column_begin );

        // サンプルが列より十分に少なければ折れ線、多ければ列ごとの最小と最大
        const bool lines = style.mode == plot_mode::lines ||
                           ( style.mode == plot_mode::automatic && !has_fill && ( sb - sa ) * 4.0 < static_cast<double>( columns ) );
        if( !lines )
        {
            add_plot_columns( map, column_begin, columns, half_width, line_color );
        }
        else if( has_line && sa < sb )
        {
            add_plot_lines( map, sa, sb );
        }
        else
        {
            ++m_culled;
        }
    }

    // 見えている範囲の点を結ぶ(両端は範囲の端で切る)
    template <class Mapping>
    void draw_list::add_plot_lines( const Mapping& map, double first, double last )
    {
        std::vector<glm::vec2> points;
        points.reserve( static_cast<std::size_t>( last - first ) + 3 );
        points.push_back( map.point( first, map.value_at( first ) ) );
        for( std::size_t i = static_cast<std::size_t>( std::floor( first ) ) + 1; static_cast<double>( i ) < last; ++i )
        {
            points.push_back( map.point( static_cast<double>( i ), map.source[ i ] ) );
        }
        points.push_back( map.point( last, map.value_at( last ) ) );
        add_polyline( points, { .stroke = map.style.line, .width = map.style.line_width, .cap = line_cap::butt } );   // 点線にはしない
    }

    // 列ごとに、その列の中の折れ線の最小と最大(両端は補間した値、間はサンプルそのもの)と、両端の値を並べ、シェーダーで塗る
    template <class Mapping>
    void draw_list::add_plot_columns( const Mapping& map, float column_begin, u32 columns, float half_width, color line_color )
    {
        const rect& bounds = map.bounds;
        const u32 first_column = static_cast<u32>( m_plot_columns.size() );
        m_plot_columns.reserve( m_plot_columns.size() + columns );
        for( u32 c = 0; c < columns; ++c )
        {
            const double x0 = std::max( static_cast<double>( column_begin ) + c, static_cast<double>( bounds.min.x ) );
            const double x1 = std::min( static_cast<double>( column_begin ) + c + 1.0, static_cast<double>( bounds.max.x ) );
            const double sa = std::max( map.sample_at( x0 ), 0.0 );
            const double sb = std::min( map.sample_at( x1 ), map.last_sample() );
            if( x0 >= x1 || sa > sb )
            {
                m_plot_columns.emplace_back( 1.0f, -1.0f, 0.0f, 0.0f );   // 空(上端 > 下端)
                continue;
            }
            const float va = map.value_at( sa );
            const float vb = map.value_at( sb );
            value_range r{ std::min( va, vb ), std::max( va, vb ) };
            const std::size_t ia = static_cast<std::size_t>( std::floor( sa ) ) + 1;
            const std::size_t ib = static_cast<std::size_t>( std::ceil( sb ) );
            if( ia < ib )
            {
                const value_range inner = map.source.range( ia, ib );
                r.min = std::min( r.min, inner.min );
                r.max = std::max( r.max, inner.max );
            }
            const float top = map.y_of( r.max );
            const float bottom = map.y_of( r.min );
            m_plot_columns.emplace_back( std::min( top, bottom ), std::max( top, bottom ), map.y_of( va ), map.y_of( vb ) );
        }

        const float reach = std::ceil( half_width );
        const rect drawn{ glm::vec2( column_begin - reach, bounds.min.y - map.pad ),
                          glm::vec2( column_begin + static_cast<float>( columns ) + reach, bounds.max.y + map.pad ) };
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( drawn );
        p.radii = glm::vec4( reach, 0.0f, 0.0f, 0.0f );
        p.extra = glm::vec4( column_begin, std::clamp( map.y_of( map.style.baseline ), bounds.min.y, bounds.max.y ), 0.0f, 0.0f );
        p.color = line_color.packed();
        p.color2 = columns;
        p.border_color = map.style.fill.packed();
        p.texture = first_column;
        p.border_width = half_width;
        p.clip = clip_for( drawn.expanded( 1.0f ) );
        p.kind = shader::ui_kind_plot;
        p.reserved = 0;
    }

    void draw_list::push_clip( const rect& original_bounds, const corner_radii& original_radius )
    {
        if( !m_transform.axis_aligned() )
        {
            // 回った切り抜き: 角丸の四角は自分の座標のまま変形の番号を付け、bounds は移して囲んだ四角と外側の重なり。
            // 角が回っているので、切り抜かなくてよい内側(inner)は持たない
            const rect outer = m_clip_stack.empty() ? rect{ glm::vec2( -no_limit ), glm::vec2( no_limit ) } : m_clip_stack.back().bounds;
            rect hard = m_transform.apply( original_bounds ).intersection( outer );
            if( hard.empty() )
            {
                hard = { hard.min, hard.min };
            }
            const u32 index = static_cast<u32>( m_clips.size() );
            m_clips.push_back( { .rect = to_vec4( original_bounds ), .radii = to_vec4( fit_radii( original_radius, original_bounds.size() ) ),
                                 .bounds = to_vec4( hard ), .transform = transform_index(), .reserved0 = 0, .reserved1 = 0, .reserved2 = 0 } );
            m_clip_stack.push_back( { .index = index, .bounds = hard, .inner = { hard.min, hard.min } } );
            return;
        }
        const rect bounds = m_transform.apply( original_bounds );
        const corner_radii radius = original_radius.scaled( m_transform.length_scale() );
        const rect outer = m_clip_stack.empty() ? rect{ glm::vec2( -no_limit ), glm::vec2( no_limit ) } : m_clip_stack.back().bounds;
        rect hard = bounds.intersection( outer );
        if( hard.empty() )
        {
            hard = { hard.min, hard.min };   // 何も描かれない(以後の命令はすべて省く)
        }
        const corner_radii fitted = fit_radii( radius, bounds.size() );
        const u32 index = static_cast<u32>( m_clips.size() );
        m_clips.push_back( { .rect = to_vec4( bounds ), .radii = to_vec4( fitted ), .bounds = to_vec4( hard ), .transform = 0, .reserved0 = 0,
                             .reserved1 = 0, .reserved2 = 0 } );
        rect inner = hard.intersection( bounds.expanded( -max_radius( fitted ) ) );
        if( inner.empty() )
        {
            inner = { inner.min, inner.min };
        }
        m_clip_stack.push_back( { .index = index, .bounds = hard, .inner = inner } );
    }

    void draw_list::pop_clip()
    {
        NE_ASSERT( !m_clip_stack.empty() );
        if( !m_clip_stack.empty() )
        {
            m_clip_stack.pop_back();
        }
    }

    // --- 命令のコピー ---

    draw_list::marker draw_list::mark() const noexcept
    {
        return { .primitives = static_cast<u32>( m_primitives.size() ),
                 .clips = static_cast<u32>( m_clips.size() ),
                 .borders = static_cast<u32>( m_borders.size() ),
                 .transforms = static_cast<u32>( m_transforms.size() ),
                 .plot_columns = static_cast<u32>( m_plot_columns.size() ),
                 .culled = m_culled,
                 .entry_clip = m_clip_stack.empty() ? 0u : m_clip_stack.back().index };
    }

    draw_list::replay_state draw_list::current_replay_state() const noexcept
    {
        if( m_clip_stack.empty() )
        {
            return {};
        }
        return { .clipped = true, .bounds = m_clip_stack.back().bounds, .inner = m_clip_stack.back().inner };
    }

    void draw_list::replay( const draw_list& source, const marker& from, const marker& to )
    {
        NE_ASSERT( can_replay() );
        NE_ASSERT( !m_atlas || !source.m_atlas || m_atlas == source.m_atlas );
        if( !m_atlas )
        {
            m_atlas = source.m_atlas;
        }
        m_culled += to.culled - from.culled;
        const marker here = mark();
        // 区間の中の切り抜き・変形・枠線・グラフの列は区間の中で足したもの(区間の外の切り抜きは入るときのものだけ)
        const u32 clip_base = here.clips;
        const u32 transform_base = here.transforms;
        const u32 border_base = here.borders;
        const u32 plot_base = here.plot_columns;
        const auto copy_range = []( auto& out, const auto& in, u32 first, u32 last ) { out.insert( out.end(), in.begin() + first, in.begin() + last ); };
        copy_range( m_clips, source.m_clips, from.clips, to.clips );
        copy_range( m_transforms, source.m_transforms, from.transforms, to.transforms );
        copy_range( m_borders, source.m_borders, from.borders, to.borders );
        copy_range( m_plot_columns, source.m_plot_columns, from.plot_columns, to.plot_columns );
        copy_range( m_primitives, source.m_primitives, from.primitives, to.primitives );
        if( clip_base == from.clips && transform_base == from.transforms && border_base == from.borders && plot_base == from.plot_columns &&
            here.entry_clip == from.entry_clip )
        {
            return;   // 番号がすべて同じ(コピーしたままでよい)
        }
        const auto transform_of = [ & ]( u32 t ) { return t == 0 ? 0u : t - from.transforms + transform_base; };
        const auto clip_of = [ & ]( u32 c ) {
            if( c == 0 )
            {
                return 0u;
            }
            return c < from.clips ? here.entry_clip : c - from.clips + clip_base;   // 区間の前の切り抜きは入るときのものだけ
        };
        for( auto it = m_clips.begin() + clip_base; it != m_clips.end(); ++it )
        {
            it->transform = transform_of( it->transform );
        }
        for( auto it = m_primitives.begin() + here.primitives; it != m_primitives.end(); ++it )
        {
            shader::ui_primitive& p = *it;
            p.clip = clip_of( p.clip & shader::ui_clip_mask ) | ( transform_of( p.clip >> shader::ui_transform_shift ) << shader::ui_transform_shift );
            if( ( p.kind == shader::ui_kind_box || p.kind == shader::ui_kind_gradient || p.kind == shader::ui_kind_image ) && p.reserved != 0 )
            {
                p.reserved = p.reserved - from.borders + border_base;
            }
            else if( p.kind == shader::ui_kind_plot )
            {
                p.texture = p.texture - from.plot_columns + plot_base;
            }
        }
    }

    u64 draw_list::content_hash() const noexcept
    {
        fnv1a64 h;
        h.update( hash_bytes( std::as_bytes( std::span( m_primitives ) ) ) );
        h.update( hash_bytes( std::as_bytes( std::span( m_clips ) ) ) );
        h.update( hash_bytes( std::as_bytes( std::span( m_transforms ) ) ) );
        h.update( hash_bytes( std::as_bytes( std::span( m_plot_columns ) ) ) );
        h.update( hash_bytes( std::as_bytes( std::span( m_borders ) ) ) );
        return h.value();
    }
}
