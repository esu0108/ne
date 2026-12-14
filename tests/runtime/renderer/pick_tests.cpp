// ne.pick(画面の点に描かれたインスタンスを読み戻す)

#include "renderer_fixture.h"

#include <cmath>
#include <cstring>
#include <format>
#include <mutex>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE( "pick_matrix: 画素の中心を NDC の原点に移し、1 画素を [-1, 1] に広げる" )
{
    const glm::vec2 viewport( 200.0f, 100.0f );
    const glm::mat4 m = pick_matrix( glm::vec2( 150.0f, 20.0f ), viewport );
    // 画素 (150, 20) の中心の NDC
    const glm::vec4 center( 2.0f * 150.5f / 200.0f - 1.0f, 1.0f - 2.0f * 20.5f / 100.0f, 0.3f, 1.0f );
    const glm::vec4 mapped = m * center;
    CHECK( mapped.x == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );
    CHECK( mapped.y == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );
    CHECK( mapped.z == doctest::Approx( 0.3f ) );
    // 画素の右端は +1、下端は -1
    const glm::vec4 corner = m * glm::vec4( 2.0f * 151.0f / 200.0f - 1.0f, 1.0f - 2.0f * 21.0f / 100.0f, 0.0f, 1.0f );
    CHECK( corner.x == doctest::Approx( 1.0f ) );
    CHECK( corner.y == doctest::Approx( -1.0f ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.pick: 要求のあるフレームだけ 1×1 に描いて読み戻し、frames_in_flight フレーム後にエンティティと点を返す" )
{
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque pick         ne.pick
lighting     lighting     ne.lighting
output       tonemap      ne.tonemap
output       output       ne.output
)" );
    std::vector<pick_hit>& results = pick_results;
    render( *pipeline );
    render( *pipeline );   // 最初のフレームだけ送るものがある
    const u32 plain = frame_renderer.statistics().passes;
    CHECK( fake.count( "copy " ) == 0 );   // 要求が無ければ何もしない

    picks = { { .id = 7, .pixel = glm::vec2( 160.0f, 90.0f ) }, { .id = 8, .pixel = glm::vec2( 10.0f, 10.0f ) } };
    render( *pipeline );
    const entt::entity clicked = gpu.instances()[ 2 ].entity;   // 要求したフレームのスロット 2
    INFO( fake.dump() );
    // 要求ごとにカリング 3 つ・描く・読み出す、最後に読み戻しへのコピー
    CHECK( frame_renderer.statistics().passes == plain + 3 + 2 * 2 + 1 );   // まとめたカリング 3、要求ごとに描く・読み出す、コピーする
    CHECK( fake.count( "dispatch 1 1 1" ) >= 2 );
    // コピーした先は readback のバッファ(ずっと copy_dest)
    rhi::buffer_handle readback;
    for( const std::string& line : fake.log )
    {
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name == "ne.pick.readback" && line.starts_with( std::format( "copy B{} <- ", handle ) ) )
            {
                readback = rhi::buffer_handle( handle, 0 );
                CHECK( line.ends_with( " 16" ) );
                CHECK( buffer.memory == rhi::memory_type::readback );
            }
        }
    }
    REQUIRE( readback );
    CHECK( results.empty() );

    // GPU が書いたことにする: 1 つ目はスロット 2 に深度 0.5 で当たり、2 つ目は何も無い
    {
        std::scoped_lock lock( fake.mutex );
        std::vector<std::byte>& data = fake.buffers.at( readback.value() ).data;
        const u32 id = 2 + 1;
        const float depth = 0.5f;
        std::memcpy( data.data(), &id, sizeof( id ) );
        std::memcpy( data.data() + 4, &depth, sizeof( depth ) );
    }
    picks.clear();
    // 読み戻すまでにスロット 2 のエンティティを消して、別のエンティティにスロットを使い回させる
    scene.registry().destroy( clicked );
    {
        const entt::entity newcomer = scene.registry().create();
        scene.registry().emplace<scene::transform>( newcomer );
        scene.registry().emplace<scene::mesh_renderer>( newcomer, scene.registry().get<scene::mesh_renderer>( gpu.instances()[ 0 ].entity ) );
    }
    render( *pipeline );
    CHECK( results.empty() );   // まだ GPU が終わっていない(frames_in_flight フレーム待つ)
    render( *pipeline );
    REQUIRE( results.size() == 2 );
    CHECK( results[ 0 ].id == 7 );
    CHECK( results[ 0 ].entity == clicked );   // 要求したときの表で引く(今のスロット 2 ではない)
    CHECK( gpu.instances()[ 2 ].entity != clicked );
    CHECK( std::isfinite( results[ 0 ].position.z ) );
    CHECK( results[ 1 ].id == 8 );
    CHECK( ( results[ 1 ].entity == entt::null ) );

    // 1 フレームに受け付けるのは max_pick_requests まで。超えた分はすぐ「何も無い」を返す
    results.clear();
    for( u32 i = 0; i < max_pick_requests + 2; ++i )
    {
        picks.push_back( { .id = 100 + i, .pixel = glm::vec2( 5.0f ) } );
    }
    render( *pipeline );
    REQUIRE( results.size() == 2 );
    CHECK( results[ 0 ].id == 100 + max_pick_requests );
    CHECK( ( results[ 1 ].entity == entt::null ) );
}
