// 変形(transform)とキーフレームのアニメーション: draw_list の変形、document の描く位置と当たり判定、
// トランジション、@keyframes / animation の読み方と進め方。

#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <limits>

using namespace ne;
using namespace ne::ui;

namespace
{
    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        return l;
    }

    visual_style filled( color c )
    {
        visual_style v;
        v.background.fill = c;
        return v;
    }

    struct fixture
    {
        text_system text;
        document doc{ text };
        style_sheet sheet;

        fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void update( float dt = 0.0f ) { doc.update( glm::vec2( 1000.0f ), 1.0f, dt ); }

        // 描いた四角(box)
        std::vector<shader::ui_primitive> boxes()
        {
            draw_list list;
            doc.paint( list );
            std::vector<shader::ui_primitive> out;
            for( const shader::ui_primitive& p : list.primitives() )
            {
                if( p.kind == shader::ui_kind_box )
                {
                    out.push_back( p );
                }
            }
            return out;
        }
        float alpha_of_first_box() { return static_cast<float>( boxes().at( 0 ).color >> 24 ) / 255.0f; }
    };

    style_parse_result parse( style_sheet& sheet, std::string_view text ) { return parse_style_sheet( text, sheet, "keyframes.nss" ); }
}

TEST_CASE( "draw_list: 変形は座標に掛け、太さ・半径には縦横の倍率の相乗平均を掛ける。入れ子は合わせる" )
{
    draw_list list;
    list.push_transform( transform_2d::around( glm::vec2( 50.0f ), glm::vec2( 2.0f ), glm::vec2( 10.0f, 0.0f ) ) );
    list.add_box( { glm::vec2( 40.0f ), glm::vec2( 60.0f ) }, { .fill = color::white(), .radius = corner_radii::all( 4.0f ),
                                                               .border = border_style::all( 1.0f, color::white() ) } );
    list.push_transform( transform_2d::scaling( glm::vec2( 0.5f ) ) );
    list.add_line( glm::vec2( 0.0f ), glm::vec2( 100.0f, 0.0f ), { .width = 4.0f } );
    list.pop_transform();
    list.push_clip( { glm::vec2( 40.0f ), glm::vec2( 60.0f ) } );
    list.pop_clip();
    list.pop_transform();
    list.add_box( { glm::vec2( 0.0f ), glm::vec2( 10.0f ) }, { .fill = color::white() } );

    const auto p = list.primitives();
    REQUIRE( p.size() == 3 );
    CHECK( p[ 0 ].rect == glm::vec4( 40.0f, 30.0f, 80.0f, 70.0f ) );   // 中心 50 で 2 倍、右へ 10
    CHECK( p[ 0 ].radii.x == doctest::Approx( 8.0f ) );
    CHECK( p[ 0 ].border_width == doctest::Approx( 2.0f ) );
    // 入れ子: 0.5 倍の後に外側
    CHECK( p[ 1 ].extra == glm::vec4( -40.0f, -50.0f, 60.0f, -50.0f ) );
    CHECK( p[ 1 ].border_width == doctest::Approx( 2.0f ) );   // 太さ 4 × 0.5 × 2 の半分
    CHECK( list.clips()[ 1 ].rect == glm::vec4( 40.0f, 30.0f, 80.0f, 70.0f ) );
    CHECK( p[ 2 ].rect == glm::vec4( 0.0f, 0.0f, 10.0f, 10.0f ) );   // 外したら元のまま
    CHECK( list.current_transform().identity() );
}

