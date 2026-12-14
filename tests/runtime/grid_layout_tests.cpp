// ui::document のレイアウト: 逆向き(row-reverse / column-reverse / wrap-reverse)、align-content、Grid。

#include "ne/ui/document.h"
#include "support/read_file.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    struct fixture
    {
        text_system text;
        font_library fonts;   // 文字のテストが足す(doc より長く生きる)
        document doc{ text };

        fixture() { doc.edit_layout( doc.root() ).align_items = align::start; }

        node box( node parent, layout_style l = {} ) { return doc.create( parent, l ); }
        void update( glm::vec2 viewport = glm::vec2( 1000.0f, 1000.0f ) ) { doc.update( viewport, 1.0f ); }
        rect at( node n ) const { return doc.bounds( n ); }
    };

    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        return l;
    }

    layout_style grid_of( std::vector<grid_track> columns, std::vector<grid_track> rows = {} )
    {
        layout_style l;
        l.display = display::grid;
        l.grid_columns = grid_template( std::move( columns ) );
        l.grid_rows = grid_template( std::move( rows ) );
        return l;
    }

    using ne::test::read_file;

    grid_track px( float v ) { return grid_track::of( grid_size::px( v ) ); }
    grid_track fr( float v ) { return grid_track::of( grid_size::fr( v ) ); }
    grid_track automatic() { return grid_track::of( grid_size::automatic() ); }
}

// --- 逆向き ---

TEST_CASE_FIXTURE( fixture, "row-reverse: 右から並べ、justify の start / end と margin は物理の辺のまま" )
{
    layout_style c = sized( 300, 100 );
    c.direction = flex_direction::row_reverse;
    c.gap = glm::vec2( 10, 0 );
    const node container = box( doc.root(), c );
    layout_style first_style = sized( 50, 20 );
    first_style.margin.left = 5.0f;   // 物理の左(2 つ目との間)
    const node first = box( container, first_style );
    const node second = box( container, sized( 30, 20 ) );
    update();
    CHECK( at( first ).min.x == 250.0f );
    CHECK( at( second ).min.x == 205.0f );   // 250 - 5 - 10 - 30

    doc.edit_layout( container ).justify_content = justify::end;   // 主軸の終わり = 左
    doc.edit_layout( first ).margin.left = 0.0f;
    update();
    CHECK( at( second ).min.x == 0.0f );
    CHECK( at( first ).min.x == 40.0f );

    // 木の順は変わらない(描く順・当たり判定の順)
    CHECK( doc.first_child( container ) == first );
}

TEST_CASE_FIXTURE( fixture, "column-reverse と wrap-reverse: 下から積み、行は交差軸の終わりの側から" )
{
    layout_style c = sized( 100, 200 );
    c.direction = flex_direction::column_reverse;
    const node column = box( doc.root(), c );
    const node a = box( column, sized( 10, 20 ) );
    const node b = box( column, sized( 10, 30 ) );
    update();
    CHECK( at( a ).min.y == 180.0f );
    CHECK( at( b ).min.y == 150.0f );

    layout_style w = sized( 100, 100 );
    w.wrap = flex_wrap::wrap_reverse;
    w.align_content = justify::start;
    const node wrapped = box( doc.root(), w );
    const node first = box( wrapped, sized( 60, 20 ) );
    const node second = box( wrapped, sized( 60, 20 ) );
    update();
    CHECK( at( first ).min.y - at( wrapped ).min.y == 80.0f );    // 1 行目は下
    CHECK( at( second ).min.y - at( wrapped ).min.y == 60.0f );
    CHECK( at( first ).min.x == at( wrapped ).min.x );          // 主軸は左から
}

// --- align-content ---

TEST_CASE_FIXTURE( fixture, "align-content: 折り返した行への交差軸の余りの配り方" )
{
    layout_style c = sized( 100, 100 );
    c.wrap = flex_wrap::wrap;
    const node container = box( doc.root(), c );
    const node a = box( container, sized( 60, 20 ) );
    const node b = box( container, sized( 60, 20 ) );
    const auto rows = [ & ]( justify mode, float gap = 0.0f ) {
        doc.edit_layout( container ).align_content = mode;
        doc.edit_layout( container ).gap = glm::vec2( 0.0f, gap );
        update();
        return glm::vec2( at( a ).min.y, at( b ).min.y ) - glm::vec2( at( container ).min.y );
    };
    CHECK( rows( justify::normal ) == glm::vec2( 0, 50 ) );   // stretch: 行を 50 ずつに
    CHECK( rows( justify::stretch ) == glm::vec2( 0, 50 ) );
    CHECK( rows( justify::start ) == glm::vec2( 0, 20 ) );
    CHECK( rows( justify::center ) == glm::vec2( 30, 50 ) );
    CHECK( rows( justify::end ) == glm::vec2( 60, 80 ) );
    CHECK( rows( justify::space_between ) == glm::vec2( 0, 80 ) );
    CHECK( rows( justify::space_around ) == glm::vec2( 15, 65 ) );
    CHECK( rows( justify::space_evenly ) == glm::vec2( 20, 60 ) );
    CHECK( rows( justify::center, 10.0f ) == glm::vec2( 25, 55 ) );

    // 1 行でも折り返すコンテナなら align-content が効く(stretch なら行 = 内側、start なら中身の高さ)
    layout_style one = sized( 100, 100 );
    one.wrap = flex_wrap::wrap;
    const node single = box( doc.root(), one );
    layout_style stretchy;
    stretchy.width = length::px( 10 );
    const node child = box( single, stretchy );
    update();
    CHECK( at( child ).height() == 100.0f );
    doc.edit_layout( single ).align_content = justify::start;
    update();
    CHECK( at( child ).height() == 0.0f );
}

