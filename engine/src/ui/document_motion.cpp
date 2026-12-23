// ui::document: トランジションとキーフレームのアニメーション

#include "ne/ui/document.h"

#include "ui/animated_value.h"
#include "ui/document_nodes.h"
#include "ui/layout_engine.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ne::ui
{
    // --- トランジション ---

    namespace
    {
        // margin・位置の辺が auto か(数との間は動かせない)
        bool automatic_side( const layout_style& l, style_property p ) noexcept
        {
            switch( p )
            {
            case style_property::margin_left: return l.margin_auto.left;
            case style_property::margin_top: return l.margin_auto.top;
            case style_property::margin_right: return l.margin_auto.right;
            case style_property::margin_bottom: return l.margin_auto.bottom;
            case style_property::left: return !l.inset_specified.left;
            case style_property::top: return !l.inset_specified.top;
            case style_property::right: return !l.inset_specified.right;
            case style_property::bottom: return !l.inset_specified.bottom;
            default: return false;
            }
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
            bool relayout = false;
            std::erase_if( n.transitions, [ & ]( const active_transition& tr ) {
                const float t = progress_of( tr, m_time );
                animated_value goal = tr.to;
                if( tr.measured )
                {
                    goal = *tr.measured;
                }
                write_value( n.layout, n.visual, tr.property, t >= 1.0f ? tr.to : mix( tr.from, goal, tr.curve( t ) ) );
                relayout = relayout || is_animatable_layout( tr.property );
                return t >= 1.0f;
            } );
            if( relayout || !n.visual.background.border.same_widths( border_before ) )
            {
                mark_dirty( index );   // 大きさ・位置・枠線の太さはレイアウトに効く
            }
            n.animating = !n.transitions.empty();
            return !n.animating;
        } );
    }

    // 動いている要素をすべて行き先の値にして 1 度並べ、行き先の大きさを読む(この後 advance_transitions() が今の値に戻して並べ直す)。
    // 並べて測るので、引き伸ばし・Grid のセル・min / max・折り返しなど、どの決まり方でも着いたときの大きさと合う
    void document::measure_transition_targets()
    {
        m_unmeasured_transitions = false;
        for( const u32 index : m_animating )
        {
            node_data& n = m_nodes[ index ];
            if( n.alive && !n.transitions.empty() )
            {
                for( const active_transition& tr : n.transitions )
                {
                    write_value( n.layout, n.visual, tr.property, tr.to );
                }
                mark_dirty( index );
            }
        }
        layout_engine( *this, true ).compute( m_root.index, { m_viewport, m_viewport }, true );
        for( const u32 index : m_animating )
        {
            node_data& n = m_nodes[ index ];
            for( active_transition& tr : n.transitions )
            {
                if( n.alive && tr.needs_measure )
                {
                    tr.needs_measure = false;
                    tr.measured = length::px( n.size[ tr.property == style_property::width ? 0 : 1 ] / m_scale );
                }
            }
        }
    }

    // 親から先に計算するので、子孫のうち計算し直すマークの付いたものは、まだ計算していない
    void document::mark_appearing( u32 index )
    {
        for( u32 c = m_nodes[ index ].first_child; c != no_node; c = m_nodes[ c ].next )
        {
            m_nodes[ c ].appearing = m_nodes[ c ].style_dirty;
            mark_appearing( c );
        }
    }

    // トランジション: 行き先が変わった項目は、今の値(途中ならその値)から動かし始める
    void document::start_transitions( u32 index, const layout_style& to_layout, const visual_style& to_visual, std::span<const transition_spec> specs )
    {
        node_data& n = m_nodes[ index ];
        const bool appearing = std::exchange( n.appearing, false );
        if( !n.styled )
        {
            n.styled = true;   // 初めてのスタイルでは動かさない
            n.transitions.clear();
        }
        else if( !specs.empty() || !n.transitions.empty() )
        {
            // 見えない間は大きさが無いので、出す・隠すのと一緒には動かさない(CSS と同じ)
            const bool laid_out = n.layout.display != display::none && to_layout.display != display::none && !appearing &&
                                  displayed( handle( index ) ) && m_scale > 0.0f;
            for( u32 p = 0; p < style_property_count; ++p )
            {
                const auto property = static_cast<style_property>( p );
                if( !is_animatable( property ) )
                {
                    continue;
                }
                const animated_value to = read_value( to_layout, to_visual, property );
                const auto existing = std::find_if( n.transitions.begin(), n.transitions.end(),
                                                    [ & ]( const active_transition& tr ) { return tr.property == property; } );
                const animated_value target_before = existing != n.transitions.end() ? existing->to : read_value( n.layout, n.visual, property );
                if( to == target_before )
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
                animated_value from = read_value( n.layout, n.visual, property );
                bool needs_measure = false;
                if( is_animatable_layout( property ) && spec )
                {
                    const bool sizes_box = property == style_property::width || property == style_property::height;
                    const length* from_length = std::get_if<length>( &from );   // 長さの項目でなければ nullptr
                    const length* to_length = std::get_if<length>( &to );
                    const bool interpolates = !to_length || ( interpolable( *from_length ) && interpolable( *to_length ) );
                    if( !laid_out || automatic_side( n.layout, property ) || automatic_side( to_layout, property ) )
                    {
                        spec = nullptr;
                    }
                    else if( sizes_box && !( interpolates && from_length->kind == to_length->kind ) )
                    {
                        // auto や割合は、使われている大きさ(px)から・まで動かす
                        from = length::px( n.size[ property == style_property::width ? 0 : 1 ] / m_scale );
                        needs_measure = to_length->kind != length::unit::pixels;
                    }
                    else if( !interpolates )
                    {
                        spec = nullptr;   // max-width: none など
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
                active_transition tr{ .property = property, .from = from, .to = to, .needs_measure = needs_measure, .start = m_time,
                                      .duration = spec->duration, .delay = spec->delay, .curve = spec->curve };
                m_unmeasured_transitions = m_unmeasured_transitions || needs_measure;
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
    void document::hold_transitioning_values( u32 index, layout_style& box_style, visual_style& paint_style )
    {
        node_data& n = m_nodes[ index ];
        for( const active_transition& tr : n.transitions )
        {
            animated_value now = read_value( n.layout, n.visual, tr.property );
            if( is_animatable_layout( tr.property ) && tr.start == m_time )
            {
                now = tr.from;   // auto などから始めたら、使われている大きさ
            }
            write_value( box_style, paint_style, tr.property, now );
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
                    return read_value( unused, v, property );
                };
                const animated_value a = value_of( before );
                const animated_value b = value_of( after );
                const float span = after_offset - before_offset;
                const float t = span > 0.0f ? std::clamp( ( progress - before_offset ) / span, 0.0f, 1.0f ) : 1.0f;
                write_value( unused, shown, property, t <= 0.0f ? a : mix( a, b, curve( t ) ) );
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
