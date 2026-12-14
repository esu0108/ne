// FBX の読み込み(ne_cook): 手で書いたアスキーの FBX で、座標・単位の変換、マテリアル、テクスチャ、
// ブレンドシェイプ、スキン、アニメーションを確認する

#include "support/read_file.h"
#include "support/test_assets.h"

#include "model_importer.h"

#include "ne/anim/clip.h"
#include "ne/anim/skeleton.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/mesh_file.h"
#include "ne/asset/source_types.h"
#include "ne/cook/cook.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

using namespace ne;

namespace
{
    const std::filesystem::path test_data = NE_TEST_COOK_DATA;

    using test::read_file;

    glm::vec3 vec( const float* v ) { return { v[ 0 ], v[ 1 ], v[ 2 ] }; }

    bool near( const glm::vec3& a, const glm::vec3& b, float tolerance = 1e-4f ) { return glm::length( a - b ) < tolerance; }

    // 変換して、データベースを読む
    std::optional<asset::asset_database> cook_one( const test::temp_folder& output, const char* file )
    {
        const cook::cook_options options{ .source_root = test_data, .output_dir = output.path() };
        const std::filesystem::path source = test_data / file;
        const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
        REQUIRE( summary.failed == 0 );
        auto database = asset::asset_database::load( output.path() );
        REQUIRE( database );
        return std::move( database ).value();
    }
}

