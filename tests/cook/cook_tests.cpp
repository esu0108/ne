// アセットの変換(ne_cook): サンプルの glTF を変換し、マニフェスト・メッシュの中身・変換の省略を確認する

#include "support/read_file.h"
#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/asset/irradiance_volume_file.h"
#include "ne/asset/lightmap_file.h"
#include "ne/asset/material_file.h"
#include "ne/asset/mesh_file.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/texture_file.h"
#include "ne/cook/cook.h"
#include "ne/cook/model_folder.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/nav/nav_builder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <optional>
#include <vector>

using namespace ne;

namespace
{
    const std::filesystem::path test_assets = NE_TEST_ASSETS;

    // モデルのメッシュ(モデルの GUID。種類 mesh)
    const asset::asset_entry* model_mesh( const asset::asset_database& database, std::string_view model )
    {
        const asset::asset_entry* found = database.find_by_source( model );
        REQUIRE( found != nullptr );
        CHECK( found->type == "mesh" );
        return found;
    }

    using test::read_file;

    float length( const float* v ) { return std::sqrt( v[ 0 ] * v[ 0 ] + v[ 1 ] * v[ 1 ] + v[ 2 ] * v[ 2 ] ); }
    float dot( const float* a, const float* b ) { return a[ 0 ] * b[ 0 ] + a[ 1 ] * b[ 1 ] + a[ 2 ] * b[ 2 ]; }

    // メッシュの中身の決まり: インデックスが範囲内、法線は単位長さ、接線は法線と直交し w は ±1、面の向きは法線と同じ側
    void check_mesh( const asset::mesh_file_view& mesh, bool closed_surface )
    {
        const auto positions = mesh.positions();
        const auto attributes = mesh.attributes();
        const auto indices = mesh.indices();
        int bad_index = 0, bad_normal = 0, bad_tangent = 0, faces_against_normal = 0;
        for( const u32 index : indices )
        {
            bad_index += index >= mesh.info().vertex_count;
        }
        for( const auto& a : attributes )
        {
            bad_normal += std::abs( length( a.normal ) - 1.0f ) > 1e-3f;
            bad_tangent += std::abs( dot( a.normal, a.tangent ) ) > 1e-3f || std::abs( std::abs( a.tangent[ 3 ] ) - 1.0f ) > 1e-6f;
        }
        for( std::size_t i = 0; i + 2 < indices.size(); i += 3 )
        {
            const float* p0 = positions[ indices[ i ] ];
            const float* p1 = positions[ indices[ i + 1 ] ];
            const float* p2 = positions[ indices[ i + 2 ] ];
            const float e1[ 3 ] = { p1[ 0 ] - p0[ 0 ], p1[ 1 ] - p0[ 1 ], p1[ 2 ] - p0[ 2 ] };
            const float e2[ 3 ] = { p2[ 0 ] - p0[ 0 ], p2[ 1 ] - p0[ 1 ], p2[ 2 ] - p0[ 2 ] };
            const float face[ 3 ] = { e1[ 1 ] * e2[ 2 ] - e1[ 2 ] * e2[ 1 ], e1[ 2 ] * e2[ 0 ] - e1[ 0 ] * e2[ 2 ], e1[ 0 ] * e2[ 1 ] - e1[ 1 ] * e2[ 0 ] };
            faces_against_normal += dot( face, attributes[ indices[ i ] ].normal ) < 0.0f;
        }
        CHECK( bad_index == 0 );
        CHECK( bad_normal == 0 );
        CHECK( bad_tangent == 0 );
        if( closed_surface )
        {
            CHECK( faces_against_normal == 0 );
        }
        CHECK( mesh.info().mesh_bounds.radius > 0.0f );
    }
}

TEST_CASE( "サンプルの glTF を変換し、マニフェストから読める。2回目は変換を省略する" )
{
    const test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path sources[] = {
        test_assets / "models/torus.gltf",
        test_assets / "models/plane.gltf",
        test_assets / "models/water_bottle/WaterBottle.gltf",
    };

    const cook::cook_summary first = cook::cook_assets( sources, options );
    REQUIRE( first.failed == 0 );
    CHECK( first.cooked == 3 );

    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );
    for( const char* source : { "models/torus.gltf", "models/plane.gltf" } )
    {
        CAPTURE( source );
        const asset::asset_entry* entry = model_mesh( database.value(), source );   // モデルは 1 つのメッシュ
        const std::vector<std::byte> bytes = read_file( entry->path );
        const auto mesh = asset::mesh_file_view::open( bytes );
        REQUIRE( mesh );
        CHECK( mesh->asset_guid() == entry->id );
        check_mesh( *mesh, true );
    }

    SUBCASE( "LOD を作る(既定は 4 つまで)。LOD ごとに三角形が減り、誤差が増える" )
    {
        for( const std::string source : { "models/torus.gltf", "models/water_bottle/WaterBottle.gltf" } )
        {
            CAPTURE( source );
            const std::vector<std::byte> bytes = read_file( model_mesh( database.value(), source )->path );
            const auto mesh = asset::mesh_file_view::open( bytes );
            REQUIRE( mesh );
            const auto lods = mesh->lods();
            REQUIRE( lods.size() >= 2 );
            CHECK( lods.size() <= 4 );
            for( std::size_t l = 1; l < lods.size(); ++l )
            {
                CHECK( lods[ l ].index_count < lods[ l - 1 ].index_count );
                CHECK( lods[ l ].error >= lods[ l - 1 ].error );
            }
            CHECK( lods.back().error < mesh->info().mesh_bounds.radius * 0.5f );
            MESSAGE( source, ": ", lods.size(), " 個の LOD、三角形 ", lods[ 0 ].index_count / 3, " → ", lods.back().index_count / 3, "、誤差 ",
                     lods.back().error, " m" );
        }
    }

    SUBCASE( "メッシュはマテリアルを持たず、スロットの名前(マテリアルのキー)だけを持つ。テクスチャの子アセットは作らない" )
    {
        const asset::asset_entry* bottle = model_mesh( database.value(), "models/water_bottle/WaterBottle.gltf" );
        const std::vector<std::byte> bytes = read_file( bottle->path );
        const auto mesh = asset::mesh_file_view::open( bytes );
        REQUIRE( mesh );
        check_mesh( *mesh, false );
        REQUIRE( mesh->material_slots().size() == 1 );
        CHECK( mesh->material_slot_name( 0 ) == "BottleMat" );
        CHECK( std::ranges::none_of( database->entries(), []( const asset::asset_entry* e ) { return e->type == "texture"; } ) );
    }

    SUBCASE( "変わっていなければ変換を省略し、同じマニフェストを書く" )
    {
        const std::vector<std::byte> manifest = read_file( output.path() / asset::manifest_file_name );
        const cook::cook_summary second = cook::cook_assets( sources, options );
        CHECK( second.failed == 0 );
        CHECK( second.skipped == 3 );
        CHECK( read_file( output.path() / asset::manifest_file_name ) == manifest );
    }
}

