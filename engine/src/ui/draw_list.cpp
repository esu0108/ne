#include "ne/ui/draw_list.h"

#include "ne/core/assert.h"
#include "ne/core/hash.h"
#include "ne/interop/ui_gradient.h"
#include "ne/interop/ui_shapes.h"
#include "ne/ui/bezier.h"
#include "ne/ui/plot.h"
#include "ne/ui/text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace ne::ui
{
    // このファイルの決まり
    // - 図形は m_primitives.emplace_back() で足し(すべて 0 で始まる)、使う値だけを書く
    // - 今の変形は、スタイルの scaled() と transformed() で掛ける。スタイルにピクセルの項目を足したら scaled() にも足す
    // - 表を増やすときは draw_table・table_refs()、図形が指す番号の付け直し(ui_shift_tables())、シェーダーへ渡す位置(ui_constants)に足す

    namespace
    {
        constexpr float no_limit = std::numeric_limits<float>::max() * 0.25f;   // 切り抜きなしの範囲(足しても溢れない大きさ)

        glm::vec4 to_vec4( const rect& r ) noexcept { return { r.min.x, r.min.y, r.max.x, r.max.y }; }
        glm::vec4 to_vec4( const corner_radii& r ) noexcept { return { r.top_left, r.top_right, r.bottom_right, r.bottom_left }; }

        float max_radius( const corner_radii& r ) noexcept
        {
            return std::max( { r.top_left, r.top_right, r.bottom_right, r.bottom_left } );
        }

        rect to_rect( const glm::vec4& r ) noexcept
        {
            return { glm::vec2( r ), glm::vec2( r.z, r.w ) };
        }

        // 外側の影を描く範囲(影の形と、ぼかしの広がり)
        rect drawn_shadow( const shader::ui_shadow& s ) noexcept
        {
            return to_rect( shader::ui_shape_of( s, false ).rect ).expanded( shader::ui_shadow_reach( s ) );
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

    // 今の変形(軸に沿ったもの)があれば外して add( 変形 ) を呼び、true を返す。add は変形を掛けた値で同じ関数を呼び直す
    template <class Add>
    bool draw_list::transformed( Add&& add )
    {
        if( m_transform.identity() )
        {
            return false;
        }
        const draw_list_identity_scope scope( m_transform );
        add( scope.saved );
        return true;
    }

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
        std::apply( []( auto&... t ) { ( t.clear(), ... ); }, table_refs() );
        m_clip_stack.clear();
        m_transform = {};
        m_transform_index = 0;
        m_transform_stack.clear();
        m_transforms.push_back( { .axes = glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ), .offsets = glm::vec4( 0.0f ), .inverse = glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ) } );
        m_frame = 0;
        m_frame_transform = {};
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

    rect draw_list::bounds_of( const shader::ui_primitive& p ) const noexcept
    {
        rect r = p.kind == shader::ui_kind_shadow ? drawn_shadow( shader::ui_shadow_of( p ) ) : to_rect( p.rect );
        if( const u32 index = p.clip >> shader::ui_transform_shift )
        {
            const shader::ui_transform& t = m_transforms[ index ];
            r = transform_2d{ glm::vec2( t.axes ), glm::vec2( t.axes.z, t.axes.w ), glm::vec2( t.offsets ) }.apply( r );
        }
        const glm::vec4& clip = m_clips[ p.clip & shader::ui_clip_mask ].bounds;
        return r.intersection( { glm::vec2( clip ), glm::vec2( clip.z, clip.w ) } );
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

    // --- グラデーション ---

    gradient_style gradient_style::linear( color from, color to, float angle )
    {
        gradient_style g;
        g.stops = { { .fill = from, .position = {} }, { .fill = to, .position = {} } };
        g.angle = angle;
        return g;
    }

    gradient_style gradient_style::radial( color from, color to )
    {
        gradient_style g = linear( from, to );
        g.kind = shape::radial;
        return g;
    }

    bool gradient_style::visible() const noexcept
    {
        return std::ranges::any_of( stops, []( const gradient_stop& s ) { return s.fill.visible(); } );
    }

    gradient_style gradient_style::scaled( float k ) const
    {
        const auto scale = [ k ]( offset_length& v ) { v.pixels *= k; };
        gradient_style g = *this;
        for( gradient_stop& s : g.stops )
        {
            if( s.position )
            {
                scale( *s.position );
            }
        }
        for( offset_2d* v : { &g.center, &g.radius } )
        {
            scale( v->x );
            scale( v->y );
        }
        return g;
    }

    gradient_style gradient_style::with_alpha( float alpha ) const
    {
        gradient_style g = *this;
        for( gradient_stop& s : g.stops )
        {
            s.fill = s.fill.with_alpha( alpha );
        }
        return g;
    }

    namespace
    {
        // シェーダーに渡す形(gradient::parameter() の geometry)と、100% に当たる長さ(ピクセル。色の位置のピクセルの基準)
        struct gradient_geometry
        {
            glm::vec4 values = glm::vec4( 0.0f );
            float length = 0.0f;
        };

        // CSS の linear-gradient: 角度の向きの線上で、四角の角を通る長さだけ色を変える
        gradient_geometry linear_geometry( const rect& bounds, const gradient_style& g )
        {
            const float angle = glm::radians( g.angle );
            glm::vec2 direction( std::sin( angle ), -std::cos( angle ) );
            if( g.corner != glm::vec2( 0.0f ) && !bounds.empty() )
            {
                direction = glm::normalize( glm::sign( g.corner ) * glm::vec2( bounds.height(), bounds.width() ) );
            }
            const float length = std::abs( bounds.width() * direction.x ) + std::abs( bounds.height() * direction.y );
            const glm::vec2 center = ( bounds.min + bounds.max ) * 0.5f;
            return { glm::vec4( center - direction * ( length * 0.5f ), center + direction * ( length * 0.5f ) ), length };
        }

        glm::vec2 radial_radius( const rect& bounds, const gradient_style& g, glm::vec2 center )
        {
            using extent = gradient_style::extent;
            if( g.size == extent::lengths )
            {
                const glm::vec2 r = g.radius.resolve( bounds.size(), 1.0f );
                return g.circle ? glm::vec2( r.x ) : r;
            }
            const bool closest = g.size == extent::closest_side || g.size == extent::closest_corner;
            const bool to_corner = g.size == extent::closest_corner || g.size == extent::farthest_corner;
            const glm::vec2 low = glm::abs( center - bounds.min );
            const glm::vec2 high = glm::abs( bounds.max - center );
            const glm::vec2 sides = closest ? glm::min( low, high ) : glm::max( low, high );
            if( g.circle )
            {
                return glm::vec2( to_corner ? glm::length( sides ) : closest ? std::min( sides.x, sides.y ) : std::max( sides.x, sides.y ) );
            }
            // 楕円は、角までなら辺までの楕円と同じ比で角を通るもの(√2 倍)
            return to_corner ? sides * std::sqrt( 2.0f ) : sides;
        }

        gradient_geometry geometry_of( const rect& bounds, const gradient_style& g )
        {
            if( g.kind == gradient_style::shape::linear )
            {
                return linear_geometry( bounds, g );
            }
            const glm::vec2 center = bounds.min + g.center.resolve( bounds.size(), 1.0f );
            if( g.kind == gradient_style::shape::conic )
            {
                const float turns = g.angle / 360.0f;
                return { glm::vec4( center, turns - std::floor( turns ), 0.0f ), 0.0f };
            }
            const glm::vec2 radius = glm::max( radial_radius( bounds, g, center ), glm::vec2( 1e-3f ) );   // 大きさ 0 は最後の色だけになる(CSS と同じ)
            return { glm::vec4( center, radius ), radius.x };
        }

        // 色の位置を決める(gradient_stop の説明)
        void resolve_stops( std::span<const gradient_stop> stops, float length, std::vector<shader::ui_gradient_stop>& out )
        {
            const std::size_t first = out.size();
            constexpr float unknown = std::numeric_limits<float>::quiet_NaN();
            float reached = -std::numeric_limits<float>::infinity();
            for( std::size_t i = 0; i < stops.size(); ++i )
            {
                float position = unknown;
                if( const std::optional<offset_length>& p = stops[ i ].position )
                {
                    position = p->ratio * 0.01f + ( length > 0.0f ? p->pixels / length : 0.0f );
                }
                else if( i == 0 || i + 1 == stops.size() )
                {
                    position = i == 0 ? 0.0f : 1.0f;
                }
                if( !std::isnan( position ) )
                {
                    reached = std::max( reached, position );
                    position = reached;
                }
                out.push_back( { .color = stops[ i ].fill.packed(), .position = position } );
            }
            // 位置の無い並びを、前後の位置の間で等しく分ける
            const std::span<shader::ui_gradient_stop> made = std::span( out ).subspan( first );
            for( std::size_t i = 1; i < made.size(); ++i )
            {
                if( !std::isnan( made[ i ].position ) )
                {
                    continue;
                }
                std::size_t end = i;
                while( std::isnan( made[ end ].position ) )
                {
                    ++end;   // 最後の位置は決まっている
                }
                const float before = made[ i - 1 ].position;
                const float gap = ( made[ end ].position - before ) / static_cast<float>( end - i + 1 );
                for( std::size_t k = i; k < end; ++k )
                {
                    made[ k ].position = before + gap * static_cast<float>( k - i + 1 );
                }
                i = end;
            }
        }
    }

    void draw_list::set_gradient( shader::ui_primitive& p, const rect& bounds, const gradient_style& gradient )
    {
        if( gradient.stops.size() < 2 )
        {
            p.color = gradient.stops.empty() ? 0u : gradient.stops[ 0 ].fill.packed();   // 単色
            return;
        }
        const gradient_geometry geometry = geometry_of( bounds, gradient );
        const u32 first = static_cast<u32>( m_gradient_stops.size() );
        const std::size_t count = std::min<std::size_t>( gradient.stops.size(), shader::ui_gradient_count_mask );
        resolve_stops( std::span( gradient.stops ).first( count ), geometry.length, m_gradient_stops );
        // 始まりと終わりが同じ位置なら繰り返せない
        const bool repeats = gradient.repeating && m_gradient_stops.back().position - m_gradient_stops[ first ].position > 1e-5f;
        p.extra = geometry.values;
        p.color = 0;
        p.color2 = static_cast<u32>( count ) | ( static_cast<u32>( gradient.kind ) << shader::ui_gradient_shape_shift ) | ( repeats ? shader::ui_gradient_repeats : 0u );
        p.texture = first;
        p.kind = shader::ui_kind_gradient;
    }

    static_assert( static_cast<u32>( gradient_style::shape::linear ) == shader::gradient::shape_linear &&
                   static_cast<u32>( gradient_style::shape::radial ) == shader::gradient::shape_radial &&
                   static_cast<u32>( gradient_style::shape::conic ) == shader::gradient::shape_conic );

    void draw_list::add_box( const rect& bounds, const box_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) { add_box( t.apply( bounds ), style.scaled( t.length_scale() ) ); } ) )
        {
            return;
        }
        const bool bordered = style.border.visible();
        const bool filled = style.gradient ? style.gradient->visible() : style.fill.visible();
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
        p.color = style.fill.packed();
        p.texture = shader::invalid_index;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_box;
        set_border( p, style.border );

        if( style.gradient )
        {
            set_gradient( p, bounds, *style.gradient );
        }
    }

    void draw_list::add_image( const rect& bounds, u32 texture, const image_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) { add_image( t.apply( bounds ), texture, style.scaled( t.length_scale() ) ); } ) )
        {
            return;
        }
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
        p.color2 = ( style.repeat_x ? shader::ui_repeat_x : 0u ) | ( style.repeat_y ? shader::ui_repeat_y : 0u );
        p.texture = texture;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_image;
        set_border( p, style.border );
    }

    void draw_list::add_nine_slice( const rect& bounds, u32 texture, const nine_slice_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) { add_nine_slice( t.apply( bounds ), texture, style.scaled( glm::abs( t.scale() ) ) ); } ) )
        {
            return;
        }
        if( texture == shader::invalid_index || bounds.empty() || !visible( bounds.expanded( 1.0f ) ) )
        {
            if( texture == shader::invalid_index || bounds.empty() )
            {
                ++m_culled;
            }
            return;
        }
        glm::vec4 widths = glm::max( style.widths, glm::vec4( 0.0f ) );
        // 向かい合う太さの和が枠より大きければ、全体を同じ割合で縮める(CSS と同じ)
        const glm::vec2 total( widths.x + widths.z, widths.y + widths.w );
        const glm::vec2 room = bounds.size() / glm::max( total, glm::vec2( 1e-6f ) );
        widths *= std::min( { room.x, room.y, 1.0f } );

        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( bounds );
        p.color = style.tint.packed();
        p.texture = texture;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_nine_slice;
        p = shader::ui_pack_nine_slice( p, { .widths = widths,
                                             .source = glm::clamp( style.source, glm::vec4( 0.0f ), glm::vec4( 1.0f ) ),
                                             .tiles = glm::max( style.tiles, glm::vec2( 0.0f ) ),
                                             .fill = style.fill ? 1u : 0u } );
    }

    void draw_list::set_border( shader::ui_primitive& p, const border_style& original )
    {
        const border_style b = visible_sides( original );
        if( b.uniform() )
        {
            p.border_width = b.top.width;
            p.border_color = b.top.fill.packed();
            return;
        }
        p.reserved = static_cast<u32>( m_borders.size() );
        m_borders.push_back( { .widths = glm::vec4( b.top.width, b.right.width, b.bottom.width, b.left.width ),
                               .colors = glm::uvec4( b.top.fill.packed(), b.right.fill.packed(), b.bottom.fill.packed(), b.left.fill.packed() ) } );
    }

    void draw_list::add_backdrop( const rect& bounds, const backdrop_style& style, const corner_radii& radius, float opacity )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) { add_backdrop( t.apply( bounds ), style.scaled( t.length_scale() ), radius.scaled( t.length_scale() ), opacity ); } ) )
        {
            return;
        }
        const float scale = m_frame != 0 ? m_frame_transform.length_scale() : 1.0f;   // ぼかすのは画面のピクセルの上
        const color tint = color::white().with_alpha( opacity );
        if( !style.visible() || !tint.visible() || bounds.empty() )
        {
            ++m_culled;
            return;
        }
        if( !visible( bounds.expanded( 1.0f ) ) )
        {
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.rect = to_vec4( bounds );
        p.radii = to_vec4( fit_radii( radius, bounds.size() ) );
        p.color = tint.packed();
        p.texture = shader::invalid_index;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_backdrop;
        p = shader::ui_pack_backdrop( p, { .sigma = style.blur * scale,
                                           .brightness = style.brightness,
                                           .saturation = style.saturation,
                                           .scale = 0.0f,
                                           .origin = glm::uvec2( 0u ),
                                           .texels = glm::uvec2( 0u ) } );   // ぼかした範囲は ne.ui が決める
    }

    void draw_list::add_shadow( const rect& box, const shadow_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) {
                shadow_style s = style.scaled( t.length_scale() );
                s.offset = t.linear( style.offset );   // 縦横の倍率が違う・裏返しのときも合う
                add_shadow( t.apply( box ), s );
            } ) )
        {
            return;
        }
        const shader::ui_shadow shadow{ .box = to_vec4( box ),
                                        .radii = to_vec4( fit_radii( style.radius, box.size() ) ),
                                        .offset = style.offset,
                                        .spread = style.spread,
                                        .sigma = std::max( style.blur, 0.0f ) * 0.5f };
        // 外側の影は広げてぼかした形、内側の影は四角の中だけに描く。外側の形が無くなるほど縮めたら、影は無い
        const bool nothing = style.inset ? box.empty() : box.expanded( style.spread ).empty();
        if( !style.shadow.visible() || nothing )
        {
            ++m_culled;
            return;
        }
        const rect drawn = ( style.inset ? box : drawn_shadow( shadow ) ).expanded( 1.0f );
        if( !visible( drawn ) )
        {
            return;
        }
        shader::ui_primitive& p = m_primitives.emplace_back();
        p.color = style.shadow.packed();
        p.texture = shader::invalid_index;
        p.clip = clip_for( drawn );
        p.kind = style.inset ? shader::ui_kind_inset_shadow : shader::ui_kind_shadow;
        p = shader::ui_pack_shadow( p, shadow );
    }

    void draw_list::add_text( const glm::vec2& position, const text_layout& text, const text_style& style )
    {
        add_text( position, text, std::span<const text_style>( &style, 1 ) );
    }

    namespace
    {
        // 範囲ごとのスタイル(番号が範囲の外なら 0 番の要素のスタイル)
        const text_style& style_of( std::span<const text_style> styles, u32 index ) noexcept
        {
            return index < styles.size() ? styles[ index ] : styles[ 0 ];
        }
    }

    // 字の影 → 縁取りと光彩(distance_field)→ 下線・取り消し線 → 字の塗り の順に、それぞれ文字列すべてを足す
    // (隣の字の縁取りが字の本体に重ならない)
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
        p.extra = g.em;
        p.color = c.packed();
        p.texture = g.data;
        p.clip = clip_for( bounds.expanded( 1.0f ) );
        p.kind = shader::ui_kind_glyph;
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
            p.color = outline.packed();
            p.border_color = glow.packed();
            p.clip = clip_for( bounds.expanded( 1.0f ) );
            p.kind = shader::ui_kind_glyph_effect;
            p = shader::ui_pack_glyph_effect( p, { .outline_width = outline_width,
                                                   .glow_radius = glow_radius,
                                                   .texel = pixels_per_texel,
                                                   .field = g.field,
                                                   .size = g.field_size } );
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
        p.color = piece.start.packed();
        p.texture = shader::invalid_index;
        p.clip = clip_for( drawn );
        p.kind = shader::ui_kind_line;
        p = shader::ui_pack_line( p, { .from = from,
                                       .to = to,
                                       .half_width = half_width,
                                       .start_cap = piece.start_cap,
                                       .end_cap = piece.end_cap,
                                       .dash = dashed ? std::max( piece.dash, 0.0f ) : 0.0f,
                                       .gap = dashed ? piece.gap : 0.0f,
                                       .phase = piece.phase } );
    }

    void draw_list::add_line( const glm::vec2& from, const glm::vec2& to, const line_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        if( transformed( [ & ]( const transform_2d& t ) { add_line( t.apply( from ), t.apply( to ), style.scaled( t.length_scale() ) ); } ) )
        {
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
        if( transformed( [ & ]( const transform_2d& t ) {
                m_points.clear();
                for( const glm::vec2& p : points )
                {
                    m_points.push_back( t.apply( p ) );
                }
                add_polyline( m_points, style.scaled( t.length_scale() ) );
            } ) )
        {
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
        p.color = piece.start.packed();
        p.border_color = piece.end.packed();
        p.clip = clip_for( drawn );
        p.kind = shader::ui_kind_bezier;
        p = shader::ui_pack_bezier( p, { .from = p0,
                                         .control = p1,
                                         .to = p2,
                                         .half_width = half_width,
                                         .start_cap = piece.start_cap,
                                         .end_cap = piece.end_cap,
                                         .dash_cap = static_cast<u32>( piece.dash_cap ),
                                         .dash = dashed ? std::max( piece.dash, 0.0f ) : 0.0f,
                                         .gap = dashed ? piece.gap : 0.0f,
                                         .phase = piece.phase,
                                         .arc = length } );
    }

    void draw_list::add_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const bezier_style& style )
    {
        // 2次曲線は3次曲線で正確に書ける(制御点を 2/3 の所に)
        add_bezier( p0, p0 + ( p1 - p0 ) * ( 2.0f / 3.0f ), p2 + ( p1 - p2 ) * ( 2.0f / 3.0f ), p2, style );
    }

    void draw_list::add_bezier( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, const bezier_style& style )
    {
        const draw_list_frame_scope frame( *this );   // 回っていれば自分の座標のまま足す
        // 変形は拡大・縮小と移動なので、制御点に掛ければ曲線にも正しく掛かる
        if( transformed( [ & ]( const transform_2d& t ) {
                add_bezier( t.apply( p0 ), t.apply( p1 ), t.apply( p2 ), t.apply( p3 ), style.scaled( t.length_scale() ) );
            } ) )
        {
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
        // 変形した四角の物理ピクセルの列で表を作る(線の太さだけ倍率を掛ける)
        if( transformed( [ & ]( const transform_2d& t ) { add_plot_impl( t.apply( bounds ), source, style.scaled( t.length_scale() ) ); } ) )
        {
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
        return { .sizes = std::apply( []( const auto&... t ) { return std::array{ static_cast<u32>( t.size() )... }; }, table_refs() ),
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
        const auto copy = [ & ]<std::size_t... I>( std::index_sequence<I...> ) {
            const auto out = table_refs();
            const auto in = source.table_refs();
            ( std::get<I>( out ).insert( std::get<I>( out ).end(), std::get<I>( in ).begin() + from.sizes[ I ], std::get<I>( in ).begin() + to.sizes[ I ] ), ... );
        };
        copy( std::make_index_sequence<draw_table_count>{} );

        // 番号を付け直す。区間の中の図形が指す表の値は、区間の中で足したもの(区間の外の切り抜きは入るときのものだけ)
        const bool same_numbers = std::equal( here.sizes.begin() + 1, here.sizes.end(), from.sizes.begin() + 1 );   // 図形そのものの番号は使わない
        if( same_numbers && here.entry_clip == from.entry_clip )
        {
            return;   // コピーしたままでよい
        }
        const auto shift_of = [ & ]( draw_table t ) { return here[ t ] - from[ t ]; };
        const shader::ui_table_shift shift{ .borders = shift_of( draw_table::borders ),
                                            .gradient_stops = shift_of( draw_table::gradient_stops ),
                                            .plot_columns = shift_of( draw_table::plot_columns ) };
        const auto transform_of = [ & ]( u32 t ) { return t == 0 ? 0u : t + shift_of( draw_table::transforms ); };
        const auto clip_of = [ & ]( u32 c ) {
            if( c == 0 )
            {
                return 0u;
            }
            return c < from[ draw_table::clips ] ? here.entry_clip : c + shift_of( draw_table::clips );   // 区間の前の切り抜きは入るときのものだけ
        };
        for( shader::ui_clip& c : std::span( m_clips ).subspan( here[ draw_table::clips ] ) )
        {
            c.transform = transform_of( c.transform );
        }
        for( shader::ui_primitive& p : std::span( m_primitives ).subspan( here[ draw_table::primitives ] ) )
        {
            p.clip = clip_of( p.clip & shader::ui_clip_mask ) | ( transform_of( p.clip >> shader::ui_transform_shift ) << shader::ui_transform_shift );
            p = shader::ui_shift_tables( p, shift );
        }
    }

    std::array<std::span<const std::byte>, draw_table_count> draw_list::tables() const noexcept
    {
        return std::apply( []( const auto&... t ) { return std::array{ std::as_bytes( std::span( t ) )... }; }, table_refs() );
    }

    u64 draw_list::content_hash() const noexcept
    {
        fnv1a64 h;
        for( const std::span<const std::byte> table : tables() )
        {
            h.update( hash_bytes( table ) );
        }
        return h.value();
    }
}
