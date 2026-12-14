// asset_cooker(エディタの中でアセットを変換する)

#include "editor/asset_cooker.h"
#include "editor/asset_operations.h"
#include "editor/new_asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/environment_format.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/radiance_hdr.h"
#include "ne/cook/environment_baker.h"
#include "ne/core/log.h"
#include "ne/editor/editor_texts.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    const editor::new_asset_kind& kind( std::string_view id )
    {
        for( const editor::new_asset_kind& k : editor::new_asset_kinds() )
        {
            if( k.id == id )
            {
                return k;
            }
        }
        FAIL( "知らない種類" );
        return editor::new_asset_kinds()[ 0 ];
    }

    // 元ファイルの置き場と、空のマニフェストの変換済みのフォルダ
    struct fixture
    {
        temp_folder project;
        std::filesystem::path root = project.path() / "assets";
        std::filesystem::path cooked = project.path() / "cooked";
        editor::text_catalog texts;
        asset::asset_database database;
        std::atomic<int> finished = 0;
        mutable std::mutex mutex;   // ログは変換のスレッドからも来る
        std::vector<std::pair<log_level, std::string>> logs;
        log_subscription subscription{ [ this ]( log_level level, std::string_view text ) {
            const std::scoped_lock lock( mutex );
            logs.emplace_back( level, std::string( text ) );
        } };

        fixture()
        {
            editor::add_editor_texts( texts );
            std::filesystem::create_directories( root );
            std::filesystem::create_directories( cooked );
            std::ofstream( cooked / asset::manifest_file_name, std::ios::binary ) << "# empty\n";
            database = asset::asset_database::load( cooked ).value();
        }

        bool logged( log_level level, const std::string& text ) const
        {
            const std::scoped_lock lock( mutex );
            return std::ranges::find( logs, std::pair( level, text ) ) != logs.end();
        }

        bool warned_starting( const std::string& prefix ) const
        {
            const std::scoped_lock lock( mutex );
            return std::ranges::any_of( logs, [ & ]( const auto& l ) { return l.first == log_level::warning && l.second.starts_with( prefix ); } );
        }
    };
}

TEST_CASE( "asset_cooker: 積んだものを変換し、データベースに足してマニフェストを書き直す。poll() で項目を返し、ログに出す" )
{
    fixture f;
    REQUIRE( editor::create_new_asset( f.root, "style", kind( "style" ) ) );
    REQUIRE( editor::create_new_asset( f.root, "", kind( "input" ) ) );
    editor::asset_cooker cooker( f.root, f.database, f.texts, [ &f ] { ++f.finished; } );

    cooker.request( "style/new_style.nss" );
    cooker.request( "style/new_style.nss" );   // 重ねて積まない
    cooker.request( "missing.nss" );
    cooker.wait_idle();
    CHECK_FALSE( cooker.busy() );
    CHECK( f.finished >= 2 );   // 終わるたびと、％ が変わるたびに起こす

    const editor::cook_results results = cooker.poll();
    const std::vector<asset::asset_entry>& cooked = results.cooked;
    REQUIRE( cooked.size() == 1 );
    CHECK( cooked[ 0 ].source == "style/new_style.nss" );
    CHECK( cooked[ 0 ].type == "style" );
    CHECK( std::filesystem::exists( cooked[ 0 ].path ) );
    CHECK( cooked[ 0 ].path.parent_path() == f.cooked );
    const asset::asset_entry* found = f.database.find_by_source( "style/new_style.nss" );
    REQUIRE( found != nullptr );
    CHECK( found->id == cooked[ 0 ].id );
    CHECK( f.logged( log_level::info, f.texts.format( "assets.log_cooked", "style/new_style.nss" ) ) );
    CHECK( f.warned_starting( f.texts.format( "assets.error_cook", "" ) ) );
    REQUIRE( results.failed.size() == 1 );   // 変換できなかったもの(タブへ配る)
    CHECK( results.failed[ 0 ].source == "missing.nss" );
    CHECK_FALSE( results.failed[ 0 ].id.valid() );   // メタファイルも無い
    CHECK_FALSE( results.failed[ 0 ].message.empty() );
    const editor::cook_results again = cooker.poll();
    CHECK( again.cooked.empty() );
    CHECK( again.failed.empty() );

    // マニフェストを書き直した(次に起動したときにもある)
    const auto reloaded = asset::asset_database::load( f.cooked );
    REQUIRE( reloaded );
    CHECK( reloaded.value().find( cooked[ 0 ].id ) != nullptr );

    // 起動したとき: データベースに無い元ファイル(new_input.ninput)だけを積む(置き場をたどるのも変換のスレッド)
    cooker.request_missing();
    cooker.wait_idle();
    const std::vector<asset::asset_entry> missing = cooker.poll().cooked;
    REQUIRE( missing.size() == 1 );
    CHECK( missing[ 0 ].source == "new_input.ninput" );
    cooker.request_missing();   // もう無い
    cooker.wait_idle();
    CHECK( cooker.poll().cooked.empty() );
}

