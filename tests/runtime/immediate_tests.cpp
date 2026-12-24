// ui::immediate: 呼び出しと要素の対応(使い回す・消す・並べ替える・ID のぶつかり)、ウィジェットの入力、ウィンドウの操作。
// フォントを読まないので文字の大きさは 0(並べ方と入力だけを確認する)。

#include "ne/ui/immediate.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;
using platform::key;

namespace
{
    constexpr glm::vec2 viewport( 1000.0f, 800.0f );

    struct fixture
    {
        text_system text;
        immediate gui{ text };

        // 1 フレーム: input で始め、body でウィジェットを呼ぶ
        void frame( const platform::input_state& input, const std::function<void()>& body )
        {
            gui.begin_frame( input, 0.016f );
            body();
            gui.end_frame( viewport, 1.0f );
        }
        void frame( const std::function<void()>& body ) { frame( platform::input_state{}, body ); }

        glm::vec2 center( node n ) const
        {
            const rect r = gui.doc().bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }
        std::vector<node> children( node parent ) const
        {
            std::vector<node> out;
            for( node c = gui.doc().first_child( parent ); c; c = gui.doc().next_sibling( c ) )
            {
                out.push_back( c );
            }
            return out;
        }
    };
}

TEST_CASE_FIXTURE( fixture, "同じ呼び出しなら要素を作り直さず、文字が同じなら並べ直さない" )
{
    bool flag = false;
    float value = 0.5f;
    const auto body = [ & ] {
        if( gui.begin_window( "統計" ) )
        {
            gui.text( "こんにちは" );
            gui.label_value( "FPS", "60" );
            gui.button( "リセット" );
            gui.checkbox( "影", flag );
            gui.slider( "露出", value, 0.0f, 1.0f );
            gui.separator();
            gui.begin_row();
            gui.button( "A" );
            gui.button( "B" );
            gui.end_row();
        }
        gui.end_window();
    };
    frame( body );
    const u32 created = gui.created_count();
    CHECK( created == 10 );   // ウィンドウ・文字・値・ボタン・チェック・スライダー・区切り・行・A・B
    CHECK( gui.widget_count() == 10 );
    frame( body );
    frame( body );
    CHECK( gui.created_count() == created );
    CHECK( gui.doc().statistics().laid_out == 0 );
    CHECK( gui.id_conflicts() == 0 );
}

TEST_CASE_FIXTURE( fixture, "呼ばれなかったウィジェットは消え、呼ぶ順が変わったら要素の順も変わる" )
{
    bool show = true;
    bool swapped = false;
    node window;
    const auto body = [ & ] {
        gui.begin_window( "w" );
        window = gui.last_node();
        gui.text( "head" );
        if( show )
        {
            gui.button( "消える" );
        }
        if( swapped )
        {
            gui.button( "y" );
            gui.button( "x" );
        }
        else
        {
            gui.button( "x" );
            gui.button( "y" );
        }
        gui.end_window();
    };
    frame( body );
    const node content = gui.doc().first_child( window ) ? gui.doc().next_sibling( gui.doc().first_child( window ) ) : node{};
    REQUIRE( children( content ).size() == 4 );
    const node x = children( content )[ 2 ];

    show = false;
    frame( body );
    CHECK( children( content ).size() == 3 );
    CHECK( gui.widget_count() == 4 );   // ウィンドウ・文字・x・y

    swapped = true;
    const u32 created = gui.created_count();
    frame( body );
    const std::vector<node> after = children( content );
    REQUIRE( after.size() == 3 );
    CHECK( after[ 2 ] == x );   // x は同じ要素のまま後ろへ
    CHECK( gui.created_count() == created );

    // ウィンドウを呼ばなければ中身ごと消える
    frame( [] {} );
    CHECK( gui.widget_count() == 0 );
    CHECK_FALSE( gui.doc().alive( window ) );
}

TEST_CASE_FIXTURE( fixture, "同じ ID を2回使うと知らせ、## 以降で区別できる" )
{
    int clicks = 0;
    frame( [ & ] {
        gui.begin_window( "w" );
        clicks += gui.button( "保存" );
        clicks += gui.button( "保存" );       // ぶつかる(何も置かない)
        gui.button( "保存##2" );              // 表示は同じで ID は別
        gui.push_id( 7 );
        gui.button( "保存" );                 // push_id で別
        gui.pop_id();
        gui.end_window();
    } );
    CHECK( gui.id_conflicts() == 1 );
    CHECK( gui.widget_count() == 4 );
}

