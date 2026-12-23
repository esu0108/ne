// スライダー・進み具合の棒(ne/ui/widgets.h)、ツールチップ(ne/ui/tooltip.h)、値を変える方向(visual_style::adjustable)

#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/localization.h"
#include "ne/ui/markup.h"
#include "ne/ui/tooltip.h"
#include "ne/ui/widgets.h"

#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    layout_style box_at( glm::vec2 place, glm::vec2 size )
    {
        layout_style s;
        s.position = position::absolute;
        s.inset.left = place.x;
        s.inset.top = place.y;
        s.width = length::px( size.x );
        s.height = length::px( size.y );
        return s;
    }

    struct widget_fixture
    {
        text_system text;
        document doc{ text };
        interaction input{ doc };

        void step( const platform::input_state& state, float seconds = 0.0f )
        {
            input.process( state, {}, seconds );
        }
        void lay_out( float scale = 1.0f ) { doc.update( glm::vec2( 800.0f, 600.0f ), scale ); }
    };

    struct slider_fixture : widget_fixture
    {
        // 溝は x 107〜307(左右の余白 7)
        slider make( const slider_options& options ) { return slider( doc, input, doc.root(), options, box_at( { 100.0f, 50.0f }, { 214.0f, 22.0f } ) ); }
        void run( slider& s, const platform::input_state& state, float seconds = 0.0f )
        {
            step( state, seconds );
            s.process();
            lay_out();
        }
    };
}

TEST_CASE_FIXTURE( slider_fixture, "slider: 押した所の値になり、外へ出ても動かし続け、離すとやめる" )
{
    slider s = make( { .min = 0.0, .max = 100.0 } );
    lay_out();
    run( s, press_at( { 157.0f, 60.0f } ) );
    CHECK( s.changed() );
    CHECK( s.dragging() );
    CHECK( s.value() == doctest::Approx( 25.0 ) );
    run( s, held_at( { 157.0f, 60.0f } ) );
    CHECK_FALSE( s.changed() );
    run( s, held_at( { 207.0f, 400.0f } ) );   // 上下に外れても続く
    CHECK( s.value() == doctest::Approx( 50.0 ) );
    s.set_value( 10.0 );   // つかんでいる間は人の値を優先する
    CHECK( s.value() == doctest::Approx( 50.0 ) );
    run( s, release_at( { 900.0f, 60.0f } ) );   // 離した位置まで効き、範囲に収まる
    CHECK( s.changed() );
    CHECK_FALSE( s.dragging() );
    CHECK( s.value() == doctest::Approx( 100.0 ) );
    run( s, at( { 157.0f, 60.0f } ) );
    CHECK( s.value() == doctest::Approx( 100.0 ) );
    s.set_value( -5.0 );
    CHECK( s.value() == 0.0 );
    CHECK_FALSE( s.changed() );
}

TEST_CASE_FIXTURE( slider_fixture, "slider: 1 フレームの中で押して離しても値が変わる。刻みに合わせ、つまみの中心が値の位置に来る" )
{
    slider s = make( { .min = 10.0, .max = 20.0, .step = 2.5 } );
    lay_out();
    run( s, click_at( { 170.0f, 60.0f } ) );   // 13.15 → 12.5
    CHECK( s.changed() );
    CHECK_FALSE( s.dragging() );
    CHECK( s.value() == doctest::Approx( 12.5 ) );
    const node track = doc.first_child( s.box() );
    const node fill = doc.first_child( track );
    const node thumb = doc.next_sibling( fill );
    CHECK( doc.bounds( fill ).width() == doctest::Approx( 50.0f ) );
    const rect r = doc.screen_transform( thumb ).apply( doc.bounds( thumb ) );
    CHECK( ( r.min.x + r.max.x ) * 0.5f == doctest::Approx( 157.0f ) );
    CHECK( ( r.min.y + r.max.y ) * 0.5f == doctest::Approx( 61.0f ) );
}

TEST_CASE_FIXTURE( slider_fixture, "slider: フォーカスがあれば左右で値を変え(押し続けると繰り返す)、上下ではフォーカスが移る" )
{
    slider s = make( { .min = 0.0, .max = 10.0, .step = 1.0 } );
    slider below( doc, input, doc.root(), {}, box_at( { 100.0f, 100.0f }, { 214.0f, 22.0f } ) );
    const node beside = doc.create( doc.root(), box_at( { 400.0f, 50.0f }, { 50.0f, 22.0f } ) );
    doc.edit_visual( beside ).focusable = true;
    lay_out();
    input.set_focus( s.box(), input_source::keyboard );
    const platform::input_state idle;
    const platform::input_state right = with_key( idle, platform::key::right );
    run( s, right );
    CHECK( s.value() == 1.0 );
    CHECK( s.changed() );
    CHECK( input.focus() == s.box() );   // 右の要素へは移らない
    run( s, right, input.settings().repeat_delay + input.settings().repeat_interval * 0.5f );
    CHECK( s.value() == 2.0 );
    run( s, idle );
    run( s, with_key( idle, platform::key::left ) );
    CHECK( s.value() == 1.0 );
    run( s, idle );
    run( s, with_key( idle, platform::key::down ) );
    CHECK( input.focus() == below.box() );
    CHECK( s.value() == 1.0 );

    // 止めたスライダーは値を変えず、左右でフォーカスが移る
    s.set_enabled( false );
    lay_out();
    run( s, idle );
    input.set_focus( s.box(), input_source::keyboard );
    run( s, right );
    CHECK( s.value() == 1.0 );
    CHECK( input.focus() == beside );
    run( s, click_at( { 207.0f, 60.0f } ) );
    CHECK( s.value() == 1.0 );
}

