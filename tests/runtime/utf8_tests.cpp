// 文字コードの変換(ne/core/utf8.h)

#include "ne/core/utf8.h"

#include <doctest/doctest.h>

using namespace ne;

TEST_CASE( "utf8: UTF-16 と行き来する(BMP の外の文字はサロゲートの組)" )
{
    const std::string utf8 = "aé日本語😀";
    const std::u16string utf16 = utf8_to_utf16( utf8 );
    CHECK( utf16 == u"aé日本語😀" );
    CHECK( utf16.size() == 7 );   // 😀 はサロゲートの組
    CHECK( utf16_to_utf8( utf16 ) == utf8 );
    CHECK( utf8_to_utf16( "" ).empty() );
    CHECK( utf16_to_utf8( u"" ).empty() );
}

TEST_CASE( "utf8: wide と行き来する" )
{
    const std::string utf8 = "aé日本語😀";
    const std::wstring wide = utf8_to_wide( utf8 );
    CHECK( wide.size() == ( sizeof( wchar_t ) == 2 ? 7u : 6u ) );
    CHECK( wide[ 2 ] == L'日' );
    CHECK( wide_to_utf8( wide ) == utf8 );
}

TEST_CASE( "utf8: 正しくない UTF-8 は、壊れたところまでで 1 つの U+FFFD" )
{
    CHECK( utf8_to_utf16( "a\xFF" "b" ) == u"a\xFFFD" u"b" );           // 使われないバイト
    CHECK( utf8_to_utf16( "\xE6\x97" ) == u"\xFFFD" );                   // 途中で終わる(1 つ)
    CHECK( utf8_to_utf16( "\xE6\x97" "a" ) == u"\xFFFD" u"a" );          // 壊れたバイトは次の文字として読み直す
    CHECK( utf8_to_utf16( "\xC0\xAF" ) == u"\xFFFD\xFFFD" );             // 長すぎる表し方(C0 は使われない)
    CHECK( utf8_to_utf16( "\xE0\x80\xAF" ) == u"\xFFFD\xFFFD\xFFFD" );   // 長すぎる 3 バイト
    CHECK( utf8_to_utf16( "\xED\xA0\x80" ) == u"\xFFFD\xFFFD\xFFFD" );   // サロゲート
    CHECK( utf8_to_utf16( "\xF4\x90\x80\x80" ) == u"\xFFFD\xFFFD\xFFFD\xFFFD" );   // U+10FFFF より上
}

TEST_CASE( "utf8: 対になっていないサロゲートは U+FFFD" )
{
    CHECK( utf16_to_utf8( std::u16string{ char16_t( 0xD83D ) } ) == "\xEF\xBF\xBD" );
    CHECK( utf16_to_utf8( std::u16string{ char16_t( 0xDE00 ), u'a' } ) == "\xEF\xBF\xBD" "a" );
    CHECK( utf16_to_utf8( std::u16string{ char16_t( 0xD83D ), u'a' } ) == "\xEF\xBF\xBD" "a" );
}

TEST_CASE( "utf8: path と UTF-8" )
{
    const std::filesystem::path path = utf8_to_path( "ゲーム/assets/箱.gltf" );
    CHECK( path.filename() == utf8_to_path( "箱.gltf" ) );
    CHECK( path_to_generic_utf8( path ) == "ゲーム/assets/箱.gltf" );
    CHECK( utf8_to_path( path_to_utf8( path ) ) == path );
#if defined( _WIN32 )
    CHECK( path_to_utf8( path.lexically_normal() ) == "ゲーム\\assets\\箱.gltf" );
#endif
}
