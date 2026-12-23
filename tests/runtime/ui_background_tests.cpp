// 背景の画像(background-image)と画像の枠(border-image): .nss の書き方、図形への詰め方、9 分割の画像の座標、登録が変わったときの描き直し

#include "ne/interop/nine_slice.h"
#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    bool same( glm::vec4 a, glm::vec4 b ) { return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec4( 1e-3f ) ) ); }

    struct background_fixture
    {
        text_system text_engine;
        document doc{ text_engine };
        style_sheet sheet;
        style_parse_result last;
        node n;

        background_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
            doc.set_inline_image( "paper", 5, glm::vec2( 40.0f, 20.0f ) );
            doc.set_inline_image( "frame", 6, glm::vec2( 30.0f, 60.0f ) );
            n = doc.create( doc.root(), "x" );
        }

        void load( std::string_view declarations )
        {
            sheet.clear();
            last = parse_style_sheet( ".x { width: 200px; height: 100px; " + std::string( declarations ) + " }", sheet, "background.nss" );
        }
        const visual_style& style( std::string_view declarations )
        {
            load( declarations );
            CHECK( last.messages.empty() );
            doc.update( glm::vec2( 1000.0f ) );
            return doc.visual( n );
        }
        std::vector<shader::ui_primitive> paint( std::string_view declarations, float scale = 1.0f )
        {
            style( declarations );
            doc.update( glm::vec2( 1000.0f ), scale );
            draw_list list;
            doc.paint( list );
            clips = list.clips().size();
            return { list.primitives().begin(), list.primitives().end() };
        }
        std::size_t clips = 0;
    };

    offset_2d percent( float x, float y ) { return { offset_length::percent( x ), offset_length::percent( y ) }; }
}

TEST_CASE_FIXTURE( background_fixture, "background: 省略形は 画像・位置 / 大きさ・繰り返し・色 を順不同で読み、書かなかったものは既定に戻す" )
{
    background_image_style s = style( "background: url( \"textures/a b.png\" ) center / cover no-repeat #102030;" ).background_image;
    CHECK( s.image.text() == "textures/a b.png" );
    CHECK( s.position == percent( 50, 50 ) );
    CHECK( s.size.kind == background_size::mode::cover );
    CHECK( s.repeat == background_repeat{ false, false } );
    CHECK( doc.visual( n ).background.fill == color::rgb( 0x102030 ) );

    s = style( "background: #fff repeat-x 10px 100%/20px auto url(paper);" ).background_image;
    CHECK( s.image == image_name( "paper" ) );
    CHECK( s.position == offset_2d( 10.0f, offset_length::percent( 100.0f ) ) );
    CHECK( s.size == background_size{ .width = length::px( 20 ) } );
    CHECK( s.repeat == background_repeat{ true, false } );

    // 後の省略形は前の画像・位置を消す
    s = style( "background: url(paper) right no-repeat; background: #fff;" ).background_image;
    CHECK( s == background_image_style{} );
    // 個別の項目は、書いた所だけ変える
    s = style( "background: url(paper) right no-repeat; background-size: 50%; background-color: #123456;" ).background_image;
    CHECK( s.image == image_name( "paper" ) );
    CHECK( s.size.width == length::percent( 50 ) );
    CHECK( s.position == percent( 100, 50 ) );

    CHECK( style( "background-image: linear-gradient( #000, #fff );" ).background.gradient.has_value() );
    CHECK_FALSE( style( "background-image: linear-gradient( #000, #fff ); background-image: url(paper);" ).background.gradient.has_value() );
    CHECK_FALSE( style( "background: url(paper); background: none;" ).background_image.image );
    CHECK( style( "background-repeat: repeat no-repeat;" ).background_image.repeat == background_repeat{ true, false } );
    CHECK( style( "background: url(paper) center; background: initial;" ).background_image == background_image_style{} );
}

TEST_CASE_FIXTURE( background_fixture, "background・border-image: 対応していない書き方と書き間違いを分けて知らせ、値は変えない" )
{
    for( const char* text : { "background: url(a), url(b);", "background-image: url(a), url(b);", "background: url(a) fixed;", "background-image: image-set( url(a) 1x );",
                              "background: url(a) right 3px top 2px;", "border-image: url(a) 3 / 1 / 2;", "border-image-width: 10%;", "border-image-repeat: space;",
                              "border-image-outset: 1px;", "color: url(a);" } )
    {
        CAPTURE( text );
        load( text );
        CHECK( last.unsupported == 1 );
        doc.update( glm::vec2( 1000.0f ) );
        CHECK_FALSE( doc.visual( n ).background_image.image );
        CHECK_FALSE( doc.visual( n ).border_image.image );
    }
    for( const char* text : { "background-image: url();", "background: url(a) banana;", "background: url(a) / cover;", "background-size: cover 3px;", "background-size: -3px;",
                              "background-repeat: repeat-x repeat;", "border-image: url(a) fill fill 3;", "border-image-slice: 3px;", "border-image: url(a) / 3px;" } )
    {
        CAPTURE( text );
        load( text );
        CHECK( last.errors + last.unsupported == 1 );
        CHECK( last.unsupported == 0 );
    }
}

