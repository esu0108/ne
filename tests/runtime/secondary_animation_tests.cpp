// secondary_animation のステージ: 揺れもの(anim::spring_bone_world)とジョイントアタッチメント(anim::joint_attachment)。
// 揺れもの: アニメーションのポーズのまま止まる、重力と長さ、遅れて付いてくる、collider、
// 瞬間移動と並びの patch でやり直す(値だけの patch ではやり直さない)、一時停止、フレームの刻み、シーンのファイル

#include "support/test_assets.h"

#include "ne/anim/animation_world.h"
#include "ne/anim/components.h"
#include "ne/anim/joint_attachments.h"
#include "ne/anim/skeleton.h"
#include "ne/anim/spring_bones.h"
#include "ne/job/job.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <memory>
#include <thread>

using namespace ne;

namespace
{
    constexpr guid skeleton_id{ 0, 20 };
    constexpr float bone = 0.5f;

    // ルート(原点)→ a(ルートと同じ所)→ b → c が +X に 0.5 ずつ並ぶ(横に伸びたしっぽ)。スキンのジョイントは全部
    std::vector<std::byte> make_skeleton()
    {
        const test::test_joint joints[] = { { "root", -1, glm::vec3( 0.0f ) }, { "a", 0, glm::vec3( 0.0f ) }, { "b", 1, glm::vec3( bone, 0.0f, 0.0f ) },
                                            { "c", 2, glm::vec3( bone, 0.0f, 0.0f ) } };
        return test::make_skeleton_file( skeleton_id, joints );
    }