TEST_CASE_FIXTURE( fixture, "ボタン・チェックボックス・見出しはクリックで動く" )
{
    bool flag = false;
    bool open = false;
    node button, check, header;
    bool clicked = false;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 100.0f ), .size = glm::vec2( 300.0f, 0.0f ) } );
        clicked = gui.button( "押す" );
        button = gui.last_node();
        gui.checkbox( "チェック", flag );
        check = gui.last_node();
        open = gui.collapsing_header( "見出し" );
        header = gui.last_node();
        gui.end_window();
    };
    frame( body );
    CHECK_FALSE( clicked );
    CHECK_FALSE( open );

    frame( click_at( center( button ) ), body );
    CHECK( clicked );
    frame( click_at( center( check ) ), body );
    CHECK( flag );
    CHECK( ( gui.doc().state( check ) & state_bit::checked ) != 0 );
    frame( click_at( center( header ) ), body );
    CHECK( open );
    frame( body );
    CHECK_FALSE( clicked );
    CHECK( flag );
    CHECK( open );
}

TEST_CASE_FIXTURE( fixture, "スライダー: 押した位置とドラッグで値が変わり、Ctrl+クリックで数値を入力する" )
{
    float value = 0.0f;
    node slider;
    bool changed = false;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 0.0f ), .size = glm::vec2( 400.0f, 0.0f ) } );
        changed = gui.slider( "値", value, 0.0f, 100.0f );
        slider = gui.last_node();
        gui.end_window();
    };
    frame( body );
    const node track = gui.doc().first_child( slider );
    const rect area = gui.doc().content_bounds( track );
    REQUIRE( area.width() > 0.0f );
    const auto x_at = [ & ]( float t ) { return glm::vec2( area.min.x + area.width() * t, ( area.min.y + area.max.y ) * 0.5f ); };

    frame( press_at( x_at( 0.75f ) ), body );
    CHECK( changed );
    CHECK( value == doctest::Approx( 75.0f ) );
    CHECK( gui.wants_pointer() );
    frame( held_at( x_at( 0.25f ) ), body );   // 押したまま動かす
    CHECK( value == doctest::Approx( 25.0f ) );
    frame( held_at( x_at( 2.0f ) ), body );     // 外へ出ても端で止まる
    CHECK( value == doctest::Approx( 100.0f ) );
    frame( release_at( x_at( 2.0f ) ), body );
    frame( body );
    CHECK_FALSE( changed );
    CHECK( gui.doc().layout( gui.doc().first_child( track ) ).width == length::percent( 100.0f ) );

    // Ctrl+クリックで入力フィールド。入力して Enter で決める
    platform::input_state ctrl = click_at( x_at( 0.5f ) );
    ctrl.keys_down.set( static_cast<u8>( key::control ) );
    frame( ctrl, body );
    CHECK( value == doctest::Approx( 100.0f ) );   // 押した位置では変えない
    CHECK( gui.wants_keyboard() );
    platform::input_state typing;
    typing.text_events.push_back( { .type = platform::text_event::kind::text, .text = "42.5" } );
    typing.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::enter } );
    frame( typing, body );
    CHECK( changed );
    CHECK( value == doctest::Approx( 42.5f ) );
    CHECK_FALSE( gui.wants_keyboard() );

    // Esc でやめると値は変わらない
    frame( ctrl, body );
    platform::input_state cancel;
    cancel.text_events.push_back( { .type = platform::text_event::kind::text, .text = "7" } );
    cancel.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::escape } );
    frame( cancel, body );
    CHECK( value == doctest::Approx( 42.5f ) );
    CHECK_FALSE( gui.wants_keyboard() );

    // 範囲の外は端に収める
    frame( ctrl, body );
    platform::input_state big;
    big.text_events.push_back( { .type = platform::text_event::kind::text, .text = "500" } );
    big.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::enter } );
    frame( big, body );
    CHECK( value == doctest::Approx( 100.0f ) );

    int count = 3;
    frame( [ & ] {
        gui.begin_window( "w" );
        gui.slider( "数", count, 0, 10 );
        gui.end_window();
    } );
    CHECK( count == 3 );
}

