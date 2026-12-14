// 点光源・スポットライトの影の計画(ne/render/local_shadows.h): アトラスの区画、選び方、使い回しと描き直し

#include "ne/interop/local_shadows.h"
#include "ne/render/local_shadows.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <vector>

using namespace ne;
using namespace ne::render;

namespace
{
    // (0, 0, 10) から −Z を見るカメラ(縦の画角 60 度、16:9)
    local_shadow_camera make_camera()
    {
        const glm::mat4 view = glm::lookAt( glm::vec3( 0, 0, 10 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) );
        const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), 16.0f / 9.0f, 0.1f );
        return { .position = glm::vec3( 0, 0, 10 ), .view_projection = projection * view, .projection_y = projection[ 1 ][ 1 ] };
    }

    local_light point_light( const glm::vec3& position, u32 key, float range = 5.0f )
    {
        return { .position = position, .range = range, .cast_shadows = true, .shadow_key = key };
    }

    gpu_scene::instance_change moving( const glm::vec3& center, float radius = 0.5f )
    {
        return { center, radius, shader::instance_flag_cast_shadows };
    }

    struct planner_fixture
    {
        local_shadow_planner planner;
        local_shadow_settings settings;
        local_shadow_camera camera = make_camera();
        u64 writes = 0;   // 描いたフレームは、GPU が書いて 1 増える
        bool valid = false;

        // 1 フレーム。GPU の書き込みが残ったことにして writes を進める
        void plan( std::span<const local_light> lights, std::span<const gpu_scene::instance_change> changes = {}, bool committed = true )
        {
            planner.plan( local_lights{ lights }, camera, changes, { .atlas_valid = valid, .atlas_writes = writes, .cache_valid = valid }, settings );
            if( !planner.updates().empty() && committed )
            {
                ++writes;
                valid = true;
            }
        }

        std::vector<u32> updated_faces() const
        {
            std::vector<u32> faces;
            for( const local_shadow_update& u : planner.updates() )
            {
                faces.push_back( u.face );
            }
            return faces;
        }
    };
}

