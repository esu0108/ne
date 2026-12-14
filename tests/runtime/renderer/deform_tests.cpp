// 変形: GPU スキニングとブレンドシェイプ

#include "renderer_fixture.h"
#include "support/wait.h"

#include "ne/anim/animation_world.h"
#include "ne/anim/deformations.h"

#include <algorithm>
#include <cstring>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "GPU スキニング: スキンのあるインスタンスをメッシュごとに1回の dispatch で変形してから描く" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    mesh_asset skinned = meshes.load( guid{ 0, 2 } );
    test::pump_until( [ & ] { return skinned.ready(); }, [ & ] { meshes.update(); } );
    REQUIRE( skinned.get()->skin );
    CHECK( skinned.get()->skin_joint_count == 3 );

    // 3 体。ジョイント 0〜2 をそれぞれ上へ 1、2、3 だけ動かすスキン
    std::vector<entt::entity> entities;
    for( int i = 0; i < 3; ++i )
    {
        const entt::entity e = scene.registry().create();
        scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( static_cast<float>( i ) * 3.0f, 0.0f, -5.0f ) } );
        scene.registry().emplace<scene::mesh_renderer>( e, skinned );
        entities.push_back( e );
    }
    scene::scene_delta skins;
    for( const entt::entity e : entities )
    {
        skins.skins.push_back( { e, static_cast<u32>( skins.skin_matrices.size() ), 3 } );
        for( int j = 0; j < 3; ++j )
        {
            skins.skin_matrices.push_back( glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, static_cast<float>( j + 1 ), 0.0f ) ) );
        }
    }

    render( *pipeline, glm::vec3( 0, 5, 10 ), &skins );
    CHECK( gpu.deformed_instance_count() == 3 );
    CHECK( gpu.deformed_vertex_capacity() >= 9 );
    CHECK( fake.has( "dispatch 1 3 1" ) );   // 頂点 3(1 グループ)× インスタンス 3
    const std::size_t skinning = fake.find( "dispatch 1 3 1" );
    const std::size_t first_draw = fake.find_prefix( "execute_indirect" );
    REQUIRE( first_draw != std::string::npos );
    CHECK( skinning < first_draw );

    // 境界球はスキンで動いたジョイントの球を囲む(頂点 0 は y = 1、頂点 1 は (1, 2, 0)、頂点 2 は (0, 4, 0) へ)
    const auto& instances = gpu.instances();
    const auto slot = std::find_if( instances.begin(), instances.end(), [ & ]( const gpu_scene::instance& in ) { return in.entity == entities[ 0 ]; } );
    REQUIRE( slot != instances.end() );
    const std::size_t index = static_cast<std::size_t>( slot - instances.begin() );
    const shader::instance& data = gpu.instance_data()[ index ];
    const glm::vec3 world( 0.0f, 0.0f, -5.0f );
    for( const glm::vec3 p : { glm::vec3( 0, 1, 0 ), glm::vec3( 1, 2, 0 ), glm::vec3( 0, 4, 0 ) } )
    {
        CHECK( glm::length( p + world - glm::vec3( data.bounds_center ) ) + 0.1f <= data.bounds_radius );
    }
    CHECK( data.bounds_radius < 3.0f );
    const shader::instance_deform first = gpu.instance_deforms()[ index ];
    CHECK( first.base != shader::invalid_index );
    CHECK( first.previous_positions == first.positions );   // 最初のフレームは前のフレームの位置が無い

    // 2 フレーム目も同じ範囲(前のフレームの位置を使う)。スキンを渡さないと、メッシュの頂点に戻る
    render( *pipeline, glm::vec3( 0, 5, 10 ), &skins );
    CHECK( fake.count( "dispatch 1 3 1" ) == 1 );
    const shader::instance_deform second = gpu.instance_deforms()[ index ];
    CHECK( second.base == first.base );
    CHECK( second.previous_positions == first.positions );   // 位置は 2 組を交互に使う
    CHECK( second.positions != first.positions );
    render( *pipeline );
    CHECK( gpu.deformed_instance_count() == 0 );
    CHECK_FALSE( fake.has( "dispatch 1 3 1" ) );
    CHECK( gpu.instance_deforms()[ index ].base == shader::invalid_index );
    CHECK( fake.count( "execute_indirect" ) == 8 );   // 深度のプリパスと GBuffer(普通の組・フェード中の組)、4 つのカスケード

    for( const entt::entity e : entities )
    {
        scene.registry().destroy( e );
    }
}

