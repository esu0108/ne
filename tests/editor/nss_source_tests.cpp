// .nss を書き戻せる形で読む・変えた所だけ書き換える・要素に合う規則を勝つ順に並べる
// (engine/src/editor/nss_source.h・style_cascade.h)

#include "editor/nss_source.h"
#include "editor/style_cascade.h"
#include "ne/ui/document.h"
#include "ne/ui/text.h"

#include <doctest/doctest.h>

#include <string>

using namespace ne;

namespace
{
    constexpr std::string_view sheet = "$gap: 8px;\n"
                                       "/* 見出し { color: red; } */\n"
                                       ".panel {\n"
                                       "    width: 400px; // 幅\n"
                                       "    padding: $gap;\n"
                                       "}\n"
                                       "@keyframes fade { from { opacity: 0; } to { opacity: 1; } }\n"
                                       ".panel .title, #main { color: #fff; font-size: 14px }\n";
}

TEST_CASE( "nss_source: 規則・宣言・変数を位置と一緒に読む。コメントと @ の塊は飛ばす" )
{
    const editor::nss_source src = editor::nss_source::parse( sheet );
    REQUIRE( src.variables.size() == 1 );
    CHECK( src.variables[ 0 ].name == "gap" );
    CHECK( src.variables[ 0 ].value == "8px" );
    REQUIRE( src.rules.size() == 2 );

    const editor::nss_rule& panel = src.rules[ 0 ];
    CHECK( panel.selector == ".panel" );
    CHECK( panel.line == 3 );
    REQUIRE( panel.declarations.size() == 2 );
    CHECK( panel.declarations[ 0 ].name == "width" );
    CHECK( panel.declarations[ 0 ].value == "400px" );
    CHECK( panel.declarations[ 0 ].line == 4 );
    CHECK( sheet.substr( panel.declarations[ 0 ].value_begin, panel.declarations[ 0 ].value_end - panel.declarations[ 0 ].value_begin ) == "400px" );
    CHECK( panel.declarations[ 1 ].value == "$gap" );
    CHECK( src.expand( panel.declarations[ 1 ].value ) == "8px" );

    const editor::nss_rule& title = src.rules[ 1 ];
    CHECK( title.selector == ".panel .title, #main" );
    CHECK( title.selectors() == std::vector<std::string>{ ".panel .title", "#main" } );
    REQUIRE( title.declarations.size() == 2 );
    CHECK( title.declarations[ 1 ].value == "14px" );   // 最後の ; が無い
}

TEST_CASE( "nss_source: expand は同じ変数を何度でも置き換え、長い名前の一部は置き換えない" )
{
    const editor::nss_source src = editor::nss_source::parse( "$gap: 8px;\n$gap-x: 2px;\n" );
    CHECK( src.expand( "$gap-x $gap $gap" ) == "2px 8px 8px" );
    CHECK( src.expand( "$gapx $gap" ) == "$gapx 8px" );
}

TEST_CASE( "nss_source: 書き換えは変えた所だけ(コメントや空白はそのまま)" )
{
    const std::string text( sheet );
    const editor::nss_source src = editor::nss_source::parse( text );

    const std::string value = editor::nss_set_value( text, src.rules[ 0 ].declarations[ 0 ], "500px" );
    CHECK( value.find( "    width: 500px; // 幅\n" ) != std::string::npos );
    CHECK( value.size() == text.size() );

    const std::string selector = editor::nss_set_selector( text, src.rules[ 0 ], ".window" );
    CHECK( selector.find( ".window {\n" ) != std::string::npos );
    CHECK( selector.find( "/* 見出し { color: red; } */" ) != std::string::npos );

    const std::string added = editor::nss_add_declaration( text, src.rules[ 0 ], "height", "300px" );
    CHECK( added.find( "    padding: $gap;\n    height: 300px;\n}" ) != std::string::npos );
    const std::string added_inline = editor::nss_add_declaration( text, src.rules[ 1 ], "opacity", "0.5" );
    CHECK( added_inline.find( "font-size: 14px; opacity: 0.5; }" ) != std::string::npos );

    const std::string removed = editor::nss_remove_declaration( text, src.rules[ 0 ].declarations[ 1 ] );
    CHECK( removed.find( ".panel {\n    width: 400px; // 幅\n}\n" ) != std::string::npos );

    const std::string rule = editor::nss_add_rule( text, ".footer" );
    CHECK( rule.ends_with( "font-size: 14px }\n.footer { }\n" ) );
    const editor::nss_source after = editor::nss_source::parse( rule );
    REQUIRE( after.rules.size() == 3 );
    CHECK( after.rules[ 2 ].declarations.empty() );
    const std::string first = editor::nss_add_declaration( rule, after.rules[ 2 ], "height", "20px" );
    CHECK( first.ends_with( ".footer { height: 20px; }\n" ) );

    const std::string gone = editor::nss_remove_rule( text, src.rules[ 0 ] );
    CHECK( gone.find( ".panel {" ) == std::string::npos );
    CHECK( editor::nss_source::parse( gone ).rules.size() == 1 );
}

