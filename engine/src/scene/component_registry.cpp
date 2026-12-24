#include "ne/scene/component_registry.h"

#include "ne/scene/camera.h"
#include "ne/scene/components.h"

namespace ne::scene
{
    component_registry::component_registry()
    {
        m_types.entity_type<entt::entity>( "entity", static_cast<entt::entity>( entt::null ) );
    }

    const component_info* component_registry::find( std::string_view name ) const noexcept
    {
        for( const component_info& c : m_components )
        {
            if( c.name == name )
            {
                return &c;
            }
        }
        return nullptr;
    }

    namespace
    {
        void forget_materials( mesh_renderer& renderer ) { renderer.materials.clear(); }
    }

    void register_components( component_registry& components )
    {
        components.component<entity_name>( "name" ).field<&entity_name::value>( "value" );
        components.component<transform>( "transform" )
            .field<&transform::position>( "position" )
            .field<&transform::rotation>( "rotation" )
            .field<&transform::scale>( "scale" );
        components.component<mesh_renderer>( "mesh_renderer" )
            .field<&mesh_renderer::mesh>( "mesh" )
            .edited<&forget_materials>()   // 前のメッシュのサブメッシュの番号は、新しいメッシュでは意味が無い
            .field<&mesh_renderer::materials>( "materials" )
            .editor( field_editors::material_slots )
            .field<&mesh_renderer::cast_shadows>( "cast_shadows" )
            .field<&mesh_renderer::static_object>( "static_object" )
            .field<&mesh_renderer::ground>( "ground" )
            .field<&mesh_renderer::lightmap_scale>( "lightmap_scale" );
        components.component<morph_weights>( "morph_weights" ).field<&morph_weights::weights>( "weights" );
        components.component<directional_light>( "directional_light", { .marker = true } )
            .field<&directional_light::color>( "color" )
            .editor( field_editors::color )
            .field<&directional_light::illuminance>( "illuminance" );
        components.component<point_light>( "point_light", { .marker = true } )
            .field<&point_light::color>( "color" )
            .editor( field_editors::color )
            .field<&point_light::intensity>( "intensity" )
            .field<&point_light::range>( "range" )
            .field<&point_light::cast_shadows>( "cast_shadows" );
        components.component<spot_light>( "spot_light", { .marker = true } )
            .field<&spot_light::color>( "color" )
            .editor( field_editors::color )
            .field<&spot_light::intensity>( "intensity" )
            .field<&spot_light::range>( "range" )
            .field<&spot_light::inner_angle>( "inner_angle" )
            .field<&spot_light::outer_angle>( "outer_angle" )
            .field<&spot_light::cast_shadows>( "cast_shadows" );
        components.component<ambient_light>( "ambient_light" )
            .field<&ambient_light::sky>( "sky" )
            .field<&ambient_light::ground>( "ground" );
        components.component<camera>( "camera", { .marker = true } )
            .field<&camera::vertical_fov>( "vertical_fov" )
            .field<&camera::near_plane>( "near_plane" )
            .field<&camera::focus_distance>( "focus_distance" )
            .field<&camera::f_stop>( "f_stop" )
            .field<&camera::sensor_height>( "sensor_height" );
        components.component<fly_camera>( "fly_camera" )
            .field<&fly_camera::yaw>( "yaw" )
            .field<&fly_camera::pitch>( "pitch" )
            .field<&fly_camera::move_speed>( "move_speed" )
            .field<&fly_camera::fast_multiplier>( "fast_multiplier" )
            .field<&fly_camera::look_sensitivity>( "look_sensitivity" )
            .field<&fly_camera::wheel_step>( "wheel_step" );
        components.component<third_person_camera>( "third_person_camera" )
            .field<&third_person_camera::target>( "target" )
            .field<&third_person_camera::target_offset>( "target_offset" )
            .field<&third_person_camera::shoulder_offset>( "shoulder_offset" )
            .field<&third_person_camera::distance>( "distance" )
            .field<&third_person_camera::min_distance>( "min_distance" )
            .field<&third_person_camera::max_distance>( "max_distance" )
            .field<&third_person_camera::yaw>( "yaw" )
            .field<&third_person_camera::pitch>( "pitch" )
            .field<&third_person_camera::min_pitch>( "min_pitch" )
            .field<&third_person_camera::max_pitch>( "max_pitch" )
            .field<&third_person_camera::look_sensitivity>( "look_sensitivity" )
            .field<&third_person_camera::stick_speed>( "stick_speed" )
            .field<&third_person_camera::zoom_step>( "zoom_step" )
            .field<&third_person_camera::follow_sharpness>( "follow_sharpness" )
            .field<&third_person_camera::collision_radius>( "collision_radius" )
            .field<&third_person_camera::avoid_obstacles>( "avoid_obstacles" );
        components.component<strategy_camera>( "strategy_camera" )
            .field<&strategy_camera::focus>( "focus" )
            .field<&strategy_camera::yaw>( "yaw" )
            .field<&strategy_camera::pitch>( "pitch" )
            .field<&strategy_camera::min_pitch>( "min_pitch" )
            .field<&strategy_camera::max_pitch>( "max_pitch" )
            .field<&strategy_camera::distance>( "distance" )
            .field<&strategy_camera::min_distance>( "min_distance" )
            .field<&strategy_camera::max_distance>( "max_distance" )
            .field<&strategy_camera::zoom_step>( "zoom_step" )
            .field<&strategy_camera::pan_speed>( "pan_speed" )
            .field<&strategy_camera::drag_scale>( "drag_scale" )
            .field<&strategy_camera::rotate_speed>( "rotate_speed" )
            .field<&strategy_camera::look_sensitivity>( "look_sensitivity" )
            .field<&strategy_camera::sharpness>( "sharpness" )
            .field<&strategy_camera::clearance>( "clearance" )
            .field<&strategy_camera::bounds_min>( "bounds_min" )
            .field<&strategy_camera::bounds_max>( "bounds_max" );
    }
}
