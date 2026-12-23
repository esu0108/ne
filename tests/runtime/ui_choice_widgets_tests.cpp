// ラジオボタンの組・タブ(ne/ui/widgets.h)、確かめる窓(ne/ui/confirm_dialog.h)、フォーカスを動かす範囲(interaction::set_focus_scope)

#include "ne/ui/confirm_dialog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/widgets.h"

#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <optional>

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
