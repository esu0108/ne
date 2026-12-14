#include "ne/anim/components.h"

#include "anim/component_registration.h"

#include "ne/scene/component_registry.h"

#include <algorithm>

namespace ne::anim
{
    void animator::play( const clip_asset& clip, const play_desc& desc )
    {
        const float rate = desc.fade > 0.0f ? 1.0f / desc.fade : 0.0f;
        animation_layer* existing = nullptr;
        for( animation_layer& layer : layers )
        {
            if( layer.clip == clip && existing == nullptr )
            {
                existing = &layer;
                continue;
            }
            layer.target_weight = 0.0f;
            layer.fade_speed = rate;
            if( rate == 0.0f )
            {
                layer.weight = 0.0f;
            }
        }

        animation_layer next{ .clip = clip, .time = desc.start_time, .speed = desc.speed, .weight = rate > 0.0f ? 0.0f : 1.0f,
                              .loop = desc.loop, .target_weight = 1.0f, .fade_speed = rate };
        if( existing != nullptr )
        {
            // 消えかけていた同じクリップを戻す(時間はそのまま)
            next.time = existing->time;
            next.weight = rate > 0.0f ? existing->weight : 1.0f;
            *existing = std::move( next );
        }
        else
        {
            layers.push_back( std::move( next ) );
        }
        if( rate == 0.0f )
        {
            std::erase_if( layers, []( const animation_layer& l ) { return l.target_weight == 0.0f; } );
        }
    }

    void animator::stop( float fade )
    {
        if( fade <= 0.0f )
        {
            layers.clear();
            return;
        }
        for( animation_layer& layer : layers )
        {
            layer.target_weight = 0.0f;
            layer.fade_speed = 1.0f / fade;
        }
    }

    void register_components( scene::component_registry& components )
    {
        components.types()
            .structure<animation_layer>( "animation_layer" )
            .field<&animation_layer::clip>( "clip" )
            .field<&animation_layer::time>( "time" )
            .field<&animation_layer::speed>( "speed" )
            .field<&animation_layer::weight>( "weight" )
            .field<&animation_layer::loop>( "loop" )
            .field<&animation_layer::target_weight>( "target_weight" )
            .field<&animation_layer::fade_speed>( "fade_speed" );
        components.component<animator>( "animator" ).field<&animator::skeleton>( "skeleton" ).field<&animator::layers>( "layers" );
        detail::register_spring_bone_components( components );
        detail::register_joint_attachment_components( components );
    }
}
