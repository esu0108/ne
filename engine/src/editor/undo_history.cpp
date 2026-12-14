#include "undo_history.h"

#include "ne/core/log.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"

#include <algorithm>
#include <set>
#include <unordered_set>
#include <utility>

namespace ne::editor
{
    using record = undo_operation::record;

    undo_history::undo_history( entt::registry& registry, const scene::component_registry& components, std::size_t limit )
        : m_registry( registry ), m_components( components ), m_limit( std::max<std::size_t>( limit, 1 ) ), m_changes( registry, components )
    {
        m_connections.emplace_back( m_registry.on_construct<entt::entity>().connect<&undo_history::on_created>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<entt::entity>().connect<&undo_history::on_destroyed>( *this ) );
        capture_all();
    }

    undo_history::~undo_history() = default;

    // --- エンティティと番号 ---

    bool undo_history::tracked( entt::entity e ) const
    {
        if( !m_registry.valid( e ) )
        {
            return false;
        }
        if( m_registry.all_of<scene::prefab_instance>( e ) )
        {
            return true;
        }
        return std::ranges::any_of( m_components.components(), [ & ]( const scene::component_info& c ) { return c.find( m_registry, e ) != nullptr; } );
    }

    u32 undo_history::handle_of( entt::entity e ) const noexcept
    {
        const auto it = m_handles.find( e );
        return it != m_handles.end() ? it->second : undo_operation::no_handle;
    }

    u32 undo_history::assign_handle( entt::entity e )
    {
        const u32 handle = static_cast<u32>( m_entities.size() );
        m_entities.push_back( e );
        m_handles.emplace( e, handle );
        if( m_registry.all_of<scene::prefab_part>( e ) )
        {
            m_parts.insert( handle );
        }
        return handle;
    }

    u32 undo_history::parent_handle( entt::entity e ) const
    {
        const entt::entity parent = scene::parent_of( m_registry, e );
        return parent == entt::null ? undo_operation::no_handle : handle_of( parent );
    }

    undo_history::baseline undo_history::capture( const scene::entity_state_codec& codec, entt::entity e, u32 index ) const
    {
        return { .state = codec.capture( m_registry, m_components, e ), .parent = parent_handle( e ), .index = index };
    }

    void undo_history::refresh_order( const std::unordered_set<u32>& parents )
    {
        for( const u32 parent : parents )
        {
            u32 index = 0;
            const auto place = [ & ]( entt::entity child ) {
                if( const auto it = m_baseline.find( handle_of( child ) ); it != m_baseline.end() )
                {
                    it->second.index = index;
                }
                ++index;
            };
            if( parent == undo_operation::no_handle )
            {
                std::ranges::for_each( scene::roots( m_registry ), place );   // ルートの並び
                continue;
            }
            if( const entt::entity p = entity_of( parent ); m_registry.valid( p ) )
            {
                scene::for_each_child( m_registry, p, place );
            }
        }
    }

    void undo_history::capture_all()
    {
        // 消えたエンティティの番号を外す(番号は残し、null にする)
        for( auto it = m_handles.begin(); it != m_handles.end(); )
        {
            if( !m_registry.valid( it->first ) )
            {
                m_entities[ it->second ] = entt::null;
                it = m_handles.erase( it );
            }
            else
            {
                ++it;
            }
        }
        std::vector<entt::entity> alive;
        for( const auto [ e ] : std::as_const( m_registry ).storage<entt::entity>()->each() )
        {
            if( tracked( e ) )
            {
                alive.push_back( e );
                if( handle_of( e ) == undo_operation::no_handle )
                {
                    assign_handle( e );
                }
            }
        }
        m_baseline.clear();
        const scene::entity_state_codec codec( m_registry );
        std::unordered_map<entt::entity, u32> root_index;   // ルートの位置は 1 回で求める
        const std::vector<entt::entity> ordered = scene::roots( m_registry );
        for( u32 i = 0; i < ordered.size(); ++i )
        {
            root_index.emplace( ordered[ i ], i );
        }
        for( const entt::entity e : alive )
        {
            const auto root = root_index.find( e );
            m_baseline[ handle_of( e ) ] = capture( codec, e, root != root_index.end() ? root->second : scene::sibling_index( m_registry, e ) );
        }
    }

