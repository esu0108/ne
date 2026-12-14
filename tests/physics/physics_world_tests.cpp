// 物理(ne::physics::physics_world): 物体の作成と削除、落下と補間、kinematic、瞬間移動、多数の物体

#include "ne/job/job.h"
#include "ne/physics/components.h"
#include "ne/physics/context.h"
#include "ne/physics/debug_draw.h"
#include "support/test_assets.h"
#include "ne/physics/physics_world.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"
#include "ne/scene/simulation.h"
#include "support/wait.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

#include <chrono>
#include <cmath>
#include <thread>
#include <memory>

using namespace ne;

namespace
{
    // メッシュコライダーのテストに使うアセット(床の正方形と、壊れたファイル)
    constexpr guid floor_mesh{ 0, 100 };
    constexpr guid broken_mesh{ 0, 101 };
    constexpr guid missing_mesh{ 0, 102 };

    const asset::asset_database& shared_assets()
    {
        static test::asset_folder folder;
        static asset::asset_database database = [] {
            folder.add_floor_mesh( floor_mesh, 20.0f );
            folder.add_broken( broken_mesh, "mesh" );
            folder.finish();
            return asset::asset_database::load( folder.path() ).value();
        }();
        return database;
    }

    // 物理の全体の状態はプロセスに1つだけ(すべてのテストで共有する)
    physics::context& shared_context()
    {
        static std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();   // メッシュコライダーの読み込み
        static std::unique_ptr<physics::context> context =
            physics::context::create( { .worker_threads = 4, .assets = &shared_assets(), .jobs = jobs.get() } ).value();
        return *context;
    }

    struct physics_fixture
    {
        scene::scene world;
        scene::simulation simulation{ { .step = 1.0 / 64.0 } };
        std::unique_ptr<physics::physics_world> physics = physics::physics_world::create( shared_context(), world ).value();

        ~physics_fixture() { physics.reset(); }   // シーンより先に破棄する

        entt::registry& registry() { return world.registry(); }

        // 上面が y = top の大きな地面(static)
        entt::entity add_ground( float top = 0.0f )
        {
            const entt::entity e = registry().create();
            registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 0.0f, top - 0.5f, 0.0f ) } );
            registry().emplace<physics::collider>( e, physics::collider{ .shape = physics::box_shape{ glm::vec3( 50.0f, 0.5f, 50.0f ) } } );
            return e;
        }

        entt::entity add_sphere( const glm::vec3& position, float radius = 0.5f )
        {
            const entt::entity e = registry().create();
            registry().emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry().emplace<physics::collider>( e, physics::collider{ .shape = physics::sphere_shape{ radius } } );
            registry().emplace<physics::rigid_body>( e );
            return e;
        }

        // 実時間 seconds 秒を fps で進める
        void run( double seconds, double fps = 64.0 )
        {
            const int frames = static_cast<int>( std::lround( seconds * fps ) );
            for( int i = 0; i < frames; ++i )
            {
                physics->update( simulation.advance( 1.0 / fps ) );
            }
        }

        const scene::transform& t( entt::entity e ) { return registry().get<scene::transform>( e ); }
    };

    bool finite( const glm::vec3& v ) { return std::isfinite( v.x ) && std::isfinite( v.y ) && std::isfinite( v.z ); }

    // 足元が feet のキャラクター(既定の大きさ。操作の量は character_input)
    entt::entity add_character( entt::registry& registry, const glm::vec3& feet )
    {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e, scene::transform{ .position = feet } );
        registry.emplace<physics::character_controller>( e );
        registry.emplace<physics::character_input>( e );
        return e;
    }
}

