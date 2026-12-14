#include "ne/editor/gizmo.h"

#include "ne/scene/debug_draw.h"
#include "ne/scene/hierarchy.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        constexpr std::array<glm::vec4, 3> axis_colors = { scene::debug_color::red, scene::debug_color::green, scene::debug_color::blue };
        constexpr glm::vec4 highlight_color = scene::debug_color::yellow;

        // 回転の輪を当たり判定で分ける数
        constexpr int ring_segments = 64;

        // direction に垂直な2つの向き
        void perpendiculars( const glm::vec3& direction, glm::vec3& x, glm::vec3& y ) noexcept
        {
            const glm::vec3 helper = std::abs( direction.y ) < 0.9f ? glm::vec3( 0.0f, 1.0f, 0.0f ) : glm::vec3( 1.0f, 0.0f, 0.0f );
            x = glm::normalize( glm::cross( helper, direction ) );
            y = glm::cross( direction, x );
        }

        float segment_distance( glm::vec2 p, glm::vec2 a, glm::vec2 b ) noexcept
        {
            const glm::vec2 ab = b - a;
            const float length2 = glm::dot( ab, ab );
            const float t = length2 > 0.0f ? std::clamp( glm::dot( p - a, ab ) / length2, 0.0f, 1.0f ) : 0.0f;
            return glm::length( p - ( a + ab * t ) );
        }

        std::optional<glm::vec3> intersect_plane( const ui::ray& ray, const glm::vec3& point, const glm::vec3& normal ) noexcept
        {
            const float denominator = glm::dot( normal, ray.direction );
            if( std::abs( denominator ) < 1e-5f )
            {
                return std::nullopt;   // 面と平行
            }
            const float t = glm::dot( point - ray.origin, normal ) / denominator;
            if( t < 0.0f )
            {
                return std::nullopt;   // カメラの後ろ
            }
            return ray.origin + ray.direction * t;
        }

        float wrap_angle( float angle ) noexcept
        {
            while( angle > glm::pi<float>() )
            {
                angle -= glm::two_pi<float>();
            }
            while( angle <= -glm::pi<float>() )
            {
                angle += glm::two_pi<float>();
            }
            return angle;
        }
    }

    void gizmo::set_mode( gizmo_mode new_mode ) noexcept
    {
        if( !dragging() )
        {
            m_mode = new_mode;
            m_hovered = part::none;
        }
    }

    void gizmo::set_space( gizmo_space new_space ) noexcept
    {
        if( !dragging() )
        {
            m_space = new_space;
        }
    }

    platform::cursor_shape gizmo::cursor() const noexcept
    {
        if( !wants_pointer() )
        {
            return platform::cursor_shape::arrow;
        }
        return m_mode == gizmo_mode::translate ? platform::cursor_shape::move : platform::cursor_shape::hand;
    }

    // ---------------------------------------------------------------------
    // 入力
    // ---------------------------------------------------------------------

    void gizmo::update( entt::registry& registry, entt::entity entity, const platform::input_state& input, const ui::world_camera& camera,
                        bool pointer_allowed, std::span<const entt::entity> others )
    {
        const bool valid = registry.valid( entity ) && registry.all_of<scene::transform>( entity );
        if( m_drag )
        {
            if( !valid || m_drag->entity != entity )
            {
                m_drag.reset();   // 選び直したか消えた: その場で離す
            }
            else if( input.pressed( platform::key::escape ) )
            {
                write_local( registry, entity, m_drag->start_local );   // 元に戻す
                restore_followers( registry );
                m_drag.reset();
                m_hovered = part::none;
                return;
            }
            else if( input.down( platform::mouse_button::left ) )
            {
                continue_drag( registry, camera, input.cursor );
                return;
            }
            else
            {
                m_drag.reset();   // 離した
            }
        }

        m_hovered = part::none;
        if( !valid || !pointer_allowed || !input.cursor_inside || input.down( platform::mouse_button::right ) )
        {
            return;
        }
        const std::optional<frame> f = frame_of( registry, entity, camera );
        if( !f )
        {
            return;
        }
        m_hovered = pick( *f, camera, input.cursor );
        if( m_hovered != part::none && input.pressed( platform::mouse_button::left ) )
        {
            begin_drag( registry, entity, *f, camera, input.cursor, others );
        }
    }

    std::optional<gizmo::frame> gizmo::frame_of( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera ) const
    {
        if( !registry.valid( entity ) || !registry.all_of<scene::transform>( entity ) )
        {
            return std::nullopt;
        }
        const scene::transform world = scene::world_pose( registry, entity );
        const float depth = glm::dot( world.position - camera.position, camera.forward );
        if( depth <= 1e-3f )
        {
            return std::nullopt;   // カメラの後ろ
        }
        const bool local = m_space == gizmo_space::local || m_mode == gizmo_mode::scale;
        frame f{ .origin = world.position, .axes = {}, .length = m_options.size * camera.pixel_size_at( depth ) };
        for( int i = 0; i < 3; ++i )
        {
            glm::vec3 unit( 0.0f );
            unit[ i ] = 1.0f;
            f.axes[ i ] = local ? glm::normalize( world.rotation * unit ) : unit;
        }
        return f;
    }

    gizmo::part gizmo::pick( const frame& f, const ui::world_camera& camera, glm::vec2 pointer ) const
    {
        const std::optional<glm::vec2> origin = camera.to_screen( f.origin );
        if( !origin )
        {
            return part::none;
        }
        part best = part::none;
        float best_distance = m_options.pick_distance;
        const auto consider = [ & ]( part p, float distance ) {
            if( distance < best_distance )
            {
                best = p;
                best_distance = distance;
            }
        };

        if( m_mode == gizmo_mode::scale && glm::length( pointer - *origin ) < m_options.pick_distance * 1.5f )
        {
            return part::center;   // 中心の箱は軸より先
        }
        for( int i = 0; i < 3; ++i )
        {
            const part axis = static_cast<part>( static_cast<int>( part::axis_x ) + i );
            if( m_mode == gizmo_mode::rotate )
            {
                const glm::vec3& a = f.axes[ ( i + 1 ) % 3 ];
                const glm::vec3& b = f.axes[ ( i + 2 ) % 3 ];
                std::optional<glm::vec2> previous;
                for( int s = 0; s <= ring_segments; ++s )
                {
                    const float t = glm::two_pi<float>() * static_cast<float>( s ) / ring_segments;
                    const std::optional<glm::vec2> point = camera.to_screen( f.origin + ( a * std::cos( t ) + b * std::sin( t ) ) * f.length );
                    if( point && previous )
                    {
                        consider( axis, segment_distance( pointer, *previous, *point ) );
                    }
                    previous = point;
                }
            }
            else if( const std::optional<glm::vec2> tip = camera.to_screen( f.origin + f.axes[ i ] * f.length ) )
            {
                consider( axis, segment_distance( pointer, *origin, *tip ) );
            }
        }
        return best;
    }

    // ---------------------------------------------------------------------
    // ドラッグ
    // ---------------------------------------------------------------------

    void gizmo::begin_drag( const entt::registry& registry, entt::entity entity, const frame& f, const ui::world_camera& camera, glm::vec2 pointer,
                            std::span<const entt::entity> others )
    {
        drag_state drag{ .handle = m_hovered,
                         .entity = entity,
                         .start_local = registry.get<scene::transform>( entity ),
                         .start_world = scene::world_pose( registry, entity ),
                         .start_frame = f,
                         .start_cursor = pointer };
        if( m_mode == gizmo_mode::translate )
        {
            const std::optional<glm::vec3> point = drag_point( f, static_cast<int>( drag.handle ) - static_cast<int>( part::axis_x ), camera, pointer );
            if( !point )
            {
                return;   // 軸を真上から見ている(動かす向きが決まらない)
            }
            drag.start_point = *point;
        }
        for( const entt::entity e : others )
        {
            if( e != entity && registry.valid( e ) && registry.all_of<scene::transform>( e ) )
            {
                drag.followers.push_back( { .entity = e,
                                            .start_local = registry.get<scene::transform>( e ),
                                            .start_world = scene::world_matrix( registry, e ),
                                            .parent_inverse = glm::inverse( scene::parent_world_matrix( registry, e ) ) } );
            }
        }
        m_drag = std::move( drag );
        m_drag->last_angle = screen_angle( camera, pointer );
    }

    // 移動: カーソルの光線と、動かす軸を含みカメラに一番向いた平面の交点
    std::optional<glm::vec3> gizmo::drag_point( const frame& f, int axis, const ui::world_camera& camera, glm::vec2 pointer ) const
    {
        const glm::vec3& direction = f.axes[ axis ];
        const glm::vec3 view = glm::normalize( f.origin - camera.position );
        const glm::vec3 normal = glm::cross( direction, glm::cross( view, direction ) );
        const float length = glm::length( normal );
        if( length < 1e-4f )
        {
            return std::nullopt;
        }
        return intersect_plane( camera.ray_at( pointer ), f.origin, normal / length );
    }

    // 回転: 画面の上で、ハンドルの中心から見たカーソルの角度(右が 0、下回りが正)
    float gizmo::screen_angle( const ui::world_camera& camera, glm::vec2 pointer ) const
    {
        const glm::vec3 origin = m_drag ? m_drag->start_frame.origin : glm::vec3( 0.0f );
        const std::optional<glm::vec2> center = camera.to_screen( origin );
        if( !center )
        {
            return 0.0f;
        }
        return std::atan2( pointer.y - center->y, pointer.x - center->x );
    }

    void gizmo::continue_drag( entt::registry& registry, const ui::world_camera& camera, glm::vec2 pointer )
    {
        drag_state& drag = *m_drag;
        const frame& f = drag.start_frame;
        scene::transform local = drag.start_local;
        const int index = static_cast<int>( drag.handle ) - static_cast<int>( part::axis_x );
        const glm::mat4 parent = scene::parent_world_matrix( registry, drag.entity );

        switch( m_mode )
        {
        case gizmo_mode::translate:
        {
            const std::optional<glm::vec3> point = drag_point( f, index, camera, pointer );
            if( !point )
            {
                return;   // 光線が面と平行(前の位置のまま)
            }
            const glm::vec3 delta = f.axes[ index ] * glm::dot( *point - drag.start_point, f.axes[ index ] );
            local.position = glm::vec3( glm::inverse( parent ) * glm::vec4( drag.start_world.position + delta, 1.0f ) );
            break;
        }
        case gizmo_mode::rotate:
        {
            const float angle = screen_angle( camera, pointer );
            drag.angle += wrap_angle( angle - drag.last_angle );
            drag.last_angle = angle;
            // 画面の y は下向きなので、画面の角度が増える向きは時計回り。軸がカメラの方を向いていれば、
            // 軸の周りの正の回転(右ねじ)は画面では反時計回りに見える
            const glm::vec3& axis = f.axes[ index ];
            const bool toward_camera = glm::dot( axis, camera.position - f.origin ) > 0.0f;
            const float signed_angle = toward_camera ? -drag.angle : drag.angle;
            const glm::quat world = glm::normalize( glm::angleAxis( signed_angle, axis ) * drag.start_world.rotation );
            local.rotation = glm::normalize( glm::inverse( scene::decompose( parent ).rotation ) * world );
            break;
        }
        case gizmo_mode::scale:
        {
            float ratio = 1.0f;
            if( drag.handle == part::center )
            {
                ratio = 1.0f + ( pointer.x - drag.start_cursor.x ) / m_options.size;   // 右へ軸の長さだけ動かすと 2 倍
            }
            else
            {
                // 画面の上の軸の向きに、軸の長さだけ動かすと 2 倍
                const std::optional<glm::vec2> origin = camera.to_screen( f.origin );
                const std::optional<glm::vec2> tip = camera.to_screen( f.origin + f.axes[ index ] * f.length );
                if( !origin || !tip || glm::length( *tip - *origin ) < 1.0f )
                {
                    return;
                }
                const glm::vec2 direction = *tip - *origin;
                ratio = 1.0f + glm::dot( pointer - drag.start_cursor, direction ) / glm::dot( direction, direction );
            }
            ratio = std::max( ratio, 0.01f );
            if( drag.handle == part::center )
            {
                local.scale = drag.start_local.scale * ratio;
            }
            else
            {
                local.scale[ index ] = drag.start_local.scale[ index ] * ratio;
            }
            break;
        }
        }
        write_local( registry, drag.entity, local );
        move_followers( registry, local );
    }

    void gizmo::move_followers( entt::registry& registry, const scene::transform& local )
    {
        const drag_state& drag = *m_drag;
        if( drag.followers.empty() )
        {
            return;
        }
        // 主のワールドのトランスフォームの変化(つかんだとき → 今)
        const glm::mat4 parent = scene::parent_world_matrix( registry, drag.entity );
        const glm::mat4 change = parent * local.matrix() * glm::inverse( drag.start_world.matrix() );
        const glm::vec3 offset = glm::vec3( parent * glm::vec4( local.position, 1.0f ) ) - drag.start_world.position;
        for( const drag_state::follower& f : drag.followers )
        {
            if( !registry.valid( f.entity ) || !registry.all_of<scene::transform>( f.entity ) )
            {
                continue;
            }
            scene::transform moved = f.start_local;
            if( m_mode == gizmo_mode::translate )
            {
                // ずらすだけ(分解の誤差を入れない)
                const glm::vec3 world = glm::vec3( f.start_world[ 3 ] ) + offset;
                moved.position = glm::vec3( f.parent_inverse * glm::vec4( world, 1.0f ) );
            }
            else
            {
                const scene::transform now = scene::decompose( f.parent_inverse * change * f.start_world );
                moved.position = now.position;
                moved.rotation = now.rotation;
                if( m_mode == gizmo_mode::scale )
                {
                    moved.scale = now.scale;
                }
            }
            write_local( registry, f.entity, moved );
        }
    }

    void gizmo::restore_followers( entt::registry& registry )
    {
        for( const drag_state::follower& f : m_drag->followers )
        {
            if( registry.valid( f.entity ) && registry.all_of<scene::transform>( f.entity ) )
            {
                write_local( registry, f.entity, f.start_local );
            }
        }
    }

    void gizmo::write_local( entt::registry& registry, entt::entity entity, const scene::transform& local )
    {
        registry.patch<scene::transform>( entity, [ & ]( scene::transform& t ) { t = local; } );
    }

    // ---------------------------------------------------------------------
    // 描く
    // ---------------------------------------------------------------------

    void gizmo::draw( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera, scene::debug_draw& debug ) const
    {
        const std::optional<frame> found = frame_of( registry, entity, camera );
        if( !found )
        {
            return;
        }
        const frame& f = *found;
        const auto style = [ & ]( part p, const glm::vec4& color ) {
            return scene::debug_style{ .color = highlighted( p ) ? highlight_color : color, .depth_test = false, .width = m_options.line_width };
        };

        for( int i = 0; i < 3; ++i )
        {
            const part axis = static_cast<part>( static_cast<int>( part::axis_x ) + i );
            const glm::vec3& direction = f.axes[ i ];
            const glm::vec3 tip = f.origin + direction * f.length;
            glm::vec3 x, y;
            perpendiculars( direction, x, y );
            switch( m_mode )
            {
            case gizmo_mode::translate:
            {
                debug.line( f.origin, tip, style( axis, axis_colors[ i ] ) );
                // 矢じり: 頂点が先で、軸の付けルートの方へ開く円錐(cone は -Z へ開く)
                const glm::mat4 head( glm::vec4( x, 0.0f ), glm::vec4( y, 0.0f ), glm::vec4( direction, 0.0f ), glm::vec4( tip, 1.0f ) );
                debug.cone( head, f.length * 0.22f, 0.28f, style( axis, axis_colors[ i ] ) );
                break;
            }
            case gizmo_mode::rotate: debug.circle( f.origin, direction, f.length, style( axis, axis_colors[ i ] ) ); break;
            case gizmo_mode::scale:
            {
                debug.line( f.origin, tip, style( axis, axis_colors[ i ] ) );
                const glm::mat4 box( glm::vec4( f.axes[ 0 ], 0.0f ), glm::vec4( f.axes[ 1 ], 0.0f ), glm::vec4( f.axes[ 2 ], 0.0f ), glm::vec4( tip, 1.0f ) );
                debug.box( box, glm::vec3( f.length * 0.06f ), style( axis, axis_colors[ i ] ) );
                break;
            }
            }
        }
        if( m_mode == gizmo_mode::scale )
        {
            const glm::mat4 box( glm::vec4( f.axes[ 0 ], 0.0f ), glm::vec4( f.axes[ 1 ], 0.0f ), glm::vec4( f.axes[ 2 ], 0.0f ), glm::vec4( f.origin, 1.0f ) );
            debug.box( box, glm::vec3( f.length * 0.09f ), style( part::center, scene::debug_color::white ) );
        }
    }
}
