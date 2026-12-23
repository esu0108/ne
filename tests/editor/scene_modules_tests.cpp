// エディタのシーンと runtime のモジュール: 音源(app::audio_module)を置いたシーンを保存・読み込みし、再生・停止(play_session)と
// シーンを開き直す(scene_document)ときに runtime::clear_scene() でモジュールのシーンの状態(ボイス・nav_world)を消す

#include "editor/audio_preview.h"
#include "editor/play_session.h"
#include "editor/scene_document.h"
#include "support/fake_audio.h"
#include "support/fake_platform.h"
#include "support/test_assets.h"

#include "ne/app/audio_module.h"
#include "ne/app/nav_module.h"
#include "ne/app/runtime.h"
#include "ne/audio/audio_world.h"
#include "ne/audio/components.h"
#include "ne/audio/sound.h"
#include "ne/nav/components.h"
#include "ne/nav/nav_builder.h"
#include "ne/nav/nav_world.h"
#include "ne/render/builtin_features.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    constexpr guid hum{ 0, 21 };

    constexpr std::string_view pipeline_text = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
lighting     lighting     ne.lighting
output       tonemap      ne.tonemap
output       output       ne.output
)";

    void register_test_features( render::feature_registry& registry )
    {
        for( const render::feature_type* type : { &render::builtin::scene_upload, &render::builtin::gbuffer, &render::builtin::lighting,
                                                  &render::builtin::tonemap, &render::builtin::output } )
        {
            registry.add( *type );
        }
    }

    // プレイする中身(何もしない)
    class idle_game final : public app::application
    {
    public:
        bool update( app::frame_context& ) override { return true; }
    };

    // 音のデバイスの用意
    enum class audio_setup
    {
        module_owned,   // app::audio_module が作る
        editor_owned,   // エディタのように外で作って貸す(runtime_desc::audio_output)
        no_output,      // 音の出力のデバイスが無い PC(app::audio_module が作ろうとして失敗する)
    };

    // 鳴っているボイスの数(偽のデバイス)
    u32 playing_on( const audio::audio_device& device )
    {
        const auto voices = test::fake_voices( device );
        return static_cast<u32>( std::ranges::count_if( voices, []( const test::fake_voice& v ) { return v.playing; } ) );
    }

    // 音とナビゲーションのモジュールを足した runtime(フレームは回さず、ステージはテストが回す)
    struct module_fixture
    {
        test::shader_folder shaders{ "ne.instance_reset.cs", "ne.instance_cull.cs", "ne.instance_compact.cs", "ne.output.vs", "ne.output.ps",
                                     "ne.gbuffer.vs", "ne.gbuffer.ps", "ne.gbuffer_depth.vs", "ne.gbuffer_depth_mask.ps", "ne.gbuffer_depth_fade.ps",
                                     "ne.lighting.cs", "ne.tonemap.cs", "ne.deform.cs", "ne.shadow.vs", "ne.shadow_mask.vs", "ne.shadow_mask.ps",
                                     "ne.pick.vs", "ne.pick.ps", "ne.pick_resolve.cs", "ne.compose.ps", "ne.ui.vs", "ne.ui.ps", "ne.ui_backdrop_down.cs", "ne.ui_backdrop_blur.cs" };
        test::asset_folder folder;
        test::temp_folder sources;
        std::unique_ptr<audio::audio_device> speaker;   // editor_owned のとき(runtime より長く生かす)
        std::unique_ptr<app::runtime> rt;
        editor::selection selected;

        module_fixture() : module_fixture( audio_setup::module_owned ) {}

        explicit module_fixture( audio_setup setup )
        {
            test::reset_message_loop();
            folder.add_sound( hum );
            folder.finish();
            app::runtime_desc desc;
            desc.window = { .title = "scene modules test", .width = 320, .height = 180 };
            desc.pipeline = std::string( pipeline_text );
            desc.features = register_test_features;
            desc.modules = { &app::audio_module::type, &app::nav_module::type };
            desc.worker_threads = 2;
            desc.asset_directory = folder.path();
            desc.shader_directory = shaders.path();
            if( setup == audio_setup::editor_owned )
            {
                speaker = audio::audio_device::create_or_null();
                desc.audio_output = speaker.get();
            }
            test::fail_audio_device_create( setup == audio_setup::no_output );
            auto made = app::runtime::create( desc );
            test::fail_audio_device_create( false );
            REQUIRE( made );
            rt = std::move( made ).value();
        }

        ~module_fixture()
        {
            if( rt )
            {
                rt->clear_scene();   // 音源が音の参照を持つ
                rt.reset();
            }
        }

        entt::registry& registry() { return rt->scene().registry(); }
        app::audio_module& audio() { return rt->module<app::audio_module>(); }
        std::function<void()> clear_scene() { return [ this ] { rt->clear_scene(); }; }

        // 音を読み終わるまで、描画スレッドの代わりにモジュールのアセットを最終処理する
        void wait_sounds()
        {
            for( int i = 0; i < 2000 && audio().loading_count() > 0; ++i )
            {
                audio().update_assets();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            audio().update_assets();
        }

        // audio のステージを回す(delta_time が 0 ならエディタの編集中)
        void run_audio( float delta_time ) { rt->schedule().run( scene::frame_stage::audio, scene::frame_info{ .delta_time = delta_time } ); }

        u32 playing_voices() const { return playing_on( rt->module<app::audio_module>().device() ); }

        // 扇風機の音源とリスナー(エディタで置くもの)
        void place_sources()
        {
            entt::registry& reg = registry();
            const entt::entity fan = reg.create();
            reg.emplace<scene::entity_name>( fan, "扇風機" );
            reg.emplace<scene::transform>( fan, scene::transform{ .position = glm::vec3( 1.0f, 0.0f, 0.0f ) } );
            reg.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = audio().sounds().load( hum ), .volume = 0.5f } );
            const entt::entity ears = reg.create();
            reg.emplace<scene::entity_name>( ears, "リスナー" );
            reg.emplace<scene::transform>( ears );
            reg.emplace<audio::audio_listener>( ears );
        }

        static editor::play_session::start_function start()
        {
            return [] { return result<std::unique_ptr<app::application>>( std::make_unique<idle_game>() ); };
        }
    };

    struct editor_audio_fixture : module_fixture
    {
        editor_audio_fixture() : module_fixture( audio_setup::editor_owned ) {}
    };

    struct no_audio_output_fixture : module_fixture
    {
        no_audio_output_fixture() : module_fixture( audio_setup::no_output ) {}
    };
}

