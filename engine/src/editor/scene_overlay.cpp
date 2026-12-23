#include "scene_overlay.h"

#include "editor_theme.h"

#include "ne/app/irradiance_volume_module.h"
#include "ne/editor/ddgi.h"
#include "ne/render/irradiance_volume.h"
#include "ne/scene/camera.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/icons.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        constexpr ui::color backdrop = ui::color::rgba( 0x0B0C0FB8 );
        constexpr ui::color accent = theme::accent;
        constexpr glm::vec4 ray_color = { 1.0f, 0.85f, 0.25f, 1.0f };   // 線形(debug_draw)
        constexpr glm::vec4 frustum_color = { 0.2f, 0.85f, 1.0f, 1.0f };
        constexpr glm::vec4 focus_color = { 1.0f, 0.45f, 0.75f, 0.8f };
        constexpr glm::vec4 emitter_color = { 1.0f, 0.55f, 0.15f, 1.0f };
        constexpr glm::vec4 irradiance_volume_color = { 0.95f, 0.8f, 0.3f, 1.0f };
        constexpr glm::vec4 irradiance_volume_stale_color = { 1.0f, 0.3f, 0.2f, 1.0f };   // ベイクしたときと配置・形が違う(ベイクし直す)
        constexpr u32 max_irradiance_bricks = 4096;   // 選んだ照度のボリュームで描く葉のブリックの数の上限
        constexpr float emitter_point_size = 0.15f;      // point の十字の半分の長さ(ローカル、m)
        constexpr float emitter_direction_length = 1.0f;   // 出す向きの矢印と、cone の先の円の高さ(ローカル、m)
        constexpr float emitter_max_cone_angle = 1.396f;   // cone の先の円を広げる角度の上限(80 度)

        std::string_view icon_name( scene_icon_kind kind ) noexcept
        {
            switch( kind )
            {
            case scene_icon_kind::sun: return "sun";
            case scene_icon_kind::bulb: return "bulb";
            case scene_icon_kind::spot: return "spot";
            case scene_icon_kind::camera: return "camera";
            case scene_icon_kind::particles: return "flame";
            }
            return "sun";
        }

        // 光の色(線形 RGB)をアイコンの色に: 一番明るい成分を 1 にして sRGB へ(暗い色でも見える)
        ui::color light_color( glm::vec3 linear ) noexcept
        {
            const float peak = std::max( { linear.r, linear.g, linear.b, 1e-4f } );
            const auto channel = [ & ]( float v ) {
                const float srgb = std::pow( std::clamp( v / peak, 0.0f, 1.0f ), 1.0f / 2.2f );
                return static_cast<u8>( std::lround( srgb * 255.0f ) );
            };
            return { channel( linear.r ), channel( linear.g ), channel( linear.b ), 255 };
        }

        // エンティティの -Z(光の進む向き・カメラの見る向き)
        glm::vec3 forward_of( const glm::mat4& world ) noexcept
        {
            const glm::vec3 z( world[ 2 ] );
            const float length = glm::length( z );
            return length > 1e-6f ? -z / length : glm::vec3( 0.0f, 0.0f, -1.0f );
        }

        ui::rect square( glm::vec2 center, float half ) noexcept
        {
            return { center - glm::vec2( half ), center + glm::vec2( half ) };
        }

        void paint_named_icon( ui::draw_list& list, std::string_view name, const ui::rect& box, ui::color color )
        {
            if( const ui::icon_shape* shape = ui::find_icon( name ) )
            {
                ui::paint_icon( list, *shape, box, color );
            }
        }
    }

    scene_overlay::scene_overlay( ui::document& doc, ui::node content, const scene_overlay_options& options )
        : m_doc( doc ), m_options( options )
    {
        ui::layout_style fill;
        fill.position = ui::position::absolute;
        fill.width = ui::length::percent( 100.0f );
        fill.height = ui::length::percent( 100.0f );
        m_icon_layer = m_doc.create_canvas( content, [ this ]( ui::draw_list& list, const ui::canvas_context& c ) { paint_icons( list, c ); }, fill );
        m_doc.edit_visual( m_icon_layer ).hit_testable = false;
    }

    scene_overlay::~scene_overlay()
    {
        // 描く関数は this を覚えているので、要素を残すなら外す(document はこれより長く生きる)
        m_doc.destroy( m_icon_layer );
    }

    void scene_overlay::update( const entt::registry& registry, entt::entity selected, const ui::world_camera& camera )
    {
        m_icons.clear();
        const auto add = [ & ]( entt::entity e, scene_icon_kind kind, ui::color color ) {
            const glm::mat4 world = scene::world_matrix( registry, e );
            const glm::vec3 position( world[ 3 ] );
            const std::optional<glm::vec2> screen = camera.to_screen( position );
            if( !screen || screen->x < 0.0f || screen->y < 0.0f || screen->x > camera.viewport.x || screen->y > camera.viewport.y )
            {
                return;   // カメラの後ろか画面の外
            }
            m_icons.push_back( { .entity = e,
                                 .kind = kind,
                                 .position = *screen,
                                 .color = color,
                                 .distance = glm::distance( position, camera.position ),
                                 .selected = e == selected } );
        };
        for( const entt::entity e : registry.view<scene::directional_light, scene::transform>() )
        {
            add( e, scene_icon_kind::sun, light_color( registry.get<scene::directional_light>( e ).color ) );
        }
        for( const entt::entity e : registry.view<scene::point_light, scene::transform>() )
        {
            add( e, scene_icon_kind::bulb, light_color( registry.get<scene::point_light>( e ).color ) );
        }
        for( const entt::entity e : registry.view<scene::spot_light, scene::transform>() )
        {
            add( e, scene_icon_kind::spot, light_color( registry.get<scene::spot_light>( e ).color ) );
        }
        for( const entt::entity e : registry.view<scene::camera, scene::transform>() )
        {
            add( e, scene_icon_kind::camera, theme::text_body );
        }
        for( const entt::entity e : registry.view<scene::particle_emitter, scene::transform>() )
        {
            const std::vector<scene::particle_color_key>& keys = registry.get<scene::particle_emitter>( e ).color_over_life;
            add( e, scene_icon_kind::particles, light_color( keys.empty() ? glm::vec3( 1.0f ) : glm::vec3( keys.front().color ) ) );
        }
        std::ranges::sort( m_icons, []( const scene_icon& a, const scene_icon& b ) { return a.distance > b.distance; } );   // 遠いものから
    }

    void scene_overlay::draw( const entt::registry& registry, entt::entity selected, const ui::world_camera& camera, scene::debug_draw& debug ) const
    {
        if( selected == entt::null || !registry.valid( selected ) || !registry.all_of<scene::directional_light, scene::transform>( selected ) )
        {
            return;   // 選んでいる平行光源だけ
        }
        const glm::mat4 world = scene::world_matrix( registry, selected );
        const glm::vec3 origin( world[ 3 ] );
        const glm::vec3 direction = forward_of( world );
        const float depth = glm::dot( origin - camera.position, camera.forward );
        if( depth > 0.0f )
        {
            const float length = m_options.ray_length * camera.pixel_size_at( depth ) * camera.scale;   // 画面の上で一定の長さ
            debug.arrow( origin, origin + direction * length, { .color = ray_color, .depth_test = false, .width = 2.5f } );
        }
        // 地面(y = 0)まで
        if( direction.y < -1e-3f && origin.y > 0.0f )
        {
            const glm::vec3 hit = origin + direction * ( -origin.y / direction.y );
            const scene::debug_style ground{ .color = glm::vec4( glm::vec3( ray_color ), 0.6f ), .depth_test = false, .width = 1.0f };
            debug.line( origin, hit, ground );
            const float hit_depth = glm::dot( hit - camera.position, camera.forward );
            if( hit_depth > 0.0f )
            {
                debug.circle( hit, glm::vec3( 0.0f, 1.0f, 0.0f ), 10.0f * camera.pixel_size_at( hit_depth ) * camera.scale, ground );
            }
        }
    }

    void scene_overlay::draw_frustums( const entt::registry& registry, std::span<const entt::entity> selected, float aspect,
                                       scene::debug_draw& debug ) const
    {
        const scene::debug_style line{ .color = frustum_color, .depth_test = false, .width = 1.5f };
        for( const entt::entity e : selected )
        {
            if( !registry.valid( e ) || !registry.all_of<scene::camera, scene::transform>( e ) )
            {
                continue;
            }
            const scene::camera& lens = registry.get<scene::camera>( e );
            // 位置と向きだけ(スケールは使わない。カメラと同じ)
            const scene::transform pose = scene::world_pose( registry, e );
            const glm::mat4 world = glm::translate( glm::mat4( 1.0f ), pose.position ) * glm::mat4_cast( pose.rotation );
            const float far_plane = std::max( m_options.frustum_distance, lens.near_plane * 2.0f );
            debug.frustum( world, lens.vertical_fov, aspect, lens.near_plane, far_plane, line );
            // 遠い面の上辺の上に、上向きの三角
            const float h = std::tan( lens.vertical_fov * 0.5f ) * far_plane;
            const float w = h * aspect;
            const auto at = [ & ]( float x, float y, float z ) { return glm::vec3( world * glm::vec4( x, y, z, 1.0f ) ); };
            const glm::vec3 left = at( -w * 0.4f, h * 1.05f, -far_plane );
            const glm::vec3 right = at( w * 0.4f, h * 1.05f, -far_plane );
            const glm::vec3 top = at( 0.0f, h * 1.05f + w * 0.35f, -far_plane );
            debug.line( left, right, line );
            debug.line( right, top, line );
            debug.line( top, left, line );
            // ピントの面
            if( lens.f_stop > 0.0f && lens.focus_distance > lens.near_plane )
            {
                const float d = lens.focus_distance;
                const float fh = std::tan( lens.vertical_fov * 0.5f ) * d;
                const float fw = fh * aspect;
                const glm::vec3 c[] = { at( -fw, -fh, -d ), at( fw, -fh, -d ), at( fw, fh, -d ), at( -fw, fh, -d ) };
                const scene::debug_style focus{ .color = focus_color, .depth_test = false, .width = 1.5f };
                for( int i = 0; i < 4; ++i )
                {
                    debug.line( c[ i ], c[ ( i + 1 ) % 4 ], focus );
                }
            }
        }
    }

    void scene_overlay::draw_ddgi( const entt::registry& registry, std::span<const entt::entity> selected, scene::debug_draw& debug ) const
    {
        for( const entt::entity e : selected )
        {
            draw_ddgi_bounds( registry, e, debug );
        }
    }

    void scene_overlay::draw_irradiance_volumes( const entt::registry& registry, std::span<const entt::entity> selected, scene::debug_draw& debug ) const
    {
        for( const entt::entity e : selected )
        {
            if( !registry.valid( e ) || !registry.all_of<scene::irradiance_volume, scene::world_transform>( e ) )
            {
                continue;
            }
            const scene::irradiance_volume& volume = registry.get<scene::irradiance_volume>( e );
            const glm::mat4 world = registry.get<scene::world_transform>( e ).matrix();
            const render::irradiance_volume_data* data = volume.data.get();
            const bool stale = data != nullptr && !render::irradiance_volume_matches( app::irradiance_volume_shape_of( volume, world ), *data );
            debug.box( world, 0.5f * volume.size,
                       { .color = stale ? irradiance_volume_stale_color : irradiance_volume_color, .depth_test = false, .width = 1.5f } );
            if( data == nullptr )
            {
                continue;
            }
            // 葉のブリック(細かいレベルほど明るく)。描くのと同じ、ベイクしたときの配置に置く。多すぎるときは細かいレベルのものから描く
            const render::irradiance_volume_layout& layout = data->layout;
            u32 drawn = 0;
            for( u32 level = layout.levels; level-- > 0 && drawn < max_irradiance_bricks; )
            {
                const float t = layout.levels > 1 ? static_cast<float>( level ) / static_cast<float>( layout.levels - 1 ) : 1.0f;
                const scene::debug_style style{ .color = glm::vec4( glm::mix( glm::vec3( 0.2f, 0.4f, 0.9f ), glm::vec3( 1.0f, 0.85f, 0.3f ), t ), 0.6f ),
                                                .width = 1.0f };
                const float half = 0.5f * layout.spacing( level ) * 4.0f;
                for( u32 brick = 0; brick < layout.bricks.size() && drawn < max_irradiance_bricks; ++brick )
                {
                    if( layout.bricks[ brick ].level != level )
                    {
                        continue;
                    }
                    const glm::vec3 center = layout.brick_origin( brick ) + glm::vec3( half );
                    debug.box( data->world * glm::translate( glm::mat4( 1.0f ), center ), glm::vec3( half ), style );
                    ++drawn;
                }
            }
        }
    }

    void scene_overlay::draw_particle_emitters( const entt::registry& registry, std::span<const entt::entity> selected,
                                                scene::debug_draw& debug ) const
    {
        const scene::debug_style line{ .color = emitter_color, .depth_test = false, .width = 1.5f };
        for( const entt::entity e : selected )
        {
            if( !registry.valid( e ) || !registry.all_of<scene::particle_emitter, scene::transform>( e ) )
            {
                continue;
            }
            const scene::particle_emitter& emitter = registry.get<scene::particle_emitter>( e );
            // GPU が出す所と同じく、ローカルの形をワールド行列(拡大・縮小も)でコピーする
            const glm::mat4 world = scene::world_matrix( registry, e );
            const glm::vec3 origin( world[ 3 ] );
            const glm::vec3 x( world[ 0 ] ), y( world[ 1 ] ), z( world[ 2 ] );
            switch( emitter.shape )
            {
            case scene::particle_shape::point:
                for( const glm::vec3& axis : { x, y, z } )
                {
                    debug.line( origin - axis * emitter_point_size, origin + axis * emitter_point_size, line );
                }
                break;
            case scene::particle_shape::sphere:
                debug.ellipse( origin, x * emitter.radius, y * emitter.radius, line );
                debug.ellipse( origin, y * emitter.radius, z * emitter.radius, line );
                debug.ellipse( origin, z * emitter.radius, x * emitter.radius, line );
                break;
            case scene::particle_shape::cone:
            {
                const float spread = emitter.radius + emitter_direction_length * std::tan( std::clamp( emitter.angle, 0.0f, emitter_max_cone_angle ) );
                const glm::vec3 tip = origin + y * emitter_direction_length;
                debug.ellipse( origin, x * emitter.radius, z * emitter.radius, line );
                debug.ellipse( tip, x * spread, z * spread, line );
                for( const glm::vec3& side : { x, -x, z, -z } )
                {
                    debug.line( origin + side * emitter.radius, tip + side * spread, line );
                }
                debug.arrow( origin, tip, line );
                break;
            }
            case scene::particle_shape::box:
                debug.box( world, emitter.box_size * 0.5f, line );
                debug.arrow( origin, origin + y * emitter_direction_length, line );
                break;
            }
        }
    }

    // --- 描く ---

    void scene_overlay::paint_icons( ui::draw_list& list, const ui::canvas_context& context ) const
    {
        const float half = m_options.icon_size * 0.5f * context.scale;
        for( const scene_icon& icon : m_icons )
        {
            const glm::vec2 center = context.content.min + icon.position;
            ui::box_style back{ .fill = backdrop.with_alpha( context.opacity ), .radius = ui::corner_radii::all( half + 4.0f * context.scale ) };
            if( icon.selected )
            {
                back.border = ui::border_style::all( 2.0f * context.scale, accent.with_alpha( context.opacity ) );
            }
            list.add_box( square( center, half + 4.0f * context.scale ), back );
            paint_named_icon( list, icon_name( icon.kind ), square( center, half * 0.8f ), icon.color.with_alpha( context.opacity ) );
        }
    }
}
