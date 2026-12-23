// ui::document: 要素の木、Flexbox のレイアウト、変わった所だけの並べ直し、描く、当たり判定、スクロール。

#include "ne/ui/document.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/widgets.h"
#include "support/read_file.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    // 画面 viewport の左上に、align_items: start で置く(子の大きさを確認やすくする)
    struct fixture
    {
        text_system text;
        font_library fonts;   // 文字のテストが足す(doc より長く生きる)
        document doc{ text };

        fixture() { doc.edit_layout( doc.root() ).align_items = align::start; }

        node box( node parent, layout_style l = {} ) { return doc.create( parent, l ); }
        void update( glm::vec2 viewport = glm::vec2( 1000.0f, 1000.0f ), float scale = 1.0f ) { doc.update( viewport, scale ); }
        rect at( node n ) const { return doc.bounds( n ); }
    };

    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        return l;
    }

    using ne::test::read_file;
}

TEST_CASE_FIXTURE( fixture, "横並び: padding・gap・margin と、交差軸の stretch" )
{
    layout_style row = sized( 300, 100 );
    row.padding = edges::all( 10 );
    row.gap = glm::vec2( 5, 0 );
    const node container = box( doc.root(), row );
    layout_style a = sized( 50, 20 );
    const node first = box( container, a );
    layout_style b;
    b.width = length::px( 60 );
    b.margin = { 3, 4, 0, 6 };
    const node second = box( container, b );   // 高さは stretch
    update();

    CHECK( at( container ) == rect::from_size( glm::vec2( 0 ), glm::vec2( 300, 100 ) ) );
    CHECK( at( first ) == rect::from_size( glm::vec2( 10, 10 ), glm::vec2( 50, 20 ) ) );   // 高さが決まっていれば広げない
    CHECK( at( second ) == rect::from_size( glm::vec2( 10 + 50 + 5 + 3, 10 + 4 ), glm::vec2( 60, 80 - 4 - 6 ) ) );
    CHECK( doc.content_bounds( container ) == rect{ glm::vec2( 10 ), glm::vec2( 290, 90 ) } );
}

TEST_CASE_FIXTURE( fixture, "伸び縮み: flex_grow の比で余りを分け、flex_shrink × 基準の比で足りない分を縮める" )
{
    layout_style column = sized( 200, 300 );
    column.direction = flex_direction::column;
    const node c = box( doc.root(), column );
    const node fixed = box( c, sized( 0, 50 ) );
    layout_style g1;
    g1.flex_grow = 1;
    layout_style g2;
    g2.flex_grow = 2;
    const node one = box( c, g1 );
    const node two = box( c, g2 );
    update();
    CHECK( at( fixed ).height() == 50 );
    CHECK( at( one ).height() == doctest::Approx( 250.0f / 3.0f ) );
    CHECK( at( two ).height() == doctest::Approx( 500.0f / 3.0f ) );
    CHECK( at( two ).min.y == doctest::Approx( 50.0f + 250.0f / 3.0f ) );
    CHECK( at( one ).width() == 200 );   // stretch

    // 縮める: 基準 60 と 120 が幅 120 に入る(60 足りない)→ 基準の比で 20 と 40 縮む
    layout_style row = sized( 120, 10 );
    const node r = box( doc.root(), row );
    layout_style s1;
    s1.flex_basis = length::px( 60 );
    layout_style s2;
    s2.flex_basis = length::px( 120 );
    const node small = box( r, s1 );
    const node large = box( r, s2 );
    layout_style rigid = sized( 30, 10 );
    rigid.flex_shrink = 0;
    const node keep = box( r, rigid );   // 縮まない
    update();
    // 60 + 120 + 30 = 210 → 90 足りない。縮むのは 60 と 120(比 1:2)
    CHECK( at( small ).width() == doctest::Approx( 30.0f ) );
    CHECK( at( large ).width() == doctest::Approx( 60.0f ) );
    CHECK( at( keep ).width() == 30 );
}

