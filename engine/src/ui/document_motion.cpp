// ui::document: トランジションとキーフレームのアニメーション

#include "ne/ui/document.h"

#include "ui/document_nodes.h"

#include <algorithm>
#include <cmath>

namespace ne::ui
{
    // --- トランジション ---

    namespace
    {
        // 枠線の辺(上 0・右 1・下 2・左 3)
        border_side& side_of( border_style& b, std::size_t i ) noexcept
        {
            return i == 0 ? b.top : i == 1 ? b.right : i == 2 ? b.bottom : b.left;
        }
        const border_side& side_of( const border_style& b, std::size_t i ) noexcept
        {
            return i == 0 ? b.top : i == 1 ? b.right : i == 2 ? b.bottom : b.left;
        }
        std::size_t border_side_index( style_property p ) noexcept
        {
            for( std::size_t i = 0; i < 4; ++i )
            {
                if( border_width_properties[ i ] == p || border_color_properties[ i ] == p )
                {
                    return i;
                }
            }
            return 0;
        }

        animated_value read_value( const visual_style& v, style_property p )
        {
            if( is_border_width( p ) || is_border_color( p ) )
            {
                animated_value out;
                const border_side& side = side_of( v.background.border, border_side_index( p ) );
                out.f = side.width;
                out.c = side.fill;
                return out;
            }
            animated_value out;
            switch( p )
            {
            case style_property::background: out.c = v.background.fill; break;
            case style_property::text_color: out.optional_color = v.text_color; break;
            case style_property::opacity: out.f = v.opacity; break;
            case style_property::radius: out.r = v.background.radius; break;
            case style_property::shadow: out.shadow = v.shadow; break;
            case style_property::transform: out.t = v.transform; break;
            // 個別の translate / scale / rotate は変形の値のその部分に入れる(ほかの部分は動かない値のまま)
            case style_property::translate: out.t.translate = v.individual_transform.translate; break;
            case style_property::scale: out.t.scale = v.individual_transform.scale; break;
            case style_property::rotate: out.t.rotate = v.individual_transform.rotate; break;
            default: break;
            }
            return out;
        }

        void write_value( visual_style& v, style_property p, const animated_value& value )
        {
            if( is_border_width( p ) || is_border_color( p ) )
            {
                border_side& side = side_of( v.background.border, border_side_index( p ) );
                if( is_border_width( p ) )
                {
                    side.width = value.f;
                }
                else
                {
                    side.fill = value.c;
                }
                return;
            }
            switch( p )
            {
            case style_property::background: v.background.fill = value.c; break;
            case style_property::text_color: v.text_color = value.optional_color; break;
            case style_property::opacity: v.opacity = value.f; break;
            case style_property::radius: v.background.radius = value.r; break;
            case style_property::shadow: v.shadow = value.shadow; break;
            case style_property::transform: v.transform = value.t; break;
            case style_property::translate: v.individual_transform.translate = value.t.translate; break;
            case style_property::scale: v.individual_transform.scale = value.t.scale; break;
            case style_property::rotate: v.individual_transform.rotate = value.t.rotate; break;
            default: break;
            }
        }

        bool same_shadow( const std::optional<shadow_style>& a, const std::optional<shadow_style>& b )
        {
            if( a.has_value() != b.has_value() )
            {
                return false;
            }
            return !a || ( a->shadow == b->shadow && a->offset == b->offset && a->blur == b->blur && a->spread == b->spread &&
                           a->radius.top_left == b->radius.top_left && a->radius.top_right == b->radius.top_right &&
                           a->radius.bottom_right == b->radius.bottom_right && a->radius.bottom_left == b->radius.bottom_left );
        }

        bool same_value( const animated_value& a, const animated_value& b, style_property p )
        {
            if( is_border_color( p ) )
            {
                return a.c == b.c;
            }
            if( is_border_width( p ) )
            {
                return a.f == b.f;
            }
            switch( p )
            {
            case style_property::background: return a.c == b.c;
            case style_property::text_color: return a.optional_color == b.optional_color;
            case style_property::opacity: return a.f == b.f;
            case style_property::radius:
                return a.r.top_left == b.r.top_left && a.r.top_right == b.r.top_right && a.r.bottom_right == b.r.bottom_right && a.r.bottom_left == b.r.bottom_left;
            case style_property::shadow: return same_shadow( a.shadow, b.shadow );
            case style_property::transform:
            case style_property::translate:
            case style_property::scale:
            case style_property::rotate: return a.t == b.t;
            default: return true;
            }
        }

