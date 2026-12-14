// テキストの翻訳(ne/editor/text_catalog.h)と、ランチャー(tools/launcher/launcher_texts.cpp)とエディタ(ne/editor/editor_texts.h)のテキストの表

#include "ne/editor/editor_texts.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/text.h"

#include "launcher_texts.h"

#include <doctest/doctest.h>

using namespace ne;

namespace
{
    constexpr editor::text_entry japanese[] = { { "hello", "こんにちは" }, { "count", "{} 個" }, { "only_ja", "日本語だけ" } };
    constexpr editor::text_entry english[] = { { "hello", "Hello" }, { "count", "{} items" }, { "only_en", "English only" } };

    // {} の数(スタイルの穴)
    std::size_t holes( std::string_view text )
    {
        std::size_t n = 0;
        for( std::size_t at = text.find( "{}" ); at != std::string_view::npos; at = text.find( "{}", at + 2 ) )
        {
            ++n;
        }
        return n;
    }
}

TEST_CASE( "text_catalog: 一番合う言語の表から引き、無ければ英語、それも無ければキー" )
{
    editor::text_catalog texts;
    texts.add( "ja", japanese );
    texts.add( "en", english );
    texts.set_language( "ja-JP" );
    CHECK( texts.language() == "ja" );
    CHECK( texts( "hello" ) == "こんにちは" );
    CHECK( texts( "only_en" ) == "English only" );   // 英語に戻る
    CHECK( texts( "missing" ) == "missing" );
    CHECK( texts.format( "count", 3 ) == "3 個" );

    const u64 before = texts.version();
    texts.set_language( "fr-FR" );   // 表が無い言語は英語
    CHECK( texts.version() > before );
    CHECK( texts.language() == "en" );
    CHECK( texts( "hello" ) == "Hello" );
    CHECK( texts( "only_ja" ) == "only_ja" );
    CHECK( texts.languages() == std::vector<std::string_view>{ "ja", "en" } );
}

TEST_CASE( "text_catalog: 言語を先に決めてから表を足しても、その言語を選ぶ" )
{
    editor::text_catalog texts;
    texts.set_language( "ja" );
    texts.add( "en", english );
    CHECK( texts.language() == "en" );
    texts.add( "ja", japanese );
    CHECK( texts.language() == "ja" );
    CHECK( texts( "hello" ) == "こんにちは" );
}

TEST_CASE( "document_localizer: \"@キー\" の文字の要素をテキストにし、言語が変わると書き直す(消えた要素は忘れる)" )
{
    editor::text_catalog texts;
    texts.add( "ja", japanese );
    texts.add( "en", english );
    texts.set_language( "en" );
    ui::text_system text;
    ui::document doc( text );
    const ui::node box = doc.create( doc.root() );
    const ui::node greeting = doc.create_text( box, "@hello" );
    const ui::node plain = doc.create_text( box, "@" );   // キーの無い @ はそのまま
    const ui::node other = doc.create_text( doc.root(), "@hello" );   // apply() の外

    ui::document_localizer localizer( doc, texts );
    localizer.apply( box );
    CHECK( doc.text( greeting ) == "Hello" );
    CHECK( doc.text( plain ) == "@" );
    CHECK( doc.text( other ) == "@hello" );
    CHECK( localizer.size() == 1 );

    texts.set_language( "ja" );
    localizer.refresh();
    CHECK( doc.text( greeting ) == "こんにちは" );

    doc.destroy( box );
    texts.set_language( "en" );
    localizer.refresh();
    CHECK( localizer.size() == 0 );
}

namespace
{
    // 日本語と英語の表は同じキーを持ち、{} の数も同じ
    void check_tables( void ( *add )( editor::text_catalog& ) )
    {
        editor::text_catalog texts;
        add( texts );
        const std::span<const std::string_view> ja = texts.keys( "ja" );
        const std::span<const std::string_view> en = texts.keys( "en" );
        REQUIRE_FALSE( ja.empty() );
        CHECK( ja.size() == en.size() );
        for( const std::string_view key : ja )
        {
            CAPTURE( key );
            REQUIRE( texts.contains( "en", key ) );
            texts.set_language( "ja" );
            const std::size_t japanese_holes = holes( texts( key ) );
            texts.set_language( "en" );
            CHECK( holes( texts( key ) ) == japanese_holes );
        }
        for( const std::string_view key : en )
        {
            CAPTURE( key );
            CHECK( texts.contains( "ja", key ) );
        }
    }
}

TEST_CASE( "launcher_texts: 日本語と英語の表は同じキーを持ち、{} の数も同じ" )
{
    check_tables( launcher::add_launcher_texts );
}

TEST_CASE( "editor_texts: 日本語と英語の表は同じキーを持ち、{} の数も同じ" )
{
    check_tables( editor::add_editor_texts );
}
