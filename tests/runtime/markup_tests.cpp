// 要素の木のファイル(.nui): 読み方、書き間違い、要素の作り方、テンプレート。

#include "ne/ui/markup.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <filesystem>

using namespace ne;
using namespace ne::ui;

namespace
{
    std::vector<node> children_of( const document& doc, node n )
    {
        std::vector<node> out;
        for( node c = doc.first_child( n ); c.valid(); c = doc.next_sibling( c ) )
        {
            out.push_back( c );
        }
        return out;
    }

    const char* const sample = R"(
        <!-- コメント <box> は読まない -->
        <panel id="panel" class="inventory big">
          <box class="header" style="padding: 4px 8px; gap: 3px">
            <text id="title" class="title">  インベントリ
                 &lt;5&gt; &amp; </text>
            <box id="close" class="control">×</box>
          </box>
          <slot id="items"/>
          <rich id="desc"><b>炎</b>の剣&#10;<color=#f80>2行目</color></rich>
          <image id="coin" image="coin"/>
        </panel>
        <text id="combo">x</text>
        <template name="card">
          <image id="icon"/>
          <text id="name" class="card-name"/>
        </template>
    )";
}

TEST_CASE( "UI のファイル: 入れ子・属性・文字・リッチテキスト・テンプレートを読む" )
{
    const markup_parse_result r = parse_markup( sample, "sample.nui" );
    CHECK( r.errors == 0 );
    const markup& m = r.markup;
    REQUIRE( m.roots().size() == 2 );
    const auto& panel = m.elements()[ m.roots()[ 0 ] ];
    CHECK( panel.kind == markup_kind::box );
    CHECK( panel.tag == "panel" );
    CHECK( panel.classes == "panel inventory big" );   // 知らない名前のタグは名前もクラス
    CHECK( panel.id == "panel" );
    CHECK( panel.line == 3 );
    REQUIRE( panel.children.size() == 4 );

    const auto& header = m.elements()[ panel.children[ 0 ] ];
    CHECK( header.style.has( style_property::padding_left ) );
    CHECK( header.style.has( style_property::row_gap ) );
    REQUIRE( header.children.size() == 2 );
    const auto& title = m.elements()[ header.children[ 0 ] ];
    CHECK( title.kind == markup_kind::text );
    CHECK( title.text == "インベントリ <5> &" );   // 空白はまとめ、前後は除く
    const auto& close = m.elements()[ header.children[ 1 ] ];
    REQUIRE( close.children.size() == 1 );
    CHECK( m.elements()[ close.children[ 0 ] ].kind == markup_kind::text );   // box の中の文字は text の要素
    CHECK( m.elements()[ close.children[ 0 ] ].text == "×" );

    CHECK( m.elements()[ panel.children[ 1 ] ].kind == markup_kind::slot );
    const auto& desc = m.elements()[ panel.children[ 2 ] ];
    CHECK( desc.kind == markup_kind::rich );
    CHECK( desc.text == "<b>炎</b>の剣\n<color=#f80>2行目</color>" );
    const auto& coin = m.elements()[ panel.children[ 3 ] ];
    CHECK( coin.kind == markup_kind::image );
    CHECK( coin.image == "coin" );
    CHECK( m.has_template( "card" ) );
    CHECK_FALSE( m.has_template( "nope" ) );
}