// ---------------------------------------------------------------------------
// スキンとアニメーション

#include "ne/anim/clip.h"
#include "ne/anim/skeleton.h"
#include "ne/asset/animation_file.h"
#include "ne/asset/skeleton_file.h"

TEST_CASE( "進み具合: 読み込み 0 から始まり、戻らずに書き出し 1 で終わる。テクスチャは 1 枚ずつ(何枚目・全部で何枚)。省略しても 0 と 1" )
{
    const test::temp_folder output;
    std::vector<cook::cook_progress> seen;
    const cook::cook_options options{ .source_root = test_assets,
                                      .output_dir = output.path(),
                                      .progress = [ & ]( const cook::cook_progress& p ) { seen.push_back( p ); } };
    const auto cooked = cook::cook_asset( test_assets / "models/water_bottle/WaterBottle.gltf", options );
    REQUIRE( cooked );
    REQUIRE( seen.size() >= 4 );
    CHECK( seen.front().stage == cook::cook_stage::read );
    CHECK( seen.front().fraction == 0.0f );
    CHECK( seen.back().stage == cook::cook_stage::write );
    CHECK( seen.back().fraction == 1.0f );
    for( std::size_t i = 1; i < seen.size(); ++i )
    {
        CHECK( seen[ i ].fraction >= seen[ i - 1 ].fraction );
    }
    CHECK( std::ranges::any_of( seen, []( const cook::cook_progress& p ) { return p.stage == cook::cook_stage::build; } ) );

    // 2 回目は省略する: 読み込みの 0 と書き出しの 1 だけ
    seen.clear();
    REQUIRE( cook::cook_asset( test_assets / "models/water_bottle/WaterBottle.gltf", options ) );
    REQUIRE( seen.size() == 2 );
    CHECK( seen[ 0 ].fraction == 0.0f );
    CHECK( seen[ 1 ].fraction == 1.0f );
}

TEST_CASE( "スキンとアニメーション: Fox を変換し、スケルトンと 3 つのクリップがサブアセットになる。初期のポーズはバインドポーズに一致する" )
{
    const test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path source = test_assets / "models/fox/Fox.gltf";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );

    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );
    const asset::asset_entry* mesh_entry = database->find_by_source( "models/fox/Fox.gltf" );   // モデルは 1 つのメッシュ
    const asset::asset_entry* skeleton_entry = database->find_by_source( "models/fox/Fox.gltf#skeleton" );
    REQUIRE( mesh_entry != nullptr );
    REQUIRE( skeleton_entry != nullptr );
    CHECK( skeleton_entry->type == "skeleton" );

    // メッシュ: 頂点ごとのスキン(重みの合計 65535、ジョイントは範囲内)とスケルトンの GUID
    const std::vector<std::byte> mesh_bytes = read_file( mesh_entry->path );
    const auto mesh = asset::mesh_file_view::open( mesh_bytes );
    REQUIRE( mesh );
    check_mesh( *mesh, false );
    REQUIRE( mesh->skin_info().has_value() );
    CHECK( mesh->skin_info()->skeleton == skeleton_entry->id );
    CHECK( mesh->skin_info()->joint_count == 24 );
    REQUIRE( mesh->skin().size() == mesh->info().vertex_count );
    int bad_weights = 0, bad_joints = 0;
    for( const asset::mesh_format::skin_vertex& v : mesh->skin() )
    {
        u32 sum = 0;
        for( u32 i = 0; i < asset::mesh_format::skin_influences; ++i )
        {
            sum += v.weights[ i ];
            bad_joints += v.weights[ i ] != 0 && v.joints[ i ] >= 24;
            bad_weights += i > 0 && v.weights[ i ] > v.weights[ i - 1 ];   // 大きい順
        }
        bad_weights += sum != 65535;
    }
    CHECK( bad_weights == 0 );
    CHECK( bad_joints == 0 );

    // ジョイントごとの境界球: 重みが最も大きいジョイントの球に頂点が入る
    REQUIRE( mesh->joint_bounds().size() == 24 );
    int outside = 0, with_vertices = 0;
    for( std::size_t v = 0; v < mesh->skin().size(); ++v )
    {
        const asset::mesh_format::joint_bounds& b = mesh->joint_bounds()[ mesh->skin()[ v ].joints[ 0 ] ];
        const float* p = mesh->positions()[ v ];
        const float d[ 3 ] = { p[ 0 ] - b.center[ 0 ], p[ 1 ] - b.center[ 1 ], p[ 2 ] - b.center[ 2 ] };
        outside += b.radius < 0.0f || length( d ) > b.radius + 1e-5f;
    }
    for( const asset::mesh_format::joint_bounds& b : mesh->joint_bounds() )
    {
        with_vertices += b.radius >= 0.0f;
    }
    CHECK( outside == 0 );
    CHECK( with_vertices > 10 );
    CHECK( mesh->info().mesh_bounds.radius > 0.3f );   // scale = 0.01 でメートルになる(狐の大きさ)
    CHECK( mesh->info().mesh_bounds.radius < 3.0f );

    // スケルトン: ジョイント 24 + 先祖のノード 1、初期のポーズ × バインドポーズの逆行列 ≈ 単位行列
    auto skeleton = anim::skeleton::load( read_file( skeleton_entry->path ), skeleton_entry->id );
    REQUIRE( skeleton );
    CHECK( skeleton->joint_count() == 25 );
    CHECK( skeleton->skin_joint_count() == 24 );
    CHECK( skeleton->find_joint( "b_Hip_01" ) >= 0 );
    std::vector<glm::mat4> model( skeleton->joint_count() );
    std::vector<glm::mat4> skin( skeleton->skin_joint_count() );
    anim::local_to_model( *skeleton, skeleton->rest, model );
    anim::skin_matrices( *skeleton, model, skin );
    float deviation = 0.0f;
    for( const glm::mat4& m : skin )
    {
        for( int c = 0; c < 4; ++c )
        {
            for( int r = 0; r < 4; ++r )
            {
                deviation = std::max( deviation, std::abs( m[ c ][ r ] - ( c == r ? 1.0f : 0.0f ) ) );
            }
        }
    }
    CHECK( deviation < 1e-3f );

    // クリップ: 3 つ、同じスケルトンを指し、30 Hz に並べ直してある。変わらないトラックは定数
    for( const char* name : { "Survey", "Walk", "Run" } )
    {
        CAPTURE( name );
        const asset::asset_entry* entry = database->find_by_source( std::string( "models/fox/Fox.gltf#animation/" ) + name );
        REQUIRE( entry != nullptr );
        CHECK( entry->type == "animation" );
        auto clip = anim::clip::load( read_file( entry->path ), entry->id );
        REQUIRE( clip );
        CHECK( clip->skeleton_id == skeleton_entry->id );
        CHECK( clip->duration > 0.5f );
        CHECK( clip->frame_count == static_cast<u32>( std::ceil( clip->duration * 30.0f - 1e-3f ) ) + 1 );
        CHECK( clip->tracks.size() > 0 );
        CHECK( clip->frame_stride > 0 );

        // 回転を動かし、トランスフォームが初期のトランスフォームから変わる(最初と真ん中で違う)
        std::vector<anim::joint_transform> a = skeleton->rest;
        std::vector<anim::joint_transform> b = skeleton->rest;
        clip->sample( 0.0f, a );
        clip->sample( clip->duration * 0.5f, b );
        float change = 0.0f;
        for( std::size_t j = 0; j < a.size(); ++j )
        {
            change = std::max( change, 1.0f - std::abs( glm::dot( a[ j ].rotation, b[ j ].rotation ) ) );
            CHECK( glm::length( a[ j ].rotation ) == doctest::Approx( 1.0f ) );
        }
        CHECK( change > 1e-4f );
    }

    // 2 回目は変換を省略し、サブアセットもマニフェストに残る
    const cook::cook_summary second = cook::cook_assets( std::span( &source, 1 ), options );
    CHECK( second.skipped == 1 );
    CHECK( second.assets.size() == summary.assets.size() );
}