TEST_CASE_FIXTURE( background_fixture, "背景の画像: 繰り返しは図形 1 つの uv で表し、色の上・枠線の下に描く。基準は枠線の内側" )
{
    // 元の大きさ(40 x 20)で左上から並べる: 横 5 枚・縦 5 枚
    auto p = paint( "background: url(paper) #fff;" );
    REQUIRE( p.size() == 2 );
    CHECK( p[ 0 ].kind == shader::ui_kind_box );
    CHECK( p[ 1 ].kind == shader::ui_kind_image );
    CHECK( p[ 1 ].texture == 5 );
    CHECK( same( p[ 1 ].rect, { 0, 0, 200, 100 } ) );
    CHECK( same( p[ 1 ].extra, { 0, 0, 5, 5 } ) );
    CHECK( p[ 1 ].color2 == ( shader::ui_repeat_x | shader::ui_repeat_y ) );
    CHECK( same( paint( "background: url(paper);", 2.0f )[ 0 ].extra, { 0, 0, 5, 5 } ) );   // 倍率は画像にも掛かる

    // 枠線の内側(190 x 90)の左上から。枠線の下(左に 5px = 1/8 枚)まで続き、枠線が一番手前
    p = paint( "background: url(paper); border: 5px #f00;" );
    REQUIRE( p.size() == 2 );
    CHECK( same( p[ 0 ].extra, { -0.125f, -0.25f, 4.875f, 4.75f } ) );
    CHECK( p[ 1 ].kind == shader::ui_kind_box );
    CHECK( p[ 1 ].border_width == 5.0f );
    CHECK( p[ 1 ].color == 0 );

    // 繰り返さない: 画像の所だけ
    p = paint( "background: url(paper) right bottom no-repeat;" );
    REQUIRE( p.size() == 1 );
    CHECK( same( p[ 0 ].rect, { 160, 80, 200, 100 } ) );
    CHECK( same( p[ 0 ].extra, { 0, 0, 1, 1 } ) );
    CHECK( p[ 0 ].color2 == 0 );
    p = paint( "background: url(paper) center repeat-y;" );
    CHECK( same( p[ 0 ].rect, { 80, 0, 120, 100 } ) );
    CHECK( p[ 0 ].color2 == shader::ui_repeat_y );
    CHECK( paint( "background: url(paper) 300px 0 no-repeat;" ).empty() );   // 外
}

TEST_CASE_FIXTURE( background_fixture, "背景の画像: background-size と角の丸み。大きさの分からない画像は枠線の内側いっぱい" )
{
    auto p = paint( "background: url(paper) center / cover; border-radius: 8px;" );   // 200 x 100 は同じ比
    REQUIRE( p.size() == 1 );
    CHECK( same( p[ 0 ].extra, { 0, 0, 1, 1 } ) );
    CHECK( p[ 0 ].color2 == 0 );   // 1 枚に収まれば繰り返さない
    CHECK( p[ 0 ].radii == glm::vec4( 8.0f ) );
    CHECK( clips == 1 );
    p = paint( "background: url(paper) center / cover; height: 200px;" );   // 縦に合わせて 400 x 200。横の真ん中の半分
    CHECK( same( p[ 0 ].extra, { 0.25f, 0, 0.75f, 1 } ) );
    p = paint( "background: url(paper) center / contain no-repeat; height: 200px; border-radius: 8px;" );
    CHECK( same( p[ 0 ].rect, { 0, 50, 200, 150 } ) );
    CHECK( p[ 0 ].radii == glm::vec4( 0.0f ) );
    p = paint( "background: url(paper) 0 0 / 50% auto no-repeat;" );
    CHECK( same( p[ 0 ].rect, { 0, 0, 100, 50 } ) );
    p = paint( "background: url(paper) 0 0 / auto 40px no-repeat;" );
    CHECK( same( p[ 0 ].rect, { 0, 0, 80, 40 } ) );
    p = paint( "background: url(paper) 0 0 / 10px 100% no-repeat; border-radius: 8px;" );   // 角にかかるので、要素の丸みで切り抜く
    CHECK( same( p[ 0 ].rect, { 0, 0, 10, 100 } ) );
    CHECK( p[ 0 ].clip != 0 );
    CHECK( clips == 2 );

    doc.set_inline_image( "unsized", 9 );
    p = paint( "background: url(unsized); border: 10px #0000;" );
    REQUIRE( p.size() == 1 );
    CHECK( same( p[ 0 ].extra, { -10.0f / 180.0f, -0.125f, 190.0f / 180.0f, 1.125f } ) );
}