TEST_CASE_FIXTURE( fixture, "ウィンドウ: 題名の帯で動かし、右下で大きさを変え、折りたたみ、押すと手前に出る" )
{
    node a, b;
    bool a_open = true;
    bool a_visible = true;
    const auto body = [ & ] {
        a_visible = gui.begin_window( "A", { .position = glm::vec2( 100.0f, 100.0f ), .size = glm::vec2( 200.0f, 0.0f ) }, &a_open );
        a = gui.last_node();
        if( a_visible )
        {
            gui.text( "中身" );
        }
        gui.end_window();
        gui.begin_window( "B", { .position = glm::vec2( 500.0f, 100.0f ), .size = glm::vec2( 200.0f, 150.0f ) } );
        b = gui.last_node();
        gui.end_window();
    };
    frame( body );
    CHECK( gui.doc().bounds( a ).min == glm::vec2( 100.0f, 100.0f ) );
    CHECK( gui.doc().bounds( b ).height() == 150.0f );
    const node a_title = gui.doc().first_child( a );
    const node b_title = gui.doc().first_child( b );

    // 動かす(押して、遊びより大きく動かす)
    const glm::vec2 grab = center( a_title ) + glm::vec2( 40.0f, 0.0f );   // 題名の文字の辺り(▾ と × を避ける)
    frame( press_at( grab ), body );
    CHECK( children( gui.doc().root() ).back() == a );   // 押すと手前に
    frame( held_at( grab + glm::vec2( 30.0f, 20.0f ) ), body );
    frame( held_at( grab + glm::vec2( 50.0f, 40.0f ) ), body );
    frame( release_at( grab + glm::vec2( 50.0f, 40.0f ) ), body );
    CHECK( gui.doc().bounds( a ).min == glm::vec2( 150.0f, 140.0f ) );

    // 大きさを変える(右下)
    const node grip = children( b ).back();
    const glm::vec2 corner = center( grip );
    frame( press_at( corner ), body );
    CHECK( children( gui.doc().root() ).back() == b );
    frame( held_at( corner + glm::vec2( 30.0f, 50.0f ) ), body );
    frame( held_at( corner + glm::vec2( 60.0f, 70.0f ) ), body );
    frame( release_at( corner + glm::vec2( 60.0f, 70.0f ) ), body );
    CHECK( gui.doc().bounds( b ).width() == doctest::Approx( 260.0f ) );
    CHECK( gui.doc().bounds( b ).height() == doctest::Approx( 220.0f ) );
    CHECK( gui.doc().bounds( b_title ).width() == doctest::Approx( 258.0f ) );   // 枠線 1 の内側

    // 折りたたむ(▾)
    const node toggle = gui.doc().first_child( a_title );
    frame( click_at( center( toggle ) ), body );
    frame( body );
    CHECK_FALSE( a_visible );
    CHECK( gui.doc().has_class( a, "collapsed" ) );
    CHECK( gui.doc().bounds( a ).height() == doctest::Approx( gui.doc().bounds( a_title ).height() + 2.0f ) );   // 題名の帯と枠線だけ

    // ×
    const node close = children( a_title ).back();
    frame( click_at( center( close ) ), body );
    CHECK_FALSE( a_open );

    // 消えても位置と折りたたみは覚えている
    frame( [] {} );
    CHECK_FALSE( gui.doc().alive( a ) );
    frame( body );
    CHECK( gui.doc().bounds( a ).min == glm::vec2( 150.0f, 140.0f ) );
    CHECK_FALSE( a_visible );
}

TEST_CASE_FIXTURE( fixture, "wants_pointer: ウィンドウの上か押している間だけ" )
{
    node w;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 100.0f ), .size = glm::vec2( 200.0f, 100.0f ) } );
        w = gui.last_node();
        gui.end_window();
    };
    frame( body );
    frame( at( center( w ) ), body );
    CHECK( gui.wants_pointer() );
    frame( at( glm::vec2( 600.0f ) ), body );
    CHECK_FALSE( gui.wants_pointer() );
    frame( click_at( glm::vec2( 600.0f ) ), body );   // ウィンドウの外を押しても使わない
    CHECK_FALSE( gui.wants_pointer() );
}