TEST_CASE_FIXTURE( module_fixture, "app::audio_module: 音のコンポーネントと音を読む関数を登録し、エディタで置いた音源をシーンのファイルに保存して開き直せる" )
{
    CHECK( rt->components().find( "audio_source" ) != nullptr );
    CHECK( rt->components().find( "audio_listener" ) != nullptr );
    CHECK( rt->components().find( "music_source" ) != nullptr );
    place_sources();

    editor::scene_document document( registry(), rt->components(), sources.path() / "scenes" / "main.nscene", clear_scene() );
    REQUIRE( document.save() );
    registry().destroy( scene::find_by_name( registry(), "扇風機" ) );

    REQUIRE( document.open() );   // シーンを空にして(runtime::clear_scene())、ファイルから作る
    const entt::entity fan = scene::find_by_name( registry(), "扇風機" );
    REQUIRE( ( fan != entt::null ) );
    const audio::audio_source* source = registry().try_get<audio::audio_source>( fan );
    REQUIRE( source != nullptr );
    CHECK( source->sound.id() == hum );   // モジュールの音の置き場から読んだ
    CHECK( source->volume == doctest::Approx( 0.5f ) );
    CHECK( registry().view<audio::audio_listener>().size() == 1 );
    wait_sounds();
    CHECK( source->sound.ready() );
}

TEST_CASE_FIXTURE( module_fixture, "app::audio_module: 編集中は鳴らさず、再生すると鳴り、停止(runtime::clear_scene())でボイスを止める" )
{
    place_sources();
    wait_sounds();
    run_audio( 0.0f );   // 編集中(時間が止まっている)
    CHECK( playing_voices() == 0 );

    editor::play_session session( registry(), rt->components(), start(), clear_scene() );
    REQUIRE( session.play( selected ) );
    run_audio( 1.0f / 60.0f );
    CHECK( playing_voices() == 1 );
    CHECK( audio().world().playing_count() == 1 );

    session.stop( selected );   // シーンを戻す。ボイスは止まって片付いている
    CHECK( playing_voices() == 0 );
    CHECK( audio().world().playing_count() == 0 );
    REQUIRE( ( scene::find_by_name( registry(), "扇風機" ) != entt::null ) );
    run_audio( 0.0f );   // 戻った音源は、編集中は鳴らない
    CHECK( playing_voices() == 0 );

    REQUIRE( session.play( selected ) );   // 同じ経路でもう一度プレイできる
    run_audio( 1.0f / 60.0f );
    CHECK( playing_voices() == 1 );
    session.stop( selected );
    CHECK( playing_voices() == 0 );
}

