// ui::text_field: 編集、キャレットの移動、選択、元に戻す、クリップボード、IME、ポインタ、スクロール。
// text_layout のキャレットの位置(stops)も。

#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "support/read_file.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/widgets.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string_view>

using namespace ne;
using namespace ne::ui;
using platform::key;
using platform::mouse_button;
using platform::text_event;

namespace
{
    using ne::test::read_file;

    const font& test_font()
    {
        static std::optional<font> f = [] {
            auto r = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE( r.has_value() );
            return std::optional<font>( std::move( r.value() ) );
        }();
        return *f;
    }

    struct memory_clipboard final : clipboard
    {
        std::string value;
        std::string text() override { return value; }
        void set_text( std::string_view utf8 ) override { value.assign( utf8 ); }
    };

    text_event typed( std::string_view text )
    {
        return { .type = text_event::kind::text, .text = std::string( text ) };
    }

    text_event pressed( key k, bool shift = false, bool control = false )
    {
        return { .type = text_event::kind::key, .pressed_key = k, .shift = shift, .control = control };
    }

    struct fixture
    {
        text_system text;
        font_library fonts;
        document doc{ text };
        interaction ui{ doc };
        memory_clipboard board;
        std::optional<text_field> field;

        explicit fixture( bool multiline = false, float width = 300.0f, u32 max_length = 0 )
        {
            fonts.add( "body", test_font() );
            doc.set_fonts( fonts );
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style box;
            box.width = length::px( width );
            box.height = length::px( multiline ? 100.0f : 30.0f );
            box.padding = edges::all( 4.0f );
            field.emplace( doc, ui, doc.root(), text_field_options{ .multiline = multiline, .max_length = max_length, .text = { .size = 16.0f }, .board = &board }, box );
            frame();
            ui.set_focus( field->box(), input_source::keyboard );
            frame();
        }

        // 1 フレーム(入力 → 編集 → 並べる → キャレット)
        void frame( platform::input_state input = {}, float dt = 0.016f )
        {
            ui.process( input, {}, dt );
            field->process();
            doc.update( glm::vec2( 1000.0f ), 1.0f );   // キャレットの位置も求める(document_component)
        }

        void send( std::initializer_list<text_event> events )
        {
            platform::input_state input;
            input.text_events = events;
            frame( input );
        }

        // 本文の位置の、画面の点(キャレットの中央)
        glm::vec2 point_of( u32 position ) const
        {
            const text_layout* layout = doc.text_layout_of( field->text_node() );
            const u32 line = layout->line_of( position );
            const glm::vec2 origin = doc.content_bounds( field->text_node() ).min;
            return origin + glm::vec2( layout->caret_x( position, line ), layout->lines()[ line ].top + layout->lines()[ line ].height * 0.5f );
        }

        void click( glm::vec2 p, bool shift = false )
        {
            platform::input_state input;
            input.cursor = p;
            input.cursor_inside = true;
            input.pointer_events = { { mouse_button::left, true, p }, { mouse_button::left, false, p } };
            if( shift )
            {
                input.keys_down.set( static_cast<u8>( key::shift ) );
            }
            frame( input );
        }
    };

    struct multiline_fixture : fixture
    {
        multiline_fixture() : fixture( true, 120.0f ) {}
    };
}