TEST_CASE_FIXTURE( fixture, "数百のウィジェット: 1つの値だけ変わると、並べ直すのはその周りだけ" )
{
    int changing = 0;
    const auto body = [ & ] {
        gui.begin_window( "多い", { .size = glm::vec2( 300.0f, 400.0f ) } );
        for( int i = 0; i < 300; ++i )
        {
            gui.push_id( i );
            gui.label_value( "値", i == 150 ? std::to_string( changing ) : "固定" );
            gui.pop_id();
        }
        gui.end_window();
    };
    frame( body );
    const u32 created = gui.created_count();
    CHECK( created == 301 );
    for( int f = 0; f < 5; ++f )
    {
        changing = f;
        frame( body );
    }
    CHECK( gui.created_count() == created );
    CHECK( gui.doc().statistics().laid_out <= 8 );
}

TEST_CASE_FIXTURE( fixture, "グラフ・ヒストグラム・進み具合: 値をコピーして canvas で描く" )
{
    std::vector<float> values{ 1.0f, 3.0f, 2.0f, 5.0f };
    float progress = 0.25f;
    node bar;
    const auto body = [ & ] {
        gui.begin_window( "w", { .size = glm::vec2( 300.0f, 0.0f ) } );
        gui.plot_lines( "線", values );
        gui.plot_histogram( "棒", values, { .min = 0.0f, .max = 5.0f } );
        gui.progress_bar( progress );
        bar = gui.last_node();
        gui.end_window();
    };
    frame( body );
    values[ 0 ] = 4.0f;   // コピーしたので、呼んだ後に変えても描くものは変わらない
    draw_list list;
    gui.paint( list );
    std::size_t plots = 0;
    for( const auto& p : list.primitives() )
    {
        plots += p.kind == shader::ui_kind_plot;
    }
    CHECK( plots == 1 );
    CHECK( list.plot_columns().size() > 0 );
    CHECK( gui.doc().layout( gui.doc().first_child( bar ) ).width == length::percent( 25.0f ) );

    progress = 2.0f;   // 範囲の外は端
    frame( body );
    CHECK( gui.doc().layout( gui.doc().first_child( bar ) ).width == length::percent( 100.0f ) );
    CHECK( gui.doc().text( gui.doc().next_sibling( gui.doc().first_child( bar ) ) ) == "100%" );
}

TEST_CASE_FIXTURE( fixture, "入力フィールド: 押して入力すると値が変わり、入力していない間はゲームが変えた値を出す" )
{
    std::string name = "abc";
    node input;
    bool changed = false;
    const auto body = [ & ] {
        gui.begin_window( "w", { .size = glm::vec2( 300.0f, 0.0f ) } );
        changed = gui.input_text( "名前", name );
        input = gui.last_node();
        gui.end_window();
    };
    frame( body );
    const node box = gui.doc().first_child( input );
    CHECK_FALSE( gui.wants_keyboard() );
    frame( click_at( center( box ) ), body );
    CHECK( gui.wants_keyboard() );
    platform::input_state typing;
    typing.text_events.push_back( { .type = platform::text_event::kind::text, .text = "d" } );
    frame( typing, body );
    CHECK( changed );
    CHECK( name.find( 'd' ) != std::string::npos );   // キャレットは押した位置(フォントが無いので先頭)
    CHECK( name.size() == 4 );

    // 外を押してフォーカスを外すと、ゲームが変えた値を出す
    frame( click_at( glm::vec2( 900.0f, 700.0f ) ), body );
    CHECK_FALSE( gui.wants_keyboard() );
    name = "xyz";
    frame( body );
    CHECK_FALSE( changed );
    frame( body );
    CHECK( gui.doc().text( gui.doc().first_child( gui.doc().first_child( box ) ) ) == "xyz" );
}

