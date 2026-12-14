// ne/core/file.h(ファイルを丸ごと読む・書いて置き換える)

#include "ne/core/file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using namespace ne;

TEST_CASE( "write_file_atomically: 書いて置き換える(フォルダが無ければ作る。途中のファイルは残さない)。read_text_file で戻る" )
{
    const test::temp_folder folder( "core_file" );
    const std::filesystem::path path = folder / "sub" / "a.nss";   // sub は無い
    REQUIRE( write_file_atomically( path, "a { width: 1px; }\n" ) );
    REQUIRE( write_file_atomically( path, "b { }\r\n" ) );
    const result<std::string> text = read_text_file( path );
    REQUIRE( text );
    CHECK( *text == "b { }\r\n" );   // 改行も変えない
    std::filesystem::path saving = path;
    saving += ".saving";
    CHECK_FALSE( std::filesystem::exists( saving ) );
}

TEST_CASE( "read_binary_file: 中身をそのまま。空のファイルは空、無いファイルは失敗(パスをメッセージに)" )
{
    const test::temp_folder folder( "core_file" );
    const std::byte bytes[] = { std::byte{ 0 }, std::byte{ 0xFF }, std::byte{ 0x0A } };
    REQUIRE( write_file_atomically( folder / "a.bin", bytes ) );
    const result<std::vector<std::byte>> read = read_binary_file( folder / "a.bin" );
    REQUIRE( read );
    CHECK( *read == std::vector<std::byte>( std::begin( bytes ), std::end( bytes ) ) );

    REQUIRE( write_file_atomically( folder / "empty.txt", std::string_view() ) );
    REQUIRE( read_text_file( folder / "empty.txt" ) );
    CHECK( read_text_file( folder / "empty.txt" )->empty() );

    const result<std::string> missing = read_text_file( folder / "missing.txt" );
    REQUIRE_FALSE( missing );
    CHECK( missing.error().message.find( "missing.txt" ) != std::string::npos );
}
