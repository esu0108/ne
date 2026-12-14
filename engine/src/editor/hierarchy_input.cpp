// 階層のパネルの入力: 行のクリック・キー操作と、ドラッグ&ドロップで親や並びを変える
#include "hierarchy_panel.h"
#include "hierarchy_rows.h"
#include "panel_helpers.h"

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>

namespace ne::editor
{
    using hierarchy_rows::arrow_size;
    using hierarchy_rows::descends_from;
    using hierarchy_rows::indent;
    using hierarchy_rows::row_height;
    using hierarchy_rows::row_padding;

    // --- クリックとキー ---

    void hierarchy_panel::click_row( const platform::input_state& input, selection& selected, entt::entity e )
    {
        if( input.down( platform::key::shift ) && m_query.empty() )
        {
            select_range( selected, e );
        }
        else if( input.down( platform::key::control ) )
        {
            selected.toggle( e );
            m_seen_revision = selected.revision();
            m_anchor = e;
        }
        else
        {
            select( selected, e );
        }
    }

    void hierarchy_panel::select_range( selection& selected, entt::entity to )
    {
        const std::optional<u32> from = row_of( m_anchor != entt::null && m_registry.valid( m_anchor ) ? m_anchor : selected.entity() );
        const std::optional<u32> end = row_of( to );
        if( !from || !end )
        {
            select( selected, to );
            return;
        }
        std::vector<entt::entity> range;
        for( u32 i = std::min( *from, *end ); i <= std::max( *from, *end ); ++i )
        {
            range.push_back( m_rows[ i ].entity );
        }
        const entt::entity anchor = m_anchor;
        selected.set( range, to );
        m_seen_revision = selected.revision();
        m_anchor = anchor;
    }

    std::vector<entt::entity> hierarchy_panel::acting( const selection& selected, entt::entity row ) const
    {
        if( row != entt::null && !selected.contains( row ) )
        {
            return { row };
        }
        // 選んだもののうち先祖を選んでいないものを、行の順(並び)に
        std::vector<entt::entity> chosen = selected.roots( m_registry );
        std::ranges::stable_sort( chosen, [ this ]( entt::entity a, entt::entity b ) {
            const std::optional<u32> ra = row_of( a );
            const std::optional<u32> rb = row_of( b );
            return ra.value_or( ~0u ) < rb.value_or( ~0u );
        } );
        return chosen;
    }

    void hierarchy_panel::handle_events( const platform::input_state& input, selection& selected )
    {
        for( const ui::event& e : m_input.events() )
        {
            if( m_input.handled( e ) || !m_doc.within( e.target, m_scroll ) || m_doc.within( e.target, m_rename->box() ) )
            {
                continue;
            }
            const u32 index = m_list->index_of( e.target );
            const bool on_row = index != ui::no_item && index < m_rows.size();
            const entt::entity entity = on_row ? m_rows[ index ].entity : entt::entity( entt::null );
            switch( e.type )
            {
            case ui::event_type::click:
                if( !on_row )
                {
                    select( selected, entt::null );   // 空いた所
                }
                else if( m_doc.within( e.target, row_nodes( m_doc, m_list->node_of( index ) ).arrow ) && m_rows[ index ].has_children )
                {
                    set_expanded( entity, !m_rows[ index ].expanded );
                }
                else
                {
                    click_row( input, selected, entity );
                }
                break;
            case ui::event_type::double_click:
                if( on_row && !m_doc.within( e.target, row_nodes( m_doc, m_list->node_of( index ) ).arrow ) )
                {
                    select( selected, entity );
                    begin_rename( entity );
                }
                break;
            case ui::event_type::context_menu:
                if( on_row && !selected.contains( entity ) )
                {
                    select( selected, entity );   // 選んでいる行なら選びを保つ
                }
                open_menu( entity, e.position, e.source );
                break;
            case ui::event_type::drag_start:
                if( on_row )
                {
                    m_drag = entity;
                    m_dragged = acting( selected, entity );
                }
                break;
            case ui::event_type::drag_end:
                if( m_drag != entt::null )
                {
                    drop( selected );
                }
                break;
            default: break;
            }
        }
    }

    void hierarchy_panel::handle_keys( const platform::input_state& input, selection& selected )
    {
        if( !m_active || typing() || m_menu.is_open() )
        {
            return;
        }
        for( const platform::text_event& t : input.text_events )
        {
            if( t.type != platform::text_event::kind::key )
            {
                continue;
            }
            handle_key( t, selected );
            if( renaming() )
            {
                break;   // F2 の後のキーは名前のフィールドへ
            }
        }
    }