TEST_CASE( "style_cascade: 合う規則を勝つ順に並べ、上書きされた宣言と読めない宣言にマークを付ける" )
{
    ui::text_system text;
    ui::document doc{ text };
    const ui::node panel = doc.create( doc.root(), "panel" );
    const ui::node title = doc.create( panel, "title big" );

    const editor::nss_source a = editor::nss_source::parse( ".title { color: #fff; width: 10px; }\n"
                                                            ".panel .title { width: 20px; colr: red; }\n"
                                                            ".other { width: 1px; }\n" );
    const editor::nss_source b = editor::nss_source::parse( ".big { width: 30px; height: 5px; height: 6px; }\n" );
    const editor::nss_source* sources[] = { &a, &b };
    const std::vector<editor::matched_rule> rules = editor::match_style_rules( doc, title, sources );
    REQUIRE( rules.size() == 3 );
    // 詳しさ: .panel .title(2) > .big(1、後のシート) > .title(1)
    CHECK( rules[ 0 ].sheet == 0 );
    CHECK( rules[ 0 ].rule == 1 );
    CHECK( rules[ 1 ].sheet == 1 );
    CHECK( rules[ 2 ].sheet == 0 );
    CHECK( rules[ 2 ].rule == 0 );

    CHECK_FALSE( rules[ 0 ].declarations[ 0 ].overridden );   // width: 20px が勝つ
    CHECK( rules[ 0 ].declarations[ 1 ].invalid );             // colr
    CHECK( rules[ 1 ].declarations[ 0 ].overridden );          // .big の width
    CHECK( rules[ 1 ].declarations[ 1 ].overridden );          // 同じ規則の後の height に負ける
    CHECK_FALSE( rules[ 1 ].declarations[ 2 ].overridden );
    CHECK_FALSE( rules[ 2 ].declarations[ 0 ].overridden );    // color はここだけ
    CHECK( rules[ 2 ].declarations[ 1 ].overridden );

    // 規則 1 つだけ調べる
    editor::cascade_state state;
    const auto flags = editor::check_declarations( b, b.rules[ 0 ], state );
    REQUIRE( flags.size() == 3 );
    CHECK_FALSE( flags[ 0 ].overridden );
    CHECK( flags[ 1 ].overridden );
}

