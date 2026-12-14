// シーンの光のコンポーネントから描画の光を作る(app::lighting_from())

#include "ne/app/lighting.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

using namespace ne;

namespace
{
    bool near( const glm::vec3& a, const glm::vec3& b, float eps = 1e-4f ) { return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec3( eps ) ) ); }
}

TEST_SUITE( "lighting" )
{
    TEST_CASE( "光のエンティティが無ければ既定の値" )
    {
        scene::scene world;
        const app::scene_lighting lighting = app::lighting_from( world.registry() );
        const render::directional_light defaults;
        CHECK( lighting.directional_lights == 0 );
        CHECK( near( lighting.light.direction, defaults.direction ) );
        CHECK( near( lighting.light.illuminance, defaults.illuminance ) );
        CHECK( near( lighting.light.sky_ambient, defaults.sky_ambient ) );
    }

    TEST_CASE( "平行光源: 向きはワールドの -Z(親の回転に従う)、照度は色 × 強さ。環境光も使う" )
    {
        scene::scene world;
        entt::registry& registry = world.registry();
        const entt::entity sun = registry.create();
        registry.emplace<scene::transform>( sun, scene::transform{ .rotation = glm::angleAxis( glm::radians( -90.0f ), glm::vec3( 1, 0, 0 ) ) } );
        registry.emplace<scene::directional_light>( sun, scene::directional_light{ .color = glm::vec3( 1.0f, 0.5f, 0.25f ), .illuminance = 4.0f } );
        const entt::entity ambient = registry.create();
        registry.emplace<scene::ambient_light>( ambient, scene::ambient_light{ .sky = glm::vec3( 0.5f ), .ground = glm::vec3( 0.25f ) } );

        app::scene_lighting lighting = app::lighting_from( registry );
        CHECK( lighting.directional_lights == 1 );
        CHECK( near( lighting.light.direction, glm::vec3( 0.0f, -1.0f, 0.0f ) ) );   // 真下
        CHECK( near( lighting.light.illuminance, glm::vec3( 4.0f, 2.0f, 1.0f ) ) );
        CHECK( near( lighting.light.sky_ambient, glm::vec3( 0.5f ) ) );
        CHECK( near( lighting.light.ground_ambient, glm::vec3( 0.25f ) ) );

        // 親を Y 軸で回すと向きも回る(ワールドのトランスフォーム。update_world_transforms() の前でも今の値)
        const entt::entity pivot = registry.create();
        registry.emplace<scene::transform>( pivot, scene::transform{ .rotation = glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0, 0, 1 ) ) } );
        scene::set_parent( registry, sun, pivot, false );
        lighting = app::lighting_from( registry );
        CHECK( near( lighting.light.direction, glm::vec3( 1.0f, 0.0f, 0.0f ) ) );
    }

    TEST_CASE( "平行光源が2つ以上なら数を返す(使うのは1つ)" )
    {
        scene::scene world;
        entt::registry& registry = world.registry();
        for( int i = 0; i < 3; ++i )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e );
            registry.emplace<scene::directional_light>( e );
        }
        CHECK( app::lighting_from( registry ).directional_lights == 3 );
    }

    TEST_CASE( "点光源とスポットライト: 位置と向きはワールド(親を含む)、光度は色 × 強さ、角度はそのまま" )
    {
        scene::scene world;
        entt::registry& registry = world.registry();
        const entt::entity pivot = registry.create();
        registry.emplace<scene::transform>( pivot, scene::transform{ .position = glm::vec3( 10.0f, 0.0f, 0.0f ) } );
        const entt::entity bulb = registry.create();
        registry.emplace<scene::transform>( bulb, scene::transform{ .position = glm::vec3( 0.0f, 2.0f, 0.0f ) } );
        registry.emplace<scene::point_light>( bulb, scene::point_light{ .color = glm::vec3( 1.0f, 0.5f, 0.0f ), .intensity = 4.0f, .range = 3.0f } );
        scene::set_parent( registry, bulb, pivot, false );
        const entt::entity spot = registry.create();
        registry.emplace<scene::transform>( spot, scene::transform{ .rotation = glm::angleAxis( glm::radians( -90.0f ), glm::vec3( 1, 0, 0 ) ) } );
        registry.emplace<scene::spot_light>( spot, scene::spot_light{ .inner_angle = 0.2f, .outer_angle = 0.4f } );
        const entt::entity no_transform = registry.create();
        registry.emplace<scene::point_light>( no_transform );   // transform の無い光は使わない

        const app::scene_lighting lighting = app::lighting_from( registry );
        REQUIRE( lighting.local_lights.size() == 2 );
        const render::local_light& p = lighting.local_lights[ 0 ];
        CHECK( near( p.position, glm::vec3( 10.0f, 2.0f, 0.0f ) ) );
        CHECK( near( p.intensity, glm::vec3( 4.0f, 2.0f, 0.0f ) ) );
        CHECK( p.range == 3.0f );
        CHECK_FALSE( p.spot() );
        const render::local_light& s = lighting.local_lights[ 1 ];
        CHECK( s.spot() );
        CHECK( near( s.direction, glm::vec3( 0.0f, -1.0f, 0.0f ) ) );
        CHECK( s.inner_angle == 0.2f );
        CHECK( s.outer_angle == 0.4f );

        // 作り直すときは前の光を消す
        app::scene_lighting reused = lighting;
        registry.destroy( spot );
        app::lighting_from( registry, reused );
        CHECK( reused.local_lights.size() == 1 );
    }
}