TEST_CASE( "asset_cooker: status() はまとまりの中で終わった数・全体の数・段階・全体の進み具合。全部終わったら 0 に戻る" )
{
    fixture f;
    REQUIRE( editor::create_new_asset( f.root, "", kind( "style" ) ) );
    REQUIRE( editor::create_new_asset( f.root, "", kind( "input" ) ) );
    std::mutex mutex;
    std::vector<editor::cook_status> seen;
    editor::asset_cooker* self = nullptr;
    editor::asset_cooker cooker( f.root, f.database, f.texts, [ & ] {
        const std::scoped_lock lock( mutex );
        seen.push_back( self->status() );   // 起こされたとき(変換のスレッド。ロックは持っていない)
    } );
    self = &cooker;
    {
        const std::scoped_lock lock( mutex );   // 積み終わるまで変換のスレッドの知らせを待たせる
        cooker.request( "new_style.nss" );
        cooker.request( "new_input.ninput" );
        const editor::cook_status queued = cooker.status();
        CHECK( queued.total == 2 );
        CHECK( queued.active() );
    }
    cooker.wait_idle();
    const std::scoped_lock lock( mutex );
    REQUIRE( seen.size() >= 3 );
    float previous = 0.0f;
    bool described = false;
    for( std::size_t i = 0; i + 1 < seen.size(); ++i )   // 最後は終わった後
    {
        CAPTURE( i );
        CHECK( seen[ i ].total == 2 );
        CHECK( seen[ i ].fraction >= previous );
        CHECK( seen[ i ].fraction <= 1.0f );
        previous = seen[ i ].fraction;
        if( seen[ i ].done == 0 && !seen[ i ].step.empty() )
        {
            CHECK( cooker.describe( seen[ i ] ) ==
                   f.texts.format( "cook.status", 1, 2, "new_style.nss", seen[ i ].step, static_cast<int>( seen[ i ].fraction * 100.0f ) ) );
            described = true;
        }
    }
    CHECK( described );
    CHECK_FALSE( seen.back().active() );
    CHECK( cooker.describe( seen.back() ).empty() );
    CHECK_FALSE( cooker.status().active() );
}

