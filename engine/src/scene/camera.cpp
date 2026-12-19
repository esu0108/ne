#include "ne/scene/camera.h"

#include "ne/scene/hierarchy.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace ne::scene
{
    namespace
    {
        const float max_pitch = glm::radians( 89.0f );   // 真上・真下を向くと yaw が決まらなくなるので手前で止める
        constexpr float min_speed = 0.1f;
        constexpr float max_speed = 1000.0f;
        constexpr float return_sharpness = 4.0f;   // 三人称のカメラが、物で寄った距離から戻る速さ(1 / 秒)

        glm::quat yaw_pitch( float yaw, float pitch )
        {
            return glm::angleAxis( yaw, glm::vec3( 0.0f, 1.0f, 0.0f ) ) * glm::angleAxis( pitch, glm::vec3( 1.0f, 0.0f, 0.0f ) );
        }

        // dt の間に goal へ近づける割合(フレームの長さに依らない指数の減衰。sharpness が 0 以下ならすぐ)
        float approach( float sharpness, float delta_time )
        {
            return sharpness > 0.0f ? 1.0f - std::exp( -sharpness * delta_time ) : 1.0f;
        }
    }

    camera_ray screen_ray( const camera& lens, const transform& t, glm::vec2 point, glm::vec2 viewport )
    {
        const glm::vec2 size = glm::max( viewport, glm::vec2( 1.0f ) );
        const glm::vec2 ndc( point.x / size.x * 2.0f - 1.0f, 1.0f - point.y / size.y * 2.0f );
        const float tan_half = std::tan( lens.vertical_fov * 0.5f );
        const glm::vec3 view_direction( ndc.x * tan_half * ( size.x / size.y ), ndc.y * tan_half, -1.0f );
        return { t.position, glm::normalize( t.rotation * view_direction ) };
    }

    glm::mat4 view_matrix( const transform& t )
    {
        const glm::mat4 rotation = glm::mat4_cast( glm::conjugate( t.rotation ) );
        return glm::translate( rotation, -t.position );
    }

    fly_camera fly_camera::looking_at( const glm::vec3& eye, const glm::vec3& target )
    {
        const glm::vec3 forward = glm::normalize( target - eye );
        fly_camera camera;
        camera.yaw = std::atan2( -forward.x, -forward.z );
        camera.pitch = std::clamp( std::asin( forward.y ), -max_pitch, max_pitch );
        return camera;
    }

    glm::quat fly_camera::rotation() const { return yaw_pitch( yaw, pitch ); }

    bool move_fly_camera( fly_camera& fly, transform& t, const fly_camera_input& input, float delta_time )
    {
        if( input.speed_steps != 0.0f )
        {
            fly.move_speed = std::clamp( fly.move_speed * std::pow( fly.wheel_step, input.speed_steps ), min_speed, max_speed );
        }
        fly.yaw -= input.look.x * fly.look_sensitivity;
        fly.pitch = std::clamp( fly.pitch - input.look.y * fly.look_sensitivity, -max_pitch, max_pitch );
        const glm::quat rotation = fly.rotation();

        // ローカルの前後左右と、ワールドの上下
        glm::vec3 move = rotation * glm::vec3( input.move.x, 0.0f, input.move.z ) + glm::vec3( 0.0f, input.move.y, 0.0f );
        if( glm::dot( move, move ) > 1.0f )
        {
            move = glm::normalize( move );   // 斜めに速くならない
        }
        const float speed = fly.move_speed * ( input.fast ? fly.fast_multiplier : 1.0f );
        const glm::vec3 position = t.position + move * ( speed * delta_time );

        if( position == t.position && rotation == t.rotation )
        {
            return false;
        }
        t.position = position;
        t.rotation = rotation;
        return true;
    }

    void update_fly_cameras( entt::registry& registry, const fly_camera_input& input, float delta_time )
    {
        for( const auto [ entity, t, fly ] : registry.view<transform, fly_camera>().each() )
        {
            transform moved = t;
            if( move_fly_camera( fly, moved, input, delta_time ) )
            {
                registry.patch<transform>( entity, [ & ]( transform& changed ) {
                    changed.position = moved.position;
                    changed.rotation = moved.rotation;
                } );
            }
        }
    }

    glm::quat third_person_camera::rotation() const { return yaw_pitch( yaw, pitch ); }

    bool move_third_person_camera( third_person_camera& orbit, transform& t, const glm::vec3& target_position, const third_person_camera_input& input,
                                   float delta_time, const camera_obstruction& obstruction )
    {
        orbit.yaw -= input.look.x * orbit.look_sensitivity + input.turn.x * orbit.stick_speed * delta_time;
        orbit.pitch = std::clamp( orbit.pitch - input.look.y * orbit.look_sensitivity + input.turn.y * orbit.stick_speed * delta_time,
                                   orbit.min_pitch, orbit.max_pitch );
        if( input.zoom != 0.0f )
        {
            orbit.distance = std::clamp( orbit.distance * std::pow( orbit.zoom_step, -input.zoom ), orbit.min_distance, orbit.max_distance );
        }

        const glm::vec3 goal = target_position + orbit.target_offset;
        orbit.focus = orbit.tracking ? glm::mix( orbit.focus, goal, approach( orbit.follow_sharpness, delta_time ) ) : goal;
        const glm::quat rotation = orbit.rotation();
        const glm::vec3 pivot = orbit.focus + rotation * glm::vec3( orbit.shoulder_offset, 0.0f, 0.0f );
        const glm::vec3 back = rotation * glm::vec3( 0.0f, 0.0f, 1.0f );   // カメラは -Z を向くので、後ろは +Z

        // 間に物があれば、そこまでにすぐ寄る。無くなれば滑らかに戻る
        float allowed = orbit.distance;
        if( orbit.avoid_obstacles && obstruction )
        {
            allowed *= std::clamp( obstruction( pivot, pivot + back * orbit.distance, orbit.collision_radius, orbit.target ), 0.0f, 1.0f );
        }
        orbit.current_distance = !orbit.tracking || allowed < orbit.current_distance
                                      ? allowed
                                      : glm::mix( orbit.current_distance, allowed, approach( return_sharpness, delta_time ) );
        orbit.tracking = true;

        const glm::vec3 position = pivot + back * orbit.current_distance;
        if( position == t.position && rotation == t.rotation )
        {
            return false;
        }
        t.position = position;
        t.rotation = rotation;
        return true;
    }

    void update_third_person_cameras( entt::registry& registry, const third_person_camera_input& input, float delta_time,
                                      const camera_obstruction& obstruction )
    {
        for( const auto [ entity, t, orbit ] : registry.view<transform, third_person_camera>().each() )
        {
            if( !registry.valid( orbit.target ) || !registry.all_of<transform>( orbit.target ) )
            {
                orbit.tracking = false;   // 追うものが戻ったら、その場所から始める
                continue;
            }
            const glm::vec3 target_position = glm::vec3( world_matrix( registry, orbit.target )[ 3 ] );
            const glm::mat4 parent = parent_world_matrix( registry, entity );   // 親が無ければ単位行列
            transform world = t;   // ワールドの位置と向きにして動かし、親から見たものに戻す
            world.position = glm::vec3( parent * glm::vec4( t.position, 1.0f ) );
            world.rotation = glm::normalize( glm::quat_cast( glm::mat3( parent ) ) ) * t.rotation;
            if( !move_third_person_camera( orbit, world, target_position, input, delta_time, obstruction ) )
            {
                continue;
            }
            const glm::mat4 to_local = glm::inverse( parent );
            registry.patch<transform>( entity, [ & ]( transform& changed ) {
                changed.position = glm::vec3( to_local * glm::vec4( world.position, 1.0f ) );
                changed.rotation = glm::normalize( glm::quat_cast( glm::mat3( to_local ) ) * world.rotation );
            } );
        }
    }

    glm::vec3 camera_relative_move( const third_person_camera& orbit, const glm::vec2& move )
    {
        const glm::vec3 forward( -std::sin( orbit.yaw ), 0.0f, -std::cos( orbit.yaw ) );
        const glm::vec3 right( std::cos( orbit.yaw ), 0.0f, -std::sin( orbit.yaw ) );
        glm::vec3 direction = right * move.x + forward * move.y;
        if( glm::dot( direction, direction ) > 1.0f )
        {
            direction = glm::normalize( direction );   // 斜めに速くならない
        }
        return direction;
    }

    glm::quat strategy_camera::rotation() const { return yaw_pitch( yaw, pitch ); }

    bool move_strategy_camera( strategy_camera& view, transform& t, const strategy_camera_input& input, float delta_time, float vertical_fov,
                               const strategy_camera_ground& ground )
    {
        const auto ground_at = [ & ]( glm::vec2 xz ) { return ground ? ground( xz ) : 0.0f; };

        // 回す・近づける
        view.yaw -= input.look.x * view.look_sensitivity + input.rotate * view.rotate_speed * delta_time;
        view.pitch = std::clamp( view.pitch - input.look.y * view.look_sensitivity, view.min_pitch, view.max_pitch );
        view.min_distance = std::max( view.min_distance, 0.01f );
        view.max_distance = std::max( view.max_distance, view.min_distance );
        if( input.zoom != 0.0f )
        {
            view.distance *= std::pow( std::max( view.zoom_step, 1.0f + 1e-3f ), -input.zoom );
        }
        view.distance = std::clamp( view.distance, view.min_distance, view.max_distance );
        if( !view.tracking )
        {
            view.current_distance = view.distance;
        }
        const float distance = view.current_distance;

        // 見る点を水平に動かす(画面の向きで。遠いほど速い)
        const glm::vec2 forward( -std::sin( view.yaw ), -std::cos( view.yaw ) );
        const glm::vec2 right( std::cos( view.yaw ), -std::sin( view.yaw ) );
        glm::vec2 pan = input.pan;
        if( glm::dot( pan, pan ) > 1.0f )
        {
            pan = glm::normalize( pan );   // 斜めに速くならない
        }
        glm::vec2 move = ( right * pan.x + forward * pan.y ) * ( view.pan_speed * distance * delta_time );
        if( input.viewport_height > 0.0f && input.drag != glm::vec2( 0.0f ) )
        {
            // 画面の高さ分のドラッグで、見る点の所で見えている高さ分(2 × 距離 × tan( 画角 / 2 ))動く。地面がマウスについてくる向き
            const float meters_per_pixel = 2.0f * distance * std::tan( vertical_fov * 0.5f ) / input.viewport_height * view.drag_scale;
            const float tilt = std::max( std::abs( std::sin( view.pitch ) ), 0.2f );   // 寝かせるほど奥行きの向きは伸びる
            move += ( -right * input.drag.x + forward * ( input.drag.y / tilt ) ) * meters_per_pixel;
        }
        glm::vec2 focus_xz = glm::clamp( glm::vec2( view.focus.x, view.focus.z ) + move, view.bounds_min, view.bounds_max );

        // 距離と見る点の高さは滑らかに追いつく(地面の起伏でがたつかない)
        const float k = approach( view.sharpness, delta_time );
        const float focus_height = ground_at( focus_xz );
        view.current_distance = view.tracking ? glm::mix( view.current_distance, view.distance, k ) : view.distance;
        view.focus = glm::vec3( focus_xz.x, view.tracking ? glm::mix( view.focus.y, focus_height, k ) : focus_height, focus_xz.y );
        view.tracking = true;

        // カメラは見る点の後ろ。地面より clearance 以上高く
        const glm::quat rotation = view.rotation();
        glm::vec3 position = view.focus + rotation * glm::vec3( 0.0f, 0.0f, view.current_distance );
        position.y = std::max( position.y, ground_at( glm::vec2( position.x, position.z ) ) + view.clearance );
        // 見る点の方を向く(地面に押し上げたときも)。真上から見下ろすとき(向きが上向きとほぼ平行)は yaw と pitch の向きのまま
        const glm::vec3 to_focus = view.focus - position;
        const float length = glm::length( to_focus );
        const glm::quat facing = length > 1e-4f && std::abs( to_focus.y / length ) < 0.9999f
                                     ? glm::quatLookAtRH( to_focus / length, glm::vec3( 0.0f, 1.0f, 0.0f ) )
                                     : rotation;
        if( position == t.position && facing == t.rotation )
        {
            return false;
        }
        t.position = position;
        t.rotation = facing;
        return true;
    }

    void update_strategy_cameras( entt::registry& registry, const strategy_camera_input& input, float delta_time, const strategy_camera_ground& ground )
    {
        for( const auto [ entity, t, view ] : registry.view<transform, strategy_camera>().each() )
        {
            if( parent_world_matrix( registry, entity ) != glm::mat4( 1.0f ) )
            {
                continue;   // 親のあるカメラは動かさない(見る点はワールドで持つ)
            }
            const camera* lens = registry.try_get<camera>( entity );
            transform moved = t;
            if( move_strategy_camera( view, moved, input, delta_time, lens != nullptr ? lens->vertical_fov : glm::radians( 60.0f ), ground ) )
            {
                registry.patch<transform>( entity, [ & ]( transform& changed ) {
                    changed.position = moved.position;
                    changed.rotation = moved.rotation;
                } );
            }
        }
    }
}