    void hierarchy_panel::handle_key( const platform::text_event& t, selection& selected )
    {
        const std::optional<u32> row = selected.empty() ? std::nullopt : row_of( selected.entity() );
        const bool command = t.control && !t.shift && !t.alt;   // Ctrl だけ
        switch( t.pressed_key )
        {
        case platform::key::up: step_selection( selected, row, false, t.shift ); break;
        case platform::key::down: step_selection( selected, row, true, t.shift ); break;
        case platform::key::left: collapse_or_select_parent( selected, row ); break;
        case platform::key::right: expand_or_select_child( selected, row ); break;
        case platform::key::delete_key: destroy_selection( selected ); break;
        case platform::key::f2:
            if( !selected.empty() )
            {
                begin_rename( selected.entity() );
            }
            break;
        case platform::key::d:
            if( command )
            {
                (void)duplicate( selected );
            }
            break;
        case platform::key::c:
            if( command )
            {
                (void)copy( selected );
            }
            break;
        case platform::key::x:
            if( command )
            {
                (void)cut( selected );
            }
            break;
        case platform::key::v:
            if( t.control && !t.alt )
            {
                (void)paste( selected, t.shift );   // Shift で子として
            }
            break;
        default: break;
        }
    }

    // 上・下: 隣の行を選ぶ(Shift で起点から広げる)
    void hierarchy_panel::step_selection( selection& selected, std::optional<u32> row, bool down, bool extend )
    {
        if( m_rows.empty() )
        {
            return;
        }
        const u32 last = static_cast<u32>( m_rows.size() - 1 );
        const u32 next = !row ? ( down ? 0 : last ) : ( down ? std::min( *row + 1, last ) : ( *row > 0 ? *row - 1 : 0 ) );
        if( extend && m_query.empty() && row )
        {
            select_range( selected, m_rows[ next ].entity );
            m_scroll_to = m_rows[ next ].entity;
        }
        else
        {
            select( selected, m_rows[ next ].entity, true );
        }
    }

    // 左: 開いていれば閉じ、閉じていれば親を選ぶ
    void hierarchy_panel::collapse_or_select_parent( selection& selected, std::optional<u32> row )
    {
        if( !row )
        {
            return;
        }
        const hierarchy_row& r = m_rows[ *row ];
        if( r.expanded )
        {
            set_expanded( r.entity, false );
        }
        else if( const entt::entity parent = scene::parent_of( m_registry, r.entity ); parent != entt::null && m_query.empty() )
        {
            select( selected, parent, true );
        }
    }

    // 右: 閉じていれば開き、開いていれば最初の子を選ぶ
    void hierarchy_panel::expand_or_select_child( selection& selected, std::optional<u32> row )
    {
        if( !row || !m_rows[ *row ].has_children )
        {
            return;
        }
        const hierarchy_row& r = m_rows[ *row ];
        if( !r.expanded )
        {
            set_expanded( r.entity, true );
        }
        else if( *row + 1 < m_rows.size() )
        {
            select( selected, m_rows[ *row + 1 ].entity, true );
        }
    }

    // --- ドラッグ&ドロップ ---

    std::optional<drop_spot> hierarchy_panel::spot_at( glm::vec2 cursor ) const
    {
        const ui::node under = m_doc.hit_test( cursor );
        const u32 index = m_list->index_of( under );
        if( index == ui::no_item || index >= m_rows.size() )
        {
            if( m_doc.within( under, m_scroll ) )
            {
                return drop_spot{};   // 空いた所: ルートへ
            }
            return std::nullopt;
        }
        const hierarchy_row& row = m_rows[ index ];
        if( std::ranges::any_of( m_dragged, [ & ]( entt::entity d ) { return descends_from( m_registry, row.entity, d ); } ) ||
            ( m_dragged.empty() && descends_from( m_registry, row.entity, m_drag ) ) )
        {
            return std::nullopt;   // 自分と子孫の上・横には落とせない
        }
        drop_spot spot{ .target = row.entity };
        // 行の上下 1/4 は兄弟の間(検索中は木の形が見えないので子にするだけ)
        if( m_query.empty() )
        {
            const ui::rect r = m_doc.bounds( m_list->node_of( index ) );
            const float t = r.height() > 0.0f ? ( cursor.y - r.min.y ) / r.height() : 0.5f;
            spot.place = t < 0.25f ? drop_place::before : t > 0.75f ? drop_place::after : drop_place::inside;
        }
        // 開いている行の下: 見た目は最初の子の前
        if( spot.place == drop_place::after && row.expanded )
        {
            const entt::entity first = m_registry.get<scene::hierarchy>( row.entity ).first_child();
            if( first == m_drag || std::ranges::find( m_dragged, first ) != m_dragged.end() )
            {
                return std::nullopt;
            }
            spot = { .target = first, .place = drop_place::before };
        }
        return spot;
    }

