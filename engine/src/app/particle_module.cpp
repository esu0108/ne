#include "ne/app/particle_module.h"

#include "ne/app/runtime.h"
#include "ne/core/log.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cmath>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_particle_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<particle_module>( rt ) );
        }

        // キーを time の順に並べ(同じ time は並びの順)、先頭から max_particle_curve_keys 個を選ぶ。空なら fallback の 1 つ
        // (time を 0〜1 に収めるなどの整えは render::particle_system がする)
        template <class T, class Key, class Value>
        render::particle_curve<T> curve_from( const std::vector<Key>& keys, Value value_of, T fallback )
        {
            std::vector<const Key*> sorted;
            sorted.reserve( keys.size() );
            for( const Key& key : keys )
            {
                sorted.push_back( &key );
            }
            std::ranges::stable_sort( sorted, []( const Key* a, const Key* b ) { return a->time < b->time; } );
            render::particle_curve<T> curve;
            curve.count = static_cast<u32>( std::min<std::size_t>( sorted.size(), render::max_particle_curve_keys ) );
            if( curve.count == 0 )
            {
                curve.count = 1;
                curve.values[ 0 ] = fallback;
                return curve;
            }
            for( u32 i = 0; i < curve.count; ++i )
            {
                curve.times[ i ] = sorted[ i ]->time;
                curve.values[ i ] = value_of( *sorted[ i ] );
            }
            return curve;
        }
    }

    const module_type particle_module::type{ "ne.particles", &create_particle_module };

    u32 particles_to_spawn( const scene::particle_emitter& emitter, particle_emitter_state& state, float delta_time )
    {
        if( !( delta_time > 0.0f ) )
        {
            return 0;
        }
        u32 burst = 0;
        if( !state.started )
        {
            state.started = true;
            burst = emitter.burst;
        }
        const float amount = std::max( emitter.rate, 0.0f ) * delta_time + state.carry;
        const float whole = std::floor( amount );
        state.carry = amount - whole;
        // 1 フレームに出せるのは上限まで(先に float で抑えてから整数にする)
        const float limit = static_cast<float>( emitter.max_particles );
        const u32 steady = static_cast<u32>( std::min( whole, limit ) );
        return static_cast<u32>( std::min<u64>( u64( burst ) + steady, emitter.max_particles ) );
    }

    render::particle_settings particle_settings_from( const scene::particle_emitter& emitter )
    {
        const glm::vec4 brightness( emitter.intensity, emitter.intensity, emitter.intensity, 1.0f );
        return { .capacity = emitter.max_particles,
                 .shape = emitter.shape,
                 .radius = emitter.radius,
                 .angle = emitter.angle,
                 .box_size = emitter.box_size,
                 .speed_min = emitter.speed_min,
                 .speed_max = emitter.speed_max,
                 .lifetime_min = emitter.lifetime_min,
                 .lifetime_max = emitter.lifetime_max,
                 .acceleration = emitter.acceleration,
                 .drag = emitter.drag,
                 .noise_strength = emitter.noise_strength,
                 .noise_frequency = emitter.noise_frequency,
                 .noise_scroll = emitter.noise_scroll,
                 .collision = emitter.collision,
                 .bounce = emitter.bounce,
                 .friction = emitter.friction,
                 .collision_thickness = emitter.collision_thickness,
                 .space = emitter.simulation_space,
                 .size = curve_from( emitter.size_over_life, []( const scene::particle_size_key& key ) { return key.size; }, 0.1f ),
                 .color = curve_from( emitter.color_over_life,
                                      [ & ]( const scene::particle_color_key& key ) { return key.color * brightness; }, brightness ),
                 .rotation_min = emitter.rotation_min,
                 .rotation_max = emitter.rotation_max,
                 .spin_min = emitter.spin_min,
                 .spin_max = emitter.spin_max,
                 .texture = emitter.texture,
                 .flipbook_columns = emitter.flipbook_columns,
                 .flipbook_rows = emitter.flipbook_rows,
                 .flipbook_mode = emitter.flipbook_mode,
                 .flipbook_fps = emitter.flipbook_fps,
                 .flipbook_random_start = emitter.flipbook_random_start,
                 .blend = emitter.blend,
                 .soft_distance = emitter.soft_distance,
                 .lit = emitter.lit,
                 .scattering = emitter.scattering,
                 .emission = emitter.emission };
    }

    void register_particle_components( scene::component_registry& components )
    {
        using scene::particle_emitter;
        components.types().enumeration<scene::particle_shape>( "particle_shape", { { "point", scene::particle_shape::point },
                                                                                   { "sphere", scene::particle_shape::sphere },
                                                                                   { "cone", scene::particle_shape::cone },
                                                                                   { "box", scene::particle_shape::box } } );
        components.types().enumeration<scene::particle_blend>(
            "particle_blend", { { "additive", scene::particle_blend::additive }, { "alpha", scene::particle_blend::alpha } } );
        components.types().enumeration<scene::particle_collision>( "particle_collision", { { "none", scene::particle_collision::none },
                                                                                           { "bounce", scene::particle_collision::bounce },
                                                                                           { "kill", scene::particle_collision::kill } } );
        components.types().enumeration<scene::particle_space>(
            "particle_space", { { "world", scene::particle_space::world }, { "local", scene::particle_space::local } } );
        components.types().enumeration<scene::particle_flipbook_mode>(
            "particle_flipbook_mode", { { "over_life", scene::particle_flipbook_mode::over_life }, { "fps", scene::particle_flipbook_mode::fps } } );
        components.types()
            .structure<scene::particle_color_key>( "particle_color_key" )
            .field<&scene::particle_color_key::time>( "time" )
            .editor( "range:0:1" )
            .field<&scene::particle_color_key::color>( "color" )
            .editor( scene::field_editors::color );
        components.types()
            .structure<scene::particle_size_key>( "particle_size_key" )
            .field<&scene::particle_size_key::time>( "time" )
            .editor( "range:0:1" )
            .field<&scene::particle_size_key::size>( "size" );
        components.component<particle_emitter>( "particle_emitter", { .marker = true } )
            .field<&particle_emitter::max_particles>( "max_particles" )
            .field<&particle_emitter::rate>( "rate" )
            .field<&particle_emitter::burst>( "burst" )
            .field<&particle_emitter::lifetime_min>( "lifetime_min" )
            .field<&particle_emitter::lifetime_max>( "lifetime_max" )
            .field<&particle_emitter::shape>( "shape" )
            .field<&particle_emitter::radius>( "radius" )
            .field<&particle_emitter::angle>( "angle" )
            .editor( "range:0:3.14159" )
            .field<&particle_emitter::box_size>( "box_size" )
            .field<&particle_emitter::speed_min>( "speed_min" )
            .field<&particle_emitter::speed_max>( "speed_max" )
            .field<&particle_emitter::acceleration>( "acceleration" )
            .field<&particle_emitter::drag>( "drag" )
            .field<&particle_emitter::noise_strength>( "noise_strength" )
            .field<&particle_emitter::noise_frequency>( "noise_frequency" )
            .field<&particle_emitter::noise_scroll>( "noise_scroll" )
            .field<&particle_emitter::collision>( "collision" )
            .field<&particle_emitter::bounce>( "bounce" )
            .field<&particle_emitter::friction>( "friction" )
            .editor( "range:0:1" )
            .field<&particle_emitter::collision_thickness>( "collision_thickness" )
            .field<&particle_emitter::simulation_space>( "simulation_space" )
            .field<&particle_emitter::color_over_life>( "color_over_life" )
            .field<&particle_emitter::size_over_life>( "size_over_life" )
            .field<&particle_emitter::intensity>( "intensity" )
            .field<&particle_emitter::rotation_min>( "rotation_min" )
            .field<&particle_emitter::rotation_max>( "rotation_max" )
            .field<&particle_emitter::spin_min>( "spin_min" )
            .field<&particle_emitter::spin_max>( "spin_max" )
            .field<&particle_emitter::texture>( "texture" )
            .field<&particle_emitter::flipbook_columns>( "flipbook_columns" )
            .field<&particle_emitter::flipbook_rows>( "flipbook_rows" )
            .field<&particle_emitter::flipbook_mode>( "flipbook_mode" )
            .field<&particle_emitter::flipbook_fps>( "flipbook_fps" )
            .field<&particle_emitter::flipbook_random_start>( "flipbook_random_start" )
            .field<&particle_emitter::blend>( "blend" )
            .field<&particle_emitter::soft_distance>( "soft_distance" )
            .field<&particle_emitter::lit>( "lit" )
            .field<&particle_emitter::scattering>( "scattering" )
            .editor( "range:-0.9:0.9" )
            .field<&particle_emitter::emission>( "emission" );
    }

    particle_module::particle_module( runtime& rt ) : m_system( std::make_unique<render::particle_system>( rt.device() ) )
    {
        scene::component_registry& components = rt.components();
        register_particle_components( components );
        components.types().asset_loader<render::gpu_texture>( [ &textures = rt.textures() ]( const guid& id ) { return textures.load( id ); } );
    }

    particle_module::~particle_module() = default;

    void particle_module::extract( const module_extract_context& context )
    {
        packet& out = m_packets[ context.packet_index ];
        out.frame = context.frame;
        out.generation = m_generation;
        out.delta_time = context.delta_time;
        m_time += std::max( context.delta_time, 0.0f );
        out.time = static_cast<float>( m_time );
        out.emitters.clear();
        const auto emitters = context.registry.view<scene::particle_emitter>();
        for( const entt::entity entity : emitters )
        {
            const scene::particle_emitter& emitter = emitters.get<scene::particle_emitter>( entity );
            particle_emitter_state& state = m_emitters[ entity ];
            if( !state.warned_keys &&
                std::max( emitter.color_over_life.size(), emitter.size_over_life.size() ) > scene::max_particle_curve_keys )
            {
                state.warned_keys = true;
                log_warning( "particle_emitter の色・大きさのキーは {} 個までを使います(time の順に先頭から)", scene::max_particle_curve_keys );
            }
            out.emitters.push_back( { .id = static_cast<u64>( entt::to_integral( entity ) ),
                                      .world = scene::world_matrix( context.registry, entity ),
                                      .spawn = particles_to_spawn( emitter, state, context.delta_time ),
                                      .settings = particle_settings_from( emitter ) } );
        }
        std::erase_if( m_emitters, [ & ]( const auto& item ) { return !context.registry.valid( item.first ) || !emitters.contains( item.first ); } );
    }

    void particle_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        const packet& in = m_packets[ packet_index ];
        view.parameters.set( render::particle_frame{ .system = m_system.get(),
                                                     .frame = in.frame,
                                                     .generation = in.generation,
                                                     .delta_time = in.delta_time,
                                                     .time = in.time,
                                                     .emitters = in.emitters } );
    }

    void particle_module::clear_scene()
    {
        m_emitters.clear();
        ++m_generation;
        m_time = 0.0;
    }
}
