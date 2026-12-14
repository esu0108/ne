// アニメーション: スケルトンとクリップの読み込み、サンプル、親子の行列、animator のクロスフェードと animation_world

#include "support/test_assets.h"

#include "ne/anim/animation_world.h"
#include "ne/anim/clip.h"
#include "ne/anim/components.h"
#include "ne/anim/skeleton.h"
#include "ne/asset/animation_file.h"
#include "ne/job/job.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

using namespace ne;

namespace
{
    namespace af = asset::animation_format;

    constexpr guid skeleton_id{ 0, 10 };
    constexpr guid bend_id{ 0, 11 };      // ジョイント 1 を Z 軸まわりに 0 → 90 度(1 秒)、ルートを (1, 0, 0) に
    constexpr guid lift_id{ 0, 12 };      // ルートを (0, 0, 0) → (0, 2, 0)(2 秒)
    constexpr guid other_id{ 0, 13 };     // 別のスケルトンのクリップ
    constexpr guid smile_id{ 0, 14 };     // スケルトンなし: ブレンドシェイプ 0 を 0 → 1(1 秒)、2 を 0.3 のまま
    constexpr guid blink_id{ 0, 15 };     // スケルトンなし: ブレンドシェイプ 0 を 1 のまま(2 は動かさない)

    // 3 つのジョイントが縦に並ぶ: ルート(原点)→ ジョイント 1(上に 1)→ ジョイント 2(さらに上に 1)。スキンのジョイントは全部
    std::vector<std::byte> make_skeleton()
    {
        const test::test_joint joints[] = { { "root", -1, glm::vec3( 0.0f ) }, { "middle", 0, glm::vec3( 0.0f, 1.0f, 0.0f ) },
                                            { "tip", 1, glm::vec3( 0.0f, 1.0f, 0.0f ) } };
        return test::make_skeleton_file( skeleton_id, joints );
    }

    std::vector<std::byte> make_bend( const guid& id, const guid& skeleton )
    {
        asset::animation_file_contents c;
        c.id = id;
        c.skeleton = skeleton;
        c.duration = 1.0f;
        c.frame_count = 3;   // 0、0.5、1 秒
        c.frame_stride = 4;
        c.tracks = { { 1, af::property::rotation, 0, 0 }, { 0, af::property::translation, af::track_flag_constant, 0 } };
        for( const float degrees : { 0.0f, 45.0f, 90.0f } )
        {
            const glm::quat q = glm::angleAxis( glm::radians( degrees ), glm::vec3( 0.0f, 0.0f, 1.0f ) );
            c.frames.insert( c.frames.end(), { q.x, q.y, q.z, q.w } );
        }
        c.constants = { 1.0f, 0.0f, 0.0f };
        return asset::build_animation_file( c );
    }

    std::vector<std::byte> make_lift()
    {
        asset::animation_file_contents c;
        c.id = lift_id;
        c.skeleton = skeleton_id;
        c.duration = 2.0f;
        c.frame_count = 2;
        c.frame_stride = 3;
        c.tracks = { { 0, af::property::translation, 0, 0 } };
        c.frames = { 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f };
        return asset::build_animation_file( c );
    }

    std::vector<std::byte> make_morph_clip( const guid& id, bool animated )
    {
        asset::animation_file_contents c;
        c.id = id;
        c.duration = 1.0f;
        c.frame_count = 2;
        if( animated )
        {
            c.frame_stride = 1;
            c.tracks = { { 0, af::property::morph_weight, 0, 0 }, { 2, af::property::morph_weight, af::track_flag_constant, 0 } };
            c.frames = { 0.0f, 1.0f };
            c.constants = { 0.3f };
        }
        else
        {
            c.tracks = { { 0, af::property::morph_weight, af::track_flag_constant, 0 } };
            c.constants = { 1.0f };
        }
        return asset::build_animation_file( c );
    }

    glm::vec3 position_of( const glm::mat4& m ) { return glm::vec3( m[ 3 ] ); }

    struct animation_fixture
    {
        animation_fixture()
        {
            folder.add( skeleton_id, "skeleton", "skeleton.nskel", make_skeleton() );
            folder.add( bend_id, "animation", "bend.nanim", make_bend( bend_id, skeleton_id ) );
            folder.add( lift_id, "animation", "lift.nanim", make_lift() );
            folder.add( other_id, "animation", "other.nanim", make_bend( other_id, guid{ 0, 99 } ) );
            folder.add( smile_id, "animation", "smile.nanim", make_morph_clip( smile_id, true ) );
            folder.add( blink_id, "animation", "blink.nanim", make_morph_clip( blink_id, false ) );
            folder.finish();
            database = std::make_unique<asset::asset_database>( asset::asset_database::load( folder.path() ).value() );
            skeletons = std::make_unique<anim::skeleton_assets>( *database, *jobs );
            clips = std::make_unique<anim::clip_assets>( *database, *jobs );
            world = std::make_unique<anim::animation_world>( scene, *jobs );
        }