    void undo_history::refresh_roots( std::span<const entt::entity> parts, const scene::entity_state_codec& codec )
    {
        // パーツの値が変わったら、一番外のルートのコピー(プレハブの差分)を求め直す(ルートを消して戻すとき、差分ごと作り直すため)
        std::unordered_set<entt::entity> roots;
        for( entt::entity e : parts )
        {
            while( m_registry.valid( e ) && m_registry.all_of<scene::prefab_part>( e ) )
            {
                e = m_registry.get<scene::prefab_part>( e ).instance();
            }
            if( m_registry.valid( e ) && m_registry.all_of<scene::prefab_instance>( e ) )
            {
                roots.insert( e );
            }
        }
        for( const entt::entity root : roots )
        {
            if( const u32 handle = handle_of( root ); handle != undo_operation::no_handle && m_baseline.contains( handle ) )
            {
                m_baseline[ handle ].state = codec.capture( m_registry, m_components, root );
            }
        }
    }

    void undo_history::clear_pending() noexcept
    {
        m_changes.clear();
        m_created.clear();
        m_destroyed.clear();
    }

    // --- 記録 ---

    void undo_history::reset()
    {
        m_operations.clear();
        m_position = 0;
        capture_all();
        clear_pending();
    }

    void undo_history::update( bool interacting )
    {
        if( !interacting )
        {
            commit();
        }
    }

    void undo_history::commit()
    {
        if( !m_recording )
        {
            clear_pending();
            return;
        }
        if( m_changes.empty() && m_created.empty() && m_destroyed.empty() )
        {
            return;
        }
        const pending_changes pending = take_pending();

        // 作ったものに先に番号を付ける(親の番号を引けるように)
        for( const entt::entity e : pending.entities )
        {
            if( tracked( e ) && handle_of( e ) == undo_operation::no_handle )
            {
                assign_handle( e );
            }
        }

        const scene::entity_state_codec codec( m_registry );
        undo_operation operation;
        std::unordered_set<u32> affected;   // 子の並びが変わったかもしれない親(no_handle はルートの並び)
        if( pending.structure_changed )
        {
            affected.insert( undo_operation::no_handle );
        }
        for( const entt::entity e : pending.entities )
        {
            if( std::optional<record> r = record_change( e, codec, affected ) )
            {
                operation.records.push_back( std::move( *r ) );
            }
        }
        refresh_roots( changed_parts( operation ), codec );
        refresh_order( affected );   // 兄弟の位置がずれた分もコピーに合わせる
        if( operation.records.empty() )
        {
            return;
        }
        classify( operation );
        push( std::move( operation ) );
    }

    // 待っている変化を取り出す(作った順に。同じものは 1 回)
    undo_history::pending_changes undo_history::take_pending()
    {
        pending_changes pending;
        pending.structure_changed = !m_created.empty() || !m_destroyed.empty();   // ルートの並びの位置がずれたかもしれない
        std::unordered_set<entt::entity> seen;
        const auto add = [ & ]( entt::entity e ) {
            if( seen.insert( e ).second )
            {
                pending.entities.push_back( e );
            }
        };
        for( const entt::entity e : m_created )
        {
            add( e );
        }
        for( const entt::entity e : m_changes.entities() )
        {
            add( e );
        }
        for( const entt::entity e : m_destroyed )
        {
            add( e );
        }
        clear_pending();
        return pending;
    }