        animated_value mix( const animated_value& a, const animated_value& b, style_property p, float t )
        {
            animated_value out = b;
            if( is_border_color( p ) )
            {
                out.c = mix( a.c, b.c, t );
                return out;
            }
            if( is_border_width( p ) )
            {
                out.f = glm::mix( a.f, b.f, t );
                return out;
            }
            switch( p )
            {
            case style_property::background: out.c = mix( a.c, b.c, t ); break;
            case style_property::text_color:
                out.optional_color = a.optional_color && b.optional_color ? std::optional<color>( mix( *a.optional_color, *b.optional_color, t ) ) : b.optional_color;
                break;
            case style_property::opacity: out.f = glm::mix( a.f, b.f, t ); break;
            case style_property::radius:
                out.r = { glm::mix( a.r.top_left, b.r.top_left, t ), glm::mix( a.r.top_right, b.r.top_right, t ),
                          glm::mix( a.r.bottom_right, b.r.bottom_right, t ), glm::mix( a.r.bottom_left, b.r.bottom_left, t ) };
                break;
            case style_property::shadow:
                if( a.shadow || b.shadow )
                {
                    // 無い方は、ある方を透明にしたものとみなす
                    shadow_style from = a.shadow ? *a.shadow : *b.shadow;
                    shadow_style to = b.shadow ? *b.shadow : *a.shadow;
                    if( !a.shadow )
                    {
                        from.shadow = from.shadow.with_alpha( 0.0f );
                    }
                    if( !b.shadow )
                    {
                        to.shadow = to.shadow.with_alpha( 0.0f );
                    }
                    shadow_style m = to;
                    m.shadow = mix( from.shadow, to.shadow, t );
                    m.offset = glm::mix( from.offset, to.offset, t );
                    m.blur = glm::mix( from.blur, to.blur, t );
                    m.spread = glm::mix( from.spread, to.spread, t );
                    out.shadow = t >= 1.0f ? b.shadow : std::optional<shadow_style>( m );
                }
                break;
            case style_property::transform:
            case style_property::translate:
            case style_property::scale:
            case style_property::rotate:
                out.t = { glm::mix( a.t.translate, b.t.translate, t ), glm::mix( a.t.scale, b.t.scale, t ), a.t.rotate + ( b.t.rotate - a.t.rotate ) * t };
                break;
            default: break;
            }
            return out;
        }

        float progress_of( const active_transition& tr, float time )
        {
            if( tr.duration <= 0.0f )
            {
                return 1.0f;
            }
            return std::clamp( ( time - tr.start - tr.delay ) / tr.duration, 0.0f, 1.0f );
        }
    }

    void document::advance_transitions()
    {
        std::erase_if( m_animating, [ & ]( u32 index ) {
            node_data& n = m_nodes[ index ];
            if( !n.alive || n.transitions.empty() )
            {
                n.animating = false;
                n.transitions.clear();
                return true;
            }
            touch_paint( index );
            const border_style border_before = n.visual.background.border;
            std::erase_if( n.transitions, [ & ]( const active_transition& tr ) {
                const float t = progress_of( tr, m_time );
                write_value( n.visual, tr.property, t >= 1.0f ? tr.to : mix( tr.from, tr.to, tr.property, tr.curve( t ) ) );
                return t >= 1.0f;
            } );
            if( !n.visual.background.border.same_widths( border_before ) )
            {
                mark_dirty( index );   // 枠線の太さはレイアウトに効く
            }
            n.animating = !n.transitions.empty();
            return !n.animating;
        } );
    }