TEST_CASE_FIXTURE( fixture, "選択肢: 押すと一覧がポップアップのレイヤーに出て、行を押すと選び、外・同じ箱・Esc で閉じる" )
{
    int index = 0;
    node combo;
    bool changed = false;
    int clicks = 0;
    node button;
    const std::string_view items[] = { "左", "中央", "右" };
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 50.0f ), .size = glm::vec2( 300.0f, 0.0f ) } );
        if( gui.button( "押す" ) )   // 一覧(選択肢の下に出る)に隠れない上に置く
        {
            ++clicks;
        }
        button = gui.last_node();
        changed = gui.combo( "揃え", index, items );
        combo = gui.last_node();
        gui.end_window();
    };
    frame( body );
    frame( body );
    const node box = gui.doc().first_child( combo );
    const std::size_t roots = children( gui.doc().root() ).size();
    document& popups = gui.root().popup_document();
    frame( click_at( center( box ) ), body );
    REQUIRE( gui.combo_list().valid() );
    CHECK( children( gui.doc().root() ).size() == roots );   // 自分の document には出さない
    const node list = gui.combo_list();
    REQUIRE( gui.combo_row( 2 ).valid() );
    CHECK_FALSE( gui.combo_row( 3 ).valid() );
    CHECK( ( popups.state( gui.combo_row( 0 ) ) & state_bit::selected ) != 0 );
    CHECK( popups.bounds( list ).min.y >= gui.doc().bounds( box ).max.y );
    CHECK( popups.visual( list ).background.fill == color::rgba( 0x232737F8 ) );   // 組み込みの見た目(.popup)
    CHECK( gui.root().popup_open() );
    CHECK( gui.wants_pointer() );
    CHECK( gui.wants_keyboard() );
    const auto row_center = [ & ]( std::size_t k ) {
        const rect r = popups.bounds( gui.combo_row( k ) );
        return ( r.min + r.max ) * 0.5f;
    };
    frame( at( row_center( 2 ) ), body );
    frame( click_at( row_center( 2 ) ), body );
    CHECK( changed );
    CHECK( index == 2 );
    CHECK_FALSE( gui.combo_list().valid() );
    CHECK_FALSE( popups.alive( list ) );

    // 外(ボタンの上)を押すと閉じ(選ばない)、ボタンも押される
    frame( click_at( center( box ) ), body );
    REQUIRE( gui.combo_list().valid() );
    frame( click_at( center( button ) ), body );
    CHECK_FALSE( gui.combo_list().valid() );
    CHECK( clicks == 1 );
    CHECK( index == 2 );

    // 同じ箱を押すと閉じる(開き直さない)
    frame( click_at( center( box ) ), body );
    REQUIRE( gui.combo_list().valid() );
    frame( click_at( center( box ) ), body );
    CHECK_FALSE( gui.combo_list().valid() );
    frame( body );
    CHECK_FALSE( gui.combo_list().valid() );

    // Esc で閉じる(キーはポップアップのレイヤーへ)
    frame( click_at( center( box ) ), body );
    platform::input_state escape;
    escape.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::escape } );
    frame( escape, body );
    CHECK_FALSE( gui.combo_list().valid() );

    // 開いたまま選択肢を呼ばなくなったら一覧も消える
    frame( click_at( center( box ) ), body );
    REQUIRE( gui.combo_list().valid() );
    frame( [] {} );
    CHECK_FALSE( gui.combo_list().valid() );
    CHECK_FALSE( gui.root().popup_open() );
}

TEST_CASE_FIXTURE( fixture, "表: 列の幅は比で揃い、見出しの行と縞。色の見本" )
{
    node table;
    const float weights[] = { 3.0f, 1.0f };
    const auto body = [ & ] {
        gui.begin_window( "w", { .size = glm::vec2( 412.0f, 0.0f ) } );   // 内側 390(枠線 1 と padding 10)
        gui.begin_table( "passes", weights );
        table = gui.last_node();
        const std::string_view head[] = { "パス", "ms" };
        gui.table_row( head, true );
        for( int i = 0; i < 3; ++i )
        {
            const std::string ms = std::to_string( i );
            const std::string_view row[] = { "gbuffer", ms };
            gui.table_row( row );
        }
        gui.end_table();
        gui.color_swatch( "空", color::rgb( 0x3366CC ) );
        gui.end_window();
    };
    frame( body );
    frame( body );
    const std::vector<node> rows = children( table );
    REQUIRE( rows.size() == 4 );
    CHECK( gui.doc().has_class( rows[ 0 ], "header" ) );
    CHECK_FALSE( gui.doc().has_class( rows[ 1 ], "odd" ) );
    CHECK( gui.doc().has_class( rows[ 2 ], "odd" ) );
    for( const node r : rows )
    {
        const std::vector<node> cells = children( r );
        REQUIRE( cells.size() == 2 );
        // 行の内側 390 - padding 12 - gap 8 = 370 を 3:1
        CHECK( gui.doc().bounds( cells[ 0 ] ).width() == doctest::Approx( 277.5f ) );
        CHECK( gui.doc().bounds( cells[ 1 ] ).min.x == doctest::Approx( gui.doc().bounds( rows[ 0 ] ).max.x - 6.0f - 92.5f ) );
    }
    CHECK( gui.doc().text( gui.doc().first_child( children( rows[ 3 ] )[ 1 ] ) ) == "2" );
    const node swatch = gui.doc().next_sibling( table );
    CHECK( gui.doc().visual( gui.doc().first_child( swatch ) ).background.fill == color::rgb( 0x3366CC ) );
    CHECK( gui.id_conflicts() == 0 );
}