TEST_CASE_FIXTURE( background_fixture, "画像の枠: 切る位置と太さを図形 1 つに詰め、枠線の色の代わりに描く。画像が無い間は枠線" )
{
    const border_image_style s = style( "border-image: url( frame ) 10 20% fill / 2 4px round stretch;" ).border_image;
    CHECK( s.slice == offset_edges{ offset_length::percent( 20 ), 10.0f, offset_length::percent( 20 ), 10.0f } );
    CHECK( s.fill );
    CHECK( s.width == offset_edges{ 4.0f, offset_length::percent( 200 ), 4.0f, offset_length::percent( 200 ) } );
    CHECK( s.repeat == border_image_repeat{ slice_repeat::round, slice_repeat::stretch } );

    auto p = paint( "border: 8px #f00; border-image: url(frame) 10 5 20 15;", 2.0f );
    REQUIRE( p.size() == 1 );
    CHECK( p[ 0 ].kind == shader::ui_kind_nine_slice );
    CHECK( p[ 0 ].texture == 6 );
    CHECK( same( p[ 0 ].rect, { 0, 0, 400, 200 } ) );
    CHECK( same( p[ 0 ].radii, glm::vec4( 16.0f ) ) );                                          // 枠線の太さ x 倍率
    CHECK( same( p[ 0 ].extra, { 15.0f / 30.0f, 10.0f / 60.0f, 5.0f / 30.0f, 20.0f / 60.0f } ) );   // 左・上・右・下
    CHECK( p[ 0 ].color2 == 0 );
    CHECK( doc.content_bounds( n ).min == glm::vec2( 16.0f ) );   // 場所は border-width で空く

    // 並べる枚数: 上の辺の倍率(8 / 10)で、間の 184px を真ん中の画像(10px x 0.8)で割る
    p = paint( "border: 8px #f00; border-image: url(frame) 10 repeat round;" );
    CHECK( std::bit_cast<float>( p[ 0 ].border_color ) == doctest::Approx( 23.0f ) );
    CHECK( p[ 0 ].border_width == doctest::Approx( std::round( 84.0f / 32.0f ) ) );

    // 太さの和が収まらなければ縮める
    p = paint( "border-image: url(frame) 10 / 150px;" );
    CHECK( same( p[ 0 ].radii, glm::vec4( 50.0f ) ) );

    p = paint( "border: 8px #f00; border-image: url(nope) 10;" );
    REQUIRE( p.size() == 1 );
    CHECK( p[ 0 ].kind == shader::ui_kind_box );
    CHECK( p[ 0 ].border_width == 8.0f );
    // 背景の画像・色と一緒に
    p = paint( "background: url(paper) #fff; border: 8px #f00; border-image: url(frame) 10;" );
    REQUIRE( p.size() == 3 );
    CHECK( p[ 2 ].kind == shader::ui_kind_nine_slice );
}

TEST_CASE( "画像の枠: 縦横の倍率が違う変形では、太さも縦横それぞれに掛ける" )
{
    draw_list list;
    list.push_transform( transform_2d::scaling( glm::vec2( 2.0f, 3.0f ) ) );
    list.add_nine_slice( rect::from_size( glm::vec2( 0.0f ), glm::vec2( 100.0f ) ), 4, { .widths = glm::vec4( 10.0f ), .source = glm::vec4( 0.25f ) } );
    list.pop_transform();
    list.add_nine_slice( rect::from_size( glm::vec2( 0.0f ), glm::vec2( 100.0f ) ), shader::invalid_index, {} );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].rect == glm::vec4( 0, 0, 200, 300 ) );
    CHECK( list.primitives()[ 0 ].radii == glm::vec4( 20, 30, 20, 30 ) );
}

