// ライトプローブの保存: editor::light_probe_source_file() / save_light_probes() がボリュームの値を .nprobes(元ファイル)に書く

#include "ne/asset/light_probe_file.h"
#include "ne/editor/light_probes.h"
#include "ne/interop/light_probes.h"
#include "ne/scene/components.h"
#include "support/read_file.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <cstring>

using namespace ne;

namespace
{
    namespace lpf = asset::light_probe_format;

    // 8 × 1 × 1(ブリック 2 つ)のボリューム
    render::light_probe_volume_values make_values()
    {
        render::light_probe_volume_values values;
        values.info.counts[ 0 ] = 8;
        values.info.counts[ 1 ] = values.info.counts[ 2 ] = 1;
        values.info.size[ 0 ] = 8.0f;
        values.info.size[ 1 ] = values.info.size[ 2 ] = 1.0f;
        values.info.world[ 0 ] = values.info.world[ 5 ] = values.info.world[ 10 ] = values.info.world[ 15 ] = 1.0f;
        return values;
    }

    // 状態 state のプローブで埋めたブリック(照度のマップの先頭に番号を書いておく)
    render::light_probe_brick_values make_brick( u32 index, float state )
    {
        render::light_probe_brick_values brick{ .index = index };
        brick.probes.assign( lpf::brick_bytes, std::byte{ 0 } );
        for( u32 p = 0; p < lpf::brick_probes; ++p )
        {
            std::memcpy( brick.probes.data() + p * lpf::probe_bytes + 12, &state, 4 );
            std::memcpy( brick.probes.data() + p * lpf::probe_bytes + shader::light_probe_irradiance_offset, &p, 4 );
        }
        return brick;
    }
}

TEST_CASE( "ライトプローブの元ファイル: ボリュームの値を書き、同じ形の前のファイルの他のブリックを残す。形が違えば前のファイルは使わない" )
{
    render::light_probe_volume_values values = make_values();
    values.bricks.push_back( make_brick( 1, 1.0f ) );
    values.bricks[ 0 ].statics = { render::static_signature_of( glm::vec3( 1.0f ), 0.5f ) };
    values.bricks[ 0 ].lighting = render::light_probe_lighting{ .sun_illuminance = glm::vec3( 5.0f ) }.to_info();
    const std::vector<std::byte> first = editor::light_probe_source_file( values );
    auto view = asset::light_probe_file_view::open( first );
    REQUIRE( view );
    CHECK( view->asset_guid() == guid{} );
    CHECK( view->is_inline() );
    REQUIRE( view->bricks().size() == 1 );
    CHECK( view->bricks()[ 0 ].index == 1 );
    CHECK( ( view->bricks()[ 0 ].flags & lpf::brick_ambient ) != 0 );   // 使えるプローブがある
    CHECK( ( view->bricks()[ 0 ].flags & lpf::brick_lighting ) != 0 );
    CHECK( view->statics_of( 0 ).size() == 1 );

    // 次はブリック 0 だけ: 1 は前のファイルのものを残す
    render::light_probe_volume_values next = make_values();
    next.bricks.push_back( make_brick( 0, -1.0f ) );
    const std::vector<std::byte> merged = editor::light_probe_source_file( next, first );
    view = asset::light_probe_file_view::open( merged );
    REQUIRE( view );
    REQUIRE( view->bricks().size() == 2 );
    CHECK( view->bricks()[ 0 ].index == 0 );
    CHECK( ( view->bricks()[ 0 ].flags & lpf::brick_ambient ) == 0 );   // 使えるプローブが無い
    CHECK( view->bricks()[ 1 ].index == 1 );
    CHECK( view->statics_of( 1 ).size() == 1 );

    // 形の違う前のファイルは使わない
    next.info.world[ 12 ] = 5.0f;
    const std::vector<std::byte> moved = editor::light_probe_source_file( next, first );
    view = asset::light_probe_file_view::open( moved );
    REQUIRE( view );
    CHECK( view->bricks().size() == 1 );
}

TEST_CASE( "ライトプローブの保存: 一時ファイルから置き換え、前のファイルの他のブリックを残す" )
{
    test::temp_folder folder;
    const std::filesystem::path path = folder.path() / "probes.nprobes";
    render::light_probe_volume_values values = make_values();
    values.bricks.push_back( make_brick( 1, 1.0f ) );
    values.bricks[ 0 ].probes[ 20 ] = std::byte{ 7 };
    const auto read = [ & ] { return test::read_file( path ); };
    REQUIRE( editor::save_light_probes( values, path ) );
    std::vector<std::byte> bytes = read();
    auto view = asset::light_probe_file_view::open( bytes );
    REQUIRE( view );
    REQUIRE( view->bricks().size() == 1 );
    CHECK( view->probes_of( 0 )[ 20 ] == std::byte{ 7 } );
    CHECK_FALSE( std::filesystem::exists( std::filesystem::path( path ) += ".saving" ) );

    values.bricks[ 0 ].index = 0;
    REQUIRE( editor::save_light_probes( values, path ) );
    bytes = read();
    view = asset::light_probe_file_view::open( bytes );
    REQUIRE( view );
    CHECK( view->bricks().size() == 2 );
}