TEST_CASE( "asset_cooker: ベイクのウィジェットがあれば環境もベイクして変換する(ウィジェットは初めての環境のときに変換のスレッドで 1 度だけ作る)" )
{
    // 決まった中身を返すベイクの偽物
    class stub_baker final : public cook::environment_baker
    {
    public:
        u64 version() override { return 1; }
        result<cook::baked_environment> bake( const cook::panorama_image&, const cook::environment_bake_settings& settings ) override
        {
            cook::baked_environment out{ .face_size = settings.face_size, .mip_count = cook::environment_mip_count( settings.face_size ) };
            out.cube.resize( static_cast<std::size_t>( asset::environment_format::cube_size( out.face_size, out.mip_count ) ) );
            return out;
        }
        result<std::vector<std::byte>> bake_brdf_lut() override { return make_error( "使わない" ); }
    };

    fixture f;
    std::filesystem::create_directories( f.root / "sky" );
    const std::vector<glm::vec3> radiance( 8 * 4, glm::vec3( 1.0f ) );
    const std::vector<std::byte> hdr = asset::write_radiance_hdr( 8, 4, radiance );
    std::ofstream( f.root / "sky" / "day.hdr", std::ios::binary ).write( reinterpret_cast<const char*>( hdr.data() ), static_cast<std::streamsize>( hdr.size() ) );
    std::atomic<int> made = 0;
    {
        editor::asset_cooker cooker( f.root, f.database, f.texts, {}, [ & ] {
            ++made;
            return std::unique_ptr<cook::environment_baker>( std::make_unique<stub_baker>() );
        } );
        CHECK( cooker.request( "sky/day.hdr" ) );
        cooker.wait_idle();
        const editor::cook_results results = cooker.poll();
        REQUIRE( results.cooked.size() == 1 );
        CHECK( results.cooked[ 0 ].type == "environment" );
        CHECK( f.database.find_by_source( "sky/day.hdr" ) != nullptr );
        CHECK_FALSE( f.logged( log_level::info, f.texts.format( "assets.cook_later", "sky/day.hdr" ) ) );
        CHECK( cooker.request( "none.nss" ) );   // 環境でないものはウィジェットを作らない
        cooker.wait_idle();
    }
    CHECK( made == 1 );
}

TEST_CASE( "asset_cooker: ベイクのウィジェットが無ければ環境は変換しない(次のビルド)。壊すときは変換中のものを待ち、積んだ残りは捨てる" )
{
    fixture f;
    {
        editor::asset_cooker cooker( f.root, f.database, f.texts );
        cooker.request( "sky/day.hdr" );
        CHECK_FALSE( cooker.busy() );
        CHECK( f.logged( log_level::info, f.texts.format( "assets.cook_later", "sky/day.hdr" ) ) );
        for( int i = 0; i < 20; ++i )
        {
            cooker.request( std::format( "none_{}.nss", i ) );
        }
    }   // 待って壊れる
    CHECK( f.database.entries().empty() );
}

TEST_CASE( "asset_operations: 作った・取り込んだ元ファイルを created で知らせる(エディタが変換する)" )
{
    fixture f;
    editor::asset_catalog catalog;
    std::vector<std::string> created;
    editor::asset_cooker cooker( f.root, f.database, f.texts );
    editor::asset_operations ops( { .catalog = catalog,
                                    .texts = f.texts,
                                    .source_root = f.root,
                                    .trash_root = f.project.path() / "trash",
                                    .cook = [ & ]( std::string_view source ) {
                                        created.emplace_back( source );
                                        cooker.request( source );
                                    } } );
    REQUIRE( ops.create( "ui", kind( "ui" ) ) );
    CHECK( created == std::vector<std::string>{ "ui/new_ui.nui", "ui/new_ui.nss" } );

    const std::filesystem::path files[] = { f.root / "ui" / "new_ui.nss" };   // 置き場の中のものも外のものと同じにコピーする
    CHECK( ops.import_files( "imported", files ) == std::vector<std::string>{ "imported/new_ui.nss" } );
    CHECK( created.back() == "imported/new_ui.nss" );

    cooker.wait_idle();
    const std::vector<asset::asset_entry> cooked = cooker.poll().cooked;
    CHECK( cooked.size() == 3 );
    CHECK( f.database.find_by_source( "imported/new_ui.nss" ) != nullptr );
}