TEST_SUITE( "physics" )
{
    TEST_CASE( "scaled_capsule: 半径は横の大きい方、高さの半分は縦の拡大(物理・デバッグ表示・ナビで同じ)" )
    {
        const physics::capsule_shape scaled = physics::scaled_capsule( { .half_height = 1.0f, .radius = 0.5f }, { 2.0f, -3.0f, -4.0f } );
        CHECK( scaled.radius == doctest::Approx( 2.0f ) );
        CHECK( scaled.half_height == doctest::Approx( 3.0f ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "球が地面に落ちて止まり、眠ると transform を書かなくなる" )
    {
        add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 5.0f, 0.0f ) );
        physics->update( simulation.advance( 0.0 ) );   // 物体を作る
        CHECK( physics->body_count() == 2 );
        CHECK( physics->active_body_count() == 1 );

        run( 0.5 );
        CHECK( t( ball ).position.y < 4.0f );   // 落ちている(0.5 秒で約 1.2 m)
        CHECK( physics->linear_velocity( ball ).y < -1.0f );   // 書き戻しで速度が失われていない(瞬間移動として扱われない)

        run( 5.0 );
        CHECK( t( ball ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
        CHECK( physics->active_body_count() == 0 );   // 眠った

        (void)world.extract_changes();
        run( 0.5 );
        CHECK_FALSE( world.has_changes() );   // 眠った物体は差分を出さない
    }

    TEST_CASE_FIXTURE( physics_fixture, "transform は前のステップと最後のステップの間を補間する" )
    {
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 5.0f, 0.0f ) );
        run( 0.5 );   // 速度が付くまで落とす
        const float before = physics->body_pose( ball )->position.y;

        // ちょうど1.5ステップ: 1 ステップ進め、補間係数は 0.5
        const scene::simulation_frame frame = simulation.advance( simulation.step() * 1.5 );
        CHECK( frame.steps == 1 );
        CHECK( frame.alpha == doctest::Approx( 0.5f ) );
        physics->update( frame );
        const float after = physics->body_pose( ball )->position.y;
        CHECK( after < before );
        CHECK( t( ball ).position.y == doctest::Approx( ( before + after ) * 0.5f ) );
    }

    TEST_CASE( "描画のフレームレートが違っても、同じ時間で同じ結果になる(固定ステップ)" )
    {
        physics_fixture fast;
        physics_fixture slow;
        for( physics_fixture* f : { &fast, &slow } )
        {
            f->add_ground();
            for( int i = 0; i < 8; ++i )
            {
                (void)f->add_sphere( glm::vec3( 0.3f * static_cast<float>( i % 3 ), 1.0f + 1.1f * static_cast<float>( i ), 0.2f * static_cast<float>( i % 2 ) ) );
            }
        }
        fast.run( 2.0, 256.0 );   // 1/256 と 1/32 はステップ(1/64)で割り切れるので、丸め誤差なく同じステップ数になる
        slow.run( 2.0, 32.0 );
        CHECK( fast.simulation.step_count() == slow.simulation.step_count() );

        auto fast_view = fast.registry().view<physics::rigid_body>();
        auto slow_view = slow.registry().view<physics::rigid_body>();
        auto it = slow_view.begin();
        for( const entt::entity e : fast_view )
        {
            const glm::vec3 a = fast.physics->body_pose( e )->position;
            const glm::vec3 b = slow.physics->body_pose( *it++ )->position;
            CHECK( glm::length( a - b ) < 1e-4f );
        }
    }

    TEST_CASE_FIXTURE( physics_fixture, "collider を外すと物体を消し、付け直すと作り直す。エンティティを破棄しても消える" )
    {
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 5.0f, 0.0f ) );
        run( 0.1 );
        CHECK( physics->body_count() == 1 );

        registry().remove<physics::collider>( ball );
        run( 0.1 );
        CHECK( physics->body_count() == 0 );
        CHECK_FALSE( physics->body_pose( ball ).has_value() );
        const float y = t( ball ).position.y;
        run( 0.5 );
        CHECK( t( ball ).position.y == y );   // もう動かさない

        registry().emplace<physics::collider>( ball, physics::collider{ .shape = physics::sphere_shape{} } );
        run( 0.1 );
        CHECK( physics->body_count() == 1 );
        CHECK( physics->body_pose( ball )->position.y < y );   // 今の transform から作り直して落ちている

        // 形を変えると作り直す(rigid_body を外すと static になる)
        registry().remove<physics::rigid_body>( ball );
        run( 0.1 );
        CHECK( physics->body_count() == 1 );
        CHECK( physics->active_body_count() == 0 );

        registry().destroy( ball );
        run( 0.1 );
        CHECK( physics->body_count() == 0 );
    }

    TEST_CASE_FIXTURE( physics_fixture, "registry.clear() ですべて消し、進める前に同じ番号で作り直しても進められる(エディタの再生を止めるとき)" )
    {
        add_ground();
        const entt::entity copy = add_ground( 0.2f );
        registry().patch<scene::transform>( copy, []( scene::transform& tr ) { tr.position.x += 3.0f; } );
        add_sphere( { 0.0f, 3.0f, 0.0f } );
        run( 0.5 );
        registry().patch<scene::transform>( copy, []( scene::transform& tr ) { tr.position.x += 1.0f; } );   // 動かしたまま
        registry().clear();
        const entt::entity ground = add_ground();   // 消したものと同じ番号(新しい世代)
        add_ground( 0.2f );
        const entt::entity ball = add_sphere( { 0.0f, 3.0f, 0.0f } );
        registry().patch<scene::transform>( ground, []( scene::transform& tr ) { tr.position.z += 0.1f; } );
        run( 1.0 );
        CHECK( t( ball ).position.y < 3.0f );
        CHECK( t( ball ).position.y > 0.0f );   // 床に載っている
    }

    TEST_CASE_FIXTURE( physics_fixture, "static の transform を動かすと物体も動き、載っていた物体が起きる" )
    {
        const entt::entity ground = add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 1.0f, 0.0f ) );
        run( 4.0 );
        CHECK( physics->active_body_count() == 0 );
        CHECK( t( ball ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );

        registry().patch<scene::transform>( ground, []( scene::transform& g ) { g.position.y -= 2.0f; } );
        physics->apply_changes();
        CHECK( physics->active_body_count() == 1 );   // 起きた
        run( 4.0 );
        CHECK( t( ball ).position.y == doctest::Approx( -1.5f ).epsilon( 0.02 ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "dynamic の transform を patch すると瞬間移動する(apply_changes() で反映し、同じフレームの patch はまとまる)" )
    {
        add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 0.5f, 0.0f ) );
        run( 2.0 );

        registry().patch<scene::transform>( ball, []( scene::transform& b ) { b.position = glm::vec3( 3.0f, 10.0f, 0.0f ); } );
        CHECK( physics->body_pose( ball )->position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );   // apply_changes() までは前のトランスフォーム
        registry().patch<scene::transform>( ball, []( scene::transform& b ) { b.position.y = 12.0f; } );   // 同じフレームの 2 回目
        physics->apply_changes();
        CHECK( physics->body_pose( ball )->position.y == doctest::Approx( 12.0f ) );   // 最後の patch のトランスフォームへ 1 回で
        registry().patch<scene::transform>( ball, []( scene::transform& b ) { b.position.y = 10.0f; } );
        physics->apply_changes();
        CHECK( physics->body_pose( ball )->position.y == doctest::Approx( 10.0f ) );
        physics->update( simulation.advance( simulation.step() * 0.5 ) );
        CHECK( t( ball ).position.x == doctest::Approx( 3.0f ) );
        CHECK( t( ball ).position.y > 9.9f );   // 元の位置との間を補間しない
        run( 3.0 );
        CHECK( t( ball ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "kinematic は transform を目標に動き、ぶつかった dynamic を押す" )
    {
        add_ground();
        const entt::entity pusher = registry().create();
        registry().emplace<scene::transform>( pusher, scene::transform{ .position = glm::vec3( -3.0f, 0.5f, 0.0f ) } );
        registry().emplace<physics::collider>( pusher );
        registry().emplace<physics::rigid_body>( pusher, physics::rigid_body{ .motion = physics::motion_type::kinematic } );
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 0.5f, 0.0f ) );
        run( 1.0 );

        // 1 秒かけて x = +2 まで動かす(毎フレーム目標を少しずつ進める)
        for( int i = 1; i <= 64; ++i )
        {
            registry().patch<scene::transform>( pusher, [ & ]( scene::transform& p ) { p.position.x = -3.0f + 5.0f * static_cast<float>( i ) / 64.0f; } );
            physics->update( simulation.advance( 1.0 / 64.0 ) );
        }
        run( 0.5 );
        CHECK( t( pusher ).position.x == doctest::Approx( 2.0f ) );   // kinematic の transform は書き換えない
        CHECK( physics->body_pose( pusher )->position.x == doctest::Approx( 2.0f ).epsilon( 0.01 ) );
        CHECK( glm::length( physics->linear_velocity( pusher ) ) < 1e-3f );   // 着いたら止まる
        CHECK( physics->body_pose( ball )->position.x > 2.4f );   // 押された
    }

    TEST_CASE_FIXTURE( physics_fixture, "親子: static の子は親について動き、載っていた物体が起きる" )
    {
        const entt::entity platform_entity = registry().create();
        registry().emplace<scene::transform>( platform_entity );
        const entt::entity ground = add_ground();
        scene::set_parent( registry(), ground, platform_entity );
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 1.0f, 0.0f ) );
        run( 4.0 );
        CHECK( physics->active_body_count() == 0 );

        registry().patch<scene::transform>( platform_entity, []( scene::transform& p ) { p.position.y = -2.0f; } );   // 子の transform は変わらない
        run( 4.0 );
        CHECK( physics->body_pose( ground )->position.y == doctest::Approx( -2.5f ) );
        CHECK( t( ball ).position.y == doctest::Approx( -1.5f ).epsilon( 0.02 ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "親子: kinematic の子は親を目標に動く" )
    {
        const entt::entity arm = registry().create();
        registry().emplace<scene::transform>( arm );
        const entt::entity hand = registry().create();
        registry().emplace<scene::transform>( hand, scene::transform{ .position = glm::vec3( 1.0f, 0.0f, 0.0f ) } );
        registry().emplace<physics::collider>( hand );
        registry().emplace<physics::rigid_body>( hand, physics::rigid_body{ .motion = physics::motion_type::kinematic } );
        scene::set_parent( registry(), hand, arm, false );
        run( 0.25 );
        CHECK( physics->body_pose( hand )->position.x == doctest::Approx( 1.0f ) );

        registry().patch<scene::transform>( arm, []( scene::transform& a ) { a.rotation = glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0, 1, 0 ) ); } );
        run( 0.25 );
        const glm::vec3 position = physics->body_pose( hand )->position;
        CHECK( position.x == doctest::Approx( 0.0f ).epsilon( 0.01 ) );
        CHECK( position.z == doctest::Approx( -1.0f ).epsilon( 0.01 ) );
        CHECK( t( hand ).position.x == doctest::Approx( 1.0f ) );   // ローカルは書き換えない
    }

    TEST_CASE_FIXTURE( physics_fixture, "親子: dynamic の子は物理がワールドのトランスフォームを決め、ローカルに直して書く。親が動いても引きずられない" )
    {
        add_ground();
        const entt::entity holder = registry().create();
        registry().emplace<scene::transform>( holder, scene::transform{ .position = glm::vec3( 5.0f, 0.0f, 0.0f ) } );
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 3.0f, 0.0f ) );
        scene::set_parent( registry(), ball, holder, false );   // ワールドでは (5, 3, 0)
        run( 4.0 );
        CHECK( physics->body_pose( ball )->position.x == doctest::Approx( 5.0f ).epsilon( 0.01 ) );
        CHECK( physics->body_pose( ball )->position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
        CHECK( t( ball ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );   // 親は原点の高さなのでローカルも同じ
        CHECK( physics->active_body_count() == 0 );

        registry().patch<scene::transform>( holder, []( scene::transform& h ) { h.position.x = 15.0f; } );
        run( 0.25 );
        CHECK( physics->body_pose( ball )->position.x == doctest::Approx( 5.0f ).epsilon( 0.01 ) );   // 眠ったまま
        CHECK( t( ball ).position.x == doctest::Approx( -10.0f ).epsilon( 0.01 ) );                    // ワールドを保つローカル
        CHECK( scene::world_pose( registry(), ball ).position.x == doctest::Approx( 5.0f ).epsilon( 0.01 ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "力積を加えると眠っていた物体が起きて動く" )
    {
        add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 0.5f, 0.0f ) );
        run( 3.0 );
        CHECK( physics->active_body_count() == 0 );

        physics->add_impulse( ball, glm::vec3( 0.0f, 2000.0f, 0.0f ) );   // 約 524 kg の球を 3.8 m/s で上へ
        CHECK( physics->linear_velocity( ball ).y > 3.0f );
        run( 0.2 );
        CHECK( t( ball ).position.y > 0.8f );
    }

    TEST_CASE_FIXTURE( physics_fixture, "スケールを形に掛け、変えると作り直す" )
    {
        add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 3.0f, 0.0f ) );
        registry().patch<scene::transform>( ball, []( scene::transform& b ) { b.scale = glm::vec3( 2.0f ); } );
        run( 4.0 );
        CHECK( t( ball ).position.y == doctest::Approx( 1.0f ).epsilon( 0.02 ) );   // 半径 0.5 × 2

        registry().patch<scene::transform>( ball, []( scene::transform& b ) { b.scale = glm::vec3( 4.0f ); } );
        run( 4.0 );
        CHECK( t( ball ).position.y == doctest::Approx( 2.0f ).epsilon( 0.02 ) );
    }

    TEST_CASE( "作る前から collider を持っていたエンティティにも物体を作る" )
    {
        scene::scene world;
        const entt::entity e = world.registry().create();
        world.registry().emplace<scene::transform>( e );
        world.registry().emplace<physics::collider>( e );
        auto simulation = physics::physics_world::create( shared_context(), world ).value();
        simulation->update( {} );
        CHECK( simulation->body_count() == 1 );
        simulation.reset();
        CHECK( world.registry().valid( e ) );   // シーンのエンティティはそのまま
    }

    TEST_CASE_FIXTURE( physics_fixture, "多数の物体を積み上げる(Jolt のジョブをワーカーで並列に動かす)" )
    {
        add_ground();
        constexpr int side = 10;
        constexpr int layers = 10;   // 1000 個
        for( int y = 0; y < layers; ++y )
        {
            for( int z = 0; z < side; ++z )
            {
                for( int x = 0; x < side; ++x )
                {
                    const entt::entity e = registry().create();
                    registry().emplace<scene::transform>(
                        e, scene::transform{ .position = glm::vec3( static_cast<float>( x - side / 2 ) * 1.05f + 0.01f * static_cast<float>( y ),
                                                                    0.5f + static_cast<float>( y ) * 1.05f,
                                                                    static_cast<float>( z - side / 2 ) * 1.05f ),
                                             .rotation = glm::angleAxis( 0.1f * static_cast<float>( x + y ), glm::vec3( 0.0f, 1.0f, 0.0f ) ) } );
                    registry().emplace<physics::collider>( e );
                    registry().emplace<physics::rigid_body>( e );
                }
            }
        }
        run( 3.0 );
        CHECK( physics->body_count() == side * side * layers + 1 );
        for( const entt::entity e : registry().view<physics::rigid_body>() )
        {
            const glm::vec3 p = t( e ).position;
            REQUIRE( finite( p ) );
            CHECK( p.y > 0.3f );   // 地面を突き抜けていない
        }
    }
}