TEST_CASE_FIXTURE( fixture, "伸び縮み: min / max に当たった子を固定して、残りで分け直す" )
{
    const node r = box( doc.root(), sized( 300, 10 ) );
    layout_style capped;
    capped.flex_grow = 1;
    capped.max_width = length::px( 50 );
    layout_style free;
    free.flex_grow = 1;
    const node a = box( r, capped );
    const node b = box( r, free );
    layout_style floor;
    floor.flex_grow = 1;
    floor.min_width = length::px( 200 );
    const node c = box( r, floor );
    update();
    // 300 を3等分(100)→ a は 50 で止まり、c は 200 に届かないので 200 に固定 → b は残りの 50
    CHECK( at( a ).width() == doctest::Approx( 50 ) );
    CHECK( at( c ).width() == doctest::Approx( 200 ) );
    CHECK( at( b ).width() == doctest::Approx( 50 ) );
}

TEST_CASE_FIXTURE( fixture, "justify_content と align_items / align_self" )
{
    const auto positions = [ & ]( justify j ) {
        layout_style row = sized( 100, 40 );
        row.justify_content = j;
        row.align_items = align::center;
        const node r = box( doc.root(), row );
        const node a = box( r, sized( 20, 10 ) );
        const node b = box( r, sized( 20, 20 ) );
        update();
        const std::vector<float> xs{ at( a ).min.x - at( r ).min.x, at( b ).min.x - at( r ).min.x, at( a ).min.y - at( r ).min.y };
        doc.destroy( r );
        return xs;
    };
    CHECK( positions( justify::start ) == std::vector<float>{ 0, 20, 15 } );
    CHECK( positions( justify::center ) == std::vector<float>{ 30, 50, 15 } );
    CHECK( positions( justify::end ) == std::vector<float>{ 60, 80, 15 } );
    CHECK( positions( justify::space_between ) == std::vector<float>{ 0, 80, 15 } );
    CHECK( positions( justify::space_around ) == std::vector<float>{ 15, 65, 15 } );
    CHECK( positions( justify::space_evenly ) == std::vector<float>{ 20, 60, 15 } );

    layout_style row = sized( 100, 40 );
    row.align_items = align::end;
    const node r = box( doc.root(), row );
    const node bottom = box( r, sized( 10, 10 ) );
    layout_style top = sized( 10, 10 );
    top.align_self = align::start;
    const node t = box( r, top );
    layout_style stretched;
    stretched.width = length::px( 10 );
    stretched.align_self = align::stretch;
    const node s = box( r, stretched );
    update();
    CHECK( at( bottom ).min.y - at( r ).min.y == 30 );
    CHECK( at( t ).min.y - at( r ).min.y == 0 );
    CHECK( at( s ).height() == 40 );
}

TEST_CASE_FIXTURE( fixture, "折り返し: 幅に入らない子は次の行へ。行の高さは一番高い子" )
{
    layout_style row;
    row.width = length::px( 100 );
    row.wrap = flex_wrap::wrap;
    row.gap = glm::vec2( 10, 4 );
    row.align_items = align::start;
    const node r = box( doc.root(), row );
    std::vector<node> items;
    for( int i = 0; i < 5; ++i )
    {
        items.push_back( box( r, sized( 40, i == 1 ? 30.0f : 20.0f ) ) );
    }
    update();
    CHECK( at( items[ 0 ] ).min == glm::vec2( 0, 0 ) );
    CHECK( at( items[ 1 ] ).min == glm::vec2( 50, 0 ) );
    CHECK( at( items[ 2 ] ).min == glm::vec2( 0, 34 ) );   // 1 行目の高さ 30 + 行の間 4
    CHECK( at( items[ 4 ] ).min == glm::vec2( 0, 34 + 20 + 4 ) );
    CHECK( at( r ).height() == 30 + 4 + 20 + 4 + 20 );   // 高さは中身から
}

TEST_CASE_FIXTURE( fixture, "大きさ: 割合、中身に合わせた大きさ、min / max、position::absolute、display::none" )
{
    const node parent = box( doc.root(), sized( 200, 100 ) );
    layout_style half;
    half.width = length::percent( 50 );
    half.height = length::percent( 25 );
    const node h = box( parent, half );

    layout_style wrapper;
    wrapper.padding = edges::all( 5 );
    const node w = box( doc.root(), wrapper );   // 中身 + padding
    box( w, sized( 30, 40 ) );
    box( w, sized( 20, 10 ) );

    layout_style bounded;
    bounded.min_width = length::px( 120 );
    bounded.max_height = length::px( 15 );
    const node b = box( doc.root(), bounded );
    box( b, sized( 10, 50 ) );

    layout_style overlay = sized( 20, 10 );
    overlay.position = position::absolute;
    overlay.inset = { 0, 0, 5, 7 };
    overlay.inset_specified = { false, false, true, true };   // right と bottom を基準にする
    const node o = box( parent, overlay );

    layout_style hidden = sized( 500, 500 );
    hidden.display = display::none;
    box( parent, hidden );
    update();

    CHECK( at( h ).size() == glm::vec2( 100, 25 ) );
    CHECK( at( w ).size() == glm::vec2( 30 + 20 + 10, 40 + 10 ) );
    CHECK( at( b ).size() == glm::vec2( 120, 15 ) );
    CHECK( at( o ).min - at( parent ).min == glm::vec2( 200 - 5 - 20, 100 - 7 - 10 ) );
    CHECK( at( h ).min == at( parent ).min );   // display::none は並びに加わらない
}