namespace
{
    std::vector<float> buffer_floats( const test::fake_device& fake, rhi::buffer_handle buffer, std::size_t count )
    {
        std::vector<float> values( count );
        const auto it = fake.buffers.find( buffer.value() );
        REQUIRE( it != fake.buffers.end() );
        REQUIRE( it->second.data.size() >= count * sizeof( float ) );
        std::memcpy( values.data(), it->second.data.data(), count * sizeof( float ) );
        return values;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ブレンドシェイプ: 既定と違う重みのインスタンスだけを変形する(重み − 既定の重み を送る)。スキンと一緒なら1つのジョブ" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    mesh_asset morph = meshes.load( guid{ 0, 5 } );
    mesh_asset both = meshes.load( guid{ 0, 6 } );
    test::pump_until( [ & ] { return morph.ready() && both.ready(); }, [ & ] { meshes.update(); } );
    const gpu_mesh& m = *morph.get();
    REQUIRE( m.morph_targets.size() == 2 );
    CHECK( m.morph_targets[ 0 ].name == "open" );
    CHECK( m.find_morph_target( "wide" ) == 1 );
    CHECK( m.find_morph_target( "none" ) == -1 );
    CHECK( m.morph_deltas );
    CHECK_FALSE( m.skin );

    // e0: open = 1(wide は既定)/ e1: 既定と同じ重み / e2: 重みなし / e3: スキンとブレンドシェイプ
    std::vector<entt::entity> entities;
    for( int i = 0; i < 4; ++i )
    {
        const entt::entity e = scene.registry().create();
        scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( static_cast<float>( i ) * 3.0f, 0.0f, -5.0f ) } );
        scene.registry().emplace<scene::mesh_renderer>( e, i == 3 ? both : morph );
        entities.push_back( e );
    }
    scene::morph_weights open;
    open.set( 0, 1.0f );
    scene.registry().emplace<scene::morph_weights>( entities[ 0 ], open );
    scene.registry().emplace<scene::morph_weights>( entities[ 1 ], scene::morph_weights{ { 0.0f, 0.5f } } );
    scene.registry().emplace<scene::morph_weights>( entities[ 3 ], scene::morph_weights{ { 0.0f, 1.5f } } );
    scene::scene_delta extra;
    anim::extract_deformations( scene.registry(), extra );   // 重みを差分に入れる(pose が無いのでスキンは無い)
    CHECK( extra.morphs.size() == 3 );
    CHECK( extra.skins.empty() );
    extra.skins.push_back( { entities[ 3 ], 0, 3 } );
    extra.skin_matrices.assign( 3, glm::mat4( 1.0f ) );

    render( *pipeline );   // 変形なしの dispatch の数(他のパスの分)
    const int baseline = fake.count( "dispatch 1 1 1" );
    render( *pipeline, glm::vec3( 0, 5, 10 ), &extra );
    CHECK( gpu.deformed_instance_count() == 2 );   // e0 と e3
    CHECK( fake.count( "dispatch 1 1 1" ) == baseline + 2 );   // メッシュごとに1回(インスタンスは1つずつ)

    const auto slot_of = [ & ]( entt::entity e ) {
        const auto& instances = gpu.instances();
        const auto it = std::find_if( instances.begin(), instances.end(), [ & ]( const gpu_scene::instance& in ) { return in.entity == e; } );
        REQUIRE( it != instances.end() );
        return static_cast<std::size_t>( it - instances.begin() );
    };
    CHECK( gpu.instance_deforms()[ slot_of( entities[ 0 ] ) ].base != shader::invalid_index );
    CHECK( gpu.instance_deforms()[ slot_of( entities[ 1 ] ) ].base == shader::invalid_index );
    CHECK( gpu.instance_deforms()[ slot_of( entities[ 2 ] ) ].base == shader::invalid_index );
    // 重み − 既定の重み: e3 は [ 0, 1 ]、e0 は [ 1, 0 ](集めた順。スキンのあるものが先)
    const std::vector<float> weights = buffer_floats( fake, gpu.morph_weights(), 4 );
    CHECK( weights == std::vector<float>{ 0.0f, 1.0f, 1.0f, 0.0f } );
    // 境界球: ブレンドシェイプだけのものは、メッシュの球(半径 1)を |1| × 動く距離の最大 2 だけ広げる
    const shader::instance& data = gpu.instance_data()[ slot_of( entities[ 0 ] ) ];
    CHECK( data.bounds_radius == doctest::Approx( 3.0f ) );

    // 重みを既定に戻すと変形しない
    scene.registry().get<scene::morph_weights>( entities[ 0 ] ).reset( 0 );
    scene::scene_delta reset;
    anim::extract_deformations( scene.registry(), reset );
    render( *pipeline, glm::vec3( 0, 5, 10 ), &reset );
    CHECK( gpu.deformed_instance_count() == 1 );   // e3(重みが既定と違う)だけ
    CHECK( gpu.instance_deforms()[ slot_of( entities[ 0 ] ) ].base == shader::invalid_index );

    for( const entt::entity e : entities )
    {
        scene.registry().destroy( e );
    }
}