TEST_CASE( "text_layout: キャレットの位置は字の境目と行の終わり。折り返しの境目は次の行" )
{
    text_system text;
    const font* fonts[] = { &test_font() };
    const text_layout one = text.layout( "ab c", fonts, { .size = 20.0f } );
    REQUIRE( one.lines().size() == 1 );
    REQUIRE( one.stops().size() == 5 );   // a b 空白 c 終わり
    CHECK( one.stops()[ 0 ].x == 0.0f );
    CHECK( one.stops()[ 4 ].byte == 4 );
    CHECK( one.caret_x( 4, 0 ) > one.caret_x( 2, 0 ) );
    CHECK( one.position_at( glm::vec2( -10.0f, 5.0f ) ) == 0 );
    CHECK( one.position_at( glm::vec2( 1000.0f, 5.0f ) ) == 4 );
    CHECK( one.position_at( glm::vec2( one.caret_x( 2, 0 ) + 1.0f, 5.0f ) ) == 2 );

    const text_layout empty = text.layout( "", fonts, { .size = 20.0f } );
    REQUIRE( empty.lines().size() == 1 );
    CHECK( empty.stops().size() == 1 );

    // "日本語の文章" を 2 文字ずつに折り返す: 行の境目の位置は次の行の初め
    const text_layout wrapped = text.layout( "日本語の文章", fonts, { .size = 20.0f, .max_width = 45.0f } );
    REQUIRE( wrapped.lines().size() == 3 );
    CHECK( wrapped.lines()[ 1 ].first_byte == 6 );
    CHECK( wrapped.line_of( 6 ) == 1 );
    CHECK( wrapped.line_of( 18 ) == 2 );
    CHECK( wrapped.caret_x( 6, 1 ) == 0.0f );
    CHECK( wrapped.lines()[ 1 ].top == doctest::Approx( wrapped.lines()[ 0 ].height ) );
    CHECK( wrapped.position_at( glm::vec2( 0.0f, wrapped.lines()[ 2 ].top + 1.0f ) ) == 12 );

    const text_layout paragraphs = text.layout( "a\nb", fonts, { .size = 20.0f } );
    CHECK( paragraphs.line_of( 1 ) == 0 );   // '\n' の前は1行目の終わり
    CHECK( paragraphs.line_of( 2 ) == 1 );
}

TEST_CASE_FIXTURE( fixture, "入力・削除・移動・選択して置き換え" )
{
    CHECK( field->focused() );
    send( { typed( "abc" ) } );
    CHECK( field->text() == "abc" );
    CHECK( field->caret() == 3 );
    CHECK( field->changed() );

    send( { pressed( key::backspace ), pressed( key::left ), typed( "X" ) } );
    CHECK( field->text() == "aXb" );
    CHECK( field->caret() == 2 );

    send( { pressed( key::left, true ), pressed( key::left, true ) } );   // "aX" を選ぶ
    CHECK( field->selected_text() == "aX" );
    send( { typed( "Z" ) } );
    CHECK( field->text() == "Zb" );

    send( { pressed( key::home ), pressed( key::delete_key ), pressed( key::end ), pressed( key::right ) } );
    CHECK( field->text() == "b" );
    CHECK( field->caret() == 1 );

    send( { pressed( key::a, false, true ), pressed( key::backspace ) } );
    CHECK( field->text().empty() );
    send( { pressed( key::left ) } );
    CHECK_FALSE( field->changed() );
}

TEST_CASE_FIXTURE( fixture, "日本語は文字の境目で動き、Ctrl で単語ごとに動く・消す" )
{
    send( { typed( "日本語" ) } );
    send( { pressed( key::left ) } );
    CHECK( field->caret() == 6 );
    send( { pressed( key::backspace ) } );
    CHECK( field->text() == "日語" );

    field->set_text( "hello world, foo" );
    send( { pressed( key::left, false, true ) } );
    CHECK( field->caret() == 13 );   // "foo" の前
    send( { pressed( key::left, false, true ), pressed( key::left, false, true ) } );
    CHECK( field->caret() == 6 );    // ", " を越えて "world" の前
    send( { pressed( key::right, false, true ) } );
    CHECK( field->caret() == 11 );   // "world" の後("," の前)
    send( { pressed( key::end ), pressed( key::backspace, false, true ) } );
    CHECK( field->text() == "hello world, " );
}