TEST_CASE_FIXTURE( fixture, "document: transform は描く位置と当たり判定に掛け、子孫にも掛かり、並べ直さない" )
{
    const node a = doc.create( doc.root(), sized( 100.0f, 100.0f ), filled( color::white() ) );
    const node child = doc.create( a, sized( 10.0f, 10.0f ), filled( color::white() ) );
    update();
    CHECK( doc.hit_test( glm::vec2( 120.0f, 50.0f ) ) == node{} );

    visual_style& v = doc.edit_visual( a );
    v.transform = { .translate = glm::vec2( 0.0f, 20.0f ), .scale = glm::vec2( 1.5f ) };
    update();
    CHECK( doc.statistics().laid_out == 0 );
    const auto drawn = boxes();
    REQUIRE( drawn.size() == 2 );
    CHECK( drawn[ 0 ].rect == glm::vec4( -25.0f, -5.0f, 125.0f, 145.0f ) );
    CHECK( drawn[ 1 ].rect == glm::vec4( -25.0f, -5.0f, -10.0f, 10.0f ) );   // 子も同じ変形
    CHECK( doc.hit_test( glm::vec2( 120.0f, 140.0f ) ) == a );
    CHECK( doc.hit_test( glm::vec2( -20.0f, 0.0f ) ) == child );
    CHECK( doc.hit_test( glm::vec2( 50.0f, -10.0f ) ) == node{} );
    const transform_2d t = doc.screen_transform( child );
    CHECK( t.apply( doc.bounds( child ) ).min == glm::vec2( -25.0f, -5.0f ) );

    // 基準点を左上に
    doc.edit_visual( a ).transform_origin = glm::vec2( 0.0f );
    update();
    CHECK( boxes()[ 0 ].rect == glm::vec4( 0.0f, 20.0f, 150.0f, 170.0f ) );
}

TEST_CASE_FIXTURE( fixture, "document: transform はトランジションで動かせる" )
{
    CHECK( parse( sheet, ".card { transition: transform 1s linear; } .card:hover { transform: translateY(-10px) scale(1.2); }" ).errors == 0 );
    const node a = doc.create( doc.root(), "card", sized( 100.0f, 100.0f ), filled( color::white() ) );
    update();
    doc.set_state( a, state_bit::hover, true );
    update();
    update( 0.5f );
    const glm::vec4 r = boxes()[ 0 ].rect;
    CHECK( r.x == doctest::Approx( -5.0f ) );    // 1.1 倍
    CHECK( r.y == doctest::Approx( -10.0f ) );   // -5 移動 と 1.1 倍
    update( 0.6f );
    CHECK( doc.visual( a ).transform == transform_style{ glm::vec2( 0.0f, -10.0f ), glm::vec2( 1.2f ) } );
}