// ---------------------------------------------------------------------------
// 音

#include "ne/asset/sound_file.h"
#include "sound_builder.h"

namespace
{
    const std::filesystem::path test_data = NE_TEST_COOK_DATA;

    // 左チャンネルの符号の変わり目の数から求めた周波数
    double estimated_frequency( const cook::pcm_sound& sound )
    {
        u64 crossings = 0;
        for( u64 f = 1; f < sound.frame_count(); ++f )
        {
            const i16 a = sound.samples[ ( f - 1 ) * sound.channels ];
            const i16 b = sound.samples[ f * sound.channels ];
            crossings += ( a < 0 ) != ( b < 0 );
        }
        return static_cast<double>( crossings ) / 2.0 / ( static_cast<double>( sound.frame_count() ) / sound.sample_rate );
    }
}

TEST_CASE( "音: FLAC / OGG Vorbis / MP3 をデコードできる(440 Hz・0.25 秒の正弦波)" )
{
    struct expected
    {
        const char* file;
        u32 sample_rate;
        u32 channels;
    };
    for( const expected& e : { expected{ "tone.flac", 22050, 2 }, expected{ "tone.ogg", 44100, 1 }, expected{ "tone.mp3", 44100, 1 } } )
    {
        CAPTURE( e.file );
        const std::filesystem::path path = test_data / e.file;
        auto sound = cook::decode_sound( read_file( path ), path_to_utf8( path.extension() ) );
        REQUIRE( sound.has_value() );
        CHECK( sound->sample_rate == e.sample_rate );
        CHECK( sound->channels == e.channels );
        const double seconds = static_cast<double>( sound->frame_count() ) / sound->sample_rate;
        CHECK( seconds == doctest::Approx( 0.25 ).epsilon( 0.15 ) );   // MP3 は前後に無音が付く
        CHECK( estimated_frequency( sound.value() ) == doctest::Approx( 440.0 ).epsilon( 0.08 ) );
    }

    CHECK_FALSE( cook::decode_sound( read_file( test_data / "tone.ogg" ), ".wav" ).has_value() );   // 中身が違う
    CHECK_FALSE( cook::decode_sound( {}, ".aiff" ).has_value() );                                  // 対応していない
}

TEST_CASE( "音: サンプルの WAV を .nsound に変換し、マニフェストに sound として載る" )
{
    test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path source = test_assets / "sounds" / "elec_wood.wav";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "sound" );

    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "sounds/elec_wood.wav" );
    REQUIRE( entry != nullptr );
    CHECK( entry->type == "sound" );

    const std::vector<std::byte> bytes = read_file( entry->path );
    auto file = asset::sound_file_view::open( bytes );
    REQUIRE( file.has_value() );
    CHECK( file->asset_guid() == entry->id );
    CHECK( file->info().format == asset::sound_format::codec::pcm_s16 );
    CHECK( file->info().sample_rate == 22050 );
    CHECK( file->info().channels == 2 );
    CHECK( file->info().frame_count == 10543 );   // 約 0.48 秒
    CHECK( file->info().loop_start == 0 );
    CHECK( file->info().loop_end == 10543 );
    CHECK( file->samples().size() == 10543 * 2 );   // ステレオはフレームごとに左右が並ぶ

    // 2 回目は変換を省略する
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).skipped == 1 );
}