TEST_CASE_FIXTURE( fixture, "wants_keyboard と took_press は begin_frame() の直後(ウィジェットを呼ぶ前)に分かる" )
{
    std::string memo;
    node input;
    const auto body = [ & ] {
        gui.begin_window( "w", { .size = glm::vec2( 300.0f, 0.0f ) } );
        gui.input_text( "メモ", memo );
        input = gui.last_node();
        gui.end_window();
    };
    frame( body );
    const node box = gui.doc().first_child( input );

    const platform::input_state press = click_at( center( box ) );   // input は end_frame() まで生かしておく
    gui.begin_frame( press, 0.016f );
    CHECK( gui.took_press() );   // ゲームの UI はフォーカスを外す
    body();
    gui.end_frame( viewport, 1.0f );

    platform::input_state typing;
    typing.text_events.push_back( { .type = platform::text_event::kind::text, .text = "あ" } );
    gui.begin_frame( typing, 0.016f );
    CHECK( gui.wants_keyboard() );   // ゲームの UI に文字を渡さない
    CHECK_FALSE( gui.took_press() );
    body();
    gui.end_frame( viewport, 1.0f );
    CHECK( memo == "あ" );
    CHECK( gui.wants_text_input() );

    const platform::input_state outside = click_at( glm::vec2( 900.0f, 700.0f ) );   // 外を押す
    gui.begin_frame( outside, 0.016f );
    CHECK_FALSE( gui.took_press() );
    CHECK_FALSE( gui.wants_keyboard() );
    body();
    gui.end_frame( viewport, 1.0f );
}

TEST_CASE_FIXTURE( fixture, "グラフの目盛り: 範囲の中の値だけ横の点線で描き、値は呼んだ時点でコピーする" )
{
    std::vector<float> values{ 1.0f, 2.0f, 3.0f };
    std::vector<float> guides{ 10.0f, 20.0f, 50.0f };   // 50 は範囲の外
    frame( [ & ] {
        gui.begin_window( "w", { .size = glm::vec2( 300.0f, 0.0f ) } );
        gui.plot_lines( "線", values, { .min = 0.0f, .max = 40.0f, .guides = guides } );
        gui.end_window();
    } );
    guides.assign( 3, 30.0f );   // コピーしたので変えても描くものは変わらない
    draw_list list;
    gui.paint( list );
    std::size_t dashed = 0;
    for( const auto& p : list.primitives() )
    {
        dashed += p.kind == shader::ui_kind_line && p.radii.w > 0.0f;
    }
    CHECK( dashed == 2 );
}

TEST_CASE_FIXTURE( fixture, "ウィンドウの右下の角では斜めの大きさ変更のカーソル、題名の帯では移動のカーソル" )
{
    node w;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 100.0f ), .size = glm::vec2( 200.0f, 120.0f ) } );
        w = gui.last_node();
        gui.end_window();
    };
    frame( body );
    frame( at( center( children( w ).back() ) ), body );
    CHECK( gui.cursor() == platform::cursor_shape::resize_diagonal );
    frame( at( center( gui.doc().first_child( w ) ) + glm::vec2( 30.0f, 0.0f ) ), body );
    CHECK( gui.cursor() == platform::cursor_shape::move );

    style_sheet sheet;
    CHECK( parse_style_sheet( ".a { cursor: nwse-resize; } .b { cursor: nesw-resize; }", sheet, "cursor.nss" ).errors == 0 );
}

