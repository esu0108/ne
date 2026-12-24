// ラジオボタンの組・タブ・キーボードとゲームパッドで使う数のフィールドとドロップダウン(ne/ui/widgets.h)、確かめる窓(ne/ui/confirm_dialog.h)、フォーカスを動かす範囲(interaction::set_focus_scope)

#include "ne/ui/confirm_dialog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/widgets.h"

#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction input{ doc };

        fixture() { doc.edit_layout( doc.root() ).align_items = align::start; }

        void lay_out() { doc.update( glm::vec2( 800.0f, 600.0f ), 1.0f, 0.016f ); }
        glm::vec2 center( node n ) const
        {
            const rect r = doc.bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }
        // 入力 → ウィジェット → 並べる
        template <class... Widgets>
        void frame( const platform::input_state& state, Widgets&... widgets )
        {
            input.process( state, {}, 0.016f );
            ( widgets.process(), ... );
            lay_out();
        }
        platform::input_state key( platform::key k ) const { return with_key( at( glm::vec2( -10.0f ) ), k ); }
        platform::input_state none() const { return at( glm::vec2( -10.0f ) ); }

        node button( glm::vec2 place )
        {
            layout_style l;
            l.position = position::absolute;
            l.inset.left = place.x;
            l.inset.top = place.y;
            l.width = l.height = length::px( 20.0f );
            visual_style v;
            v.focusable = true;
            return doc.create( doc.root(), l, v );
        }
    };
}

TEST_CASE_FIXTURE( fixture, "radio_group: 押したもの 1 つだけが選ばれ、選んであるものを押しても変わったことにならない" )
{
    radio_group g( doc, input, doc.root(), { "a", "b", "c" }, 1 );
    lay_out();
    CHECK( g.selected() == 1 );
    CHECK( doc.has_class( g.item( 1 ), "checked" ) );
    frame( click_at( center( g.item( 2 ) ) ), g );
    CHECK( g.changed() );
    CHECK( g.selected() == 2 );
    CHECK_FALSE( doc.has_class( g.item( 1 ), "checked" ) );
    CHECK( doc.has_class( g.item( 2 ), "checked" ) );
    frame( click_at( center( g.item( 2 ) ) ), g );
    CHECK_FALSE( g.changed() );

    // キーで移って決める
    frame( key( platform::key::up ), g );
    CHECK( input.focused( g.item( 1 ) ) );
    CHECK( g.selected() == 2 );
    frame( none(), g );
    frame( key( platform::key::enter ), g );
    CHECK( g.selected() == 1 );

    g.set_selected( 0 );
    frame( none(), g );
    CHECK_FALSE( g.changed() );
    CHECK( g.selected() == 0 );
}

TEST_CASE_FIXTURE( fixture, "radio_group: 選択肢ごと・全体で止められる。全体を戻しても、個別に止めたものは止まったまま" )
{
    radio_group g( doc, input, doc.root(), { "a", "b", "c" } );
    g.set_item_enabled( 1, false );
    lay_out();
    frame( click_at( center( g.item( 1 ) ) ), g );
    CHECK( g.selected() == 0 );
    g.set_enabled( false );
    frame( click_at( center( g.item( 2 ) ) ), g );
    CHECK( g.selected() == 0 );
    g.set_enabled( true );
    CHECK( ( doc.state( g.item( 1 ) ) & state_bit::disabled ) != 0 );
    CHECK( ( doc.state( g.item( 2 ) ) & state_bit::disabled ) == 0 );
    frame( click_at( center( g.item( 2 ) ) ), g );
    CHECK( g.selected() == 2 );
}