TEST_CASE_FIXTURE( no_audio_output_fixture, "app::audio_module: 音の出力のデバイスが無くても作れ(何も鳴らさないデバイス)、音源のあるシーンを再生・停止できる" )
{
    audio::audio_device& device = audio().device();
    CHECK( device.output_sample_rate() == 0 );   // null のデバイス(統計は 0)
    place_sources();
    wait_sounds();

    editor::play_session session( registry(), rt->components(), start(), clear_scene() );
    REQUIRE( session.play( selected ) );
    run_audio( 1.0f / 60.0f );
    run_audio( 1.0f / 60.0f );
    CHECK( device.active_voices() == 0 );
    CHECK_FALSE( audio().world().play_one_shot( audio().sounds().load( hum ), {} ) );   // ボイスを作れないので鳴らさない
    session.stop( selected );
    CHECK( audio().world().playing_count() == 0 );
    REQUIRE( session.play( selected ) );   // もう一度プレイできる
    run_audio( 1.0f / 60.0f );
    session.stop( selected );
}

TEST_CASE_FIXTURE( editor_audio_fixture, "エディタ: 1 つの音のデバイスを試聴とプレイするシーンの app::audio_module で分け合い、停止で止めるのはゲームのボイスだけ" )
{
    CHECK( &audio().device() == speaker.get() );   // 外のデバイスを使う(自分で作らない)
    editor::audio_preview preview( *speaker );
    const std::vector<i16> samples( 4800, i16( 100 ) );
    const audio::sound_asset tone = preview.make( 48000, 1, samples, 0, 4800 );
    const int tab = 0;   // 試聴を鳴らした側
    REQUIRE( preview.play( &tab, tone, 0, true ) );

    place_sources();
    wait_sounds();
    editor::play_session session( registry(), rt->components(), start(), clear_scene() );
    REQUIRE( session.play( selected ) );
    run_audio( 1.0f / 60.0f );
    CHECK( playing_on( *speaker ) == 2 );   // 試聴とゲームのボイスが同じデバイスで鳴る

    session.stop( selected );   // ゲームのボイスだけ止まる
    CHECK( audio().world().playing_count() == 0 );
    CHECK( playing_on( *speaker ) == 1 );
    CHECK( preview.playing( &tab ) );

    REQUIRE( session.play( selected ) );
    run_audio( 1.0f / 60.0f );
    CHECK( playing_on( *speaker ) == 2 );
    rt->clear_scene();
    rt.reset();   // runtime(audio_module)を壊しても、試聴のボイスはそのまま
    CHECK( playing_on( *speaker ) == 1 );
    CHECK( preview.playing( &tab ) );
    preview.update();
    CHECK( preview.playing( &tab ) );
    preview.stop( &tab );
    preview.update();
    CHECK( test::fake_voices( *speaker ).empty() );
}

TEST_CASE_FIXTURE( module_fixture, "app::nav_module: 再生を止める(runtime::clear_scene())と nav_world の NavMesh・障害物の穴・群衆を消す" )
{
    nav::build_input input;
    input.vertices = { { -10.0f, 0.0f, -10.0f }, { 10.0f, 0.0f, -10.0f }, { 10.0f, 0.0f, 10.0f }, { -10.0f, 0.0f, 10.0f } };
    input.indices = { 0, 2, 1, 0, 3, 2 };
    nav::build_settings settings;
    settings.tile_size = 32;
    settings.dynamic_obstacles = true;
    auto baked = nav::build_nav_mesh( input, {}, settings );
    REQUIRE( baked );

    editor::play_session session( registry(), rt->components(), start(), clear_scene() );
    REQUIRE( session.play( selected ) );
    entt::registry& reg = registry();
    const entt::entity box = reg.create();
    reg.emplace<scene::transform>( box, scene::transform{ .position = glm::vec3( 0.0f, 1.0f, 0.0f ) } );
    reg.emplace<nav::nav_obstacle>( box, nav::nav_obstacle{ .shape = nav::obstacle_box_shape{ .half_extents = { 0.5f, 1.0f, 2.0f } }, .carve_delay = 0.0f } );
    const entt::entity walker = reg.create();
    reg.emplace<scene::transform>( walker, scene::transform{ .position = glm::vec3( -5.0f, 0.0f, 0.0f ) } );
    reg.emplace<nav::nav_agent>( walker );
    nav::nav_world& world = rt->module<app::nav_module>().world();
    for( int i = 0; i < 3; ++i )   // プレイしている間(焼いた NavMesh はシーンのものの代わりに渡す)
    {
        world.update( reg, &*baked, 1.0f / 30.0f );
    }
    REQUIRE( world.mesh() != nullptr );
    CHECK( world.carved_obstacles() == 1 );
    CHECK( world.crowd().statistics().agents == 1 );

    session.stop( selected );
    CHECK( world.mesh() == nullptr );
    CHECK( world.carved_obstacles() == 0 );
    CHECK( world.crowd().statistics().agents == 0 );
}