TEST_CASE( "音: stream=true の音は Ogg Vorbis で入れ、OGG のコメントのループの位置を読む。メタファイルの loop_start / loop_end が優先" )
{
    test::temp_folder sources;
    std::filesystem::create_directories( sources.path() / "music" );
    std::filesystem::copy_file( test_assets / "sounds" / "tone_loop.ogg", sources.path() / "music" / "tone_loop.ogg" );
    std::filesystem::copy_file( test_assets / "sounds" / "tone_loop.ogg.nmeta", sources.path() / "music" / "tone_loop.ogg.nmeta" );
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::filesystem::path source = sources.path() / "music" / "tone_loop.ogg";
    const std::filesystem::path meta_path = sources.path() / "music" / "tone_loop.ogg.nmeta";
    const std::vector<std::byte> original_meta = read_file( meta_path );
    const auto write_meta = [ & ]( std::string_view extra ) {
        std::ofstream meta( meta_path, std::ios::binary | std::ios::trunc );
        meta.write( reinterpret_cast<const char*>( original_meta.data() ), static_cast<std::streamsize>( original_meta.size() ) );
        meta << extra;
    };
    const auto cooked = [ & ]() {
        const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
        REQUIRE( summary.failed == 0 );
        auto database = asset::asset_database::load( output.path() );
        REQUIRE( database.has_value() );
        const asset::asset_entry* entry = database->find_by_source( "music/tone_loop.ogg" );
        REQUIRE( entry != nullptr );
        return read_file( entry->path );
    };

    std::vector<std::byte> bytes = cooked();
    auto file = asset::sound_file_view::open( bytes );
    REQUIRE( file.has_value() );
    CHECK( file->info().format == asset::sound_format::codec::vorbis );
    CHECK( file->info().sample_rate == 44100 );
    CHECK( file->info().channels == 2 );
    CHECK( file->info().frame_count == 88200 );
    CHECK( file->info().loop_start == 22050 );   // LOOPSTART
    CHECK( file->info().loop_end == 66150 );     // LOOPSTART + LOOPLENGTH
    CHECK( file->samples().empty() );
    CHECK( file->encoded().size() < 88200 * 4 / 4 );
    const auto decoded = cook::decode_sound( file->encoded(), ".ogg" );   // 入れたものはそのまま Ogg Vorbis として読める
    REQUIRE( decoded.has_value() );
    CHECK( estimated_frequency( decoded.value() ) == doctest::Approx( 440.0 ).epsilon( 0.03 ) );

    // メタファイルの値が優先(フレーム)
    write_meta( "loop_start = 1000\nloop_end = 50000\n" );
    bytes = cooked();
    file = asset::sound_file_view::open( bytes );
    REQUIRE( file.has_value() );
    CHECK( file->info().loop_start == 1000 );
    CHECK( file->info().loop_end == 50000 );

    // 範囲の外はエラー
    write_meta( "loop_end = 99999\n" );
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).failed == 1 );
}

// --- フォント ---
#include "ne/ui/font.h"

TEST_CASE( "フォント: サンプルの TTF を .nfont に変換し、メタファイルの太さで読める" )
{
    test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path source = test_assets / "fonts" / "NotoSansJP.ttf";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "font" );

    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "fonts/NotoSansJP.ttf" );
    REQUIRE( entry != nullptr );
    CHECK( entry->type == "font" );

    auto loaded = ui::font::load( read_file( entry->path ), entry->id );
    REQUIRE( loaded.has_value() );
    CHECK( loaded->id() == entry->id );
    CHECK( loaded->has_glyph( U'漢' ) );
    CHECK( loaded->metrics().units_per_em == 1000 );

    // 2 回目は変換を省略する
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).skipped == 1 );

    // フォントではないファイル
    test::temp_folder sources;
    const std::filesystem::path broken = sources.path() / "broken.ttf";
    std::ofstream( broken, std::ios::binary ) << "not a font file at all";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), { .source_root = sources.path(), .output_dir = output.path() } ).failed == 1 );
}

// --- スタイルシート ---
#include "ne/ui/style_sheet.h"

TEST_CASE( "スタイルシート: サンプルの .nss を変換し、マニフェストに style として載る。間違いがあれば失敗する" )
{
    test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path source = test_assets / "ui" / "inventory.nss";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "style" );

    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "ui/inventory.nss" );
    REQUIRE( entry != nullptr );
    ui::style_sheet sheet;
    CHECK( ui::parse_style_sheet( test::read_text( entry->path ), sheet, "inventory.nss" ).errors == 0 );
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).skipped == 1 );

    test::temp_folder sources;
    const std::filesystem::path broken = sources.path() / "broken.nss";
    std::ofstream( broken ) << ".a { nope: 1; }";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), { .source_root = sources.path(), .output_dir = output.path() } ).failed == 1 );
}

// --- 要素の木のファイル ---
#include "ne/ui/markup.h"

TEST_CASE( "UI のファイル: サンプルの .nui を変換し、マニフェストに ui として載る。間違いがあれば失敗する" )
{
    test::temp_folder output;
    const cook::cook_options options{ .source_root = test_assets, .output_dir = output.path() };
    const std::filesystem::path source = test_assets / "ui" / "inventory.nui";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "ui" );

    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "ui/inventory.nui" );
    REQUIRE( entry != nullptr );
    const ui::markup_parse_result parsed = ui::parse_markup( test::read_text( entry->path ), "inventory.nui" );
    CHECK( parsed.errors == 0 );
    CHECK( parsed.markup.has_template( "card" ) );
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).skipped == 1 );

    test::temp_folder sources;
    const std::filesystem::path broken = sources.path() / "broken.nui";
    std::ofstream( broken ) << "<box><text>閉じない";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), { .source_root = sources.path(), .output_dir = output.path() } ).failed == 1 );
}

TEST_CASE( "UI のファイル: <stylesheet src> の元のファイルが無ければ変換を失敗にする(実行時はアセットの一覧から名前で引く)" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    std::filesystem::create_directories( sources.path() / "ui" );
    const std::filesystem::path source = sources.path() / "ui" / "main.nui";
    std::ofstream( source ) << "<stylesheet src=\"../style/main.nss\"/><box/>";
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).failed == 1 );

    std::filesystem::create_directories( sources.path() / "style" );
    std::ofstream( sources.path() / "style" / "main.nss" ) << ".a { width: 1px; }";
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).failed == 0 );
}

// --- 入力の割り当て ---
TEST_CASE( "入力の割り当て: .ninput を変換し、マニフェストに input として載る。書き間違いがあれば失敗する" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::filesystem::path source = sources.path() / "game.ninput";
    std::ofstream( source ) << "jump key.space\nmove pad.left_stick\n";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "input" );

    const std::filesystem::path broken = sources.path() / "broken.ninput";
    std::ofstream( broken ) << "jump key.nope\n";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}

TEST_CASE( "マテリアル: .nmat を文字のままコピー、マニフェストに material として載る。書き間違いがあれば失敗する" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::filesystem::path source = sources.path() / "red.nmat";
    std::ofstream( source, std::ios::binary ) << "base_color = 1 0 0 1\nroughness = 0.3\n";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "material" );
    CHECK( read_file( output.path() / summary.assets[ 0 ].output_file ) == read_file( source ) );

    const std::filesystem::path broken = sources.path() / "broken.nmat";
    std::ofstream( broken, std::ios::binary ) << "roughness = shiny\n";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}

