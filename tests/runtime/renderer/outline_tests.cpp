// 選んだ物の輪郭線: ne.outline(選んだインスタンスだけのカリング → マスク → ジャンプフラッド → 重ねる。選んだ物の写る長方形だけ)

#include "renderer_fixture.h"

#include <sstream>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    // 既定の定義の tonemap の後に ne.outline を入れる
    std::string outline_pipeline()
    {
        std::string text( default_pipeline );
        const std::string tonemap = "output       tonemap      ne.tonemap\n";
        text.insert( text.find( tonemap ) + tonemap.size(), "output       outline      ne.outline\n" );
        return text;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.outline は選んだインスタンスだけをカリングして描き、選んだ物の写る長方形の中だけで線を求めて重ねる" )
{
    const auto plain = create_pipeline( default_pipeline );
    render( *plain );
    render( *plain );   // 最初のフレームだけのパスを数えない
    const u32 plain_passes = frame_renderer.statistics().passes;
    const int plain_full = fake.count( "dispatch 40 23 1" );
    const int plain_indirect = fake.count( "execute_indirect" );

    const auto pipeline = create_pipeline( outline_pipeline() );
    render( *pipeline );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );   // 選んだものが無い

    std::vector<entt::entity> selected;
    for( const entt::entity e : scene.registry().view<scene::mesh_renderer>() )
    {
        if( selected.size() < 2 )
        {
            selected.push_back( e );
        }
    }
    REQUIRE( selected.size() == 2 );
    outline = selection_outline{ .entities = selected };
    render( *pipeline );
    INFO( fake.dump() );
    // 選んだインスタンスの番号を送る + カリング 3 + マスク + resolve + 種 + 伝える 3 回(太さ 3: 4、2、1 ピクセル)+ 重ねる
    CHECK( frame_renderer.statistics().passes == plain_passes + 11 );
    CHECK( fake.count( "resolve " ) == 1 );
    CHECK( fake.errors.empty() );
    CHECK( fake.count( "dispatch 40 23 1" ) == plain_full );         // 全画面の dispatch は無い(長方形だけ)
    CHECK( fake.count( "execute_indirect" ) > plain_indirect );       // マスクは間接描画(LOD の段はメインのパスと同じ選び方)
    CHECK( fake.count( "viewport " ) == 1 );                          // 重ねるのは長方形だけ
    CHECK( fake.count( "viewport 0 0 320 180" ) == 0 );
    // マスクは長方形の大きさの 4x MSAA(覆う見本の割合で線と物の境目をなめらかにする)。resolve した覆う割合とずれは見本の数 1
    {
        const std::size_t at = fake.find_prefix( "viewport " );
        REQUIRE( at != std::string::npos );
        std::istringstream line( fake.log[ at ] );   // "viewport x y w h"
        std::string word;
        u32 x = 0, y = 0, w = 0, h = 0;
        REQUIRE( ( line >> word >> x >> y >> w >> h ) );
        bool found_mask = false;
        bool found_seeds = false;
        for( const auto& [ handle, texture ] : fake.textures )
        {
            if( texture.name == "rg.outline.mask" )
            {
                found_mask = true;
                CHECK( texture.desc.width == w );
                CHECK( texture.desc.height == h );
                CHECK( texture.desc.sample_count == 4 );
            }
            if( texture.name == "rg.outline.resolve" || texture.name == "rg.outline.seeds" )
            {
                found_seeds = found_seeds || texture.name == "rg.outline.seeds";
                CHECK( texture.desc.width == w );
                CHECK( texture.desc.sample_count == 1 );
            }
        }
        CHECK( found_mask );
        CHECK( found_seeds );
    }

    REQUIRE( pipeline->set_parameter( "outline", "width", "1" ) );   // 2、1 ピクセル
    REQUIRE( pipeline->set_parameter( "outline", "color", "0,1,0.5" ) );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes + 10 );

    outline = selection_outline{ .entities = { scene.registry().create() } };   // 常駐描画シーンに無いもの
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );

    // 画面の外の物
    const entt::entity far_away = scene.registry().create();
    scene.registry().emplace<scene::transform>( far_away, scene::transform{ .position = glm::vec3( 1000.0f, 0.0f, -5.0f ) } );
    scene.registry().emplace<scene::mesh_renderer>( far_away, scene.registry().get<scene::mesh_renderer>( selected[ 0 ] ) );
    render( *pipeline );   // 常駐描画シーンに入れる
    outline = selection_outline{ .entities = { far_away } };
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );
}