TEST_SUITE( "physics.query" )
{
    TEST_CASE_FIXTURE( physics_fixture, "レイキャスト: 最初に当たる物体、点、法線、距離。除くエンティティとレイヤーで絞り込む" )
    {
        const entt::entity ground = add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 3.0f, 0.0f ) );
        physics->apply_changes();

        auto hit = physics->raycast( glm::vec3( 0.0f, 10.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 100.0f );
        REQUIRE( hit.has_value() );
        CHECK( hit->entity == ball );
        CHECK( hit->position.y == doctest::Approx( 3.5f ) );
        CHECK( hit->distance == doctest::Approx( 6.5f ) );
        CHECK( hit->normal.y == doctest::Approx( 1.0f ) );

        hit = physics->raycast( glm::vec3( 0.0f, 10.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 100.0f, { .ignore = ball } );
        REQUIRE( hit.has_value() );
        CHECK( hit->entity == ground );
        CHECK( hit->position.y == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );

        CHECK_FALSE( physics->raycast( glm::vec3( 0.0f, 10.0f, 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ), 100.0f ).has_value() );   // 上には何も無い
        CHECK_FALSE( physics->raycast( glm::vec3( 0.0f, 10.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 5.0f ).has_value() );   // 届かない
        CHECK_FALSE( physics->raycast( glm::vec3( 0.0f, 10.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 100.0f,
                                       { .layers = physics::layer_bit( 1 ) } ).has_value() );   // レイヤー 1 には何も無い
    }

    TEST_CASE_FIXTURE( physics_fixture, "重なり: 置いた形に重なる物体を1回ずつ" )
    {
        add_ground();
        const entt::entity a = add_sphere( glm::vec3( -1.0f, 3.0f, 0.0f ) );
        const entt::entity b = add_sphere( glm::vec3( 1.0f, 3.0f, 0.0f ) );
        (void)add_sphere( glm::vec3( 5.0f, 3.0f, 0.0f ) );
        physics->apply_changes();

        std::vector<entt::entity> found;
        physics->overlap( physics::box_shape{ glm::vec3( 2.0f, 0.5f, 0.5f ) }, scene::transform{ .position = glm::vec3( 0.0f, 3.0f, 0.0f ) }, found );
        REQUIRE( found.size() == 2 );
        CHECK( ( ( found[ 0 ] == a && found[ 1 ] == b ) || ( found[ 0 ] == b && found[ 1 ] == a ) ) );

        physics->overlap( physics::sphere_shape{ 0.2f }, scene::transform{ .position = glm::vec3( 0.0f, 3.0f, 0.0f ) }, found );
        CHECK( found.empty() );
    }

    TEST_CASE_FIXTURE( physics_fixture, "形を動かす: 最初に当たる位置の割合と法線" )
    {
        const entt::entity ground = add_ground();
        physics->apply_changes();

        auto hit = physics->cast( physics::sphere_shape{ 0.25f }, scene::transform{ .position = glm::vec3( 0.0f, 5.0f, 0.0f ) },
                                  glm::vec3( 0.0f, -10.0f, 0.0f ) );
        REQUIRE( hit.has_value() );
        CHECK( hit->entity == ground );
        CHECK( hit->fraction == doctest::Approx( 0.475f ).epsilon( 1e-3 ) );   // 4.75 m 進んで当たる
        CHECK( hit->normal.y == doctest::Approx( 1.0f ).epsilon( 1e-3 ) );
        CHECK( hit->position.y == doctest::Approx( 0.0f ).epsilon( 1e-3 ) );

        CHECK_FALSE( physics->cast( physics::sphere_shape{ 0.25f }, scene::transform{ .position = glm::vec3( 0.0f, 5.0f, 0.0f ) },
                                    glm::vec3( 0.0f, -2.0f, 0.0f ) ).has_value() );
    }
}

TEST_SUITE( "physics.layers" )
{
    TEST_CASE( "レイヤーの表で当たらないとした組はすり抜け、他の組とは当たる" )
    {
        physics::layer_table table;
        table.set_collides( 1, 1, false );
        CHECK_FALSE( table.collides( 1, 1 ) );
        CHECK( table.collides( 0, 1 ) );
        CHECK( table.collides( 1, 0 ) );

        scene::scene world;
        scene::simulation simulation{ { .step = 1.0 / 64.0 } };
        auto world_physics = physics::physics_world::create( shared_context(), world, { .layers = table } ).value();
        entt::registry& registry = world.registry();

        const entt::entity ground = registry.create();
        registry.emplace<scene::transform>( ground, scene::transform{ .position = glm::vec3( 0.0f, -0.5f, 0.0f ) } );
        registry.emplace<physics::collider>( ground, physics::collider{ .shape = physics::box_shape{ glm::vec3( 50.0f, 0.5f, 50.0f ) } } );

        entt::entity balls[ 2 ];
        for( int i = 0; i < 2; ++i )
        {
            balls[ i ] = registry.create();
            registry.emplace<scene::transform>( balls[ i ], scene::transform{ .position = glm::vec3( 0.0f, 0.5f + 1.5f * static_cast<float>( i ), 0.0f ) } );
            registry.emplace<physics::collider>( balls[ i ], physics::collider{ .shape = physics::sphere_shape{}, .layer = 1 } );
            registry.emplace<physics::rigid_body>( balls[ i ] );
        }
        for( int i = 0; i < 64 * 3; ++i )
        {
            world_physics->update( simulation.advance( 1.0 / 64.0 ) );
        }
        // 上の球は下の球をすり抜けて、地面(レイヤー 0)で止まる
        CHECK( registry.get<scene::transform>( balls[ 1 ] ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
        CHECK( registry.get<scene::transform>( balls[ 0 ] ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
        world_physics.reset();
    }
}

TEST_SUITE( "physics.contacts" )
{
    TEST_CASE_FIXTURE( physics_fixture, "接触のイベント: 報告する物体を含む組だけ、begin と end を1回ずつ" )
    {
        const entt::entity ground = add_ground();
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 2.5f, 0.0f ) );
        registry().patch<physics::collider>( ball, []( physics::collider& c ) { c.report_contacts = true; } );
        const entt::entity quiet = add_sphere( glm::vec3( 3.0f, 2.5f, 0.0f ) );   // 報告しない

        int begins = 0;
        int ends = 0;
        float first_speed = -1.0f;
        for( int i = 0; i < 64 * 2; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            for( const physics::contact_event& e : physics->contact_events() )
            {
                const bool pair = ( e.a == ball && e.b == ground ) || ( e.a == ground && e.b == ball );
                CHECK( pair );   // quiet と地面の組は報告しない
                if( e.type == physics::contact_event_type::end )
                {
                    ++ends;   // 着地の直後に、押し戻しでわずかに離れることがある
                    continue;
                }
                ++begins;
                if( first_speed < 0.0f )
                {
                    first_speed = e.approach_speed;
                    // 法線は a から b の向き
                    const float expected = e.a == ground ? 1.0f : -1.0f;
                    CHECK( e.normal.y == doctest::Approx( expected ).epsilon( 0.01 ) );
                }
            }
        }
        CHECK( begins >= 1 );
        CHECK( physics->active_body_count() == 0 );   // 眠っている
        CHECK( begins - ends == 1 );   // 眠っても触れたまま(Jolt が眠ったときに出す「離れた」は伝えない)

        // 起こして地面の上を転がす: 触れたままなので何も出ない
        physics->set_linear_velocity( ball, glm::vec3( 2.0f, 0.0f, 0.0f ) );
        for( int i = 0; i < 16; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            CHECK( physics->contact_events().empty() );
        }
        CHECK( physics->active_body_count() == 1 );
        CHECK( first_speed == doctest::Approx( 6.3f ).epsilon( 0.1 ) );   // 2 m 落ちた速さ sqrt( 2 * 9.81 * 2 )
        (void)quiet;

        // 物体が消えると end
        registry().destroy( ball );
        ends = 0;
        for( int i = 0; i < 4; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            for( const physics::contact_event& e : physics->contact_events() )
            {
                CHECK( e.type == physics::contact_event_type::end );
                CHECK( ( e.a == ball || e.b == ball ) );
                ++ends;
            }
        }
        CHECK( ends == 1 );
    }

    TEST_CASE_FIXTURE( physics_fixture, "接触のイベント: 跳ねて離れると end、また触れると begin" )
    {
        add_ground();
        const entt::entity ball = registry().create();
        registry().emplace<scene::transform>( ball, scene::transform{ .position = glm::vec3( 0.0f, 3.0f, 0.0f ) } );
        registry().emplace<physics::collider>( ball, physics::collider{ .shape = physics::sphere_shape{}, .restitution = 0.8f, .report_contacts = true } );
        registry().emplace<physics::rigid_body>( ball );

        int begins = 0;
        int ends = 0;
        for( int i = 0; i < 64 * 3; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            for( const physics::contact_event& e : physics->contact_events() )
            {
                ( e.type == physics::contact_event_type::begin ? begins : ends )++;
            }
        }
        CHECK( begins >= 2 );
        CHECK( ends >= 1 );
        CHECK( begins - ends <= 1 );   // 交互に起きる
    }
}

TEST_CASE_FIXTURE( physics_fixture, "時間の内訳: update とステップの回数、書き戻した数を数え、reset で 0 に戻す" )
{
    add_ground();
    (void)add_sphere( glm::vec3( 0.0f, 5.0f, 0.0f ) );
    physics->reset_statistics();
    for( int i = 0; i < 8; ++i )
    {
        physics->update( simulation.advance( 1.0 / 128.0 ) );   // 2 回に1回ステップが進む
    }
    const physics::physics_statistics& s = physics->statistics();
    CHECK( s.updates == 8 );
    CHECK( s.steps == 4 );
    CHECK( s.written == 6 );   // 落ちている球を書く(最初のステップまでの 2 回は、補間したトランスフォームが初めの位置のままなので書かない)
    CHECK( s.simulate_ms > 0.0 );
    physics->reset_statistics();
    CHECK( physics->statistics().updates == 0 );
    CHECK( physics->statistics().written == 0 );
}

TEST_CASE( "physics::context は同時に1つだけ" )
{
    (void)shared_context();
    CHECK_FALSE( physics::context::create().has_value() );
    CHECK( shared_context().worker_threads() == 4 );
}

TEST_SUITE( "physics.mesh" )
{
    TEST_CASE_FIXTURE( physics_fixture, "メッシュコライダー: 形ができてから物体を作り、球が載る。同じメッシュは共有する" )
    {
        const entt::entity floor = registry().create();
        registry().emplace<scene::transform>( floor );
        registry().emplace<physics::collider>( floor, physics::collider{ .shape = physics::mesh_shape{ floor_mesh } } );
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 3.0f, 0.0f ) );

        // 形は非同期に作る: できるまで床は無い(球だけ)
        test::pump_until( [ & ] { return physics->body_count() >= 2; }, [ & ] {
            physics->update( simulation.advance( 0.0 ) );
            std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        } );
        REQUIRE( physics->body_count() == 2 );

        run( 3.0 );
        CHECK( t( ball ).position.y == doctest::Approx( 0.5f ).epsilon( 0.02 ) );

        // スケールを掛けた2つ目(同じ形を共有して、すぐに作れる)
        const entt::entity raised = registry().create();
        registry().emplace<scene::transform>( raised, scene::transform{ .position = glm::vec3( 100.0f, 0.0f, 0.0f ), .scale = glm::vec3( 0.5f ) } );
        registry().emplace<physics::collider>( raised, physics::collider{ .shape = physics::mesh_shape{ floor_mesh } } );
        physics->apply_changes();
        CHECK( physics->body_count() == 3 );
        CHECK( physics->raycast( glm::vec3( 108.0f, 5.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 10.0f ).has_value() );       // 半分の 10 m 四方の中
        CHECK_FALSE( physics->raycast( glm::vec3( 112.0f, 5.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 10.0f ).has_value() );  // 外
    }

    TEST_CASE_FIXTURE( physics_fixture, "メッシュコライダー: 読めない・見つからないメッシュと dynamic には物体を作らない" )
    {
        for( const guid id : { broken_mesh, missing_mesh } )
        {
            const entt::entity e = registry().create();
            registry().emplace<scene::transform>( e );
            registry().emplace<physics::collider>( e, physics::collider{ .shape = physics::mesh_shape{ id } } );
        }
        const entt::entity moving = registry().create();
        registry().emplace<scene::transform>( moving );
        registry().emplace<physics::collider>( moving, physics::collider{ .shape = physics::mesh_shape{ floor_mesh } } );
        registry().emplace<physics::rigid_body>( moving );
        for( int i = 0; i < 200; ++i )
        {
            physics->update( simulation.advance( 0.0 ) );
            std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        }
        CHECK( physics->body_count() == 0 );

        std::vector<entt::entity> found;
        physics->overlap( physics::mesh_shape{ floor_mesh }, scene::transform{}, found );   // 問い合わせの形には使えない
        CHECK( found.empty() );
    }
}

TEST_SUITE( "physics.character" )
{

    TEST_CASE_FIXTURE( physics_fixture, "キャラクター: 落ちて地面に立ち、歩き、跳ぶ" )
    {
        add_ground();
        const entt::entity hero = add_character( registry(), glm::vec3( 0.0f, 2.0f, 0.0f ) );
        run( 1.5 );
        CHECK( t( hero ).position.y == doctest::Approx( 0.0f ).epsilon( 0.02 ) );   // 足元が地面
        CHECK( physics->character_ground( hero ) == physics::ground_state::on_ground );

        // 1 秒間、+X へ 3 m/s
        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 3.0f, 0.0f, 0.0f );
        run( 1.0 );
        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 0.0f );
        run( 0.2 );
        CHECK( t( hero ).position.x == doctest::Approx( 3.0f ).epsilon( 0.1 ) );
        CHECK( t( hero ).position.y == doctest::Approx( 0.0f ).epsilon( 0.02 ) );

        // 跳ぶ: 一度は 0.8 m 以上(5 m/s で約 1.27 m)上がり、また地面に立つ
        registry().get<physics::character_input>( hero ).jump = true;
        float highest = 0.0f;
        for( int i = 0; i < 64 * 2; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            highest = std::max( highest, t( hero ).position.y );
        }
        CHECK_FALSE( registry().get<physics::character_input>( hero ).jump );   // 使ったら戻す
        CHECK( highest > 0.8f );
        CHECK( t( hero ).position.y == doctest::Approx( 0.0f ).epsilon( 0.02 ) );
    }

    TEST_CASE_FIXTURE( physics_fixture, "キャラクター: 低い段差は上り、高い壁では止まる" )
    {
        add_ground();
        // x = 2 から先に高さ 0.25 m の段、x = 6 から先に高さ 2 m の壁
        const auto add_box = [ & ]( const glm::vec3& center, const glm::vec3& half ) {
            const entt::entity e = registry().create();
            registry().emplace<scene::transform>( e, scene::transform{ .position = center } );
            registry().emplace<physics::collider>( e, physics::collider{ .shape = physics::box_shape{ half } } );
        };
        add_box( glm::vec3( 4.0f, 0.125f, 0.0f ), glm::vec3( 2.0f, 0.125f, 3.0f ) );
        add_box( glm::vec3( 7.0f, 1.0f, 0.0f ), glm::vec3( 1.0f, 1.0f, 3.0f ) );

        const entt::entity hero = add_character( registry(), glm::vec3( 0.0f, 0.0f, 0.0f ) );
        run( 0.5 );
        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 3.0f, 0.0f, 0.0f );
        run( 1.2 );   // 段の上(x ≈ 3.6)
        CHECK( t( hero ).position.y == doctest::Approx( 0.25f ).epsilon( 0.03 ) );
        run( 2.0 );   // 壁で止まる
        CHECK( t( hero ).position.x < 6.0f - 0.25f );
        CHECK( t( hero ).position.x > 5.0f );
        CHECK( t( hero ).position.y < 0.5f );
    }

    TEST_CASE_FIXTURE( physics_fixture, "キャラクター: 物体を押し、レイキャストに当たる。transform の patch で瞬間移動し、向きだけの patch では動かない" )
    {
        add_ground();
        const entt::entity hero = add_character( registry(), glm::vec3( 0.0f, 0.0f, 0.0f ) );
        const entt::entity box = registry().create();
        registry().emplace<scene::transform>( box, scene::transform{ .position = glm::vec3( 1.5f, 0.25f, 0.0f ) } );
        registry().emplace<physics::collider>( box, physics::collider{ .shape = physics::box_shape{ glm::vec3( 0.25f ) } } );
        registry().emplace<physics::rigid_body>( box, physics::rigid_body{ .mass = 5.0f } );
        run( 0.5 );

        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 2.0f, 0.0f, 0.0f );
        run( 1.5 );
        CHECK( t( box ).position.x > 2.0f );   // 押された

        const auto hit = physics->raycast( glm::vec3( t( hero ).position.x, 5.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 10.0f );
        REQUIRE( hit.has_value() );
        CHECK( hit->entity == hero );   // 内側の物体に当たる

        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 0.0f );
        run( 0.5 );
        const float x = t( hero ).position.x;
        registry().patch<scene::transform>( hero, []( scene::transform& h ) {
            h.rotation = glm::angleAxis( 1.0f, glm::vec3( 0.0f, 1.0f, 0.0f ) );
        } );
        run( 0.2 );
        CHECK( t( hero ).position.x == doctest::Approx( x ).epsilon( 1e-3 ) );   // 向きだけの patch は瞬間移動にしない

        registry().patch<scene::transform>( hero, []( scene::transform& h ) { h.position = glm::vec3( -5.0f, 3.0f, 0.0f ); } );
        physics->apply_changes();
        CHECK( physics->body_pose( hero )->position.x == doctest::Approx( -5.0f ) );
        run( 1.5 );
        CHECK( t( hero ).position.x == doctest::Approx( -5.0f ).epsilon( 0.01 ) );
        CHECK( t( hero ).position.y == doctest::Approx( 0.0f ).epsilon( 0.02 ) );
    }
}