TEST_CASE( "テクスチャ: 画像を .ntex にする。用途はメタファイルの usage(既定 base_color = BC7 sRGB、normal = BC5、orm = BC7)。不正な usage は失敗" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path(), .force = true };
    static constexpr unsigned char png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd, 0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x13, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xc0, 0xf0, 0x1f, 0x8c, 0x18, 0xfe, 0x33, 0x00, 0x00, 0x1d, 0xf0, 0x03, 0xfd, 0xa6, 0x89, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };   // 2×2(赤・緑)
    const std::filesystem::path source = sources.path() / "wall.png";
    std::ofstream( source, std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
    const auto format_of = [ & ]( std::string_view usage ) -> std::optional<asset::texture_format::pixel_format> {
        if( !usage.empty() )
        {
            const auto meta = asset::meta_file::load( asset::meta_path_for( source ) );
            REQUIRE( meta );
            asset::meta_file changed = meta.value();
            changed.set( "usage", usage );
            std::ofstream( asset::meta_path_for( source ), std::ios::binary ) << changed.serialize();
        }
        const auto cooked = cook::cook_asset( source, options );
        if( !cooked )
        {
            return std::nullopt;
        }
        CHECK( cooked->type == "texture" );
        CHECK( cooked->output_file.ends_with( ".ntex" ) );
        const std::vector<std::byte> bytes = read_file( output.path() / cooked->output_file );
        const auto view = asset::texture_file_view::open( bytes );
        REQUIRE( view );
        CHECK( view->header().asset_guid == cooked->id );
        return view->header().format;
    };
    CHECK( format_of( "" ) == asset::texture_format::pixel_format::bc7_srgb );   // メタファイルを作り、usage = base_color
    CHECK( format_of( "normal" ) == asset::texture_format::pixel_format::bc5 );
    CHECK( format_of( "orm" ) == asset::texture_format::pixel_format::bc7 );
    CHECK( format_of( "emissive" ) == asset::texture_format::pixel_format::bc7_srgb );
    CHECK_FALSE( format_of( "glossy" ) );

    const std::filesystem::path broken = sources.path() / "broken.jpg";
    std::ofstream( broken, std::ios::binary ) << "not an image";
    CHECK_FALSE( cook::cook_asset( broken, options ) );
}

TEST_CASE( "テクスチャ: cook_assets() は .gltf が使う画像も単体のテクスチャにする(取り込んだモデルの Textures/ の画像)" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    static constexpr unsigned char png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd, 0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x13, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xc0, 0xf0, 0x1f, 0x8c, 0x18, 0xfe, 0x33, 0x00, 0x00, 0x1d, 0xf0, 0x03, 0xfd, 0xa6, 0x89, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };
    const std::string gltf_text = R"({ "asset": { "version": "2.0" }, "images": [ { "uri": "used.png" } ] })";
    std::ofstream( sources.path() / "box.gltf", std::ios::binary ) << gltf_text;
    for( const char* name : { "used.png", "alone.png" } )
    {
        std::ofstream( sources.path() / name, std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
    }
    const std::filesystem::path list[] = { sources.path() / "used.png", sources.path() / "alone.png" };   // .gltf は変換しない(形が無い)
    const std::filesystem::path with_gltf[] = { sources.path() / "box.gltf", sources.path() / "used.png", sources.path() / "alone.png" };
    CHECK( cook::cook_assets( list, options ).assets.size() == 2 );
    const cook::cook_summary summary = cook::cook_assets( with_gltf, options );
    bool used = false;
    bool alone = false;
    for( const cook::cooked_asset& a : summary.assets )
    {
        used = used || a.source == "used.png";
        alone = alone || a.source == "alone.png";
    }
    CHECK( used );
    CHECK( alone );
}

// --- シーン ---
#include "ne/scene/scene_file.h"

TEST_CASE( "シーン: .nscene を変換し、マニフェストに scene として載る。形の間違い(無い親など)があれば失敗する" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::filesystem::path source = sources.path() / "crate.nscene";
    std::ofstream( source ) << R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 0, "components": { "transform": {} } },
        { "id": 1, "parent": 0, "components": { "future": {} } } ] })";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "scene" );

    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "crate.nscene" );
    REQUIRE( entry != nullptr );
    const std::string text = test::read_text( entry->path );
    const auto document = scene::scene_document::parse( text );
    REQUIRE( document );
    CHECK( document->entity_count() == 2 );
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).skipped == 1 );

    const std::filesystem::path broken = sources.path() / "broken.nscene";
    std::ofstream( broken ) << R"({ "format": "ne.scene", "version": 1, "entities": [ { "id": 0, "parent": 5 } ] })";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}

TEST_CASE( "レンダーパイプライン: .nrp を文字のままコピー、マニフェストに render_pipeline として載る。書き方の間違いは失敗する" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::filesystem::path source = sources.path() / "game.nrp";
    const std::string text = "opaque opaque ne.gbuffer\noutput tonemap ne.tonemap mode=neutral\n";
    std::ofstream( source, std::ios::binary ) << text;
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "render_pipeline" );
    auto database = asset::asset_database::load( output.path() );
    REQUIRE( database.has_value() );
    const asset::asset_entry* entry = database->find_by_source( "game.nrp" );
    REQUIRE( entry != nullptr );
    CHECK( test::read_text( entry->path ) == text );

    const std::filesystem::path broken = sources.path() / "broken.nrp";
    std::ofstream( broken ) << "nowhere x ne.x\n";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}

