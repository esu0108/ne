// エディタのアセットの読み直し(engine/src/editor/source_reloader.h)

#include "editor/source_reloader.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string_view>

using namespace ne;

namespace
{
    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    void touch( const std::filesystem::path& path, int seconds )
    {
        std::filesystem::last_write_time( path, std::filesystem::file_time_type::clock::now() + std::chrono::seconds( seconds ) );
    }
}

TEST_CASE( "source_reloader: 元のファイルがあればそれを読み、更新の時刻が変わったら知らせる。外したら知らせない" )
{
    test::temp_folder sources;
    test::temp_folder cooked;
    write( sources.path() / "ui" / "main.nui", "a" );
    write( cooked.path() / "1.nui", "b" );
    const asset::asset_entry entry{ .id = guid{ 0, 1 }, .type = "ui", .path = cooked.path() / "1.nui", .source = "ui/main.nui" };
    const asset::asset_entry only_cooked{ .id = guid{ 0, 2 }, .type = "style", .path = cooked.path() / "2.nss", .source = "ui/none.nss" };

    editor::source_reloader reloader( sources.path() );
    CHECK( reloader.file_of( entry ) == sources.path() / "ui" / "main.nui" );
    CHECK( reloader.file_of( only_cooked ) == only_cooked.path );   // 元のファイルが無い
    CHECK( editor::source_reloader( {} ).file_of( entry ) == entry.path );

    int changed = 0;
    {
        app::asset_watch w( reloader, entry, [ & ] { ++changed; } );
        CHECK( reloader.watching() == 1 );
        reloader.poll( 0.6f );
        CHECK( changed == 0 );   // 変わっていない

        write( sources.path() / "ui" / "main.nui", "c" );
        touch( sources.path() / "ui" / "main.nui", 5 );
        reloader.poll( 0.1f );
        CHECK( changed == 0 );   // 0.5 秒ごと
        reloader.poll( 0.5f );
        CHECK( changed == 1 );
        reloader.poll( 0.6f );
        CHECK( changed == 1 );   // 1 回だけ
    }
    CHECK( reloader.watching() == 0 );
    touch( sources.path() / "ui" / "main.nui", 10 );
    reloader.poll( 0.6f );
    CHECK( changed == 1 );
}