    // 1 つのエンティティの前(コピー)と今を比べて、変わっていれば記録を作り、コピーを今に合わせる。
    // 並びが変わったかもしれない親を affected に足す
    std::optional<record> undo_history::record_change( entt::entity e, const scene::entity_state_codec& codec,
                                                       std::unordered_set<u32>& affected )
    {
        const u32 handle = handle_of( e );
        if( handle == undo_operation::no_handle )
        {
            return std::nullopt;   // ウィジェット・作ってすぐ消したもの・保存しないもの
        }
        const bool alive = tracked( e );
        const bool part = m_parts.contains( handle );
        std::optional<baseline> before;
        if( const auto found = m_baseline.find( handle ); found != m_baseline.end() )
        {
            before = found->second;
        }
        std::optional<baseline> after;
        if( alive )
        {
            after = capture( codec, e, scene::sibling_index( m_registry, e ) );
        }
        else
        {
            m_handles.erase( e );
            m_entities[ handle ] = entt::null;
        }
        if( !before && !after )
        {
            return std::nullopt;
        }
        if( part && ( !before || !after ) )
        {
            // プレハブのパーツができた・消えた(ルートから作り直されるもの): コピーだけ合わせる
            if( after )
            {
                m_baseline[ handle ] = *after;
            }
            else
            {
                m_baseline.erase( handle );
                m_parts.erase( handle );
            }
            return std::nullopt;
        }
        if( before && after && before->state == after->state && before->parent == after->parent &&
            ( part || before->index == after->index ) )   // ウィジェットの並びはルートから決まる
        {
            return std::nullopt;
        }
        record r{ .handle = handle };
        if( before )
        {
            r.before = before->state;
            r.parent_before = before->parent;
            r.index_before = before->index;
            affected.insert( before->parent );
        }
        if( after )
        {
            r.after = after->state;
            r.parent_after = after->parent;
            r.index_after = part && before ? before->index : after->index;
            m_baseline[ handle ] = *after;
            affected.insert( after->parent );
        }
        else
        {
            m_baseline.erase( handle );
        }
        return r;
    }

    std::vector<entt::entity> undo_history::changed_parts( const undo_operation& operation ) const
    {
        std::vector<entt::entity> parts;
        for( const record& r : operation.records )
        {
            if( m_parts.contains( r.handle ) )
            {
                parts.push_back( entity_of( r.handle ) );
            }
        }
        return parts;
    }

    // 操作を積む(やり直しは捨て、数の上限を超えたら古いものから捨てる)
    void undo_history::push( undo_operation operation )
    {
        m_operations.erase( m_operations.begin() + static_cast<std::ptrdiff_t>( m_position ), m_operations.end() );
        m_operations.push_back( std::move( operation ) );
        ++m_position;
        if( m_operations.size() > m_limit )
        {
            m_operations.pop_front();
            --m_position;
        }
    }

    void undo_history::classify( undo_operation& operation )
    {
        std::set<std::string> changed;
        bool reparented = false;
        bool reordered = false;
        for( const record& r : operation.records )
        {
            if( !r.before )
            {
                operation.kind = undo_kind::create;
                return;
            }
            if( !r.after )
            {
                operation.kind = undo_kind::destroy;
                return;
            }
            reparented = reparented || r.parent_before != r.parent_after;
            reordered = reordered || r.index_before != r.index_after;
            for( const auto& [ name, value ] : r.before->components )
            {
                const std::string* now = r.after->find( name );
                if( now == nullptr || *now != value )
                {
                    changed.insert( name );
                }
            }
            for( const auto& [ name, value ] : r.after->components )
            {
                if( r.before->find( name ) == nullptr )
                {
                    changed.insert( name );
                }
            }
        }
        // 親の付け替え(keep_world で transform も変わる)
        if( reparented && ( changed.empty() || ( changed.size() == 1 && *changed.begin() == "transform" ) ) )
        {
            operation.kind = undo_kind::reparent;
        }
        else if( reordered && changed.empty() )
        {
            operation.kind = undo_kind::reorder;
        }
        else if( changed.size() == 1 && *changed.begin() == "name" )
        {
            operation.kind = undo_kind::rename;
        }
        else if( changed.size() == 1 && *changed.begin() == "transform" )
        {
            operation.kind = undo_kind::transform;
        }
        else if( changed.size() == 1 )
        {
            operation.kind = undo_kind::component;
            operation.component = *changed.begin();
        }
        else
        {
            operation.kind = undo_kind::edit;
        }
    }

    // --- 戻す・やり直す ---

    entt::entity undo_history::undo()
    {
        commit();
        if( !can_undo() )
        {
            return entt::null;
        }
        --m_position;
        return apply( m_operations[ m_position ], false );
    }

    entt::entity undo_history::redo()
    {
        commit();
        if( !can_redo() )
        {
            return entt::null;
        }
        ++m_position;
        return apply( m_operations[ m_position - 1 ], true );
    }