        ~animation_fixture()
        {
            world.reset();
            scene.registry().clear();   // animator がスケルトンとクリップの参照を持つ
            clips.reset();
            skeletons.reset();
        }

        template <class T>
        asset::asset<T> wait( asset::file_assets<T>& storage, const guid& id )
        {
            asset::asset<T> a = storage.load( id );
            for( int i = 0; i < 2000 && a.state() == asset::asset_state::loading; ++i )
            {
                storage.update();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            return a;
        }

        entt::entity add_animated( const anim::skeleton_asset& skeleton )
        {
            const entt::entity e = scene.registry().create();
            scene.registry().emplace<anim::animator>( e, anim::animator{ .skeleton = skeleton } );
            return e;
        }

        anim::animator& animator_of( entt::entity e ) { return scene.registry().get<anim::animator>( e ); }
        const anim::pose& pose_of( entt::entity e ) { return scene.registry().get<anim::pose>( e ); }

        test::asset_folder folder;
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 3 } ).value();
        std::unique_ptr<asset::asset_database> database;
        std::unique_ptr<anim::skeleton_assets> skeletons;
        std::unique_ptr<anim::clip_assets> clips;
        scene::scene scene;
        std::unique_ptr<anim::animation_world> world;
    };
}

TEST_SUITE( "animation" )
{
    TEST_CASE_FIXTURE( animation_fixture, "スケルトンとクリップを読み込む。初期のポーズ × バインドポーズの逆行列は単位行列" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        REQUIRE( s.ready() );
        const anim::skeleton& skel = *s.get();
        CHECK( skel.joint_count() == 3 );
        CHECK( skel.parents[ 2 ] == 1 );
        CHECK( skel.find_joint( "tip" ) == 2 );
        CHECK( skel.find_joint( "none" ) == -1 );

        std::vector<glm::mat4> model( 3 ), skin( 3 );
        anim::local_to_model( skel, skel.rest, model );
        anim::skin_matrices( skel, model, skin );
        CHECK( position_of( model[ 2 ] ).y == doctest::Approx( 2.0f ) );
        for( const glm::mat4& m : skin )
        {
            CHECK( m == glm::mat4( 1.0f ) );
        }

        const anim::clip_asset c = wait( *clips, bend_id );
        REQUIRE( c.ready() );
        CHECK( c.get()->skeleton_id == skeleton_id );
        CHECK( c.get()->frame_count == 3 );

        CHECK( wait( *skeletons, bend_id ).failed() );   // 種類が違う
    }

    TEST_CASE_FIXTURE( animation_fixture, "サンプル: フレームの間は nlerp、定数のトラック、トラックの無いジョイントはそのまま、範囲外の時間は端" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        const anim::clip_asset c = wait( *clips, bend_id );
        REQUIRE( c.ready() );
        std::vector<anim::joint_transform> pose = s.get()->rest;
        pose[ 2 ].translation = glm::vec3( 5.0f );

        c.get()->sample( 0.25f, pose );   // 0 度と 45 度の真ん中 = 22.5 度(対称なので nlerp でも同じ)
        CHECK( glm::angle( pose[ 1 ].rotation ) == doctest::Approx( glm::radians( 22.5f ) ) );
        CHECK( pose[ 0 ].translation == glm::vec3( 1.0f, 0.0f, 0.0f ) );
        CHECK( pose[ 2 ].translation == glm::vec3( 5.0f ) );

        c.get()->sample( 7.0f, pose );
        CHECK( glm::angle( pose[ 1 ].rotation ) == doctest::Approx( glm::radians( 90.0f ) ) );
        c.get()->sample( -1.0f, pose );
        CHECK( glm::angle( pose[ 1 ].rotation ) == doctest::Approx( 0.0f ).epsilon( 1e-3 ) );

        // 親子: ジョイント 1 が 90 度曲がると、ジョイント 2 はジョイント 1 の左(-X)
        pose[ 2 ] = s.get()->rest[ 2 ];
        c.get()->sample( 1.0f, pose );
        std::vector<glm::mat4> model( 3 );
        anim::local_to_model( *s.get(), pose, model );
        const glm::vec3 tip = position_of( model[ 2 ] );
        CHECK( tip.x == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );   // ルート (1, 0, 0) → ジョイント 1 (1, 1, 0) → ジョイント 2 (0, 1, 0)
        CHECK( tip.y == doctest::Approx( 1.0f ) );
    }

    TEST_CASE_FIXTURE( animation_fixture, "animation_world: 時間を進めて pose を書く。ループは折り返し、ループしないレイヤーは最後で止まる" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        const anim::clip_asset bend = wait( *clips, bend_id );
        const entt::entity e = add_animated( s );
        animator_of( e ).play( bend, { .fade = 0.0f } );

        world->update( 0.5f );
        REQUIRE( scene.registry().all_of<anim::pose>( e ) );
        CHECK( world->statistics().animated == 1 );
        CHECK( animator_of( e ).layers[ 0 ].time == doctest::Approx( 0.5f ) );
        const glm::vec3 tip = position_of( pose_of( e ).model()[ 2 ] );
        CHECK( tip.x == doctest::Approx( 1.0f - std::sin( glm::radians( 45.0f ) ) ) );
        CHECK( pose_of( e ).skin().size() == 3 );
        CHECK( position_of( pose_of( e ).skin()[ 0 ] ) == glm::vec3( 1.0f, 0.0f, 0.0f ) );   // ルートが (1, 0, 0) へ動いた分

        // pose を外しても次の update() で付け直す
        scene.registry().remove<anim::pose>( e );
        world->update( 0.0f );
        REQUIRE( scene.registry().all_of<anim::pose>( e ) );
        CHECK( pose_of( e ).skin().size() == 3 );

        world->update( 0.75f );   // 1.25 秒 → 0.25 秒
        CHECK( animator_of( e ).layers[ 0 ].time == doctest::Approx( 0.25f ) );

        animator_of( e ).play( bend, { .fade = 0.0f, .loop = false } );
        world->update( 5.0f );
        CHECK( animator_of( e ).layers[ 0 ].time == doctest::Approx( 1.0f ) );

        // スケルトンの無い animator(ブレンドシェイプの重みのトラックも無い)には pose を付けず、何もしない
        const entt::entity waiting = add_animated( anim::skeleton_asset() );
        world->update( 0.1f );
        CHECK_FALSE( scene.registry().all_of<anim::pose>( waiting ) );
        CHECK( world->statistics().animated == 1 );
    }

    TEST_CASE_FIXTURE( animation_fixture, "クロスフェード: 重みを比で混ぜ、消えたレイヤーは取り除く。別のスケルトンのクリップは使わない" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        const anim::clip_asset lift = wait( *clips, lift_id );
        const anim::clip_asset bend = wait( *clips, bend_id );
        const anim::clip_asset other = wait( *clips, other_id );
        const entt::entity e = add_animated( s );
        anim::animator& a = animator_of( e );
        a.play( lift, { .fade = 0.0f, .speed = 0.0f } );   // ルートは (0, 0, 0) のまま
        world->update( 0.1f );
        CHECK( position_of( pose_of( e ).model()[ 0 ] ) == glm::vec3( 0.0f ) );

        a.play( bend, { .fade = 1.0f, .speed = 0.0f } );   // ルートは (1, 0, 0)。1 秒で入れ替わる
        REQUIRE( a.layers.size() == 2 );
        world->update( 0.25f );
        CHECK( a.layers[ 0 ].weight == doctest::Approx( 0.75f ) );
        CHECK( a.layers[ 1 ].weight == doctest::Approx( 0.25f ) );
        CHECK( position_of( pose_of( e ).model()[ 0 ] ).x == doctest::Approx( 0.25f ) );

        world->update( 1.0f );
        REQUIRE( a.layers.size() == 1 );
        CHECK( a.layers[ 0 ].clip == bend );
        CHECK( position_of( pose_of( e ).model()[ 0 ] ).x == doctest::Approx( 1.0f ) );

        // 消えかけのレイヤーを戻す: 同じクリップのレイヤーを使い回す
        a.play( lift, { .fade = 1.0f } );
        world->update( 0.5f );
        a.play( bend, { .fade = 1.0f } );
        CHECK( a.layers.size() == 2 );

        // 別のスケルトンのクリップだけなら初期のポーズ
        a.play( other, { .fade = 0.0f } );
        world->update( 0.5f );
        CHECK( position_of( pose_of( e ).model()[ 2 ] ) == glm::vec3( 0.0f, 2.0f, 0.0f ) );

        a.stop( 0.0f );
        CHECK( a.layers.empty() );
    }

    TEST_CASE_FIXTURE( animation_fixture, "animation_world: 多数のエンティティを並列に処理しても、1 体ずつ計算したものと同じ" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        const anim::clip_asset bend = wait( *clips, bend_id );
        const anim::clip_asset lift = wait( *clips, lift_id );
        constexpr int count = 500;
        std::vector<entt::entity> entities;
        for( int i = 0; i < count; ++i )
        {
            const entt::entity e = add_animated( s );
            anim::animator& a = animator_of( e );
            a.play( bend, { .fade = 0.0f, .speed = 0.5f + 0.001f * static_cast<float>( i ), .start_time = 0.001f * static_cast<float>( i ) } );
            if( i % 2 == 0 )
            {
                a.play( lift, { .fade = 2.0f } );
            }
            entities.push_back( e );
        }
        for( int frame = 0; frame < 3; ++frame )
        {
            world->update( 0.1f );
        }
        CHECK( world->statistics().animated == count );

        // 1 体だけの世界で同じ操作をして比べる
        for( const int i : { 0, 1, 250, 499 } )
        {
            scene::scene single;
            anim::animation_world single_world( single, *jobs );
            const entt::entity e = single.registry().create();
            anim::animator& a = single.registry().emplace<anim::animator>( e, anim::animator{ .skeleton = s } );
            a.play( bend, { .fade = 0.0f, .speed = 0.5f + 0.001f * static_cast<float>( i ), .start_time = 0.001f * static_cast<float>( i ) } );
            if( i % 2 == 0 )
            {
                a.play( lift, { .fade = 2.0f } );
            }
            for( int frame = 0; frame < 3; ++frame )
            {
                single_world.update( 0.1f );
            }
            const anim::pose& expected = single.registry().get<anim::pose>( e );
            const anim::pose& actual = pose_of( entities[ static_cast<std::size_t>( i ) ] );
            CHECK( std::ranges::equal( expected.model(), actual.model() ) );
            single.registry().clear();
        }
    }
}