TEST_CASE( "asset_cooker: 起動したとき、変換していない画像を積む(.gltf が使う画像も。取り込んだモデルの Textures/ の画像)" )
{
    fixture f;
    static constexpr unsigned char png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd, 0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x13, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xc0, 0xf0, 0x1f, 0x8c, 0x18, 0xfe, 0x33, 0x00, 0x00, 0x1d, 0xf0, 0x03, 0xfd, 0xa6, 0x89, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };
    std::ofstream( f.root / "box.gltf", std::ios::binary ) << R"({ "asset": { "version": "2.0" }, "images": [ { "uri": "used.png" } ] })";
    for( const char* name : { "used.png", "alone.png" } )
    {
        std::ofstream( f.root / name, std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
    }
    editor::asset_cooker cooker( f.root, f.database, f.texts );
    cooker.request_missing();
    cooker.wait_idle();
    const std::vector<asset::asset_entry> cooked = cooker.poll().cooked;
    CHECK( std::ranges::any_of( cooked, []( const asset::asset_entry& e ) { return e.source == "alone.png" && e.type == "texture"; } ) );
    CHECK( std::ranges::any_of( cooked, []( const asset::asset_entry& e ) { return e.source == "used.png" && e.type == "texture"; } ) );
}

TEST_CASE( "asset_cooker: モデルは変換の前にフォルダに足りないマテリアルを足し(update_model_folder())、足した .nmat も変換する" )
{
    fixture f;
    std::filesystem::create_directories( f.root / "models" );
    std::filesystem::copy_file( std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tests" / "assets" / "models" / "cube.gltf", f.root / "models" / "cube.gltf" );
    editor::asset_cooker cooker( f.root, f.database, f.texts );
    REQUIRE( cooker.request( "models/cube.gltf" ) );   // 手で置いたモデル(メタファイルも無い)
    cooker.wait_idle();
    const editor::cook_results results = cooker.poll();
    CHECK( results.failed.empty() );
    CHECK( std::ranges::count( results.cooked, std::string( "models/cube.gltf" ), &asset::asset_entry::source ) == 1 );
    CHECK( std::ranges::any_of( results.cooked, []( const asset::asset_entry& e ) { return e.source == "models/Materials/cube.nmat" && e.type == "material"; } ) );
    const auto meta = asset::meta_file::load( asset::meta_path_for( f.root / "models" / "cube.gltf" ) );
    REQUIRE( meta );
    const auto material = asset::meta_file::load( asset::meta_path_for( f.root / "models" / "Materials" / "cube.nmat" ) );
    REQUIRE( material );
    CHECK( meta->get( "material.cube" ) == material->id().to_string() );
    CHECK_FALSE( f.warned_starting( "models/cube.gltf: メタファイルに" ) );   // 既定のマテリアルにしていない

    // 2 回目は足すものが無い(何も書かず、積まない)
    REQUIRE( cooker.request( "models/cube.gltf" ) );
    cooker.wait_idle();
    const editor::cook_results again = cooker.poll();
    REQUIRE( again.cooked.size() == 1 );
    CHECK( again.cooked[ 0 ].source == "models/cube.gltf" );
}

TEST_CASE( "asset_cooker: 変換中のものを頼まれたら、終わってから積み直し、新しい結果だけ返す(タブが設定を変えて保存し直した)" )
{
    fixture f;
    std::filesystem::copy_file( std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tests" / "assets" / "models" / "cube.gltf", f.root / "cube.gltf" );
    editor::asset_cooker* target = nullptr;
    std::atomic<bool> again = false;
    editor::asset_cooker cooker( f.root, f.database, f.texts, [ & ] {
        // 変換のスレッド: 1 回目の変換の途中(進み具合を知らせたとき)に、もう一度頼む
        if( target != nullptr && target->status().source == "cube.gltf" && !again.exchange( true ) )
        {
            CHECK( target->request( "cube.gltf" ) );
        }
    } );
    target = &cooker;
    REQUIRE( cooker.request( "cube.gltf" ) );
    cooker.wait_idle();
    REQUIRE( again );
    cooker.wait_idle();   // 積み直した分
    const editor::cook_results results = cooker.poll();
    CHECK( std::ranges::count( results.cooked, std::string( "cube.gltf" ), &asset::asset_entry::source ) == 1 );   // 古い結果は出さない
    CHECK( results.failed.empty() );
    CHECK_FALSE( cooker.busy() );
    CHECK_FALSE( cooker.request( "" ) );   // 頼めない
}