TEST_CASE( "UI のファイル: 書き間違いは行と理由をログに出し、その要素・属性だけを飛ばす" )
{
    const markup_parse_result r = parse_markup( R"(<box id="a" nope="1">
        <box id="a"/>
        <box style="width: 10px; color: nope; transition: all 1s"/>
        <image class="i" image="x"/><box image="y"/>
        <template name="t"/>
        <box><template name="inner"></template></box>
        </slot>
        <box><text>閉じない
    )",
                                                "bad.nui" );
    CHECK( r.errors >= 8 );
    const auto has = [ & ]( std::string_view part ) {
        return std::any_of( r.messages.begin(), r.messages.end(), [ & ]( const std::string& m ) { return m.find( part ) != std::string::npos; } );
    };
    CHECK( has( "bad.nui:1: <box> に nope は書けません" ) );
    CHECK( has( "bad.nui:2: id \"a\" を2回書いています" ) );
    CHECK( has( "bad.nui:3: style: color の値 \"nope\" を読めません" ) );
    CHECK( has( "bad.nui:3: style: transition はここには書けません" ) );
    CHECK( has( "bad.nui:4: <box> に image は書けません" ) );
    CHECK( has( "template は一番外にだけ書けます" ) );
    CHECK( has( "開いていないタグ </slot>" ) );
    CHECK( has( "<text> が閉じていません" ) );
    CHECK( has( "<box> が閉じていません" ) );
    // 読めた所は残る(width は書く)
    const auto& outer = r.markup.elements()[ r.markup.roots()[ 0 ] ];
    REQUIRE( outer.children.size() >= 3 );
    CHECK( r.markup.elements()[ outer.children[ 1 ] ].style.has( style_property::width ) );

    CHECK( parse_markup( "ばらばらの文字 <box/>" ).errors == 1 );   // 一番外の文字
    CHECK( parse_markup( "<template>x</template>" ).errors >= 1 );   // name が無い
}

TEST_CASE( "UI のファイル: document に要素を作り、id で引け、テンプレートは何個でも作れる" )
{
    text_system text;
    document doc( text );
    doc.set_inline_image( "coin", 77, glm::vec2( 20.0f, 10.0f ) );
    const markup_parse_result r = parse_markup( sample );
    REQUIRE( r.errors == 0 );

    markup_instance instance = r.markup.instantiate( doc, doc.root() );
    REQUIRE( instance.roots().size() == 2 );
    const node panel = instance.find( "panel" );
    CHECK( panel == instance.root() );
    CHECK( doc.has_class( panel, "panel" ) );
    CHECK( doc.has_class( panel, "big" ) );
    const std::vector<node> parts = children_of( doc, panel );
    REQUIRE( parts.size() == 4 );
    doc.update( glm::vec2( 800.0f ), 1.0f );
    CHECK( doc.layout( parts[ 0 ] ).padding.left == 8.0f );   // style のスタイルは update() で重ねる(規則より強い)
    CHECK( doc.layout( parts[ 0 ] ).gap == glm::vec2( 3.0f ) );
    CHECK( doc.text( instance.find( "title" ) ) == "インベントリ <5> &" );
    CHECK( doc.text( doc.first_child( instance.find( "close" ) ) ) == "×" );
    CHECK( instance.find( "items" ) == parts[ 1 ] );
    CHECK( doc.text( instance.find( "desc" ) ) == "炎の剣\n2行目" );   // タグを除いた文字列
    const node coin = instance.find( "coin" );
    CHECK( coin.valid() );
    CHECK_FALSE( instance.find( "nope" ).valid() );
    CHECK( doc.text( instance.find( "combo" ) ) == "x" );

    // テンプレート: 作るたびに別の要素、id はその1回の中で引く
    const markup_instance a = r.markup.instantiate_template( "card", doc, instance.find( "items" ) );
    const markup_instance b = r.markup.instantiate_template( "card", doc, instance.find( "items" ) );
    CHECK( a.roots().size() == 2 );
    CHECK( a.find( "name" ) != b.find( "name" ) );
    CHECK( doc.has_class( a.find( "name" ), "card-name" ) );
    CHECK( children_of( doc, instance.find( "items" ) ).size() == 4 );
    CHECK( r.markup.instantiate_template( "nope", doc, doc.root() ).empty() );

    doc.update( glm::vec2( 800.0f ), 1.0f );
    CHECK( doc.bounds( coin ).size() == glm::vec2( 20.0f, 10.0f ) );   // 登録した画像の大きさ

    // 消すと子孫ごと消える
    instance.destroy( doc );
    CHECK_FALSE( doc.alive( panel ) );
    CHECK_FALSE( doc.alive( a.find( "name" ) ) );
    CHECK( instance.empty() );
    CHECK_FALSE( doc.first_child( doc.root() ).valid() );
}