TEST_SUITE( "cook.fbx" )
{
    TEST_CASE( "板: Z 上・センチメートルを Y 上・メートルに直し、マテリアルごとのサブメッシュ・テクスチャ・ブレンドシェイプを読む" )
    {
        // plane.fbx: 200 × 200 cm の板(XY 平面、法線 +Z、接線 +X、従法線 +Y)を 2 つの四角形に分け、左が Red(checker.png)、
        // 右が Blue(放射 2 倍)。ノードは +Z に 50 cm。ブレンドシェイプ lift は左下の頂点を +Z に 100 cm、既定の重み 50%
        const test::temp_folder output;
        const auto database = cook_one( output, "plane.fbx" );
        const asset::asset_entry* entry = database->find_by_source( "plane.fbx" );   // モデルは 1 つのメッシュ
        REQUIRE( entry != nullptr );
        CHECK( entry->type == "mesh" );
        const std::vector<std::byte> bytes = read_file( entry->path );
        const auto mesh = asset::mesh_file_view::open( bytes );
        REQUIRE( mesh );

        REQUIRE( mesh->submeshes().size() == 2 );
        // マテリアルはスロットの名前だけ(値は取り込みが .nmat に書く。model_folder_tests)。テクスチャの子アセットは作らない
        REQUIRE( mesh->material_slots().size() == 2 );
        CHECK( mesh->material_slot_name( 0 ) == "Red" );
        CHECK( mesh->material_slot_name( 1 ) == "Blue" );
        CHECK( std::ranges::none_of( database->entries(), []( const asset::asset_entry* e ) { return e->type == "texture"; } ) );

        // 頂点: Y 上・メートル(x ∈ { -1, 0, 1 }、z ∈ { -1, 1 }、ノードの移動で y = 0.5)。法線 +Y、接線 +X、
        // UV は V を反転、既定の重みのブレンドシェイプで左下(-1, ?, 1)だけ y = 1
        const auto positions = mesh->positions();
        const auto attributes = mesh->attributes();
        int lifted = 0;
        for( u32 v = 0; v < mesh->info().vertex_count; ++v )
        {
            CAPTURE( v );
            const glm::vec3 p = vec( positions[ v ] );
            const auto& a = attributes[ v ];
            const bool corner = near( glm::vec3( p.x, 0, p.z ), { -1, 0, 1 } );
            lifted += corner;
            CHECK( p.y == doctest::Approx( corner ? 1.0f : 0.5f ) );
            CHECK( std::abs( p.x ) <= 1.0001f );
            CHECK( std::abs( std::abs( p.z ) - 1.0f ) < 1e-4f );
            CHECK( near( vec( a.normal ), { 0, 1, 0 } ) );
            CHECK( near( vec( a.tangent ), { 1, 0, 0 } ) );
            CHECK( a.tangent[ 3 ] == -1.0f );   // エンジンの V(+Z)は 法線 × 接線(-Z)の逆
            CHECK( a.uv[ 0 ] == doctest::Approx( ( p.x + 1.0f ) * 0.5f ) );
            CHECK( a.uv[ 1 ] == doctest::Approx( ( p.z + 1.0f ) * 0.5f ) );
        }
        CHECK( lifted == 1 );

        // 面は法線と同じ向き(+Y)
        const auto indices = mesh->indices();
        for( std::size_t i = 0; i + 2 < indices.size(); i += 3 )
        {
            const glm::vec3 p0 = vec( positions[ indices[ i ] ] );
            const glm::vec3 face = glm::cross( vec( positions[ indices[ i + 1 ] ] ) - p0, vec( positions[ indices[ i + 2 ] ] ) - p0 );
            CHECK( face.y > 0.0f );
        }

        REQUIRE( mesh->morph_targets().size() == 1 );
        CHECK( mesh->morph_name( mesh->morph_targets()[ 0 ] ) == "Plane.lift" );
        CHECK( mesh->morph_targets()[ 0 ].default_weight == doctest::Approx( 0.5f ) );
        CHECK( mesh->morph_targets()[ 0 ].max_displacement == doctest::Approx( 1.0f ) );
        REQUIRE( mesh->morph_deltas().size() == 1 );
        CHECK( near( vec( mesh->morph_deltas()[ 0 ].position ), { 0, 1, 0 } ) );

        // 変更検出の参照先は無い(画像はマテリアルの .nmat が参照するテクスチャ)
        const auto dependencies = cook::model_dependencies( test_data / "plane.fbx" );
        REQUIRE( dependencies );
        CHECK( dependencies->empty() );
    }

    TEST_CASE( "スキン: 2 本のボーンのスケルトン・重み・バインドポーズと、ボーンを動かすアニメーション(センチメートル → メートル)" )
    {
        // skin.fbx: Y 上・センチメートル。root(原点)→ tip(+Y 100 cm)。縦の板(高さ 200 cm)の下が root、真ん中が半分ずつ、上が tip。
        // アニメーション bend(1 秒): root を +X に 100 cm、tip を Z 軸まわりに 90 度
        const test::temp_folder output;
        const auto database = cook_one( output, "skin.fbx" );
        const asset::asset_entry* mesh_entry = database->find_by_source( "skin.fbx" );
        const asset::asset_entry* skeleton_entry = database->find_by_source( "skin.fbx#skeleton" );
        const asset::asset_entry* clip_entry = database->find_by_source( "skin.fbx#animation/bend" );
        REQUIRE( mesh_entry != nullptr );
        REQUIRE( skeleton_entry != nullptr );
        REQUIRE( clip_entry != nullptr );

        const std::vector<std::byte> bytes = read_file( mesh_entry->path );
        const auto mesh = asset::mesh_file_view::open( bytes );
        REQUIRE( mesh );
        REQUIRE( mesh->skin_info().has_value() );
        CHECK( mesh->skin_info()->skeleton == skeleton_entry->id );
        CHECK( mesh->skin_info()->joint_count == 2 );
        REQUIRE( mesh->skin().size() == mesh->info().vertex_count );
        for( u32 v = 0; v < mesh->info().vertex_count; ++v )
        {
            CAPTURE( v );
            const glm::vec3 p = vec( mesh->positions()[ v ] );
            const auto& s = mesh->skin()[ v ];
            CHECK( near( vec( mesh->attributes()[ v ].normal ), { 0, 0, 1 } ) );   // ufbx が作った法線
            CHECK( s.weights[ 0 ] + s.weights[ 1 ] + s.weights[ 2 ] + s.weights[ 3 ] == 65535 );
            if( p.y < 0.5f )
            {
                CHECK( ( s.joints[ 0 ] == 0 && s.weights[ 0 ] == 65535 ) );
            }
            else if( p.y < 1.5f )
            {
                CHECK( p.y == doctest::Approx( 1.0f ) );
                CHECK( s.weights[ 0 ] == 32768 );
                CHECK( s.weights[ 1 ] == 32767 );
            }
            else
            {
                CHECK( p.y == doctest::Approx( 2.0f ) );
                CHECK( ( s.joints[ 0 ] == 1 && s.weights[ 0 ] == 65535 ) );
            }
        }

        // スケルトン: 初期のポーズ × バインドポーズの逆行列 = 単位行列
        auto skeleton = anim::skeleton::load( read_file( skeleton_entry->path ), skeleton_entry->id );
        REQUIRE( skeleton );
        REQUIRE( skeleton->joint_count() == 2 );
        CHECK( skeleton->find_joint( "root" ) == 0 );
        CHECK( skeleton->find_joint( "tip" ) == 1 );
        CHECK( near( skeleton->rest[ 1 ].translation, { 0, 1, 0 } ) );
        std::vector<glm::mat4> model( skeleton->joint_count() );
        std::vector<glm::mat4> skin( skeleton->skin_joint_count() );
        anim::local_to_model( *skeleton, skeleton->rest, model );
        anim::skin_matrices( *skeleton, model, skin );
        for( const glm::mat4& m : skin )
        {
            for( int c = 0; c < 4; ++c )
            {
                CAPTURE( c );
                CHECK( near( glm::vec3( m[ c ] ), glm::vec3( glm::mat4( 1.0f )[ c ] ) ) );
            }
        }

        // クリップ: 1 秒、30 Hz。真ん中で root は +X に 0.5 m、tip は Z 軸まわりに 45 度
        auto clip = anim::clip::load( read_file( clip_entry->path ), clip_entry->id );
        REQUIRE( clip );
        CHECK( clip->skeleton_id == skeleton_entry->id );
        CHECK( clip->duration == doctest::Approx( 1.0f ) );
        CHECK( clip->frame_count == 31 );
        std::vector<anim::joint_transform> pose = skeleton->rest;
        clip->sample( 0.5f, pose );
        CHECK( near( pose[ 0 ].translation, { 0.5f, 0, 0 } ) );
        const glm::quat expected = glm::angleAxis( glm::radians( 45.0f ), glm::vec3( 0, 0, 1 ) );
        CHECK( std::abs( glm::dot( pose[ 1 ].rotation, expected ) ) == doctest::Approx( 1.0f ).epsilon( 1e-4 ) );
        CHECK( near( pose[ 1 ].translation, { 0, 1, 0 } ) );
    }

    TEST_CASE( "壊れた FBX・無いファイルは失敗する" )
    {
        CHECK_FALSE( cook::import_model( test_data / "broken.fbx", {} ).has_value() );
        CHECK_FALSE( cook::import_model( test_data / "missing.fbx", {} ).has_value() );
        CHECK( asset::source_type_of( "model.fbx" ) == "model" );
        CHECK_FALSE( asset::source_type_of( "model.obj" ) );
    }
}
