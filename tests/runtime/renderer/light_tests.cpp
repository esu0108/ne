// 点光源・スポットライト: ne.light_clusters、ne.local_shadows

#include "renderer_fixture.h"

#include "ne/interop/light_clusters.h"
#include "ne/interop/local_shadows.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view clustered_pipeline = R"(
prepare      scene_upload   ne.scene_upload
opaque       opaque         ne.gbuffer
after_opaque shadows        ne.directional_shadows
after_opaque light_clusters ne.light_clusters
lighting     lighting       ne.lighting
output       tonemap        ne.tonemap
output       output         ne.output
)";

    constexpr std::string_view cluster_dispatch = "dispatch 54 1 1";   // 3456 クラスタ ÷ 64

    // クラスタ分けの直前に書いた(light_clusters の)バッファの中身
    const std::vector<std::byte>* uploaded_clusters( const test::fake_device& fake )
    {
        const auto dispatch = std::find( fake.log.begin(), fake.log.end(), cluster_dispatch );
        for( auto it = std::make_reverse_iterator( dispatch ); it != fake.log.rend(); ++it )
        {
            if( it->starts_with( "update B" ) )
            {
                const u32 handle = static_cast<u32>( std::stoul( it->substr( 8 ) ) );
                const auto found = fake.buffers.find( handle );
                return found != fake.buffers.end() ? &found->second.data : nullptr;
            }
        }
        return nullptr;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.light_clusters: 光をビュー空間の境界球と一緒に送り、クラスタごとに1スレッドで分ける。光が無ければ何もしない" )
{
    const auto pipeline = create_pipeline( clustered_pipeline );
    render( *pipeline );
    CHECK_FALSE( fake.has( cluster_dispatch ) );   // 光が無い: スロットを書かず、ライティングは平行光源だけ

    lights = { { .position = glm::vec3( 1.0f, 2.0f, 3.0f ), .range = 4.0f, .intensity = glm::vec3( 5.0f ) },
               { .position = glm::vec3( 0.0f, 6.0f, 0.0f ),
                 .range = 10.0f,
                 .intensity = glm::vec3( 2.0f ),
                 .direction = glm::vec3( 0.0f, -1.0f, 0.0f ),
                 .inner_angle = glm::radians( 20.0f ),
                 .outer_angle = glm::radians( 30.0f ) } };
    render( *pipeline );
    REQUIRE( fake.has( cluster_dispatch ) );
    const std::vector<std::byte>* bytes = uploaded_clusters( fake );
    REQUIRE( bytes != nullptr );
    REQUIRE( bytes->size() >= shader::light_clusters_size );

    shader::light_cluster_header header;
    std::memcpy( &header, bytes->data(), sizeof( header ) );
    CHECK( header.light_count == 2 );
    CHECK( header.near_plane == doctest::Approx( 0.1f ) );
    CHECK( shader::light_cluster_slice( 0.1f, header.slice_scale, header.slice_bias ) == 0 );

    shader::local_light point;
    shader::local_light spot;
    std::memcpy( &point, bytes->data() + shader::light_clusters_lights_offset, sizeof( point ) );
    std::memcpy( &spot, bytes->data() + shader::light_clusters_lights_offset + sizeof( point ), sizeof( spot ) );
    CHECK( point.spot_scale == 0.0f );
    CHECK( point.spot_offset == 1.0f );
    CHECK( point.cull_radius == doctest::Approx( 4.0f ) );
    const glm::mat4 view = glm::lookAt( glm::vec3( 0, 5, 10 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) );
    CHECK( glm::length( point.view_center - glm::vec3( view * glm::vec4( 1.0f, 2.0f, 3.0f, 1.0f ) ) ) < 1e-4f );
    // スポット: 外の角度で 0、内の角度で 1。半角 30 度の円錐の境界球は 半径 = range / ( 2 cos 30° )、中心は軸の上
    const auto falloff = [ & ]( float angle ) { return std::clamp( std::cos( glm::radians( angle ) ) * spot.spot_scale + spot.spot_offset, 0.0f, 1.0f ); };
    CHECK( falloff( 30.0f ) == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );
    CHECK( falloff( 20.0f ) == doctest::Approx( 1.0f ).epsilon( 1e-4 ) );
    const float radius = 10.0f / ( 2.0f * std::cos( glm::radians( 30.0f ) ) );
    CHECK( spot.cull_radius == doctest::Approx( radius ) );
    CHECK( glm::length( spot.view_center - glm::vec3( view * glm::vec4( 0.0f, 6.0f - radius, 0.0f, 1.0f ) ) ) < 1e-3f );

    SUBCASE( "クラスタのデバッグ表示を加える" )
    {
        REQUIRE( pipeline->add( render_phase::post_process, "debug_lights", "ne.debug.light_clusters" ) );
        render( *pipeline );
        CHECK( fake.has( "dispatch 40 23 1" ) );   // 320 × 180 を 8 × 8 で
    }
    SUBCASE( "max_local_lights を超えた光は使わない" )
    {
        lights.assign( shader::max_local_lights + 10, local_light{} );
        render( *pipeline );
        const std::vector<std::byte>* many = uploaded_clusters( fake );
        REQUIRE( many != nullptr );
        std::memcpy( &header, many->data(), sizeof( header ) );
        CHECK( header.light_count == shader::max_local_lights );
    }
}

namespace
{
    // 区画に描くパス(ビューポートを置いてから描く)の数を、描く先のテクスチャの名前ごとに数える
    std::map<std::string, int> local_shadow_passes( const test::fake_device& fake )
    {
        std::map<std::string, int> counts;
        for( std::size_t i = 0; i + 1 < fake.log.size(); ++i )
        {
            const std::string& line = fake.log[ i ];
            if( line.starts_with( "begin depth T" ) && fake.log[ i + 1 ].starts_with( "viewport " ) )
            {
                const u32 handle = static_cast<u32>( std::stoul( line.substr( 13 ) ) );
                const auto it = fake.textures.find( handle );
                ++counts[ it != fake.textures.end() ? it->second.name : line ];
            }
        }
        return counts;
    }

    constexpr const char* local_shadow_atlas_name = "rg.local_shadows.atlas.0";
    constexpr const char* local_shadow_static_name = "rg.local_shadows.static.0";

    // 最後に書いた local_shadows のバッファ(同じバッファへ続けて2回書く: 見出しと光の項目、面)
    const std::vector<std::byte>* uploaded_local_shadows( const test::fake_device& fake )
    {
        for( std::size_t i = fake.log.size(); i-- > 1; )
        {
            if( fake.log[ i ].starts_with( "update B" ) && fake.log[ i - 1 ] == fake.log[ i ] )
            {
                const auto found = fake.buffers.find( static_cast<u32>( std::stoul( fake.log[ i ].substr( 8 ) ) ) );
                if( found != fake.buffers.end() && found->second.data.size() >= shader::local_shadows_size )
                {
                    return &found->second.data;
                }
            }
        }
        return nullptr;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.local_shadows: 影を落とす光の面をアトラスの区画に描き、変わらなければ描き直さない" )
{
    const auto pipeline = create_pipeline( clustered_pipeline );
    REQUIRE( pipeline->add( render_phase::after_opaque, "local_shadows", "ne.local_shadows" ) );
    lights = { { .position = glm::vec3( 4.0f, 2.0f, -5.0f ), .range = 4.0f, .intensity = glm::vec3( 10.0f ), .shadow_key = 7 } };
    render( *pipeline );
    CHECK( local_shadow_passes( fake ).empty() );   // 影を落とすマークが無ければ何もしない(アトラスも作らない)
    CHECK( uploaded_local_shadows( fake ) == nullptr );

    lights[ 0 ].cast_shadows = true;
    render( *pipeline );
    INFO( fake.dump() );
    std::map<std::string, int> passes = local_shadow_passes( fake );
    CHECK( passes[ local_shadow_static_name ] == 6 );   // 初めは静的なレイヤーも(6 面)
    CHECK( passes[ local_shadow_atlas_name ] == 6 );
    // 12 の視点(6 面 × 2 つのレイヤー)をまとめて 1 回でカリングする(reset・cull・compact。dispatch の y が視点)
    CHECK( fake.count( "dispatch 1 12 1" ) == 3 );
    const std::vector<std::byte>* bytes = uploaded_local_shadows( fake );
    REQUIRE( bytes != nullptr );
    shader::local_shadow_header header;
    std::memcpy( &header, bytes->data(), sizeof( header ) );
    CHECK( header.face_count == 6 );
    u32 entry = 0;
    std::memcpy( &entry, bytes->data() + shader::local_shadow_lights_offset, sizeof( entry ) );
    CHECK( entry == ( 0u | shader::local_shadow_cube ) );
    shader::local_shadow_face face;
    std::memcpy( &face, bytes->data() + shader::local_shadow_faces_offset, sizeof( face ) );
    CHECK( face.ready == 1 );
    CHECK( face.rect.z > 0.0f );

    render( *pipeline );
    CHECK( local_shadow_passes( fake ).empty() );   // 何も変わらない: 描いた影を使い回す
    REQUIRE( uploaded_local_shadows( fake ) != nullptr );   // 行列と区画は毎フレーム送る

    SUBCASE( "光の下の物を動かすと、その物が入る面だけを動く物のレイヤーで描き直す" )
    {
        entt::entity below = entt::null;
        for( const auto [ e, t ] : scene.registry().view<scene::transform>().each() )
        {
            if( t.position.x == 4.0f )
            {
                below = e;
            }
        }
        REQUIRE( scene.registry().valid( below ) );
        scene.registry().patch<scene::transform>( below, []( scene::transform& t ) { t.position.y -= 0.5f; } );
        render( *pipeline );
        passes = local_shadow_passes( fake );
        CHECK( passes[ local_shadow_static_name ] == 0 );
        CHECK( passes[ local_shadow_atlas_name ] >= 1 );
        CHECK( passes[ local_shadow_atlas_name ] < 6 );
    }
    SUBCASE( "光が動いたら全部の面を描き直す" )
    {
        lights[ 0 ].position.x += 0.5f;
        render( *pipeline );
        passes = local_shadow_passes( fake );
        CHECK( passes[ local_shadow_static_name ] == 6 );
        CHECK( passes[ local_shadow_atlas_name ] == 6 );
    }
    SUBCASE( "reset_history() の後はアトラスを捨てて描き直す" )
    {
        frame_renderer.reset_history();
        render( *pipeline );
        passes = local_shadow_passes( fake );
        CHECK( passes[ local_shadow_atlas_name ] == 6 );
    }
    SUBCASE( "static_cache を止めると静的なレイヤーを持たない" )
    {
        REQUIRE( pipeline->set_parameter( "local_shadows", "static_cache", "false" ) );
        render( *pipeline );
        passes = local_shadow_passes( fake );
        CHECK( passes[ local_shadow_static_name ] == 0 );
        CHECK( passes[ local_shadow_atlas_name ] == 6 );
    }
    SUBCASE( "max_updates で 1 フレームに描く面を抑える" )
    {
        REQUIRE( pipeline->set_parameter( "local_shadows", "max_updates", "2" ) );
        lights[ 0 ].position.x += 0.5f;
        render( *pipeline );
        CHECK( local_shadow_passes( fake )[ local_shadow_atlas_name ] == 2 );
        render( *pipeline );
        CHECK( local_shadow_passes( fake )[ local_shadow_atlas_name ] == 2 );
    }
}
