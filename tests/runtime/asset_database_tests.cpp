// asset::asset_database: マニフェストを読む、足す・差し替える(返したポインタは壊れない。同時に読んでよい)、マニフェストを書く

#include "support/test_assets.h"

#include "ne/asset/asset_database.h"

#include <doctest/doctest.h>

#include <atomic>
#include <format>
#include <string>
#include <thread>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    asset::asset_entry entry( u64 n, std::string source, const std::filesystem::path& dir, std::string file )
    {
        return { .id = guid{ 1, n }, .type = "mesh", .path = dir / file, .source = std::move( source ) };
    }
}

TEST_CASE( "asset_database: 足す・差し替える。前に返したポインタは前の中身のまま使え、今の項目は新しい方だけ" )
{
    asset::asset_database database;
    const std::filesystem::path dir = "/cooked";
    const asset::asset_entry& box = database.add_or_replace( entry( 1, "models/box.gltf", dir, "a.nmesh" ) );
    (void)database.add_or_replace( entry( 2, "models/crate.gltf", dir, "b.nmesh" ) );
    CHECK( database.find( guid{ 1, 1 } ) == &box );
    CHECK( database.find_by_source( "models/crate.gltf" )->id == ( guid{ 1, 2 } ) );

    // 同じ GUID を差し替える(変換し直した)
    const asset::asset_entry& again = database.add_or_replace( entry( 1, "models/box.gltf", dir, "c.nmesh" ) );
    CHECK( &again != &box );
    CHECK( box.path == dir / "a.nmesh" );   // 前のポインタは前の中身のまま
    CHECK( database.find( guid{ 1, 1 } ) == &again );
    CHECK( database.find_by_source( "models/box.gltf" ) == &again );
    std::vector<const asset::asset_entry*> entries = database.entries();
    REQUIRE( entries.size() == 2 );
    CHECK( entries[ 0 ] == &again );   // 同じ場所(足した順)

    // 同じ元ファイルを別の GUID で: 前の GUID では引けない
    (void)database.add_or_replace( entry( 3, "models/crate.gltf", dir, "d.nmesh" ) );
    CHECK( database.find( guid{ 1, 2 } ) == nullptr );
    CHECK( database.find_by_source( "models/crate.gltf" )->id == ( guid{ 1, 3 } ) );
    CHECK( database.entries().size() == 2 );

    // GUID と元ファイルが別々の 2 つに当たる: 両方外して 1 つにする
    (void)database.add_or_replace( entry( 3, "models/box.gltf", dir, "e.nmesh" ) );
    entries = database.entries();
    REQUIRE( entries.size() == 1 );
    CHECK( entries[ 0 ]->path == dir / "e.nmesh" );
    CHECK( database.find( guid{ 1, 1 } ) == nullptr );
    CHECK( database.find_by_source( "models/crate.gltf" ) == nullptr );
}

TEST_CASE( "asset_database: 足している間も、ほかのスレッドから引ける" )
{
    asset::asset_database database;
    (void)database.add_or_replace( entry( 0, "first", "/c", "0" ) );
    std::atomic<bool> done = false;
    std::atomic<u64> found = 0;
    std::thread reader( [ & ] {
        while( !done.load() )
        {
            if( const asset::asset_entry* e = database.find( guid{ 1, 0 } ); e != nullptr && e->source == "first" )
            {
                found.fetch_add( 1 );
            }
            (void)database.entries();
        }
    } );
    for( u64 i = 1; i < 2000; ++i )
    {
        (void)database.add_or_replace( entry( i, std::format( "s{}", i ), "/c", std::to_string( i ) ) );
    }
    done = true;
    reader.join();
    CHECK( found.load() > 0 );
    CHECK( database.entries().size() == 2000 );
}

TEST_CASE( "asset_database: manifest_text で書いたものを load() で読むと同じ項目(パスはフォルダからの相対で書く)" )
{
    temp_folder folder;
    asset::asset_database database;
    (void)database.add_or_replace( entry( 1, "models/box.gltf", folder.path(), "1.nmesh" ) );
    (void)database.add_or_replace( { .id = guid{ 2, 2 }, .type = "texture", .path = folder.path() / "sub" / "2.ntex", .source = "models/box.gltf#albedo" } );
    const std::string text = asset::manifest_text( folder.path(), database.entries() );
    CHECK( text.starts_with( "#" ) );
    CHECK( text.find( "\tsub/2.ntex\t" ) != std::string::npos );
    folder.write( asset::manifest_file_name, std::as_bytes( std::span( text ) ) );

    auto loaded = asset::asset_database::load( folder.path() );
    REQUIRE( loaded );
    const std::vector<const asset::asset_entry*> entries = loaded.value().entries();
    REQUIRE( entries.size() == 2 );
    CHECK( entries[ 0 ]->id == ( guid{ 1, 1 } ) );
    CHECK( entries[ 0 ]->path == folder.path() / "1.nmesh" );
    CHECK( entries[ 1 ]->type == "texture" );
    CHECK( entries[ 1 ]->source == "models/box.gltf#albedo" );
    CHECK( asset::manifest_text( folder.path(), entries ) == text );

    // ムーブしても引ける
    asset::asset_database moved = std::move( loaded ).value();
    CHECK( moved.find( guid{ 2, 2 } ) != nullptr );
    CHECK( moved.directory() == folder.path() );
}