TEST_CASE( "ブレンドシェイプ: ターゲットの名前・既定の重み・疎な差分。差分の違う頂点は統合せず、weights のアニメーションはスケルトンの無いクリップ" )
{
    // morph_quad.gltf: 6 頂点(v4 は v3、v5 は v1 と同じ位置)、ターゲット up(v0、v1、v5 を +Y へ 1)と push(v2、v4 を +Z へ 0.5)、
    // 既定の重み [ 0, 0.5 ]、ノードの移動 (1, 0, 0)(メッシュに焼き込む)、アニメーション wave(up を 0 → 1、push は 0.5 のまま)
    const test::temp_folder output;
    const cook::cook_options options{ .source_root = test_data, .output_dir = output.path() };
    const std::filesystem::path source = test_data / "morph_quad.gltf";
    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );

    const asset::asset_entry* mesh_entry = model_mesh( database.value(), "morph_quad.gltf" );
    const std::vector<std::byte> bytes = read_file( mesh_entry->path );
    const auto mesh = asset::mesh_file_view::open( bytes );
    REQUIRE( mesh );
    CHECK( mesh->info().vertex_count == 5 );   // v5 は v1 と差分まで同じなので統合、v4 は v3 と差分が違うので残る
    REQUIRE( mesh->morph_info().has_value() );
    REQUIRE( mesh->morph_targets().size() == 2 );
    CHECK( mesh->morph_name( mesh->morph_targets()[ 0 ] ) == "quad.up" );
    CHECK( mesh->morph_name( mesh->morph_targets()[ 1 ] ) == "quad.push" );
    CHECK( mesh->morph_targets()[ 1 ].default_weight == doctest::Approx( 0.5f ) );
    CHECK( mesh->morph_targets()[ 0 ].max_displacement == doctest::Approx( 1.0f ) );
    CHECK( mesh->morph_targets()[ 1 ].max_displacement == doctest::Approx( 0.5f ) );
    CHECK( mesh->morph_deltas().size() == 4 );   // (v0, up)、(v1, up)、(v2, push)、(v4, push)

    // 既定の重みを焼き込んだ位置: push を 0.5 倍した分だけ +Z。差分は頂点の並べ替えに付いていく
    int pushed = 0, lifted = 0;
    for( u32 v = 0; v < mesh->info().vertex_count; ++v )
    {
        const float* p = mesh->positions()[ v ];
        CHECK( p[ 0 ] >= 1.0f - 1e-6f );   // ノードの移動(+X 1)を焼き込む
        CHECK( p[ 0 ] <= 2.0f + 1e-6f );
        bool has_up = false, has_push = false;
        for( u32 d = mesh->morph_ranges()[ v ]; d < mesh->morph_ranges()[ v + 1 ]; ++d )
        {
            const asset::mesh_format::morph_delta& delta = mesh->morph_deltas()[ d ];
            has_up = has_up || ( delta.target == 0 && delta.position[ 1 ] == doctest::Approx( 1.0f ) );
            has_push = has_push || ( delta.target == 1 && delta.position[ 2 ] == doctest::Approx( 0.5f ) );
        }
        if( has_push )
        {
            CHECK( p[ 2 ] == doctest::Approx( 1.25f ) );
            ++pushed;
        }
        else
        {
            CHECK( ( p[ 2 ] == doctest::Approx( 0.0f ) || p[ 2 ] == doctest::Approx( 1.0f ) ) );
        }
        lifted += has_up;
    }
    CHECK( pushed == 2 );
    CHECK( lifted == 2 );

    const asset::asset_entry* clip_entry = database->find_by_source( "morph_quad.gltf#animation/wave" );
    REQUIRE( clip_entry != nullptr );
    auto clip = anim::clip::load( read_file( clip_entry->path ), clip_entry->id );
    REQUIRE( clip );
    CHECK_FALSE( clip->skeleton_id.valid() );
    CHECK( clip->morph_count == 2 );
    std::vector<std::optional<float>> weights( 2 );
    clip->sample( 0.25f, {}, weights );
    CHECK( weights[ 0 ].value_or( -1.0f ) == doctest::Approx( 0.25f ) );
    CHECK( weights[ 1 ].value_or( -1.0f ) == doctest::Approx( 0.5f ) );
    CHECK( database->find_by_source( "morph_quad.gltf#skeleton" ) == nullptr );
}

// --- DDGI ---
#include "ne/asset/ddgi_file.h"

#include <array>

TEST_CASE( "DDGI: 元ファイルをインデックスとブリックごとの子アセットに分け、GUID をメタファイルから決める。壊れたファイルは失敗する" )
{
    namespace dgf = asset::ddgi_format;
    test::temp_folder output;

    // ブリックのある元ファイル: ブリックごとに子アセット(.nddgibrick)
    test::temp_folder sources;
    dgf::volume_info info = {};
    info.counts[ 0 ] = 8;
    info.counts[ 1 ] = info.counts[ 2 ] = 1;
    info.size[ 0 ] = 8.0f;
    info.size[ 1 ] = info.size[ 2 ] = 1.0f;
    info.world[ 0 ] = info.world[ 5 ] = info.world[ 10 ] = info.world[ 15 ] = 1.0f;
    std::array<dgf::brick_entry, 2> entries = {};
    entries[ 0 ].index = 0;
    entries[ 1 ].index = 1;
    entries[ 1 ].flags = dgf::brick_ambient;
    entries[ 1 ].ambient[ 2 ][ 1 ] = 0x3C00;   // +Y の g = 1
    std::vector<std::byte> probes0( dgf::brick_bytes, std::byte{ 1 } );
    std::vector<std::byte> probes1( dgf::brick_bytes, std::byte{ 2 } );
    const std::array statics = { dgf::static_signature{ { 1, 2, 3 }, 4, 5 } };
    const std::array contents = { asset::ddgi_brick_contents{ .index = 0, .probes = probes0, .statics = statics },
                                  asset::ddgi_brick_contents{ .index = 1, .probes = probes1 } };
    const std::filesystem::path baked = sources.path() / "baked.nddgi";
    {
        const std::vector<std::byte> file = asset::write_ddgi_file( { .info = info, .bricks = entries, .contents = contents, .inline_bricks = true }, guid{} );
        std::ofstream( baked, std::ios::binary ).write( reinterpret_cast<const char*>( file.data() ), static_cast<std::streamsize>( file.size() ) );
    }
    const cook::cook_options baked_options{ .source_root = sources.path(), .output_dir = output.path() };
    const cook::cook_summary split = cook::cook_assets( std::span( &baked, 1 ), baked_options );
    REQUIRE( split.failed == 0 );
    REQUIRE( split.assets.size() == 3 );
    CHECK( split.assets[ 1 ].type == "ddgi_brick" );
    CHECK( split.assets[ 2 ].source == "baked.nddgi#brick1" );
    auto split_database = asset::asset_database::load( output.path() );
    REQUIRE( split_database.has_value() );
    const asset::asset_entry* index_entry = split_database->find_by_source( "baked.nddgi" );
    REQUIRE( index_entry != nullptr );
    const std::vector<std::byte> index_bytes = read_file( index_entry->path );
    auto index = asset::ddgi_file_view::open( index_bytes );
    REQUIRE( index );
    CHECK( index->asset_guid() == index_entry->id );   // GUID はメタファイル(初めての変換で作る)
    CHECK_FALSE( index->is_inline() );
    REQUIRE( index->bricks().size() == 2 );
    CHECK( index->bricks()[ 1 ].brick == split.assets[ 2 ].id );
    CHECK( index->bricks()[ 1 ].ambient[ 2 ][ 1 ] == 0x3C00 );
    const asset::asset_entry* brick_entry = split_database->find( index->bricks()[ 0 ].brick );
    REQUIRE( brick_entry != nullptr );
    const std::vector<std::byte> brick_bytes = read_file( brick_entry->path );
    auto brick = asset::ddgi_brick_view::open( brick_bytes );
    REQUIRE( brick );
    CHECK( brick->asset_guid() == brick_entry->id );
    CHECK( brick->info().index == 0 );
    CHECK( brick->probes()[ 0 ] == std::byte{ 1 } );
    CHECK( brick->statics().size() == 1 );
    // 変わらなければ省き、子アセットも一覧に残す
    const cook::cook_summary again = cook::cook_assets( std::span( &baked, 1 ), baked_options );
    CHECK( again.skipped == 1 );
    CHECK( again.assets.size() == 3 );

    const std::filesystem::path broken = sources.path() / "broken.nddgi";
    std::ofstream( broken, std::ios::binary ) << "NELP";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), baked_options ).failed == 1 );
}

