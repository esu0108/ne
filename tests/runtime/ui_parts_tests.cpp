// UI の共通のウィジェット: document::within(先祖か)、repeat_timer(押し続けたときの繰り返し)、virtual_slots(仮想化の要素の表)、
// 止めたウィジェット(:disabled)、ウィジェットの決まり(作るときに document と interaction を受け取り、process() は interaction から読む。デストラクタで作った要素を消す)。
// フォントは読まない。

#include "ne/ui/dock.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/repeat_timer.h"
#include "ne/ui/split_view.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/virtual_slots.h"
#include "ne/ui/widgets.h"

#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

TEST_CASE( "document::within: 自分か先祖なら true、兄弟・子孫・空・消した要素は false" )
{
    text_system text;
    document doc( text );
    const node a = doc.create( doc.root() );
    const node b = doc.create( a );
    const node c = doc.create( doc.root() );
    CHECK( doc.within( b, a ) );
    CHECK( doc.within( a, a ) );
    CHECK( doc.within( b, doc.root() ) );
    CHECK_FALSE( doc.within( a, b ) );   // 子孫は先祖でない
    CHECK_FALSE( doc.within( c, a ) );
    CHECK_FALSE( doc.within( node{}, a ) );
    CHECK_FALSE( doc.within( b, node{} ) );
    doc.destroy( a );
    CHECK_FALSE( doc.within( b, a ) );
}

TEST_CASE( "repeat_timer: 最初の待ちの後、間隔ごとに繰り返す。1 フレームが長ければその回数をまとめて返す" )
{
    repeat_timer t;
    t.start( 0.5f );
    CHECK( t.advance( 0.25f, 0.25f ) == 0 );
    CHECK( t.advance( 0.25f, 0.25f ) == 1 );   // 待ちが終わった
    CHECK( t.advance( 0.125f, 0.25f ) == 0 );
    CHECK( t.advance( 0.125f, 0.25f ) == 1 );
    CHECK( t.advance( 1.0f, 0.25f ) == 4 );

    t.start( 0.5f );   // 押し直すと待ちからやり直す
    CHECK( t.advance( 0.25f, 0.25f ) == 0 );

    // 間隔が 0 でも回り続けない(min_interval)
    t.start( 0.0f );
    CHECK( t.advance( 0.0f, 0.0f ) == 1 );
    CHECK( t.advance( repeat_timer::min_interval * 2.5f, 0.0f ) == 2 );
}

namespace
{
    struct slots_fixture
    {
        text_system text;
        document doc{ text };
        node scroll;
        std::vector<u32> bound;
        std::vector<u32> placed;

        slots_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style l;
            l.width = length::px( 300.0f );
            l.height = length::px( 200.0f );
            l.overflow = overflow::scroll;
            scroll = doc.create( doc.root(), l );
        }

        static layout_style item_layout()
        {
            layout_style l;
            l.position = position::absolute;
            l.width = length::px( 50.0f );
            l.height = length::px( 20.0f );
            return l;
        }

        virtual_slots::bind_counts bind( virtual_slots& slot_pool )
        {
            placed.clear();
            return slot_pool.bind( [ & ]( virtual_slots::slot& s ) {
                placed.push_back( s.index );
                doc.edit_layout( s.n ).display = display::flex;
            } );
        }
    };
}

