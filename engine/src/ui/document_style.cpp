// ui::document: スタイルシート・クラス・状態と、規則を重ねてスタイルを求める(restyle)

#include "ne/ui/document.h"

#include "ui/document_nodes.h"

#include "ne/core/log.h"

#include <algorithm>
#include <atomic>
#include <span>
#include <string>
#include <utility>

namespace ne::ui
{
    namespace
    {
        // 1 つの要素に合う規則が多すぎて、あふれた分を当てなかった(1 回だけ知らせる)
        void warn_too_many_rules( std::size_t limit )
        {
            static std::atomic<bool> warned = false;
            if( !warned.exchange( true, std::memory_order_relaxed ) )
            {
                log_warning( "UI: 1 つの要素に合うスタイルの規則が {} 個を超えました(超えた分は当てません)", limit );
            }
        }

        // スタイルの計算で合った規則(どのシートか)
        struct matched_rule
        {
            const style_sheet::rule_entry* rule = nullptr;
            u32 sheet = 0;   // 重ねる順のシートの番号
            style_layer layer = style_layer::application;
        };

        // レイヤー(ウィジェット → アプリ)→ 詳しさ → シートの順 → 規則の順。CSS と同じくレイヤーは詳しさより先に比べる
        bool cascade_order( const matched_rule& a, const matched_rule& b ) noexcept
        {
            if( a.layer != b.layer )
            {
                return a.layer < b.layer;
            }
            if( a.rule->selector.specificity != b.rule->selector.specificity )
            {
                return a.rule->selector.specificity < b.rule->selector.specificity;
            }
            return a.sheet != b.sheet ? a.sheet < b.sheet : a.rule->order < b.rule->order;
        }

        // 重ねた規則のトランジションとアニメーション(段ごとに後の規則が勝つ)
        struct cascaded_motion
        {
            std::span<const transition_spec> transitions;
            std::span<const animation_spec> animations;
        };

        // スタイルを重ねる先(文字のスタイルはどの要素も持つ)
        struct style_target
        {
            layout_style& layout;
            visual_style& visual;
            text_content& text;
        };

        // 規則を順に重ねる(段の片方)
        void apply_stage( std::span<const matched_rule> rules, bool important, const style_target& to, const style_context& context,
                          cascaded_motion* motion )
        {
            for( const matched_rule& m : rules )
            {
                const style_patch& patch = m.rule->patch;
                if( important && !patch.has_important() )
                {
                    continue;
                }
                patch.apply( to.layout, to.visual, &to.text, important, &context );
                if( !motion )
                {
                    continue;
                }
                if( patch.has_transitions() && patch.transitions_important() == important )
                {
                    motion->transitions = patch.transitions();   // 一番強い規則のものを使う
                }
                if( patch.has_animations() && patch.animations_important() == important )
                {
                    motion->animations = patch.animations();
                }
            }
        }

        // !important の段: レイヤーを逆の順に(CSS と同じく、!important ではウィジェットのレイヤーがアプリのレイヤーより強い)。レイヤーの中は普通の段と同じ順
        void apply_important_stage( std::span<const matched_rule> rules, const style_target& to, const style_context& context, cascaded_motion* motion )
        {
            std::size_t end = rules.size();
            while( end > 0 )
            {
                std::size_t begin = end - 1;
                while( begin > 0 && rules[ begin - 1 ].layer == rules[ end - 1 ].layer )
                {
                    --begin;
                }
                apply_stage( rules.subspan( begin, end - begin ), true, to, context, motion );
                end = begin;
            }
        }