TEST_CASE_FIXTURE( fixture, "元に戻す: 続けて入力したものは1回で戻り、移動すると区切る。やり直しもできる" )
{
    send( { typed( "ab" ) } );
    send( { typed( "c" ) } );
    send( { pressed( key::left ), typed( "X" ) } );
    CHECK( field->text() == "abXc" );
    send( { pressed( key::z, false, true ) } );
    CHECK( field->text() == "abc" );
    send( { pressed( key::z, false, true ) } );
    CHECK( field->text().empty() );
    send( { pressed( key::y, false, true ) } );
    CHECK( field->text() == "abc" );
    send( { pressed( key::z, true, true ) } );   // Ctrl+Shift+Z もやり直し
    CHECK( field->text() == "abXc" );
    CHECK( field->caret() == 3 );
}

TEST_CASE_FIXTURE( fixture, "クリップボード: コピー・切り取り・貼り付け。1行なら改行は空白、Enter は submitted" )
{
    send( { typed( "copy me" ), pressed( key::left, true, true ) } );
    send( { pressed( key::c, false, true ) } );
    CHECK( board.value == "me" );
    send( { pressed( key::x, false, true ) } );
    CHECK( field->text() == "copy " );
    board.value = "a\r\nb\tc";
    send( { pressed( key::v, false, true ) } );
    CHECK( field->text() == "copy a b c" );

    send( { pressed( key::enter ) } );
    CHECK( field->submitted() );
    CHECK( field->text() == "copy a b c" );
}

TEST_CASE( "文字の数の上限を超える分は入らない" )
{
    fixture f( false, 300.0f, 4 );
    f.send( { typed( "あいうえお" ) } );
    CHECK( f.field->text() == "あいうえ" );
    f.send( { pressed( key::left, true ), typed( "abc" ) } );   // 1文字選んで置き換え
    CHECK( f.field->text() == "あいうa" );
}

TEST_CASE_FIXTURE( multiline_fixture, "複数行: Enter で改行、↑ ↓ で x を保って行を移る、Home / End は行の中" )
{
    send( { typed( "aaaa" ), pressed( key::enter ), typed( "aa" ), pressed( key::enter ), typed( "aaaa" ) } );
    CHECK( field->text() == "aaaa\naa\naaaa" );
    send( { pressed( key::up ) } );   // 3 行目の終わりから、短い2行目の終わりへ
    CHECK( field->caret() == 7 );
    send( { pressed( key::up ) } );   // 保った x(3 行目の終わり)で1行目の終わりへ
    CHECK( field->caret() == 4 );
    send( { pressed( key::down ), pressed( key::down ) } );
    CHECK( field->caret() == 12 );    // x を保ったので3行目の終わりに戻る
    send( { pressed( key::home ) } );
    CHECK( field->caret() == 8 );
    send( { pressed( key::up, true ) } );
    CHECK( field->selected_text() == "aa\n" );
    send( { pressed( key::up ), pressed( key::up ) } );
    CHECK( field->caret() == 0 );     // 一番上の行から ↑ で先頭へ
}

TEST_CASE_FIXTURE( fixture, "IME: 変換中の文字列はキャレットに差し込んで表示し、確定すると本文に入る。選んでいた範囲は消える" )
{
    send( { typed( "abc" ), pressed( key::left, true ) } );   // "c" を選ぶ
    platform::input_state composing;
    composing.composition = { .text = "にほん", .caret = 9, .target_begin = 0, .target_end = 9 };
    frame( composing );
    CHECK( field->composing() );
    CHECK( field->text() == "ab" );
    CHECK( doc.text( field->text_node() ) == "abにほん" );
    const float before = field->caret_rect().min.x;

    frame( composing );   // 変換中は同じ状態が続く(変換中のキーは IME が使うので text_events に来ない)
    CHECK( field->text() == "ab" );

    platform::input_state commit;
    commit.text_events = { typed( "日本" ) };
    frame( commit );
    CHECK_FALSE( field->composing() );
    CHECK( field->text() == "ab日本" );
    CHECK( doc.text( field->text_node() ) == "ab日本" );
    CHECK( field->caret() == 8 );
    CHECK( field->caret_rect().min.x < before );   // "日本" は "にほん" より短い
}

