#include "ne/scene/hierarchy.h"

#include "scene/component_access.h"

#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ne::scene
{
    glm::vec3 world_transform::forward() const noexcept
    {
        return glm::normalize( -glm::vec3( m_matrix[ 2 ] ) );
    }

    transform world_transform::decompose() const noexcept
    {
        return scene::decompose( m_matrix );
    }

    transform decompose( const glm::mat4& matrix ) noexcept
    {
        transform t;
        t.position = glm::vec3( matrix[ 3 ] );
        t.scale = glm::vec3( glm::length( glm::vec3( matrix[ 0 ] ) ), glm::length( glm::vec3( matrix[ 1 ] ) ), glm::length( glm::vec3( matrix[ 2 ] ) ) );
        glm::mat3 rotation( 1.0f );
        for( int axis = 0; axis < 3; ++axis )
        {
            if( t.scale[ axis ] > 0.0f )
            {
                rotation[ axis ] = glm::vec3( matrix[ axis ] ) / t.scale[ axis ];
            }
        }
        t.rotation = glm::normalize( glm::quat_cast( rotation ) );
        return t;
    }

    namespace
    {
        using access = detail::scene_component_access;
        using detail::hierarchy_links;

        // entity を親の子の並びから外す(entity の hierarchy は残す)
        void unlink( entt::registry& registry, hierarchy_links& h )
        {
            if( h.previous != entt::null )
            {
                access::existing_links( registry, h.previous ).next = h.next;
            }
            else if( h.parent != entt::null )
            {
                access::existing_links( registry, h.parent ).first_child = h.next;
            }
            if( h.next != entt::null )
            {
                access::existing_links( registry, h.next ).previous = h.previous;
            }
            h.parent = h.next = h.previous = entt::null;
        }

        // 外してある child を parent の子の並びの before の前(entt::null なら最後)に入れる(parent の hierarchy は作ってある)
        void link_before( entt::registry& registry, entt::entity child, entt::entity parent, entt::entity before )
        {
            hierarchy_links& p = access::existing_links( registry, parent );
            hierarchy_links& linked = access::existing_links( registry, child );
            linked.parent = parent;
            linked.ordered = false;   // ルートの並びのキーは捨てる
            if( before != entt::null )
            {
                hierarchy_links& b = access::existing_links( registry, before );
                linked.next = before;
                linked.previous = b.previous;
                if( b.previous != entt::null )
                {
                    access::existing_links( registry, b.previous ).next = child;
                }
                else
                {
                    p.first_child = child;
                }
                b.previous = child;
                return;
            }
            if( p.first_child == entt::null )
            {
                p.first_child = child;
                return;
            }
            entt::entity last = p.first_child;
            while( access::existing_links( registry, last ).next != entt::null )
            {
                last = access::existing_links( registry, last ).next;
            }
            access::existing_links( registry, last ).next = child;
            linked.previous = last;
        }

        // hierarchy が外れる(エンティティを消す・remove<hierarchy>())とき: 並びから外し、自分と子をルートにする。ワールドのトランスフォームは、
        // 今のローカルから求めて保つ。registry は hierarchy より先に transform の置き場を作っている(set_parent は transform を持つ子にしか
        // 付けない)ので、消すときは hierarchy が先に外れ、ここでは親の transform がまだ読める
        void release_hierarchy( entt::registry& registry, entt::entity entity )
        {
            hierarchy_links& h = access::existing_links( registry, entity );
            for( entt::entity child = h.first_child; child != entt::null; )   // 先に子を外す(entity の親をたどれるうちに)
            {
                hierarchy_links& c = access::existing_links( registry, child );
                const entt::entity next = c.next;
                const glm::mat4 world = world_matrix( registry, child );
                c.parent = c.next = c.previous = entt::null;
                registry.patch<transform>( child, [ & ]( transform& t ) { t = decompose( world ); } );
                child = next;
            }
            h.first_child = entt::null;
            // 自分もルートになる。ワールドのトランスフォームを保つ(transform の patch で scene と物理にも知らせる。消している途中のエンティティでも害は無い)
            const bool had_parent = h.parent != entt::null && registry.all_of<transform>( entity );
            const glm::mat4 world = had_parent ? world_matrix( registry, entity ) : glm::mat4( 1.0f );
            unlink( registry, h );
            if( had_parent )
            {
                registry.patch<transform>( entity, [ & ]( transform& t ) { t = decompose( world ); } );
            }
        }

        // 後片付けを registry につなぐ(EnTT の connect は同じ関数をつなぎ直すだけなので、何度呼んでも1つ)
        void connect_cleanup( entt::registry& registry )
        {
            registry.on_destroy<hierarchy>().connect<&release_hierarchy>();
        }

        bool is_self_or_descendant( const entt::registry& registry, entt::entity ancestor, entt::entity entity )
        {
            for( entt::entity e = entity; e != entt::null; e = parent_of( registry, e ) )
            {
                if( e == ancestor )
                {
                    return true;
                }
            }
            return false;
        }
    }

    double root_order( const entt::registry& registry, entt::entity entity ) noexcept
    {
        if( const hierarchy* h = registry.try_get<hierarchy>( entity ); h != nullptr && access::links_of( *h ).ordered )
        {
            return access::links_of( *h ).order;
        }
        return static_cast<double>( entt::to_entity( entity ) );
    }

    std::vector<entt::entity> roots( const entt::registry& registry )
    {
        std::vector<std::pair<double, entt::entity>> keyed;
        for( const auto [ e ] : registry.storage<entt::entity>()->each() )
        {
            if( parent_of( registry, e ) == entt::null )
            {
                keyed.emplace_back( root_order( registry, e ), e );
            }
        }
        std::ranges::sort( keyed, []( const auto& a, const auto& b ) {
            return a.first != b.first ? a.first < b.first : entt::to_entity( a.second ) < entt::to_entity( b.second );
        } );
        std::vector<entt::entity> out;
        out.reserve( keyed.size() );
        for( const auto& k : keyed )
        {
            out.push_back( k.second );
        }
        return out;
    }

    namespace
    {
        void set_root_order( entt::registry& registry, entt::entity e, double order )
        {
            hierarchy_links& h = access::links( registry, e );
            h.ordered = true;
            h.order = order;
        }

        // ルートの e(transform を持つ)を、ルートの並びの before の前(entt::null なら最後)に入れる
        void place_root( entt::registry& registry, entt::entity e, entt::entity before )
        {
            std::vector<entt::entity> list = roots( registry );
            std::erase( list, e );
            const auto at = before == entt::null ? list.end() : std::ranges::find( list, before );
            const std::size_t index = static_cast<std::size_t>( at - list.begin() );
            const auto key = [ & ]( std::size_t i ) { return root_order( registry, list[ i ] ); };
            double order = 0.0;
            if( list.empty() )
            {
                order = 0.0;
            }
            else if( index == 0 )
            {
                order = key( 0 ) - 1.0;
            }
            else if( index >= list.size() )
            {
                order = key( list.size() - 1 ) + 1.0;
            }
            else
            {
                const double low = key( index - 1 );
                const double high = key( index );
                order = low + ( high - low ) * 0.5;
                if( !( order > low && order < high ) )
                {
                    // 間に入る値が無い(キーが同じか、詰まった): ルートを 0, 1, 2… に付け直す
                    for( std::size_t i = 0; i < list.size(); ++i )
                    {
                        if( registry.all_of<transform>( list[ i ] ) )
                        {
                            set_root_order( registry, list[ i ], static_cast<double>( i < index ? i : i + 1 ) );
                        }
                    }
                    order = static_cast<double>( index );
                }
            }
            set_root_order( registry, e, order );
        }
    }

    entt::entity parent_of( const entt::registry& registry, entt::entity entity ) noexcept
    {
        const hierarchy* h = registry.try_get<hierarchy>( entity );
        return h ? h->parent() : entt::null;
    }

    entt::entity find_by_name( const entt::registry& registry, std::string_view name )
    {
        entt::entity found = entt::null;
        for( const auto [ e, n ] : registry.view<entity_name>().each() )
        {
            if( n.value == name && ( found == entt::null || entt::to_entity( e ) < entt::to_entity( found ) ) )
            {
                found = e;
            }
        }
        return found;
    }

        glm::mat4 parent_world_matrix( const entt::registry& registry, entt::entity entity )
    {
        const entt::entity parent = parent_of( registry, entity );
        return parent != entt::null ? world_matrix( registry, parent ) : glm::mat4( 1.0f );
    }

    glm::mat4 world_matrix( const entt::registry& registry, entt::entity entity )
    {
        const transform* t = registry.try_get<transform>( entity );
        const glm::mat4 local = t ? t->matrix() : glm::mat4( 1.0f );
        const entt::entity parent = parent_of( registry, entity );
        return parent != entt::null ? world_matrix( registry, parent ) * local : local;
    }

    transform world_pose( const entt::registry& registry, entt::entity entity )
    {
        if( parent_of( registry, entity ) == entt::null )
        {
            const transform* t = registry.try_get<transform>( entity );
            return t ? *t : transform{};
        }
        return decompose( world_matrix( registry, entity ) );
    }

    bool set_parent( entt::registry& registry, entt::entity child, entt::entity parent, bool keep_world, entt::entity before )
    {
        if( !registry.valid( child ) || !registry.all_of<transform>( child ) )
        {
            return false;
        }
        if( parent != entt::null && ( !registry.valid( parent ) || is_self_or_descendant( registry, child, parent ) ) )
        {
            return false;   // 循環になる
        }
        if( before != entt::null && ( before == child || !registry.valid( before ) || parent_of( registry, before ) != parent ) )
        {
            return false;   // before は parent の子(parent が null ならルート。child 以外)
        }
        const entt::entity old_parent = parent_of( registry, child );
        if( old_parent == parent && parent == entt::null )
        {
            if( before != entt::null )
            {
                place_root( registry, child, before );   // ルートの並びだけ変える
                registry.patch<transform>( child );
            }
            return true;
        }
        if( old_parent == parent )
        {
            if( before != entt::null && access::existing_links( registry, child ).next != before )
            {
                // 同じ親の中で並びだけ変える(ワールドのトランスフォームは変わらない)
                unlink( registry, access::links( registry, child ) );
                link_before( registry, child, parent, before );
                registry.patch<transform>( child );   // 並びが変わったことを知らせる(エディタの履歴)
            }
            return true;
        }
        const glm::mat4 world = world_matrix( registry, child );

        unlink( registry, access::links( registry, child ) );
        if( parent != entt::null )
        {
            connect_cleanup( registry );
            (void)access::links( registry, parent );
            link_before( registry, child, parent, before );
        }
        else
        {
            place_root( registry, child, before );   // ルートの並びの before の前か最後
        }

        // ローカルを直す。直さなくても patch する(親が変わったことを scene と物理に知らせる)
        registry.patch<transform>( child, [ & ]( transform& t ) {
            if( keep_world )
            {
                const transform local = decompose( glm::inverse( parent_world_matrix( registry, child ) ) * world );
                t.position = local.position;
                t.rotation = local.rotation;
                t.scale = local.scale;
            }
        } );
        return true;
    }

    void detach( entt::registry& registry, entt::entity child, bool keep_world )
    {
        (void)set_parent( registry, child, entt::null, keep_world );
    }

    u32 sibling_index( const entt::registry& registry, entt::entity entity )
    {
        const hierarchy* h = registry.try_get<hierarchy>( entity );
        if( h == nullptr || h->parent() == entt::null )
        {
            const std::vector<entt::entity> list = roots( registry );
            return static_cast<u32>( std::ranges::find( list, entity ) - list.begin() );
        }
        u32 index = 0;
        for( entt::entity e = h->previous(); e != entt::null; e = registry.get<hierarchy>( e ).previous() )
        {
            ++index;
        }
        return index;
    }

    entt::entity child_at( const entt::registry& registry, entt::entity parent, u32 index )
    {
        if( parent == entt::null )
        {
            const std::vector<entt::entity> list = roots( registry );
            return index < list.size() ? list[ index ] : entt::entity( entt::null );
        }
        const hierarchy* h = registry.try_get<hierarchy>( parent );
        entt::entity e = h ? h->first_child() : entt::null;
        for( ; e != entt::null && index > 0; --index )
        {
            e = registry.get<hierarchy>( e ).next();
        }
        return e;
    }

    bool move_to_index( entt::registry& registry, entt::entity entity, u32 index )
    {
        if( !registry.valid( entity ) || !registry.all_of<transform>( entity ) )
        {
            return false;
        }
        const entt::entity parent = parent_of( registry, entity );
        if( parent == entt::null )
        {
            std::vector<entt::entity> list = roots( registry );
            const auto at = std::ranges::find( list, entity );
            if( at != list.end() && static_cast<u32>( at - list.begin() ) == index )
            {
                return true;
            }
            std::erase( list, entity );
            place_root( registry, entity, index < list.size() ? list[ index ] : entt::entity( entt::null ) );
            registry.patch<transform>( entity );   // 並びが変わったことを知らせる
            return true;
        }
        if( sibling_index( registry, entity ) == index )
        {
            return true;
        }
        // entity を抜いた並びで index 番目の前に入れる
        unlink( registry, access::links( registry, entity ) );
        link_before( registry, entity, parent, child_at( registry, parent, index ) );
        registry.patch<transform>( entity );   // 並びが変わったことを知らせる
        return true;
    }

    void append_roots( entt::registry& registry, std::span<const entt::entity> entities )
    {
        std::vector<entt::entity> placing;
        for( const entt::entity e : entities )
        {
            if( registry.valid( e ) && parent_of( registry, e ) == entt::null && registry.all_of<transform>( e ) )
            {
                placing.push_back( e );
            }
        }
        if( placing.empty() )
        {
            return;   // プレハブのパーツのように、みな親を持つ
        }
        const std::unordered_set<entt::entity> adding( entities.begin(), entities.end() );
        double next = 0.0;
        bool any = false;
        for( const auto [ e ] : std::as_const( registry ).storage<entt::entity>()->each() )
        {
            if( parent_of( registry, e ) == entt::null && !adding.contains( e ) )
            {
                next = any ? std::max( next, root_order( registry, e ) + 1.0 ) : root_order( registry, e ) + 1.0;
                any = true;
            }
        }
        for( const entt::entity e : placing )
        {
            set_root_order( registry, e, next );
            next += 1.0;
        }
    }

    void destroy_recursive( entt::registry& registry, entt::entity entity )
    {
        if( !registry.valid( entity ) )
        {
            return;
        }
        // 子から消す(親を消したときに子を外す処理が働かないように)
        std::vector<entt::entity> order{ entity };
        for( std::size_t i = 0; i < order.size(); ++i )
        {
            for_each_child( registry, order[ i ], [ & ]( entt::entity child ) { order.push_back( child ); } );
        }
        for( auto it = order.rbegin(); it != order.rend(); ++it )
        {
            registry.destroy( *it );
        }
    }
}
