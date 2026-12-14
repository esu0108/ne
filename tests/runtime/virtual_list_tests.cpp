// ui::virtual_list: 高さの違う項目の一覧の仮想化。見込みの高さと測った高さ、見ている所を保つこと、下に付いたまま、
// 前から捨てる、幅が変わったとき、フォーカス、scroll_to、たくさんの項目。

#include "ne/ui/interaction.h"
#include "ne/ui/virtual_list.h"

#include <doctest/doctest.h>

#include <chrono>

using namespace ne;
using namespace ne::ui;

namespace
{
    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction ui{ doc };
        node scroll;
        std::vector<float> heights;   // 項目の本当の高さ
        u32 binds = 0;
        std::optional<virtual_list> list;

        explicit fixture( u32 count = 200, virtual_list_options options = { .estimated_height = 30.0f, .gap = 2.0f, .overscan = 40.0f } )
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style l;
            l.width = length::px( 200.0f );
            l.height = length::px( 300.0f );
            l.overflow = overflow::scroll;
            l.direction = flex_direction::column;
            scroll = doc.create( doc.root(), l );
            for( u32 i = 0; i < count; ++i )
            {
                heights.push_back( 20.0f + static_cast<float>( ( i * 7 ) % 5 ) * 13.0f );   // 20〜72
            }
            list.emplace(
                doc, scroll, options,
                []( document& d, node item ) { d.create( item, layout_style{} ); },
                [ this ]( document& d, node item, u32 index ) {
                    d.edit_layout( d.first_child( item ) ).height = length::px( heights[ index ] );
                    ++binds;
                },
                &ui );
            list->set_count( count );
            step();
        }

        // 1 フレーム(置き直したら、document::update() が同じ update() の中でもう一度並べる)
        void step()
        {
            list->update( ui.focus() );
            doc.update( glm::vec2( 1000.0f ), 1.0f );
        }

        double true_offset( u32 index ) const
        {
            double sum = 0.0;
            for( u32 i = 0; i < index; ++i )
            {
                sum += heights[ i ] + 2.0;
            }
            return sum;
        }
        float screen_top( u32 index ) const { return doc.bounds( list->node_of( index ) ).min.y; }
        u32 first_visible() const
        {
            const float view_top = doc.content_bounds( scroll ).min.y;
            for( u32 i = list->statistics().first; i < list->statistics().end; ++i )
            {
                if( doc.bounds( list->node_of( i ) ).max.y > view_top )
                {
                    return i;
                }
            }
            return no_item;
        }
        void set_scroll( float y )
        {
            doc.set_scroll( scroll, glm::vec2( 0.0f, y ) );
            step();
        }
    };
}

TEST_CASE_FIXTURE( fixture, "virtual_list: 見えている項目だけ作り、測った高さで置き、見えていない項目は見込みで数える" )
{
    const auto& s = list->statistics();
    CHECK( s.first == 0 );
    CHECK( s.end > 5 );
    CHECK( s.end < 20 );   // 300 + 上下 40 の範囲だけ
    CHECK( s.visible == s.end - s.first );
    for( u32 i = s.first; i < s.end; ++i )
    {
        CHECK( list->height_of( i ) == doctest::Approx( heights[ i ] ) );
        CHECK( list->offset_of( i ) == doctest::Approx( true_offset( i ) ) );
        CHECK( doc.bounds( list->node_of( i ) ).height() == doctest::Approx( heights[ i ] ) );
        CHECK( doc.bounds( list->node_of( i ) ).width() == doctest::Approx( 200.0f ) );
    }
    CHECK( list->height_of( 150 ) == doctest::Approx( 30.0f ) );   // まだ並べていない
    // 隣どうし重ならず、隙間は gap
    for( u32 i = s.first + 1; i < s.end; ++i )
    {
        CHECK( screen_top( i ) - doc.bounds( list->node_of( i - 1 ) ).max.y == doctest::Approx( 2.0f ) );
    }
    // 全体の高さ = 測った分 + 見込みの分(測ったのは範囲を決め直す前に並べた項目も含む)
    double expected = 0.0;
    for( u32 i = 0; i < 200; ++i )
    {
        const double h = list->height_of( i );
        CHECK( ( h == doctest::Approx( 30.0 ) || h == doctest::Approx( heights[ i ] ) ) );
        expected += h + 2.0;
    }
    CHECK( s.height == doctest::Approx( expected - 2.0 ) );
    CHECK( doc.scroll_range( scroll ).y == doctest::Approx( expected - 2.0 - 300.0 ) );
}

