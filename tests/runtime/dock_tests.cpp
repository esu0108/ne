// ドッキング(ne/ui/dock.h): 配置の木の操作(分ける・タブ・外して畳む・戻す所)、保存と読み込み、
// dock_space のタブの選択・× で閉じる・境界線・タブをドラッグして落とす先。フォントを読まないのでタブの文字の幅は 0。

#include "ne/ui/dock.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    using strings = std::vector<std::string>;
    constexpr glm::vec2 viewport( 1000.0f, 600.0f );

    // 左にヒエラルキー、真ん中にシーンとゲーム、右にインスペクタ、下にコンソール
    dock_layout editor_like()
    {
        dock_layout l;
        l.dock( "scene", dock_layout::none, dock_side::center );
        l.dock( "game", l.group_of( "scene" ), dock_side::center );
        l.dock( "console", l.group_of( "scene" ), dock_side::bottom, 0.3f );
        l.dock( "hierarchy", dock_layout::none, dock_side::left, 0.2f );
        l.dock( "inspector", dock_layout::none, dock_side::right, 0.25f );
        return l;
    }
}

TEST_CASE( "dock_layout: 分けて入れる・タブとして足す・木の順" )
{
    dock_layout l;
    CHECK( l.empty() );
    CHECK( l.save().empty() );
    l = editor_like();
    CHECK( l.panels() == strings{ "hierarchy", "scene", "game", "console", "inspector" } );
    CHECK( l.groups().size() == 4 );
    CHECK( l.group_of( "scene" ) == l.group_of( "game" ) );
    CHECK( l.is_active( "game" ) );   // タブとして足すと選ぶ
    CHECK_FALSE( l.is_active( "scene" ) );
    CHECK( l.save() == "(split h 0.7500 (split h 0.2000 (tabs 0 hierarchy) (split v 0.7000 (tabs 1 scene game) (tabs 0 console))) (tabs 0 inspector))" );
    CHECK_FALSE( l.dock( "Bad Name", dock_layout::none, dock_side::left ) );
    CHECK_FALSE( l.contains( "Bad Name" ) );
}

TEST_CASE( "dock_layout: 外すと空の集まりの分割を畳み、戻す所を返す。戻すと同じ形になる" )
{
    dock_layout l = editor_like();
    const std::string before = l.save();
    const auto back = l.remove( "inspector" );
    REQUIRE( back );
    CHECK( back->side == dock_side::right );
    CHECK( back->share == doctest::Approx( 0.25f ) );
    CHECK( back->neighbor == "hierarchy" );
    CHECK( back->depth == 1 );   // ヒエラルキーの集まりの 1 段上(隣にあった部分木)
    CHECK( l.save() == "(split h 0.2000 (tabs 0 hierarchy) (split v 0.7000 (tabs 1 scene game) (tabs 0 console)))" );
    CHECK( l.beside( *back ) == l.root() );   // 隣はルートの全体だった
    REQUIRE( l.dock( "inspector", l.beside( *back ), back->side, back->share ) );
    CHECK( l.save() == before );

    // 同じ集まりに残りがあれば、そこにタブとして戻す
    const auto tab_back = l.remove( "game" );
    REQUIRE( tab_back );
    CHECK( tab_back->side == dock_side::center );
    CHECK( tab_back->neighbor == "scene" );
    CHECK( l.is_active( "scene" ) );

    // 下の集まりを外すと、上の集まりの下に戻す所
    const auto below = l.remove( "console" );
    REQUIRE( below );
    CHECK( below->side == dock_side::bottom );
    CHECK( below->neighbor == "scene" );
    CHECK( below->share == doctest::Approx( 0.3f ) );

    // 最後の 1 つを外すと空
    for( const std::string& p : l.panels() )
    {
        l.remove( p );
    }
    CHECK( l.empty() );
    CHECK_FALSE( l.remove( "scene" ) );
}

TEST_CASE( "dock_layout: 動かす・並べ替え・自分だけの集まりの端は何もしない" )
{
    dock_layout l = editor_like();
    // ゲームを右のインスペクタの上へ
    REQUIRE( l.dock( "game", l.group_of( "inspector" ), dock_side::top ) );
    CHECK( l.group_of( "game" ) != l.group_of( "scene" ) );
    CHECK( l.panels() == strings{ "hierarchy", "scene", "console", "game", "inspector" } );
    // タブとして戻し、先頭へ並べ替える
    REQUIRE( l.insert_tab( "game", l.group_of( "scene" ), 1 ) );
    CHECK( l.at( l.group_of( "scene" ) ).panels == strings{ "scene", "game" } );
    REQUIRE( l.insert_tab( "game", l.group_of( "scene" ), 0 ) );
    CHECK( l.at( l.group_of( "scene" ) ).panels == strings{ "game", "scene" } );
    CHECK( l.is_active( "game" ) );
    // 自分だけの集まりの端: 変わらない
    const std::string before = l.save();
    CHECK( l.dock( "inspector", l.group_of( "inspector" ), dock_side::left ) );
    CHECK( l.save() == before );
    // 割合は 0.05〜0.95
    const dock_layout::node_id split = l.root();
    l.set_ratio( split, 2.0f );
    CHECK( l.at( split ).ratio == doctest::Approx( dock_layout::max_ratio ) );
}