    void hierarchy_panel::update_drag( const platform::input_state& input )
    {
        std::optional<drop_spot> target;
        if( m_drag != entt::null && m_registry.valid( m_drag ) && m_input.press_target().valid() )
        {
            target = spot_at( input.cursor );
        }
        else if( m_drag == entt::null && m_external )
        {
            target = spot_at( *m_external );   // ほかのパネルからドラッグしている(アセット)
        }
        else if( m_drag != entt::null && !m_input.press_target().valid() )
        {
            m_drag = entt::null;   // 取り消した(Esc)か、パネルの外で離した
            m_dragged.clear();
        }
        if( target == m_drop )
        {
            return;
        }
        const std::optional<drop_spot> before = m_drop;
        m_drop = target;
        if( before && before->target != entt::null )
        {
            refresh_entity( before->target );
        }
        if( m_drop && m_drop->target != entt::null )
        {
            refresh_entity( m_drop->target );
        }
        m_doc.toggle_class( m_scroll, "drop-root", m_drop && m_drop->target == entt::null );
        place_drop_line();
    }

    void hierarchy_panel::place_drop_line()
    {
        const bool between = m_drop && m_drop->place != drop_place::inside;
        const std::optional<u32> row = between ? row_of( m_drop->target ) : std::nullopt;
        m_doc.toggle_class( m_drop_line, "tree-hidden", !row );
        if( !row )
        {
            return;
        }
        // 線は兄弟の字下げから、行の上か下の境目に
        const float scale = std::max( m_doc.scale(), 0.01f );
        const float left = row_padding + indent * static_cast<float>( m_rows[ *row ].depth ) + arrow_size;
        const float width = std::max( m_doc.bounds( m_list->content() ).width() / scale - left - 4.0f, 16.0f );
        const float edge = static_cast<float>( m_list->offset_of( *row ) ) + ( m_drop->place == drop_place::after ? row_height : 0.0f );
        const ui::layout_style& now = m_doc.layout( m_drop_line );
        if( now.inset.top != edge - 1.0f || now.inset.left != left || now.width != ui::length::px( width ) )
        {
            ui::layout_style& l = m_doc.edit_layout( m_drop_line );
            l.inset.top = edge - 1.0f;
            l.inset.left = left;
            l.width = ui::length::px( width );
        }
    }

    void hierarchy_panel::drop( selection& selected )
    {
        const entt::entity dragged = m_drag;
        const std::optional<drop_spot> spot = m_drop;
        m_drag = entt::null;
        m_drop.reset();
        m_doc.toggle_class( m_scroll, "drop-root", false );
        m_doc.toggle_class( m_drop_line, "tree-hidden", true );
        if( spot && spot->target != entt::null )
        {
            refresh_entity( spot->target );
        }
        if( !spot || !m_registry.valid( dragged ) || ( spot->target != entt::null && !m_registry.valid( spot->target ) ) )
        {
            return;
        }
        std::vector<entt::entity> moving = std::exchange( m_dragged, {} );
        std::erase_if( moving, [ this ]( entt::entity e ) { return !m_registry.valid( e ); } );
        if( moving.size() <= 1 )
        {
            move_to( dragged, *spot, true );
            select( selected, dragged, true );
            return;
        }
        // いくつか: 並びの順を保つ(前・子・ルートへは順に入れ、後ろへは入れたものの後ろへ続ける)
        drop_spot where = *spot;
        for( const entt::entity e : moving )
        {
            move_to( e, where, true );
            if( where.place == drop_place::after )
            {
                where.target = e;
            }
        }
        m_scroll_to = selected.entity();
    }

    bool hierarchy_panel::place_external( entt::entity e, glm::vec2 cursor, selection& selected )
    {
        m_external.reset();
        const std::optional<drop_spot> spot = m_registry.valid( e ) ? spot_at( cursor ) : std::nullopt;
        if( !spot || ( spot->target != entt::null && !m_registry.valid( spot->target ) ) )
        {
            return false;
        }
        move_to( e, *spot, false );
        reveal( e );
        select( selected, e, true );
        return true;
    }

    void hierarchy_panel::move_to( entt::entity dragged, const drop_spot& where, bool keep_world )
    {
        const drop_spot* spot = &where;
        if( spot->place == drop_place::inside )
        {
            if( spot->target == entt::null )
            {
                if( scene::parent_of( m_registry, dragged ) != entt::null )
                {
                    scene::detach( m_registry, dragged, keep_world );   // ルートの最後に入る
                }
                else
                {
                    (void)scene::move_to_index( m_registry, dragged, ~0u );   // ルートの最後へ
                }
            }
            else if( scene::set_parent( m_registry, dragged, spot->target, keep_world ) )
            {
                set_expanded( spot->target, true );
            }
        }
        else
        {
            // target の前か後: 同じ並び(ルートならルートの並び)の位置で決める
            const entt::entity parent = scene::parent_of( m_registry, spot->target );
            u32 index = scene::sibling_index( m_registry, spot->target ) + ( spot->place == drop_place::after ? 1u : 0u );
            if( scene::parent_of( m_registry, dragged ) == parent )
            {
                if( scene::sibling_index( m_registry, dragged ) < index )
                {
                    --index;   // 自分を抜いた並びでの位置
                }
                (void)scene::move_to_index( m_registry, dragged, index );
            }
            else
            {
                (void)scene::set_parent( m_registry, dragged, parent, keep_world, scene::child_at( m_registry, parent, index ) );
            }
        }
    }
}