TEST_CASE( "サンプルの UI のファイル(ui/inventory.nui)に間違いが無く、C++ が引く id とテンプレートがある" )
{
    const std::filesystem::path path = std::filesystem::path( NE_TEST_ASSETS ) / "ui/inventory.nui";
    const markup_parse_result parsed = parse_markup( test::read_text( path ), "inventory.nui" );
    CHECK( parsed.errors == 0 );
    text_system text;
    document doc( text );
    const markup_instance instance = parsed.markup.instantiate( doc, doc.root() );
    for( const char* id : { "panel", "count", "close", "tabs", "search", "items", "description", "toasts", "sort", "discard", "combo" } )
    {
        CHECK_MESSAGE( instance.find( id ).valid(), id );
    }
    for( const char* name : { "chip", "card", "toast" } )
    {
        CHECK_MESSAGE( parsed.markup.has_template( name ), name );
    }
}

TEST_CASE( "UI のファイル: <stylesheet src> は一番外にだけ書け、順に並ぶ。作った要素と要素の番号を相互に引ける" )
{
    const markup_parse_result parsed = parse_markup( R"(
        <stylesheet src="common.nss"/>
        <stylesheet src="ui/inventory.nss"/>
        <panel id="panel"><box id="inner"><stylesheet src="nested.nss"/></box></panel>
        <stylesheet/>
        <stylesheet src="x.nss" media="all"/>
    )" );
    REQUIRE( parsed.markup.stylesheets().size() == 3 );
    CHECK( parsed.markup.stylesheets()[ 0 ] == "common.nss" );
    CHECK( parsed.markup.stylesheets()[ 1 ] == "ui/inventory.nss" );
    CHECK( parsed.markup.stylesheets()[ 2 ] == "x.nss" );   // 知らない属性は書き間違い(要素は残す)
    CHECK( parsed.errors == 3 );                              // 中の stylesheet・src が無い・知らない属性

    // 書いてある所(エディタが書き換える。引用符の中)
    REQUIRE( parsed.stylesheet_links.size() == 3 );
    const std::string_view source = R"(
        <stylesheet src="common.nss"/>
        <stylesheet src="ui/inventory.nss"/>
        <panel id="panel"><box id="inner"><stylesheet src="nested.nss"/></box></panel>
        <stylesheet/>
        <stylesheet src="x.nss" media="all"/>
    )";
    for( std::size_t k = 0; k < 3; ++k )
    {
        const markup_stylesheet_link& link = parsed.stylesheet_links[ k ];
        CHECK( link.src == parsed.markup.stylesheets()[ k ] );
        CHECK( source.substr( link.offset, link.length ) == link.src );
        CHECK( source[ link.offset - 1 ] == '"' );
    }

    text_system text;
    document doc( text );
    markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    const auto elements = parsed.markup.elements();
    REQUIRE( elements.size() == 2 );
    for( u32 i = 0; i < elements.size(); ++i )
    {
        const node n = made.node_of( i );
        REQUIRE( n.valid() );
        CHECK( made.element_of( n ) == i );
    }
    CHECK( made.node_of( 0 ) == made.find( "panel" ) );
    CHECK_FALSE( made.element_of( doc.root() ) );
    made.destroy( doc );
    CHECK_FALSE( made.node_of( 0 ).valid() );
}

TEST_CASE( "UI のファイル: <image src> は assets/ からのパスで、その名前で登録した画像を使う(image より先)" )
{
    const markup_parse_result r = parse_markup( R"(<box><image id="a" src="textures/coin.png"/><image id="b" image="gem"/><box src="x"/></box>)", "src.nui" );
    CHECK( r.errors == 1 );   // box に src は書けない
    REQUIRE( r.markup.elements().size() >= 3 );
    CHECK( r.markup.elements()[ 1 ].source == "textures/coin.png" );
    CHECK( r.markup.elements()[ 1 ].image_name() == "textures/coin.png" );
    CHECK( r.markup.elements()[ 2 ].image_name() == "gem" );

    text_system text;
    document doc( text );
    doc.set_inline_image( "textures/coin.png", 5, glm::vec2( 16.0f, 8.0f ) );
    markup_instance instance = r.markup.instantiate( doc, doc.root() );
    doc.update( glm::vec2( 800.0f ), 1.0f );
    CHECK( doc.bounds( instance.find( "a" ) ).size() == glm::vec2( 16.0f, 8.0f ) );
    instance.destroy( doc );
}