TEST_CASE( "nss_source: nss_set_property は同じ名前の最後の宣言を替え、無ければ足す。style 属性も同じ決まり" )
{
    const std::string text = ".a { padding: 4px; width: 10px; width: 12px; }\n";
    const editor::nss_source src = editor::nss_source::parse( text );
    CHECK( editor::nss_set_property( text, src.rules[ 0 ], "width", "20px" ) == ".a { padding: 4px; width: 10px; width: 20px; }\n" );
    CHECK( editor::nss_set_property( text, src.rules[ 0 ], "padding-right", "8px" ) ==
           ".a { padding: 4px; width: 10px; width: 12px; padding-right: 8px; }\n" );

    const std::vector<editor::nss_declaration> d = editor::nss_style_declarations( "width: 300px; padding: 2px" );
    REQUIRE( d.size() == 2 );
    CHECK( d[ 1 ].name == "padding" );
    CHECK( d[ 1 ].value == "2px" );
    CHECK( editor::nss_style_set_property( "", "width", "1px" ) == "width: 1px;" );
    CHECK( editor::nss_style_set_property( "width: 300px;", "width", "312px" ) == "width: 312px;" );
    CHECK( editor::nss_style_set_property( "width: 300px", "height", "5px" ) == "width: 300px; height: 5px;" );
    CHECK( editor::nss_style_set_property( "width: 300px;  ", "height", "5px" ) == "width: 300px; height: 5px;" );
}

TEST_CASE( "nss_source: update は 1 つの規則の中だけ変えたらその規則だけ読み直し、どの変え方でも全体を読んだのと同じ" )
{
    std::string text( sheet );
    editor::nss_source src = editor::nss_source::parse( text );
    // text を next に変え、update と parse を比べる(incremental: 規則だけ読み直したはず)
    const auto change = [ & ]( std::string next, bool incremental ) {
        const bool partial = src.update( text, next );
        text = std::move( next );
        CHECK( partial == incremental );
        CHECK( src == editor::nss_source::parse( text ) );
    };
    const auto rule_of = [ & ]( std::size_t index ) { return src.rules.at( index ); };

    // 値を替える(長さが変わる。後ろの規則の位置がずれる)
    change( editor::nss_set_value( text, rule_of( 0 ).declarations[ 0 ], "1280px" ), true );
    change( editor::nss_set_value( text, rule_of( 1 ).declarations[ 1 ], "9px" ), true );
    // 宣言を足す・消す(行が増える・減る。後ろの規則の行がずれる)
    change( editor::nss_add_declaration( text, rule_of( 0 ), "height", "20px" ), true );
    change( editor::nss_remove_declaration( text, rule_of( 0 ).declarations[ 1 ] ), true );
    change( editor::nss_add_declaration( text, rule_of( 1 ), "margin", "0" ), true );
    // 中身のコメント(閉じていれば中だけ)
    {
        std::string next = text;
        next.insert( rule_of( 0 ).open + 1, " /* 注 */" );
        change( std::move( next ), true );
    }
    // 終わらないコメント・} を足すと区切りが変わる: 全体
    {
        std::string next = text;
        next.insert( rule_of( 0 ).close, " /* 閉じない" );   // 後ろの } を隠す
        change( std::move( next ), false );
    }
    change( std::string( sheet ), false );
    {
        std::string next = text;
        next.insert( rule_of( 0 ).open + 1, " a: b; } .x { c: d;" );
        change( std::move( next ), false );
        CHECK( src.rules.size() == 3 );
    }
    {
        std::string next = text;
        next.insert( rule_of( 1 ).close, " // 行の終わりまで " );   // 同じ行の } を隠す
        change( std::move( next ), false );
    }
    change( std::string( sheet ), false );
    // 規則の足し・消し、セレクター、変数は全体
    change( editor::nss_add_rule( text, ".added" ), false );
    REQUIRE( src.rules.size() == 3 );
    change( editor::nss_add_declaration( text, rule_of( 2 ), "width", "1px" ), true );   // 足したばかりの規則の中
    change( editor::nss_remove_rule( text, rule_of( 0 ) ), false );
    change( editor::nss_set_selector( text, rule_of( 0 ), ".renamed" ), false );
    {
        std::string next = text;
        next.replace( next.find( "8px" ), 3, "12px" );   // 変数
        change( std::move( next ), false );
        CHECK( src.variables[ 0 ].value == "12px" );
    }
    {
        std::string next = "$extra: 1px;\n" + text;   // 変数を足す
        change( std::move( next ), false );
        CHECK( src.variables.size() == 2 );
    }
    change( text, true );   // 同じ
    // 最後の } が無い規則は全体
    change( text + ".open { a: b;", false );
    change( text + " c: d;", false );
}