TEST_CASE_FIXTURE( fixture, "virtual_list: 上から下まで見ると、位置はすべて本当の高さの和と一致する(Fenwick 木)" )
{
    for( float y = 0.0f; y < 12000.0f; y += 150.0f )
    {
        set_scroll( y );
    }
    for( u32 i = 0; i < 200; ++i )
    {
        REQUIRE( list->offset_of( i ) == doctest::Approx( true_offset( i ) ) );
    }
    CHECK( list->statistics().height == doctest::Approx( true_offset( 200 ) - 2.0 ) );
    CHECK( list->at_bottom() );
}

TEST_CASE_FIXTURE( fixture, "virtual_list: 見ている所より上の高さが変わっても、見ている項目は画面の同じ位置に残る" )
{
    set_scroll( 3000.0f );   // 途中まで飛ぶ(上は見込みのまま)
    const u32 anchor = first_visible();
    REQUIRE( anchor != no_item );
    const float before = screen_top( anchor );

    // 上へ少しずつ戻ると、見込みだった項目が測った高さに替わる。見ていた項目は動かない(位置はスクロールで合わせる)
    float y = doc.scroll( scroll ).y;
    for( int k = 0; k < 3; ++k )
    {
        y -= 30.0f;
        set_scroll( y );
        y = doc.scroll( scroll ).y;
    }
    CHECK( screen_top( anchor ) == doctest::Approx( before + 90.0f ).epsilon( 0.001 ) );

    // 見えている一番上より前の項目の高さを変える
    const u32 top = first_visible();
    const float top_before = screen_top( top );
    REQUIRE( top > list->statistics().first );   // 上の overscan に項目がある
    heights[ top - 1 ] += 50.0f;
    list->refresh( top - 1 );
    step();
    CHECK( screen_top( top ) == doctest::Approx( top_before ) );
    CHECK( list->offset_of( top ) - list->offset_of( top - 1 ) == doctest::Approx( heights[ top - 1 ] + 2.0f ) );
}

TEST_CASE( "virtual_list: 下に付いたままなら増えても一番下、上を見ていれば動かない" )
{
    fixture f( 0, { .estimated_height = 30.0f, .gap = 2.0f, .overscan = 40.0f, .stick_to_bottom = true } );
    for( u32 i = 0; i < 40; ++i )
    {
        f.heights.push_back( 20.0f + static_cast<float>( i % 4 ) * 15.0f );
        f.list->append( 1 );
        f.step();
        CHECK( f.list->at_bottom() );
    }
    CHECK( f.doc.scroll( f.scroll ).y > 0.0f );
    const node last = f.list->node_of( 39 );
    CHECK( f.doc.bounds( last ).max.y == doctest::Approx( f.doc.content_bounds( f.scroll ).max.y ) );

    // 上を見ているときに足しても動かない
    f.set_scroll( 100.0f );
    const float y = f.doc.scroll( f.scroll ).y;
    f.heights.push_back( 50.0f );
    f.list->append( 1 );
    f.step();
    CHECK( f.doc.scroll( f.scroll ).y == doctest::Approx( y ) );
    CHECK_FALSE( f.list->at_bottom() );

    // 一番下へ戻すとまた追う
    f.list->scroll_to_bottom();
    f.step();
    CHECK( f.list->at_bottom() );
    f.heights.push_back( 60.0f );
    f.list->append( 1 );
    f.step();
    CHECK( f.list->at_bottom() );
}

TEST_CASE( "virtual_list: 最初から項目があっても、下に付いたまま始まる(初めて並べて幅と高さが決まっても追うのをやめない)" )
{
    fixture f( 100, { .estimated_height = 30.0f, .gap = 2.0f, .overscan = 40.0f, .stick_to_bottom = true } );
    CHECK( f.list->at_bottom() );
    CHECK( f.list->statistics().end == 100 );
    f.heights.push_back( 50.0f );
    f.list->append( 1 );
    f.step();
    CHECK( f.list->at_bottom() );
    CHECK( f.list->statistics().end == 101 );
}