        // CSS の重ねる順: C++ で書いたスタイル(始まりの値。ブラウザーの既定に当たる)→ 普通の規則 → インラインの style
        // (markup の style=""・set_inline_style)→ !important の規則 → インラインの !important
        void apply_cascade( std::span<const matched_rule> rules, const style_patch* inline_patch, const style_target& to, const style_context& context,
                            cascaded_motion* motion )
        {
            apply_stage( rules, false, to, context, motion );
            if( inline_patch )
            {
                inline_patch->apply( to.layout, to.visual, &to.text, false, &context );
            }
            apply_important_stage( rules, to, context, motion );
            if( inline_patch )
            {
                inline_patch->apply( to.layout, to.visual, &to.text, true, &context );
            }
        }

        // 規則が、C++ で書いた値(既定と違うもの)を別の値で上書きしている(同じ項目を 2 か所で決めている)。初めての組だけ知らせる
        void report_conflicts( std::span<const matched_rule> rules, const layout_style& base_layout, const visual_style& base_visual,
                               const text_content* base_text, std::vector<document::style_conflict>& known )
        {
            const layout_style default_layout;
            const visual_style default_visual;
            const text_content default_text;
            const style_property_set written =
                differing_properties( base_layout, base_visual, base_text, default_layout, default_visual, base_text ? &default_text : nullptr );
            if( written.empty() )
            {
                return;
            }
            for( const matched_rule& m : rules )
            {
                const style_patch& patch = m.rule->patch;
                const style_property_set candidates = ( patch.properties() - patch.important_properties() ) & written;
                if( candidates.empty() )
                {
                    continue;
                }
                // 規則だけを重ねた値と比べる(同じ値なら害が無いので知らせない)
                layout_style ruled_layout = base_layout;
                visual_style ruled_visual = base_visual;
                text_content ruled_text = base_text ? *base_text : text_content{};
                patch.apply( ruled_layout, ruled_visual, base_text ? &ruled_text : nullptr, false );
                const style_property_set changed =
                    differing_properties( base_layout, base_visual, base_text, ruled_layout, ruled_visual, base_text ? &ruled_text : nullptr ) & candidates;
                changed.for_each( [ & ]( style_property p ) {
                    const bool seen = std::ranges::any_of( known, [ & ]( const document::style_conflict& c ) {
                        return c.property == p && c.selector == m.rule->text && c.origin == m.rule->origin;
                    } );
                    if( seen )
                    {
                        return;
                    }
                    known.push_back( { .selector = m.rule->text, .origin = m.rule->origin, .property = p } );
                    log_warning( "UI: 規則 {}{}{} が、C++ で書いた {} を別の値で上書きしています(どちらか一方で決める)", m.rule->text,
                                 m.rule->origin.empty() ? "" : " @ ", m.rule->origin, style_property_name( p ) );
                } );
            }
        }

        // 字の大きさに依る宣言(em など)がある(自分の字の大きさを先に求める)
        bool uses_context_relative( std::span<const matched_rule> rules, const style_patch* inline_patch ) noexcept
        {
            return ( inline_patch && inline_patch->has_context_relative() ) ||
                   std::ranges::any_of( rules, []( const matched_rule& m ) { return m.rule->patch.has_context_relative(); } );
        }

        // 受け継がない項目を inherit で書いた(親のスタイルが変わったら計算し直す)
        bool uses_parent_values( std::span<const matched_rule> rules, const style_patch* inline_patch ) noexcept
        {
            return ( inline_patch && inline_patch->inherits_from_parent() ) ||
                   std::ranges::any_of( rules, []( const matched_rule& m ) { return m.rule->patch.inherits_from_parent(); } );
        }
    }

    // --- スタイルシート・クラス・状態 ---

    void document::add_style_sheet( const style_sheet& sheet, style_layer layer )
    {
        const auto same = [ & ]( const sheet_entry& e ) { return e.sheet == &sheet; };
        if( const auto it = std::find_if( m_sheets.begin(), m_sheets.end(), same ); it != m_sheets.end() )
        {
            if( it->layer == layer )
            {
                return;
            }
            m_sheets.erase( it );
        }
        // 同じレイヤーの最後へ(ウィジェットのレイヤーはアプリのレイヤーより前)
        const auto at = std::find_if( m_sheets.begin(), m_sheets.end(), [ & ]( const sheet_entry& e ) { return e.layer > layer; } );
        m_sheets.insert( at, { .sheet = &sheet, .layer = layer } );
        m_sheet_version = 0;   // 次の update() ですべて計算し直す
    }

