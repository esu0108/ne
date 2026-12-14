#include "support/prefab_library.h"
#include "support/wait.h"

#include "ne/scene/prefab.h"

#include <chrono>
#include <span>
#include <thread>

namespace ne::test
{
    prefab_library::prefab_library() : m_jobs( job::scheduler::create( { .worker_threads = 1 } ).value() ) {}

    prefab_library::~prefab_library() = default;

    void prefab_library::add( const guid& id, std::string_view file, std::string_view text )
    {
        m_folder.add( id, "scene", file, std::as_bytes( std::span( text ) ) );
    }

    void prefab_library::open( scene::component_registry& components )
    {
        m_folder.finish();
        m_database.emplace( asset::asset_database::load( m_folder.path() ).value() );
        m_scenes.emplace( *m_database, *m_jobs );
        components.types().asset_loader<scene::scene_document>( [ this ]( const guid& id ) { return m_scenes->load( id ); } );
    }

    scene::scene_asset prefab_library::load( const guid& id )
    {
        return m_scenes->load( id );
    }

    void prefab_library::build( entt::registry& registry, const scene::component_registry& components )
    {
        const auto waiting = [ & ] {
            for( const auto [ e, instance ] : registry.view<scene::prefab_instance>().each() )
            {
                if( !instance.built )
                {
                    return true;
                }
            }
            return false;
        };
        test::pump_until( [ & ] { return !waiting(); }, [ & ] {
            m_scenes->update();
            scene::build_prefab_instances( registry, components );
            if( waiting() )
            {
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
        } );
    }
}