TEST_CASE_FIXTURE( fixture, "ポインタ: 押した位置へ、Shift で広げる、ドラッグで選ぶ、ダブルクリックで単語" )
{
    field->set_text( "hello world" );
    frame();
    click( point_of( 2 ) );
    CHECK( field->caret() == 2 );
    CHECK_FALSE( field->has_selection() );

    frame( {}, 1.0f );   // ダブルクリックにならないよう間を空ける
    click( point_of( 8 ), true );
    CHECK( field->anchor() == 2 );
    CHECK( field->caret() == 8 );

    frame( {}, 1.0f );
    platform::input_state down;
    down.cursor = point_of( 0 );
    down.cursor_inside = true;
    down.pointer_events = { { mouse_button::left, true, down.cursor } };
    down.buttons_down.set( 0 );
    frame( down );
    platform::input_state drag = down;
    drag.pointer_events.clear();
    drag.cursor = point_of( 5 );
    frame( drag );
    CHECK( field->selected_text() == "hello" );
    platform::input_state up;
    up.cursor = drag.cursor;
    up.cursor_inside = true;
    up.pointer_events = { { mouse_button::left, false, drag.cursor } };
    frame( up );

    frame( {}, 1.0f );
    click( point_of( 8 ) );
    click( point_of( 8 ) );
    CHECK( field->selected_text() == "world" );
}

TEST_CASE( "1行がはみ出したら、キャレットが見えるよう枠の中を横にずらす" )
{
    fixture f( false, 60.0f );
    f.send( { typed( "a long line of text that does not fit" ) } );
    const rect view = f.doc.content_bounds( f.field->box() );
    CHECK( f.doc.scroll( f.field->box() ).x > 0.0f );
    CHECK( f.field->caret_rect().max.x <= view.max.x + f.field->caret_rect().width() );   // 終わりではキャレットの半分が余白に掛かる
    CHECK( f.field->caret_rect().min.x >= view.min.x - 0.01f );

    f.send( { pressed( key::home ) } );
    CHECK( f.doc.scroll( f.field->box() ).x == 0.0f );
}

TEST_CASE_FIXTURE( fixture, "入力フィールドにフォーカスがある間、矢印・Enter・Space はフォーカスの移動や決定に使わない(Tab は使う)" )
{
    layout_style l;
    l.width = length::px( 50.0f );
    l.height = length::px( 50.0f );
    visual_style v;
    v.focusable = true;
    const node other = doc.create( doc.root(), l, v );
    frame();

    platform::input_state input;
    input.keys_pressed.set( static_cast<u8>( key::down ) );
    input.keys_down.set( static_cast<u8>( key::down ) );
    input.keys_pressed.set( static_cast<u8>( key::space ) );
    input.text_events = { pressed( key::down ), typed( " " ) };
    frame( input );
    CHECK( field->focused() );
    CHECK( field->text() == " " );
    CHECK_FALSE( ui.clicked( field->box() ) );

    platform::input_state tab;
    tab.keys_pressed.set( static_cast<u8>( key::tab ) );
    frame( tab );
    CHECK( ui.focused( other ) );
    CHECK_FALSE( field->focused() );
}