TEST_CASE_FIXTURE( fixture, "並べ直し: 変わった要素の先祖と、条件が変わった要素だけを並べ直す" )
{
    layout_style list;
    list.direction = flex_direction::column;
    list.width = length::px( 300 );
    const node l = box( doc.root(), list );
    std::vector<node> rows;
    for( int i = 0; i < 100; ++i )
    {
        const node row = box( l, sized( 100, 10 ) );
        box( row, sized( 5, 5 ) );
        rows.push_back( row );
    }
    update( glm::vec2( 1000, 4000 ) );
    CHECK( doc.statistics().laid_out > 200 );
    CHECK( doc.statistics().nodes == 1 + 1 + 200 );

    update( glm::vec2( 1000, 4000 ) );   // 何も変わっていない
    CHECK( doc.statistics().laid_out == 0 );
    CHECK( doc.statistics().measured == 0 );

    // 1 つの行の幅を変える: ルート、一覧、その行(と子)だけ。ほかの行は大きさの条件が同じなので前の結果を使う
    doc.edit_layout( rows[ 50 ] ).width = length::px( 120 );
    update( glm::vec2( 1000, 4000 ) );
    CHECK( doc.statistics().laid_out <= 5 );
    CHECK( at( rows[ 50 ] ).width() == 120 );
    CHECK( at( rows[ 51 ] ).min.y == 510 );

    // 高さを変えると後ろの行の位置が変わる(大きさは同じなので並べ直さない)
    doc.edit_layout( rows[ 0 ] ).height = length::px( 30 );
    update( glm::vec2( 1000, 4000 ) );
    CHECK( at( rows[ 99 ] ).min.y == 30 + 99 * 10 - 10 );
    CHECK( doc.statistics().laid_out <= 5 );

    // 画面の大きさが変わっても、一覧の幅が固定なので行は並べ直さない(縦は中身の高さで、画面に収まる)
    update( glm::vec2( 800, 3000 ) );
    CHECK( doc.statistics().laid_out <= 3 );
}

TEST_CASE_FIXTURE( fixture, "木の操作: 消すと子孫も消え、ハンドルは無効になる。動かすと並びが変わる" )
{
    const node a = box( doc.root(), sized( 10, 10 ) );
    const node b = box( doc.root(), sized( 20, 10 ) );
    const node child = box( a, sized( 1, 1 ) );
    CHECK( doc.parent( child ) == a );
    CHECK( doc.first_child( doc.root() ) == a );
    CHECK( doc.next_sibling( a ) == b );

    doc.move( b, doc.root(), a );   // a の前へ
    update();
    CHECK( doc.first_child( doc.root() ) == b );
    CHECK( at( a ).min.y == 10 );

    doc.destroy( a );
    CHECK_FALSE( doc.alive( a ) );
    CHECK_FALSE( doc.alive( child ) );
    const node reused = box( doc.root() );   // 番号は使い回すが世代が違う
    CHECK_FALSE( doc.alive( a ) );
    CHECK( doc.alive( reused ) );
    CHECK( doc.statistics().nodes == 3 );
}