TEST_CASE_FIXTURE( fixture, "tabs: 選んだページだけが場所を取り、中の要素は残る。step は止めた見出しを飛ばして端で回る" )
{
    tabs t( doc, input, doc.root(), { "画面", "音", "操作" } );
    layout_style l;
    l.width = length::px( 50.0f );
    l.height = length::px( 40.0f );
    const node first = doc.create( t.page( 0 ), l );
    visual_style v;
    v.focusable = true;
    const node second = doc.create( t.page( 1 ), l, v );
    lay_out();
    CHECK( doc.layout( t.page( 0 ) ).display != display::none );
    CHECK( doc.layout( t.page( 1 ) ).display == display::none );
    frame( click_at( center( t.tab( 1 ) ) ), t );
    CHECK( t.changed() );
    CHECK( t.selected() == 1 );
    CHECK( doc.layout( t.page( 0 ) ).display == display::none );
    CHECK( doc.bounds( second ).height() == 40.0f );
    CHECK( doc.alive( first ) );

    // ページの中を選んでいて隠れたら、新しい見出しへ
    input.set_focus( second, input_source::keyboard );
    t.set_tab_enabled( 2, false );
    t.step( 1 );
    CHECK( t.selected() == 0 );
    CHECK( t.changed() );
    CHECK( input.focused( t.tab( 0 ) ) );
    t.step( -1 );
    CHECK( t.selected() == 1 );
    frame( click_at( center( t.tab( 2 ) ) ), t );
    CHECK( t.selected() == 1 );
    CHECK_FALSE( t.changed() );
}

TEST_CASE_FIXTURE( fixture, "フォーカスの範囲: 中だけを動き、設定で切っていても効く。外を押しても外れない。範囲の要素が消えれば戻る" )
{
    const node outside = button( { 10, 10 } );
    const node box = doc.create( doc.root() );
    layout_style l;
    l.width = l.height = length::px( 20.0f );
    visual_style v;
    v.focusable = true;
    const node a = doc.create( box, l, v );
    const node b = doc.create( box, l, v );
    lay_out();
    input.set_navigation( false, false );
    frame( key( platform::key::tab ) );
    CHECK_FALSE( input.focus().valid() );
    CHECK_FALSE( input.wants_keyboard() );

    input.set_focus_scope( box );
    CHECK( input.wants_keyboard() );
    for( const node expected : { a, b, a } )
    {
        frame( key( platform::key::tab ) );
        CHECK( input.focused( expected ) );
        frame( none() );
    }
    frame( click_at( center( outside ) ) );
    CHECK( input.focused( a ) );
    frame( click_at( glm::vec2( 700.0f, 500.0f ) ) );
    CHECK( input.focused( a ) );

    doc.destroy( box );
    CHECK_FALSE( input.focus_scope().valid() );
    frame( key( platform::key::tab ) );
    CHECK_FALSE( input.focus().valid() );   // 設定どおり、また効かない
}

TEST_CASE_FIXTURE( fixture, "confirm_dialog: 押したボタンの番号を返して閉じ、開く前に選んでいた要素へ戻る。後ろは押せない" )
{
    const node behind = button( { 10, 10 } );
    confirm_dialog d( doc, input );
    lay_out();
    input.set_focus( behind );
    d.open( { .title = "題", .message = "文", .buttons = { "はい", "いいえ" }, .accept = 0, .cancel = 1 } );
    lay_out();
    REQUIRE( d.is_open() );
    CHECK( input.focused( d.button( 0 ) ) );
    CHECK( doc.bounds( d.box() ).size() == glm::vec2( 800.0f, 600.0f ) );
    frame( click_at( glm::vec2( 20.0f ) ), d );
    CHECK_FALSE( input.clicked( behind ) );
    CHECK( input.wants_pointer() );
    CHECK( d.is_open() );
    CHECK( input.focused( d.button( 0 ) ) );

    frame( click_at( center( d.button( 1 ) ) ), d );
    CHECK( d.chosen() == std::optional<u32>( 1 ) );
    CHECK_FALSE( d.is_open() );
    CHECK( input.focused( behind ) );
    CHECK_FALSE( input.focus_scope().valid() );
    frame( click_at( glm::vec2( 20.0f ) ), d );
    CHECK( input.clicked( behind ) );
    CHECK_FALSE( d.chosen() );
}

TEST_CASE_FIXTURE( fixture, "confirm_dialog: Enter は選んでいるボタン、Esc は cancel。同じ Esc は後ろの画面に届かない" )
{
    confirm_dialog d( doc, input );
    input.set_navigation( false, false );
    const auto open = [ & ]( std::optional<u32> focus ) {
        d.open( { .message = "文", .buttons = { "消す", "やめる" }, .accept = 0, .cancel = 1, .focus = focus } );
        lay_out();
        frame( none(), d );
    };
    open( std::nullopt );
    frame( key( platform::key::enter ), d );
    CHECK( d.chosen() == std::optional<u32>( 0 ) );
    frame( none(), d );
    open( 1 );
    frame( key( platform::key::enter ), d );
    CHECK( d.chosen() == std::optional<u32>( 1 ) );
    frame( none(), d );
    open( 0 );
    frame( key( platform::key::escape ), d );
    CHECK( d.chosen() == std::optional<u32>( 1 ) );
    CHECK_FALSE( input.cancelled() );
}

