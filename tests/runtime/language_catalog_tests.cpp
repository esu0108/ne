// 言語とフォントの表(ne/core/language_catalog.h。cmake/ne_languages.cmake から生成)と、言語のタグ(ne/core/language.h)

#include "ne/core/language.h"
#include "ne/core/language_catalog.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    std::vector<std::string_view> files( const std::vector<const catalog_font*>& fonts )
    {
        std::vector<std::string_view> out;
        for( const catalog_font* f : fonts )
        {
            out.push_back( f->file );
        }
        return out;
    }

    // language(BCP 47)のときに、font_library と同じ決まりで先に使う CJK のフォント(無ければ空)
    std::string_view font_for( std::string_view language )
    {
        for( const std::string& tag : language_fallbacks( language ) )
        {
            for( const catalog_font& font : catalog_fonts() )
            {
                if( std::ranges::any_of( font.languages, [ & ]( std::string_view l ) { return language_fallbacks( l ).front() == tag; } ) )
                {
                    return font.file;
                }
            }
        }
        return {};
    }
}

TEST_CASE( "language_fallbacks: 詳しいものから短くする。小文字にし、_ は - にする" )
{
    CHECK( language_fallbacks( "zh_Hant_TW" ) == std::vector<std::string>{ "zh-hant-tw", "zh-hant", "zh" } );
    CHECK( language_fallbacks( "ja-JP" ) == std::vector<std::string>{ "ja-jp", "ja" } );
    CHECK( language_fallbacks( "en" ) == std::vector<std::string>{ "en" } );
    CHECK( language_fallbacks( "ko-" ) == std::vector<std::string>{ "ko" } );
    CHECK( language_fallbacks( "" ).empty() );
}

TEST_CASE( "language_catalog: 表の中身がそろっている(フォントの名前・ファイルは重ならず、言語はどれも表のフォントを指す)" )
{
    const std::span<const catalog_font> fonts = catalog_fonts();
    REQUIRE_FALSE( fonts.empty() );
    CHECK( fonts.front().file == "NotoSans.ttf" );   // 先頭はいつも入れる Noto Sans(どの言語でも)
    CHECK( fonts.front().languages.empty() );
    std::set<std::string_view> keys;
    std::set<std::string_view> names;
    for( const catalog_font& f : fonts )
    {
        CAPTURE( f.file );
        CHECK( keys.insert( f.key ).second );
        CHECK( names.insert( f.file ).second );
        CHECK( f.file.ends_with( ".ttf" ) );
        CHECK( f.bytes > 0 );
        CHECK_FALSE( f.name.empty() );
        CHECK( find_catalog_font( f.key ) == &f );
        for( const std::string_view tag : f.languages )
        {
            CHECK_FALSE( language_fallbacks( tag ).empty() );
        }
    }
    std::set<std::string_view> tags;
    for( const catalog_language& l : catalog_languages() )
    {
        CAPTURE( l.tag );
        CHECK( tags.insert( l.tag ).second );
        CHECK_FALSE( l.native_name.empty() );
        CHECK_FALSE( l.english_name.empty() );
        CHECK( find_catalog_font( l.font ) != nullptr );
        CHECK( find_catalog_language( l.tag ) == &l );
    }
    CHECK( license_file_name( fonts.front() ) == "NotoSans.OFL.txt" );
}

TEST_CASE( "language_catalog: CJK のフォントは言語ごと(地域と書き方のタグも)。font_library で先に使われる" )
{
    CHECK( font_for( "ja-JP" ) == "NotoSansJP.ttf" );
    CHECK( font_for( "zh-Hant-TW" ) == "NotoSansTC.ttf" );
    CHECK( font_for( "zh-TW" ) == "NotoSansTC.ttf" );
    CHECK( font_for( "zh-HK" ) == "NotoSansTC.ttf" );
    CHECK( font_for( "zh-CN" ) == "NotoSansSC.ttf" );
    CHECK( font_for( "zh" ) == "NotoSansSC.ttf" );
    CHECK( font_for( "ko-KR" ) == "NotoSansKR.ttf" );
    CHECK( font_for( "en-US" ).empty() );
}

TEST_CASE( "language_catalog: 言語に要るフォントは Noto Sans と、言語の CJK(同じものは 1 回、表の順)" )
{
    using v = std::vector<std::string_view>;
    CHECK( files( fonts_for_languages( std::vector<std::string>{ "en" } ) ) == v{ "NotoSans.ttf" } );
    CHECK( files( fonts_for_languages( std::vector<std::string>{ "fr", "ru", "en" } ) ) == v{ "NotoSans.ttf" } );
    CHECK( files( fonts_for_languages( std::vector<std::string>{ "ko", "en", "ja" } ) ) == v{ "NotoSans.ttf", "NotoSansJP.ttf", "NotoSansKR.ttf" } );
    CHECK( files( fonts_for_languages( std::vector<std::string>{ "zh-hans", "zh-Hans" } ) ) == v{ "NotoSans.ttf", "NotoSansSC.ttf" } );
    CHECK( files( fonts_for_languages( std::vector<std::string>{ "xx" } ) ) == v{ "NotoSans.ttf" } );   // 知らないものは飛ばす
    CHECK( files( fonts_for_languages( {} ) ) == v{ "NotoSans.ttf" } );
}

TEST_CASE( "language_catalog: OS の言語に合う表の言語(地域のタグはフォントの言語から)。無ければ en" )
{
    CHECK( default_language( "ja-JP" ) == "ja" );
    CHECK( default_language( "fr-CA" ) == "fr" );
    CHECK( default_language( "pt_BR" ) == "pt" );
    CHECK( default_language( "zh-Hant-TW" ) == "zh-Hant" );
    CHECK( default_language( "zh-TW" ) == "zh-Hant" );
    CHECK( default_language( "zh-HK" ) == "zh-Hant" );
    CHECK( default_language( "zh-CN" ) == "zh-Hans" );
    CHECK( default_language( "ko-KR" ) == "ko" );
    CHECK( default_language( "sv-SE" ) == "en" );
    CHECK( default_language( "" ) == "en" );
}

TEST_CASE( "language_catalog: 探す(タグ・その言語での名前・英語の名前。英字は大文字・小文字を区別しない)" )
{
    const catalog_language& ja = *find_catalog_language( "ja" );
    const catalog_language& tc = *find_catalog_language( "zh-Hant" );
    CHECK( language_matches( ja, "" ) );
    CHECK( language_matches( ja, "  " ) );
    CHECK( language_matches( ja, "JAP" ) );
    CHECK( language_matches( ja, "日本" ) );
    CHECK( language_matches( ja, " ja " ) );
    CHECK_FALSE( language_matches( ja, "korean" ) );
    CHECK( language_matches( tc, "zh" ) );
    CHECK( language_matches( tc, "traditional" ) );
    CHECK( language_matches( tc, "繁體" ) );
    CHECK( find_catalog_language( "ZH-hant" ) == &tc );
    CHECK( find_catalog_language( "zh" ) == nullptr );
}