TEST_CASE_FIXTURE( widget_fixture, "slider・progress_bar: 消すと要素も消える。棒は 0〜1 に収める" )
{
    {
        slider s( doc, input, doc.root() );
        progress_bar bar( doc, doc.root(), box_at( {}, { 200.0f, 6.0f } ) );
        bar.set_value( 0.25f );
        lay_out();
        CHECK( doc.bounds( bar.fill() ).width() == doctest::Approx( 50.0f ) );
        CHECK( doc.bounds( bar.fill() ).height() == doctest::Approx( 6.0f ) );
        bar.set_value( 2.0f );
        CHECK( bar.value() == 1.0f );
    }
    CHECK_FALSE( doc.first_child( doc.root() ).valid() );
}

namespace
{
    // a と b は隣どうし(間は 4)。b の中に子がある
    struct tooltip_fixture : widget_fixture
    {
        tooltip tip{ doc, input };
        node a = doc.create( doc.root(), box_at( { 100.0f, 100.0f }, { 40.0f, 20.0f } ) );
        node b = doc.create( doc.root(), box_at( { 144.0f, 100.0f }, { 40.0f, 20.0f } ) );
        node inside = doc.create( b, box_at( { 5.0f, 5.0f }, { 10.0f, 10.0f } ) );
        style_sheet sheet;

        tooltip_fixture()
        {
            doc.set_tooltip( a, "A" );
            doc.set_tooltip( b, "B" );
            // フォントを読まないので、大きさは決めておく
            parse_style_sheet( ".ne-tooltip { width: 100px; height: 30px; }", sheet );
            doc.set_style_sheet( &sheet );
            lay_out();
        }
        void run( const platform::input_state& state, float seconds )
        {
            step( state, seconds );
            tip.process();
            lay_out( scale );
        }
        std::string shown_text() const { return tip.shown() ? doc.text( doc.first_child( tip.box() ) ) : std::string(); }
        float scale = 1.0f;
        static constexpr glm::vec2 on_a{ 110.0f, 110.0f };
        static constexpr glm::vec2 on_b{ 175.0f, 110.0f };
        static constexpr glm::vec2 on_inside{ 152.0f, 108.0f };
        static constexpr glm::vec2 nowhere{ 400.0f, 300.0f };
    };
}

TEST_CASE_FIXTURE( tooltip_fixture, "tooltip: 乗ってしばらくすると出し、離れると消す。子に乗っても、一番近い先祖のものを出す" )
{
    run( at( on_a ), 0.1f );
    run( at( on_a ), 0.3f );
    CHECK_FALSE( tip.shown() );
    run( at( on_a ), 0.3f );
    CHECK( shown_text() == "A" );
    CHECK( tip.target() == a );
    CHECK( doc.bounds( tip.box() ).min == glm::vec2( 110.0f, 130.0f ) );   // ポインタの下。並べた同じ update() の中で置く
    doc.set_tooltip( a, "A2" );   // 出している間に書き換えたら替わる
    run( at( on_a + 3.0f ), 0.1f );
    CHECK( shown_text() == "A2" );
    CHECK( doc.bounds( tip.box() ).min == glm::vec2( 110.0f, 130.0f ) );   // ポインタを追わない
    run( at( nowhere ), 0.1f );
    CHECK_FALSE( tip.shown() );
    run( at( nowhere ), 1.0f );
    run( at( on_inside ), 0.0f );
    CHECK_FALSE( tip.shown() );
    run( at( on_inside ), 0.6f );
    CHECK( shown_text() == "B" );
    CHECK( tip.target() == b );
    CHECK( input.hover_target() == inside );   // ツールチップは当たり判定に入らない
}

TEST_CASE_FIXTURE( tooltip_fixture, "tooltip: 出している間に隣へ移ったら待たずに替える(隙間を通っても)。押したら隠し、移るまで出さない" )
{
    run( at( on_a ), 0.0f );
    run( at( on_a ), 0.6f );
    REQUIRE( tip.shown() );
    run( at( { 142.0f, 110.0f } ), 0.05f );   // 間の隙間
    CHECK_FALSE( tip.shown() );
    run( at( on_b ), 0.05f );
    CHECK( shown_text() == "B" );

    run( press_at( on_b ), 0.0f );
    CHECK_FALSE( tip.shown() );
    run( release_at( on_b ), 0.1f );
    run( at( on_b ), 2.0f );
    CHECK_FALSE( tip.shown() );
    run( at( on_a ), 0.0f );   // 押して隠した後は、また待つ
    CHECK_FALSE( tip.shown() );
    run( at( on_a ), 0.6f );
    CHECK( shown_text() == "A" );
}