    void document::remove_style_sheet( const style_sheet& sheet )
    {
        if( std::erase_if( m_sheets, [ & ]( const sheet_entry& e ) { return e.sheet == &sheet; } ) > 0 )
        {
            m_sheet_version = 0;
        }
    }

    void document::set_style_sheet( const style_sheet* sheet )
    {
        std::erase_if( m_sheets, []( const sheet_entry& e ) { return e.layer == style_layer::application; } );
        if( sheet )
        {
            m_sheets.push_back( { .sheet = sheet, .layer = style_layer::application } );
        }
        m_sheet_version = 0;
    }

    bool document::sheets_have_ancestor_conditions() const noexcept
    {
        return std::any_of( m_sheets.begin(), m_sheets.end(), []( const sheet_entry& e ) { return e.sheet->dependencies().ancestor_conditions; } );
    }

    void document::children_changed( u32 parent_node )
    {
        node_data& p = m_nodes[ parent_node ];
        p.children_numbered = false;
        const auto ordered = []( const sheet_entry& e ) { return e.sheet->dependencies().target_orders || e.sheet->dependencies().ancestor_orders; };
        if( !p.children_reordered && std::ranges::any_of( m_sheets, ordered ) )
        {
            p.children_reordered = true;
            m_reordered.push_back( parent_node );
        }
    }

    void document::request_restyle_reordered()
    {
        const bool subtree = std::ranges::any_of( m_sheets, []( const sheet_entry& e ) { return e.sheet->dependencies().ancestor_orders; } );
        for( const u32 parent_node : m_reordered )
        {
            node_data& p = m_nodes[ parent_node ];
            if( !p.children_reordered )
            {
                continue;   // 消えて、番号が別の要素に使い回された
            }
            p.children_reordered = false;
            for( u32 c = p.first_child; c != no_node; c = m_nodes[ c ].next )
            {
                request_restyle( c, subtree ? restyle_scope::subtree : restyle_scope::self );
            }
        }
        m_reordered.clear();
    }

    // 順番の条件に合うか(子の番号は、並びが変わってから初めて調べるときに親ごとにまとめて数える)
    bool document::order_matches( const selector::part& part, u32 index ) const noexcept
    {
        if( !part.ordered() )
        {
            return true;
        }
        const u32 parent_node = index != no_node ? m_nodes[ index ].parent : no_node;
        if( parent_node == no_node )
        {
            return part.orders.empty();   // 親の無い要素(ルートと、リッチテキストの span)はどの順番にも合わない
        }
        const node_data& p = m_nodes[ parent_node ];
        if( !p.children_numbered )
        {
            p.child_count = 0;
            for( u32 c = p.first_child; c != no_node; c = m_nodes[ c ].next )
            {
                m_nodes[ c ].number = ++p.child_count;
            }
            p.children_numbered = true;
        }
        const auto fits = [ & ]( const child_order& o ) { return o.matches( m_nodes[ index ].number, p.child_count ); };
        return std::ranges::all_of( part.orders, fits ) && std::ranges::none_of( part.excluded_orders, fits );
    }

    // 状態が変わった要素から、スタイルの変わりうる範囲(規則の対象・> の親・先祖のどの条件にその状態があるか)
    document::restyle_scope document::scope_of_states( state_flags changed ) const noexcept
    {
        restyle_scope scope = restyle_scope::none;
        for( const sheet_entry& e : m_sheets )
        {
            const style_dependencies& d = e.sheet->dependencies();
            if( d.ancestor_states & changed )
            {
                return restyle_scope::subtree;
            }
            if( d.parent_states & changed )
            {
                scope = restyle_scope::children;
            }
            else if( ( d.target_states & changed ) && scope == restyle_scope::none )
            {
                scope = restyle_scope::self;
            }
        }
        return scope;
    }