TEST_CASE_FIXTURE( fixture, "描く: 背景・影・切り抜き・スクロール。倍率は大きさと位置に掛かる" )
{
    layout_style panel = sized( 100, 50 );
    panel.overflow = overflow::scroll;
    panel.direction = flex_direction::column;
    visual_style look;
    look.background = { .fill = color::rgb( 0x202020 ), .radius = corner_radii::all( 8 ) };
    look.shadows = { shadow_style{ .blur = 10 } };
    const node p = doc.create( doc.root(), panel, look );
    std::vector<node> rows;
    for( int i = 0; i < 5; ++i )
    {
        layout_style row = sized( 100, 20 );
        row.flex_shrink = 0;
        visual_style v;
        v.background.fill = color::rgb( 0xFFFFFF );
        rows.push_back( doc.create( p, row, v ) );
    }
    update( glm::vec2( 1000 ), 2.0f );
    CHECK( at( p ).size() == glm::vec2( 200, 100 ) );
    CHECK( doc.scroll_range( p ) == glm::vec2( 0, 50 ) );   // 中身 100 − 内側 50(論理ピクセル)

    doc.set_scroll( p, glm::vec2( 0, 70 ) );   // 範囲に収める
    CHECK( doc.scroll( p ).y == 50 );
    CHECK( at( rows[ 0 ] ).min.y == -100 );   // 物理ピクセルでずれる

    draw_list list;
    doc.paint( list );
    // 影、背景、行のうち切り抜きの中に見える 3 つ(2.5〜5 番目)、スクロールバーのつまみ。外の行は省く
    CHECK( list.primitives().size() == 2 + 3 + 1 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_shadow );
    CHECK( list.primitives()[ 1 ].radii == glm::vec4( 16 ) );
    CHECK( list.clips().size() == 2 );
    CHECK( list.culled_count() >= 2 );
}

TEST_CASE_FIXTURE( fixture, "当たり判定: 不透明度 0 の要素も選ぶ(CSS と同じ。フェードの始めのクリックが後ろに抜けない)。visible が false なら選ばない" )
{
    const node back = box( doc.root(), sized( 100, 100 ) );
    layout_style over = sized( 50, 50 );
    over.position = position::absolute;
    const node front = box( back, over );
    doc.edit_visual( front ).opacity = 0.0f;
    update();
    CHECK( doc.hit_test( glm::vec2( 10, 10 ) ) == front );
    doc.edit_visual( front ).visible = false;
    update();
    CHECK( doc.hit_test( glm::vec2( 10, 10 ) ) == back );
}

TEST_CASE_FIXTURE( fixture, "当たり判定: 一番手前の要素。切り抜きの外と hit_testable が false の要素は選ばない" )
{
    const node back = box( doc.root(), sized( 100, 100 ) );
    layout_style clip = sized( 20, 20 );
    clip.overflow = overflow::hidden;
    const node clipper = box( back, clip );
    const node inner = box( clipper, sized( 60, 60 ) );   // 切り抜きからはみ出す
    layout_style front_layout = sized( 50, 50 );
    front_layout.position = position::absolute;
    front_layout.inset = { 10, 10, 0, 0 };
    const node front = box( back, front_layout );   // 後に足したものが手前
    update();

    CHECK( doc.hit_test( glm::vec2( 15, 15 ) ) == front );
    CHECK( doc.hit_test( glm::vec2( 80, 80 ) ) == back );
    CHECK( doc.hit_test( glm::vec2( 5, 5 ) ) == inner );          // 切り抜きの中
    CHECK( doc.hit_test( glm::vec2( 70, 5 ) ) == back );          // inner の切り抜かれた部分
    CHECK( doc.hit_test( glm::vec2( 200, 200 ) ) == node{} );    // 何も無い(ルートは選ばない)
    doc.edit_visual( front ).hit_testable = false;
    update();   // 形式の変更は update() で反映する
    CHECK( doc.hit_test( glm::vec2( 15, 15 ) ) == inner );
}

TEST_CASE_FIXTURE( fixture, "文字: 親の幅で折り返し、親の幅が変わると並べ直す" )
{
    auto f = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( f.has_value() );
    fonts.add( "body", f.value() );
    doc.set_fonts( fonts );

    layout_style column;
    column.direction = flex_direction::column;
    column.width = length::px( 55 );
    column.padding = edges::all( 5 );
    const node c = box( doc.root(), column );
    const node t = doc.create_text( c, "あいうえおかきくけこ", { .size = 10.0f, .line_height = 1.0f } );
    update();
    CHECK( at( t ).width() == doctest::Approx( 45 ) );
    CHECK( at( t ).height() == doctest::Approx( 30 ).epsilon( 0.05 ) );   // 4 字ずつ 3 行(10px)
    REQUIRE( doc.text_layout_of( t ) != nullptr );
    CHECK( doc.text_layout_of( t )->lines().size() == 3 );
    CHECK( at( c ).height() == doctest::Approx( 40 ).epsilon( 0.05 ) );

    doc.edit_layout( c ).width = length::px( 110 );
    update();
    CHECK( doc.text_layout_of( t )->lines().size() == 1 );
    CHECK( doc.statistics().text_layouts >= 1 );
    update();
    CHECK( doc.statistics().text_layouts == 0 );

    doc.set_text( t, "あ" );
    update();
    CHECK( doc.text_layout_of( t )->glyphs().size() == 1 );

    // 折り返さない文字は中身の幅になる
    const node label = doc.create_text( doc.root(), "abc abc abc", { .size = 10.0f, .wrap = false } );
    update();
    CHECK( doc.text_layout_of( label )->lines().size() == 1 );
    draw_list list;
    doc.paint( list );
    CHECK( list.atlas() == &text.atlas() );
}

