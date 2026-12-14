#include "ne/physics/components.h"

#include "ne/scene/component_registry.h"

namespace ne::physics
{
    void register_components( scene::component_registry& components )
    {
        reflect::type_registry& types = components.types();
        types.structure<box_shape>( "box_shape" ).field<&box_shape::half_extents>( "half_extents" );
        types.structure<sphere_shape>( "sphere_shape" ).field<&sphere_shape::radius>( "radius" );
        types.structure<capsule_shape>( "capsule_shape" )
            .field<&capsule_shape::half_height>( "half_height" )
            .field<&capsule_shape::radius>( "radius" );
        types.structure<mesh_shape>( "mesh_shape" ).field<&mesh_shape::mesh>( "mesh" ).editor( scene::field_editors::mesh_asset_id );
        types.enumeration<motion_type>( "motion_type", { { "kinematic", motion_type::kinematic }, { "dynamic", motion_type::dynamic } } );

        components.component<collider>( "collider" )
            .field<&collider::shape>( "shape" )
            .field<&collider::friction>( "friction" )
            .field<&collider::restitution>( "restitution" )
            .field<&collider::layer>( "layer" )
            .field<&collider::report_contacts>( "report_contacts" )
            .field<&collider::sensor>( "sensor" );
        components.component<rigid_body>( "rigid_body" )
            .field<&rigid_body::motion>( "motion" )
            .field<&rigid_body::mass>( "mass" )
            .field<&rigid_body::linear_damping>( "linear_damping" )
            .field<&rigid_body::angular_damping>( "angular_damping" )
            .field<&rigid_body::gravity_factor>( "gravity_factor" )
            .field<&rigid_body::continuous>( "continuous" )
            .field<&rigid_body::allow_sleeping>( "allow_sleeping" );
        components.component<character_controller>( "character_controller" )
            .field<&character_controller::height>( "height" )
            .field<&character_controller::radius>( "radius" )
            .field<&character_controller::max_slope>( "max_slope" )
            .field<&character_controller::step_height>( "step_height" )
            .field<&character_controller::mass>( "mass" )
            .field<&character_controller::max_push_force>( "max_push_force" )
            .field<&character_controller::layer>( "layer" );
    }
}