    // クラスが変わった要素から、スタイルの変わりうる範囲(足した・外したクラスが先祖の条件にあれば子孫も)
    document::restyle_scope document::scope_of_classes( std::span<const u32> before, std::span<const u32> after ) const noexcept
    {
        const auto in_ancestor_conditions = [ & ]( u32 id ) {
            return std::any_of( m_sheets.begin(), m_sheets.end(), [ id ]( const sheet_entry& e ) { return e.sheet->dependencies().has_ancestor_class( id ); } );
        };
        const auto changed_in = [ & ]( std::span<const u32> from, std::span<const u32> other ) {
            return std::any_of( from.begin(), from.end(), [ & ]( u32 id ) {
                return std::find( other.begin(), other.end(), id ) == other.end() && in_ancestor_conditions( id );
            } );
        };
        return changed_in( before, after ) || changed_in( after, before ) ? restyle_scope::subtree : restyle_scope::self;
    }

    const keyframes* document::find_keyframes( std::string_view name ) const noexcept
    {
        for( auto it = m_sheets.rbegin(); it != m_sheets.rend(); ++it )
        {
            if( const keyframes* k = it->sheet->find_keyframes( name ) )
            {
                return k;
            }
        }
        return nullptr;
    }

    void document::request_restyle( u32 index )
    {
        node_data& n = m_nodes[ index ];
        if( !n.style_dirty )
        {
            n.style_dirty = true;
            m_restyle.push_back( index );
        }
    }

    void document::request_restyle( u32 index, restyle_scope scope )
    {
        switch( scope )
        {
        case restyle_scope::none:
            break;
        case restyle_scope::self:
            request_restyle( index );
            break;
        case restyle_scope::children:
            request_restyle( index );
            for( u32 c = m_nodes[ index ].first_child; c != no_node; c = m_nodes[ c ].next )
            {
                request_restyle( c );
            }
            break;
        case restyle_scope::subtree:
            request_restyle_subtree( index );
            break;
        }
    }

    void document::request_restyle_subtree( u32 index )
    {
        request_restyle( index );
        for( u32 c = m_nodes[ index ].first_child; c != no_node; c = m_nodes[ c ].next )
        {
            request_restyle_subtree( c );
        }
    }

    namespace
    {
        void split_classes( std::string_view text, std::vector<u32>& out )
        {
            out.clear();
            std::size_t i = 0;
            while( i < text.size() )
            {
                while( i < text.size() && ( text[ i ] == ' ' || text[ i ] == '\t' ) )
                {
                    ++i;
                }
                const std::size_t begin = i;
                while( i < text.size() && text[ i ] != ' ' && text[ i ] != '\t' )
                {
                    ++i;
                }
                if( i > begin )
                {
                    const u32 id = class_id( text.substr( begin, i - begin ) );
                    if( std::find( out.begin(), out.end(), id ) == out.end() )
                    {
                        out.push_back( id );
                    }
                }
            }
        }
    }

    void document::set_classes( node n, std::string_view classes )
    {
        node_data* d = get( n );
        if( !d )
        {
            return;
        }
        std::vector<u32>& ids = m_class_scratch;
        split_classes( classes, ids );
        if( ids == d->classes )
        {
            return;
        }
        const restyle_scope scope = scope_of_classes( d->classes, ids );
        d->classes.assign( ids.begin(), ids.end() );
        request_restyle( n.index, scope );
    }

    void document::add_class( node n, std::string_view name )
    {
        toggle_class( n, name, true );
    }

    void document::remove_class( node n, std::string_view name )
    {
        toggle_class( n, name, false );
    }