// --- Grid ---

TEST_CASE_FIXTURE( fixture, "grid: 固定と fr の列、gap、自動で置く順と、中身の高さの行" )
{
    layout_style g = grid_of( { px( 100 ), fr( 1 ), fr( 2 ) } );
    g.width = length::px( 400 );
    g.gap = glm::vec2( 10, 5 );
    const node grid = box( doc.root(), g );
    std::vector<node> items;
    for( int i = 0; i < 5; ++i )
    {
        layout_style l;
        l.height = length::px( i == 1 ? 30.0f : 20.0f );
        items.push_back( box( grid, l ) );
    }
    update();
    CHECK( at( items[ 0 ] ).min.x == 0.0f );
    CHECK( at( items[ 0 ] ).width() == 100.0f );   // stretch
    CHECK( at( items[ 1 ] ).min.x == 110.0f );
    CHECK( at( items[ 1 ] ).width() == doctest::Approx( 280.0f / 3.0f ) );
    CHECK( at( items[ 2 ] ).min.x == doctest::Approx( 120.0f + 280.0f / 3.0f ) );
    CHECK( at( items[ 2 ] ).width() == doctest::Approx( 560.0f / 3.0f ) );
    // 2 行目: 1 行目の高さは一番高い要素(30)
    CHECK( at( items[ 3 ] ).min.y == 35.0f );
    CHECK( at( items[ 3 ] ).min.x == 0.0f );
    CHECK( at( items[ 4 ] ).min.x == 110.0f );
    CHECK( at( grid ).height() == 55.0f );   // 30 + 5 + 20
    CHECK( at( grid ).width() == 400.0f );

    // 何も変わらなければ並べ直さない
    update();
    CHECK( doc.statistics().laid_out == 0 );
}

TEST_CASE_FIXTURE( fixture, "grid: 線の番号・負の番号・span、明示の外の行、列の順に置く" )
{
    layout_style g = grid_of( { px( 50 ), px( 50 ), px( 50 ), px( 50 ) } );
    g.grid_auto_rows = grid_template( { px( 40 ) } );
    const node grid = box( doc.root(), g );
    layout_style a;
    a.grid_column = grid_placement::at( 2, 2 );   // 2 / span 2
    const node span_two = box( grid, a );
    layout_style b;
    b.grid_column = grid_placement::between( 1, -1 );   // 全部の列
    const node full = box( grid, b );
    layout_style c;
    c.grid_column = grid_placement::at( -2 );   // 最後の列
    c.grid_row = grid_placement::at( 1 );
    const node last = box( grid, c );
    update();
    CHECK( at( span_two ).min.x == 50.0f );
    CHECK( at( span_two ).width() == 100.0f );
    CHECK( at( last ).min.x == 150.0f );   // 1 行目の空いている所(行が決まっている要素は先に置く)
    CHECK( at( last ).min.y == 0.0f );
    CHECK( at( full ).min.y == 40.0f );     // 1 行目には入らないので 2 行目
    CHECK( at( full ).width() == 200.0f );
    CHECK( at( full ).height() == 40.0f );  // grid_auto_rows

    // 列の順: 2 行で、3 つ目は 2 列目へ
    layout_style f = grid_of( {}, { px( 30 ), px( 30 ) } );
    f.grid_auto_flow = grid_flow::column;
    f.grid_auto_columns = grid_template( { px( 70 ) } );
    const node flow = box( doc.root(), f );
    std::vector<node> cells;
    for( int i = 0; i < 3; ++i )
    {
        cells.push_back( box( flow, {} ) );
    }
    update();
    CHECK( at( cells[ 1 ] ).min.y - at( flow ).min.y == 30.0f );
    CHECK( at( cells[ 2 ] ).min.x - at( flow ).min.x == 70.0f );
    CHECK( at( flow ).width() == 140.0f );
}

