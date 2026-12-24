// アセットの読み込みの土台(asset::asset_loader): 同じ GUID の共有、失敗、最終処理の待ち、上限と順、解放、破棄。
// 偽の型で、ワーカーの前処理(stage)と所有スレッドの最終処理(finish)を数える。

#include "support/test_assets.h"
#include "support/wait.h"

#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/asset/mesh_data.h"
#include "ne/asset/mesh_file.h"
#include "ne/job/job.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    guid id( u64 n ) { return guid{ 0, n }; }

    struct blob
    {
        u64 size = 0;
    };

    // 「blob」の種類のファイルを読む。先頭のバイトが 0xFF なら前処理で失敗、0xFE なら最終処理で失敗
    class blob_assets final : public asset::asset_loader<blob, std::vector<std::byte>>
    {
    public:
        blob_assets( const asset::asset_database& database, job::scheduler& jobs, bool ordered = false, u64 budget = 0 )
            : asset_loader( database, jobs, { .type = "blob", .label = "かたまり", .ordered = ordered, .upload_budget = budget } )
        {
        }
        ~blob_assets() { shutdown(); }

        std::atomic<u32> staged = 0;
        bool hold = false;                 // true の間、最終処理は「まだ」と返す
        std::vector<u64> finished;         // 最終処理した順(大きさ)
        u32 finish_calls = 0;
        u32 destroyed = 0;

    private:
        result<std::vector<std::byte>> stage( std::vector<std::byte>&& file, const guid& ) override
        {
            ++staged;
            if( !file.empty() && file[ 0 ] == std::byte{ 0xFF } )
            {
                return make_error( "壊れている" );
            }
            return std::move( file );
        }

        result<std::optional<blob>> finish( std::vector<std::byte>& file, std::string_view ) override
        {
            ++finish_calls;
            if( hold )
            {
                return std::optional<blob>();
            }
            if( !file.empty() && file[ 0 ] == std::byte{ 0xFE } )
            {
                return make_error( "最終処理できない" );
            }
            finished.push_back( file.size() );
            return std::optional<blob>( blob{ file.size() } );
        }

        void destroy( blob& ) override { ++destroyed; }
        u64 staged_bytes( const std::vector<std::byte>& file ) const override { return file.size(); }
    };

    struct loader_fixture
    {
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 3 } ).value();
        test::asset_folder folder;
        asset::asset_database database = [ this ] {
            // 1〜3: 100 / 101 / 102 バイト、4: 前処理で失敗、5: 最終処理で失敗、6: 種類が違う
            for( u64 n = 1; n <= 3; ++n )
            {
                folder.add( id( n ), "blob", std::to_string( n ) + ".blob", std::vector<std::byte>( 99 + n, std::byte{ 1 } ) );
            }
            folder.add( id( 4 ), "blob", "4.blob", std::vector<std::byte>( 8, std::byte{ 0xFF } ) );
            folder.add( id( 5 ), "blob", "5.blob", std::vector<std::byte>( 8, std::byte{ 0xFE } ) );
            folder.add( id( 6 ), "other", "6.other", std::vector<std::byte>( 8, std::byte{ 1 } ) );
            folder.finish();
            return asset::asset_database::load( folder.path() ).value();
        }();

        // 読み込み中のものが無くなるまで update() を呼ぶ
        static void settle( blob_assets& assets )
        {
            for( int i = 0; i < 5000 && assets.loading_count() != 0; ++i )
            {
                assets.update();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            assets.update();
            REQUIRE( assets.loading_count() == 0 );
        }
    };
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 同じ GUID は1回だけ読み、ready になると値を返す" )
{
    blob_assets assets( database, *jobs );
    const asset::asset<blob> a = assets.load( id( 1 ) );
    const asset::asset<blob> b = assets.load( id( 1 ) );
    CHECK( a == b );
    CHECK( a.state() == asset::asset_state::loading );
    CHECK( a.get() == nullptr );
    CHECK( assets.loading_count() == 1 );

    settle( assets );
    REQUIRE( a.ready() );
    CHECK( a.get()->size == 100 );
    CHECK( assets.staged == 1 );
    CHECK( assets.load( id( 1 ) ) == a );   // 読み終わった後も同じもの
    CHECK( assets.staged == 1 );
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 無い GUID・種類の違う GUID・前処理の失敗・最終処理の失敗は failed になる" )
{
    blob_assets assets( database, *jobs );
    const asset::asset<blob> missing = assets.load( id( 99 ) );
    const asset::asset<blob> other = assets.load( id( 6 ) );
    CHECK( missing.failed() );   // すぐに決まる(ジョブを投げない)
    CHECK( other.failed() );
    CHECK( assets.loading_count() == 0 );

    const asset::asset<blob> broken = assets.load( id( 4 ) );
    const asset::asset<blob> unfinished = assets.load( id( 5 ) );
    const asset::asset<blob> good = assets.load( id( 2 ) );
    settle( assets );
    CHECK( broken.failed() );
    CHECK( unfinished.failed() );
    CHECK( good.ready() );
    CHECK( assets.finished == std::vector<u64>{ 101 } );
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 最終処理が「まだ」と返す間は loading のままで、次の update() でもう一度呼ばれる" )
{
    blob_assets assets( database, *jobs );
    assets.hold = true;
    const asset::asset<blob> a = assets.load( id( 1 ) );
    for( int i = 0; i < 5000 && assets.finish_calls < 3; ++i )
    {
        assets.update();
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    CHECK( assets.finish_calls >= 3 );
    CHECK( a.state() == asset::asset_state::loading );
    CHECK( assets.loading_count() == 1 );   // 最終処理を待っているものも数える
    CHECK( assets.staged == 1 );            // 読み直さない

    assets.hold = false;
    assets.update();
    CHECK( a.ready() );
    CHECK( assets.loading_count() == 0 );
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 要求した順に、1回の update() では上限まで最終処理する" )
{
    blob_assets assets( database, *jobs, true, 150 );   // 順を守る。上限 150 バイト(100 バイトのものなら2つまで)
    const asset::asset<blob> c = assets.load( id( 3 ) );
    const asset::asset<blob> a = assets.load( id( 1 ) );
    const asset::asset<blob> b = assets.load( id( 2 ) );

    std::size_t most = 0;
    for( int i = 0; i < 5000 && assets.loading_count() != 0; ++i )
    {
        const std::size_t before = assets.finished.size();
        assets.update();
        most = std::max( most, assets.finished.size() - before );
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    CHECK( assets.finished == std::vector<u64>{ 102, 100, 101 } );   // 要求した順
    CHECK( most <= 2 );
    CHECK( ( a.ready() && b.ready() && c.ready() ) );

    // 上限を無くすと、読み終わっているものは1回で最終処理が終わる
    blob_assets unlimited( database, *jobs, true, 0 );
    const asset::asset<blob> all[] = { unlimited.load( id( 1 ) ), unlimited.load( id( 2 ) ), unlimited.load( id( 3 ) ) };
    test::pump_until( [ & ] { return unlimited.staged == 3; }, [] { std::this_thread::yield(); } );
    std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );   // 前処理の後の完了のマークを待つ(外から待つ方法は無い)
    unlimited.update();
    CHECK( unlimited.finished.size() == 3 );
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 参照が無くなったら update() で捨てる(読み込み中なら終わってから)。もう一度要求すると読み直す" )
{
    blob_assets assets( database, *jobs );
    {
        const asset::asset<blob> dropped = assets.load( id( 1 ) );   // 読み込み中に手放す
    }
    const asset::asset<blob> kept = assets.load( id( 2 ) );
    settle( assets );
    assets.update();
    CHECK( assets.destroyed == 1 );
    CHECK( kept.ready() );

    const asset::asset<blob> again = assets.load( id( 1 ) );
    settle( assets );
    CHECK( again.ready() );
    CHECK( assets.staged == 3 );
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 破棄は読み込み中のジョブを待ち、残っている値を捨てる" )
{
    blob_assets assets( database, *jobs );
    asset::asset<blob> a = assets.load( id( 1 ) );
    settle( assets );
    asset::asset<blob> b = assets.load( id( 2 ) );   // 読み込み中のまま破棄する(落ちないことを ASan / TSan で確認する)
    a.reset();
    b.reset();
    CHECK( assets.destroyed == 0 );   // まだ update() していない(捨てるのは破棄のとき)
}

TEST_CASE_FIXTURE( loader_fixture, "asset_loader: 渡した中身から、一覧に無いアセットを作る(create)。重なる GUID は空、失敗は failed" )
{
    blob_assets assets( database, *jobs );
    asset::asset<blob> made = assets.create( id( 100 ), "作ったもの", std::vector<std::byte>( 7, std::byte{ 1 } ) );
    CHECK( made.state() == asset::asset_state::loading );
    CHECK_FALSE( assets.create( id( 100 ), "重なる", std::vector<std::byte>( 3, std::byte{ 1 } ) ) );
    const asset::asset<blob> broken = assets.create( id( 101 ), "壊れている", std::vector<std::byte>( 3, std::byte{ 0xFF } ) );
    settle( assets );
    REQUIRE( made.get() != nullptr );
    CHECK( made.get()->size == 7u );
    CHECK( broken.state() == asset::asset_state::failed );
    // 参照が無くなれば捨て、同じ GUID をまた使える
    made = {};
    assets.update();
    CHECK( assets.destroyed == 1u );
    CHECK( assets.create( id( 100 ), "もう一度", std::vector<std::byte>( 9, std::byte{ 1 } ) ).id() == id( 100 ) );
    settle( assets );
}

TEST_CASE( "mesh_data: 実行中に作った形を .nmesh の中身にして読める。三角形の無いスロットはサブメッシュにしない" )
{
    asset::mesh_data data;
    const guid stone{ 1, 2 };
    CHECK( data.empty() );
    const u32 unused = data.add_slot( "unused", {} );
    const u32 wall = data.add_slot( "wall", stone );
    CHECK( unused == 0u );
    data.positions = { { 0.0f, 0.0f, 0.0f }, { 4.0f, 0.0f, 0.0f }, { 4.0f, 2.0f, 0.0f }, { 0.0f, 2.0f, 0.0f } };
    data.attributes.assign( 4, { .normal = { 0.0f, 0.0f, 1.0f }, .tangent = { 1.0f, 0.0f, 0.0f, 1.0f }, .uv = { 0.0f, 0.0f } } );
    data.slots[ wall ].indices = { 0, 1, 2, 0, 2, 3 };
    CHECK_FALSE( data.empty() );

    const guid id{ 3, 4 };
    const std::vector<std::byte> bytes = asset::write_mesh( data, id );
    const auto file = asset::mesh_file_view::open( bytes );
    REQUIRE( file );
    CHECK( file.value().asset_guid() == id );
    CHECK( file.value().info().vertex_count == 4u );
    CHECK( file.value().info().index_count == 6u );
    REQUIRE( file.value().submeshes().size() == 1u );
    CHECK( file.value().submeshes()[ 0 ].material_index == wall );
    CHECK( file.value().material_slots().size() == 2u );
    CHECK( file.value().material_slot_name( wall ) == "wall" );
    CHECK( file.value().material_slot_default( wall ) == stone );
    CHECK( file.value().info().mesh_bounds.center[ 0 ] == doctest::Approx( 2.0f ) );
    CHECK( file.value().info().mesh_bounds.radius == doctest::Approx( std::sqrt( 5.0f ) ) );
}