TEST_CASE( "shader::nine_slice: 端は端の画像、間は伸ばすか並べる。境目では半分の点を避け、微分は座標の増え方と合う" )
{
    namespace ns = shader::nine_slice;
    const ns::axis stretched{ 100.0f, 10.0f, 20.0f, 0.25f, 0.5f, 0.0f, 0.01f };
    CHECK( ns::sample_at( stretched, 0.0f ).x == 0.0f );
    CHECK( ns::sample_at( stretched, 5.0f ).x == doctest::Approx( 0.125f ) );
    CHECK( ns::sample_at( stretched, 9.99f ).x == doctest::Approx( 0.245f ) );   // 境目の手前と先で、隣の部分を読まない
    CHECK( ns::sample_at( stretched, 10.0f ).x == doctest::Approx( 0.255f ) );
    CHECK( ns::sample_at( stretched, 45.0f ).x == doctest::Approx( 0.375f ) );
    CHECK( ns::sample_at( stretched, 80.0f ).x == doctest::Approx( 0.495f ) );
    CHECK( ns::sample_at( stretched, 80.01f ).x == doctest::Approx( 0.505f ) );
    CHECK( ns::sample_at( stretched, 90.0f ).x == doctest::Approx( 0.75f ) );
    CHECK( ns::sample_at( stretched, 100.0f ).x == doctest::Approx( 1.0f ) );
    CHECK( ns::sample_at( stretched, 130.0f ).x == doctest::Approx( 1.0f ) );   // 外へ広げた 1 ピクセルは端の色
    for( const float x : { 3.0f, 30.0f, 95.0f } )
    {
        const float slope = ( ns::sample_at( stretched, x + 0.5f ).x - ns::sample_at( stretched, x - 0.5f ).x );
        CHECK( ns::sample_at( stretched, x ).y == doctest::Approx( slope ).epsilon( 0.001 ) );
    }
    // 太さ 0 の側
    const ns::axis open{ 100.0f, 0.0f, 0.0f, 0.25f, 0.25f, 0.0f, 0.01f };
    CHECK( ns::sample_at( open, 0.0f ).x == doctest::Approx( 0.255f ) );
    CHECK( ns::sample_at( open, 100.0f ).x == doctest::Approx( 0.745f ) );

    // 整数の枚数: 始まりから。真ん中の画像は 0.25〜0.75 で、端の半分の点は避ける
    const ns::axis round{ 100.0f, 10.0f, 10.0f, 0.25f, 0.25f, 4.0f, 0.01f };
    CHECK( ns::sample_at( round, 10.0f ).x == doctest::Approx( 0.255f ) );
    CHECK( ns::sample_at( round, 20.0f ).x == doctest::Approx( 0.5f ) );
    CHECK( ns::sample_at( round, 40.0f ).x == doctest::Approx( ns::sample_at( round, 20.0f ).x ) );
    CHECK( ns::sample_at( round, 20.0f ).y == doctest::Approx( 0.5f * 4.0f / 80.0f ) );
    // 端数の枚数: 真ん中の 1 枚が中心に来て、両端は同じだけ切れる
    const ns::axis repeat{ 100.0f, 10.0f, 10.0f, 0.25f, 0.25f, 2.5f, 0.01f };
    CHECK( ns::sample_at( repeat, 50.0f ).x == doctest::Approx( 0.5f ) );
    CHECK( ns::sample_at( repeat, 14.0f ).x - 0.5f == doctest::Approx( 0.5f - ns::sample_at( repeat, 86.0f ).x ) );
}

TEST_CASE_FIXTURE( background_fixture, "画像の登録: 後から登録・外した・替えた画像は、使っている要素だけを描き直す。規則が使う画像の一覧" )
{
    const node other = doc.create( doc.root(), "y" );
    (void)other;
    CHECK( paint( "background: url(late);" ).empty() );
    const auto count = [ & ] {
        doc.update( glm::vec2( 1000.0f ) );
        draw_list list;
        doc.paint( list );
        return list.primitives().empty() ? 0u : list.primitives()[ 0 ].texture;
    };
    doc.set_inline_image( "late", 11, glm::vec2( 10.0f ) );
    CHECK( count() == 11 );
    CHECK( doc.statistics().laid_out == 0 );
    doc.set_inline_image( "late", 12, glm::vec2( 10.0f ) );
    CHECK( count() == 12 );
    doc.set_inline_image( "late", shader::invalid_index );
    CHECK( count() == 0 );

    parse_style_sheet( ".a { background: url(one); } .a:hover { border-image: url(two) 3; } .b { background: url(one); background: none; }", sheet );
    std::vector<image_name> names;
    for( u32 i = 0; i < sheet.size(); ++i )
    {
        sheet.at( i ).patch.append_images( names );
    }
    CHECK( std::ranges::count( names, image_name( "one" ) ) == 1 );
    CHECK( std::ranges::count( names, image_name( "two" ) ) == 1 );
}