TEST_CASE_FIXTURE( fixture, "右クリックのメニュー: 直前のウィジェットで開き、選んだフレームに menu_item が true。開いている間はほかのウィジェットに入力を渡さない" )
{
    int resets = 0;
    int clicks = 0;
    bool paused = false;
    bool linear = false;
    node button;
    const auto body = [ & ] {
        if( gui.begin_window( "グラフ", { .position = glm::vec2( 10.0f ), .size = glm::vec2( 300.0f, 0.0f ) } ) )
        {
            if( gui.button( "押す" ) )
            {
                ++clicks;
            }
            button = gui.last_node();
            if( gui.begin_context_menu() )
            {
                if( gui.menu_item( "リセット", "Ctrl+R" ) )
                {
                    ++resets;
                }
                gui.menu_item( "一時停止", paused );
                gui.menu_separator();
                if( gui.begin_menu( "目盛り" ) )
                {
                    gui.menu_item( "対数", linear );
                    gui.end_menu();
                }
                gui.end_context_menu();
            }
        }
        gui.end_window();
    };
    frame( body );
    frame( body );
    const glm::vec2 at_button = center( button );

    platform::input_state right = at( at_button );
    right.pointer_events.push_back( { platform::mouse_button::right, true, at_button } );
    right.pointer_events.push_back( { platform::mouse_button::right, false, at_button } );
    frame( right, body );
    REQUIRE( gui.context_menu_open() );
    CHECK( gui.wants_pointer() );
    CHECK( gui.wants_keyboard() );
    context_menu& menu = gui.menu();
    REQUIRE( menu.depth() == 1 );
    CHECK( menu.doc().bounds( menu.panel( 0 ) ).min == at_button );
    CHECK( gui.id_conflicts() == 0 );
    const auto row_center = [ & ]( std::size_t level, std::size_t index ) {
        const rect r = menu.doc().bounds( menu.row( level, index ) );
        return ( r.min + r.max ) * 0.5f;
    };

    // 一時停止を選ぶ(選んだフレームに反転する)
    const glm::vec2 pause = row_center( 0, 1 );
    frame( at( pause ), body );
    frame( click_at( pause ), body );
    CHECK( paused );
    CHECK_FALSE( gui.context_menu_open() );
    CHECK( clicks == 0 );

    // 子のメニュー: 押して開き、中の項目を選ぶ
    frame( right, body );
    REQUIRE( gui.context_menu_open() );
    frame( click_at( row_center( 0, 3 ) ), body );
    REQUIRE( gui.menu().depth() == 2 );
    frame( click_at( row_center( 1, 0 ) ), body );
    CHECK( linear );
    CHECK_FALSE( gui.context_menu_open() );

    // 外(ボタンの上)を押すと閉じて、ボタンも押される
    frame( right, body );
    REQUIRE( gui.context_menu_open() );
    const glm::vec2 corner = gui.doc().bounds( button ).min + glm::vec2( 1.0f );   // メニューは真ん中から右下に出ている
    CHECK_FALSE( menu.contains( corner ) );
    frame( click_at( corner ), body );
    CHECK_FALSE( gui.context_menu_open() );
    CHECK( clicks == 1 );

    // キーで選ぶ: Enter はほかのウィジェットに渡さない
    frame( right, body );
    platform::input_state enter;
    enter.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::down } );
    enter.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::enter } );
    frame( enter, body );
    CHECK( resets == 1 );
    CHECK_FALSE( gui.context_menu_open() );

    // 所有者が呼ばれなくなったら閉じる
    frame( right, body );
    REQUIRE( gui.context_menu_open() );
    frame( [] {} );
    CHECK_FALSE( gui.context_menu_open() );
    CHECK_FALSE( menu.doc().alive( menu.layer() ) );
}

TEST_CASE_FIXTURE( fixture, "drag_float / drag_int: 押して横に動かした分だけ増減し、Ctrl+クリックで数値を入力する" )
{
    float value = 1.0f;
    int count = 10;
    node drag_f, drag_i;
    bool changed = false;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 0.0f ), .size = glm::vec2( 400.0f, 0.0f ) } );
        changed = gui.drag_float( "値", value, 0.5f );
        drag_f = gui.last_node();
        gui.drag_int( "数", count, 0.1f );
        drag_i = gui.last_node();
        gui.end_window();
    };
    frame( body );
    const glm::vec2 f = center( gui.doc().first_child( drag_f ) );
    frame( press_at( f ), body );
    CHECK_FALSE( changed );   // 押しただけでは変えない
    frame( held_at( f + glm::vec2( 10.0f, 0.0f ) ), body );
    CHECK( changed );
    CHECK( value == doctest::Approx( 6.0f ) );   // 1 + 10 × 0.5
    frame( held_at( f + glm::vec2( 4.0f, 30.0f ) ), body );   // 縦の動きは使わない
    CHECK( value == doctest::Approx( 3.0f ) );
    frame( release_at( f ), body );

    // 整数は端数をためて、整数になった分だけ動かす
    const glm::vec2 i = center( gui.doc().first_child( drag_i ) );
    frame( press_at( i ), body );
    frame( held_at( i + glm::vec2( 6.0f, 0.0f ) ), body );   // 0.6
    CHECK( count == 10 );
    frame( held_at( i + glm::vec2( 12.0f, 0.0f ) ), body );   // 1.2
    CHECK( count == 11 );
    frame( held_at( i + glm::vec2( -13.0f, 0.0f ) ), body );   // -2.5 動いて、端数と合わせて -2.3
    CHECK( count == 9 );
    frame( release_at( i ), body );

    // Ctrl+クリックで入力(範囲は無い)
    platform::input_state ctrl = click_at( f );
    ctrl.keys_down.set( static_cast<u8>( key::control ) );
    frame( ctrl, body );
    CHECK( gui.wants_keyboard() );
    platform::input_state typing;
    typing.text_events.push_back( { .type = platform::text_event::kind::text, .text = "-1234.5" } );
    typing.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::enter } );
    frame( typing, body );
    CHECK( value == doctest::Approx( -1234.5f ) );
}

