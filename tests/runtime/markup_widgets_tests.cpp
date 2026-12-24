// .nui に書いた入力のウィジェット(ne/ui/markup.h の <slider> など)と、変数とのつなぎ方(ne/ui/markup_widgets.h)

#include "ne/core/log.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/markup_widgets.h"
#include "ne/ui/string_table.h"
#include "ne/ui/ui_root.h"

#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    const char* const settings_file = R"(
        <box class="form">
          <checkbox id="shadow" class="row wide">影を落とす</checkbox>
          <slider id="volume" min="0" max="100" step="5" value="40" style="width: 214px"/>
          <number-field id="speed" min="1" max="9" key-step="0.5" decimals="1" label="速さ"/>
          <text-field id="name" placeholder="名前" max-length="4" style="width: 100px; height: 24px"/>
          <dropdown id="mode" value="full"><option value="window">ウィンドウ</option><option value="full">全画面</option></dropdown>
          <radio-group id="quality"><option id="low">低い</option><option class="best" tooltip="重い">高い</option></radio-group>
          <progress-bar id="loading" value="0.25"/>
          <tabs id="pages">
            <page label="画面"><text id="first">1</text></page>
            <page id="sound" class="padded" label="音"><slider id="bgm"/></page>
          </tabs>
        </box>
    )";

    enum class level : u8
    {
        low,
        high,
    };

    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction input{ doc };
        ui_root popups{ text };
        markup_widgets widgets{ doc, input, popups };
        markup file;
        markup_instance view;

        fixture() { doc.edit_layout( doc.root() ).align_items = align::start; }

        markup_parse_result open( std::string_view source = settings_file )
        {
            markup_parse_result parsed = parse_markup( source, "settings.nui", markup_log::quiet );
            file = parsed.markup;
            view = file.instantiate( doc, doc.root(), &widgets );
            lay_out();
            return parsed;
        }
        void lay_out()
        {
            doc.update( glm::vec2( 800.0f, 600.0f ), 1.0f, 0.016f );
        }
        void frame( const platform::input_state& state )
        {
            input.process( state, {}, 0.016f );
            widgets.process();
            lay_out();
        }
        glm::vec2 center( node n ) const
        {
            const rect r = doc.bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }
        node find( std::string_view id ) const { return view.find( id ); }
        platform::input_state none() const { return at( glm::vec2( -10.0f ) ); }
    };
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: タグからウィジェットを作り、設定・クラス・スタイル・最初の値が付く" )
{
    const markup_parse_result parsed = open();
    CHECK( parsed.messages == std::vector<std::string>{} );

    REQUIRE( widgets.find<checkbox>( find( "shadow" ) ) );
    CHECK( doc.has_class( find( "shadow" ), "ne-checkbox" ) );
    CHECK( doc.has_class( find( "shadow" ), "row" ) );
    CHECK( doc.has_class( find( "shadow" ), "wide" ) );
    CHECK( widgets.find<slider>( find( "shadow" ) ) == nullptr );   // 種類が違う

    REQUIRE( widgets.find<slider>( find( "volume" ) ) );
    CHECK( widgets.find<slider>( find( "volume" ) )->value() == 40.0 );
    CHECK( doc.bounds( find( "volume" ) ).width() == doctest::Approx( 214.0f ) );
    CHECK( widgets.find<number_field>( find( "speed" ) )->value() == 1.0 );   // 0 は範囲の外なので min
    CHECK( widgets.find<dropdown>( find( "mode" ) )->selected() == 1 );
    CHECK( widgets.find<progress_bar>( find( "loading" ) )->value() == doctest::Approx( 0.25f ) );

    // 選択肢・ページにも id・クラスなどが付き、ページの中にもウィジェットを置ける
    const radio_group* quality = widgets.find<radio_group>( find( "quality" ) );
    REQUIRE( quality );
    CHECK( quality->item( 0 ) == find( "low" ) );
    CHECK( doc.has_class( quality->item( 0 ), "checked" ) );
    CHECK( doc.has_class( quality->item( 1 ), "best" ) );
    CHECK( doc.tooltip( quality->item( 1 ) ) == "重い" );
    const tabs* pages = widgets.find<tabs>( find( "pages" ) );
    REQUIRE( pages );
    CHECK( pages->page( 1 ) == find( "sound" ) );
    CHECK( doc.has_class( find( "sound" ), "padded" ) );
    CHECK( doc.parent( find( "bgm" ) ) == find( "sound" ) );
    CHECK( doc.parent( find( "first" ) ) == pages->page( 0 ) );

    // 並びは書いた順
    CHECK( doc.next_sibling( find( "shadow" ) ) == find( "volume" ) );
    CHECK( doc.next_sibling( find( "loading" ) ) == find( "pages" ) );
    // どの要素の番号からも、作った要素を引ける(dropdown の選択肢からは dropdown)
    for( u32 i = 0; i < file.elements().size(); ++i )
    {
        CHECK( view.node_of( i ).valid() );
    }
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: edit は、人が変えた値を読むまで残して変数に書き、変えていなければ変数の値を見せる" )
{
    open();
    bool shadow = true;
    float volume = 70.0f;
    int volume_int = 70;
    std::string name = "太郎";
    const auto bind = [ & ] {
        CHECK_FALSE( widgets.edit( find( "shadow" ), shadow ) );
        CHECK_FALSE( widgets.edit( find( "volume" ), volume ) );
        CHECK_FALSE( widgets.edit( find( "name" ), name ) );
    };
    bind();
    CHECK( widgets.find<checkbox>( find( "shadow" ) )->checked() );
    CHECK( widgets.find<slider>( find( "volume" ) )->value() == 70.0 );
    CHECK( widgets.find<text_field>( find( "name" ) )->text() == "太郎" );

    // 変えたフレームに読まなくても失わない
    frame( click_at( center( find( "shadow" ) ) ) );
    frame( none() );
    frame( none() );
    CHECK( shadow );
    CHECK( widgets.edit( find( "shadow" ), shadow ) );
    CHECK_FALSE( shadow );
    CHECK_FALSE( widgets.edit( find( "shadow" ), shadow ) );   // 1 回だけ

    // ゲームが変数を変えたら、見せる値もついてくる
    volume = 15.0f;
    bind();
    CHECK( widgets.find<slider>( find( "volume" ) )->value() == 15.0 );
    input.set_focus( find( "volume" ), input_source::keyboard );
    frame( with_key( none(), platform::key::right ) );
    CHECK( widgets.edit( find( "volume" ), volume ) );
    CHECK( volume == 20.0f );
    volume_int = 20;
    frame( none() );
    frame( with_key( none(), platform::key::right ) );
    CHECK( widgets.edit( find( "volume" ), volume_int ) );
    CHECK( volume_int == 25 );

    // 打っている間、同じ文字を書き直してキャレットを動かさない
    text_field& field = *widgets.find<text_field>( find( "name" ) );
    input.set_focus( field.box(), input_source::pointer );
    frame( none() );
    field.select( 0, 0 );
    frame( with_text( none(), "山" ) );
    CHECK( widgets.edit( find( "name" ), name ) );
    CHECK( name == "山太郎" );
    const u32 caret = field.caret();
    CHECK_FALSE( widgets.edit( find( "name" ), name ) );
    CHECK( field.caret() == caret );

    float loading = 0.6f;
    CHECK_FALSE( widgets.edit( find( "loading" ), loading ) );
    CHECK( widgets.find<progress_bar>( find( "loading" ) )->value() == doctest::Approx( 0.6f ) );
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: 選ぶウィジェットは value でつなぐ。省いた value は並びの番号で、数・列挙型につながる" )
{
    open();
    std::string mode = "window";
    level quality = level::high;
    u32 page = 1;
    CHECK_FALSE( widgets.edit( find( "mode" ), mode ) );
    CHECK_FALSE( widgets.edit( find( "quality" ), quality ) );
    CHECK_FALSE( widgets.edit( find( "pages" ), page ) );
    CHECK( widgets.find<dropdown>( find( "mode" ) )->selected() == 0 );
    radio_group& group = *widgets.find<radio_group>( find( "quality" ) );
    CHECK( group.selected() == 1 );
    tabs& pages = *widgets.find<tabs>( find( "pages" ) );
    CHECK( pages.selected() == 1 );
    lay_out();

    frame( click_at( center( group.item( 0 ) ) ) );
    CHECK( widgets.edit( find( "quality" ), quality ) );
    CHECK( quality == level::low );
    frame( click_at( center( pages.tab( 0 ) ) ) );
    CHECK( widgets.edit( find( "pages" ), page ) );
    CHECK( page == 0 );

    // 選択肢に無い値なら、どれも選んでいない見た目
    mode = "borderless";
    CHECK_FALSE( widgets.edit( find( "mode" ), mode ) );
    CHECK( mode == "borderless" );
    CHECK( widgets.find<dropdown>( find( "mode" ) )->selected() >= 2 );

    // 実行するまで決まらない選択肢
    widgets.set_options( find( "mode" ), { { "720", "1280 x 720" }, { "1080", "1920 x 1080" } } );
    int height = 1080;
    CHECK_FALSE( widgets.edit( find( "mode" ), height ) );
    CHECK( widgets.find<dropdown>( find( "mode" ) )->selected() == 1 );
    CHECK( widgets.find<dropdown>( find( "mode" ) )->items()[ 1 ] == "1920 x 1080" );
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: 要素の無い id・合わない型はログに 1 回だけ出し、変数は変えない" )
{
    open();
    int warnings = 0;
    float number = 3.0f;
    bool flag = true;
    std::string words = "x";
    int whole = 2;
    const log_subscription subscription( [ & ]( log_level l, std::string_view ) { warnings += l == log_level::warning ? 1 : 0; } );
    for( int i = 0; i < 3; ++i )
    {
        CHECK_FALSE( widgets.edit( find( "typo" ), number, "typo" ) );
        CHECK_FALSE( widgets.edit( find( "shadow" ), number, "shadow" ) );
        CHECK_FALSE( widgets.edit( find( "volume" ), flag, "volume" ) );
        CHECK_FALSE( widgets.edit( find( "volume" ), words, "volume" ) );
        CHECK_FALSE( widgets.edit( find( "first" ), number, "first" ) );   // ウィジェットでない
        CHECK_FALSE( widgets.edit( find( "bgm" ), whole, "bgm" ) );        // 整数に刻まない slider
    }
    CHECK( warnings == 6 );
    CHECK( number == 3.0f );
    CHECK( flag );
    CHECK( words == "x" );
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: 止めると入力を受けない。要素を消せばウィジェットも消える" )
{
    open();
    widgets.set_enabled( find( "shadow" ), false );
    bool shadow = false;
    frame( click_at( center( find( "shadow" ) ) ) );
    CHECK_FALSE( widgets.edit( find( "shadow" ), shadow ) );
    widgets.set_enabled( find( "shadow" ), true );
    frame( click_at( center( find( "shadow" ) ) ) );
    CHECK( widgets.edit( find( "shadow" ), shadow ) );

    // process() と update() の間に消しても、消えた要素に触らない(text_field は並べた後に呼ばれる)
    const node name = find( "name" );
    view.destroy( doc );
    lay_out();
    draw_list drawn;
    doc.paint( drawn );
    CHECK( widgets.find<text_field>( name ) == nullptr );
    frame( none() );

    open();   // 作り直してもまた使える
    CHECK( widgets.find<text_field>( find( "name" ) ) != nullptr );
    widgets.clear();
    CHECK_FALSE( doc.alive( find( "name" ) ) );
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: 見出し・選択肢・プレースホルダーの \"@キー\" を訳し、言語を変えると書き直す" )
{
    string_table strings;
    strings.load( "ja", "low = 低い\nhigh = 高い\nname = 名前\n" );
    strings.load( "en", "low = Low\nhigh = High\nname = Name\n" );
    strings.set_language( "ja" );
    markup_widgets localized( doc, input, popups, { .texts = &strings } );
    const markup choices = parse_markup( R"(<dropdown id="d"><option>@low</option><option>@high</option><option>@@x</option></dropdown><checkbox id="c">@name</checkbox>)" ).markup;
    view = choices.instantiate( doc, doc.root(), &localized );
    document_localizer localizer( doc, strings );
    localizer.apply( doc.root() );
    const dropdown& d = *localized.find<dropdown>( find( "d" ) );
    CHECK( d.items() == std::vector<std::string>{ "低い", "高い", "@x" } );
    const node label = doc.next_sibling( doc.first_child( find( "c" ) ) );
    CHECK( doc.text( label ) == "名前" );
    int selected = 1;
    (void)localized.edit( find( "d" ), selected );

    strings.set_language( "en" );
    localizer.refresh();
    localized.process();
    CHECK( d.items() == std::vector<std::string>{ "Low", "High", "@x" } );
    CHECK( d.selected() == 1 );
    CHECK( doc.text( doc.first_child( d.box() ) ) == "High" );
    CHECK( doc.text( label ) == "Name" );
    localized.set_options( find( "d" ), { { "1", "@name" } } );
    CHECK( d.items() == std::vector<std::string>{ "Name" } );
}

TEST_CASE_FIXTURE( fixture, "markup_widgets: 止めた text_field には打てず、キーも取らない。tabs は、全体を戻しても個別に止めた見出しは止まったまま" )
{
    open();
    const node name = find( "name" );
    text_field& field = *widgets.find<text_field>( name );
    input.set_focus( name, input_source::pointer );
    frame( with_text( none(), "a" ) );
    CHECK( field.text() == "a" );
    CHECK( input.wants_keyboard() );
    widgets.set_enabled( name, false );
    frame( with_text( none(), "b" ) );
    frame( click_at( center( name ) ) );
    frame( with_text( none(), "c" ) );
    CHECK( field.text() == "a" );
    CHECK_FALSE( input.wants_keyboard() );
    widgets.set_enabled( name, true );
    frame( click_at( glm::vec2( 700.0f, 500.0f ) ) );   // 続けて押すとダブルクリック(単語を選ぶ)になる
    frame( click_at( center( name ) ) );
    frame( with_text( none(), "d" ) );
    CHECK( field.text() == "da" );   // フォントが無いので、押した所は文字の頭

    tabs& pages = *widgets.find<tabs>( find( "pages" ) );
    pages.set_tab_enabled( 1, false );
    widgets.set_enabled( pages.box(), false );
    CHECK_FALSE( pages.enabled() );
    CHECK_FALSE( pages.tab_enabled( 0 ) );
    widgets.set_enabled( pages.box(), true );
    CHECK( pages.tab_enabled( 0 ) );
    CHECK_FALSE( pages.tab_enabled( 1 ) );
}

TEST_CASE_FIXTURE( fixture, "slider: set_range で範囲を替えると、値を収め直す(人が変えたことにはならない)" )
{
    open();
    slider& volume = *widgets.find<slider>( find( "volume" ) );
    volume.set_range( 0.0, 20.0 );
    CHECK( volume.value() == 20.0 );
    frame( none() );
    CHECK_FALSE( volume.changed() );
    frame( click_at( center( volume.box() ) ) );
    CHECK( volume.value() == 10.0 );
}

TEST_CASE( "UI のファイル: ウィジェットの書き間違いは理由を出す。option・page は親の外ではふつうのタグ" )
{
    const auto messages = []( std::string_view source ) { return parse_markup( source, "a.nui", markup_log::quiet ).messages; };
    CHECK( messages( "<slider min=\"a\"/>" ).size() == 1 );
    CHECK( messages( "<slider min=\"5\" max=\"1\"/>" ).size() == 1 );
    CHECK( messages( "<slider min=\"5\"/>" ).size() == 1 );   // 既定の max(1)より大きい
    CHECK( messages( "<slider min=\"0.5\"/>" ).empty() );
    CHECK( messages( "<number-field min=\"5\"/>" ).empty() );
    CHECK( messages( "<text-field min=\"5\"/>" ).size() == 1 );
    CHECK( messages( "<dropdown><option label=\"a\"/></dropdown>" ).size() == 1 );
    CHECK( messages( "<slider integer/>" ).size() == 1 );
    CHECK( messages( "<number-field integer/>" ).empty() );
    CHECK( messages( "<checkbox value=\"on\">a</checkbox>" ).size() == 1 );
    CHECK( messages( "<slider><box/></slider>" ).size() == 1 );
    CHECK( messages( "<dropdown><box/></dropdown>" ).size() == 1 );
    CHECK( messages( "<dropdown>文字</dropdown>" ).size() == 1 );
    CHECK( messages( "<dropdown value=\"c\"><option value=\"a\">A</option></dropdown>" ).size() == 1 );
    CHECK( messages( "<radio-group><option value=\"1\">A</option><option>B</option></radio-group>" ).size() == 1 );   // 省いた番号と重なる
    CHECK( messages( "<box min=\"1\"/>" ).size() == 1 );

    const markup m = parse_markup( "<page><option class=\"x\"><text>a</text></option></page>", "a.nui", markup_log::quiet ).markup;
    CHECK( m.elements()[ 0 ].kind == markup_kind::box );
    CHECK( m.elements()[ 1 ].kind == markup_kind::box );
    CHECK( m.elements()[ 1 ].classes == "option x" );

    // 書けないものを書いたまま作っても落ちない
    text_system text;
    document doc( text );
    interaction input( doc );
    ui_root popups( text );
    markup_widgets widgets( doc, input, popups );
    const markup broken = parse_markup( "<dropdown><box><text>a</text></box><option>b</option></dropdown><slider>x</slider><tabs/>", "a.nui", markup_log::quiet ).markup;
    CHECK( broken.instantiate( doc, doc.root(), &widgets ).roots().size() == 3 );
}