TEST_SUITE( "local_shadows" )
{
    TEST_CASE( "アトラス: 2 の累乗の区画を貸し、返した区画は隣と合わせて大きな区画に戻す" )
    {
        shadow_atlas atlas;
        atlas.reset( 1024, 64 );
        CHECK( atlas.free_area() == 1024u * 1024u );
        std::vector<shadow_tile> tiles;
        for( int i = 0; i < 4; ++i )
        {
            tiles.push_back( atlas.allocate( 512 ) );
            REQUIRE( tiles.back() );
            CHECK( tiles.back().size == 512 );
        }
        CHECK_FALSE( atlas.allocate( 64 ) );   // 埋まった
        for( std::size_t i = 0; i < tiles.size(); ++i )
        {
            for( std::size_t j = i + 1; j < tiles.size(); ++j )
            {
                CHECK( tiles[ i ] != tiles[ j ] );
            }
        }
        for( const shadow_tile& t : tiles )
        {
            atlas.release( t );
        }
        CHECK( atlas.free_area() == 1024u * 1024u );
        CHECK( atlas.allocate( 1024 ).size == 1024 );   // 4 つが 1 つに戻った

        atlas.reset( 1024, 64 );
        const shadow_tile small = atlas.allocate( 100 );   // 2 の累乗に丸める
        CHECK( small.size == 64 );
        CHECK( atlas.allocate( 2 ).size == 64 );            // 最小に丸める
        CHECK( atlas.allocate( 512 ).size == 512 );
        CHECK( atlas.free_area() == 1024u * 1024u - 2u * 64u * 64u - 512u * 512u );
    }

    TEST_CASE( "面の行列: 軸の上の点は面の中心に写り、深度は光の近くで 1、range で 0" )
    {
        const local_light light = point_light( glm::vec3( 1, 2, 3 ), 1, 8.0f );
        for( u32 face = 0; face < 6; ++face )
        {
            float texel = 0.0f;
            const glm::mat4 m = local_shadow_planner::face_view_projection( light, true, face, 256, &texel );
            static const glm::vec3 axes[] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
            const glm::vec4 mid = m * glm::vec4( light.position + axes[ face ] * 4.0f, 1.0f );
            CHECK( mid.x / mid.w == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );
            CHECK( mid.y / mid.w == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );
            CHECK( mid.z / mid.w > 0.0f );
            CHECK( mid.z / mid.w < 1.0f );
            const glm::vec4 far = m * glm::vec4( light.position + axes[ face ] * 8.0f, 1.0f );
            CHECK( far.z / far.w == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );
            // 90 度より少し広い(外側に guard_texels を余分に描く): 45 度の向きは NDC の端より内側
            const glm::vec3 side = axes[ ( face + 2 ) % 6 ];
            const glm::vec4 edge = m * glm::vec4( light.position + ( axes[ face ] + side ) * 2.0f, 1.0f );
            const float ndc = std::max( std::abs( edge.x / edge.w ), std::abs( edge.y / edge.w ) );
            CHECK( ndc == doctest::Approx( 1.0f - 2.0f * local_shadow_planner::guard_texels / 256.0f ).epsilon( 1e-4 ) );
            CHECK( texel == doctest::Approx( 2.0f / ( 256.0f - 2.0f * local_shadow_planner::guard_texels ) ) );
        }
    }

    TEST_CASE_FIXTURE( planner_fixture, "点光源は 6 面、スポットは 1 面(60 度を超えれば 6 面)。マークの無い光と視錐台の外の光は影なし" )
    {
        std::vector<local_light> lights = { point_light( glm::vec3( 0 ), 1 ),
                                            { .position = glm::vec3( 3, 0, 0 ), .range = 5.0f, .direction = glm::vec3( 0, -1, 0 ),
                                              .inner_angle = 0.3f, .outer_angle = 0.5f, .cast_shadows = true, .shadow_key = 2 },
                                            { .position = glm::vec3( -3, 0, 0 ), .range = 5.0f, .direction = glm::vec3( 0, -1, 0 ),
                                              .inner_angle = 0.3f, .outer_angle = glm::radians( 70.0f ), .cast_shadows = true, .shadow_key = 3 },
                                            { .position = glm::vec3( 0, 3, 0 ), .range = 5.0f, .shadow_key = 4 },   // マークなし
                                            point_light( glm::vec3( 0, 0, 30 ), 5 ) };   // カメラの後ろ
        plan( lights );
        const std::span<const u32> entries = planner.light_entries();
        REQUIRE( entries.size() == 5 );
        CHECK( ( entries[ 0 ] & shader::local_shadow_cube ) != 0 );
        CHECK( ( entries[ 1 ] & shader::local_shadow_cube ) == 0 );
        CHECK( ( entries[ 2 ] & shader::local_shadow_cube ) != 0 );
        CHECK( entries[ 3 ] == shader::invalid_index );
        CHECK( entries[ 4 ] == shader::invalid_index );
        CHECK( planner.faces().size() == 13 );
        CHECK( planner.statistics().candidates == 3 );
        // 同じ距離の光なので同じ大きさ(5 × 1.732 ÷ 10 ≈ 0.87 → 1024 × 0.87 を 2 の累乗に丸めて 512)
        for( const local_shadow_face& face : planner.faces() )
        {
            CHECK( face.tile.size == 512 );
        }
        CHECK( planner.updates().size() == settings.max_updates );   // 13 面のうち 12 面
        CHECK( planner.statistics().pending == 1 );
        CHECK( std::ranges::count_if( planner.faces(), &local_shadow_face::ready ) == 12 );
        CHECK_FALSE( planner.faces().back().ready );   // 優先が同じなら光の順。最後の光の最後の面が次のフレーム
    }

    TEST_CASE_FIXTURE( planner_fixture, "描いた面は使い回し、影を落とす物が変わった面だけ描き直す(静的な物なら静的なレイヤーも)" )
    {
        const std::vector<local_light> lights = { point_light( glm::vec3( 0 ), 1 ) };
        plan( lights );
        CHECK( planner.updates().size() == 6 );
        CHECK( std::ranges::all_of( planner.updates(), &local_shadow_update::static_layer ) );   // 初めは静的なレイヤーも

        plan( lights );
        CHECK( planner.updates().empty() );   // 何も変わらない
        CHECK( std::ranges::all_of( planner.faces(), &local_shadow_face::ready ) );

        // 光の −Z の向きで動く物: −Z の面(5)だけ、動く物のレイヤーだけ
        const gpu_scene::instance_change behind[] = { moving( glm::vec3( 0, 0, -3 ) ) };
        plan( lights, behind );
        CHECK( updated_faces() == std::vector<u32>{ 5 } );
        CHECK_FALSE( planner.updates()[ 0 ].static_layer );

        const gpu_scene::instance_change still[] = { { glm::vec3( 3, 0, 0 ), 0.5f, shader::instance_flag_cast_shadows | shader::instance_flag_static } };
        plan( lights, still );
        CHECK( updated_faces() == std::vector<u32>{ 0 } );
        CHECK( planner.updates()[ 0 ].static_layer );

        const gpu_scene::instance_change no_shadow[] = { { glm::vec3( 0, 3, 0 ), 0.5f, 0u } };   // 影を落とさない物
        plan( lights, no_shadow );
        CHECK( planner.updates().empty() );
        const gpu_scene::instance_change far_away[] = { moving( glm::vec3( 0, 20, 0 ) ) };       // 範囲の外
        plan( lights, far_away );
        CHECK( planner.updates().empty() );

        SUBCASE( "static_cache を止めると、静的な物でも 1 つのレイヤーを描き直すだけ" )
        {
            settings.static_cache = false;
            plan( lights );   // 作り直し
            CHECK( planner.updates().size() == 6 );
            CHECK( std::ranges::none_of( planner.updates(), &local_shadow_update::static_layer ) );
            plan( lights, still );
            CHECK( updated_faces() == std::vector<u32>{ 0 } );
            CHECK_FALSE( planner.updates()[ 0 ].static_layer );
        }
        SUBCASE( "光が動いたら全部の面を描き直す" )
        {
            const std::vector<local_light> moved = { point_light( glm::vec3( 0.5f, 0, 0 ), 1 ) };
            plan( moved );
            CHECK( planner.updates().size() == 6 );
        }
        SUBCASE( "描いたはずのフレームが GPU に残らなかったら(compile の失敗など)、その面を描き直す" )
        {
            plan( lights, behind, false );
            CHECK( updated_faces() == std::vector<u32>{ 5 } );
            plan( lights );
            CHECK( updated_faces() == std::vector<u32>{ 5 } );
            CHECK( planner.faces()[ 5 ].ready );
        }
        SUBCASE( "アトラスを作り直した(valid が false)なら、全部描き直す" )
        {
            valid = false;
            plan( lights );
            CHECK( planner.updates().size() == 6 );
        }
    }

    TEST_CASE_FIXTURE( planner_fixture, "カメラの視錐台と重ならない面は描かない(見えたら描く)" )
    {
        // 視錐台の右の外の光(範囲は視錐台に入る): +X と +Z の面は、全部の点が視錐台の右の面の外
        const std::vector<local_light> lights = { point_light( glm::vec3( 12, 0, 0 ), 1 ) };
        plan( lights );
        REQUIRE( planner.faces().size() == 6 );
        CHECK( updated_faces() == std::vector<u32>{ 1, 2, 3, 5 } );
        CHECK_FALSE( planner.faces()[ 0 ].ready );
        CHECK_FALSE( planner.faces()[ 4 ].ready );

        // 光を正面に見る所へ(距離 13: 区画の大きさは 512 のまま)
        camera.position = glm::vec3( 25, 0, 0 );
        const glm::mat4 view = glm::lookAt( camera.position, glm::vec3( 12, 0, 0 ), glm::vec3( 0, 1, 0 ) );
        camera.view_projection = math::perspective_reversed_z( glm::radians( 60.0f ), 16.0f / 9.0f, 0.1f ) * view;
        plan( lights );
        CHECK( updated_faces() == std::vector<u32>{ 0, 4 } );
    }

    TEST_CASE_FIXTURE( planner_fixture, "1 フレームに描くのは max_updates 面まで。まだ描いていない面が先" )
    {
        settings.max_updates = 4;
        const std::vector<local_light> lights = { point_light( glm::vec3( 0 ), 1 ) };
        plan( lights );
        CHECK( planner.updates().size() == 4 );
        CHECK( planner.statistics().pending == 2 );
        CHECK( std::ranges::count_if( planner.faces(), &local_shadow_face::ready ) == 4 );

        // 描いた面の 1 つが変わっても、まだ描いていない 2 面が先
        const gpu_scene::instance_change front[] = { moving( glm::vec3( 3, 0, 0 ) ) };
        plan( lights, front );
        CHECK( updated_faces() == std::vector<u32>{ 0, 4, 5 } );
        CHECK( std::ranges::all_of( planner.faces(), &local_shadow_face::ready ) );
    }

    TEST_CASE_FIXTURE( planner_fixture, "影を描く光は画面の上で大きい順に max_lights 個。区画が足りなければ小さくし、それでも無理なら影なし" )
    {
        settings.atlas_size = 256;
        settings.max_resolution = 128;
        settings.min_resolution = 64;
        settings.resolution_scale = 4.0f;   // どの光も 128 を求める
        const std::vector<local_light> lights = { point_light( glm::vec3( 0, 0, 0 ), 1 ), point_light( glm::vec3( 0, 0, -10 ), 2 ),
                                                  point_light( glm::vec3( 0, 0, -20 ), 3 ) };
        plan( lights );
        // 6 面 × 128² はアトラス(256²)に入らないので 64²。3 つ目は入らない
        CHECK( planner.statistics().lights == 2 );
        CHECK( planner.statistics().dropped == 1 );
        CHECK( planner.light_entries()[ 2 ] == shader::invalid_index );
        for( const local_shadow_face& face : planner.faces() )
        {
            CHECK( face.tile.size == 64 );
        }

        settings.max_lights = 1;
        plan( lights );
        CHECK( planner.statistics().lights == 1 );
        CHECK( planner.light_entries()[ 0 ] != shader::invalid_index );   // 一番近い光
        CHECK( planner.light_entries()[ 1 ] == shader::invalid_index );
    }

    TEST_CASE_FIXTURE( planner_fixture, "近づいた光は区画を大きく取り直し、少し離れただけでは小さくしない" )
    {
        std::vector<local_light> lights = { point_light( glm::vec3( 0, 0, -20 ), 1 ) };   // 距離 30: 1024 × 0.29 → 256
        plan( lights );
        CHECK( planner.faces()[ 0 ].tile.size == 256 );
        camera.position = glm::vec3( 0, 0, 0 );   // 距離 20(位置だけ変えて大きさを測る): 1024 × 0.43 → 256 のまま
        plan( lights );
        CHECK( planner.faces()[ 0 ].tile.size == 256 );
        camera.position = glm::vec3( 0, 0, -12 );   // 距離 8: → 1024
        plan( lights );
        CHECK( planner.faces()[ 0 ].tile.size == 1024 );
        CHECK( planner.updates().size() == 6 );
        camera.position = glm::vec3( 0, 0, -6 );    // 距離 14: 1024 × 0.62 → 512 だが、0.35 倍(358)より大きいので 1024 のまま
        plan( lights );
        CHECK( planner.faces()[ 0 ].tile.size == 1024 );
        CHECK( planner.updates().empty() );
    }
}
