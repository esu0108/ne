#include "ne/scene/scene.h"

#include "ne/scene/entity_set.h"

#include "scene/component_access.h"

namespace ne::scene
{
    glm::mat4 transform::matrix() const
    {
        glm::mat4 m = glm::mat4_cast( rotation );
        m[ 0 ] *= scale.x;
        m[ 1 ] *= scale.y;
        m[ 2 ] *= scale.z;
        m[ 3 ] = glm::vec4( position, 1.0f );
        return m;
    }

    transform interpolate( const transform& a, const transform& b, float alpha )
    {
        return { .position = glm::mix( a.position, b.position, alpha ),
                 .rotation = glm::slerp( a.rotation, b.rotation, alpha ),   // GLM の slerp は内積が負なら反転して近い側を通る
                 .scale = glm::mix( a.scale, b.scale, alpha ) };
    }

    scene::scene()
    {
        m_connections.emplace_back( m_registry.on_construct<transform>().connect<&scene::record_move>( *this ) );
        m_connections.emplace_back( m_registry.on_update<transform>().connect<&scene::record_move>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<transform>().connect<&scene::release_transform>( *this ) );
        m_connections.emplace_back( m_registry.on_construct<world_transform>().connect<&scene::record_world_change>( *this ) );
        m_connections.emplace_back( m_registry.on_update<world_transform>().connect<&scene::record_world_change>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<world_transform>().connect<&scene::record_move>( *this ) );   // 外されたら作り直す
        m_connections.emplace_back( m_registry.on_construct<mesh_renderer>().connect<&scene::record_change>( *this ) );
        m_connections.emplace_back( m_registry.on_update<mesh_renderer>().connect<&scene::record_change>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<mesh_renderer>().connect<&scene::record_removal>( *this ) );
        m_connections.emplace_back( m_registry.on_construct<lightmap_instance>().connect<&scene::record_change>( *this ) );
        m_connections.emplace_back( m_registry.on_update<lightmap_instance>().connect<&scene::record_change>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<lightmap_instance>().connect<&scene::record_change>( *this ) );
    }

    scene::~scene() = default;   // m_connections が先に外れ、それから registry が壊れる

    void scene::record_change( entt::registry&, entt::entity entity )
    {
        m_dirty.add( entity );
    }

    void scene::record_move( entt::registry&, entt::entity entity )
    {
        m_moved.add( entity );
    }

    // world_transform の変化は、描画されるもの(mesh_renderer を持つもの)だけを記録する(カメラなどは差分に入れない)
    void scene::record_world_change( entt::registry& entities, entt::entity entity )
    {
        if( entities.all_of<mesh_renderer>( entity ) )
        {
            record_change( entities, entity );
        }
    }

    void scene::release_transform( entt::registry& entities, entt::entity entity )
    {
        entities.remove<world_transform>( entity );   // record_move() が記録するので、その後に外す
        m_moved.remove( entity );
        if( entities.all_of<mesh_renderer>( entity ) )
        {
            record_removal( entities, entity );
        }
    }

    void scene::record_removal( entt::registry&, entt::entity entity )
    {
        // 破棄の通知はコンポーネントが外れる前に来る。差分では「描画対象でなくなった」として扱う
        m_dirty.remove( entity );
        m_removed.push_back( entity );
    }

    // root とその子孫の world_transform を求める(root の親の world_transform は求め終わっている)
    void scene::update_subtree( entt::entity root )
    {
        m_stack.clear();
        m_stack.push_back( root );
        while( !m_stack.empty() )
        {
            const entt::entity e = m_stack.back();
            m_stack.pop_back();
            const transform* t = m_registry.try_get<transform>( e );
            if( t == nullptr )
            {
                continue;   // transform の無い子(とその子孫)は求めない
            }
            const entt::entity parent = parent_of( m_registry, e );
            const world_transform* parent_world = parent != entt::null ? m_registry.try_get<world_transform>( parent ) : nullptr;
            detail::scene_component_access::write_world( m_registry, e, parent_world ? parent_world->matrix() * t->matrix() : t->matrix() );
            ++m_updated;
            for_each_child( m_registry, e, [ & ]( entt::entity child ) { m_stack.push_back( child ); } );
        }
    }

    u32 scene::update_world_transforms()
    {
        m_updated = 0;
        for( const entt::entity entity : m_moved )
        {
            if( !m_registry.valid( entity ) )
            {
                continue;
            }
            // 祖先も変わっていれば、祖先から求めるときに一緒に求まる
            bool ancestor_moved = false;
            for( entt::entity p = parent_of( m_registry, entity ); p != entt::null && !ancestor_moved; p = parent_of( m_registry, p ) )
            {
                ancestor_moved = m_moved.contains( p );
            }
            if( !ancestor_moved )
            {
                update_subtree( entity );
            }
        }
        m_moved.clear();
        return m_updated;
    }

    scene_delta scene::extract_changes()
    {
        update_world_transforms();

        scene_delta delta;
        delta.removed = std::move( m_removed );
        m_removed.clear();

        delta.updated.reserve( m_dirty.size() );
        for( const entt::entity entity : m_dirty )
        {
            if( !m_registry.valid( entity ) )
            {
                delta.removed.push_back( entity );
                continue;
            }
            const auto* w = m_registry.try_get<world_transform>( entity );
            const auto* r = m_registry.try_get<mesh_renderer>( entity );
            if( !w || !r || !r->mesh )   // メッシュの参照が空なら描画対象ではない
            {
                delta.removed.push_back( entity );
                continue;
            }
            const auto* lightmap = m_registry.try_get<lightmap_instance>( entity );
            delta.updated.push_back( { entity, w->matrix(), r->mesh, r->materials, r->cast_shadows, r->static_object, r->ground,
                                       lightmap ? std::optional( *lightmap ) : std::nullopt } );
        }
        m_dirty.clear();
        return delta;
    }
}