TEST_CASE_FIXTURE( fixture, "confirm_dialog: 開いている窓の上に別の窓を開き、閉じると下の窓に戻る" )
{
    confirm_dialog lower( doc, input );
    confirm_dialog upper( doc, input );
    lower.open( { .title = "下", .buttons = { "a", "b" }, .cancel = 1 } );
    upper.open( { .title = "上", .buttons = { "c", "d" }, .cancel = 1 } );
    lay_out();
    frame( none(), lower, upper );
    frame( key( platform::key::escape ), lower, upper );
    CHECK_FALSE( upper.is_open() );
    CHECK( lower.is_open() );
    CHECK_FALSE( lower.chosen() );
    CHECK( input.focused( lower.button( 0 ) ) );
    frame( none(), lower, upper );
    frame( key( platform::key::escape ), lower, upper );
    CHECK_FALSE( lower.is_open() );
}

TEST_CASE_FIXTURE( fixture, "number_field: キーで選び、左右で変え、Enter で打ち込む。終えると枠にフォーカスが戻り、Esc は戻る操作にならない" )
{
    const node before = button( glm::vec2( 200.0f, 0.0f ) );
    layout_style wide;
    wide.width = length::px( 120.0f );
    number_field n( doc, input, doc.root(), { .min = 0.0, .max = 20.0, .step = 0.1, .integer = true }, wide );
    n.set_value( 5.0 );
    lay_out();
    input.set_focus( before, input_source::keyboard );
    frame( key( platform::key::left ), n );
    CHECK( input.focused( n.box() ) );
    CHECK( ( doc.state( n.box() ) & state_bit::focus_visible ) != 0 );
    frame( none(), n );

    frame( key( platform::key::right ), n );
    CHECK( n.changed() );
    CHECK( n.value() == 6.0 );   // 整数なら 1 ずつ(step はドラッグの 1 ピクセルの量)
    frame( none(), n );
    CHECK_FALSE( n.changed() );
    platform::input_state big = key( platform::key::left );
    big.keys_down.set( static_cast<u8>( platform::key::shift ) );
    frame( big, n );
    CHECK( n.value() == 0.0 );   // Shift で 10 倍。min で止まる
    frame( none(), n );
    frame( key( platform::key::left ), n );
    CHECK_FALSE( n.changed() );
    frame( none(), n );

    frame( key( platform::key::enter ), n );
    CHECK( n.editing() );
    CHECK( input.focused( n.field().box() ) );
    frame( with_text( none(), "12" ), n );
    frame( key( platform::key::enter ), n );
    CHECK_FALSE( n.editing() );
    CHECK( n.changed() );
    CHECK( n.value() == 12.0 );
    CHECK( input.focused( n.box() ) );
    frame( none(), n );
    CHECK_FALSE( n.editing() );   // 決めた Enter でまた打ち込みに入らない

    frame( key( platform::key::enter ), n );
    frame( with_text( none(), "7" ), n );
    frame( key( platform::key::escape ), n );
    CHECK_FALSE( n.editing() );
    CHECK( n.value() == 12.0 );
    CHECK_FALSE( input.cancelled() );
    CHECK( input.focused( n.box() ) );
    frame( key( platform::key::escape ), n );
    CHECK( input.cancelled() );   // 打ち込んでいなければ、戻る操作は画面のもの

    n.set_enabled( false );
    frame( none(), n );
    frame( key( platform::key::right ), n );
    CHECK( n.value() == 12.0 );
    CHECK( input.focused( before ) );   // 止めている間は、左右でフォーカスが移る
}