    void document::toggle_class( node n, std::string_view name, bool on )
    {
        node_data* d = get( n );
        if( !d )
        {
            return;
        }
        const u32 id = class_id( name );
        const auto it = std::find( d->classes.begin(), d->classes.end(), id );
        if( on == ( it != d->classes.end() ) )
        {
            return;
        }
        const std::span<const u32> changed( &id, 1 );
        const restyle_scope scope = on ? scope_of_classes( {}, changed ) : scope_of_classes( changed, {} );
        if( on )
        {
            d->classes.push_back( id );
        }
        else
        {
            d->classes.erase( it );
        }
        request_restyle( n.index, scope );
    }

    bool document::has_class( node n, std::string_view name ) const
    {
        const node_data* d = get( n );
        return d && std::find( d->classes.begin(), d->classes.end(), class_id( name ) ) != d->classes.end();
    }

    void document::set_state( node n, state_flags flags, bool on )
    {
        node_data* d = get( n );
        if( !d )
        {
            return;
        }
        const state_flags next = on ? ( d->state | flags ) : ( d->state & ~flags );
        if( next == d->state )
        {
            return;
        }
        const state_flags changed = next ^ d->state;
        d->state = next;
        request_restyle( n.index, scope_of_states( changed ) );
    }

    state_flags document::state( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? d->state : 0;
    }

    bool document::matches( const selector& s, u32 index ) const noexcept
    {
        const node_data& n = m_nodes[ index ];
        return matches( s, n.classes, n.state, n.parent, index );
    }

    bool document::matches( const selector& s, std::span<const u32> target_classes, state_flags target_states, u32 parent_node, u32 target ) const noexcept
    {
        const auto part_matches_with = []( const selector::part& part, std::span<const u32> classes, state_flags states ) {
            if( ( states & part.states ) != part.states || ( states & part.excluded_states ) != 0 )
            {
                return false;
            }
            const auto has = [ & ]( u32 c ) { return std::find( classes.begin(), classes.end(), c ) != classes.end(); };
            return std::ranges::all_of( part.classes, has ) && std::ranges::none_of( part.excluded_classes, has );
        };
        const auto part_matches = [ & ]( const selector::part& part, u32 i ) {
            return part_matches_with( part, m_nodes[ i ].classes, m_nodes[ i ].state ) && order_matches( part, i );
        };
        if( s.parts.empty() || !part_matches_with( s.parts.back(), target_classes, target_states ) || !order_matches( s.parts.back(), target ) )
        {
            return false;
        }
        // 先祖の条件(右から順に)。parts[ k ] を from か(> なら from だけ)その先祖で満たし、残りをさらに上で満たす。
        // > と空白が混ざると近い先祖で満たしても後が合わないことがあるので、合わなければ次の先祖を試す
        const auto ancestors_match = [ & ]( auto& self, std::size_t k, u32 from ) -> bool {
            if( k == 0 )
            {
                return true;
            }
            const selector::part& part = s.parts[ k - 1 ];
            for( u32 at = from; at != no_node; at = m_nodes[ at ].parent )
            {
                if( part_matches( part, at ) && self( self, k - 1, m_nodes[ at ].parent ) )
                {
                    return true;
                }
                if( part.direct )
                {
                    return false;   // 親そのものだけ
                }
            }
            return false;
        };
        return ancestors_match( ancestors_match, s.parts.size() - 1, parent_node );
    }

    // --- スタイルの計算 ---

    // スタイルの結果(規則を重ねたもの)
    struct document::computed_style
    {
        layout_style layout;
        visual_style visual;
        text_content text;   // 文字のスタイル(文字でない要素も持ち、子孫へ受け継ぐ)
        std::span<const transition_spec> transitions;   // 一番強い規則のもの
        std::span<const animation_spec> animations;
        bool uses_parent = false;   // 受け継がない項目を inherit で書いた
        bool uses_viewport = false;   // vw・vh を使った
    };