TEST_CASE_FIXTURE( fixture, "木の項目: マークで開閉し、名前のクリックは clicked。開いている間だけ子が字下げして並ぶ" )
{
    tree_node_result parent{}, leaf{};
    node parent_node, child_text;
    bool selected = false;
    const auto body = [ & ] {
        gui.begin_window( "w", { .position = glm::vec2( 0.0f ), .size = glm::vec2( 300.0f, 0.0f ) } );
        parent = gui.begin_tree_node( "親", { .selected = selected } );
        parent_node = gui.last_node();
        if( parent.open )
        {
            gui.text( "子" );
            child_text = gui.last_node();
            leaf = gui.begin_tree_node( "葉", { .leaf = true } );
            CHECK_FALSE( leaf.open );
            gui.end_tree_node();
        }
        gui.end_window();
    };
    frame( body );
    CHECK_FALSE( parent.open );
    const node row = gui.doc().first_child( parent_node );
    const node arrow = gui.doc().first_child( row );

    frame( click_at( center( row ) + glm::vec2( 60.0f, 0.0f ) ), body );   // 名前の辺り
    CHECK( parent.clicked );
    CHECK_FALSE( parent.open );
    selected = true;
    frame( body );
    CHECK( ( gui.doc().state( row ) & state_bit::selected ) != 0 );

    frame( click_at( center( arrow ) ), body );   // マークは開閉だけ
    CHECK_FALSE( parent.clicked );
    frame( body );
    REQUIRE( parent.open );
    CHECK( gui.doc().has_class( gui.doc().parent( child_text ), "tree-children" ) );
    CHECK( gui.doc().bounds( child_text ).min.x > gui.doc().bounds( row ).min.x );   // 字下げ

    frame( click_at( center( arrow ) ), body );
    frame( body );
    CHECK_FALSE( parent.open );
    CHECK_FALSE( gui.doc().alive( child_text ) );   // 書かなかった子は消える
}

TEST_CASE_FIXTURE( fixture, "push_font: 置いたウィジェットの字の要素を系統にし、変わったときだけ書き換える" )
{
    std::string family = "title";
    const auto body = [ & ] {
        if( gui.begin_window( "ウィンドウ" ) )
        {
            gui.push_font( family );
            gui.text( "a" );
            gui.pop_font();
            gui.text( "b" );
        }
        gui.end_window();
    };
    // 文字が text の要素の系統
    const auto family_of = [ & ]( std::string_view label ) {
        std::string found = "(無い)";
        const std::function<void( node )> visit = [ & ]( node n ) {
            if( const text_content* c = gui.doc().text_settings( n ); c && gui.doc().text( n ) == label )
            {
                found = c->family;
            }
            for( node child = gui.doc().first_child( n ); child; child = gui.doc().next_sibling( child ) )
            {
                visit( child );
            }
        };
        visit( gui.doc().root() );
        return found;
    };
    frame( body );
    CHECK( family_of( "a" ) == "title" );
    CHECK( family_of( "b" ).empty() );
    CHECK( family_of( "ウィンドウ" ).empty() );

    family = "other";
    frame( body );
    CHECK( family_of( "a" ) == "other" );
    CHECK( family_of( "b" ).empty() );
}
