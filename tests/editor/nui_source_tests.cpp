// .nui を書き戻せる形で読む・変えた所だけ書き換える(engine/src/editor/nui_source.h)

#include "editor/nui_source.h"
#include "ne/ui/markup.h"

#include <doctest/doctest.h>

#include <string>

using namespace ne;

namespace
{
    constexpr std::string_view nui = R"(<!-- 見出し <box> -->
<stylesheet src="a.nss"/>
<panel id="root" class="panel">
  <box id="header">
    <text class="title">題 &amp; 名</text>
    <icon name="play"/>
  </box>
  <slot id="search"/>
  <box class="row">文字</box>
</panel>
<template name="card">
  <text id="name"/>
</template>
)";

    // markup と同じ順で、同じタグ
    void check_matches_markup( std::string_view text )
    {
        const ui::markup_parse_result parsed = ui::parse_markup( text );
        REQUIRE( parsed.errors == 0 );
        const editor::nui_source src = editor::nui_source::parse( text );
        REQUIRE( src.elements.size() == parsed.markup.elements().size() );
        for( std::size_t i = 0; i < src.elements.size(); ++i )
        {
            CHECK( src.elements[ i ].tag == parsed.markup.elements()[ i ].tag );
        }
    }
}

TEST_CASE( "nui_source: 要素を markup と同じ順に、位置・属性・親子と一緒に読む" )
{
    check_matches_markup( nui );
    const editor::nui_source src = editor::nui_source::parse( nui );
    REQUIRE( src.elements.size() == 8 );   // panel box text icon slot box (文字) text(テンプレート)
    CHECK( src.roots == std::vector<u32>{ 0 } );
    CHECK( src.elements[ 0 ].children == std::vector<u32>{ 1, 4, 5 } );
    CHECK( src.elements[ 0 ].attribute( "class" )->value == "panel" );
    CHECK( src.elements[ 2 ].raw_content() );
    CHECK( nui.substr( src.elements[ 2 ].open_end, src.elements[ 2 ].close_begin - src.elements[ 2 ].open_end ) == "題 &amp; 名" );
    CHECK( src.elements[ 6 ].loose_text );
    CHECK( nui.substr( src.elements[ 6 ].begin, src.elements[ 6 ].end - src.elements[ 6 ].begin ) == "文字" );
    CHECK( src.elements[ 6 ].parent == 5u );
    CHECK( src.elements[ 7 ].in_template );
    CHECK_FALSE( src.elements[ 7 ].parent );
    CHECK( src.subtree_size( 1 ) == 3 );
    CHECK( src.contains( 1, 3 ) );
    CHECK_FALSE( src.contains( 1, 4 ) );
    CHECK( src.elements[ 1 ].container() );
    CHECK_FALSE( src.elements[ 3 ].container() );
    CHECK( src.index_in_parent( 5 ) == 2 );
}

TEST_CASE( "nui_source: 属性と文字の書き換えは変えた所だけ" )
{
    const std::string text( nui );
    const editor::nui_source src = editor::nui_source::parse( text );

    CHECK( editor::nui_set_attribute( text, src.elements[ 0 ], "class", "panel big" ).find( "<panel id=\"root\" class=\"panel big\">" ) != std::string::npos );
    CHECK( editor::nui_set_attribute( text, src.elements[ 4 ], "class", "a\"b" ).find( "<slot id=\"search\" class=\"a&quot;b\"/>" ) != std::string::npos );
    CHECK( editor::nui_set_attribute( text, src.elements[ 1 ], "id", "" ).find( "  <box>\n" ) != std::string::npos );
    CHECK( editor::nui_set_text( text, src.elements[ 2 ], "A < B" ).find( "<text class=\"title\">A &lt; B</text>" ) != std::string::npos );
    CHECK( editor::nui_set_text( text, src.elements[ 6 ], "ちがう" ).find( "<box class=\"row\">ちがう</box>" ) != std::string::npos );
    CHECK( editor::nui_set_text( text, src.elements[ 7 ], "名前" ).find( "<text id=\"name\">名前</text>" ) != std::string::npos );
    const std::string removed = editor::nui_remove( text, src.elements[ 4 ] );
    CHECK( removed.find( "  </box>\n  <box class=\"row\">" ) != std::string::npos );
    CHECK( removed.find( "<!-- 見出し <box> -->" ) == 0 );
    check_matches_markup( removed );
}