TEST_CASE_FIXTURE( fixture, "文字: 倍率が変わると、折り返さない文字も新しい大きさで並べ直す" )
{
    auto f = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( f.has_value() );
    fonts.add( "body", f.value() );
    doc.set_fonts( fonts );

    // 中身の幅になる文字(折り返さず、左寄せ): 幅のキーが変わらないので、倍率で見分ける
    const node label = doc.create_text( doc.root(), "RAW", { .size = 10.0f, .wrap = false } );
    update();
    const float width_1x = at( label ).width();
    REQUIRE( width_1x > 0.0f );
    REQUIRE( doc.text_layout_of( label ) != nullptr );
    const float glyphs = doc.text_layout_of( label )->size().x;

    update( glm::vec2( 1000 ), 2.0f );
    CHECK( at( label ).width() == doctest::Approx( width_1x * 2.0f ).epsilon( 0.05 ) );
    CHECK( doc.text_layout_of( label )->size().x == doctest::Approx( glyphs * 2.0f ).epsilon( 0.05 ) );   // 字も 2 倍で描く

    update( glm::vec2( 1000 ), 1.0f );   // 戻すと、前の大きさの並びを使い回す
    CHECK( doc.statistics().text_layouts == 0 );
    CHECK( at( label ).width() == doctest::Approx( width_1x ).epsilon( 0.05 ) );
    CHECK( doc.text_layout_of( label )->size().x == doctest::Approx( glyphs ).epsilon( 0.05 ) );
}

TEST_CASE_FIXTURE( fixture, "文字の要素も overflow が visible でなければ枠の内側で切り抜く(CSS と同じ)" )
{
    layout_style narrow = sized( 20, 12 );
    const node clipped = doc.create_text( doc.root(), "abcdefghijkl", { .size = 10.0f, .wrap = false }, narrow );
    update();
    draw_list plain;
    doc.paint( plain );
    CHECK( plain.clips().size() == 1 );   // 切り抜きなし(はみ出して描く)

    doc.edit_layout( clipped ).overflow = overflow::hidden;
    update();
    draw_list cut;
    doc.paint( cut );
    const rect r = doc.bounds( clipped );
    CHECK( std::ranges::any_of( cut.clips(), [ & ]( const auto& c ) { return c.rect == glm::vec4( r.min.x, r.min.y, r.max.x, r.max.y ); } ) );
}

TEST_CASE_FIXTURE( fixture, "縮める: min が auto の子は中身の最小の大きさより縮めない(切り抜く子は縮む)" )
{
    // 高さ 100 の縦の並びに、中身 300 の切り抜く一覧と、中身 30 の行を入れる → 一覧だけが縮む
    layout_style panel = sized( 200, 100 );
    panel.direction = flex_direction::column;
    const node p = box( doc.root(), panel );
    layout_style list;
    list.overflow = overflow::scroll;
    list.direction = flex_direction::column;
    const node l = box( p, list );
    box( l, sized( 10, 300 ) );
    const node footer = box( p );
    box( footer, sized( 50, 30 ) );
    update();
    CHECK( at( footer ).height() == 30 );
    CHECK( at( l ).height() == 70 );

    // 切り抜かない子どうしなら、中身より小さくならない(はみ出す)
    doc.edit_layout( l ).overflow = overflow::visible;
    update();
    CHECK( at( l ).height() == 300 );
    CHECK( at( footer ).height() == 30 );

    // min を 0 にすれば縮む(CSS と同じ)
    doc.edit_layout( l ).min_height = length::px( 0 );
    update();
    CHECK( at( l ).height() == 70 );
}