    void document::set_inline_style( node n, const style_patch& patch )
    {
        node_data* d = get( n );
        if( !d )
        {
            return;
        }
        if( patch.empty() )
        {
            d->inline_style.reset();
        }
        else
        {
            d->inline_style = std::make_unique<style_patch>( patch );
            m_inline_styles = true;
        }
        request_restyle( n.index );
    }

    // 規則を重ねて求め、変わった所を並べ直す・描き直す。受け継ぐ文字の項目が変わったら子も計算し直す
    void document::restyle_node( u32 index )
    {
        node_data& n = m_nodes[ index ];
        n.style_dirty = false;
        ++m_statistics.restyled;
        touch_paint( index );
        if( n.written_dirty )
        {
            n.written_text = n.text ? written_text_properties( n.text->base ) : style_property_set{};
            n.written_dirty = false;
        }
        computed_style style = cascade( index );
        if( n.layout.display == display::none && style.layout.display != display::none )
        {
            mark_appearing( index );
        }
        start_transitions( index, style.layout, style.visual, style.transitions );
        hold_transitioning_values( index, style.layout, style.visual );
        update_animations( index, style.animations );
        bool relayout = style.layout != n.layout || !style.visual.background.border.same_widths( n.visual.background.border );
        if( n.text )
        {
            relayout |= apply_text_content( index, style.text );
        }
        const bool inherited_changed = !same_inherited_text( style.text, n.text_format );
        const bool root_size_changed = index == m_root.index && style.text.size != n.text_format.size;
        n.layout = style.layout;
        n.visual = style.visual;
        n.text_format = std::move( style.text );
        n.uses_parent = style.uses_parent;
        m_parent_dependents = m_parent_dependents || style.uses_parent;
        m_viewport_styles = m_viewport_styles || style.uses_viewport;
        if( relayout )
        {
            mark_dirty( index );
        }
        if( root_size_changed )
        {
            request_restyle_subtree( index );   // rem の基準が変わった
        }
        else if( inherited_changed || m_parent_dependents )
        {
            for( u32 c = n.first_child; c != no_node; c = m_nodes[ c ].next )
            {
                if( inherited_changed || m_nodes[ c ].uses_parent )
                {
                    request_restyle( c );
                }
            }
        }
    }

