// ne.light_probes と ne.lighting(フェイクのデバイスで、パス・読み戻し・全体のベイク・光と静的な物の変化)

#include "light_probe_support.h"
#include "support/wait.h"

#include "interop/lighting.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <array>
#include <cstddef>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
using namespace ne::render::light_probe_test;

TEST_CASE_FIXTURE( renderer_fixture, "ne.light_probes: ボリュームが無ければ何もしない。あれば 6 面ずつ描いて DDGI のマップにし、ne.lighting がピクセルごとに読む" )
{
    constexpr std::string_view probe_pipeline = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque shadows      ne.directional_shadows
after_opaque light_probes ne.light_probes
lighting     lighting     ne.lighting
output       tonemap      ne.tonemap
output       output       ne.output
)";
    const auto pipeline = create_pipeline( probe_pipeline );
    const auto probe_indices = [ & ] {
        const std::vector<u32>& constants = fake.last_constants.at( "ne.lighting.cs" );
        return std::array<u32, 2>{ constants[ offsetof( shader::lighting_constants, light_probes ) / sizeof( u32 ) ],
                                   constants[ offsetof( shader::lighting_constants, light_probe_index ) / sizeof( u32 ) ] };
    };
    const auto project_ran = [ & ] { return fake.last_constants.contains( "ne.light_probe_project.cs" ); };
    const auto shadow_drawn = [ & ] { return fake.last_constant_buffers.contains( "ne.light_probes.shadow" ); };

    // 静的な物(壁)を 1 つ置く
    const entt::entity wall = scene.registry().create();
    scene.registry().emplace<scene::transform>( wall, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -3.0f ) } );
    scene.registry().emplace<scene::mesh_renderer>( wall, scene::mesh_renderer{ .mesh = meshes.load( guid{ 0, 1 } ), .static_object = true } );

    render( *pipeline );
    CHECK_FALSE( project_ran() );
    CHECK( probe_indices()[ 0 ] == shader::invalid_index );   // ライトプローブなし

    REQUIRE( pipeline->set_parameter( "light_probes", "min_spacing", "1" ) );   // 2 × 1 × 1 のボリュームに 2 個
    probe_volumes = light_probe_volumes{ .volumes = { { .key = 11, .world = glm::mat4( 1.0f ), .size = glm::vec3( 2.0f, 1.0f, 1.0f ) } } };
    render( *pipeline );
    INFO( fake.dump() );
    CHECK( project_ran() );
    CHECK( shadow_drawn() );                           // 初めのベイクで影のマップを描く
    CHECK( fake.count( "viewport " ) == 12 );          // 2 個 × 6 面(アトラスの区画)
    CHECK( fake.has( "viewport 32 32 32 32" ) );       // 2 個目の +X の面(2 行目、2 列目)
    CHECK( fake.has( "dispatch 2 1 1" ) );             // プローブごとに 1 グループ
    CHECK( fake.count( "dispatch 1 12 1" ) == 3 );     // 12 の視点をまとめてカリング
    CHECK( probe_indices()[ 0 ] != shader::invalid_index );
    CHECK( probe_indices()[ 1 ] != shader::invalid_index );

    for( int pass = 0; pass < 3; ++pass )   // 動かすベイク 2 回目、1 回目、2 回目(1 回目の結果で照らす)
    {
        render( *pipeline );
        CHECK( project_ran() );
        CHECK_FALSE( shadow_drawn() );   // 何も変わらなければ影のマップは使い回す
    }
    render( *pipeline );   // 終わった: 描かないが、ライティングは読む
    CHECK_FALSE( project_ran() );
    CHECK( fake.count( "viewport " ) == 0 );
    CHECK( probe_indices()[ 0 ] != shader::invalid_index );

    SUBCASE( "離れたらブリックの値を読み戻して残し、戻ってきたら待機のスロットから使う(ベイクしない)" )
    {
        const glm::vec3 far_eye( 0.0f, 5.0f, 1000.0f );
        render( *pipeline, far_eye );
        CHECK( fake.count( "copy " ) == 1 );   // 外したブリック 1 つ
        for( u32 i = 0; i < rhi::frames_in_flight; ++i )
        {
            render( *pipeline, far_eye );
            CHECK( fake.count( "copy " ) == 0 );
        }
        render( *pipeline );
        CHECK_FALSE( project_ran() );
        CHECK( probe_indices()[ 0 ] != shader::invalid_index );
    }
    SUBCASE( "読み戻すと数フレーム後にボリュームごとに、置いているブリックの値が届く" )
    {
        probe_readback = 5;
        render( *pipeline );
        probe_readback = 0;
        for( u32 i = 0; i < rhi::frames_in_flight && probe_snapshots.empty(); ++i )
        {
            render( *pipeline );
        }
        REQUIRE( probe_snapshots.size() == 1 );
        const light_probe_snapshot& s = probe_snapshots[ 0 ];
        CHECK( s.request == 5 );
        CHECK( s.key == 11 );
        REQUIRE( s.values );   // ベイクが終わっている
        CHECK( s.values->info.counts[ 0 ] == 2 );
        CHECK( s.values->info.spacing == 1.0f );
        REQUIRE( s.values->bricks.size() == 1 );
        CHECK( s.values->bricks[ 0 ].index == 0 );
        CHECK( s.values->bricks[ 0 ].probes.size() == lpf::brick_bytes );
        CHECK( s.values->bricks[ 0 ].statics.size() == 1 );   // ブリックの近くの静的な物(壁)
    }
    SUBCASE( "全体のベイクは、終わったブリックを数フレーム後に light_probe_bake_results で返す" )
    {
        probe_bake = { .request = 9, .key = 11 };
        std::optional<light_probe_bake_result> last;
        for( int i = 0; i < 10 && !last; ++i )
        {
            render( *pipeline );
            for( const light_probe_bake_result& b : probe_bakes )
            {
                if( b.finished )
                {
                    last = b;
                }
            }
        }
        REQUIRE( last );
        CHECK( probe_snapshots.empty() );   // 読み戻し(light_probe_readback)とは別に出す
        CHECK( last->request == 9 );
        CHECK_FALSE( last->failed );
        CHECK( last->total == 1 );
        CHECK( last->done == 1 );
        REQUIRE( last->values.bricks.size() == 1 );
        CHECK( last->values.bricks[ 0 ].probes.size() == lpf::brick_bytes );
        CHECK( last->values.info.counts[ 0 ] == 2 );
    }
    SUBCASE( "環境マップを読み込んでいる間はベイクせず、読み終わったら(光が変わったので)すべてベイクし直す" )
    {
        environment_assets environments{ *device, database, *jobs };
        const environment_asset sky = environments.load( guid{ 0, 7 } );
        environment = environment_lighting{ .lighting = { .environment = sky } };
        render( *pipeline );
        CHECK_FALSE( project_ran() );
        test::pump_until( [ & ] { return sky.ready(); }, [ & ] { environments.update(); } );
        render( *pipeline );
        CHECK( project_ran() );
        CHECK_FALSE( shadow_drawn() );   // 太陽の向きは同じなので影は描き直さない
        environment.reset();
        render( *pipeline );
        CHECK( project_ran() );   // 環境を外した: また光が変わった
        render( *pipeline );
        CHECK( project_ran() );   // 2 回目
        render( *pipeline );
        CHECK_FALSE( project_ran() );
    }
    SUBCASE( "近くの静的な物を動かすと、その近くだけベイクし直す。動く物では描き直さない" )
    {
        for( const auto [ e, t ] : scene.registry().view<scene::transform>().each() )
        {
            if( e != wall && t.position.x == 0.0f )
            {
                scene.registry().patch<scene::transform>( e, []( scene::transform& x ) { x.position.y += 0.5f; } );
            }
        }
        render( *pipeline );
        CHECK_FALSE( project_ran() );
        CHECK_FALSE( shadow_drawn() );
        scene.registry().patch<scene::transform>( wall, []( scene::transform& t ) { t.position.z += 0.5f; } );
        render( *pipeline );
        CHECK( project_ran() );
        CHECK( shadow_drawn() );   // 静的な物が動いたので影も描き直す
    }
}
