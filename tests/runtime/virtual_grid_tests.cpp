// ui::virtual_grid: 見えている行(と前後)だけセルを作る、使い回す、列の数と全体の高さ、フォーカスのあるセルを残す。
// ストレージは 300 x 200、セルは 50 x 40、隙間 10(列は 5、行の間隔は 50)、前後に 1 行。フォントは読まない。

#include "ne/ui/interaction.h"
#include "ne/ui/virtual_grid.h"

#include <doctest/doctest.h>

#include <optional>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    struct fixture
    {
        text_system text;
        document doc{ text };
        node scroll;
        std::vector<u32> bound;   // bind された番号(順に)
        std::optional<virtual_grid> grid;

        fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style l;
            l.width = length::px( 300.0f );
            l.height = length::px( 200.0f );
            l.overflow = overflow::scroll;
            scroll = doc.create( doc.root(), l );
            grid.emplace( doc, scroll, virtual_grid_options{ .item_size = glm::vec2( 50.0f, 40.0f ), .gap = glm::vec2( 10.0f ), .overscan_rows = 1 },
                          []( document& d, node slot ) { d.create_text( slot, "" ); },
                          [ this ]( document&, node, u32 index ) { bound.push_back( index ); } );
        }

        // 1 フレーム(セルを決めてから並べる)
        void frame()
        {
            bound.clear();
            grid->update();
            doc.update( glm::vec2( 1000.0f ) );
        }
        // 列の数が決まるまで(初めのフレームは幅が分からない)
        void settle()
        {
            frame();
            frame();
            bound.clear();
        }
        float content_height() const { return doc.bounds( grid->content() ).height(); }
    };
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: 列の数は幅から、全体の高さは行の数から。見えている行と前後 1 行だけ作る" )
{
    grid->set_count( 1000 );
    settle();
    CHECK( grid->columns() == 5 );                    // (300 + 10) / 60
    CHECK( content_height() == 200.0f * 50.0f - 10.0f );   // 200 行
    CHECK( doc.scroll_range( scroll ).y == doc.bounds( grid->content() ).height() - 200.0f );
    // 見えている 4 行 + 下に 1 行(上は 0 行より前が無い)
    CHECK( grid->statistics().first == 0 );
    CHECK( grid->statistics().end == 25 );
    CHECK( grid->statistics().visible == 25 );
    CHECK( grid->statistics().slots == 25 );

    // セルの位置: 7 番は 2 行目の 3 列目
    const rect r = doc.bounds( grid->node_of( 7 ) );
    const rect view = doc.content_bounds( scroll );
    CHECK( r.min.x - view.min.x == 2.0f * 60.0f );
    CHECK( r.min.y - view.min.y == 1.0f * 50.0f );
    CHECK( r.width() == 50.0f );
    CHECK( r.height() == 40.0f );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: スクロールすると範囲の外のセルを使い回し、変わったセルだけ bind する" )
{
    grid->set_count( 1000 );
    settle();
    doc.set_scroll( scroll, glm::vec2( 0.0f, 500.0f ) );   // 10 行目が上端
    frame();
    CHECK( grid->statistics().first == 45 );   // 9 行目から
    CHECK( grid->statistics().end == 75 );     // 15 行目まで
    CHECK( grid->statistics().visible == 30 );
    CHECK( grid->statistics().slots == 30 );   // 25 個を使い回し、5 個だけ足した
    CHECK( bound.size() == 30 );
    CHECK( doc.bounds( grid->node_of( 50 ) ).min.y == doc.content_bounds( scroll ).min.y );

    frame();
    CHECK( bound.empty() );   // 変わらなければ bind しない

    grid->refresh( 50 );
    grid->refresh( 999 );     // セルの無い番号は何もしない
    frame();
    CHECK( bound == std::vector<u32>{ 50 } );
    grid->refresh_all();
    frame();
    CHECK( bound.size() == 30 );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: セルと中の要素から番号が分かる。セルの無い番号は空" )
{
    grid->set_count( 100 );
    settle();
    const node n = grid->node_of( 12 );
    REQUIRE( n.valid() );
    CHECK( grid->index_of( n ) == 12 );
    CHECK( grid->index_of( doc.first_child( n ) ) == 12 );   // 中の文字の要素
    CHECK( grid->index_of( scroll ) == no_item );
    CHECK_FALSE( grid->node_of( 90 ).valid() );   // 見えていない
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: 幅が変わると列の数と全体の高さが変わり、セルを置き直す" )
{
    grid->set_count( 1000 );
    settle();
    doc.edit_layout( scroll ).width = length::px( 180.0f );
    frame();
    frame();
    CHECK( grid->columns() == 3 );
    CHECK( content_height() == 334.0f * 50.0f - 10.0f );
    const rect r = doc.bounds( grid->node_of( 4 ) );   // 2 行目の 2 列目
    CHECK( r.min.x - doc.content_bounds( scroll ).min.x == 60.0f );
    CHECK( r.min.y - doc.content_bounds( scroll ).min.y == 50.0f );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: 数を減らすと超えたセルを手放す。0 個なら高さ 0" )
{
    grid->set_count( 1000 );
    settle();
    grid->set_count( 7 );
    frame();
    CHECK( grid->statistics().visible == 7 );
    CHECK( grid->statistics().slots == 25 );   // 消さずに取っておく
    CHECK( content_height() == 2.0f * 50.0f - 10.0f );
    CHECK( doc.layout( grid->node_of( 0 ) ).display == display::flex );
    grid->set_count( 0 );
    frame();
    CHECK( grid->statistics().visible == 0 );
    CHECK( content_height() == 0.0f );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: 下までスクロールしたまま数を減らし、最後の行が埋まっていなくても止まらない" )
{
    grid->set_count( 1000 );   // 5 列
    settle();
    doc.set_scroll( scroll, glm::vec2( 0.0f, 1.0e5f ) );   // 一番下
    frame();
    grid->set_count( 7 );   // 2 行(最後の行は 2 個)。スクロールはまだ中身の外
    frame();
    CHECK( grid->statistics().first <= grid->statistics().end );
    frame();   // スクロールが詰まってから
    CHECK( doc.scroll( scroll ).y == 0.0f );
    CHECK( grid->statistics().visible == 7 );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: フォーカスのあるセルは範囲の外へ出ても使い回さない" )
{
    grid->set_count( 1000 );
    settle();
    const node focused = grid->node_of( 3 );
    doc.set_scroll( scroll, glm::vec2( 0.0f, 3000.0f ) );
    bound.clear();
    grid->update( doc.first_child( focused ) );   // 中の要素にフォーカスがあってもセルごと残す
    doc.update( glm::vec2( 1000.0f ) );
    CHECK( grid->node_of( 3 ) == focused );
    CHECK( grid->index_of( focused ) == 3 );
    CHECK( grid->statistics().visible == 31 );   // 範囲の 30 個と、フォーカスのある 1 個

    frame();   // フォーカスが無くなれば手放す
    CHECK_FALSE( grid->node_of( 3 ).valid() );
}

TEST_CASE_FIXTURE( fixture, "virtual_grid: scroll_to は項目がはみ出していればその端に合わせ、見えていれば動かさない" )
{
    grid->set_count( 1000 );
    settle();
    grid->scroll_to( 2 );
    CHECK( doc.scroll( scroll ).y == 0.0f );   // 見えている
    grid->scroll_to( 500 );   // 100 行目(上端 5000、下端 5040)
    CHECK( doc.scroll( scroll ).y == 5040.0f - 200.0f );
    grid->scroll_to( 5 );     // 1 行目(上端 50)
    CHECK( doc.scroll( scroll ).y == 50.0f );
}

TEST_CASE( "virtual_grid: interaction のフォーカスの移動で、前後に作った行へ移ってスクロールする" )
{
    text_system text;
    document doc{ text };
    doc.edit_layout( doc.root() ).align_items = align::start;
    layout_style l;
    l.width = length::px( 300.0f );
    l.height = length::px( 200.0f );
    l.overflow = overflow::scroll;
    const node scroll = doc.create( doc.root(), l );
    interaction ui_input{ doc, { .smooth_scroll_time = 0.0f } };
    virtual_grid grid( doc, scroll, { .item_size = glm::vec2( 50.0f, 40.0f ), .gap = glm::vec2( 10.0f ), .overscan_rows = 1 }, nullptr, nullptr );
    grid.set_count( 1000 );
    const auto frame = [ & ]( const platform::input_state& input ) {
        ui_input.process( input, {}, 0.016f );
        grid.update( ui_input.focus() );
        doc.update( glm::vec2( 1000.0f ) );
    };
    frame( {} );
    frame( {} );
    ui_input.set_focus( grid.node_of( 15 ), input_source::keyboard );   // 4 行目(見えている一番下)
    platform::input_state down;
    down.keys_pressed.set( static_cast<u8>( platform::key::down ) );
    down.keys_down.set( static_cast<u8>( platform::key::down ) );
    frame( down );
    CHECK( grid.index_of( ui_input.focus() ) == 20 );   // 前もって作ってあった 5 行目
    CHECK( doc.scroll( scroll ).y > 0.0f );        // 見える位置までスクロールした
    frame( {} );
    CHECK( grid.node_of( 25 ).valid() );          // その先の行もできる
}
