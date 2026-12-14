#include "ne/anim/deformations.h"

#include "ne/anim/components.h"
#include "ne/scene/components.h"
#include "ne/scene/scene.h"

#include <entt/entity/registry.hpp>

namespace ne::anim
{
    void extract_deformations( const entt::registry& registry, scene::scene_delta& delta )
    {
        for( const auto [ entity, weights, renderer ] : registry.view<const scene::morph_weights, const scene::mesh_renderer>().each() )
        {
            if( weights.weights.empty() || !renderer.mesh )
            {
                continue;
            }
            delta.morphs.push_back( { entity, static_cast<u32>( delta.morph_weights.size() ), static_cast<u32>( weights.weights.size() ) } );
            delta.morph_weights.insert( delta.morph_weights.end(), weights.weights.begin(), weights.weights.end() );
        }
        for( const auto [ entity, p, renderer ] : registry.view<const pose, const scene::mesh_renderer>().each() )
        {
            if( p.skin().empty() || !renderer.mesh )
            {
                continue;
            }
            delta.skins.push_back( { entity, static_cast<u32>( delta.skin_matrices.size() ), static_cast<u32>( p.skin().size() ) } );
            delta.skin_matrices.insert( delta.skin_matrices.end(), p.skin().begin(), p.skin().end() );
        }
    }
}