TEST_CASE( "physics::register_components: collider の形(variant)と rigid_body をシーンのファイルで往復できる" )
{
    scene::component_registry components;
    scene::register_components( components );
    physics::register_components( components );

    entt::registry registry;
    const entt::entity e = registry.create();
    registry.emplace<physics::collider>( e, physics::collider{ .shape = physics::capsule_shape{ .half_height = 0.8f, .radius = 0.3f },
                                                              .friction = 0.9f,
                                                              .layer = 3 } );
    registry.emplace<physics::rigid_body>( e, physics::rigid_body{ .motion = physics::motion_type::kinematic, .mass = 12.0f } );
    registry.emplace<physics::character_controller>( e, physics::character_controller{ .height = 1.6f } );

    const std::string text = scene::save_scene( registry, components );
    CHECK( text.find( "\"capsule_shape\": {" ) != std::string::npos );
    CHECK( text.find( "\"motion\": \"kinematic\"" ) != std::string::npos );

    entt::registry out;
    const auto loaded = scene::load_scene( text, out, components );
    REQUIRE( loaded );
    const entt::entity r = loaded->entities[ 0 ];
    const physics::collider& c = out.get<physics::collider>( r );
    REQUIRE( std::holds_alternative<physics::capsule_shape>( c.shape ) );
    CHECK( std::get<physics::capsule_shape>( c.shape ).half_height == 0.8f );
    CHECK( c.friction == 0.9f );
    CHECK( c.layer == 3 );
    CHECK( out.get<physics::rigid_body>( r ).motion == physics::motion_type::kinematic );
    CHECK( out.get<physics::rigid_body>( r ).mass == 12.0f );
    CHECK( out.get<physics::character_controller>( r ).height == 1.6f );
}