TEST_CASE( "glTF のマテリアルの拡張: KHR_materials_unlit・sheen・clearcoat を、取り込みが書く .nmat のシェーディングモデルにする(1 つだけ。unlit → sheen → clearcoat の順)" )
{
    const std::string base = test::read_text( test_data / "morph_quad.gltf" );
    const auto with_material = [ & ]( std::string_view material ) {
        std::string text = base;
        const std::size_t indices = text.find( "\"indices\": 3" );
        REQUIRE( indices != std::string::npos );
        text.insert( indices, "\"material\": 0, " );
        const std::size_t asset_index = text.find( "\"asset\": {" );
        REQUIRE( asset_index != std::string::npos );
        text.insert( asset_index, std::format( "\"materials\": [ {} ], ", material ) );
        return text;
    };
    struct expected
    {
        const char* name;
        std::string material;
        asset::material_format::shading_model model;
        float color0;
        float value0;
        float value1;
    };
    const expected cases[] = {
        { "unlit", R"({ "extensions": { "KHR_materials_unlit": {} } })", asset::material_format::shading_model::unlit, 0.0f, 0.0f, 0.0f },
        { "sheen", R"({ "extensions": { "KHR_materials_sheen": { "sheenColorFactor": [ 0.5, 0.25, 1 ], "sheenRoughnessFactor": 0.75 },
                                        "KHR_materials_clearcoat": { "clearcoatFactor": 1 } } })",
          asset::material_format::shading_model::sheen, 0.5f, 0.75f, 0.0f },
        { "clearcoat", R"({ "extensions": { "KHR_materials_clearcoat": { "clearcoatFactor": 0.8, "clearcoatRoughnessFactor": 0.2 } } })",
          asset::material_format::shading_model::clearcoat, 0.0f, 0.8f, 0.2f },
        { "plain", R"({ "pbrMetallicRoughness": { "roughnessFactor": 0.3 } })", asset::material_format::shading_model::default_lit, 0.0f, 0.0f, 0.0f },
    };
    for( const expected& c : cases )
    {
        CAPTURE( c.name );
        const test::temp_folder sources;
        std::ofstream( sources.path() / std::format( "{}.gltf", c.name ), std::ios::binary ) << with_material( c.material );
        REQUIRE( cook::update_model_folder( sources.path(), std::format( "{}.gltf", c.name ) ) );
        const std::vector<std::byte> bytes = read_file( sources.path() / "Materials" / "material_0.nmat" );
        const auto parsed = asset::parse_material( std::string_view( reinterpret_cast<const char*>( bytes.data() ), bytes.size() ) );
        REQUIRE( parsed );
        const asset::material_format::material& m = parsed.value();
        CHECK( m.model == c.model );
        CHECK( m.model_color[ 0 ] == doctest::Approx( c.color0 ) );
        CHECK( m.model_values[ 0 ] == doctest::Approx( c.value0 ) );
        CHECK( m.model_values[ 1 ] == doctest::Approx( c.value1 ) );
    }
}

TEST_CASE( "UI の文字の表: .ntxt を文字のままコピー、マニフェストに strings として載る(書き間違いの行はログだけ)" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    std::filesystem::create_directories( sources.path() / "strings" );
    const std::filesystem::path source = sources.path() / "strings" / "ja.ntxt";
    std::ofstream( source ) << "menu.start = はじめる\nbroken\nmenu.hello = こんにちは {name\n";
    std::vector<std::string> warnings;
    const cook::cook_summary summary = [ & ] {
        const log_subscription listen( [ & ]( log_level, std::string_view m ) { warnings.emplace_back( m ); } );
        return cook::cook_assets( std::span( &source, 1 ), options );
    }();
    CHECK( std::ranges::any_of( warnings, []( const std::string& w ) { return w.find( "menu.hello: 閉じていない {" ) != std::string::npos; } ) );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "strings" );
    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );
    CHECK( database->find_by_source( "strings/ja.ntxt" ) != nullptr );
}

TEST_CASE( "NavMesh: .nnav をそのままコピー、マニフェストに navmesh として載る。読めないファイルは失敗" )
{
    test::temp_folder sources;
    test::temp_folder output;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };

    nav::build_input input;
    input.vertices = { { -5.0f, 0.0f, -5.0f }, { 5.0f, 0.0f, -5.0f }, { 5.0f, 0.0f, 5.0f }, { -5.0f, 0.0f, 5.0f } };
    input.indices = { 0, 2, 1, 0, 3, 2 };
    const std::vector<std::byte> file = nav::build_nav_mesh( input, {}, {} ).value().write();
    const std::filesystem::path source = sources.path() / "level.nnav";
    std::ofstream( source, std::ios::binary ).write( reinterpret_cast<const char*>( file.data() ), static_cast<std::streamsize>( file.size() ) );

    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( summary.assets.size() == 1 );
    CHECK( summary.assets[ 0 ].type == "navmesh" );
    CHECK( read_file( output.path() / summary.assets[ 0 ].output_file ) == file );

    const std::filesystem::path broken = sources.path() / "broken.nnav";
    std::ofstream( broken, std::ios::binary ) << "NENV but not really";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}