TEST_CASE_FIXTURE( fixture, "grid: repeat( auto-fill / auto-fit, minmax( 90px, 1fr ) ) は幅で列の数が変わる" )
{
    layout_style g;
    g.display = display::grid;
    g.grid_columns = grid_template( {}, grid_repeat::fill, { grid_track::minmax( grid_size::px( 90 ), grid_size::fr( 1 ) ) }, {} );
    g.gap = glm::vec2( 10, 0 );
    g.width = length::px( 380 );
    const node grid = box( doc.root(), g );
    std::vector<node> items;
    for( int i = 0; i < 2; ++i )
    {
        items.push_back( box( grid, sized( 0, 10 ) ) );
        doc.edit_layout( items.back() ).width = length::automatic();
    }
    update();
    CHECK( at( items[ 0 ] ).width() == doctest::Approx( 120.0f ) );   // 3 列(3 × 90 + 20 ≦ 380)、(380 - 20) / 3
    CHECK( at( items[ 1 ] ).min.x - at( grid ).min.x == doctest::Approx( 130.0f ) );

    doc.edit_layout( grid ).width = length::px( 200 );   // 2 列
    update();
    CHECK( at( items[ 0 ] ).width() == doctest::Approx( 95.0f ) );

    // auto-fit: 要素の無い列は 0(残りの列が広がる)
    doc.edit_layout( grid ).width = length::px( 380 );
    doc.edit_layout( grid ).grid_columns =
        grid_template( {}, grid_repeat::fit, { grid_track::minmax( grid_size::px( 90 ), grid_size::fr( 1 ) ) }, {} );
    update();
    CHECK( at( items[ 0 ] ).width() == doctest::Approx( 185.0f ) );   // (380 - 10) / 2
}

TEST_CASE_FIXTURE( fixture, "grid: auto の列は中身の大きさで、余りは stretch で auto の列へ。またがる要素の足りない分は等しく足す" )
{
    layout_style g = grid_of( { automatic(), automatic() } );
    g.width = length::px( 300 );
    g.justify_items = align::start;
    const node grid = box( doc.root(), g );
    const node a = box( grid, sized( 40, 10 ) );
    const node b = box( grid, sized( 60, 10 ) );
    update();
    CHECK( at( b ).min.x - at( grid ).min.x == 140.0f );   // 40 + 100、60 + 100

    doc.edit_layout( grid ).justify_content = justify::start;   // 引き伸ばさない
    update();
    CHECK( at( b ).min.x - at( grid ).min.x == 40.0f );
    doc.edit_layout( grid ).justify_content = justify::end;
    update();
    CHECK( at( a ).min.x - at( grid ).min.x == 200.0f );

    // 大きさの決まっていないグリッド: 2 列にまたがる 200 の要素で、足りない 150 を 75 ずつ
    layout_style h = grid_of( { automatic(), automatic() } );
    h.justify_items = align::start;
    const node wide = box( doc.root(), h );
    layout_style spanning = sized( 200, 10 );
    spanning.grid_column = grid_placement::automatic( 2 );
    box( wide, spanning );
    box( wide, sized( 20, 10 ) );
    const node right = box( wide, sized( 30, 10 ) );
    update();
    CHECK( at( wide ).width() == 200.0f );
    CHECK( at( right ).min.x - at( wide ).min.x == 95.0f );
}

TEST_CASE_FIXTURE( fixture, "grid: セルの中の揃え(justify / align の self と items、margin: auto)と、行の fr" )
{
    layout_style g = grid_of( { px( 100 ) }, { px( 100 ), fr( 1 ), fr( 2 ) } );
    g.height = length::px( 400 );
    const node grid = box( doc.root(), g );
    layout_style small = sized( 20, 20 );
    small.justify_self = align::center;
    small.align_self = align::end;
    const node aligned = box( grid, small );
    layout_style centered = sized( 20, 20 );
    centered.margin_auto = edge_flags::all();
    const node middle = box( grid, centered );
    const node stretched = box( grid, {} );
    update();
    CHECK( at( aligned ).min == glm::vec2( 40, 80 ) + at( grid ).min );
    CHECK( at( middle ).min.y - at( grid ).min.y == doctest::Approx( 140.0f ) );   // 2 行目は 100(300 の 1/3)、真ん中
    CHECK( at( middle ).min.x - at( grid ).min.x == 40.0f );
    CHECK( at( stretched ).height() == doctest::Approx( 200.0f ) );
    CHECK( at( stretched ).width() == 100.0f );
}