TEST_CASE( "physics::draw_colliders: 形と動きの種類ごとの色。スケールを掛け、キャラクターは足元から立つカプセル" )
{
    entt::registry registry;
    const entt::entity ground = registry.create();
    registry.emplace<scene::transform>( ground, scene::transform{ .scale = glm::vec3( 2.0f, 1.0f, 1.0f ) } );
    registry.emplace<physics::collider>( ground, physics::collider{ .shape = physics::box_shape{ glm::vec3( 1.0f ) } } );
    const entt::entity ball = registry.create();
    registry.emplace<scene::transform>( ball );
    registry.emplace<physics::collider>( ball, physics::collider{ .shape = physics::sphere_shape{ 0.5f } } );
    registry.emplace<physics::rigid_body>( ball );
    const entt::entity walker = registry.create();
    registry.emplace<scene::transform>( walker );
    registry.emplace<physics::character_controller>( walker, physics::character_controller{ .height = 2.0f, .radius = 0.5f } );

    scene::debug_draw debug;
    const physics::collider_colors colors{ .static_body = glm::vec4( 1, 0, 0, 1 ), .dynamic = glm::vec4( 0, 1, 0, 1 ) };
    physics::draw_colliders( registry, debug, colors );
    const scene::debug_lines lines = debug.take( 0.0f );
    REQUIRE( lines.depth_tested.size() == ( 12 + 96 + 132 ) * 2 );
    // 色で分ける(並びの順は registry の都合)
    std::size_t red = 0, green = 0, yellow = 0;
    float max_x = 0.0f, top = 0.0f;
    for( const scene::debug_vertex& v : lines.depth_tested )
    {
        if( v.color == 0xFF0000FFu )   // 動かない物体
        {
            ++red;
            max_x = std::max( max_x, v.position.x );
        }
        else if( v.color == 0xFF00FF00u )   // dynamic
        {
            ++green;
        }
        else
        {
            ++yellow;   // キャラクター(既定の色)
            top = std::max( top, v.position.y );
        }
    }
    CHECK( red == 24 );
    CHECK( green == 192 );
    CHECK( yellow == 264 );
    CHECK( max_x == 2.0f );                    // 箱は軸ごとのスケール
    CHECK( top == doctest::Approx( 2.0f ) );   // 足元から頭まで
}