TEST_CASE( "IME: 変換中のままほかのフィールドへフォーカスが移ると、変換中の文字列は元のフィールドに確定し、次のフィールドは残った変換を使わない" )
{
    text_system text;
    font_library fonts;
    fonts.add( "body", test_font() );
    document doc( text );
    interaction ui_input( doc );
    doc.set_fonts( fonts );
    doc.edit_layout( doc.root() ).align_items = align::start;
    layout_style box;
    box.width = length::px( 200.0f );
    box.height = length::px( 30.0f );
    text_field a( doc, ui_input, doc.root(), {}, box );
    text_field b( doc, ui_input, doc.root(), {}, box );
    const auto frame = [ & ]( const platform::input_state& input ) {
        ui_input.process( input, {}, 0.016f );
        a.process();
        b.process();
        doc.update( glm::vec2( 1000.0f ), 1.0f );
    };
    frame( {} );
    ui_input.set_focus( a.box(), input_source::keyboard );
    frame( {} );   // フォーカスを得てから変換を始める
    platform::input_state composing;
    composing.composition = { .text = "かな", .caret = 6 };
    frame( composing );
    CHECK( a.composing() );
    CHECK( a.text().empty() );

    // b を押す(IME にはまだ変換中の文字列が残っている)
    ui_input.set_focus( b.box(), input_source::pointer );
    frame( composing );
    CHECK( a.text() == "かな" );   // 元のフィールドに確定
    CHECK( a.committed_composition() );
    CHECK( a.changed() );
    CHECK_FALSE( b.composing() );   // 残った変換は使わない
    CHECK_FALSE( b.committed_composition() );

    // 呼ぶ側が IME の変換を捨てた後は、b で普通に変換できる
    frame( {} );
    CHECK_FALSE( a.committed_composition() );
    platform::input_state next;
    next.composition = { .text = "あ", .caret = 3 };
    frame( next );
    CHECK( b.composing() );
    CHECK( a.text() == "かな" );
}

TEST_CASE_FIXTURE( fixture, "text_field は document を通して IME の位置を答える(interaction のレイヤーの形)" )
{
    REQUIRE( field->focused() );
    const std::optional<rect> area = ui.text_input_area();
    REQUIRE( area );
    CHECK( area->min == field->caret_rect().min );
    CHECK( area->max == field->caret_rect().max );
    CHECK( ui.wants_keyboard() );
    ui.set_focus( {} );
    frame();
    CHECK_FALSE( field->focused() );
    CHECK_FALSE( ui.text_input_area() );
    CHECK_FALSE( ui.wants_keyboard() );
}

namespace
{
    // 描いた字の色(どの字も同じ色のとき。字が無いか、色が混ざっていれば std::nullopt)
    std::optional<u32> glyph_color( const document& doc )
    {
        draw_list list;
        doc.paint( list );
        std::optional<u32> found;
        for( const auto& p : list.primitives() )
        {
            if( p.kind == shader::ui_kind_glyph )
            {
                if( found && *found != p.color )
                {
                    return std::nullopt;
                }
                found = p.color;
            }
        }
        return found;
    }

    // 描いた四角のうち、キャレット(一番最後の四角)の色と、その手前に重ねた四角(選択範囲か、変換中の下線)の色
    struct overlay_colors
    {
        u32 caret = 0;
        u32 under = 0;
    };

    overlay_colors overlay_of( const document& doc )
    {
        draw_list list;
        doc.paint( list );
        overlay_colors out;
        for( const auto& p : list.primitives() )
        {
            if( p.kind == shader::ui_kind_box )
            {
                out = { .caret = p.color, .under = out.caret };
            }
        }
        return out;
    }

    // 読んだスタイルシート(document より長く生かす)
    struct test_sheet
    {
        style_sheet sheet;
        explicit test_sheet( std::string_view source ) { CHECK( parse_style_sheet( source, sheet, "test.nss" ).messages.empty() ); }
    };

    constexpr color red = color::rgb( 0xFF0000 );
    constexpr color green = color::rgb( 0x00FF00 );
    constexpr color blue = color::rgb( 0x0000FF );
}