    struct spring_fixture
    {
        spring_fixture()
        {
            folder.add( skeleton_id, "skeleton", "tail.nskel", make_skeleton() );
            folder.finish();
            database = std::make_unique<asset::asset_database>( asset::asset_database::load( folder.path() ).value() );
            skeletons = std::make_unique<anim::skeleton_assets>( *database, *jobs );
            skeleton = skeletons->load( skeleton_id );
            for( int i = 0; i < 2000 && skeleton.state() == asset::asset_state::loading; ++i )
            {
                skeletons->update();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            REQUIRE( skeleton.get() != nullptr );
            animation = std::make_unique<anim::animation_world>( scene, *jobs );
            springs = std::make_unique<anim::spring_bone_world>( scene, *jobs );
        }

        ~spring_fixture()
        {
            springs.reset();
            animation.reset();
            scene.registry().clear();
            skeleton = {};
            skeletons.reset();
        }

        entt::entity add( const anim::spring_bones& settings, const glm::vec3& position = glm::vec3( 0.0f ) )
        {
            entt::registry& registry = scene.registry();
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry.emplace<anim::animator>( e, anim::animator{ .skeleton = skeleton } );
            registry.emplace<anim::spring_bones>( e, settings );
            return e;
        }

        // アニメーション → 揺れもの → ジョイントアタッチメント(フレームのステージの順)
        void frame( float delta_time = 1.0f / 60.0f )
        {
            animation->update( delta_time );
            springs->update( delta_time );
            anim::place_joint_attachments( scene.registry() );
        }

        // parent のジョイント joint に付けた子
        entt::entity attach( entt::entity parent, std::string joint_name, const scene::transform& offset = {} )
        {
            entt::registry& registry = scene.registry();
            const entt::entity child = registry.create();
            registry.emplace<scene::transform>( child );
            scene::set_parent( registry, child, parent, false );
            registry.emplace<anim::joint_attachment>( child, anim::joint_attachment{ .joint = std::move( joint_name ), .offset = offset } );
            return child;
        }

        void move( entt::entity e, const glm::vec3& position )
        {
            scene.registry().patch<scene::transform>( e, [ & ]( scene::transform& t ) { t.position = position; } );
        }

        // ジョイントのモデル空間の位置
        glm::vec3 joint( entt::entity e, u32 j ) { return glm::vec3( scene.registry().get<anim::pose>( e ).model()[ j ][ 3 ] ); }

        // 初期のポーズのまま(ジョイントの位置と向きが揃っている)
        bool at_rest( entt::entity e, float tolerance = 1e-4f )
        {
            const anim::pose& p = scene.registry().get<anim::pose>( e );
            for( u32 j = 0; j < 4; ++j )
            {
                const glm::mat4 expected = glm::translate( glm::mat4( 1.0f ), glm::vec3( j < 2 ? 0.0f : bone * static_cast<float>( j - 1 ), 0.0f, 0.0f ) );
                for( int c = 0; c < 4; ++c )
                {
                    if( glm::length( p.model()[ j ][ c ] - expected[ c ] ) > tolerance )
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        test::asset_folder folder;
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 3 } ).value();
        std::unique_ptr<asset::asset_database> database;
        std::unique_ptr<anim::skeleton_assets> skeletons;
        anim::skeleton_asset skeleton;
        scene::scene scene;
        std::unique_ptr<anim::animation_world> animation;
        std::unique_ptr<anim::spring_bone_world> springs;
    };

    void count_patch( int& count, entt::registry&, entt::entity ) { ++count; }

    anim::spring_bones tail( float stiffness, float gravity, float drag = 0.4f )
    {
        return { .chains = { { .joints = { "a" }, .stiffness = stiffness, .drag = drag, .gravity_power = gravity } } };
    }
}

TEST_SUITE( "spring_bones" )
{
    TEST_CASE_FIXTURE( spring_fixture, "重力が無く体が止まっていれば、アニメーションのポーズのまま" )
    {
        const entt::entity e = add( tail( 1.0f, 0.0f ) );
        for( int i = 0; i < 30; ++i )
        {
            frame();
        }
        CHECK( at_rest( e ) );
        CHECK( springs->statistics().entities == 1 );
        CHECK( springs->statistics().joints == 3 );   // a, b, c(c は仮の先端)
        CHECK( springs->statistics().steps == 2 );    // 60 Hz のフレームに 120 Hz のステップが 2 つ(1 体なので合計も 2)
    }

    TEST_CASE_FIXTURE( spring_fixture, "重力で垂れ、ボーンの長さを保つ。一時停止(0 秒)の間は垂れたまま" )
    {
        const entt::entity e = add( tail( 0.5f, 4.0f ) );
        for( int i = 0; i < 120; ++i )
        {
            frame();
        }
        CHECK( joint( e, 3 ).y < -0.2f );
        CHECK( glm::distance( joint( e, 1 ), joint( e, 2 ) ) == doctest::Approx( bone ).epsilon( 1e-3 ) );
        CHECK( glm::distance( joint( e, 2 ), joint( e, 3 ) ) == doctest::Approx( bone ).epsilon( 1e-3 ) );
        CHECK( joint( e, 1 ) == glm::vec3( 0.0f ) );   // 付けルートは動かない

        const glm::vec3 before = joint( e, 3 );
        frame( 0.0f );   // アニメーションがポーズを作り直しても、前の先端の位置で直す
        CHECK( glm::distance( joint( e, 3 ), before ) < 1e-4f );
        CHECK( springs->statistics().steps == 0 );
    }

    TEST_CASE_FIXTURE( spring_fixture, "体を動かすと先が遅れて付いてきて、止めるとアニメーションのポーズへ戻る" )
    {
        const entt::entity e = add( tail( 2.0f, 0.0f ) );
        frame();
        for( int i = 1; i <= 10; ++i )
        {
            move( e, glm::vec3( 0.0f, 0.05f * static_cast<float>( i ), 0.0f ) );   // 上へ 3 m/s
            frame();
        }
        CHECK( joint( e, 3 ).y < -0.05f );   // 先は体より下に残る(モデル空間で下へ曲がる)
        for( int i = 0; i < 600; ++i )
        {
            frame();
        }
        CHECK( at_rest( e, 1e-2f ) );
    }

    TEST_CASE_FIXTURE( spring_fixture, "collider の外へ押し出す" )
    {
        anim::spring_bones settings = tail( 0.2f, 6.0f );
        settings.chains[ 0 ].hit_radius = 0.05f;
        const glm::vec3 center( 0.8f, -0.5f, 0.0f );
        settings.colliders = { { .joint = "root", .shape = anim::spring_sphere{ .offset = center, .radius = 0.3f } } };
        const entt::entity e = add( settings );
        for( int i = 0; i < 240; ++i )
        {
            frame();
            for( const u32 j : { 2u, 3u } )   // a と b の先は球に入らず、hit_radius もおおよそ守る(残りの食い込みは 1 割ほど。collision_passes)
            {
                REQUIRE( glm::distance( joint( e, j ), center ) >= 0.3f + 0.05f * 0.85f );
            }
        }
        CHECK( joint( e, 3 ).y < 0.0f );   // 垂れてはいる

        SUBCASE( "当たる collider を選べる(番号が範囲の外なら当たらない)" )
        {
            scene.registry().patch<anim::spring_bones>( e, []( anim::spring_bones& s ) { s.chains[ 0 ].colliders = { 5 }; } );
            bool inside = false;
            for( int i = 0; i < 240; ++i )
            {
                frame();
                inside = inside || glm::distance( joint( e, 2 ), center ) < 0.3f || glm::distance( joint( e, 3 ), center ) < 0.3f;
            }
            CHECK( inside );
        }
    }

    TEST_CASE_FIXTURE( spring_fixture, "瞬間移動と、ジョイントの並びの patch で計算をやり直す" )
    {
        const entt::entity e = add( tail( 0.5f, 4.0f ) );
        for( int i = 0; i < 60; ++i )
        {
            frame();
        }
        REQUIRE_FALSE( at_rest( e, 1e-2f ) );

        SUBCASE( "reset_distance より大きく動く" )
        {
            scene.registry().get<anim::spring_bones>( e ).chains[ 0 ].gravity_power = 0.0f;   // patch しない(やり直しの理由にしない)
            move( e, glm::vec3( 10.0f, 0.0f, 0.0f ) );
            frame();
            CHECK( at_rest( e ) );
        }
        SUBCASE( "ジョイントの並びを変えて patch する" )
        {
            scene.registry().patch<anim::spring_bones>( e, []( anim::spring_bones& s ) {
                s.chains[ 0 ].joints = { "a", "b", "c" };   // 揺らすジョイントは同じでも、並びの書き方が変われば作り直す
                s.chains[ 0 ].gravity_power = 0.0f;
            } );
            frame();
            CHECK( at_rest( e ) );
        }
        SUBCASE( "値だけを patch しても揺れは続き、新しい値で進む(インスペクターで直している間も見える)" )
        {
            const float sagged = joint( e, 3 ).y;
            for( int i = 0; i < 30; ++i )
            {
                scene.registry().patch<anim::spring_bones>( e, []( anim::spring_bones& s ) { s.chains[ 0 ].gravity_power = 0.0f; } );
                frame();
                CHECK_FALSE( at_rest( e, 1e-2f ) );   // やり直さない
            }
            CHECK( joint( e, 3 ).y > sagged );   // 重力が無くなったので戻ってくる
        }
        SUBCASE( "spring_bones を外すと状態も外れ、ポーズはアニメーションのまま" )
        {
            scene.registry().remove<anim::spring_bones>( e );
            frame();
            CHECK( at_rest( e ) );
            CHECK( springs->statistics().entities == 0 );
        }
    }

    TEST_CASE( "フレームの刻みを変えても、固定ステップなので結果は近い" )
    {
        spring_fixture a;
        spring_fixture b;
        const entt::entity ea = a.add( tail( 0.5f, 4.0f ) );
        const entt::entity eb = b.add( tail( 0.5f, 4.0f ) );
        for( int i = 0; i < 60; ++i )
        {
            a.frame( 1.0f / 60.0f );
        }
        for( int i = 0; i < 40; ++i )
        {
            b.frame( 1.0f / 40.0f );
        }
        CHECK( glm::distance( a.joint( ea, 3 ), b.joint( eb, 3 ) ) < 0.02f );
    }

    TEST_CASE_FIXTURE( spring_fixture, "スケルトンに無いジョイントの鎖は揺らさない(警告を出す)" )
    {
        anim::spring_bones settings = tail( 1.0f, 4.0f );
        settings.chains[ 0 ].joints = { "missing" };
        settings.colliders = { { .joint = "nope" } };
        const entt::entity e = add( settings );
        frame();
        frame();
        CHECK( at_rest( e ) );
        CHECK( springs->statistics().entities == 0 );

        SUBCASE( "親子になっていない並び" )
        {
            scene.registry().patch<anim::spring_bones>( e, []( anim::spring_bones& s ) { s.chains[ 0 ].joints = { "a", "c" }; } );
            frame();
            CHECK( at_rest( e ) );
        }
    }

    TEST_CASE( "spring_bones はシーンのファイルに保存して読み直せる" )
    {
        scene::component_registry components;
        scene::register_components( components );
        anim::register_components( components );

        entt::registry source;
        const entt::entity e = source.create();
        source.emplace<anim::spring_bones>(
            e, anim::spring_bones{ .chains = { { .joints = { "hair_01", "hair_02" }, .stiffness = 0.7f, .drag = 0.2f, .gravity_power = 1.5f,
                                                  .gravity_dir = glm::vec3( 0.0f, -1.0f, 0.5f ), .hit_radius = 0.01f, .colliders = { 1 } } },
                                   .colliders = { { .joint = "head", .shape = anim::spring_sphere{ .offset = glm::vec3( 0, 0.1f, 0 ), .radius = 0.12f } },
                                                  { .joint = "neck",
                                                    .shape = anim::spring_capsule{ .offset = glm::vec3( 0 ), .tail = glm::vec3( 0, 0.2f, 0 ), .radius = 0.05f } } },
                                   .reset_distance = 2.0f } );
        const std::string text = scene::save_scene( source, components );

        entt::registry loaded;
        REQUIRE( scene::load_scene( text, loaded, components ) );
        const auto view = loaded.view<anim::spring_bones>();
        REQUIRE( view.size() == 1 );
        const anim::spring_bones& s = loaded.get<anim::spring_bones>( view.front() );
        REQUIRE( s.chains.size() == 1 );
        CHECK( s.chains[ 0 ].joints == std::vector<std::string>{ "hair_01", "hair_02" } );
        CHECK( s.chains[ 0 ].stiffness == doctest::Approx( 0.7f ) );
        CHECK( s.chains[ 0 ].gravity_dir.z == doctest::Approx( 0.5f ) );
        CHECK( s.chains[ 0 ].colliders == std::vector<u32>{ 1 } );
        REQUIRE( s.colliders.size() == 2 );
        CHECK( std::get<anim::spring_sphere>( s.colliders[ 0 ].shape ).radius == doctest::Approx( 0.12f ) );
        CHECK( std::get<anim::spring_capsule>( s.colliders[ 1 ].shape ).tail.y == doctest::Approx( 0.2f ) );
        CHECK( s.reset_distance == doctest::Approx( 2.0f ) );
    }
}

TEST_SUITE( "joint_attachments" )
{
    TEST_CASE_FIXTURE( spring_fixture, "ジョイントアタッチメント: ワールドのトランスフォームは 親 × ジョイント × offset。揺れたジョイントにも付いていく" )
    {
        const entt::entity parent = add( tail( 0.5f, 4.0f ), glm::vec3( 2.0f, 1.0f, 0.0f ) );
        const scene::transform offset{ .position = glm::vec3( 0.0f, 0.1f, 0.0f ), .rotation = glm::angleAxis( 0.5f, glm::vec3( 0, 0, 1 ) ),
                                       .scale = glm::vec3( 0.5f ) };
        const entt::entity hat = attach( parent, "c", offset );
        const auto expected = [ & ] {
            return scene::world_matrix( scene.registry(), parent ) * scene.registry().get<anim::pose>( parent ).model()[ 3 ] * offset.matrix();
        };
        for( int i = 0; i < 60; ++i )
        {
            frame();
            const glm::mat4 world = scene::world_matrix( scene.registry(), hat );
            const glm::mat4 want = expected();
            for( int c = 0; c < 4; ++c )
            {
                REQUIRE( glm::length( world[ c ] - want[ c ] ) < 1e-4f );
            }
        }
        CHECK( glm::vec3( scene::world_matrix( scene.registry(), hat )[ 3 ] ).y < 1.0f );   // 垂れたしっぽの先に付いて下がった

        SUBCASE( "親を動かすと付いてくる" )
        {
            move( parent, glm::vec3( 5.0f, 1.0f, 0.0f ) );
            frame();
            CHECK( glm::length( scene::world_matrix( scene.registry(), hat )[ 3 ] - expected()[ 3 ] ) < 1e-4f );
        }
        SUBCASE( "ジョイントの名前を変えると求め直す" )
        {
            scene.registry().patch<anim::joint_attachment>( hat, []( anim::joint_attachment& a ) { a.joint = "root"; } );
            frame();
            const glm::mat4 want = scene::world_matrix( scene.registry(), parent ) * offset.matrix();
            CHECK( glm::length( scene::world_matrix( scene.registry(), hat )[ 3 ] - want[ 3 ] ) < 1e-4f );
        }
    }

    TEST_CASE_FIXTURE( spring_fixture, "ジョイントアタッチメント: ポーズが変わらなければ transform を patch しない" )
    {
        const entt::entity parent = add( tail( 1.0f, 0.0f ) );
        const entt::entity hat = attach( parent, "b" );
        frame();
        int patched = 0;
        entt::scoped_connection watch = scene.registry().on_update<scene::transform>().connect<&count_patch>( patched );
        for( int i = 0; i < 10; ++i )
        {
            frame();
        }
        CHECK( patched == 0 );
        CHECK( glm::vec3( scene.registry().get<scene::transform>( hat ).position ) == glm::vec3( bone, 0.0f, 0.0f ) );
    }

    TEST_CASE_FIXTURE( spring_fixture, "ジョイントアタッチメント: スケルトンに無いジョイント、animator の無い親、親の無い子は transform に触らない" )
    {
        const entt::entity parent = add( tail( 1.0f, 0.0f ) );
        const scene::transform start{ .position = glm::vec3( 7.0f, 0.0f, 0.0f ) };
        const entt::entity missing = attach( parent, "nope" );
        scene.registry().replace<scene::transform>( missing, start );

        const entt::entity plain = scene.registry().create();
        scene.registry().emplace<scene::transform>( plain );
        const entt::entity orphan_parent = attach( plain, "b" );
        scene.registry().replace<scene::transform>( orphan_parent, start );

        const entt::entity root = scene.registry().create();
        scene.registry().emplace<scene::transform>( root, start );
        scene.registry().emplace<anim::joint_attachment>( root, anim::joint_attachment{ .joint = "b" } );

        for( int i = 0; i < 3; ++i )
        {
            frame();
        }
        for( const entt::entity e : { missing, orphan_parent, root } )
        {
            CHECK( scene.registry().get<scene::transform>( e ).position == start.position );
        }
    }

    TEST_CASE( "register_systems: animation のステージにポーズ、secondary_animation のステージに揺れもの → ジョイントアタッチメント" )
    {
        spring_fixture f;
        scene::frame_schedule schedule;
        anim::register_systems( schedule, *f.animation, f.springs.get() );
        CHECK( schedule.size( scene::frame_stage::animation ) == 1 );
        CHECK( schedule.size( scene::frame_stage::secondary_animation ) == 1 );

        const entt::entity parent = f.add( tail( 0.5f, 4.0f ) );
        const entt::entity hat = f.attach( parent, "c" );
        for( int i = 0; i < 30; ++i )
        {
            const scene::frame_info info{ .number = static_cast<u64>( i ), .delta_time = 1.0f / 60.0f };
            schedule.run( scene::frame_stage::animation, info );
            schedule.run( scene::frame_stage::secondary_animation, info );
        }
        CHECK( f.springs->statistics().entities == 1 );
        // 揺れた後のジョイントに付いている(揺れの前に置いたなら、アニメーションのポーズの (1, 0, 0) のまま)
        const glm::vec3 tip = f.joint( parent, 3 );
        CHECK( tip.y < -0.1f );
        CHECK( glm::length( f.scene.registry().get<scene::transform>( hat ).position - tip ) < 1e-4f );
    }

    TEST_CASE( "joint_attachment はシーンのファイルに保存して読み直せる" )
    {
        scene::component_registry components;
        scene::register_components( components );
        anim::register_components( components );

        entt::registry source;
        const entt::entity e = source.create();
        source.emplace<anim::joint_attachment>( e, anim::joint_attachment{ .joint = "hand_r", .offset = { .position = glm::vec3( 0, 0.2f, 0 ), .scale = glm::vec3( 2.0f ) } } );
        const std::string text = scene::save_scene( source, components );

        entt::registry loaded;
        REQUIRE( scene::load_scene( text, loaded, components ) );
        const auto view = loaded.view<anim::joint_attachment>();
        REQUIRE( view.size() == 1 );
        const anim::joint_attachment& a = loaded.get<anim::joint_attachment>( view.front() );
        CHECK( a.joint == "hand_r" );
        CHECK( a.offset.position.y == doctest::Approx( 0.2f ) );
        CHECK( a.offset.scale.x == doctest::Approx( 2.0f ) );
    }
}
