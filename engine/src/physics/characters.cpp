#include "characters.h"

#include "ne/physics/components.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>

namespace ne::physics::detail
{
    ground_state to_ground_state( JPH::CharacterBase::EGroundState state )
    {
        switch( state )
        {
        case JPH::CharacterBase::EGroundState::OnGround: return ground_state::on_ground;
        case JPH::CharacterBase::EGroundState::OnSteepGround: return ground_state::on_steep_ground;
        case JPH::CharacterBase::EGroundState::NotSupported: return ground_state::not_supported;
        case JPH::CharacterBase::EGroundState::InAir: break;
        }
        return ground_state::in_air;
    }

    void characters::create( entt::entity e )
    {
        const character_controller& c = m_registry.get<character_controller>( e );
        const glm::vec3 position = scene::world_pose( m_registry, e ).position;
        const float radius = std::max( c.radius, 0.05f );
        const float half_height = std::max( ( c.height - 2.0f * radius ) * 0.5f, 0.01f );

        // 立ったカプセル。キャラクターの位置が足元になるように持ち上げる
        const JPH::RefConst<JPH::Shape> capsule =
            new JPH::RotatedTranslatedShape( JPH::Vec3( 0.0f, half_height + radius, 0.0f ), JPH::Quat::sIdentity(),
                                             new JPH::CapsuleShape( half_height, radius ) );
        const JPH::ObjectLayer character_layer = object_layer( c.layer, true );

        JPH::CharacterVirtualSettings settings;
        settings.mShape = capsule;
        settings.mInnerBodyShape = capsule;   // 問い合わせに当たり、dynamic の物体がぶつかる内側の物体
        settings.mInnerBodyLayer = character_layer;
        settings.mMaxSlopeAngle = c.max_slope;
        settings.mMass = c.mass;
        settings.mMaxStrength = c.max_push_force;
        settings.mSupportingVolume = JPH::Plane( JPH::Vec3::sAxisY(), -radius );   // 足元の半球に触れたものだけが支え
        JPH::Ref<JPH::CharacterVirtual> character =
            new JPH::CharacterVirtual( &settings, to_jolt( position ), JPH::Quat::sIdentity(), make_user_data( e, false ), &m_jolt.system() );
        m_registry.emplace<character_state>( e, character_state{ .character = std::move( character ), .previous = position, .current = position,
                                                                .written = position, .step_height = c.step_height, .layer = character_layer } );
    }

    void characters::step( float dt )
    {
        const JPH::Vec3 gravity = m_jolt.system().GetGravity();
        for( auto [ e, state ] : m_registry.view<character_state>().each() )
        {
            JPH::CharacterVirtual& ch = *state.character;
            character_input* input = m_registry.try_get<character_input>( e );

            ch.UpdateGroundVelocity();
            const JPH::Vec3 up = ch.GetUp();
            const JPH::Vec3 vertical = ch.GetLinearVelocity().Dot( up ) * up;
            const JPH::Vec3 ground_velocity = ch.GetGroundVelocity();
            const bool on_ground = ch.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
            const bool moving_towards_ground = ( vertical - ground_velocity ).Dot( up ) < 0.1f;

            JPH::Vec3 velocity = on_ground && moving_towards_ground ? ground_velocity : vertical;
            if( input != nullptr && input->jump )
            {
                if( on_ground && moving_towards_ground )
                {
                    velocity += input->jump_speed * up;
                }
                input->jump = false;
            }
            velocity += gravity * dt;
            if( input != nullptr )
            {
                const JPH::Vec3 move = to_jolt( input->move_velocity );
                velocity += move - move.Dot( up ) * up;
            }
            ch.SetLinearVelocity( velocity );

            JPH::CharacterVirtual::ExtendedUpdateSettings settings;
            settings.mWalkStairsStepUp = up * state.step_height;
            settings.mStickToFloorStepDown = -up * std::max( state.step_height, 0.5f );
            ch.ExtendedUpdate( dt, gravity, settings, JPH::DefaultBroadPhaseLayerFilter( m_jolt.broad_phase_filter(), state.layer ),
                               JPH::DefaultObjectLayerFilter( m_jolt.pair_filter(), state.layer ), JPH::IgnoreSingleBodyFilter( ch.GetInnerBodyID() ),
                               {}, m_jolt.temp() );

            state.previous = state.current;
            state.current = to_glm( JPH::Vec3( ch.GetPosition() ) );
        }
    }

    void characters::teleport( character_state& state, const glm::vec3& position )
    {
        if( position != state.written )
        {
            state.character->SetPosition( to_jolt( position ) );
            state.previous = state.current = state.written = position;
        }
    }
}