TEST_CASE( "ライトプローブの範囲: ボリュームの枠 2 つ、ブリックの格子、プローブごとの十字を描く。間隔は描画と同じ自動。広いボリュームはカメラの近くだけ" )
{
    entt::registry registry;
    scene::debug_draw debug;
    const entt::entity e = registry.create();
    CHECK_FALSE( editor::draw_light_probe_volume( registry, e, debug ) );
    registry.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 1.0f, 2.0f, 3.0f ) } );
    registry.emplace<scene::light_probe_volume>( e, scene::light_probe_volume{ .size = glm::vec3( 4.0f, 2.0f, 2.0f ) } );
    const editor::light_probe_draw_options options{ .settings = { .min_spacing = 1.0f } };   // 4 × 2 × 2(ブリック 1 つ)
    constexpr std::size_t grid_one = 12 * 2;   // ブリック 1 つの格子: 軸ごとに 2 × 2 本
    REQUIRE( editor::draw_light_probe_volume( registry, e, debug, options ) );
    scene::debug_lines lines = debug.take( 0.0f );
    CHECK( lines.overlay.size() == 2 * 12 * 2 );                    // 枠 2 つ × 12 本 × 2 頂点(物の陰でも見える)
    CHECK( lines.depth_tested.size() == 16 * 3 * 2 + grid_one );   // 16 個 × 3 本と格子
    editor::light_probe_draw_options few = options;
    few.max_marks = 8;   // カメラが無ければ十字を省く
    REQUIRE( editor::draw_light_probe_volume( registry, e, debug, few ) );
    lines = debug.take( 0.0f );
    CHECK( lines.depth_tested.size() == grid_one );

    // 40 × 2 × 2(ブリック 10 × 1 × 1)。上限を超えるので、カメラ(左の端)から 3 m の中だけ
    registry.get<scene::light_probe_volume>( e ).size = glm::vec3( 40.0f, 2.0f, 2.0f );
    editor::light_probe_draw_options wide = options;
    wide.max_marks = 100;
    wide.max_grid_lines = 20;
    wide.mark_distance = 3.0f;
    wide.camera = glm::vec3( -19.0f, 2.0f, 3.0f );   // ボリュームの左の端(ボリュームの中心は x = 1)
    REQUIRE( editor::draw_light_probe_volume( registry, e, debug, wide ) );
    lines = debug.take( 0.0f );
    // 十字: x = -18.5, -17.5, -16.5 の 4 個ずつ(-15.5 は 3.6 m 先)。格子: 境目 0 と 1 の間(軸ごとに 2 × 2 本)
    CHECK( lines.depth_tested.size() == 12 * 3 * 2 + grid_one );
    // 全部が上限に入れば、カメラによらず全部
    wide.max_marks = 1000;
    wide.max_grid_lines = 1000;
    REQUIRE( editor::draw_light_probe_volume( registry, e, debug, wide ) );
    lines = debug.take( 0.0f );
    CHECK( lines.depth_tested.size() == 160 * 3 * 2 + ( 11 * 2 + 2 * 2 + 11 * 2 ) * 2 );

    // スロットが 1 つ(64 個)でボリュームが 2 つなら、間隔は広がる(ボリュームごとの数が減る)
    registry.get<scene::light_probe_volume>( e ).size = glm::vec3( 4.0f, 2.0f, 2.0f );
    const entt::entity other = registry.create();
    registry.emplace<scene::transform>( other, scene::transform{ .position = glm::vec3( 20.0f, 0.0f, 0.0f ) } );
    registry.emplace<scene::light_probe_volume>( other, scene::light_probe_volume{ .size = glm::vec3( 4.0f, 2.0f, 2.0f ) } );
    REQUIRE( editor::draw_light_probe_volume( registry, e, debug, { .settings = { .max_probes = 64, .min_spacing = 1.0f } } ) );
    lines = debug.take( 0.0f );
    CHECK( lines.depth_tested.size() < 16 * 3 * 2 );
}

TEST_CASE( "ライトプローブの全体のベイク: 要求を入れ、届いたブリックを溜めて、最後にボリュームの値を返す。失敗ならエラー" )
{
    entt::registry registry;
    const entt::entity volume = registry.create();
    editor::light_probe_bake_session session;
    CHECK_FALSE( session.receive( {} ) );
    app::frame_packet packet;
    session.start( packet, volume );
    CHECK( session.active() );
    const render::light_probe_bake* bake = packet.parameters.find<render::light_probe_bake>();
    REQUIRE( bake );
    REQUIRE( bake->request != 0 );
    CHECK( bake->key == entt::to_integral( volume ) );

    const auto result_with = [ & ]( std::vector<u32> bricks, u32 done, bool finished, bool failed = false ) {
        const render::light_probe_bake& asked = packet.parameters.get<render::light_probe_bake>();
        app::render_result r;
        render::light_probe_bake_result& b = r.outputs.get<render::light_probe_bake_results>().results.emplace_back();
        b.request = asked.request;
        b.key = asked.key;
        b.values.info.counts[ 0 ] = 8;
        b.total = 3;
        b.done = done;
        b.finished = finished;
        b.failed = failed;
        for( const u32 index : bricks )
        {
            b.values.bricks.push_back( { .index = index } );
        }
        std::vector<app::render_result> rendered;
        rendered.push_back( std::move( r ) );
        return rendered;
    };
    CHECK_FALSE( session.receive( result_with( { 2 }, 1, false ) ) );
    CHECK( session.done() == 1 );
    CHECK( session.total() == 3 );
    const auto done = session.receive( result_with( { 1, 0 }, 3, true ) );
    REQUIRE( done );
    REQUIRE( *done );
    REQUIRE( ( *done )->bricks.size() == 3 );
    CHECK( ( *done )->bricks[ 0 ].index == 0 );   // 番号の順
    CHECK( ( *done )->bricks[ 2 ].index == 2 );
    CHECK_FALSE( session.active() );

    session.start( packet, volume );
    const auto failed = session.receive( result_with( {}, 0, true, true ) );
    REQUIRE( failed );
    CHECK_FALSE( *failed );
}