TEST_CASE_FIXTURE( fixture, "scrollbar_gutter: 縦のスクロールバーの分を中身の右に空け、伸ばした行はスクロールバーに重ならない" )
{
    layout_style list = sized( 100, 50 );
    list.overflow = overflow::scroll;
    list.direction = flex_direction::column;
    list.scrollbar_gutter = true;
    const node l = box( doc.root(), list );
    layout_style row;
    row.height = length::px( 20 );
    row.flex_shrink = 0;
    const node first = box( l, row );
    box( l, row );
    box( l, row );
    update( glm::vec2( 1000 ), 2.0f );
    const scrollbar_style bar;
    const float gutter = bar.hover_width + bar.margin * 2.0f;   // 16
    CHECK( at( first ).width() == doctest::Approx( ( 100.0f - gutter ) * 2.0f ) );   // 物理ピクセル
    const std::optional<scrollbar_parts> parts = doc.scrollbar( l, 1 );
    REQUIRE( parts );
    CHECK( at( first ).max.x <= parts->track.min.x );   // 行の右端はスクロールバーの左

    // ずらせなくても空ける(stable)。切り抜かないなら空けない
    doc.edit_layout( l ).height = length::px( 200 );
    update( glm::vec2( 1000 ), 2.0f );
    CHECK( at( first ).width() == doctest::Approx( ( 100.0f - gutter ) * 2.0f ) );
    doc.edit_layout( l ).overflow = overflow::visible;
    update( glm::vec2( 1000 ), 2.0f );
    CHECK( at( first ).width() == doctest::Approx( 200.0f ) );
}

TEST_CASE_FIXTURE( fixture, "縮める: 横に並べた文字は折り返して縮み、隣の要素も中身より縮まない" )
{
    auto f = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( f.has_value() );
    fonts.add( "body", f.value() );
    doc.set_fonts( fonts );

    // 幅 100 の行に、文字(折り返せる)と幅 40 の箱。箱は中身(40)より縮まないので、文字が 60 に縮んで折り返す
    layout_style row;
    row.width = length::px( 100 );
    row.align_items = align::start;
    const node r = box( doc.root(), row );
    const node t = doc.create_text( r, "あいうえおかきくけこ", { .size = 10.0f, .line_height = 1.0f } );
    const node fixed = box( r );
    box( fixed, sized( 40, 10 ) );
    update();
    CHECK( at( fixed ).width() == 40 );
    CHECK( at( t ).width() == doctest::Approx( 60 ) );
    CHECK( doc.text_layout_of( t )->lines().size() == 2 );   // 6 字 + 4 字
    CHECK( at( t ).height() == doctest::Approx( 20 ).epsilon( 0.05 ) );
}

TEST_CASE_FIXTURE( fixture, "透明な枠線も場所を取り、枠線の色を変えても並びは動かない" )
{
    layout_style column;
    column.direction = flex_direction::column;
    const node list = box( doc.root(), column );
    visual_style look;
    look.background.border = border_style::all( 2.0f, color::transparent() );
    layout_style l = sized( 50, 20 );
    l.height = length{};   // 高さは中身から
    l.padding = edges::all( 4.0f );
    const node a = doc.create( list, l, look );
    box( a, sized( 10, 10 ) );
    const node b = doc.create( list, l, look );
    box( b, sized( 10, 10 ) );
    update();
    CHECK( at( a ).height() == doctest::Approx( 22.0f ) );   // 10 + 4×2 + 2×2
    CHECK( doc.content_bounds( a ).min.y == doctest::Approx( 6.0f ) );
    const float b_top = at( b ).min.y;

    doc.edit_visual( a ).background.border = border_style::all( 2.0f, color::rgb( 0x7F5AF0 ) );   // 選んだので色を付ける
    update();
    CHECK( at( a ).height() == doctest::Approx( 22.0f ) );
    CHECK( at( b ).min.y == doctest::Approx( b_top ) );
}

