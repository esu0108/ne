// 比と割合の書式: aspect-ratio(Flexbox・Grid・absolute)、画像の object-fit / object-position、
// 画像の角丸、位置(left など)と translate の割合、文字の text-overflow: ellipsis、align-items: baseline。どれも .nss の書き方から並べた結果までを確認する

#include "ne/ui/document.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/style_sheet.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

using namespace ne;
using namespace ne::ui;

namespace
{
    struct sizing_fixture
    {
        text_system text_engine;
        font_library fonts;
        document doc{ text_engine };
        style_sheet sheet;
        style_parse_result last;

        sizing_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void load( std::string_view nss )
        {
            sheet.clear();
            last = parse_style_sheet( nss, sheet, "sizing.nss" );
            CHECK( last.messages.empty() );
            update();
        }
        void update( float scale = 1.0f, float dt = 0.0f ) { doc.update( glm::vec2( 1000.0f, 800.0f ) * scale, scale, dt ); }
        glm::vec2 size( node n ) const { return doc.bounds( n ).size(); }
        glm::vec2 at( node n ) const { return doc.bounds( n ).min; }

        void use_font()
        {
            auto f = font::from_font_file( ne::test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE( f.has_value() );
            loaded = std::make_unique<font>( std::move( f ).value() );
            fonts.add( "body", *loaded );
            doc.set_fonts( fonts );
        }
        std::unique_ptr<font> loaded;
    };
}

// --- aspect-ratio ---

TEST_CASE_FIXTURE( sizing_fixture, "aspect-ratio: 書き方。0 を含む比は auto。負の数・auto との並びは読まない" )
{
    const node n = doc.create( doc.root(), "x" );
    const auto ratio = [ & ]( std::string_view value ) {
        load( ".x { aspect-ratio: " + std::string( value ) + "; }" );
        return doc.layout( n ).aspect_ratio;
    };
    CHECK( ratio( "16 / 9" ) == doctest::Approx( 16.0f / 9.0f ) );
    CHECK( ratio( "16/9" ) == doctest::Approx( 16.0f / 9.0f ) );
    CHECK( ratio( "1.5" ) == 1.5f );
    CHECK( ratio( "auto" ) == 0.0f );
    CHECK( ratio( "1 / 0" ) == 0.0f );
    CHECK( parse_style_sheet( ".x { aspect-ratio: -1; }", sheet ).errors == 1 );
    CHECK( parse_style_sheet( ".x { aspect-ratio: auto 16 / 9; }", sheet ).unsupported == 1 );
}

TEST_CASE_FIXTURE( sizing_fixture, "aspect-ratio: 片方の大きさからもう片方を決め、min / max で止まる。両方を書けば使わない" )
{
    const node n = doc.create( doc.root(), "x" );
    load( ".x { width: 160px; aspect-ratio: 16 / 9; }" );
    CHECK( size( n ) == glm::vec2( 160.0f, 90.0f ) );
    load( ".x { height: 90px; aspect-ratio: 16 / 9; }" );
    CHECK( size( n ) == glm::vec2( 160.0f, 90.0f ) );
    load( ".x { width: 25%; aspect-ratio: 1; }" );
    CHECK( size( n ) == glm::vec2( 250.0f ) );
    load( ".x { width: 160px; aspect-ratio: 1; max-height: 50px; }" );
    CHECK( size( n ) == glm::vec2( 160.0f, 50.0f ) );
    load( ".x { width: 160px; height: 20px; aspect-ratio: 1; }" );
    CHECK( size( n ) == glm::vec2( 160.0f, 20.0f ) );
    // 比は枠線と余白を含む大きさのもの
    load( ".x { width: 100px; aspect-ratio: 2; padding: 10px; border: 5px #fff; }" );
    CHECK( size( n ) == glm::vec2( 100.0f, 50.0f ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "aspect-ratio: 大きさを書かなければ中身の幅から高さを決め、中身が入らなければ切り抜かない要素は広がる" )
{
    const node n = doc.create( doc.root(), "x" );
    doc.create( n, "child" );
    load( ".x { aspect-ratio: 1; } .child { width: 80px; height: 20px; }" );
    CHECK( size( n ) == glm::vec2( 80.0f ) );
    load( ".x { width: 40px; aspect-ratio: 1; } .child { width: 10px; height: 70px; flex-shrink: 0; }" );
    CHECK( size( n ) == glm::vec2( 40.0f, 70.0f ) );
    load( ".x { width: 40px; aspect-ratio: 1; overflow: hidden; } .child { width: 10px; height: 70px; flex-shrink: 0; }" );
    CHECK( size( n ) == glm::vec2( 40.0f ) );
    load( ".x { width: 40px; aspect-ratio: 1; min-height: 0; } .child { width: 10px; height: 70px; flex-shrink: 0; }" );
    CHECK( size( n ) == glm::vec2( 40.0f ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "aspect-ratio: Flexbox では伸びた幅・引き伸ばした幅から高さが決まり、縮むときは比を保つ" )
{
    const node box = doc.create( doc.root(), "box" );
    const node a = doc.create( box, "a" );
    const node b = doc.create( box, "b" );
    // 横に並べて伸ばす
    load( ".box { width: 300px; align-items: start; } .a, .b { flex: 1; aspect-ratio: 3 / 2; }" );
    CHECK( size( a ) == glm::vec2( 150.0f, 100.0f ) );
    CHECK( at( b ).x == 150.0f );
    CHECK( size( box ).y == 100.0f );   // 親の高さは中身に合う
    // 縦に並べて幅いっぱい
    load( ".box { width: 300px; flex-direction: column; } .a { aspect-ratio: 3; } .b { height: 10px; }" );
    CHECK( size( a ) == glm::vec2( 300.0f, 100.0f ) );
    CHECK( at( b ).y == 100.0f );
    // 高さの決まった親で引き伸ばすと、幅が比で決まる
    load( ".box { height: 60px; } .a { aspect-ratio: 2; } .b { width: 10px; }" );
    CHECK( size( a ) == glm::vec2( 120.0f, 60.0f ) );
    // 入りきらなければ縮み、高さも比に合わせる
    load( ".box { width: 100px; align-items: start; } .a { width: 200px; aspect-ratio: 2; } .b { width: 20px; flex-shrink: 0; }" );
    CHECK( size( a ) == glm::vec2( 80.0f, 40.0f ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "aspect-ratio: Grid ではセルの幅いっぱいで、行の高さが比で決まる。absolute の両側指定の幅からも決まる" )
{
    const node g = doc.create( doc.root(), "g" );
    const node first = doc.create( g, "cell" );
    doc.create( g, "cell" );
    doc.create( g, "cell" );
    const node fourth = doc.create( g, "cell" );
    load( ".g { display: grid; width: 320px; grid-template-columns: repeat( 3, 1fr ); gap: 10px; } .cell { aspect-ratio: 1; }" );
    CHECK( size( first ) == glm::vec2( 100.0f ) );
    CHECK( at( fourth ) == glm::vec2( 0.0f, 110.0f ) );
    CHECK( size( g ).y == 210.0f );
    // 行が高くても比を保つ
    load( ".g { display: grid; width: 320px; height: 500px; grid-template-columns: repeat( 3, 1fr ); gap: 10px; } .cell { aspect-ratio: 1; }" );
    CHECK( size( first ) == glm::vec2( 100.0f ) );

    const node p = doc.create( doc.root(), "p" );
    const node c = doc.create( p, "c" );
    load( ".p { width: 200px; height: 200px; } .c { position: absolute; left: 10px; right: 30px; top: 0; aspect-ratio: 4; }" );
    CHECK( size( c ) == glm::vec2( 160.0f, 40.0f ) );
}

// --- object-fit ---

TEST_CASE_FIXTURE( sizing_fixture, "object-fit: 枠の中の画像の大きさ・位置と、はみ出す分を省いた uv。倍率・余白・元の uv の範囲も合わせる" )
{
    image_content picture{ .texture = 7, .size = glm::vec2( 200.0f, 100.0f ) };
    const node n = doc.create_image( doc.root(), picture );
    doc.set_classes( n, "x" );
    const auto drawn = [ & ]( std::string_view style, float scale = 1.0f ) {
        load( ".x { width: 100px; height: 100px; " + std::string( style ) + " }" );
        update( scale );
        draw_list list;
        doc.paint( list );
        REQUIRE( list.primitives().size() == 1 );
        return list.primitives()[ 0 ];
    };
    const auto same = []( glm::vec4 a, glm::vec4 b ) { return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec4( 1e-3f ) ) ); };
    const glm::vec4 all_uv( 0.0f, 0.0f, 1.0f, 1.0f );
    CHECK( same( drawn( "" ).extra, all_uv ) );
    CHECK( same( drawn( "" ).rect, glm::vec4( 0, 0, 100, 100 ) ) );
    CHECK( same( drawn( "object-fit: contain;" ).rect, glm::vec4( 0, 25, 100, 75 ) ) );
    CHECK( same( drawn( "object-fit: contain;" ).extra, all_uv ) );
    CHECK( same( drawn( "object-fit: contain; object-position: top;" ).rect, glm::vec4( 0, 0, 100, 50 ) ) );
    CHECK( same( drawn( "object-fit: contain; object-position: 0 100%;" ).rect, glm::vec4( 0, 50, 100, 100 ) ) );
    CHECK( same( drawn( "object-fit: contain; object-position: 0 10px;", 2.0f ).rect, glm::vec4( 0, 20, 200, 120 ) ) );
    // cover: 高さに合わせ、横の真ん中の半分だけ出る
    CHECK( same( drawn( "object-fit: cover;" ).rect, glm::vec4( 0, 0, 100, 100 ) ) );
    CHECK( same( drawn( "object-fit: cover;" ).extra, glm::vec4( 0.25f, 0, 0.75f, 1 ) ) );
    CHECK( same( drawn( "object-fit: cover; object-position: right;" ).extra, glm::vec4( 0.5f, 0, 1, 1 ) ) );
    CHECK( same( drawn( "object-fit: cover; padding: 10px;" ).rect, glm::vec4( 10, 10, 90, 90 ) ) );
    // none: 元の大きさ(200 x 100)の真ん中
    CHECK( same( drawn( "object-fit: none;" ).extra, glm::vec4( 0.25f, 0, 0.75f, 1 ) ) );
    CHECK( same( drawn( "width: 400px; height: 300px; object-fit: scale-down;" ).rect, glm::vec4( 100, 100, 300, 200 ) ) );   // 広い枠では元の大きさ
    CHECK( same( drawn( "object-fit: scale-down;" ).rect, glm::vec4( 0, 25, 100, 75 ) ) );

    // 画像の一部(uv)を出しているときは、その中で省く
    picture.style.uv = { glm::vec2( 0.5f, 0.0f ), glm::vec2( 1.0f, 0.5f ) };
    doc.set_image( n, picture );
    CHECK( same( drawn( "object-fit: cover;" ).extra, glm::vec4( 0.625f, 0, 0.875f, 0.5f ) ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "object-fit: 大きさの分からない画像は枠いっぱい、枠の外へ動かした画像は描かない。並べ直さない" )
{
    const node n = doc.create_image( doc.root(), { .texture = 7 } );
    doc.set_classes( n, "x" );
    load( ".x { width: 100px; height: 40px; object-fit: contain; }" );
    draw_list list;
    doc.paint( list );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].rect == glm::vec4( 0, 0, 100, 40 ) );

    doc.set_image( n, { .texture = 7, .size = glm::vec2( 10.0f ) } );
    load( ".x { width: 100px; height: 40px; object-fit: none; object-position: 200px 0; }" );
    draw_list outside;
    doc.paint( outside );
    CHECK( outside.primitives().empty() );

    load( ".x { width: 100px; height: 40px; object-fit: none; }" );
    CHECK( doc.statistics().laid_out == 0 );   // 描き方だけが変わる
    CHECK( parse_style_sheet( ".x { object-position: right 10px top 5px; }", sheet ).unsupported == 1 );
}

TEST_CASE_FIXTURE( sizing_fixture, "object-position: 言葉・長さ・割合。1 個なら、もう一方は真ん中。言葉は縦を先に書いてもよい" )
{
    const node n = doc.create( doc.root(), "x" );
    const auto position = [ & ]( std::string_view value ) {
        load( ".x { object-position: " + std::string( value ) + "; }" );
        return doc.visual( n ).object_position;
    };
    const auto percent = []( float x, float y ) { return offset_2d( offset_length::percent( x ), offset_length::percent( y ) ); };
    CHECK( position( "left" ) == percent( 0, 50 ) );
    CHECK( position( "bottom" ) == percent( 50, 100 ) );
    CHECK( position( "center" ) == percent( 50, 50 ) );
    CHECK( position( "top right" ) == percent( 100, 0 ) );
    CHECK( position( "right top" ) == percent( 100, 0 ) );
    CHECK( position( "center left" ) == percent( 0, 50 ) );
    CHECK( position( "12px 30%" ) == offset_2d( 12.0f, offset_length::percent( 30.0f ) ) );
}

// --- 位置と translate の割合 ---

TEST_CASE_FIXTURE( sizing_fixture, "位置の割合: absolute は親の枠線の内側、relative は親の中身(Grid ではセル)が基準" )
{
    const node p = doc.create( doc.root(), "p" );
    const node c = doc.create( p, "c" );
    load( ".p { width: 220px; height: 120px; border: 10px #fff; padding: 20px; } .c { position: absolute; left: 50%; top: 25%; width: 10px; height: 10px; }" );
    CHECK( at( c ) == glm::vec2( 10.0f + 100.0f, 10.0f + 25.0f ) );
    load( ".p { width: 200px; height: 100px; } .c { position: absolute; right: 10%; bottom: 10%; width: 10px; height: 10px; }" );
    CHECK( at( c ) == glm::vec2( 170.0f, 80.0f ) );
    load( ".p { width: 200px; height: 100px; } .c { position: absolute; inset: 10% 25%; }" );
    CHECK( at( c ) == glm::vec2( 50.0f, 10.0f ) );
    CHECK( size( c ) == glm::vec2( 100.0f, 80.0f ) );
    load( ".p { width: 220px; height: 120px; padding: 10px; } .c { position: relative; left: 50%; top: -10%; width: 10px; height: 10px; }" );
    CHECK( at( c ) == glm::vec2( 110.0f, 0.0f ) );
    load( ".p { width: 200px; height: 100px; flex-direction: column; } .c { position: relative; left: 50%; top: 10%; width: 10px; height: 10px; }" );
    CHECK( at( c ) == glm::vec2( 100.0f, 10.0f ) );
    load( ".p { display: grid; width: 200px; grid-template-columns: 1fr 1fr; grid-template-rows: 40px; } "
          ".c { position: relative; left: 50%; top: 50%; width: 10px; height: 10px; }" );
    CHECK( at( c ) == glm::vec2( 50.0f, 20.0f ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "translate の割合は要素自身の大きさが基準: 大きさの決まらない要素を真ん中に置ける。描く・当たり判定・倍率" )
{
    const node p = doc.create( doc.root(), "p" );
    const node c = doc.create( p, "c" );
    doc.create( c, "inner" );
    load( ".p { width: 200px; height: 100px; } .c { position: absolute; left: 50%; top: 50%; transform: translate( -50%, -50% ); } "
          ".inner { width: 60px; height: 20px; }" );
    const auto shown = [ & ] { return doc.screen_transform( c ).apply( doc.bounds( c ) ); };
    CHECK( shown() == rect{ glm::vec2( 70.0f, 40.0f ), glm::vec2( 130.0f, 60.0f ) } );
    CHECK( doc.parent( doc.hit_test( glm::vec2( 72.0f, 42.0f ) ) ) == c );
    update( 2.0f );
    CHECK( shown() == rect{ glm::vec2( 140.0f, 80.0f ), glm::vec2( 260.0f, 120.0f ) } );

    // 足し合わせと、個別の translate
    load( ".p { width: 200px; height: 100px; } .c { transform: translateX( 100% ) translateX( 5px ) translateY( 50% ); translate: 10px 100%; } "
          ".inner { width: 60px; height: 20px; }" );
    update();
    CHECK( doc.visual( c ).shown_transform().translate == offset_2d( offset_length( 15.0f, 100.0f ), offset_length( 0.0f, 150.0f ) ) );
    CHECK( parse_style_sheet( ".c { translate: 1px 2px 50%; }", sheet ).unsupported == 1 );
}

TEST_CASE_FIXTURE( sizing_fixture, "translate の割合: px と割合の間も滑らかに動く" )
{
    const node c = doc.create( doc.root(), "c" );
    load( ".c { width: 200px; height: 40px; translate: 20px; transition: translate 1s linear; } .c.out { translate: 100%; }" );
    doc.add_class( c, "out" );
    update();
    update( 1.0f, 0.5f );
    const auto x = [ & ] { return doc.screen_transform( c ).apply( doc.bounds( c ) ).min.x; };
    CHECK( x() == doctest::Approx( 10.0f + 100.0f ) );
    update( 1.0f, 0.6f );
    CHECK( x() == doctest::Approx( 200.0f ) );
}

// --- text-overflow ---

TEST_CASE_FIXTURE( sizing_fixture, "text-overflow: ellipsis は入りきらない行だけを「…」で終え、枠に収まる。広げれば元に戻る" )
{
    use_font();
    const node box = doc.create( doc.root(), "box" );
    const node t = doc.create_text( box, "あいうえおかきくけこさし" );   // 12 字 x 20px
    doc.set_classes( t, "t" );
    const node button = doc.create( box, "button" );
    const auto style = [ & ]( int width, std::string_view extra ) {
        load( ".box { width: " + std::to_string( width ) + "px; } .button { width: 30px; height: 10px; flex-shrink: 0; } .t { font-size: 20px; " +
              std::string( extra ) + " }" );
    };
    const auto drawn = [ & ] {
        draw_list list;
        doc.paint( list );
        std::size_t glyphs = 0;
        float right = 0.0f;
        for( const shader::ui_primitive& p : list.primitives() )
        {
            glyphs += p.kind == shader::ui_kind_glyph ? 1 : 0;
            right = std::max( right, p.rect.z );
        }
        return std::pair( glyphs, right );
    };
    constexpr std::string_view one_line = "white-space: nowrap; overflow: hidden; text-overflow: ellipsis;";
    style( 130, one_line );   // 文字の幅は 100: 4 字 + 「…」
    CHECK( size( t ).x == 100.0f );
    CHECK( at( button ).x == 100.0f );
    CHECK( drawn().first == 5 );
    CHECK( drawn().second <= 100.0f );
    style( 270, one_line );   // ちょうど入る
    CHECK( size( t ).x == doctest::Approx( 240.0f ) );
    CHECK( drawn().first == 12 );
    style( 125, one_line );   // 文字の幅は 95: 3 字 + 「…」
    CHECK( drawn().first == 4 );

    // CSS と同じく、3 つのどれかが無ければ効かない
    style( 125, "white-space: nowrap; overflow: hidden;" );
    CHECK( drawn().first == 5 );   // 5 字目は途中で切れる
    style( 130, "white-space: nowrap; text-overflow: ellipsis;" );
    CHECK( size( t ).x == doctest::Approx( 240.0f ) );
    CHECK( drawn().first == 12 );
    style( 130, "overflow: hidden; text-overflow: ellipsis;" );   // 折り返す
    CHECK( size( t ).y > 50.0f );
    CHECK( drawn().first == 12 );

    // 子へ受け継がない(CSS と同じ)
    load( ".box { width: 130px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; } .t { font-size: 20px; }" );
    CHECK_FALSE( doc.text_settings( t )->ellipsis );
}

TEST_CASE_FIXTURE( sizing_fixture, "text-overflow: 文字に合わせた幅では、余白や倍率があっても「…」にならない" )
{
    use_font();
    const node t = doc.create_text( doc.root(), "Wood 12.5 / 木材" );
    doc.set_classes( t, "t" );
    for( const float scale : { 1.0f, 1.25f, 1.5f, 1.75f } )
    {
        for( const char* padding : { "0", "3.3px", "7.7px" } )
        {
            load( std::string( ".t { font-size: 13px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; padding: " ) + padding + "; }" );
            update( scale );
            draw_list list;
            doc.paint( list );
            CHECK( std::ranges::count_if( list.primitives(), []( const auto& p ) { return p.kind == shader::ui_kind_glyph; } ) == 11 );
        }
    }
}

TEST_CASE_FIXTURE( sizing_fixture, "文字の要素は、測っただけの幅の並びを描かない(親の幅だけが変わり、文字の大きさは同じで並べ直しを飛ばしたとき)" )
{
    use_font();
    const node box = doc.create( doc.root(), "box" );
    const node t = doc.create_text( box, "あいうえおかきくけこ" );
    doc.set_classes( t, "t" );
    load( ".box { align-items: start; } .t { font-size: 20px; max-width: 60px; }" );
    for( const float width : { 300.0f, 250.0f, 280.0f } )
    {
        doc.edit_layout( box ).width = length::px( width );   // 文字は使える幅 width で測り直すが、最後の幅は 60 のまま
        update();
        draw_list list;
        doc.paint( list );
        float right = 0.0f;
        for( const shader::ui_primitive& p : list.primitives() )
        {
            right = std::max( right, p.rect.z );
        }
        CHECK( size( t ).x == 60.0f );
        CHECK( right <= 60.0f );
    }
}

TEST_CASE_FIXTURE( sizing_fixture, "max-width・min-width: 幅が変わったら、高さはその幅で求め直す(文字は折り返し、画像は縦横比を保つ)" )
{
    use_font();
    const auto text_box = [ & ]( std::string_view classes ) {
        const node box = doc.create( doc.root(), classes );
        doc.set_classes( doc.create_text( box, "あいうえおかきくけこ" ), "t" );   // 1 行なら 200
        return box;
    };
    const node fixed = text_box( "fixed" );
    const node limited = text_box( "limited" );
    const node column = text_box( "limited column" );
    const node floating = text_box( "limited floating" );
    const node padded = text_box( "limited padded" );
    const node low = text_box( "limited low" );
    const node picture = doc.create_image( doc.root(), { .texture = 1, .size = glm::vec2( 200.0f, 80.0f ) } );
    doc.set_classes( picture, "limited" );
    const node grown = doc.create_image( doc.root(), { .texture = 1, .size = glm::vec2( 50.0f, 20.0f ) } );
    doc.set_classes( grown, "grown" );
    load( ".t { font-size: 20px; line-height: 1; } .fixed { width: 100px; } .limited { max-width: 100px; } .column { flex-direction: column; }"
          " .floating { position: absolute; } .padded { padding: 10px; } .low { max-height: 30px; } .grown { min-width: 100px; }" );
    CHECK( size( fixed ) == glm::vec2( 100.0f, 40.0f ) );
    CHECK( size( limited ) == size( fixed ) );
    CHECK( size( column ) == size( fixed ) );
    CHECK( size( floating ) == size( fixed ) );
    CHECK( size( padded ) == glm::vec2( 100.0f, 80.0f ) );   // 中身の幅 80 で 3 行
    CHECK( size( low ) == glm::vec2( 100.0f, 30.0f ) );
    CHECK( size( picture ) == glm::vec2( 100.0f, 40.0f ) );
    CHECK( size( grown ) == glm::vec2( 100.0f, 40.0f ) );
    update( 2.0f );
    CHECK( size( limited ) == glm::vec2( 200.0f, 80.0f ) );
}

// --- 画像の border-radius ---

TEST_CASE_FIXTURE( sizing_fixture, "画像の border-radius: 画像そのものも丸くなり、枠線と余白の分だけ小さい。枠いっぱいでなければ中身の四角で切り抜く" )
{
    const node picture = doc.create_image( doc.root(), { .texture = 7, .size = glm::vec2( 100.0f, 50.0f ) } );
    doc.set_classes( picture, "x" );
    const auto image_primitive = [ & ]( draw_list& list ) {
        doc.paint( list );
        for( const auto& p : list.primitives() )
        {
            if( p.kind == shader::ui_kind_image )
            {
                return p;
            }
        }
        FAIL( "画像が無い" );
        return shader::ui_primitive{};
    };
    {
        load( ".x { width: 100px; height: 100px; border-radius: 20px 10px 4px 0; padding: 3px; border: 2px solid #ffffff; }" );
        draw_list list;
        const shader::ui_primitive p = image_primitive( list );
        CHECK( p.radii == glm::vec4( 15.0f, 5.0f, 0.0f, 0.0f ) );
        CHECK( ( p.clip & 0xFFFFu ) == 0u );   // 切り抜きは要らない
    }
    {
        load( ".x { width: 100px; height: 100px; border-radius: 20px; object-fit: contain; }" );
        draw_list list;
        const shader::ui_primitive p = image_primitive( list );
        CHECK( p.radii == glm::vec4( 0.0f ) );
        CHECK( ( p.clip & 0xFFFFu ) != 0u );
    }
    {
        load( ".x { width: 100px; height: 100px; border-radius: 20px; object-fit: cover; }" );
        draw_list list;
        CHECK( image_primitive( list ).radii == glm::vec4( 20.0f ) );
    }
}

// --- align-items: baseline ---

TEST_CASE_FIXTURE( sizing_fixture, "align-items: baseline: 大きさ・余白・入れ子の違う文字の下が揃い、行の高さは揃えた分だけ広がる" )
{
    use_font();
    const node row = doc.create( doc.root(), "row" );
    const node big = doc.create_text( row, "1,200" );
    const node small_text = doc.create_text( row, "人" );
    const node box = doc.create( row, "box" );   // 中の 2 行目ではなく、最初の行に揃える
    const node inner = doc.create_text( box, "a" );
    doc.create_text( box, "b" );
    const node grid = doc.create( row, "grid" );
    const node in_grid = doc.create_text( grid, "g" );
    const node block = doc.create( row, "block" );   // 文字の無い要素は下端
    doc.set_classes( big, "big" );
    doc.set_classes( small_text, "small" );
    const std::string sheet_text = ".row { flex-direction: row; align-items: baseline; font-size: 12px; } .big { font-size: 40px; } .small { margin-top: 9px; } "
                                   ".box { flex-direction: column; padding: 5px; border: 2px solid #ffffff; } .grid { display: grid; padding-top: 30px; } "
                                   ".block { width: 10px; height: 14px; }";
    load( sheet_text );
    const auto base = [ & ]( node n ) { return at( n ).y + doc.text_layout_of( n )->lines()[ 0 ].baseline; };
    for( const float scale : { 1.0f, 1.5f } )
    {
        CAPTURE( scale );
        update( scale );
        const float line = base( big );
        CHECK( base( small_text ) == doctest::Approx( line ) );
        CHECK( base( inner ) == doctest::Approx( line ) );
        CHECK( base( in_grid ) == doctest::Approx( line ) );
        CHECK( doc.bounds( block ).max.y == doctest::Approx( line ) );
        // 行の高さ: 上に一番出る子の上端から、下に一番出る子の下端まで
        const float bottom = std::max( { doc.bounds( big ).max.y, doc.bounds( box ).max.y, doc.bounds( grid ).max.y } );
        const float top = std::min( { at( big ).y, at( grid ).y, at( box ).y, at( small_text ).y - 9.0f * scale } );
        CHECK( at( row ).y == doctest::Approx( top ) );
        CHECK( doc.bounds( row ).max.y == doctest::Approx( bottom ) );
    }

    // 文字の大きさが変わると揃え直す
    load( sheet_text + " .small { font-size: 60px; }" );
    CHECK( base( small_text ) == doctest::Approx( base( big ) ) );
}

TEST_CASE_FIXTURE( sizing_fixture, "align-self: baseline: 揃えるのは書いた子だけ。折り返した行ごと・逆向きでも揃い、入れ子の行の位置は揃えた線になる" )
{
    use_font();
    const node row = doc.create( doc.root(), "row" );
    const auto text = [ & ]( node parent, std::string_view classes ) {
        const node n = doc.create_text( parent, "a" );
        doc.set_classes( n, classes );
        return n;
    };
    const auto base = [ & ]( node n ) { return at( n ).y + doc.text_layout_of( n )->lines()[ 0 ].baseline; };
    const node a = text( row, "s10 line" );
    const node b = text( row, "s30 line" );
    const node c = text( row, "s20" );
    const node d = text( row, "s24 line" );
    const node e = text( row, "s14 line" );
    const std::string sizes = ".s10 { font-size: 10px; } .s14 { font-size: 14px; } .s20 { font-size: 20px; } .s24 { font-size: 24px; } .s30 { font-size: 30px; } "
                              ".line { align-self: baseline; width: 40px; } .s20 { width: 40px; } ";
    for( const char* wrap : { "wrap", "wrap-reverse" } )
    {
        CAPTURE( wrap );
        load( sizes + ".row { width: 130px; flex-wrap: " + wrap + "; align-items: start; }" );
        CHECK( base( a ) == doctest::Approx( base( b ) ) );
        CHECK( base( d ) == doctest::Approx( base( e ) ) );
        CHECK( base( a ) != doctest::Approx( base( d ) ) );
        CHECK( base( c ) != doctest::Approx( base( b ) ) );
        CHECK( doc.bounds( row ).contains( at( b ) + 1.0f ) );
        CHECK( doc.bounds( row ).contains( doc.bounds( b ).max - 1.0f ) );
        CHECK( doc.bounds( row ).contains( at( d ) + 1.0f ) );
        CHECK( doc.bounds( row ).contains( doc.bounds( d ).max - 1.0f ) );
    }

    // 縦の並びでは start と同じ
    load( sizes + ".row { flex-direction: column; width: 200px; align-items: baseline; }" );
    CHECK( at( b ).x == at( row ).x );
    CHECK( at( d ).x == at( row ).x );

    // 入れ子: 中の行が揃えた線に、外の文字を揃える
    const node outer = doc.create( doc.root(), "outer" );
    doc.move( row, outer );
    const node label = text( outer, "s14" );
    load( sizes + ".outer, .row { flex-direction: row; align-items: baseline; }" );
    CHECK( base( a ) == doctest::Approx( base( b ) ) );
    CHECK( base( label ) == doctest::Approx( base( b ) ) );
}