    // トランジション: 行き先が変わった項目は、今の値(途中ならその値)から動かし始める
    void document::start_transitions( u32 index, const visual_style& to_visual, std::span<const transition_spec> specs )
    {
        node_data& n = m_nodes[ index ];
        if( !n.styled )
        {
            n.styled = true;   // 初めてのスタイルでは動かさない
            n.transitions.clear();
        }
        else
        {
            for( u32 p = 0; p < style_property_count; ++p )
            {
                const auto property = static_cast<style_property>( p );
                if( !is_animatable( property ) )
                {
                    continue;
                }
                const animated_value to = read_value( to_visual, property );
                const auto existing = std::find_if( n.transitions.begin(), n.transitions.end(),
                                                    [ & ]( const active_transition& tr ) { return tr.property == property; } );
                const animated_value target_before = existing != n.transitions.end() ? existing->to : read_value( n.visual, property );
                if( same_value( to, target_before, property ) )
                {
                    continue;   // 行き先は同じ(動いていればそのまま続ける)
                }
                const transition_spec* spec = nullptr;
                for( const transition_spec& t : specs )
                {
                    if( ( t.property == property || t.property == style_property::count ) && t.duration > 0.0f )
                    {
                        spec = &t;   // 後に書いたものが勝つ
                    }
                }
                if( !spec )
                {
                    if( existing != n.transitions.end() )
                    {
                        n.transitions.erase( existing );   // すぐに変える
                    }
                    continue;
                }
                active_transition tr{ .property = property, .from = read_value( n.visual, property ), .to = to, .start = m_time,
                                      .duration = spec->duration, .delay = spec->delay, .curve = spec->curve };
                if( existing != n.transitions.end() )
                {
                    *existing = tr;
                }
                else
                {
                    n.transitions.push_back( tr );
                }
            }
        }
    }

    // 動いている項目は、行き先ではなく今の値のまま(advance_transitions が進める)。動き始めたら進める一覧に入れる
    void document::hold_transitioning_values( u32 index, visual_style& paint_style )
    {
        node_data& n = m_nodes[ index ];
        for( const active_transition& tr : n.transitions )
        {
            write_value( paint_style, tr.property, read_value( n.visual, tr.property ) );
        }
        if( !n.transitions.empty() && !n.animating )
        {
            n.animating = true;
            m_animating.push_back( index );
        }
    }

    void document::skip_transitions( node n )
    {
        node_data* d = get( n );
        if( !d )
        {
            return;
        }
        d->styled = false;   // restyle_node() は初めてのスタイルと同じに扱う
        d->transitions.clear();
        request_restyle( n.index );
    }

    // --- キーフレームのアニメーション ---

    namespace
    {
        // アニメーションの進み具合(0〜1。往復なら逆向き)。値を重ねない時間なら無し
        std::optional<float> animation_progress( const active_animation& a, float time, bool& finished )
        {
            const animation_spec& s = a.spec;
            const float local = time - a.start - s.delay;
            finished = false;
            if( local < 0.0f )
            {
                const bool backwards = s.fill == animation_fill::backwards || s.fill == animation_fill::both;
                return backwards ? std::optional<float>( 0.0f ) : std::nullopt;
            }
            const float iterations = std::max( s.iterations, 0.0f );
            const float elapsed = s.duration > 0.0f ? local / s.duration : std::numeric_limits<float>::infinity();   // 何回分か
            if( elapsed >= iterations )
            {
                finished = true;
                if( ( s.fill != animation_fill::forwards && s.fill != animation_fill::both ) || iterations == 0.0f )
                {
                    return std::nullopt;
                }
                // 最後の回の終わりの位置
                const float last = std::ceil( iterations ) - 1.0f;
                float p = iterations - last;
                if( s.alternate && std::fmod( last, 2.0f ) == 1.0f )
                {
                    p = 1.0f - p;
                }
                return p;
            }
            const float iteration = std::floor( elapsed );
            float p = elapsed - iteration;
            if( s.alternate && std::fmod( iteration, 2.0f ) == 1.0f )
            {
                p = 1.0f - p;
            }
            return p;
        }