TEST_CASE_FIXTURE( tooltip_fixture, "tooltip: キーで選んだ要素のものを、その下に出す。ポインタを動かしたらそちらを出す" )
{
    doc.edit_visual( a ).focusable = true;
    lay_out();
    input.set_focus( a, input_source::keyboard );
    run( platform::input_state{}, 0.0f );
    run( platform::input_state{}, 0.6f );
    CHECK( shown_text() == "A" );
    CHECK( doc.bounds( tip.box() ).min == glm::vec2( 100.0f, 126.0f ) );   // 要素の左に揃え、下に 6 空ける
    run( at( on_b ), 0.0f );
    CHECK( shown_text() == "B" );
    run( at( nowhere ), 0.0f );
    CHECK( shown_text() == "A" );
    run( with_key( platform::input_state{}, platform::key::enter ), 0.0f );   // 決定したら隠す
    CHECK_FALSE( tip.shown() );
}

TEST_CASE_FIXTURE( tooltip_fixture, "tooltip: 画面の下に入らなければ上に出し、右は画面の中に収める。倍率 2 でも同じ位置" )
{
    const node corner = doc.create( doc.root(), box_at( { 360.0f, 280.0f }, { 40.0f, 20.0f } ) );   // 倍率 2 で右下の隅
    doc.set_tooltip( corner, "隅" );
    scale = 2.0f;
    lay_out( scale );
    const glm::vec2 cursor( 780.0f, 590.0f );
    run( at( cursor ), 0.0f );
    run( at( cursor ), 0.6f );
    REQUIRE( tip.shown() );
    const rect r = doc.bounds( tip.box() );
    CHECK( r.size() == glm::vec2( 200.0f, 60.0f ) );
    CHECK( r.max.x == doctest::Approx( 792.0f ) );   // 右の端から 4 論理ピクセル
    CHECK( r.max.y == doctest::Approx( 578.0f ) );   // ポインタの 6 論理ピクセル上
}

TEST_CASE_FIXTURE( tooltip_fixture, "tooltip: 説明している要素が消えたら隠す" )
{
    run( at( on_a ), 0.0f );
    run( at( on_a ), 0.6f );
    REQUIRE( tip.shown() );
    doc.destroy( a );
    lay_out();
    run( at( on_a ), 0.0f );
    CHECK_FALSE( tip.shown() );
    CHECK_FALSE( tip.target().valid() );
}

namespace
{
    class table final : public text_lookup
    {
    public:
        std::optional<std::string_view> find( std::string_view key ) const override
        {
            const auto it = texts.find( std::string( key ) );
            return it != texts.end() ? std::optional<std::string_view>( it->second ) : std::nullopt;
        }
        u64 version() const noexcept override { return number; }
        std::map<std::string, std::string> texts;
        u64 number = 1;
    };
}

TEST_CASE_FIXTURE( widget_fixture, ".nui の tooltip 属性: 要素に付き、文字の要素にも乗れるようになり、\"@キー\" は訳される" )
{
    const markup_parse_result parsed = parse_markup( "<box id=\"a\" tooltip=\"1 行目&#10;2 行目\"/><text id=\"b\" tooltip=\"@hint\">@label</text>"
                                                     "<text id=\"c\" tooltip=\"@@at\">文字</text><text id=\"d\">文字</text>",
                                                     "test.nui" );
    REQUIRE( parsed.errors == 0 );
    markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    lay_out();
    CHECK( doc.tooltip( made.find( "a" ) ) == "1 行目\n2 行目" );
    CHECK( doc.visual( made.find( "b" ) ).hit_testable );
    CHECK_FALSE( doc.visual( made.find( "d" ) ).hit_testable );

    table texts;
    texts.texts = { { "label", "名前" } };
    document_localizer localizer( doc, texts );
    localizer.apply( doc.root() );
    const node b = made.find( "b" );
    CHECK( doc.text( b ) == "名前" );
    CHECK( doc.tooltip( b ) == "@hint" );
    CHECK( doc.tooltip( made.find( "c" ) ) == "@at" );
    CHECK( localizer.size() == 2 );
    CHECK( localizer.key_of( b ) == "label" );
    REQUIRE( localizer.missing().size() == 1 );
    CHECK( localizer.missing()[ 0 ].second == "hint" );
    texts.texts[ "hint" ] = "説明";
    ++texts.number;
    localizer.refresh();
    CHECK( doc.tooltip( b ) == "説明" );
    CHECK( localizer.missing().empty() );
}