TEST_CASE( "ライトマップの UV: メタファイルの lightmap_uv。source は glTF の TEXCOORD_1 を読み、auto は作る。書き間違いは失敗" )
{
    std::string gltf_text = test::read_text( test_assets / "models" / "cube.gltf" );
    const std::size_t uv = gltf_text.find( "\"TEXCOORD_0\": 2" );
    REQUIRE( uv != std::string::npos );
    gltf_text.insert( uv, "\"TEXCOORD_1\": 2, " );   // 2 つ目の UV は 1 つ目と同じ

    const test::temp_folder sources;
    const test::temp_folder output;
    const std::filesystem::path source = sources.path() / "cube.gltf";
    std::ofstream( source, std::ios::binary ) << gltf_text;
    REQUIRE( cook::update_model_folder( sources.path(), "cube.gltf" ) );   // 取り込みと同じく、メタファイルとマテリアルを作る
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const auto cook_with = [ & ]( std::string_view setting ) -> std::optional<std::vector<std::byte>> {
        auto meta = asset::meta_file::load( asset::meta_path_for( source ) );
        REQUIRE( meta );
        meta->set( "lightmap_uv", setting );
        std::ofstream( asset::meta_path_for( source ), std::ios::binary | std::ios::trunc ) << meta->serialize();
        if( cook::cook_assets( std::span( &source, 1 ), options ).failed != 0 )
        {
            return std::nullopt;
        }
        const auto database = asset::asset_database::load( output.path() );
        REQUIRE( database );
        return read_file( model_mesh( database.value(), "cube.gltf" )->path );
    };

    const auto plain = cook_with( "none" );
    REQUIRE( plain );
    const auto plain_mesh = asset::mesh_file_view::open( plain.value() );
    REQUIRE( plain_mesh );
    CHECK_FALSE( plain_mesh->lightmap_info().has_value() );

    const auto from_source = cook_with( "source" );
    REQUIRE( from_source );
    const auto source_mesh = asset::mesh_file_view::open( from_source.value() );
    REQUIRE( source_mesh );
    REQUIRE( source_mesh->lightmap_uvs().size() == source_mesh->info().vertex_count );
    for( u32 v = 0; v < source_mesh->info().vertex_count; ++v )
    {
        CHECK( source_mesh->lightmap_uvs()[ v ][ 0 ] == source_mesh->attributes()[ v ].uv[ 0 ] );
        CHECK( source_mesh->lightmap_uvs()[ v ][ 1 ] == source_mesh->attributes()[ v ].uv[ 1 ] );
    }

    const auto automatic = cook_with( "auto" );
    REQUIRE( automatic );
    const auto auto_mesh = asset::mesh_file_view::open( automatic.value() );
    REQUIRE( auto_mesh );
    REQUIRE( auto_mesh->lightmap_info().has_value() );
    CHECK( auto_mesh->lightmap_info()->surface_area > 0.0f );
    check_mesh( auto_mesh.value(), true );

    CHECK_FALSE( cook_with( "uv2" ) );
}

TEST_CASE( "照度のボリューム: 元ファイル(.nirvol)は中身をそのまま、GUID をマニフェストのものにして書く。マニフェストに irradiance_volume として載る" )
{
    namespace ivf = asset::irradiance_volume_format;
    const test::temp_folder sources;
    const test::temp_folder output;
    const std::filesystem::path source = sources.path() / "level_irradiance0.nirvol";
    ivf::volume_info info = {};
    info.size[ 0 ] = info.size[ 1 ] = info.size[ 2 ] = 4.0f;
    info.levels = 1;
    info.world[ 0 ] = info.world[ 5 ] = info.world[ 10 ] = info.world[ 15 ] = 1.0f;
    info.coarse_spacing = 1.0f;
    info.top_counts[ 0 ] = info.top_counts[ 1 ] = info.top_counts[ 2 ] = 1;
    info.brick_count = 1;
    const std::vector<u32> top = { 0 };
    const ivf::brick_info brick{ .level = 0, .coord = { 0, 0, 0 } };
    std::vector<ivf::probe> probes( ivf::brick_probe_count, ivf::probe{} );
    probes[ 7 ].values[ 0 ] = 0x3c00;   // half の 1
    const std::vector<std::byte> raw =
        asset::write_irradiance_volume_file( { .info = info, .top = top, .nodes = {}, .bricks = std::span( &brick, 1 ), .probes = probes }, guid{ 4, 4 } );
    std::ofstream( source, std::ios::binary ).write( reinterpret_cast<const char*>( raw.data() ), static_cast<std::streamsize>( raw.size() ) );
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    REQUIRE( cook::cook_assets( std::span( &source, 1 ), options ).failed == 0 );
    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );
    const asset::asset_entry* entry = database->find_by_source( "level_irradiance0.nirvol" );
    REQUIRE( entry != nullptr );
    CHECK( entry->type == "irradiance_volume" );
    const std::vector<std::byte> bytes = read_file( entry->path );
    const auto cooked = asset::irradiance_volume_file_view::open( bytes );
    REQUIRE( cooked );
    CHECK( cooked->asset_guid() == entry->id );
    CHECK( cooked->contents().probes[ 7 ].values[ 0 ] == 0x3c00 );
}

TEST_CASE( "ライトマップ: 元ファイル(.nlmap。向きは RGBA8)の向きを BC7 にし、色はそのまま。マニフェストに lightmaps として載る" )
{
    namespace lmf = asset::lightmap_format;
    const test::temp_folder sources;
    const test::temp_folder output;
    const std::filesystem::path source = sources.path() / "level.nlmap";
    const std::vector<std::byte> raw = test::make_lightmap_file( guid{ 9, 9 }, 2, 8, false );
    std::ofstream( source, std::ios::binary ).write( reinterpret_cast<const char*>( raw.data() ), static_cast<std::streamsize>( raw.size() ) );
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    REQUIRE( cook::cook_assets( std::span( &source, 1 ), options ).failed == 0 );
    const auto database = asset::asset_database::load( output.path() );
    REQUIRE( database );
    const asset::asset_entry* entry = database->find_by_source( "level.nlmap" );
    REQUIRE( entry != nullptr );
    CHECK( entry->type == "lightmaps" );
    const std::vector<std::byte> bytes = read_file( entry->path );
    const auto cooked = asset::lightmap_file_view::open( bytes );
    REQUIRE( cooked );
    CHECK( cooked->asset_guid() == entry->id );
    CHECK( cooked->info().direction == lmf::direction_encoding::bc7 );
    CHECK( cooked->info().page_count == 2 );
    const auto original = asset::lightmap_file_view::open( raw );
    REQUIRE( original );
    for( u32 page = 0; page < 2; ++page )
    {
        CHECK( std::ranges::equal( cooked->color( page ), original->color( page ) ) );
        CHECK( cooked->direction( page ).size() == 8u * 8u );   // BC7
    }

    const std::filesystem::path broken = sources.path() / "broken.nlmap";
    std::ofstream( broken, std::ios::binary ) << "NELM";
    CHECK( cook::cook_assets( std::span( &broken, 1 ), options ).failed == 1 );
}