TEST_CASE_FIXTURE( fixture, "move: 自分の前へ動かしても木は壊れない。先頭へ順に動かすと並びが逆になる" )
{
    const node list = box( doc.root() );
    std::vector<node> items;
    for( int i = 0; i < 4; ++i )
    {
        items.push_back( box( list, sized( 10, 10 ) ) );
    }
    doc.move( items[ 0 ], list, items[ 0 ] );   // 何も変わらない
    for( const node n : items )
    {
        doc.move( n, list, doc.first_child( list ) );   // 最初は自分自身の前
    }
    std::vector<node> order;
    for( node c = doc.first_child( list ); c.valid(); c = doc.next_sibling( c ) )
    {
        order.push_back( c );
        REQUIRE( order.size() <= 4 );
    }
    CHECK( order == std::vector<node>{ items[ 3 ], items[ 2 ], items[ 1 ], items[ 0 ] } );
    update();
    CHECK( at( items[ 3 ] ).min.x == 0.0f );
    CHECK( at( items[ 0 ] ).min.x == 30.0f );
}

TEST_CASE_FIXTURE( fixture, "スクロールの範囲には、引き伸ばされた子からはみ出した中身も入る" )
{
    layout_style view = sized( 100, 100 );
    view.overflow = overflow::scroll;   // 横並び: 子は縦に引き伸ばされて 100 になる
    const node scroll = box( doc.root(), view );
    layout_style grid;
    grid.wrap = flex_wrap::wrap;
    grid.flex_grow = 1.0f;
    const node g = box( scroll, grid );
    for( int i = 0; i < 6; ++i )
    {
        box( g, sized( 50, 40 ) );   // 2 列 × 3 行 = 高さ 120
    }
    update();
    CHECK( at( g ).height() == doctest::Approx( 100.0f ) );
    CHECK( doc.scroll_range( scroll ).y == doctest::Approx( 20.0f ) );

    layout_style clipped = grid;
    clipped.overflow = overflow::hidden;   // 切り抜く子の中身は入れない
    doc.set_layout( g, clipped );
    update();
    CHECK( doc.scroll_range( scroll ).y == 0.0f );
}

TEST_CASE_FIXTURE( fixture, "margin: auto は主軸の余りを分ける(justify_content は効かない。余りが無ければ 0)" )
{
    layout_style row = sized( 300, 50 );
    row.justify_content = justify::center;   // auto の margin があれば効かない
    const node r = box( doc.root(), row );
    const node a = box( r, sized( 50, 50 ) );
    layout_style pushed = sized( 50, 50 );
    pushed.margin_auto.left = true;   // ここから右へ寄せる
    const node b = box( r, pushed );
    const node c = box( r, sized( 50, 50 ) );
    update();
    CHECK( at( a ).min.x == 0 );
    CHECK( at( b ).min.x == 200 );
    CHECK( at( c ).min.x == 250 );

    // 両側が auto なら真ん中
    doc.edit_layout( b ).margin_auto = edge_flags::horizontal();
    update();
    CHECK( at( b ).min.x == 125 );   // 余り 150 を 75 ずつ
    CHECK( at( c ).min.x == 250 );

    // 余りが無ければ auto は 0(並びは前から)
    doc.edit_layout( r ).width = length::px( 100 );
    doc.edit_layout( a ).flex_shrink = 0.0f;
    doc.edit_layout( b ).flex_shrink = 0.0f;
    doc.edit_layout( c ).flex_shrink = 0.0f;
    update();
    CHECK( at( b ).min.x == 50 );
}

TEST_CASE_FIXTURE( fixture, "margin: auto は交差軸の余りも分け、引き伸ばさない" )
{
    layout_style row = sized( 300, 100 );   // align_items は既定の stretch
    const node r = box( doc.root(), row );
    layout_style centered;
    centered.width = length::px( 40 );
    centered.margin_auto = edge_flags::vertical();
    const node child = box( r, centered );
    layout_style bottom = sized( 40, 20 );
    bottom.margin_auto.top = true;
    bottom.margin.bottom = 5.0f;
    const node b = box( r, bottom );
    update();
    CHECK( at( child ).height() == 0 );   // 引き伸ばさない(中身の高さ)
    CHECK( at( child ).min.y == 50 );
    CHECK( at( b ).min.y == 75 );   // 下へ寄せる(margin 5 を残す)
}