TEST_CASE( "text_field の色: キャレット・選択範囲・変換中の下線はスタイルに従い、auto のキャレットは文字の色" )
{
    const test_sheet sheet( ".form { color: #ff0000; selection-color: #00ff00; }" );
    const test_sheet carets( ".form { caret-color: #0000ff; }" );
    const test_sheet automatic( ".ne-text-field { caret-color: auto; selection-color: auto; }" );   // 先祖の色を打ち消す
    fixture f;
    f.field->set_text( "abc" );
    f.field->select_all();
    f.frame();
    // どこにも書かなければ、文字とキャレットは白、選択範囲は既定の色
    CHECK( glyph_color( f.doc ) == color::white().packed() );
    CHECK( overlay_of( f.doc ).caret == color::white().packed() );
    CHECK( overlay_of( f.doc ).under == color::rgba( 0x7F5AF080 ).packed() );

    f.doc.add_style_sheet( sheet.sheet );
    f.doc.add_class( f.doc.root(), "form" );
    f.frame();
    CHECK( glyph_color( f.doc ) == red.packed() );
    CHECK( overlay_of( f.doc ).caret == red.packed() );
    CHECK( overlay_of( f.doc ).under == green.packed() );

    f.doc.add_style_sheet( carets.sheet );
    f.frame();
    CHECK( glyph_color( f.doc ) == red.packed() );
    CHECK( overlay_of( f.doc ).caret == blue.packed() );
    f.doc.add_style_sheet( automatic.sheet );
    f.frame();
    CHECK( overlay_of( f.doc ).caret == red.packed() );
    CHECK( overlay_of( f.doc ).under == color::rgba( 0x7F5AF080 ).packed() );

    platform::input_state composing;
    composing.composition = { .text = "かな", .caret = 6 };
    f.frame( composing );
    CHECK( overlay_of( f.doc ).under == red.with_alpha( 0.8f ).packed() );
}

TEST_CASE( "text_field の色: オプションに書いた色はスタイルより強い" )
{
    const test_sheet sheet( ".form { color: #ffffff; caret-color: #ffffff; selection-color: #ffffff; } "
                            ".ne-text-field-text, .ne-text-field-placeholder { color: #ffffff; }" );
    fixture f;
    f.field.emplace( f.doc, f.ui, f.doc.root(),
                     text_field_options{ .placeholder = "abc", .text_color = red, .placeholder_color = green, .caret = blue, .selection = green } );
    f.doc.add_style_sheet( sheet.sheet );
    f.doc.add_class( f.doc.root(), "form" );
    f.ui.set_focus( f.field->box(), input_source::keyboard );
    f.frame();
    CHECK( glyph_color( f.doc ) == green.packed() );
    CHECK( overlay_of( f.doc ).caret == blue.packed() );
    f.send( { typed( "x" ) } );
    f.field->select_all();
    CHECK( glyph_color( f.doc ) == red.packed() );
    CHECK( overlay_of( f.doc ).under == green.packed() );
}

TEST_CASE( "text_field のプレースホルダー: 先祖や文字の要素に color があっても薄い色で出し、クラスで変えられる。キャレットは文字の色のまま" )
{
    const test_sheet sheet( ".form { color: #0000ff; } .ne-text-field-text { color: #ff0000; }" );
    const test_sheet placeholder( ".ne-text-field-placeholder { color: #00ff00; }" );
    fixture f;
    f.field->set_placeholder( "abc" );
    f.doc.add_style_sheet( sheet.sheet );
    f.doc.add_class( f.doc.root(), "form" );
    f.frame();
    CHECK( f.doc.has_class( f.field->box(), "empty" ) );
    CHECK( glyph_color( f.doc ) == color::rgba( 0xFFFFFF59 ).packed() );
    CHECK( overlay_of( f.doc ).caret == red.packed() );
    f.doc.add_style_sheet( placeholder.sheet );
    f.frame();
    CHECK( glyph_color( f.doc ) == green.packed() );

    // 変換中も、打った後も、プレースホルダーは出ない
    platform::input_state composing;
    composing.composition = { .text = "かな", .caret = 6 };
    f.frame( composing );
    CHECK( glyph_color( f.doc ) == red.packed() );
    f.frame();
    CHECK( glyph_color( f.doc ) == green.packed() );
    f.send( { typed( "x" ) } );
    CHECK_FALSE( f.doc.has_class( f.field->box(), "empty" ) );
    CHECK( glyph_color( f.doc ) == red.packed() );
}

