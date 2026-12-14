// エディタの再生(engine/src/editor/play_session.h): 再生と停止でシーンを戻し、選択を戻す。一時停止、update() の false、ゲームのビュー

#include "editor/play_session.h"
#include "ne/render/render_feature.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <doctest/doctest.h>

#include <memory>

using namespace ne;

namespace
{
    // プレイする中身の見本: 始めると箱を探し、update() のたびに右へ動かし、弾を作る。stop_after 回目の update() で false
    struct game_log
    {
        int started = 0;
        int updates = 0;
        int late_updates = 0;
        int destroyed = 0;
        int stop_after = -1;
        float last_time = -1.0f;
    };

    class sample_game final : public app::application
    {
    public:
        sample_game( entt::registry& registry, game_log& log ) : m_registry( registry ), m_log( log ), m_box( scene::find_by_name( registry, "箱" ) )
        {
            ++m_log.started;
        }
        ~sample_game() override { ++m_log.destroyed; }

        bool update( app::frame_context& frame ) override
        {
            ++m_log.updates;
            m_log.last_time = frame.time;
            m_registry.patch<scene::transform>( m_box, []( scene::transform& t ) { t.position.x += 1.0f; } );
            const entt::entity bullet = m_registry.create();
            m_registry.emplace<scene::entity_name>( bullet, "弾" );
            m_registry.emplace<scene::transform>( bullet );
            frame.packet.background = { 1.0f, 0.0f, 0.0f, 1.0f };
            return m_log.updates != m_log.stop_after;
        }
        void late_update( app::frame_context& ) override { ++m_log.late_updates; }

    private:
        entt::registry& m_registry;
        game_log& m_log;
        entt::entity m_box;
    };

    struct play_fixture
    {
        play_fixture()
        {
            scene::register_components( components );
            parent = registry.create();
            registry.emplace<scene::entity_name>( parent, "親" );
            registry.emplace<scene::transform>( parent, scene::transform{ .position = glm::vec3( 0, 1, 0 ) } );
            box = registry.create();
            registry.emplace<scene::entity_name>( box, "箱" );
            registry.emplace<scene::transform>( box );
            scene::set_parent( registry, box, parent, false );
        }

        // 1 フレーム分の update() と late_update()
        void frame( float delta = 0.5f )
        {
            app::frame_context context{ .delta_time = delta, .input = input, .focus = focus, .packet = packet };
            session.update( context );
            session.late_update( context );
        }

        scene::component_registry components;
        entt::registry registry;
        entt::entity parent = entt::null;
        entt::entity box = entt::null;
        editor::selection selected;
        game_log log;
        platform::input_state input;
        app::input_focus focus;
        app::frame_packet packet;
        editor::play_session session{ registry, components, [ this ]() -> result<std::unique_ptr<app::application>> {
                                          return std::unique_ptr<app::application>( std::make_unique<sample_game>( registry, log ) );
                                      } };
    };
}

TEST_CASE_FIXTURE( play_fixture, "play_session: 再生で中身を作って update() を呼び、停止でシーン(位置・名前・親子)と選択を戻す" )
{
    selected.select( box );
    REQUIRE( session.can_play() );
    REQUIRE( session.play( selected ) );
    CHECK( session.state() == editor::play_state::playing );
    CHECK( log.started == 1 );
    frame();
    frame();
    CHECK( log.updates == 2 );
    CHECK( log.late_updates == 2 );
    CHECK( log.last_time == doctest::Approx( 1.0f ) );   // 再生してからの時間
    CHECK( registry.get<scene::transform>( box ).position.x == doctest::Approx( 2.0f ) );
    CHECK( registry.view<scene::entity_name>().size() == 4 );   // 弾が 2 つ

    session.stop( selected );
    CHECK( session.state() == editor::play_state::editing );
    CHECK( log.destroyed == 1 );
    CHECK( registry.view<scene::entity_name>().size() == 2 );   // 弾は消え、親と箱だけ
    const entt::entity restored_box = scene::find_by_name( registry, "箱" );
    const entt::entity restored_parent = scene::find_by_name( registry, "親" );
    REQUIRE( ( restored_box != entt::null ) );
    CHECK( registry.get<scene::transform>( restored_box ).position.x == doctest::Approx( 0.0f ) );
    CHECK( ( scene::parent_of( registry, restored_box ) == restored_parent ) );
    CHECK( ( selected.entity() == restored_box ) );   // 選んでいたものを選び直す

    REQUIRE( session.play( selected ) );   // もう一度プレイできる
    CHECK( log.started == 2 );
    frame();
    CHECK( log.last_time == doctest::Approx( 0.5f ) );
    session.stop( selected );
}

TEST_CASE_FIXTURE( play_fixture, "play_session: 一時停止の間は update() を呼ばず時間を止める。update() が false なら停止を頼む" )
{
    REQUIRE( session.play( selected ) );
    frame();
    session.set_paused( true );
    CHECK( session.state() == editor::play_state::paused );
    CHECK( session.playing() );
    CHECK_FALSE( session.running() );
    frame();
    frame();
    CHECK( log.updates == 1 );
    CHECK( session.time() == doctest::Approx( 0.5f ) );
    session.set_paused( false );
    log.stop_after = 2;
    frame();
    CHECK( session.stop_requested() );
    CHECK( log.late_updates == 1 );   // 止める中身の late_update() は呼ばない
    session.stop( selected );
    CHECK_FALSE( session.stop_requested() );
    CHECK( selected.empty() );   // 選んでいなかった
}

TEST_CASE( "play_session: start が無ければ再生できない。作れなければシーンはそのまま" )
{
    scene::component_registry components;
    scene::register_components( components );
    entt::registry registry;
    editor::selection selected;
    editor::play_session none( registry, components, {} );
    CHECK_FALSE( none.can_play() );
    CHECK_FALSE( none.play( selected ) );
    CHECK( none.state() == editor::play_state::editing );

    const entt::entity e = registry.create();
    registry.emplace<scene::entity_name>( e, "残る" );
    editor::play_session failing( registry, components, []() -> result<std::unique_ptr<app::application>> { return make_error( "箱がありません" ); } );
    const auto played = failing.play( selected );
    REQUIRE_FALSE( played );
    CHECK( played.error().message == "箱がありません" );
    CHECK( failing.state() == editor::play_state::editing );
    CHECK( registry.valid( e ) );
}

TEST_CASE( "game_view: ゲームのパケットのカメラ・背景・パラメータをコピー、LOD の段は残さない" )
{
    app::frame_packet packet;
    packet.view = glm::mat4( 2.0f );
    packet.lens.vertical_fov = 1.0f;
    packet.background = { 0.1f, 0.2f, 0.3f, 1.0f };
    packet.parameters.set( render::lod_settings{ .pixel_error = 3.0f } );
    const app::offscreen_view view = editor::game_view( packet, 1, render::render_target{ .width = 64, .height = 32 } );
    CHECK( view.pipeline == 1 );
    CHECK( view.target.width == 64 );
    CHECK( view.view == glm::mat4( 2.0f ) );
    CHECK( view.lens.vertical_fov == 1.0f );
    CHECK( view.background[ 2 ] == 0.3f );
    CHECK( view.parameters.get<render::lod_settings>().pixel_error == 3.0f );
    CHECK_FALSE( view.parameters.get<render::lod_settings>().keep_state );
    CHECK( packet.parameters.get<render::lod_settings>().keep_state );   // 一時停止の間も使えるよう、元は変えない
}