TEST_CASE( "document_component: 並べた後に呼ばれ、置き直したら同じ update() の中で並べ直す(4 回まで)。描いた後に重ねる" )
{
    struct grower final : document_component
    {
        document& doc;
        node box;
        float target = 0.0f;   // 並べた幅がこれになるまで、並べた結果を見て幅を足す
        int calls = 0;
        explicit grower( document& d, node b ) : doc( d ), box( b ) { doc.add_component( *this ); }
        ~grower() { doc.remove_component( *this ); }
        bool after_layout() override
        {
            ++calls;
            const float width = doc.bounds( box ).width();
            if( width >= target )
            {
                return false;
            }
            doc.edit_layout( box ).width = length::px( width + 10.0f );
            return true;
        }
        void paint_overlay( draw_list& list ) const override { list.add_box( rect{ glm::vec2( 0.0f ), glm::vec2( 1.0f ) }, { .fill = color::rgb( 0x123456 ) } ); }
    };

    text_system text;
    document doc{ text };
    doc.edit_layout( doc.root() ).align_items = align::start;
    layout_style l;
    l.width = length::px( 10.0f );
    l.height = length::px( 10.0f );
    const node box = doc.create( doc.root(), l, { .background = { .fill = color::rgb( 0xFFFFFF ) } } );
    grower g( doc, box );
    doc.add_component( g );   // 2 回足しても1つ
    g.target = 30.0f;
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.bounds( box ).width() == 30.0f );   // 10 → 20 → 30 を同じ update() の中で
    CHECK( g.calls == 3 );

    g.calls = 0;
    g.target = 1000.0f;   // 置き直し続けても 4 回で止める
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( g.calls == 4 );
    CHECK( doc.bounds( box ).width() == 70.0f );

    draw_list list;
    doc.paint( list );
    REQUIRE( list.primitives().size() >= 2 );
    CHECK( list.primitives().back().color == color::rgb( 0x123456 ).packed() );   // 木の後

    doc.remove_component( g );
    g.calls = 0;
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( g.calls == 0 );
    list.clear();
    doc.paint( list );
    CHECK( list.primitives().back().color == color::rgb( 0xFFFFFF ).packed() );
    doc.add_component( g );   // デストラクタが外す
}

TEST_CASE_FIXTURE( fixture, "辺ごとの枠線: 中身はその辺の太さだけ内側に並び、大きさは太さの合計だけ増える" )
{
    visual_style look;
    look.background.border.top = { 1.0f, color::white() };
    look.background.border.right = { 2.0f, color::white() };
    look.background.border.bottom = { 3.0f, color::transparent() };   // 透明でも場所を取る
    look.background.border.left = { 4.0f, color::white() };
    const node a = doc.create( doc.root(), {}, look );
    const node child = box( a, sized( 10, 10 ) );
    update();
    CHECK( at( a ).width() == doctest::Approx( 16.0f ) );    // 10 + 4 + 2
    CHECK( at( a ).height() == doctest::Approx( 14.0f ) );   // 10 + 1 + 3
    CHECK( at( child ).min.x == doctest::Approx( at( a ).min.x + 4.0f ) );
    CHECK( at( child ).min.y == doctest::Approx( at( a ).min.y + 1.0f ) );
    CHECK( doc.content_bounds( a ).min == at( child ).min );

    // 絶対位置の子も枠線の内側から
    layout_style abs = sized( 2, 2 );
    abs.position = position::absolute;
    abs.inset_specified = { false, false, true, true };
    const node corner = doc.create( a, abs );
    update();
    CHECK( at( corner ).max.x == doctest::Approx( at( a ).max.x - 2.0f ) );
    CHECK( at( corner ).max.y == doctest::Approx( at( a ).max.y - 3.0f ) );
}

TEST_CASE_FIXTURE( fixture, "dropdown: 長い項目でも、残りの幅に縮んで行からはみ出さない(文字は切り抜く)" )
{
    auto f = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
    REQUIRE( f.has_value() );
    fonts.add( "body", f.value() );
    doc.set_fonts( fonts );
    ui_root root( text );
    interaction input( doc );
    layout_style row = sized( 200, 22 );
    row.align_items = align::center;
    const node r = box( doc.root(), row );
    box( r, sized( 110, 20 ) );
    layout_style grow;
    grow.flex_grow = 1.0f;
    grow.flex_basis = length::px( 0.0f );
    grow.min_width = length::px( 0.0f );
    dropdown d( doc, input, root, r, { "ne.directional_shadows_with_a_long_name" }, grow );
    update();
    CHECK( at( d.box() ).max.x <= at( r ).max.x + 0.5f );
    CHECK( at( d.box() ).width() == doctest::Approx( 90.0f ) );
    draw_list list;
    doc.paint( list );
    CHECK( list.clips().size() >= 2 );   // 項目の文字を切り抜く
}