TEST_CASE_FIXTURE( fixture, "grid: min-content / max-content の列は文字の一番小さい幅・折り返さない幅、fr の列は中身より縮めない" )
{
    auto f = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( f.has_value() );
    fonts.add( "body", f.value() );
    doc.set_fonts( fonts );
    // 基準: 横並びの中の文字の幅(折り返さない)と、一番長い語の幅
    const node whole = doc.create_text( doc.root(), "word longer", { .size = 10.0f, .wrap = false } );
    const node word = doc.create_text( doc.root(), "longer", { .size = 10.0f, .wrap = false } );

    layout_style g = grid_of( { grid_track::of( grid_size::min_content() ), grid_track::of( grid_size::max_content() ) } );
    g.justify_content = justify::start;
    g.align_items = align::start;   // 行の高さに引き伸ばさない(文字の行数を比べる)
    const node grid = box( doc.root(), g );
    const node narrow = doc.create_text( grid, "word longer", { .size = 10.0f } );
    const node wide = doc.create_text( grid, "word longer", { .size = 10.0f } );
    update();
    CHECK( at( narrow ).width() == doctest::Approx( at( word ).width() ) );
    CHECK( at( wide ).width() == doctest::Approx( at( whole ).width() ) );
    CHECK( at( narrow ).height() > at( wide ).height() );   // 折り返して 2 行

    // 幅 30 の 1fr 1fr: 長い語の幅より縮めない(比の分より大きい列は fr でないとみなして分け直す)
    layout_style h = grid_of( { fr( 1 ), fr( 1 ) } );
    h.width = length::px( at( word ).width() + 10.0f );
    const node tight = box( doc.root(), h );
    const node left = doc.create_text( tight, "longer", { .size = 10.0f } );
    const node right = box( tight, {} );
    update();
    CHECK( at( left ).width() == doctest::Approx( at( word ).width() ) );
    CHECK( at( right ).width() == doctest::Approx( 10.0f ) );
}

TEST_CASE( "grid: .nss の項目(トラック、repeat、minmax、置き方、揃え、逆向き、align-content)と書き間違い" )
{
    style_sheet sheet;
    const style_parse_result r = parse_style_sheet( R"(
.g {
    display: grid;
    grid-template-columns: 100px repeat( 2, 1fr minmax( 50px, max-content ) ) 20%;
    grid-template-rows: repeat( auto-fit, minmax( 40px, 1fr ) );
    grid-auto-rows: 30px auto;
    grid-auto-flow: column;
    justify-items: center;
    align-content: space-between;
    justify-content: stretch;
}
.i { grid-column: 2 / span 3; grid-row: span 2 / -1; justify-self: end; }
.r { flex-direction: row-reverse; flex-wrap: wrap-reverse; }
.bad1 { grid-template-columns: repeat( auto-fill, 1fr ) repeat( auto-fit, 1fr ); }
.bad2 { grid-column: 0; }
.bad3 { grid-template-columns: minmax( 1fr, 10px ); }
.bad4 { grid-auto-flow: row dense; }
.bad5 { grid-auto-rows: repeat( 2, 10px ); }
)",
                                                    sheet );
    CHECK( r.errors == 5 );
    text_system text;
    document doc( text );
    doc.set_style_sheet( &sheet );
    const node g = doc.create( doc.root(), "g" );
    const node i = doc.create( g, "i" );
    const node rv = doc.create( doc.root(), "r" );
    doc.update( glm::vec2( 500.0f ) );
    const layout_style& gl = doc.layout( g );
    CHECK( gl.display == display::grid );
    REQUIRE( gl.grid_columns.tracks().size() == 6 );
    CHECK( gl.grid_columns.tracks()[ 0 ] == grid_track::of( grid_size::px( 100 ) ) );
    CHECK( gl.grid_columns.tracks()[ 1 ] == grid_track::of( grid_size::fr( 1 ) ) );
    CHECK( gl.grid_columns.tracks()[ 2 ] == grid_track::minmax( grid_size::px( 50 ), grid_size::max_content() ) );
    CHECK( gl.grid_columns.tracks()[ 5 ] == grid_track::of( grid_size::percent( 20 ) ) );
    CHECK( gl.grid_rows.repeat() == grid_repeat::fit );
    CHECK( gl.grid_rows.repeat_count() == 1 );
    CHECK( gl.grid_auto_rows.tracks().size() == 2 );
    CHECK( gl.grid_auto_flow == grid_flow::column );
    CHECK( gl.justify_items == align::center );
    CHECK( gl.align_content == justify::space_between );
    CHECK( gl.justify_content == justify::stretch );
    const layout_style& il = doc.layout( i );
    CHECK( il.grid_column == grid_placement{ 2, 0, 3 } );
    CHECK( il.grid_row == grid_placement{ 0, -1, 2 } );
    CHECK( il.justify_self == align::end );
    CHECK( doc.layout( rv ).direction == flex_direction::row_reverse );
    CHECK( doc.layout( rv ).wrap == flex_wrap::wrap_reverse );
}