    entt::entity undo_history::apply( const undo_operation& operation, bool forward )
    {
        const scene::entity_state_codec codec( m_registry );
        entt::entity focus = entt::null;
        std::vector<std::pair<entt::entity, const record*>> placed;   // 親をつなぐもの
        const auto visit = [ & ]( const record& r ) {
            const std::optional<scene::entity_state>& target = forward ? r.after : r.before;
            const std::optional<scene::entity_state>& other = forward ? r.before : r.after;
            entt::entity e = entity_of( r.handle );
            if( !target )
            {
                if( m_registry.valid( e ) )
                {
                    m_registry.destroy( e );
                }
                if( e != entt::null )
                {
                    m_handles.erase( e );
                }
                m_entities[ r.handle ] = entt::null;
                m_baseline.erase( r.handle );
                return;
            }
            const bool recreated = !m_registry.valid( e );
            if( recreated )
            {
                if( other )
                {
                    return;   // 値を変えたものが無い(プレハブのパーツが作り直されたなど): 飛ばす
                }
                e = m_registry.create();
                m_entities[ r.handle ] = e;
                m_handles[ e ] = r.handle;
            }
            if( auto restored = codec.restore( *target, m_registry, m_components, e ); !restored )
            {
                log_error( "元に戻せません: {}", restored.error().message );
            }
            m_baseline[ r.handle ] = { .state = *target, .parent = forward ? r.parent_after : r.parent_before, .index = forward ? r.index_after : r.index_before };
            if( recreated || r.parent_before != r.parent_after || r.index_before != r.index_after )
            {
                placed.emplace_back( e, &r );
            }
            if( focus == entt::null )
            {
                focus = e;
            }
        };
        if( forward )
        {
            std::ranges::for_each( operation.records, visit );
        }
        else
        {
            std::for_each( operation.records.rbegin(), operation.records.rend(), visit );
        }
        // 親をつなぐ(作り直したものがそろってから。ローカルのトランスフォームは値として戻してある)
        std::unordered_set<u32> affected;
        for( const auto& [ e, r ] : placed )
        {
            const u32 parent = forward ? r->parent_after : r->parent_before;
            const entt::entity desired = parent == undo_operation::no_handle ? entt::entity( entt::null ) : entity_of( parent );
            if( m_registry.valid( e ) && scene::parent_of( m_registry, e ) != desired && m_registry.all_of<scene::transform>( e ) )
            {
                scene::set_parent( m_registry, e, desired, false );
            }
            affected.insert( r->parent_before );
            affected.insert( r->parent_after );
        }
        // 並びの位置を戻す(小さい位置から入れると、ほかの兄弟の並びが合っていれば元どおりになる)
        std::ranges::stable_sort( placed, {}, [ & ]( const auto& p ) { return forward ? p.second->index_after : p.second->index_before; } );
        for( const auto& [ e, r ] : placed )
        {
            if( m_registry.valid( e ) && !m_parts.contains( r->handle ) )
            {
                scene::move_to_index( m_registry, e, forward ? r->index_after : r->index_before );
            }
        }
        refresh_order( affected );
        std::vector<entt::entity> changed;
        for( const record& r : operation.records )
        {
            if( m_parts.contains( r.handle ) )
            {
                changed.push_back( entity_of( r.handle ) );
            }
        }
        refresh_roots( changed, scene::entity_state_codec( m_registry ) );
        clear_pending();   // 戻した変化は記録しない
        return m_registry.valid( focus ) ? focus : entt::entity( entt::null );
    }

    // --- 再生 ---

    void undo_history::set_recording( bool recording )
    {
        if( !recording && m_recording )
        {
            commit();
        }
        m_recording = recording;
        clear_pending();
    }

    void undo_history::remap( std::span<const std::pair<entt::entity, entt::entity>> moved )
    {
        std::vector<std::pair<u32, entt::entity>> changes;
        for( const auto& [ before, now ] : moved )
        {
            if( const u32 handle = handle_of( before ); handle != undo_operation::no_handle )
            {
                changes.emplace_back( handle, now );
            }
        }
        for( const auto& change : changes )
        {
            m_handles.erase( m_entities[ change.first ] );
        }
        for( const auto& [ handle, now ] : changes )
        {
            m_entities[ handle ] = now;
            m_handles[ now ] = handle;
        }
        capture_all();
        clear_pending();
    }
}