TEST_CASE_FIXTURE( slots_fixture, "virtual_slots: 範囲に割り当て、外へ出た要素を使い回し、フォーカスのある要素は残す" )
{
    u32 created = 0;
    virtual_slots slot_pool( doc, scroll, edges{}, "row", true, [ &created ]( document&, node ) { ++created; },
                         [ this ]( document&, node, u32 index ) { bound.push_back( index ); } );
    CHECK( doc.parent( slot_pool.content() ) == scroll );

    slot_pool.assign( 0, 3, {}, item_layout() );
    virtual_slots::bind_counts counts = bind( slot_pool );
    CHECK( counts.visible == 3 );
    CHECK( counts.binds == 3 );
    CHECK( created == 3 );
    CHECK( bound == std::vector<u32>{ 0, 1, 2 } );
    for( u32 i = 0; i < 3; ++i )
    {
        REQUIRE( slot_pool.node_of( i ).valid() );
        CHECK( slot_pool.index_of( slot_pool.node_of( i ) ) == i );
        CHECK( doc.has_class( slot_pool.node_of( i ), "row" ) );
    }
    const node child = doc.create( slot_pool.node_of( 1 ) );
    CHECK( slot_pool.index_of( child ) == 1 );   // 項目の中の要素
    CHECK( slot_pool.index_of( scroll ) == no_item );

    // 0 にフォーカス: 範囲の外でも残す。1 は手放して 3 に使い回し、4 は新しく作る
    const node focused = slot_pool.node_of( 0 );
    const node reused = slot_pool.node_of( 1 );
    bound.clear();
    slot_pool.assign( 2, 5, focused, item_layout() );
    counts = bind( slot_pool );
    CHECK( counts.visible == 4 );
    CHECK( counts.binds == 2 );   // 番号の変わらない 2 は書き直さない
    CHECK( bound == std::vector<u32>{ 3, 4 } );
    CHECK( created == 4 );
    CHECK( slot_pool.node_of( 0 ) == focused );
    CHECK( slot_pool.node_of( 3 ) == reused );
    CHECK_FALSE( slot_pool.node_of( 1 ).valid() );

    // refresh は割り当てた要素だけ書き直す
    bound.clear();
    slot_pool.refresh( 2 );
    slot_pool.refresh( 1 );   // 割り当てていない
    counts = bind( slot_pool );
    CHECK( bound == std::vector<u32>{ 2 } );

    // 数を減らした: 番号が count 以上の要素を手放す(display: none で取っておく)
    const node gone = slot_pool.node_of( 4 );
    slot_pool.release_from( 3 );
    CHECK_FALSE( slot_pool.node_of( 4 ).valid() );
    doc.update( glm::vec2( 800.0f, 600.0f ) );
    CHECK( doc.alive( gone ) );
    CHECK( doc.layout( gone ).display == display::none );
    CHECK( bind( slot_pool ).visible == 2 );

    bound.clear();
    slot_pool.refresh_all();
    bind( slot_pool );
    CHECK( bound.size() == 2 );
}

TEST_CASE_FIXTURE( slots_fixture, "virtual_slots: 中身の高さと、見えている範囲(スクロールの量から)。消すと中身の要素も消える" )
{
    node content;
    {
        virtual_slots slot_pool( doc, scroll, edges::all( 4.0f ), {}, false, nullptr, nullptr );
        content = slot_pool.content();
        slot_pool.set_content_height( 1000.0f );
        doc.update( glm::vec2( 800.0f, 600.0f ) );
        CHECK( doc.layout( content ).height == length::px( 1008.0f ) );   // padding を足す
        doc.set_scroll( scroll, glm::vec2( 0.0f, 100.0f ) );
        doc.update( glm::vec2( 800.0f, 600.0f ) );
        const virtual_slots::view_span span = slot_pool.view( 1.0f );
        CHECK( span.top == doctest::Approx( 96.0f ) );   // 中身の内側の上端から
        CHECK( span.height == doctest::Approx( 200.0f ) );

        slot_pool.assign( 0, 2, {}, item_layout() );   // bind が無くてもよい
        CHECK( bind( slot_pool ).binds == 2 );
        CHECK( bound.empty() );
    }
    CHECK_FALSE( doc.alive( content ) );
}