TEST_CASE( "dock_layout: 保存して読み戻せる。壊れたものは読まない" )
{
    const dock_layout l = editor_like();
    const auto loaded = dock_layout::load( l.save() );
    REQUIRE( loaded );
    CHECK( loaded.value() == l );
    CHECK( loaded.value().is_active( "game" ) );
    CHECK( dock_layout::load( "" ).value().empty() );
    CHECK( dock_layout::load( "  (tabs 5 a b)  " ).value().is_active( "b" ) );   // 番号は収める
    CHECK_FALSE( dock_layout::load( "(tabs 0 a a)" ) );                       // 重なり
    CHECK_FALSE( dock_layout::load( "(tabs 0)" ) );
    CHECK_FALSE( dock_layout::load( "(split h 0.5 (tabs 0 a))" ) );
    CHECK_FALSE( dock_layout::load( "(split x 0.5 (tabs 0 a) (tabs 0 b))" ) );
    CHECK_FALSE( dock_layout::load( "(tabs 0 a) junk" ) );
    CHECK_FALSE( dock_layout::load( "(tabs 0 A)" ) );
}

namespace
{
    struct dock_fixture
    {
        dock_fixture()
        {
            for( const char* id : { "scene", "game", "console", "hierarchy", "inspector" } )
            {
                dock.add_panel( id, id );
            }
            dock.set_layout( editor_like() );
            frame();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            ui.process( input, {}, 0.016f );
            dock.process();
            doc.update( viewport, 1.0f );
        }

        glm::vec2 center_of( node n ) const
        {
            const rect r = doc.bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }

        // タブの左の端の近く(字の幅が 0 なので、真ん中は × の上になる)
        glm::vec2 tab_point( std::string_view panel ) const
        {
            const rect r = doc.bounds( dock.tab( panel ) );
            return glm::vec2( r.min.x + 4.0f, ( r.min.y + r.max.y ) * 0.5f );
        }

        text_system text;
        document doc{ text };
        interaction ui{ doc };
        dock_space dock{ doc, ui, doc.root() };
    };
}

TEST_CASE_FIXTURE( dock_fixture, "dock_space: 配置のとおりに並べ、選んでいるタブの中身だけを見せる" )
{
    const rect whole = doc.bounds( dock.root() );
    CHECK( whole.width() == doctest::Approx( 1000.0f ) );
    CHECK( dock.visible( "game" ) );
    CHECK_FALSE( dock.visible( "scene" ) );
    CHECK( dock.content_bounds( "scene" ).empty() );
    const rect hierarchy = dock.content_bounds( "hierarchy" );
    const rect inspector = dock.content_bounds( "inspector" );
    const rect game = dock.content_bounds( "game" );
    const rect console = dock.content_bounds( "console" );
    CHECK( hierarchy.min.x == doctest::Approx( 0.0f ) );
    CHECK( hierarchy.max.x < game.min.x );
    CHECK( game.max.x < inspector.min.x );
    CHECK( inspector.max.x == doctest::Approx( 1000.0f ) );
    CHECK( game.max.y < console.min.y );
    CHECK( console.max.y == doctest::Approx( 600.0f ) );
    CHECK( inspector.width() == doctest::Approx( ( 1000.0f - 5.0f ) * 0.25f ).epsilon( 0.02 ) );
    CHECK( dock.panel_at( center_of( dock.content( "game" ) ) ) == "game" );
    CHECK( dock.panel_at( center_of( dock.tab( "game" ) ) ).empty() );   // タブの列は中身ではない
}