TEST_CASE_FIXTURE( fixture, "number_field: key_step と見せる桁で動く量が決まる。ゲームパッドの決定では打ち込みに入らない" )
{
    number_field fine( doc, input, doc.root(), { .step = 0.0001, .decimals = 2 } );
    number_field coarse( doc, input, doc.root(), { .step = 0.1, .key_step = 0.5 } );
    lay_out();
    input.set_focus( fine.box(), input_source::gamepad );
    frame( key( platform::key::right ), fine, coarse );
    CHECK( fine.value() == doctest::Approx( 0.01 ) );   // 見せる桁より小さくは動かさない
    frame( none(), fine, coarse );
    input.set_focus( coarse.box(), input_source::gamepad );
    frame( key( platform::key::right ), fine, coarse );
    CHECK( coarse.value() == doctest::Approx( 0.5 ) );

    platform::gamepad_states pads{};
    pads[ 0 ].connected = true;
    pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = static_cast<u16>( platform::gamepad_button::a );
    input.process( none(), pads, 0.016f );
    CHECK( input.clicked( coarse.box() ) );
    coarse.process();
    CHECK_FALSE( coarse.editing() );
}

TEST_CASE_FIXTURE( fixture, "dropdown: キー・ゲームパッドで開くと今の値を選んだ状態で、見える位置にある。箱が下端にあれば上に出す" )
{
    ui_root root( text );
    const ui_layer layer = root.add_layer( doc, input, { .default_focus = true } );
    std::vector<std::string> names;
    for( int i = 0; i < 40; ++i )
    {
        names.push_back( std::string( "項目" ) + std::to_string( i ) );
    }
    layout_style place;
    place.position = position::absolute;
    place.inset.top = 560.0f;
    place.width = length::px( 100.0f );
    dropdown d( doc, input, root, doc.root(), names, place );
    d.set_selected( 30 );
    lay_out();
    platform::gamepad_states pads{};
    pads[ 0 ].connected = true;
    const auto step = [ & ]( const platform::input_state& state ) {
        root.begin_frame( state, pads, 0.016f );
        input.process( root.input( layer ), root.gamepads( layer ), 0.016f );
        d.process();
        lay_out();
        root.end_frame( glm::vec2( 800.0f, 600.0f ), 1.0f );
    };
    const auto press = [ & ]( platform::gamepad_button b ) {
        pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = static_cast<u16>( b );
        step( none() );
        pads[ 0 ].buttons = pads[ 0 ].pressed_buttons = 0;
        step( none() );
    };
    const auto shown = [ & ] {
        const rect row = root.popup_document().bounds( d.menu().row( 0, static_cast<std::size_t>( d.menu().active( 0 ) ) ) );
        const rect view = root.popup_document().content_bounds( d.menu().panel( 0 ) );
        return row.min.y >= view.min.y - 0.5f && row.max.y <= view.max.y + 0.5f;
    };

    input.set_focus( d.box(), input_source::gamepad );
    press( platform::gamepad_button::a );
    REQUIRE( d.menu().is_open() );
    CHECK( d.menu().active( 0 ) == 30 );
    CHECK( shown() );

    // 左スティックでも動く。端で回ったら、その行までずらす
    pads[ 0 ].left_stick = glm::vec2( 0.0f, -1.0f );
    step( none() );
    CHECK( d.menu().active( 0 ) == 31 );
    pads[ 0 ].left_stick = glm::vec2( 0.0f );
    step( none() );
    step( key( platform::key::home ) );
    CHECK( d.menu().active( 0 ) == 0 );
    CHECK( shown() );
    step( key( platform::key::end ) );
    CHECK( d.menu().active( 0 ) == 39 );
    CHECK( shown() );
    press( platform::gamepad_button::a );
    CHECK_FALSE( d.menu().is_open() );
    CHECK( d.selected() == 39 );
    CHECK( input.focused( d.box() ) );

    // 短い一覧は dropdown に重ならず上に出る。マウスで開いたら、どれも選んだ状態にしない
    d.set_items( { "a", "b", "c" } );
    d.set_selected( 1 );
    step( click_at( center( d.box() ) ) );
    REQUIRE( d.menu().is_open() );
    CHECK( d.menu().active( 0 ) == -1 );
    CHECK( root.popup_document().bounds( d.menu().panel( 0 ) ).max.y <= doc.bounds( d.box() ).min.y + 0.5f );
}
