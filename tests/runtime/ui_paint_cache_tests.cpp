// UI の使い回し: draw_list::replay(命令の区間のコピー)、document::paint() の変わらない部分木の命令の使い回し、
// 文字の要素のシェーピングの使い回し。どれも「使い回さないときと同じ結果」を確認する。

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    using ne::test::read_file;

    const font& japanese()
    {
        static const font f = [] {
            auto r = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE_MESSAGE( r.has_value(), "tests/assets のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    bool same_bytes( const auto& a, const auto& b )
    {
        return std::memcmp( &a, &b, sizeof( a ) ) == 0;
    }

    // 切り抜き・枠線・グラデーション・変形を使う命令(回った変形の中の切り抜きと、辺ごとの枠線も)
    void add_sample( draw_list& list, glm::vec2 offset )
    {
        list.add_box( rect::from_size( offset, glm::vec2( 100.0f, 50.0f ) ), { .fill = color::rgb( 0x336699 ) } );
        list.push_clip( rect::from_size( offset + glm::vec2( 10.0f ), glm::vec2( 80.0f, 30.0f ) ), corner_radii::all( 6.0f ) );
        box_style sides{ .fill = color::rgb( 0x202020 ) };
        sides.border.left = { 2.0f, color::rgb( 0xFF0000 ) };   // 辺ごとの枠線(表に足す)
        list.add_box( rect::from_size( offset + glm::vec2( 5.0f ), glm::vec2( 200.0f, 10.0f ) ), sides );
        list.add_box( rect::from_size( offset + glm::vec2( 12.0f ), glm::vec2( 20.0f ) ), { .gradient = gradient_style::linear( color::rgb( 0x112233 ), color::white() ) } );
        list.push_transform( transform_2d::around( offset + glm::vec2( 50.0f ), glm::vec2( 1.0f ), glm::vec2( 0.0f ), 30.0f ) );
        list.push_clip( rect::from_size( offset + glm::vec2( 20.0f ), glm::vec2( 40.0f ) ) );
        list.add_box( rect::from_size( offset + glm::vec2( 30.0f ), glm::vec2( 20.0f ) ), { .fill = color::white() } );
        list.pop_clip();
        list.pop_transform();
        list.add_box( rect::from_size( offset + glm::vec2( 500.0f ), glm::vec2( 10.0f ) ), { .fill = color::white() } );   // 切り抜きの外(省く)
        list.pop_clip();
    }

    // 2 つの draw_list が同じ命令を持つ
    void check_same_lists( const draw_list& a, const draw_list& b )
    {
        REQUIRE( a.primitives().size() == b.primitives().size() );
        for( std::size_t i = 0; i < a.primitives().size(); ++i )
        {
            CHECK_MESSAGE( same_bytes( a.primitives()[ i ], b.primitives()[ i ] ), "primitive ", i );
        }
        REQUIRE( a.clips().size() == b.clips().size() );
        for( std::size_t i = 0; i < a.clips().size(); ++i )
        {
            CHECK_MESSAGE( same_bytes( a.clips()[ i ], b.clips()[ i ] ), "clip ", i );
        }
        REQUIRE( a.borders().size() == b.borders().size() );
        for( std::size_t i = 0; i < a.borders().size(); ++i )
        {
            CHECK( same_bytes( a.borders()[ i ], b.borders()[ i ] ) );
        }
        REQUIRE( a.gradient_stops().size() == b.gradient_stops().size() );
        for( std::size_t i = 0; i < a.gradient_stops().size(); ++i )
        {
            CHECK( same_bytes( a.gradient_stops()[ i ], b.gradient_stops()[ i ] ) );
        }
        REQUIRE( a.transforms().size() == b.transforms().size() );
        for( std::size_t i = 0; i < a.transforms().size(); ++i )
        {
            CHECK( same_bytes( a.transforms()[ i ], b.transforms()[ i ] ) );
        }
        CHECK( a.culled_count() == b.culled_count() );
        CHECK( a.content_hash() == b.content_hash() );
    }

    // キャッシュを使わない描き方と同じ命令か。切り抜きの中へは直接描くので、大きな切り抜きの中に描いたもの(切り抜きの番号が 1 つずれる)と比べる
    void check_same_as_uncached( const document& doc )
    {
        draw_list cached;
        doc.paint( cached );
        draw_list direct;
        direct.push_clip( rect{ glm::vec2( -1.0e6f ), glm::vec2( 1.0e6f ) } );
        doc.paint( direct );
        direct.pop_clip();

        REQUIRE( cached.primitives().size() == direct.primitives().size() );
        for( std::size_t i = 0; i < cached.primitives().size(); ++i )
        {
            shader::ui_primitive p = direct.primitives()[ i ];
            const u32 clip = p.clip & shader::ui_clip_mask;
            p.clip = ( p.clip & ~shader::ui_clip_mask ) | ( clip == 0 ? 0u : clip - 1 );
            const shader::ui_primitive& c = cached.primitives()[ i ];
            CHECK_MESSAGE( same_bytes( c, p ), "primitive ", i, " kind ", c.kind, " rect ", c.rect.x, ",", c.rect.y );
        }
        REQUIRE( cached.clips().size() + 1 == direct.clips().size() );
        for( std::size_t i = 1; i < cached.clips().size(); ++i )
        {
            CHECK_MESSAGE( same_bytes( cached.clips()[ i ], direct.clips()[ i + 1 ] ), "clip ", i );
        }
        REQUIRE( cached.borders().size() == direct.borders().size() );
        REQUIRE( cached.transforms().size() == direct.transforms().size() );
        CHECK( cached.culled_count() == direct.culled_count() );
    }
}

TEST_CASE( "draw_list::replay: 区間の命令を、切り抜き・枠線・変形の番号を付け直してコピーする" )
{
    draw_list source;
    add_sample( source, glm::vec2( 0.0f ) );   // 区間の前にも命令がある(番号がずれる)
    source.push_clip( rect{ glm::vec2( -1000.0f ), glm::vec2( 1000.0f ) } );
    const draw_list::replay_state entry = source.current_replay_state();
    const draw_list::marker from = source.mark();
    add_sample( source, glm::vec2( 300.0f, 0.0f ) );
    const draw_list::marker to = source.mark();
    source.pop_clip();

    // 同じ切り抜きの中へコピーしたものは、そこへ直接描いたものと同じ
    draw_list direct;
    draw_list replayed;
    for( draw_list* list : { &direct, &replayed } )
    {
        list->add_box( rect::from_size( glm::vec2( 0.0f ), glm::vec2( 5.0f ) ), { .fill = color::white() } );
        list->push_clip( rect{ glm::vec2( -1000.0f ), glm::vec2( 1000.0f ) } );
    }
    REQUIRE( replayed.current_replay_state() == entry );
    REQUIRE( replayed.can_replay() );
    add_sample( direct, glm::vec2( 300.0f, 0.0f ) );
    replayed.replay( source, from, to );
    check_same_lists( direct, replayed );

    // 区間の後にも続けて描ける
    for( draw_list* list : { &direct, &replayed } )
    {
        list->pop_clip();
        add_sample( *list, glm::vec2( 0.0f, 200.0f ) );
    }
    check_same_lists( direct, replayed );

    // 変形の中ではコピーできない
    replayed.push_transform( transform_2d::scaling( glm::vec2( 2.0f ) ) );
    CHECK_FALSE( replayed.can_replay() );
    replayed.pop_transform();
    CHECK( replayed.can_replay() );
}

namespace
{
    struct paint_fixture
    {
        text_system text;
        font_library fonts;
        style_sheet sheet;
        document doc{ text };
        float canvas_value = 10.0f;   // canvas が描くときに読む外の値(変えても document は知らない)

        node list;
        std::vector<node> rows;
        node scroller;
        node spinner;
        node canvas;
        node hidden;

        paint_fixture()
        {
            fonts.add( "body", japanese() );
            doc.set_fonts( fonts );
            parse_style_sheet( R"(
.screen { flex-direction: column; width: 100%; height: 100%; }
.list { flex-direction: column; padding: 4px; gap: 2px; }
.row { flex-direction: row; height: 24px; gap: 4px; background: #202020; transition: background 0.1s linear; }
.row:hover { background: #404040; }
.row:selected .label { color: #ffcc00; }
.icon { width: 16px; height: 16px; border-radius: 4px; background: #6080c0; }
.label { font-size: 13px; color: #c0c0c0; }
.scroller { height: 60px; overflow: scroll; border-radius: 6px; background: #101010; border-left: 2px #ff0000; }
.spinner { width: 20px; height: 20px; background: #ffffff; transform: rotate(30deg); }
.faded { opacity: 0.5; }
.gone { display: none; }
)",
                               sheet, "paint.nss" );
            doc.add_style_sheet( sheet );
            const node screen = doc.create( doc.root(), "screen" );
            list = doc.create( screen, "list" );
            for( int i = 0; i < 6; ++i )
            {
                const node row = doc.create( list, "row" );
                doc.create( row, "icon" );
                doc.set_classes( doc.create_text( row, "行 " + std::to_string( i ) + " の名前" ), "label" );
                rows.push_back( row );
            }
            scroller = doc.create( screen, "scroller" );
            for( int i = 0; i < 8; ++i )
            {
                doc.set_classes( doc.create_text( scroller, "スクロールする行 " + std::to_string( i ) ), "label" );
            }
            spinner = doc.create( screen, "spinner" );
            doc.create( spinner, "icon" );
            layout_style sized;
            sized.width = length::px( 40.0f );
            sized.height = length::px( 20.0f );
            canvas = doc.create_canvas(
                screen,
                [ this ]( draw_list& out, const canvas_context& c ) {
                    out.add_box( rect::from_size( c.content.min, glm::vec2( canvas_value, 4.0f ) ), { .fill = color::white() } );
                },
                sized );
            hidden = doc.create( screen, "row gone" );
            doc.create( hidden, "icon" );
        }

        void frame( float delta_time = 0.0f ) { doc.update( glm::vec2( 400.0f, 600.0f ), 1.0f, delta_time ); }
    };
}

TEST_CASE_FIXTURE( paint_fixture, "document::paint: 変わらない部分木の命令を使い回しても、使い回さないときと同じ命令になる" )
{
    frame();
    check_same_as_uncached( doc );
    check_same_as_uncached( doc );   // 何も変わらない

    int steps = 0;
    const auto step = [ & ]( auto change, float delta_time = 0.0f ) {
        change();
        frame( delta_time );
        const std::string label = "step " + std::to_string( ++steps );
        INFO( label );
        check_same_as_uncached( doc );
    };
    SUBCASE( "状態・トランジション・クラス" )
    {
        step( [ & ] { doc.set_state( rows[ 2 ], state_bit::hover, true ); } );
        step( [] {}, 0.05f );   // トランジションの途中
        step( [] {}, 0.1f );    // 終わり
        step( [ & ] { doc.set_state( rows[ 2 ], state_bit::hover, false ); doc.set_state( rows[ 3 ], state_bit::hover, true ); }, 0.2f );
        step( [ & ] { doc.set_state( rows[ 4 ], state_bit::selected, true ); } );   // 子孫の文字の色
        step( [ & ] { doc.add_class( list, "faded" ); } );                       // 先祖の不透明度
        step( [ & ] { doc.remove_class( list, "faded" ); } );
        step( [ & ] { doc.toggle_class( hidden, "gone", false ); } );            // 現れる
        step( [ & ] { doc.toggle_class( rows[ 0 ], "gone", true ); } );          // 消えて後ろの行が上へ
    }
    SUBCASE( "文字・木・スクロール・スクロールバー・canvas" )
    {
        step( [ & ] { doc.set_text( doc.first_child( scroller ), "ずっと長くなった最初の行の文字" ); } );
        step( [ & ] { doc.set_scroll( scroller, glm::vec2( 0.0f, 30.0f ) ); } );
        step( [ & ] { doc.set_scrollbar_state( scroller, 1, scrollbar_state::hovered ); } );
        step( [ & ] { doc.move( rows[ 5 ], list, rows[ 0 ] ); } );   // 並びを変える
        step( [ & ] { doc.destroy( rows[ 1 ] ); } );
        step( [ & ] {
            const node row = doc.create( list, "row" );   // 消した要素の番号を使い回す
            doc.set_classes( doc.create_text( row, "新しい行" ), "label" );
        } );
        step( [ & ] { canvas_value = 30.0f; } );   // canvas は毎回描く
        step( [ & ] { doc.edit_visual( spinner ).opacity = 0.5f; } );
        step( [ & ] { doc.edit_layout( list ).padding = edges::all( 10.0f ); } );   // 子がすべて動く
        frame();
        doc.update( glm::vec2( 300.0f, 600.0f ), 1.5f );   // 倍率と画面の大きさ
        check_same_as_uncached( doc );
    }
}

TEST_CASE_FIXTURE( paint_fixture, "document::paint: 何も変わらなければ前の命令をそのまま使い、別の命令の後ろにも足せる" )
{
    frame();
    draw_list first;
    doc.paint( first );
    frame();
    draw_list again;
    doc.paint( again );
    check_same_lists( first, again );

    // ほかの document の命令の後ろ(番号がずれる)に足しても、単独で描いたものの後ろの部分と同じ
    draw_list combined;
    add_sample( combined, glm::vec2( 0.0f ) );
    const std::size_t before = combined.primitives().size();
    doc.paint( combined );
    REQUIRE( combined.primitives().size() == before + first.primitives().size() );
    CHECK( combined.primitives()[ before ].rect == first.primitives()[ 0 ].rect );
}

TEST_CASE_FIXTURE( paint_fixture, "文字の要素: 幅だけ変わればシェーピングし直さず、文字・大きさ・フォントが変われば並べ直す" )
{
    layout_style column;
    column.width = length::px( 120.0f );
    const node box = doc.create( doc.root(), column );
    const node paragraph = doc.create_text( box, "レンダーグラフはパスの宣言から依存を求め、バリアを置く。The quick brown fox jumps over the lazy dog.",
                                            { .size = 14.0f } );
    frame();
    const u64 shaped = text.statistics().shapings;
    const std::size_t lines = doc.text_layout_of( paragraph )->lines().size();

    doc.edit_layout( box ).width = length::px( 240.0f );
    frame();
    CHECK( doc.statistics().text_layouts > 0 );           // 折り返しはやり直す
    CHECK( text.statistics().shapings == shaped );        // シェーピングはしない
    CHECK( doc.text_layout_of( paragraph )->lines().size() < lines );

    doc.set_text( paragraph, "別の文字" );
    frame();
    CHECK( text.statistics().shapings > shaped );
    const u64 after_text = text.statistics().shapings;

    doc.set_text_content( paragraph, { .size = 20.0f } );
    frame();
    CHECK( text.statistics().shapings > after_text );
    const u64 after_size = text.statistics().shapings;

    fonts.set_language( "ja" );   // フォントの並びが変わった(version)
    frame();
    CHECK( text.statistics().shapings > after_size );
}