TEST_SUITE( "animation" )
{
    TEST_CASE_FIXTURE( animation_fixture, "ブレンドシェイプ: スケルトンの無い animator は重みだけを書く。重みのトラックを持つレイヤーだけで混ぜ、どのレイヤーも持たないターゲットは書かない" )
    {
        const anim::clip_asset smile = wait( *clips, smile_id );
        const anim::clip_asset blink = wait( *clips, blink_id );
        REQUIRE( smile.ready() );
        CHECK( smile.get()->morph_count == 3 );
        CHECK_FALSE( smile.get()->skeleton_id.valid() );

        const entt::entity e = add_animated( anim::skeleton_asset() );
        animator_of( e ).play( smile, { .fade = 0.0f } );
        world->update( 0.5f );
        CHECK_FALSE( scene.registry().all_of<anim::pose>( e ) );
        REQUIRE( scene.registry().all_of<scene::morph_weights>( e ) );
        const std::vector<std::optional<float>>& w = scene.registry().get<scene::morph_weights>( e ).weights;
        REQUIRE( w.size() == 3 );
        CHECK( w[ 0 ].value_or( -1.0f ) == doctest::Approx( 0.5f ) );
        CHECK_FALSE( w[ 1 ].has_value() );   // トラックの無いターゲットは既定の重みのまま
        CHECK( w[ 2 ].value_or( -1.0f ) == doctest::Approx( 0.3f ) );
        CHECK( world->statistics().animated == 1 );

        // 2 つのレイヤーを同じ重みで: 0 は (0.5 + 1) / 2、2 は smile だけが持つので 0.3
        animator_of( e ).play( blink, { .fade = 0.0f } );
        animator_of( e ).layers.push_back( { .clip = smile, .time = 0.5f, .speed = 0.0f } );
        world->update( 0.0f );
        CHECK( w[ 0 ].value_or( -1.0f ) == doctest::Approx( 0.75f ) );
        CHECK( w[ 2 ].value_or( -1.0f ) == doctest::Approx( 0.3f ) );

        // ゲームのコードが後から上書きできる(次の update まで残る)
        scene.registry().get<scene::morph_weights>( e ).set( 1, 0.9f );
        CHECK( w[ 1 ].value_or( -1.0f ) == doctest::Approx( 0.9f ) );
        scene.registry().get<scene::morph_weights>( e ).reset( 1 );
        CHECK_FALSE( scene.registry().get<scene::morph_weights>( e ).weight( 1 ).has_value() );
        CHECK_FALSE( scene.registry().get<scene::morph_weights>( e ).weight( 10 ).has_value() );   // 範囲の外も既定
    }

    TEST_CASE_FIXTURE( animation_fixture, "ブレンドシェイプ: スケルトンのある animator にスケルトンの無いクリップを鳴らしても使わない" )
    {
        const anim::skeleton_asset s = wait( *skeletons, skeleton_id );
        const anim::clip_asset smile = wait( *clips, smile_id );
        const entt::entity e = add_animated( s );
        animator_of( e ).play( smile, { .fade = 0.0f } );
        world->update( 0.5f );
        REQUIRE( scene.registry().all_of<scene::morph_weights>( e ) );
        CHECK( scene.registry().get<scene::morph_weights>( e ).weights.empty() );   // スケルトンの違うクリップは混ぜない
    }
}