TEST_CASE( "text_field のプレースホルダー: 文字と同じ位置から始まり、複数行なら枠の幅で折り返す" )
{
    for( const bool multiline : { false, true } )
    {
        CAPTURE( multiline );
        fixture f( multiline, 80.0f );
        const std::string words = "aaaa bbbb cccc dddd eeee";
        const auto first_glyph_and_bottom = [ & ] {
            draw_list list;
            f.doc.paint( list );
            glm::vec3 out( -1.0f );
            for( const auto& p : list.primitives() )
            {
                if( p.kind == shader::ui_kind_glyph )
                {
                    out = out.x < 0.0f ? glm::vec3( p.rect.x, p.rect.y, p.rect.w ) : glm::vec3( out.x, out.y, std::max( out.z, p.rect.w ) );
                }
            }
            return out;
        };
        f.field->set_placeholder( words );
        f.frame();
        const rect empty_caret = f.field->caret_rect();
        const glm::vec3 placeholder = first_glyph_and_bottom();
        f.field->set_text( words );
        f.field->select( 0, 0 );
        f.frame();
        const glm::vec3 written = first_glyph_and_bottom();
        REQUIRE( written.x >= 0.0f );
        CHECK( placeholder.x == doctest::Approx( written.x ) );
        CHECK( placeholder.y == doctest::Approx( written.y ) );
        CHECK( placeholder.z == doctest::Approx( written.z ) );   // 同じ行の数
        CHECK( f.field->caret_rect().min.x == doctest::Approx( empty_caret.min.x ) );
        CHECK( f.field->caret_rect().min.y == doctest::Approx( empty_caret.min.y ) );
    }
}

TEST_CASE( "text_field の空のときのキャレットの高さ: 先祖から受け継いだ字の大きさで決まる" )
{
    const test_sheet sheet( ".form { font-size: 40px; line-height: 1.5; }" );
    fixture f;
    f.field.emplace( f.doc, f.ui, f.doc.root() );
    f.doc.add_style_sheet( sheet.sheet );
    f.doc.add_class( f.doc.root(), "form" );
    f.frame();
    CHECK( f.field->caret_rect().height() == doctest::Approx( 60.0f ) );
}

TEST_CASE( "number_field: .ne-number に書いた文字の色と大きさが、見せている値と打ち込み中の文字の両方に効く" )
{
    const test_sheet sheet( ".ne-number { color: #ff0000; font-size: 14px; font-weight: 700; }" );
    text_system text;
    font_library fonts;
    fonts.add( "body", test_font() );
    document doc{ text };
    doc.set_fonts( fonts );
    interaction ui{ doc };
    doc.add_style_sheet( sheet.sheet );
    layout_style box;
    box.width = length::px( 120.0f );
    number_field number( doc, ui, doc.root(), {}, box );
    number.set_value( 12.0 );
    const auto frame = [ & ]( const platform::input_state& input ) {
        ui.process( input, {}, 0.016f );
        number.process();
        doc.update( glm::vec2( 400.0f ), 1.0f );
    };
    // 文字の要素のスタイル(値の文字と、打ち込みのフィールドの中の文字)
    const node value = doc.first_child( number.box() );
    const node field_text = doc.first_child( doc.first_child( doc.next_sibling( value ) ) );
    frame( {} );
    CHECK( glyph_color( doc ) == red.packed() );
    REQUIRE( doc.text_settings( value ) );
    REQUIRE( doc.text_settings( field_text ) );
    for( const node n : { value, field_text } )
    {
        CHECK( doc.text_settings( n )->size == 14.0f );
        CHECK( doc.text_settings( n )->weight == 700.0f );
    }

    platform::input_state click;
    click.cursor = glm::vec2( 60.0f, 11.0f );
    click.cursor_inside = true;
    click.pointer_events = { { mouse_button::left, true, click.cursor }, { mouse_button::left, false, click.cursor } };
    frame( click );
    frame( {} );
    CHECK( number.editing() );
    CHECK( glyph_color( doc ) == red.packed() );
    CHECK( overlay_of( doc ).caret == red.packed() );
    CHECK( overlay_of( doc ).under == color::rgba( 0x4C8DFF66 ).packed() );   // 組み込みの選択範囲の色
}