TEST_CASE( "ウィジェットの寿命: 作るときに document と interaction を受け取り、デストラクタで作った要素を消す" )
{
    text_system text;
    ui_root root( text );
    document doc( text );
    interaction input( doc );   // ウィジェットより長く生かす
    node box;
    {
        checkbox c( doc, input, doc.root(), "a" );
        box = c.box();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
    {
        text_field f( doc, input, doc.root() );
        box = f.box();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
    {
        number_field f( doc, input, doc.root() );
        box = f.box();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
    {
        dropdown d( doc, input, root, doc.root(), { "a", "b" } );
        box = d.box();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
    {
        split_view v( doc, input, doc.root(), { .panes = { {}, { .grow = true } } } );
        box = v.box();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
    {
        dock_space d( doc, input, doc.root() );
        box = d.root();
        CHECK( doc.alive( box ) );
    }
    CHECK_FALSE( doc.alive( box ) );
}

TEST_CASE( "ウィジェットの入力: process() は引数なしで、作るときに受け取った interaction の直前の process() の入力を読む" )
{
    text_system text;
    document doc( text );
    interaction input( doc );
    fake_clipboard board;
    layout_style line;
    line.width = length::px( 200.0f );
    line.height = length::px( 24.0f );
    checkbox flag( doc, input, doc.root(), "a", line );
    text_field field( doc, input, doc.root(), { .board = &board }, line );
    const auto frame = [ & ]( const platform::input_state& state, float delta_time = 0.016f ) {
        input.process( state, {}, delta_time );   // 一時の入力でもよい(interaction がコピーを持つ)
        flag.process();
        field.process();
        doc.update( glm::vec2( 400.0f, 300.0f ), 1.0f );
    };
    frame( {} );

    // interaction は直前の入力と経過時間のコピーを持つ
    frame( with_text( {}, "x" ), 0.25f );
    CHECK( input.frame_input().text_events.size() == 1 );
    CHECK( input.frame_delta() == doctest::Approx( 0.25f ) );
    CHECK( field.text().empty() );   // フォーカスが無ければ打てない

    // ポインタ: 押したウィジェットが interaction のイベントから読む
    const rect r = doc.bounds( flag.box() );
    frame( click_at( ( r.min + r.max ) * 0.5f ) );
    CHECK( flag.changed() );
    CHECK( flag.checked() );
    frame( {} );
    CHECK_FALSE( flag.changed() );

    // 文字とクリップボード(作るときに渡したもの)
    input.set_focus( field.box(), input_source::keyboard );
    frame( {} );
    frame( with_text( {}, "ab" ) );
    CHECK( field.text() == "ab" );
    CHECK( field.changed() );
    board.value = "c";
    platform::input_state paste;
    paste.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = platform::key::v, .control = true } );
    frame( paste );
    CHECK( field.text() == "abc" );
}

TEST_CASE( "ウィジェットを止める: :disabled になり、押しても切り替え・打ち込み・メニューを始めない" )
{
    text_system text;
    ui_root root( text );
    document doc( text );
    interaction input( doc );
    layout_style line;
    line.width = length::px( 200.0f );
    line.height = length::px( 24.0f );
    checkbox flag( doc, input, doc.root(), "a", line );
    number_field number( doc, input, doc.root(), { .integer = true }, line );
    dropdown menu( doc, input, root, doc.root(), { "a", "b" }, line );
    const auto frame = [ & ]( const platform::input_state& state ) {
        input.process( state, {}, 0.016f );
        flag.process();
        number.process();
        menu.process();
        doc.update( glm::vec2( 400.0f, 300.0f ), 1.0f );
    };
    frame( {} );
    const auto center = [ & ]( node n ) {
        const rect r = doc.bounds( n );
        return ( r.min + r.max ) * 0.5f;
    };

    flag.set_enabled( false );
    number.set_enabled( false );
    menu.set_enabled( false );
    CHECK_FALSE( flag.enabled() );
    CHECK_FALSE( number.enabled() );
    CHECK( ( doc.state( number.box() ) & state_bit::disabled ) != 0 );
    CHECK( ( doc.state( menu.box() ) & state_bit::disabled ) != 0 );
    frame( click_at( center( flag.box() ) ) );
    CHECK_FALSE( flag.changed() );
    CHECK_FALSE( flag.checked() );
    frame( click_at( center( number.box() ) ) );
    frame( {} );
    CHECK_FALSE( number.editing() );
    frame( click_at( center( menu.box() ) ) );
    frame( {} );
    CHECK_FALSE( menu.menu().is_open() );

    // 打ち込んでいる最中に止めると、打ち込みをやめる
    number.set_enabled( true );
    frame( click_at( center( number.box() ) ) );
    frame( {} );
    REQUIRE( number.editing() );
    number.set_enabled( false );
    CHECK_FALSE( number.editing() );
    CHECK_FALSE( doc.has_class( number.box(), "editing" ) );
}