TEST_CASE_FIXTURE( fixture, "virtual_list: 前から捨てると番号がずれ、見ている項目は画面の同じ位置に残る(bind し直さない)" )
{
    set_scroll( 1500.0f );
    const u32 anchor = first_visible();
    const float before = screen_top( anchor );
    const node n = list->node_of( anchor );
    const u32 binds_before = binds;
    heights.erase( heights.begin(), heights.begin() + 10 );
    list->remove_front( 10 );
    step();
    CHECK( list->count() == 190 );
    CHECK( list->node_of( anchor - 10 ) == n );
    CHECK( screen_top( anchor - 10 ) == doctest::Approx( before ) );
    CHECK( binds - binds_before < 5 );   // 新しく見えた項目だけ
    CHECK( list->offset_of( 0 ) == 0.0 );
}

TEST_CASE( "virtual_list: 下に付いたまま前から捨てる(上限のあるログ)" )
{
    fixture f( 0, { .estimated_height = 30.0f, .gap = 2.0f, .overscan = 40.0f, .stick_to_bottom = true } );
    for( u32 i = 0; i < 300; ++i )
    {
        f.heights.push_back( 20.0f + static_cast<float>( i % 3 ) * 10.0f );
        f.list->append( 1 );
        if( f.list->count() > 50 )
        {
            f.heights.erase( f.heights.begin() );
            f.list->remove_front( 1 );
        }
        f.step();
        REQUIRE( f.list->at_bottom() );
    }
    CHECK( f.list->count() == 50 );
    CHECK( f.doc.bounds( f.list->node_of( 49 ) ).max.y == doctest::Approx( f.doc.content_bounds( f.scroll ).max.y ) );
}

TEST_CASE_FIXTURE( fixture, "virtual_list: 幅が変わったら置き直して測り直す" )
{
    layout_style& l = doc.edit_layout( scroll );
    l.width = length::px( 120.0f );
    step();
    const auto& s = list->statistics();
    for( u32 i = s.first; i < s.end; ++i )
    {
        CHECK( doc.bounds( list->node_of( i ) ).width() == doctest::Approx( 120.0f ) );
    }
}

TEST_CASE_FIXTURE( fixture, "virtual_list: フォーカスのある項目は残し、scroll_to は上・下・近い方に合わせる" )
{
    fixture& f = *this;
    doc.edit_visual( list->node_of( 1 ) ).focusable = true;
    ui.set_focus( list->node_of( 1 ) );
    const node focused = list->node_of( 1 );
    set_scroll( 5000.0f );
    CHECK( list->node_of( 1 ) == focused );
    CHECK( list->index_of( doc.first_child( focused ) ) == 1 );
    ui.set_focus( {} );

    list->scroll_to( 100, virtual_list::scroll_align::start );
    f.step();
    CHECK( screen_top( 100 ) == doctest::Approx( doc.content_bounds( scroll ).min.y ).epsilon( 0.01 ) );
    list->scroll_to( 120, virtual_list::scroll_align::end );
    f.step();
    CHECK( doc.bounds( list->node_of( 120 ) ).max.y == doctest::Approx( doc.content_bounds( scroll ).max.y ).epsilon( 0.01 ) );
    const float y = doc.scroll( scroll ).y;
    list->scroll_to( list->statistics().first + 3 );   // 見えていれば動かさない
    f.step();
    CHECK( doc.scroll( scroll ).y == doctest::Approx( y ) );
    CHECK( list->index_of( doc.root() ) == no_item );
}

TEST_CASE( "virtual_list: 10 万個でも作る要素は見えている分だけで、足す・捨てる・飛ぶは速い" )
{
    fixture f( 0 );
    for( u32 i = 0; i < 100000; ++i )
    {
        f.heights.push_back( 20.0f + static_cast<float>( i % 9 ) * 5.0f );
    }
    const auto start = std::chrono::steady_clock::now();
    f.list->append( 100000 );
    f.step();
    f.set_scroll( 1.0e6f );
    f.set_scroll( 2.0e6f );
    f.heights.erase( f.heights.begin(), f.heights.begin() + 50000 );
    f.list->remove_front( 50000 );
    f.step();
    const double ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();
    CHECK( f.list->count() == 50000 );
    CHECK( f.list->statistics().slots < 40 );
    MESSAGE( "10 万個を足して飛んで半分捨てる: " << ms << " ms" );
    CHECK( ms < 2000.0 );   // asan でも十分に速い(目安)
}