TEST_CASE( "nui_source: 足す・動かす・複製は字下げを合わせる" )
{
    const std::string text( nui );
    const editor::nui_source src = editor::nui_source::parse( text );

    // 子の最後・前
    const std::string last = editor::nui_insert( text, src, { .parent = 1u, .index = 2 }, "<box/>" );
    CHECK( last.find( "    <icon name=\"play\"/>\n    <box/>\n  </box>" ) != std::string::npos );
    const std::string first = editor::nui_insert( text, src, { .parent = 0u, .index = 0 }, "<text>a</text>" );
    CHECK( first.find( "<panel id=\"root\" class=\"panel\">\n  <text>a</text>\n  <box id=\"header\">" ) != std::string::npos );
    // 子の無い要素: 閉じを開く
    const std::string inside = editor::nui_insert( text, src, { .parent = 4u, .index = 0 }, "<box/>" );
    CHECK( inside.find( "  <slot id=\"search\">\n    <box/>\n  </slot>\n" ) != std::string::npos );
    check_matches_markup( inside );

    // 動かす: header を panel の最後へ(子も一緒に、字下げを保って)
    const std::string moved = editor::nui_move( text, src, 1, { .parent = 0u, .index = 3 } );
    CHECK( moved.find( "  <box class=\"row\">文字</box>\n  <box id=\"header\">\n    <text class=\"title\">" ) != std::string::npos );
    check_matches_markup( moved );
    const editor::nui_place place = editor::nui_move_target( src, 1, { .parent = 0u, .index = 3 } );
    const editor::nui_source after = editor::nui_source::parse( moved );
    CHECK( after.elements[ after.siblings( place )[ place.index ] ].attribute( "id" )->value == "header" );
    // 子へ入れて深くする
    const std::string deeper = editor::nui_move( text, src, 4, { .parent = 1u, .index = 0 } );
    CHECK( deeper.find( "  <box id=\"header\">\n    <slot id=\"search\"/>\n    <text" ) != std::string::npos );
    // 自分の子孫には入れない
    CHECK( editor::nui_move( text, src, 1, { .parent = 2u, .index = 0 } ) == text );

    // 複製: 後ろに、id を消して
    const std::string copy = editor::nui_duplicate( text, src, 1 );
    CHECK( copy.find( "  </box>\n  <box>\n    <text class=\"title\">" ) != std::string::npos );
    check_matches_markup( copy );
}

TEST_CASE( "nui_source: テンプレートの一番外に足す・動かす・複製する(置く所の in_template)" )
{
    const std::string text = "<box id=\"a\"/>\n<template name=\"card\">\n  <box id=\"c\"/>\n</template>\n<template name=\"empty\"></template>\n";
    const editor::nui_source src = editor::nui_source::parse( text );
    REQUIRE( src.templates.size() == 2 );
    CHECK( src.templates[ 0 ].roots == std::vector<u32>{ 1 } );
    CHECK( src.place_of( 1 ) == editor::nui_place{ .index = 0, .in_template = 0u } );
    CHECK( src.place_of( 0 ) == editor::nui_place{ .index = 0 } );

    const std::string added = editor::nui_insert( text, src, { .index = 1, .in_template = 0u }, "<text>x</text>" );
    CHECK( added.find( "  <box id=\"c\"/>\n  <text>x</text>\n</template>" ) != std::string::npos );
    const std::string empty = editor::nui_insert( text, src, { .index = 0, .in_template = 1u }, "<box/>" );
    CHECK( empty.find( "<template name=\"empty\">\n  <box/>\n</template>" ) != std::string::npos );
    CHECK( editor::nui_source::parse( empty ).templates[ 1 ].roots.size() == 1 );

    const std::string copied = editor::nui_duplicate( text, src, 1 );
    CHECK( editor::nui_source::parse( copied ).templates[ 0 ].roots.size() == 2 );

    // 一番外の a をテンプレートの中へ
    const std::string moved = editor::nui_move( text, src, 0, { .index = 0, .in_template = 0u } );
    const editor::nui_source after = editor::nui_source::parse( moved );
    CHECK( after.roots.empty() );
    REQUIRE( after.templates[ 0 ].roots.size() == 2 );
    CHECK( after.elements[ after.templates[ 0 ].roots[ 0 ] ].attribute( "id" )->value == "a" );
    const editor::nui_place target = editor::nui_move_target( src, 0, { .index = 0, .in_template = 0u } );
    CHECK( after.elements[ after.siblings( target )[ target.index ] ].attribute( "id" )->value == "a" );
}

TEST_CASE( "nui_source: 入力のウィジェットも markup と同じ順に読む。checkbox・option の中は文字で、決まった子だけの dropdown などには足せない" )
{
    const std::string text = "<box><checkbox id=\"c\">影 <b></checkbox><dropdown><option value=\"a\">甲</option><option/></dropdown><slider/>"
                             "<tabs><page label=\"p\"><option>乙</option></page></tabs></box>";
    const editor::nui_source src = editor::nui_source::parse( text );
    const ui::markup m = ui::parse_markup( text, "a.nui", ui::markup_log::quiet ).markup;
    REQUIRE( src.elements.size() == m.elements().size() );
    for( std::size_t i = 0; i < src.elements.size(); ++i )
    {
        CHECK( src.elements[ i ].tag == m.elements()[ i ].tag );
        CHECK( src.elements[ i ].children == m.elements()[ i ].children );
    }
    CHECK( src.elements[ 1 ].raw_content() );
    CHECK_FALSE( src.elements[ 2 ].container() );   // dropdown
    CHECK( src.elements[ 3 ].raw_content() );
    CHECK_FALSE( src.elements[ 5 ].container() );   // slider
    CHECK( src.elements[ 7 ].container() );         // page
    CHECK( src.elements[ 8 ].container() );         // page の中の option はふつうのタグ
    CHECK( editor::nui_set_text( text, src.elements[ 3 ], "丙" ).find( "<option value=\"a\">丙</option>" ) != std::string::npos );
}