    // 要素のスタイル: C++ のスタイルと親から受け継いだ文字の項目から始め、合う規則を CSS の順に重ねる
    document::computed_style document::cascade( u32 index ) const
    {
        const node_data& n = m_nodes[ index ];
        const node_data* parent_data = n.parent != no_node ? &m_nodes[ n.parent ] : nullptr;
        computed_style style{ .layout = n.base_layout, .visual = n.base_visual, .text = n.text ? n.text->base : text_content{} };
        if( parent_data )
        {
            inherit_text( parent_data->text_format, style.text );
            if( n.text )
            {
                apply_text_properties( n.written_text, n.text->base, style.text );   // C++ で書いた文字の項目は受け継いだ値より強い
            }
        }
        matched_rule matched[ 64 ];
        u32 count = 0;
        for( u32 si = 0; si < m_sheets.size(); ++si )
        {
            const style_sheet& sheet = *m_sheets[ si ].sheet;
            const auto consider = [ & ]( std::span<const u32> rules ) {
                for( const u32 r : rules )
                {
                    if( matches( sheet.at( r ).selector, index ) )
                    {
                        if( count < std::size( matched ) )
                        {
                            matched[ count++ ] = { .rule = &sheet.at( r ), .sheet = si, .layer = m_sheets[ si ].layer };
                        }
                        else
                        {
                            warn_too_many_rules( std::size( matched ) );
                        }
                    }
                }
            };
            for( const u32 c : n.classes )
            {
                consider( sheet.rules_with_class( c ) );
            }
            consider( sheet.rules_without_class() );
        }
        const std::span<matched_rule> rules( matched, count );
        std::sort( rules.begin(), rules.end(), cascade_order );
        if( m_report_conflicts )
        {
            report_conflicts( rules, n.base_layout, n.base_visual, n.text ? &n.text->base : nullptr, m_conflicts );
        }
        const style_patch* inline_patch = n.inline_style.get();
        if( rules.empty() && !inline_patch )
        {
            return style;
        }
        style_context context{ .parent_layout = parent_data ? &parent_data->layout : nullptr,
                               .parent_visual = parent_data ? &parent_data->visual : nullptr,
                               .parent_text = parent_data ? &parent_data->text_format : nullptr,
                               .parent_font_size = parent_data ? parent_data->text_format.size : rem_pixels,
                               .root_font_size = index == m_root.index ? rem_pixels : m_nodes[ m_root.index ].text_format.size,
                               .viewport = logical_viewport() };
        context.font_size = context.parent_font_size;
        if( uses_context_relative( rules, inline_patch ) )
        {
            style.uses_viewport = ( inline_patch && inline_patch->uses_viewport() ) ||
                                  std::ranges::any_of( rules, []( const matched_rule& m ) { return m.rule->patch.uses_viewport(); } );
            // em はほかの項目では自分の字の大きさが基準なので、先に字の大きさを求める(font-size の em は親が基準)
            computed_style sizing = style;
            apply_cascade( rules, inline_patch, { sizing.layout, sizing.visual, sizing.text }, context, nullptr );
            context.font_size = sizing.text.size;
        }
        cascaded_motion motion;
        apply_cascade( rules, inline_patch, { style.layout, style.visual, style.text }, context, &motion );
        style.transitions = motion.transitions;
        style.animations = motion.animations;
        style.uses_parent = uses_parent_values( rules, inline_patch );
        return style;
    }

    // 文字のスタイルを入れ替える前に、並べ方に効く値が変わったか(n.text_format が前のスタイル)。範囲ごとのスタイルもここで求める
    bool document::apply_text_content( u32 index, const text_content& content )
    {
        node_data& n = m_nodes[ index ];
        const text_content& old = n.text_format;
        bool relayout = content.size != old.size || content.line_height != old.line_height || content.align != old.align || content.wrap != old.wrap ||
                        content.ellipsis != old.ellipsis || content.weight != old.weight || content.family != old.family ||
                        content.line_clamp != old.line_clamp || content.italic != old.italic || content.letter_spacing != old.letter_spacing ||
                        content.style.has_effects() != old.style.has_effects();   // 距離の表を作るかが変わる(並べ直す)
        if( !n.text->source.empty() && content.collapse != n.text->source_collapse )
        {
            show_markup_text( index, content.collapse );   // 範囲も変わるので、下で範囲のスタイルを求める前に
        }
        // リッチテキストの範囲ごとのスタイル(並べ方に効く値が変わったら並べ直す)
        std::vector<text_node::span_format> old_formats = std::move( n.text->formats );
        resolve_span_formats( index, content );
        const std::vector<text_node::span_format>& formats = n.text->formats;
        relayout |= formats.size() != old_formats.size() ||
                    !std::equal( formats.begin(), formats.end(), old_formats.begin(), old_formats.end(),
                                 []( const auto& a, const auto& b ) { return a.same_layout( b ); } );
        return relayout;
    }