TEST_SUITE( "physics.sensors" )
{
    namespace
    {
        entt::entity add_sensor( entt::registry& registry, const glm::vec3& position, physics::layer layer = 0 )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry.emplace<physics::collider>(
                e, physics::collider{ .shape = physics::box_shape{ glm::vec3( 1.0f ) }, .layer = layer, .sensor = true } );
            return e;
        }

        std::vector<physics::sensor_event> events_of( const physics::physics_world& simulation, physics::sensor_event_type type )
        {
            std::vector<physics::sensor_event> out;
            for( const physics::sensor_event& e : simulation.sensor_events() )
            {
                if( e.type == type )
                {
                    out.push_back( e );
                }
            }
            return out;
        }
    }

    TEST_CASE_FIXTURE( physics_fixture, "センサー: 落ちてくる球が入ると enter、出ると exit。押し返さず、地面(static)とレイキャストには当たらない" )
    {
        add_ground();
        const entt::entity sensor = add_sensor( registry(), glm::vec3( 0.0f, 4.0f, 0.0f ) );   // 高さ 3〜5 m の箱
        const entt::entity ball = add_sphere( glm::vec3( 0.0f, 8.0f, 0.0f ), 0.25f );
        const entt::entity low = add_sensor( registry(), glm::vec3( 10.0f, 0.5f, 0.0f ) );   // 地面に触れている

        std::vector<physics::sensor_event> all;
        bool seen_inside = false;
        for( int i = 0; i < 64 * 3; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            all.insert( all.end(), physics->sensor_events().begin(), physics->sensor_events().end() );
            seen_inside = seen_inside || ( physics->sensor_overlaps( sensor ).size() == 1 && physics->sensor_overlaps( sensor )[ 0 ] == ball );
        }
        REQUIRE( all.size() == 2 );
        CHECK( all[ 0 ].type == physics::sensor_event_type::enter );
        CHECK( all[ 1 ].type == physics::sensor_event_type::exit );
        CHECK( all[ 0 ].sensor == sensor );
        CHECK( all[ 0 ].other == ball );
        CHECK( seen_inside );
        CHECK( physics->sensor_overlaps( sensor ).empty() );
        CHECK( physics->sensor_overlaps( low ).empty() );             // 地面は数えない
        CHECK( t( ball ).position.y == doctest::Approx( 0.25f ).epsilon( 0.05 ) );   // 突き抜けて地面まで落ちた
        CHECK( physics->body_count() == 2 );                           // センサーに物体は作らない(地面と球)
        const auto hit = physics->raycast( glm::vec3( 0.0f, 6.0f, 0.0f ), glm::vec3( 0.0f, -1.0f, 0.0f ), 10.0f );
        REQUIRE( hit );
        CHECK( hit->entity != sensor );
    }

    TEST_CASE_FIXTURE( physics_fixture, "センサー: キャラクターが歩いて入る・出る。中で消えたもの、センサーをやめたときは exit" )
    {
        add_ground();
        const entt::entity sensor = add_sensor( registry(), glm::vec3( 3.0f, 1.0f, 0.0f ) );   // x 2〜4 m
        const entt::entity hero = add_character( registry(), glm::vec3( 0.0f, 0.0f, 0.0f ) );
        run( 0.3 );
        CHECK( physics->sensor_overlaps( sensor ).empty() );

        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 3.0f, 0.0f, 0.0f );
        bool entered = false;
        for( int i = 0; i < 64 && !entered; ++i )
        {
            physics->update( simulation.advance( 1.0 / 64.0 ) );
            entered = !events_of( *physics, physics::sensor_event_type::enter ).empty();
        }
        REQUIRE( entered );
        CHECK( physics->sensor_overlaps( sensor ).size() == 1 );
        CHECK( physics->sensor_overlaps( sensor )[ 0 ] == hero );
        registry().get<physics::character_input>( hero ).move_velocity = glm::vec3( 0.0f );

        // 中の球を消すと exit(相手はもう破棄されている)
        const entt::entity ball = add_sphere( glm::vec3( 3.0f, 1.5f, 0.0f ), 0.2f );
        registry().get<physics::rigid_body>( ball ).gravity_factor = 0.0f;
        run( 0.1 );
        CHECK( physics->sensor_overlaps( sensor ).size() == 2 );
        registry().destroy( ball );
        CHECK( physics->sensor_overlaps( sensor ).size() == 1 );   // 消えたらすぐ中から外す(exit は次の update() に出る)
        physics->update( simulation.advance( 0.0 ) );               // ステップが 0 回でも出る
        const auto exits = events_of( *physics, physics::sensor_event_type::exit );
        REQUIRE( exits.size() == 1 );
        CHECK( exits[ 0 ].other == ball );
        CHECK_FALSE( registry().valid( exits[ 0 ].other ) );

        // センサーをやめると、中にあったものは exit。普通の物体になる
        registry().patch<physics::collider>( sensor, []( physics::collider& c ) { c.sensor = false; } );
        physics->update( simulation.advance( 1.0 / 64.0 ) );
        const auto stopped = events_of( *physics, physics::sensor_event_type::exit );
        REQUIRE( stopped.size() == 1 );
        CHECK( stopped[ 0 ].other == hero );
        CHECK( physics->sensor_overlaps( sensor ).empty() );
        CHECK( physics->body_count() == 3 );   // 地面、キャラクターの内側の物体、センサーだった箱
    }

    TEST_CASE_FIXTURE( physics_fixture, "センサー: 形がメッシュならセンサーにしない(物体も作らない)" )
    {
        const entt::entity e = registry().create();
        registry().emplace<scene::transform>( e );
        registry().emplace<physics::collider>( e, physics::collider{ .shape = physics::mesh_shape{ floor_mesh }, .sensor = true } );
        add_sphere( glm::vec3( 0.0f ) );
        run( 0.1 );
        CHECK( physics->sensor_overlaps( e ).empty() );
        CHECK( physics->sensor_events().empty() );
        CHECK( physics->body_count() == 1 );   // 球だけ
    }

    TEST_CASE( "センサー: layer と当たるレイヤーの物だけを数える" )
    {
        physics::layer_table table;
        table.set_collides( 2, 1, false );   // レイヤー 2 のセンサーはレイヤー 1 の物を数えない
        scene::scene world;
        scene::simulation simulation{ { .step = 1.0 / 64.0 } };
        auto world_physics = physics::physics_world::create( shared_context(), world, { .gravity = glm::vec3( 0.0f ), .layers = table } ).value();
        entt::registry& registry = world.registry();
        const entt::entity sensor = add_sensor( registry, glm::vec3( 0.0f ), 2 );
        for( const physics::layer layer : { physics::layer( 0 ), physics::layer( 1 ) } )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e );
            registry.emplace<physics::collider>( e, physics::collider{ .shape = physics::sphere_shape{ 0.2f }, .layer = layer } );
            registry.emplace<physics::rigid_body>( e );
        }
        world_physics->update( simulation.advance( 1.0 / 64.0 ) );
        REQUIRE( world_physics->sensor_overlaps( sensor ).size() == 1 );
        CHECK( registry.get<physics::collider>( world_physics->sensor_overlaps( sensor )[ 0 ] ).layer == 0 );
        world_physics.reset();
    }
}