TEST_CASE( "スタイルシート: transform・transform-origin・animation・@keyframes の書き方と書き間違い" )
{
    style_sheet sheet;
    const style_parse_result r = parse( sheet, R"(
        .a { transform: translate(4px, -2px) scale(2) translateX(1); transform-origin: left bottom; }
        .b { transform: scale(1.5, 0.5) scaleY(2); transform-origin: 25% 75%; }
        .c { transform: none; transform-origin: top; }
        .d { animation: pop 0.3s ease-out 100ms infinite alternate both, fade 2s; }
        .e { animation: none; }
        @keyframes pop {
            from { opacity: 0; transform: scale(0.5); }
            50%, 75% { background: #ff0000; }
            to { opacity: 1; border-width: 2px; }
        }
        @keyframes fade { 0% { opacity: 0 } }
        .bad1 { transform: rotate(10px); }
        .bad2 { animation: 0.3s; }
        .bad3 { transform-origin: 1px; }
        @media screen { .x { opacity: 0; } }
        @keyframes { from { opacity: 0; } }
        @keyframes q { 150% { opacity: 0; } }
    )" );
    CHECK( r.errors == 7 );   // border-width、px の rotate、名前の無い animation、px の origin、@media、名前の無い @keyframes、150%

    layout_style l;
    visual_style v;
    sheet.at( 0 ).patch.apply( l, v, nullptr );
    CHECK( v.transform == transform_style{ glm::vec2( 5.0f, -2.0f ), glm::vec2( 2.0f ) } );
    CHECK( v.transform_origin == glm::vec2( 0.0f, 1.0f ) );
    sheet.at( 1 ).patch.apply( l, v, nullptr );
    CHECK( v.transform.scale == glm::vec2( 1.5f, 1.0f ) );
    CHECK( v.transform_origin == glm::vec2( 0.25f, 0.75f ) );
    sheet.at( 2 ).patch.apply( l, v, nullptr );
    CHECK( v.transform.identity() );
    CHECK( v.transform_origin == glm::vec2( 0.5f, 0.0f ) );

    const auto animations = sheet.at( 3 ).patch.animations();
    REQUIRE( animations.size() == 2 );
    CHECK( animations[ 0 ] == animation_spec{ .name = "pop", .duration = 0.3f, .delay = 0.1f, .curve = easing::ease_out(),
                                              .iterations = std::numeric_limits<float>::infinity(), .alternate = true, .fill = animation_fill::both } );
    CHECK( animations[ 1 ].name == "fade" );
    CHECK( animations[ 1 ].duration == 2.0f );
    CHECK( sheet.at( 4 ).patch.has_animations() );
    CHECK( sheet.at( 4 ).patch.animations().empty() );

    const keyframes* pop = sheet.find_keyframes( "pop" );
    REQUIRE( pop );
    REQUIRE( pop->size() == 4 );
    CHECK( ( *pop )[ 0 ].offset == 0.0f );
    CHECK( ( *pop )[ 0 ].patch.has( style_property::transform ) );
    CHECK( ( *pop )[ 1 ].offset == 0.5f );
    CHECK( ( *pop )[ 2 ].offset == 0.75f );
    CHECK( ( *pop )[ 3 ].patch.has( style_property::opacity ) );
    CHECK_FALSE( ( *pop )[ 3 ].patch.has( style_property::border_top_width ) );
    CHECK( sheet.find_keyframes( "q" )->size() == 0 );

    // 同じ名前をまた書くと置き換える
    CHECK( parse( sheet, "@keyframes pop { 30% { opacity: 0.5; } }" ).errors == 0 );
    CHECK( parse( sheet, "@keyframes image { from { background: url(a); } }" ).errors == 1 );   // 画像は動かせない
    REQUIRE( sheet.find_keyframes( "pop" )->size() == 1 );
    CHECK( ( *sheet.find_keyframes( "pop" ) )[ 0 ].offset == doctest::Approx( 0.3f ) );
}

TEST_CASE_FIXTURE( fixture, "キーフレーム: 作ったときに始まり、間を補間し、0% / 100% が無ければ形式の値。並べ直さない" )
{
    CHECK( parse( sheet, R"(
        .a { background: #ffffff; animation: fade 1s linear; }
        @keyframes fade { from { background: #ffffff00; } 50% { background: #ffffff80; } }
    )" )
               .errors == 0 );
    const node a = doc.create( doc.root(), "a", sized( 10.0f, 10.0f ) );
    update();
    CHECK( doc.animating() );
    CHECK_FALSE( doc.animation_finished( a ) );
    CHECK( boxes().empty() );   // 透明なので描かない
    update( 0.25f );
    CHECK( doc.statistics().laid_out == 0 );
    CHECK( alpha_of_first_box() == doctest::Approx( 0.25f ).epsilon( 0.02 ) );
    update( 0.5f );   // 0.75: 50% の 0.5 と形式の 1 の間
    CHECK( alpha_of_first_box() == doctest::Approx( 0.75f ).epsilon( 0.02 ) );
    CHECK( doc.visual( a ).background.fill == color::white() );   // visual() は重ねる前
    update( 0.5f );
    CHECK( doc.animation_finished( a ) );
    CHECK_FALSE( doc.animating() );
    CHECK( alpha_of_first_box() == doctest::Approx( 1.0f ) );
}

TEST_CASE_FIXTURE( fixture, "キーフレーム: 回数・往復・遅れ・終わりの値。曲線はキーフレームの間ごと" )
{
    CHECK( parse( sheet, R"(
        .loop { animation: blink 1s linear 2 alternate forwards; }
        .late { animation: late 1s linear 0.5s backwards; }
        .curve { animation: curve 1s ease-in; }
        @keyframes blink { from { opacity: 0; } to { opacity: 1; } }
        @keyframes late { from { opacity: 0; } to { opacity: 1; } }
        @keyframes curve { from { opacity: 0; } to { opacity: 1; } }
    )" )
               .errors == 0 );
    const node a = doc.create( doc.root(), "loop", sized( 10.0f, 10.0f ), filled( color::white() ) );
    update();
    update( 0.25f );
    CHECK( alpha_of_first_box() == doctest::Approx( 0.25f ).epsilon( 0.02 ) );
    update( 1.0f );   // 2 回目(逆向き)の 0.25
    CHECK( alpha_of_first_box() == doctest::Approx( 0.75f ).epsilon( 0.02 ) );
    update( 1.0f );   // 終わり: 2 回目の終わり(往復なので 0)を残す
    CHECK( doc.animation_finished( a ) );
    CHECK_FALSE( doc.animating() );
    CHECK( boxes().empty() );   // 不透明度 0

    doc.set_classes( a, "late" );   // 名前が変わったので今から始まる
    update();
    CHECK( boxes().empty() );   // 遅れの間も最初の値(backwards)
    update( 0.75f );
    CHECK( alpha_of_first_box() == doctest::Approx( 0.25f ).epsilon( 0.02 ) );
    update( 1.0f );
    CHECK( alpha_of_first_box() == doctest::Approx( 1.0f ) );   // 終わったら形式の値

    doc.set_classes( a, "curve" );
    update();
    update( 0.5f );
    CHECK( alpha_of_first_box() == doctest::Approx( easing::ease_in()( 0.5f ) ).epsilon( 0.02 ) );
}

TEST_CASE_FIXTURE( fixture, "キーフレーム: 名前が外れたら止まって元の形式に戻り、restart_animations でやり直す。後のものが勝つ" )
{
    CHECK( parse( sheet, R"(
        .a.on { animation: half 10s linear, quarter 10s linear; }
        .a.solo { animation: half 1s linear; }
        @keyframes half { from { opacity: 0.5; } to { opacity: 0.5; } }
        @keyframes quarter { from { opacity: 0.25; } to { opacity: 0.25; } }
    )" )
               .errors == 0 );
    const node a = doc.create( doc.root(), "a", sized( 10.0f, 10.0f ), filled( color::white() ) );
    update();
    CHECK( alpha_of_first_box() == 1.0f );
    doc.add_class( a, "on" );
    update( 0.1f );
    CHECK( alpha_of_first_box() == doctest::Approx( 0.25f ).epsilon( 0.02 ) );   // 後に書いた quarter
    doc.remove_class( a, "on" );
    update();
    CHECK( alpha_of_first_box() == 1.0f );
    CHECK( doc.animation_finished( a ) );

    doc.add_class( a, "solo" );
    update();
    update( 2.0f );
    CHECK( doc.animation_finished( a ) );
    CHECK( alpha_of_first_box() == 1.0f );
    doc.restart_animations( a );
    update( 0.1f );
    CHECK_FALSE( doc.animation_finished( a ) );
    CHECK( doc.animating() );
    CHECK( alpha_of_first_box() == doctest::Approx( 0.5f ).epsilon( 0.02 ) );
}

TEST_CASE_FIXTURE( fixture, "キーフレーム: transform を動かすと当たり判定も動く。C++ からも書ける" )
{
    sheet.rule( ".slide" ).animation( { .name = "in", .duration = 1.0f, .curve = easing::linear() } );
    sheet.keyframes( "in" ).at( 0.0f ).transform( { .translate = glm::vec2( 200.0f, 0.0f ) } );
    const node a = doc.create( doc.root(), "slide", sized( 100.0f, 100.0f ), filled( color::white() ) );
    update();
    CHECK( boxes()[ 0 ].rect.x == doctest::Approx( 200.0f ) );
    CHECK( doc.hit_test( glm::vec2( 250.0f, 50.0f ) ) == a );
    CHECK( doc.hit_test( glm::vec2( 50.0f, 50.0f ) ) == node{} );
    update( 0.5f );
    CHECK( boxes()[ 0 ].rect.x == doctest::Approx( 100.0f ) );
    update( 0.5f );
    CHECK( boxes()[ 0 ].rect.x == doctest::Approx( 0.0f ) );
    CHECK( doc.hit_test( glm::vec2( 50.0f, 50.0f ) ) == a );
}

// --- 回転 ---

TEST_CASE( "transform_2d: 回転は時計回り(y は下が正)、then / inverse / 囲む四角" )
{
    const transform_2d r = transform_2d::around( glm::vec2( 10.0f ), glm::vec2( 1.0f ), glm::vec2( 0.0f ), 90.0f );
    const glm::vec2 p = r.apply( glm::vec2( 20.0f, 10.0f ) );   // 中心の右 → 下
    CHECK( p.x == doctest::Approx( 10.0f ) );
    CHECK( p.y == doctest::Approx( 20.0f ) );
    CHECK_FALSE( r.axis_aligned() );
    CHECK( r.length_scale() == doctest::Approx( 1.0f ) );

    const transform_2d s = transform_2d::around( glm::vec2( 0.0f ), glm::vec2( 2.0f, 3.0f ), glm::vec2( 5.0f, -1.0f ), 30.0f );
    const transform_2d both = r.then( s );
    const glm::vec2 q( 3.0f, -7.0f );
    const glm::vec2 a = both.apply( q );
    const glm::vec2 b = r.apply( s.apply( q ) );
    CHECK( a.x == doctest::Approx( b.x ) );
    CHECK( a.y == doctest::Approx( b.y ) );
    const glm::vec2 back = both.inverse().apply( a );
    CHECK( back.x == doctest::Approx( q.x ).epsilon( 1e-4 ) );
    CHECK( back.y == doctest::Approx( q.y ).epsilon( 1e-4 ) );

    // 45 度回した 10 x 10 の四角を囲む四角
    const rect box = transform_2d::around( glm::vec2( 5.0f ), glm::vec2( 1.0f ), glm::vec2( 0.0f ), 45.0f ).apply( rect{ glm::vec2( 0.0f ), glm::vec2( 10.0f ) } );
    CHECK( box.width() == doctest::Approx( 10.0f * std::sqrt( 2.0f ) ) );
    CHECK( box.min.x == doctest::Approx( 5.0f - 5.0f * std::sqrt( 2.0f ) ) );
}

TEST_CASE( "draw_list: 回った変形の中の図形は自分の座標のまま変形の番号を付け、軸に沿った変形は今までどおり座標に掛ける" )
{
    draw_list list;
    list.add_box( { glm::vec2( 0.0f ), glm::vec2( 10.0f ) }, { .fill = color::white() } );
    list.push_transform( transform_2d::around( glm::vec2( 50.0f ), glm::vec2( 2.0f ), glm::vec2( 0.0f ), 30.0f ) );
    list.add_box( { glm::vec2( 40.0f ), glm::vec2( 60.0f ) }, { .fill = color::white(), .radius = corner_radii::all( 4.0f ),
                                                               .border = border_style::all( 1.0f, color::white() ) } );
    list.add_line( glm::vec2( 40.0f ), glm::vec2( 60.0f ), { .width = 2.0f } );
    list.push_transform( transform_2d::scaling( glm::vec2( 0.5f ) ) );   // 入れ子: 新しい番号
    list.add_box( { glm::vec2( 0.0f ), glm::vec2( 10.0f ) }, { .fill = color::white() } );
    list.pop_transform();
    list.add_box( { glm::vec2( 45.0f ), glm::vec2( 55.0f ) }, { .fill = color::white() } );   // 外の変形に戻る: 同じ番号
    list.pop_transform();
    list.add_box( { glm::vec2( 0.0f ), glm::vec2( 10.0f ) }, { .fill = color::white() } );

    const auto p = list.primitives();
    REQUIRE( p.size() == 6 );
    CHECK( p[ 0 ].clip == 0 );
    CHECK( p[ 1 ].rect == glm::vec4( 40.0f, 40.0f, 60.0f, 60.0f ) );   // 自分の座標のまま
    CHECK( p[ 1 ].radii.x == doctest::Approx( 4.0f ) );                   // 倍率は掛けない(頂点シェーダーが移す)
    CHECK( p[ 1 ].border_width == doctest::Approx( 1.0f ) );
    CHECK( ( p[ 1 ].clip >> shader::ui_transform_shift ) == 1 );
    CHECK( ( p[ 1 ].clip & shader::ui_clip_mask ) == 0 );
    CHECK( p[ 2 ].kind == shader::ui_kind_line );
    CHECK( ( p[ 2 ].clip >> shader::ui_transform_shift ) == 1 );
    CHECK( p[ 2 ].extra == glm::vec4( 40.0f, 40.0f, 60.0f, 60.0f ) );
    CHECK( ( p[ 3 ].clip >> shader::ui_transform_shift ) == 2 );
    CHECK( ( p[ 4 ].clip >> shader::ui_transform_shift ) == 1 );
    CHECK( p[ 5 ].clip == 0 );

    REQUIRE( list.transforms().size() == 3 );
    const shader::ui_transform& t = list.transforms()[ 1 ];
    const float c = std::cos( glm::radians( 30.0f ) ) * 2.0f;
    const float s = std::sin( glm::radians( 30.0f ) ) * 2.0f;
    CHECK( t.axes.x == doctest::Approx( c ) );
    CHECK( t.axes.y == doctest::Approx( s ) );
    CHECK( t.axes.z == doctest::Approx( -s ) );
    CHECK( t.axes.w == doctest::Approx( c ) );
    // 逆変換で戻る
    const glm::vec2 moved = glm::vec2( t.axes.x, t.axes.y ) * 7.0f + glm::vec2( t.axes.z, t.axes.w ) * 3.0f + glm::vec2( t.offsets.x, t.offsets.y );
    const glm::vec2 back = glm::vec2( t.inverse.x, t.inverse.y ) * moved.x + glm::vec2( t.inverse.z, t.inverse.w ) * moved.y + glm::vec2( t.offsets.z, t.offsets.w );
    CHECK( back.x == doctest::Approx( 7.0f ) );
    CHECK( back.y == doctest::Approx( 3.0f ) );
    CHECK( list.current_transform().identity() );
}

TEST_CASE( "draw_list: 回った切り抜きは自分の座標の角丸に変形の番号、bounds は囲む四角。外は省き、中の図形は切り抜く" )
{
    draw_list list;
    list.push_clip( { glm::vec2( 0.0f ), glm::vec2( 200.0f ) } );
    list.push_transform( transform_2d::around( glm::vec2( 50.0f ), glm::vec2( 1.0f ), glm::vec2( 0.0f ), 45.0f ) );
    list.push_clip( { glm::vec2( 0.0f ), glm::vec2( 100.0f ) }, corner_radii::all( 10.0f ) );
    list.add_box( { glm::vec2( 40.0f ), glm::vec2( 60.0f ) }, { .fill = color::white() } );   // 真ん中: 回った切り抜きの中でも番号は付ける
    list.add_box( { glm::vec2( 400.0f ), glm::vec2( 410.0f ) }, { .fill = color::white() } ); // 外: 省く
    list.pop_clip();
    list.pop_transform();
    list.pop_clip();

    REQUIRE( list.clips().size() == 3 );
    const shader::ui_clip& clip = list.clips()[ 2 ];
    CHECK( clip.rect == glm::vec4( 0.0f, 0.0f, 100.0f, 100.0f ) );
    CHECK( clip.radii == glm::vec4( 10.0f ) );
    CHECK( clip.transform == 1 );
    const float half = 50.0f * std::sqrt( 2.0f );
    CHECK( clip.bounds.x == doctest::Approx( 0.0f ) );   // 囲む四角(50 ± 70.7)と外側(0〜200)の重なり
    CHECK( clip.bounds.z == doctest::Approx( 50.0f + half ) );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( ( list.primitives()[ 0 ].clip & shader::ui_clip_mask ) == 2 );
    CHECK( ( list.primitives()[ 0 ].clip >> shader::ui_transform_shift ) == 1 );
    CHECK( list.culled_count() == 1 );
}

TEST_CASE_FIXTURE( fixture, "document: rotate は描くときと当たり判定に掛け、トランジションは角度のまま補間する" )
{
    CHECK( parse( sheet, ".spin { transition: transform 1s linear; } .spin:hover { transform: rotate(0.5turn) scale(2); } .r { transform: rotate(-90deg); }" ).errors == 0 );
    // 縦長の 20 x 100(真ん中 (10, 50))を 90 度回すと、横長になる
    const node a = doc.create( doc.root(), "r", sized( 20.0f, 100.0f ), filled( color::white() ) );
    update();
    CHECK( doc.visual( a ).transform.rotate == doctest::Approx( -90.0f ) );
    CHECK( doc.hit_test( glm::vec2( 50.0f, 45.0f ) ) == a );    // 回した後の右の方
    CHECK( doc.hit_test( glm::vec2( 10.0f, 90.0f ) ) == node{} );   // 回す前の下の方
    draw_list list;
    doc.paint( list );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].rect == glm::vec4( 0.0f, 0.0f, 20.0f, 100.0f ) );
    CHECK( ( list.primitives()[ 0 ].clip >> shader::ui_transform_shift ) == 1 );
    const transform_2d t = doc.screen_transform( a );
    const glm::vec2 top = t.apply( glm::vec2( 10.0f, 0.0f ) );   // 上の端 → 左(反時計回り)
    CHECK( top.x == doctest::Approx( -40.0f ) );
    CHECK( top.y == doctest::Approx( 50.0f ) );

    // トランジション: 0 → 180 度の半分は 90 度(行列でなく角度で補間する)
    const node b = doc.create( doc.root(), "spin", sized( 20.0f, 20.0f ), filled( color::white() ) );
    update();
    doc.set_state( b, state_bit::hover, true );
    update();
    update( 0.5f );
    CHECK( doc.visual( b ).transform.rotate == doctest::Approx( 90.0f ) );
    CHECK( doc.visual( b ).transform.scale.x == doctest::Approx( 1.5f ) );
}