    // リッチテキストの範囲ごとのスタイル: 要素のスタイル → <span class> の規則(span を文字の要素の子とみなす)→ タグ
    void document::resolve_span_formats( u32 index, const text_content& content )
    {
        node_data& n = m_nodes[ index ];
        text_node& t = *n.text;
        t.formats.clear();
        t.effects = content.style.has_effects();
        for( const rich_text_span& span : t.rich )
        {
            const rich_text_format& f = span.format;
            text_content c = content;
            std::optional<color> fill;
            if( !m_sheets.empty() && !f.classes.empty() )
            {
                layout_style unused_layout;
                visual_style paint_style;
                matched_rule matched[ 32 ];
                u32 count = 0;
                for( u32 si = 0; si < m_sheets.size(); ++si )
                {
                    const style_sheet& sheet = *m_sheets[ si ].sheet;
                    for( const u32 cls : f.classes )
                    {
                        for( const u32 r : sheet.rules_with_class( cls ) )
                        {
                            const style_sheet::rule_entry* rule = &sheet.at( r );
                            if( std::find_if( matched, matched + count, [ & ]( const matched_rule& m ) { return m.rule == rule; } ) == matched + count &&
                                matches( rule->selector, f.classes, n.state, index, no_node ) )
                            {
                                if( count >= std::size( matched ) )
                                {
                                    warn_too_many_rules( std::size( matched ) );
                                    continue;
                                }
                                matched[ count++ ] = { .rule = rule, .sheet = si, .layer = m_sheets[ si ].layer };
                            }
                        }
                    }
                }
                std::sort( matched, matched + count, cascade_order );
                const style_context context{ .parent_text = &content,
                                             .parent_font_size = content.size,
                                             .font_size = content.size,
                                             .root_font_size = m_nodes[ m_root.index ].text_format.size,
                                             .viewport = logical_viewport() };
                apply_cascade( std::span( matched, count ), nullptr, { unused_layout, paint_style, c }, context, nullptr );
                fill = paint_style.text_color;
            }
            text_node::span_format& out = t.formats.emplace_back();
            out.size = c.size * f.scale;
            out.weight = f.weight ? *f.weight : c.weight;
            out.italic = f.italic.value_or( c.italic );
            out.letter_spacing = c.letter_spacing;
            out.fill = f.fill ? f.fill : fill;
            out.style = c.style;
            out.style.underline = f.underline.value_or( c.style.underline );
            out.style.strikeout = f.strikeout.value_or( c.style.strikeout );
            const std::string& family = f.family.empty() ? c.family : f.family;   // タグ → <span class> の規則
            out.family = family == content.family ? std::string() : family;
            if( !f.image.empty() )
            {
                out.object = true;
                out.object_size = glm::vec2( out.size );
                if( const inline_image* picture = find_inline_image( f.image ) )
                {
                    out.texture = picture->texture;
                    if( picture->size.x > 0.0f && picture->size.y > 0.0f )
                    {
                        out.object_size = picture->size;
                    }
                }
            }
            t.effects = t.effects || out.style.has_effects();
        }
    }

    void document::restyle()
    {
        u64 version = 1;
        for( const sheet_entry& e : m_sheets )
        {
            version += e.sheet->version();
        }
        if( version != m_sheet_version )
        {
            m_sheet_version = version;
            for( u32 i = 0; i < m_nodes.size(); ++i )
            {
                if( m_nodes[ i ].alive )
                {
                    request_restyle( i );
                }
            }
        }
        request_restyle_reordered();
        // 計算している間に増える(受け継ぐ値が変わった子)ので、番号で回る
        for( std::size_t k = 0; k < m_restyle.size(); ++k )
        {
            const u32 index = m_restyle[ k ];
            if( index < m_nodes.size() && m_nodes[ index ].alive && m_nodes[ index ].style_dirty )
            {
                restyle_from_top( index );
            }
        }
        m_restyle.clear();
    }

    // マークの付いた先祖を上から先に計算してから index を計算する(受け継ぐ値・inherit・em は親の計算済みのスタイルを使う)
    void document::restyle_from_top( u32 index )
    {
        std::vector<u32>& chain = m_restyle_chain;
        chain.clear();
        for( u32 at = m_nodes[ index ].parent; at != no_node; at = m_nodes[ at ].parent )
        {
            if( m_nodes[ at ].style_dirty )
            {
                chain.push_back( at );
            }
        }
        for( auto it = chain.rbegin(); it != chain.rend(); ++it )
        {
            restyle_node( *it );
        }
        restyle_node( index );
    }
}