TEST_CASE_FIXTURE( dock_fixture, "dock_space: タブを押すと選び、× で閉じて、show() で前の場所に戻す" )
{
    frame( click_at( tab_point( "scene" ) ) );
    CHECK( dock.changed() );
    frame();
    CHECK( dock.visible( "scene" ) );
    CHECK_FALSE( dock.visible( "game" ) );

    const node close_box = doc.next_sibling( doc.first_child( dock.tab( "inspector" ) ) );
    frame( click_at( center_of( close_box ) ) );
    CHECK( dock.changed() );
    frame();
    CHECK_FALSE( dock.shown( "inspector" ) );
    CHECK( dock.content_bounds( "scene" ).max.x == doctest::Approx( 1000.0f ) );   // 右の集まりを畳んだ
    dock.show( "inspector" );
    frame();
    CHECK( dock.shown( "inspector" ) );
    CHECK( dock.content_bounds( "inspector" ).max.x == doctest::Approx( 1000.0f ) );
}

TEST_CASE_FIXTURE( dock_fixture, "dock_space: 境界線をドラッグすると割合が変わり、最小の大きさで止まる" )
{
    const node bar = dock.splitter( dock.layout().root() );   // ゲームとインスペクタの間
    REQUIRE( bar );
    const glm::vec2 start = center_of( bar );
    const float before = dock.content_bounds( "inspector" ).width();
    frame( press_at( start ) );
    frame( held_at( start + glm::vec2( 10.0f, 0.0f ) ) );
    frame( held_at( start + glm::vec2( -90.0f, 0.0f ) ) );
    CHECK( dock.changed() );
    frame( release_at( start + glm::vec2( -90.0f, 0.0f ) ) );
    CHECK( dock.content_bounds( "inspector" ).width() == doctest::Approx( before + 90.0f ).epsilon( 0.02 ) );

    frame( press_at( center_of( bar ) ) );
    frame( held_at( center_of( bar ) + glm::vec2( 10.0f, 0.0f ) ) );
    frame( held_at( glm::vec2( 999.0f, 300.0f ) ) );
    frame( release_at( glm::vec2( 999.0f, 300.0f ) ) );
    CHECK( dock.content_bounds( "inspector" ).width() == doctest::Approx( 80.0f ).epsilon( 0.05 ) );   // min_size
}

TEST_CASE_FIXTURE( dock_fixture, "dock_space: タブをドラッグして、端に分ける・ほかの集まりのタブにする・全体の端・Esc でやめる" )
{
    const auto drag = [ & ]( std::string_view panel, glm::vec2 to, bool release = true ) {
        const glm::vec2 from = tab_point( panel );
        frame( press_at( from ) );
        frame( held_at( from + glm::vec2( 12.0f, 0.0f ) ) );
        frame( held_at( to ) );
        CHECK( dock.dragging_tab() );
        if( release )
        {
            frame( release_at( to ) );
            frame();
        }
    };

    // コンソールのタブをインスペクタの中身の下の端へ: インスペクタの集まりを上下に分ける
    const rect inspector = dock.content_bounds( "inspector" );
    drag( "console", glm::vec2( ( inspector.min.x + inspector.max.x ) * 0.5f, inspector.max.y - 40.0f ), false );
    CHECK( doc.displayed( dock.preview() ) );
    frame( release_at( glm::vec2( ( inspector.min.x + inspector.max.x ) * 0.5f, inspector.max.y - 40.0f ) ) );
    frame();
    CHECK_FALSE( doc.displayed( dock.preview() ) );
    CHECK( dock.content_bounds( "console" ).min.x == doctest::Approx( dock.content_bounds( "inspector" ).min.x ) );
    CHECK( dock.content_bounds( "console" ).min.y > dock.content_bounds( "inspector" ).max.y );

    // ヒエラルキーをゲームの真ん中へ: タブになる
    drag( "hierarchy", center_of( dock.content( "game" ) ) );
    CHECK( dock.layout().group_of( "hierarchy" ) == dock.layout().group_of( "scene" ) );
    CHECK( dock.visible( "hierarchy" ) );

    // シーンを全体の下の端へ
    drag( "scene", glm::vec2( 500.0f, 595.0f ) );
    CHECK( dock.content_bounds( "scene" ).max.y == doctest::Approx( 600.0f ) );
    CHECK( dock.content_bounds( "scene" ).min.x == doctest::Approx( 0.0f ) );
    CHECK( dock.content_bounds( "scene" ).max.x == doctest::Approx( 1000.0f ) );

    // Esc でやめると変わらない
    const std::string before = dock.layout().save();
    drag( "game", center_of( dock.content( "inspector" ) ), false );
    platform::input_state escape = held_at( center_of( dock.content( "inspector" ) ) );
    escape.keys_pressed.set( static_cast<u8>( platform::key::escape ) );
    frame( escape );
    CHECK_FALSE( dock.dragging_tab() );
    frame( release_at( center_of( dock.content( "inspector" ) ) ) );
    CHECK( dock.layout().save() == before );
}