        // キーフレームの並びの progress での値を shown に書く。0 と 1 のキーフレームが無ければ base の値
        void apply_keyframes( const keyframes& frames, float progress, easing curve, const visual_style& base, visual_style& shown )
        {
            layout_style unused;
            for( u32 p = 0; p < style_property_count; ++p )
            {
                const auto property = static_cast<style_property>( p );
                if( !is_keyframe_animatable( property ) )
                {
                    continue;
                }
                // progress を挟むキーフレーム(その項目を書いたもの)
                float before_offset = 0.0f;
                float after_offset = 1.0f;
                const style_patch* before = nullptr;
                const style_patch* after = nullptr;
                bool any = false;
                for( std::size_t i = 0; i < frames.size(); ++i )
                {
                    const keyframes::frame& f = frames[ i ];
                    if( !f.patch.has( property ) )
                    {
                        continue;
                    }
                    any = true;
                    if( f.offset <= progress )
                    {
                        before_offset = f.offset;
                        before = &f.patch;
                    }
                    else if( !after )
                    {
                        after_offset = f.offset;
                        after = &f.patch;
                    }
                }
                if( !any )
                {
                    continue;
                }
                const auto value_of = [ & ]( const style_patch* patch ) {
                    visual_style v = base;
                    if( patch )
                    {
                        patch->apply( unused, v, nullptr );
                    }
                    return read_value( v, property );
                };
                const animated_value a = value_of( before );
                const animated_value b = value_of( after );
                const float span = after_offset - before_offset;
                const float t = span > 0.0f ? std::clamp( ( progress - before_offset ) / span, 0.0f, 1.0f ) : 1.0f;
                write_value( shown, property, t <= 0.0f ? a : mix( a, b, property, curve( t ) ) );
            }
        }
    }

    // スタイルの animation の並びに合わせる: 同じ名前は続け(始めた時刻のまま)、新しい名前は今から始め、無くなった名前は止める
    void document::update_animations( u32 index, std::span<const animation_spec> specs )
    {
        node_data& n = m_nodes[ index ];
        if( specs.empty() && n.animations.empty() )
        {
            return;
        }
        std::vector<active_animation> next;
        next.reserve( specs.size() );
        for( const animation_spec& spec : specs )
        {
            const auto old = std::find_if( n.animations.begin(), n.animations.end(), [ & ]( const active_animation& a ) { return a.spec.name == spec.name; } );
            if( old != n.animations.end() )
            {
                next.push_back( { spec, old->start, old->finished } );
                old->spec.name.clear();   // 同じ名前を2つ書いたときは2つ目を新しく始める
            }
            else
            {
                next.push_back( { spec, m_time, false } );
            }
        }
        n.animations = std::move( next );
        if( n.animations.empty() )
        {
            n.shown.reset();
        }
        else if( !n.keyframed )
        {
            n.keyframed = true;
            m_keyframed.push_back( index );
        }
    }

    void document::advance_animations()
    {
        m_running_animations = false;
        std::erase_if( m_keyframed, [ & ]( u32 index ) {
            node_data& n = m_nodes[ index ];
            if( !n.alive || n.animations.empty() )
            {
                n.keyframed = false;
                n.shown.reset();
                return true;
            }
            touch_paint( index );   // 値を重ねる(か外す)
            bool applied = false;
            bool running = false;
            for( active_animation& a : n.animations )
            {
                bool finished = false;
                const std::optional<float> progress = animation_progress( a, m_time, finished );
                a.finished = finished;
                running = running || !finished;
                const keyframes* frames = find_keyframes( a.spec.name );
                if( !progress || !frames )
                {
                    continue;
                }
                if( !applied )
                {
                    if( !n.shown )
                    {
                        n.shown = std::make_unique<visual_style>();
                    }
                    *n.shown = n.visual;
                    applied = true;
                }
                apply_keyframes( *frames, *progress, a.spec.curve, n.visual, *n.shown );
            }
            if( !applied )
            {
                n.shown.reset();
            }
            m_running_animations = m_running_animations || running;
            // 終わって値も残さないなら、スタイルが変わるまで見ない(restyle で名前が変われば入れ直す)
            const bool done = !running && !applied;
            if( done )
            {
                n.keyframed = false;
            }
            return done;
        } );
    }

    void document::restart_animations( node n )
    {
        node_data* d = get( n );
        if( !d || d->animations.empty() )
        {
            return;
        }
        for( active_animation& a : d->animations )
        {
            a.start = m_time;
            a.finished = false;
        }
        if( !d->keyframed )
        {
            d->keyframed = true;
            m_keyframed.push_back( n.index );
        }
    }

    bool document::animation_finished( node n ) const noexcept
    {
        const node_data* d = get( n );
        return !d || std::all_of( d->animations.begin(), d->animations.end(), []( const active_animation& a ) { return a.finished; } );
    }
}
