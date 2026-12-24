// アプリの骨組み(ne::app::runtime / application / run): 起動と終了の順、パケットの受け渡し、
// 描画の結果の返し方、止まり方。偽の rhi・platform・window の上で、本物のフレームパイプラインを動かす。

#include "support/fake_platform.h"
#include "support/fake_rhi.h"
#include "support/fake_window.h"
#include "support/test_assets.h"

#include "ne/anim/components.h"
#include "ne/physics/components.h"
#include "ne/scene/scene_file.h"
#include "ne/anim/animation_world.h"
#include "ne/anim/spring_bones.h"
#include "ne/asset/animation_file.h"
#include "ne/app/animation_module.h"
#include "ne/app/application.h"
#include "ne/app/environment_module.h"
#include "ne/app/gpu_work.h"
#include "ne/app/physics_module.h"
#include "ne/app/runtime.h"
#include "ne/app/scene_loading.h"
#include "ne/app/standard_pipeline.h"
#include "ne/app/sub_windows.h"
#include "ne/app/foliage_module.h"
#include "ne/app/terrain_module.h"
#include "ne/terrain/cell_paint.h"
#include "ne/terrain/far_layer.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/foliage.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"
#include "ne/ui/draw_list.h"
#include "ne/app/view_target.h"
#include "ne/render/builtin_features.h"
#include "ne/render/depth_of_field.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/picking.h"
#include "ne/render/render_pipeline.h"
#include "ne/rhi/swap_chain.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/debug_draw.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/render_feature.h"

#include "anim/pose_access.h"
#include "app/gpu_measurement.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    constexpr std::string_view pipeline_text = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
lighting     lighting     ne.lighting
output       tonemap      ne.tonemap
output       output       ne.output
)";

    // pipeline_text が使う機能だけを登録する
    void register_test_features( render::feature_registry& registry )
    {
        for( const render::feature_type* type : { &render::builtin::scene_upload, &render::builtin::gbuffer, &render::builtin::lighting,
                                                  &render::builtin::tonemap, &render::builtin::output } )
        {
            registry.add( *type );
        }
    }

    constexpr u32 frame_limit = 5000;   // これを超えたら失敗として止める

    struct app_fixture
    {
        test::shader_folder shaders{ "ne.instance_reset.cs", "ne.instance_cull.cs", "ne.instance_compact.cs", "ne.output.vs", "ne.output.ps",
                                     "ne.gbuffer.vs", "ne.gbuffer.ps", "ne.gbuffer_depth.vs", "ne.gbuffer_depth_mask.ps", "ne.gbuffer_depth_fade.ps", "ne.lighting.cs", "ne.tonemap.cs",
                                     "ne.deform.cs", "ne.shadow.vs", "ne.shadow_mask.vs", "ne.shadow_mask.ps", "ne.pick.vs", "ne.pick.ps", "ne.pick_resolve.cs",
                                     "ne.compose.ps", "ne.ui.vs", "ne.ui.ps", "ne.ui_backdrop_down.cs", "ne.ui_backdrop_blur.cs" };
        test::asset_folder folder;

        app_fixture() : app_fixture( []( test::asset_folder& ) {} ) {}

        // add_assets: テストが足すアセット(メッシュの後に足し、まとめて一覧を書く)
        explicit app_fixture( const std::function<void( test::asset_folder& )>& add_assets )
        {
            test::reset_message_loop();
            test::take_shown_errors();   // ほかのテストで見せた文を捨てる(app::run() が見せた文だけを確かめる)
            folder.add_mesh( guid{ 0, 1 } );
            folder.add_skinned_mesh( guid{ 0, 2 }, guid{ 0, 3 }, 3 );
            add_assets( folder );
            folder.finish();
        }

        app::runtime_desc desc() const
        {
            app::runtime_desc d;
            d.window = { .title = "app test", .width = 320, .height = 180 };
            d.pipeline = std::string( pipeline_text );
            d.features = register_test_features;
            d.modules = { &app::animation_module::type };   // スキンの変形を描画へ渡す
            d.worker_threads = 2;
            d.asset_directory = folder.path();
            d.shader_directory = shaders.path();
            return d;
        }
    };

    // update() を関数で差し替えられるアプリ。破棄のときに呼ぶ関数も持てる
    class test_app final : public app::application
    {
    public:
        std::function<bool( app::frame_context& )> on_update;
        std::function<void( app::frame_context& )> on_late_update;
        std::function<void()> on_destroy;

        ~test_app() override
        {
            if( on_destroy )
            {
                on_destroy();
            }
        }

        bool update( app::frame_context& frame ) override
        {
            if( frame.number >= frame_limit )
            {
                FAIL_CHECK( "フレームの上限に達しました" );
                test::allow_message_loop_to_end();
                return false;
            }
            const bool keep = on_update( frame );
            if( !keep )
            {
                test::allow_message_loop_to_end();
            }
            return keep;
        }

        void late_update( app::frame_context& frame ) override
        {
            if( on_late_update )
            {
                on_late_update( frame );
            }
        }
    };

    // test_app を作って run() する。setup でアプリを設定する
    int run_test_app( const app::runtime_desc& desc, const std::function<void( app::runtime&, test_app& )>& setup )
    {
        return app::run( desc, [ & ]( app::runtime& rt ) -> result<std::unique_ptr<app::application>> {
            auto created = std::make_unique<test_app>();
            setup( rt, *created );
            return std::unique_ptr<app::application>( std::move( created ) );
        } );
    }
}

TEST_CASE( "app::run: update() が false を返すと止まり、シーンを空にしてからアプリを破棄する" )
{
    app_fixture f;
    std::vector<u64> numbers;
    std::vector<u32> packets;
    std::vector<u64> rendered;
    bool destroyed = false;
    bool scene_empty_on_destroy = false;

    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        rt.scene().registry().emplace<scene::transform>( rt.scene().registry().create() );
        a.on_update = [ & ]( app::frame_context& frame ) {
            numbers.push_back( frame.number );
            packets.push_back( frame.packet_index );
            for( const app::render_result& r : frame.rendered )
            {
                rendered.push_back( r.frame );
            }
            return frame.number < 9;
        };
        a.on_destroy = [ &rt, &destroyed, &scene_empty_on_destroy ] {
            destroyed = true;
            scene_empty_on_destroy = rt.scene().registry().view<scene::transform>().size() == 0;   // runtime はまだある
        };
    } );

    CHECK( code == 0 );
    CHECK( destroyed );
    CHECK( scene_empty_on_destroy );
    REQUIRE( numbers.size() == 10 );
    for( u32 i = 0; i < numbers.size(); ++i )
    {
        CHECK( numbers[ i ] == i );
        CHECK( packets[ i ] == i % app::frame_packet_count );
    }
    // 描き終えたフレームは古い順に、ゲームより後ろで届く(最後の数フレームは update() の後に描かれる)
    REQUIRE( !rendered.empty() );
    for( std::size_t i = 0; i < rendered.size(); ++i )
    {
        CHECK( rendered[ i ] == i );
    }
    CHECK( rendered.size() <= 9 );
}

TEST_CASE( "app::run: パケットは毎回空になり、描画は差分・スキン・HDR の要求を受け取る" )
{
    app_fixture f;
    bool packet_was_reset = true;
    bool instances_seen = false;
    bool skinned_seen = false;
    bool hdr_seen = false;
    std::string title;

    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        entt::registry& registry = rt.scene().registry();
        const entt::entity plain = registry.create();
        registry.emplace<scene::transform>( plain );
        registry.emplace<scene::mesh_renderer>( plain, scene::mesh_renderer{ .mesh = rt.meshes().load( guid{ 0, 1 } ) } );
        const entt::entity skinned = registry.create();
        registry.emplace<scene::transform>( skinned );
        registry.emplace<scene::mesh_renderer>( skinned, scene::mesh_renderer{ .mesh = rt.meshes().load( guid{ 0, 2 } ) } );
        anim::detail::pose_access::data( registry, skinned ).skin.assign( 3, glm::mat4( 1.0f ) );   // トランスフォームはエンジンが書く(テストは中のエントリポイントで)

        a.on_update = [ &, &rt = rt ]( app::frame_context& frame ) {
            // 前のフレームで入れたものが残っていない
            packet_was_reset = packet_was_reset && !frame.packet.hdr && frame.packet.parameters.size() == 0;
            frame.packet.hdr = true;
            frame.packet.parameters.set( render::lod_settings{ .forced = 0 } );
            for( const app::render_result& r : frame.rendered )
            {
                instances_seen = instances_seen || r.instances == 2;
                skinned_seen = skinned_seen || r.deformed_instances == 1;
                CHECK( r.width == 320 );
                CHECK( r.height == 180 );
            }
            if( instances_seen && skinned_seen )
            {
                rt.window().set_title( "done" );   // ゲームスレッドから
                return false;
            }
            return true;
        };
        a.on_destroy = [ &, &rt = rt ] {
            title = test::window_title( rt.window() );
            hdr_seen = rt.swap_chain().hdr_requested();   // 描画スレッドがパケットの要求をスワップチェーンへ渡した
        };
    } );

    CHECK( code == 0 );
    CHECK( packet_was_reset );
    CHECK( instances_seen );
    CHECK( skinned_seen );
    CHECK( hdr_seen );
    CHECK( title == "done" );
}

TEST_CASE( "app::run: 入力はゲームスレッドの update() に届く" )
{
    app_fixture f;
    bool pressed = false;
    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ &, &rt = rt ]( app::frame_context& frame ) {
            if( frame.number == 2 )
            {
                test::set_key( rt.window(), static_cast<u8>( platform::key::space ), true );
            }
            pressed = pressed || frame.input.pressed( platform::key::space );
            return !pressed;
        };
    } );
    CHECK( code == 0 );
    CHECK( pressed );
}

TEST_CASE( "app::run: ウィンドウを閉じる要求で止まる" )
{
    app_fixture f;
    u64 last = 0;
    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ &, &rt = rt ]( app::frame_context& frame ) {
            last = frame.number;
            if( frame.number == 3 )
            {
                rt.window().request_close();
            }
            return true;
        };
    } );
    CHECK( code == 0 );
    CHECK( last >= 3 );
    CHECK( last < frame_limit );
}

TEST_CASE( "app::run: リサイズに失敗すると止まり、最小化の間は描かない" )
{
    app_fixture f;
    u64 last = 0;
    u64 rendered_while_minimized = 0;
    bool minimized = false;
    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ &, &rt = rt ]( app::frame_context& frame ) {
            last = frame.number;
            if( minimized )
            {
                for( const app::render_result& r : frame.rendered )
                {
                    rendered_while_minimized += r.frame > 12;   // 最小化を要求した後のパケット
                }
            }
            if( frame.number == 10 )
            {
                test::set_window_minimized( rt.window(), true );
                minimized = true;
            }
            if( frame.number == 30 )
            {
                test::set_window_minimized( rt.window(), false );
                minimized = false;
                rt.swap_chain().internal().fail_resize = true;
                test::resize_window( rt.window(), 640, 360 );
            }
            return true;
        };
    } );
    CHECK( code == 1 );   // 実行中の失敗も 1 を返し、文を見せる
    CHECK( test::take_shown_errors().size() == 1 );
    CHECK( last >= 30 );
    CHECK( last < 40 );   // 描画スレッドの失敗で、すぐに止まる
    CHECK( rendered_while_minimized == 0 );
}

TEST_CASE( "app::run: GPU デバイスが失われたら、決まった順で片付けて終わる" )
{
    app_fixture f;
    u64 last = 0;
    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ &, &rt = rt ]( app::frame_context& frame ) {
            last = frame.number;
            if( frame.number == 5 )
            {
                test::fake( rt.device() ).lost = true;
                test::allow_message_loop_to_end();   // 描画が止まるので、メインスレッドのループも終える(偽の platform)
            }
            return true;
        };
    } );
    CHECK( code == 1 );
    const std::vector<std::string> lost = test::take_shown_errors();
    REQUIRE( lost.size() == 1 );
    CHECK( lost[ 0 ].find( "GPU デバイスが失われた" ) != std::string::npos );
    CHECK( last >= 5 );
    CHECK( last < 15 );   // 描画スレッドが次のフレームで気づいて止める
}

TEST_CASE( "app::run: 起動に失敗すると 1 を返し、アプリを作らない" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pipeline = "opaque opaque no.such_feature\n";
    bool created = false;
    const int code = app::run( desc, [ & ]( app::runtime& ) -> result<std::unique_ptr<app::application>> {
        created = true;
        return make_error( "作らない" );
    } );
    CHECK( code == 1 );
    CHECK( !created );
    const std::vector<std::string> startup_errors = test::take_shown_errors();   // コンソールが無くても分かるように見せる
    REQUIRE( startup_errors.size() == 1 );
    CHECK( startup_errors[ 0 ].find( "no.such_feature" ) != std::string::npos );

    const int failed_app = app::run( f.desc(), []( app::runtime& ) -> result<std::unique_ptr<app::application>> {
        return make_error( "アプリの初期化に失敗" );
    } );
    CHECK( failed_app == 1 );
    const std::vector<std::string> app_errors = test::take_shown_errors();
    REQUIRE( app_errors.size() == 1 );
    CHECK( app_errors[ 0 ].ends_with( ": アプリの初期化に失敗" ) );
}

TEST_CASE( "app::runtime::find_asset は無い名前をエラーにする" )
{
    app_fixture f;
    auto rt = app::runtime::create( f.desc() );
    REQUIRE( rt );
    CHECK( !rt.value()->find_asset( "no/such.gltf" ) );
}

TEST_CASE( "scene::frame_schedule: ステージごとに登録した順に呼び、clear() で外す" )
{
    scene::frame_schedule schedule;
    std::vector<int> called;
    schedule.add( scene::frame_stage::audio, [ & ]( const scene::frame_info& ) { called.push_back( 3 ); } );
    schedule.add( scene::frame_stage::simulation, [ & ]( const scene::frame_info& ) { called.push_back( 1 ); } );
    schedule.add( scene::frame_stage::simulation, [ & ]( const scene::frame_info& f ) { called.push_back( static_cast<int>( f.number ) ); } );
    CHECK( schedule.size( scene::frame_stage::simulation ) == 2 );
    schedule.run( scene::frame_stage::simulation, { .number = 2 } );
    CHECK( called == std::vector<int>{ 1, 2 } );
    schedule.clear();
    schedule.run( scene::frame_stage::audio, {} );
    CHECK( called.size() == 2 );
    CHECK( schedule.size( scene::frame_stage::audio ) == 0 );
}

TEST_CASE( "app::run: ステージの順 update → game → animation → simulation → secondary_animation → late_update → late_game → audio。固定ステップの時計を進め、アプリより先にステージを空にする" )
{
    app_fixture f;
    app::runtime_desc d = f.desc();
    d.simulation.step = 1e-6;   // フレームの間に必ず 1 ステップ以上進む
    std::vector<std::string> order;
    u32 steps = 0;
    bool cleared_before_destroy = false;
    const int code = run_test_app( d, [ & ]( app::runtime& rt, test_app& a ) {
        scene::frame_schedule& schedule = rt.schedule();
        const auto log = [ & ]( std::string name ) {
            return [ &order, name ]( const scene::frame_info& ) { order.push_back( name ); };
        };
        schedule.add( scene::frame_stage::audio, log( "audio" ) );
        schedule.add( scene::frame_stage::late_game, log( "late_game" ) );
        schedule.add( scene::frame_stage::simulation, [ & ]( const scene::frame_info& frame ) {
            order.push_back( "simulation" );
            steps += frame.simulation.steps;
        } );
        schedule.add( scene::frame_stage::secondary_animation, log( "secondary_animation" ) );
        schedule.add( scene::frame_stage::animation, log( "animation" ) );
        schedule.add( scene::frame_stage::game, log( "game" ) );
        a.on_update = [ & ]( app::frame_context& frame ) {
            if( frame.number == 3 )
            {
                return false;   // このフレームのステージは回さない
            }
            order.push_back( "update" );
            return true;
        };
        a.on_late_update = [ & ]( app::frame_context& ) { order.push_back( "late_update" ); };
        a.on_destroy = [ &cleared_before_destroy, &rt ] {
            cleared_before_destroy = rt.schedule().size( scene::frame_stage::simulation ) == 0;
        };
    } );
    CHECK( code == 0 );
    const std::vector<std::string> one = { "update", "game", "animation", "simulation", "secondary_animation", "late_update", "late_game", "audio" };
    REQUIRE( order.size() == one.size() * 3 );
    for( std::size_t i = 0; i < order.size(); ++i )
    {
        CHECK( order[ i ] == one[ i % one.size() ] );
    }
    CHECK( steps > 0 );   // 最初のフレームは時間 0、その後のフレームで進む
    CHECK( cleared_before_destroy );
}

TEST_CASE( "app::run: frame_packet::parameters の render::picking は描画スレッドの ne.pick に届き、結果は数フレーム後の render_result::outputs で返る" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pipeline = std::string( pipeline_text ) + "after_opaque pick ne.pick\n";
    desc.features = []( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( render::builtin::pick );
    };
    std::vector<u64> received;
    u64 asked_at = 0;
    u64 answered_at = 0;
    bool reset = true;

    const int code = run_test_app( desc, [ & ]( app::runtime&, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            reset = reset && !frame.packet.parameters.find<render::picking>();
            for( const app::render_result& r : frame.rendered )
            {
                const render::pick_hits* hits = r.outputs.find<render::pick_hits>();
                for( const render::pick_hit& hit : hits ? hits->hits : std::vector<render::pick_hit>{} )
                {
                    received.push_back( hit.id );
                    CHECK( ( hit.entity == entt::null ) );   // 偽の GPU は何も描かない
                    answered_at = frame.number;
                }
            }
            if( frame.number == 2 )
            {
                frame.packet.parameters.set( render::picking{ .requests = { { .id = 42, .pixel = glm::vec2( 10.0f, 20.0f ) } } } );
                asked_at = frame.number;
            }
            return received.empty() && frame.number < 200;
        };
    } );

    CHECK( code == 0 );
    CHECK( reset );
    REQUIRE( received.size() == 1 );
    CHECK( received[ 0 ] == 42 );
    CHECK( answered_at > asked_at + rhi::frames_in_flight - 1 );   // GPU が描き終えてから
}

TEST_CASE( "app::run: カメラのレンズ(scene::camera のピント・F値・センサー)は render::camera_lens で描画の機能に届く" )
{
    // 描画スレッドで、view.parameters の camera_lens を覚える機能
    struct lens_log
    {
        std::mutex mutex;
        std::vector<render::camera_lens> lenses;
    };
    class lens_recorder final : public render::render_feature
    {
    public:
        explicit lens_recorder( lens_log& log ) : m_log( log ) {}
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& view ) override
        {
            if( const render::camera_lens* lens = view.parameters.find<render::camera_lens>() )
            {
                std::scoped_lock lock( m_log.mutex );
                m_log.lenses.push_back( *lens );
            }
        }

    private:
        lens_log& m_log;
    };

    app_fixture f;
    lens_log log;
    app::runtime_desc desc = f.desc();
    desc.pipeline = std::string( pipeline_text ) + "post_process lens test.lens_recorder\n";
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.lens_recorder", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::make_unique<lens_recorder>( log );
        } );
    };
    int rendered = 0;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        entt::registry& registry = rt.scene().registry();
        const entt::entity camera = registry.create();
        registry.emplace<scene::transform>( camera );
        registry.emplace<scene::camera>( camera, scene::camera{ .focus_distance = 4.0f, .f_stop = 1.8f, .sensor_height = 0.036f } );
        a.on_update = [ &, camera ]( app::frame_context& frame ) {
            frame.packet.look_through( registry, camera );
            rendered += static_cast<int>( frame.rendered.size() );
            return rendered < 3;
        };
    } );

    CHECK( code == 0 );
    std::scoped_lock lock( log.mutex );
    REQUIRE( !log.lenses.empty() );
    CHECK( log.lenses.back().focus_distance == doctest::Approx( 4.0f ) );
    CHECK( log.lenses.back().f_stop == doctest::Approx( 1.8f ) );
    CHECK( log.lenses.back().sensor_height == doctest::Approx( 0.036f ) );
}

TEST_CASE( "app::run: frame_packet::pipeline_parameters は描画スレッドが描く前に機能のパラメータへ当て、誤りはログに出して続ける" )
{
    // 描画スレッドで、自分のパラメータの値を覚える機能
    struct value_log
    {
        std::mutex mutex;
        std::vector<u32> values;
    };
    class value_recorder final : public render::render_feature
    {
    public:
        explicit value_recorder( value_log& log ) : m_log( log ) {}
        void parameters( render::parameter_list& list ) override { list.add( "value", m_value, 0u, 100u ); }
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& ) override
        {
            std::scoped_lock lock( m_log.mutex );
            m_log.values.push_back( m_value );
        }

    private:
        value_log& m_log;
        u32 m_value = 1;
    };

    app_fixture f;
    value_log log;
    app::runtime_desc desc = f.desc();
    desc.pipeline = std::string( pipeline_text ) + "post_process recorder test.value_recorder\n";
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.value_recorder", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::make_unique<value_recorder>( log );
        } );
    };
    int rendered = 0;
    const int code = run_test_app( desc, [ & ]( app::runtime&, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            if( frame.number == 2 )
            {
                frame.packet.pipeline_parameters.push_back( { "recorder", "value", "7" } );
                frame.packet.pipeline_parameters.push_back( { "recorder", "no_such_parameter", "1" } );   // ログに出して続ける
            }
            rendered += static_cast<int>( frame.rendered.size() );
            return rendered < 8;
        };
    } );

    CHECK( code == 0 );
    std::scoped_lock lock( log.mutex );
    REQUIRE( !log.values.empty() );
    CHECK( log.values.front() == 1 );   // 変える前
    CHECK( log.values.back() == 7 );    // 変えた後も残る
}

TEST_CASE( "app::run: テクスチャのビューのパイプラインにもパラメータを当て、定義から作り直し(失敗は前のまま)、状態を返す" )
{
    struct value_log
    {
        std::mutex mutex;
        std::vector<u32> values;
    };
    class value_recorder final : public render::render_feature
    {
    public:
        explicit value_recorder( value_log& log ) : m_log( log ) {}
        void parameters( render::parameter_list& list ) override { list.add( "value", m_value, 0u, 100u ); }
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& ) override
        {
            std::scoped_lock lock( m_log.mutex );
            m_log.values.push_back( m_value );
        }

    private:
        value_log& m_log;
        u32 m_value = 1;
    };

    app_fixture f;
    value_log log;
    app::runtime_desc desc = f.desc();
    const std::string view_text = std::string( pipeline_text ) + "post_process recorder test.value_recorder\n";
    desc.view_pipelines = { view_text };
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.value_recorder", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::make_unique<value_recorder>( log );
        } );
    };
    std::unique_ptr<app::view_target> target;
    std::optional<app::pipeline_report> report;
    std::vector<u32> after_parameter;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        target = std::make_unique<app::view_target>( rt.device(), "panel" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            target->resize( { 16, 16 }, frame );
            frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target->target() } );
            if( frame.number == 3 )
            {
                frame.packet.pipeline_parameters.push_back( { .id = "recorder", .name = "value", .value = "7", .pipeline = 0 } );
            }
            if( frame.number == 10 )
            {
                std::scoped_lock lock( log.mutex );
                after_parameter = log.values;
                frame.packet.pipeline_rebuilds.push_back( { .pipeline = 0, .desc = "post_process x test.no_such_feature\n" } );   // 失敗: 前のまま
                frame.packet.pipeline_rebuilds.push_back( { .pipeline = 0, .desc = view_text + "# 作り直し\n" } );
                frame.packet.pipeline_rebuilds.push_back( { .pipeline = 0, .desc = std::string( pipeline_text ) + "post_process recorder test.value_recorder value=9\n" } );
            }
            if( frame.number == 20 )
            {
                frame.packet.pipeline_query = app::pipeline_request{ .pipeline = 0, .tag = 20 };
            }
            for( const app::pipeline_report& r : frame.pipeline_reports )
            {
                report = r;
            }
            return !report && frame.number < 200;
        };
        a.on_destroy = [ & ] { target.reset(); };
    } );

    CHECK( code == 0 );
    REQUIRE( !after_parameter.empty() );
    CHECK( after_parameter.front() == 1 );
    CHECK( after_parameter.back() == 7 );   // ビューのパイプラインに当たった
    {
        std::scoped_lock lock( log.mutex );
        CHECK( log.values.back() == 9 );    // 最後の作り直し
    }
    REQUIRE( report );
    CHECK( report->pipeline == 0u );
    const auto recorder = std::find_if( report->features.begin(), report->features.end(), []( const render::feature_info& i ) { return i.id == "recorder"; } );
    REQUIRE( recorder != report->features.end() );
    REQUIRE( recorder->parameters.size() == 1 );
    CHECK( recorder->parameters[ 0 ].value == "9" );
    CHECK( recorder->parameters[ 0 ].set );
    CHECK( std::ranges::find( report->types, "test.value_recorder", &render::feature_type_info::name ) != report->types.end() );
    CHECK( !report->graph.passes.empty() );
}

TEST_CASE( "app::run: 変形を求めるのは、最初に描く常駐描画シーンを転送する(ne.scene_upload)ビュー。転送しないビューが先でも数えない" )
{
    struct deform_log
    {
        std::mutex mutex;
        std::vector<bool> without_upload;   // 転送しないビューに渡った scene_source::deform
        std::vector<bool> with_upload;
    };
    class deform_recorder final : public render::render_feature
    {
    public:
        deform_recorder( deform_log& log, bool upload ) : m_log( log ), m_upload( upload ) {}
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& view ) override
        {
            std::scoped_lock lock( m_log.mutex );
            ( m_upload ? m_log.with_upload : m_log.without_upload ).push_back( view.parameters.get<render::scene_source>().deform );
        }

    private:
        deform_log& m_log;
        bool m_upload;
    };

    app_fixture f;
    deform_log log;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { "opaque background ne.background\npost_process recorder test.deform_without_upload\noutput output ne.output\n",
                            std::string( pipeline_text ) + "post_process recorder test.deform_with_upload\n" };
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( render::builtin::background );
        for( const bool upload : { false, true } )
        {
            registry.add( upload ? "test.deform_with_upload" : "test.deform_without_upload",
                          [ &log, upload ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
                              return std::make_unique<deform_recorder>( log, upload );
                          } );
        }
    };
    std::unique_ptr<app::view_target> first;
    std::unique_ptr<app::view_target> second;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        first = std::make_unique<app::view_target>( rt.device(), "first" );
        second = std::make_unique<app::view_target>( rt.device(), "second" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            first->resize( { 16, 16 }, frame );
            second->resize( { 16, 16 }, frame );
            frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = first->target() } );   // 転送しないビューが先
            frame.packet.offscreen_views.push_back( { .pipeline = 1, .target = second->target() } );
            std::scoped_lock lock( log.mutex );
            return log.with_upload.size() < 5 && frame.number < 200;
        };
        a.on_destroy = [ & ] {
            first.reset();
            second.reset();
        };
    } );

    CHECK( code == 0 );
    std::scoped_lock lock( log.mutex );
    REQUIRE( log.with_upload.size() >= 5 );
    REQUIRE_FALSE( log.without_upload.empty() );
    CHECK( std::ranges::all_of( log.with_upload, []( bool d ) { return d; } ) );   // 前のビューは転送しないので、このビューが求める
}

TEST_CASE( "app::register_standard_features: standard_pipeline が使う機能を、それだけ登録する" )
{
    render::feature_registry registry;
    app::register_standard_features( registry );
    const auto desc = render::render_pipeline_desc::parse( app::standard_pipeline );
    REQUIRE( desc );
    std::vector<std::string> used;
    for( const render::render_pipeline_desc::entry& entry : desc.value().entries )
    {
        used.push_back( entry.type );
    }
    std::vector<std::string> registered = registry.types();
    std::ranges::sort( used );
    std::ranges::sort( registered );
    CHECK( registered == used );
}

TEST_CASE( "app::register_builtin_features: 組み込みの機能を全部(render::register_builtin_features と ne.ui)登録する" )
{
    render::feature_registry registry;
    app::register_builtin_features( registry );
    render::feature_registry render_only;
    render::register_builtin_features( render_only );
    std::vector<std::string> expected = render_only.types();
    expected.push_back( std::string( ui::feature.name ) );
    std::vector<std::string> registered = registry.types();
    std::ranges::sort( expected );
    std::ranges::sort( registered );
    CHECK( registered == expected );
    CHECK( std::ranges::adjacent_find( registered ) == registered.end() );
    for( const render::feature_type* type : { &render::builtin::depth_of_field, &render::builtin::motion_blur, &render::builtin::forward,
                                              &render::builtin::debug_raytrace, &ui::feature } )
    {
        CAPTURE( type->name );
        CHECK( registry.contains( type->name ) );
    }

    // 標準・フォワード・UI だけの定義も作れる
    for( const std::string_view text : { app::standard_pipeline, app::forward_pipeline, app::ui_pipeline } )
    {
        const auto desc = render::render_pipeline_desc::parse( text );
        REQUIRE( desc );
        for( const render::render_pipeline_desc::entry& entry : desc.value().entries )
        {
            CAPTURE( entry.type );
            CHECK( registry.contains( entry.type ) );
        }
    }
}

TEST_CASE( "app::register_ui_features: ui_pipeline が使う機能を、それだけ登録する" )
{
    render::feature_registry registry;
    app::register_ui_features( registry );
    const auto desc = render::render_pipeline_desc::parse( app::ui_pipeline );
    REQUIRE( desc );
    std::vector<std::string> used;
    for( const render::render_pipeline_desc::entry& entry : desc.value().entries )
    {
        used.push_back( entry.type );
    }
    std::vector<std::string> registered = registry.types();
    std::ranges::sort( used );
    std::ranges::sort( registered );
    CHECK( registered == used );
}

namespace
{
    // モジュールの呼ばれ方を覚える(テストのモジュールは作り方が関数ポインタなので、記録は外に置く)
    struct module_log
    {
        std::mutex mutex;
        int created = 0;
        std::vector<u64> extracted;   // extract() したフレーム(パケットの順)
        std::vector<u64> prepared;    // prepare_view() が同じパケットで受け取ったフレーム
        int updates = 0;
    };
    module_log* g_module_log = nullptr;

    class test_module final : public app::runtime_module
    {
    public:
        static const app::module_type type;

        void extract( const app::module_extract_context& context ) override
        {
            m_frames[ context.packet_index ] = m_next++;
            std::scoped_lock lock( g_module_log->mutex );
            g_module_log->extracted.push_back( m_frames[ context.packet_index ] );
        }
        void update_assets() override
        {
            std::scoped_lock lock( g_module_log->mutex );
            ++g_module_log->updates;
        }
        void prepare_view( u32 packet_index, render::render_view& ) override
        {
            std::scoped_lock lock( g_module_log->mutex );
            g_module_log->prepared.push_back( m_frames[ packet_index ] );
        }
        u32 loading_count() const override { return 7; }

    private:
        std::array<u64, app::frame_packet_count> m_frames{};
        u64 m_next = 0;
    };

    const app::module_type test_module::type{ "test.module", []( app::runtime& ) -> result<std::unique_ptr<app::runtime_module>> {
                                                  std::scoped_lock lock( g_module_log->mutex );
                                                  ++g_module_log->created;
                                                  return std::unique_ptr<app::runtime_module>( std::make_unique<test_module>() );
                                              } };
}

TEST_CASE( "app::run: モジュールは 1 つずつ作り、extract → update_assets → prepare_view の順に同じパケットで呼び、読み込み中の数を足す" )
{
    module_log log;
    g_module_log = &log;
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.modules = { &test_module::type, &test_module::type };   // 同じものは 1 つだけ
    bool found = false;
    bool missing = true;
    u32 loading = 0;
    int rendered = 0;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        found = rt.find_module<test_module>() != nullptr && &rt.module<test_module>() == rt.find_module<test_module>();
        missing = rt.find_module<app::environment_module>() == nullptr;
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                loading = std::max( loading, r.loading );
            }
            rendered += static_cast<int>( frame.rendered.size() );
            return rendered < 4;
        };
    } );
    g_module_log = nullptr;

    CHECK( code == 0 );
    CHECK( found );
    CHECK( missing );
    CHECK( log.created == 1 );
    CHECK( loading >= 7 );
    REQUIRE( log.prepared.size() >= 4 );
    for( std::size_t i = 0; i < log.prepared.size(); ++i )
    {
        CHECK( log.prepared[ i ] == i );   // extract() したパケットを、その順に描く
    }
    CHECK( log.extracted.size() >= log.prepared.size() );
    CHECK( log.updates >= static_cast<int>( log.prepared.size() ) );
}

TEST_CASE( "app::environment_module: 足したときだけ environment_light を登録し、シーンの最初の environment_light を描画の機能へ渡す" )
{
    struct environment_log
    {
        std::mutex mutex;
        std::vector<float> intensities;   // 描いたフレームの environment_lighting(無ければ -1)
    };
    class environment_recorder final : public render::render_feature
    {
    public:
        explicit environment_recorder( environment_log& log ) : m_log( log ) {}
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& view ) override
        {
            const render::environment_lighting* environment = view.parameters.find<render::environment_lighting>();
            std::scoped_lock lock( m_log.mutex );
            m_log.intensities.push_back( environment ? environment->lighting.intensity : -1.0f );
        }

    private:
        environment_log& m_log;
    };

    for( const bool with_module : { true, false } )
    {
        CAPTURE( with_module );
        app_fixture f;
        environment_log log;
        app::runtime_desc desc = f.desc();
        desc.pipeline = std::string( pipeline_text ) + "post_process environment test.environment_recorder\n";
        desc.features = [ & ]( render::feature_registry& registry ) {
            register_test_features( registry );
            registry.add( "test.environment_recorder", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
                return std::make_unique<environment_recorder>( log );
            } );
        };
        if( with_module )
        {
            desc.modules.push_back( &app::environment_module::type );
        }
        bool registered = false;
        int rendered = 0;
        const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
            registered = rt.components().find( "environment_light" ) != nullptr;
            entt::registry& registry = rt.scene().registry();
            registry.emplace<scene::environment_light>( registry.create(), scene::environment_light{ .intensity = 2.5f } );
            a.on_update = [ & ]( app::frame_context& frame ) {
                rendered += static_cast<int>( frame.rendered.size() );
                return rendered < 2;
            };
        } );

        CHECK( code == 0 );
        CHECK( registered == with_module );
        std::scoped_lock lock( log.mutex );
        REQUIRE( !log.intensities.empty() );
        CHECK( log.intensities.back() == ( with_module ? 2.5f : -1.0f ) );
    }
}

namespace
{
    // ビューの scene::debug_lines の線の数を覚える機能(描画スレッド)
    struct line_counts
    {
        std::mutex mutex;
        std::vector<std::size_t> seen;   // build() のたびに overlay + depth_tested の頂点の数
    };
    line_counts* g_line_counts = nullptr;

    class line_recorder final : public render::render_feature
    {
    public:
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& view ) override
        {
            const scene::debug_lines& lines = view.parameters.get<scene::debug_lines>();
            std::scoped_lock lock( g_line_counts->mutex );
            g_line_counts->seen.push_back( lines.overlay.size() + lines.depth_tested.size() );
        }
    };
}

TEST_CASE( "app::run: offscreen_view に自分の debug_lines があれば、runtime::debug_draw() の線を後ろに足す(無ければ debug_draw() の線だけ)" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { "output lines test.lines\n" };
    desc.features = []( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.lines", []( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::unique_ptr<render::render_feature>( std::make_unique<line_recorder>() );
        } );
    };
    line_counts counts;
    g_line_counts = &counts;
    std::unique_ptr<app::view_target> own_target;
    std::unique_ptr<app::view_target> plain_target;

    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        own_target = std::make_unique<app::view_target>( rt.device(), "own" );
        plain_target = std::make_unique<app::view_target>( rt.device(), "plain" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            own_target->resize( { 8, 8 }, frame );
            plain_target->resize( { 8, 8 }, frame );
            rt.debug_draw().line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) );   // 2 頂点(どのビューにも)
            scene::debug_draw tools;
            tools.line( glm::vec3( 0.0f ), glm::vec3( 0, 1, 0 ) );
            tools.line( glm::vec3( 0.0f ), glm::vec3( 0, 0, 1 ) );          // 4 頂点(このビューだけ)
            app::offscreen_view own{ .pipeline = 0, .target = own_target->target() };
            own.parameters.set( tools.take( frame.delta_time ) );
            frame.packet.offscreen_views.push_back( std::move( own ) );
            frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = plain_target->target() } );
            std::scoped_lock lock( counts.mutex );
            return counts.seen.size() < 8 && frame.number < 200;
        };
        a.on_destroy = [ & ] {   // device より先に
            plain_target.reset();
            own_target.reset();
        };
    } );
    g_line_counts = nullptr;

    CHECK( code == 0 );
    REQUIRE( counts.seen.size() >= 2 );
    for( std::size_t i = 0; i + 1 < counts.seen.size(); i += 2 )   // 毎フレーム own → plain の順
    {
        CHECK( counts.seen[ i ] == 6 );
        CHECK( counts.seen[ i + 1 ] == 2 );
    }
}

TEST_CASE( "app::run: テクスチャのビューを長く描かなくても、次に描くときは前の状態(shader_resource)から始める" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { std::string( pipeline_text ) };
    std::unique_ptr<app::view_target> target;
    std::vector<std::string> errors;
    u64 drawn_frames = 0;

    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        target = std::make_unique<app::view_target>( rt.device(), "panel" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            target->resize( { 16, 16 }, frame );
            const bool shown = frame.number < 3 || frame.number > 200;   // 隠れたタブ: しばらく描かない
            if( shown )
            {
                frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target->target() } );
                ++drawn_frames;
            }
            return frame.number < 210;
        };
        a.on_destroy = [ & ] {
            errors = test::fake( rt.device() ).errors;
            target.reset();
        };
    } );

    CHECK( code == 0 );
    CHECK( drawn_frames > 5 );
    CHECK_MESSAGE( errors.empty(), ( errors.empty() ? std::string() : errors.front() ) );
}

TEST_CASE( "app::run: changed が false なら描かない。変えたフレームと、ウィンドウの最初の 1 回だけ描き、描かない間は待つ" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    std::vector<u64> drawn;
    const int code = run_test_app( desc, [ & ]( app::runtime&, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            frame.packet.changed = frame.number == 30;
            return frame.number < 60;
        };
    } );
    CHECK( code == 0 );
    CHECK( drawn == std::vector<u64>{ 0, 30 } );   // 0 はウィンドウの最初の再描画の要求
}

TEST_CASE( "app::run: gpu_work の頼みは、描くものが無くてもフレームを回して記録し、GPU が終えたら返す" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    std::future<bool> done;
    std::atomic<int> recorded = 0;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        app::runtime* rt_ptr = &rt;
        a.on_update = [ &, rt_ptr ]( app::frame_context& frame ) {
            if( frame.number == 20 )   // 変化の無いフレーム(描かずに眠っている)から頼む
            {
                done = std::async( std::launch::async,
                                   [ & ] { return rt_ptr->gpu_work().run( [ & ]( rhi::command_context& ) { ++recorded; } ); } );
            }
            if( frame.number > 20 && done.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready )
            {
                return false;
            }
            return frame.number < 5000;
        };
    } );
    CHECK( code == 0 );
    REQUIRE( done.valid() );
    CHECK( done.get() );
    CHECK( recorded.load() == 1 );
}

TEST_CASE( "app::run: 最小化している間も gpu_work の頼みは記録して返す" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    std::future<bool> done;
    std::atomic<int> recorded = 0;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        app::runtime* rt_ptr = &rt;
        a.on_update = [ &, rt_ptr ]( app::frame_context& frame ) {
            if( frame.number == 10 )
            {
                test::set_window_minimized( rt_ptr->window(), true );
            }
            if( frame.number == 20 )
            {
                done = std::async( std::launch::async,
                                   [ & ] { return rt_ptr->gpu_work().run( [ & ]( rhi::command_context& ) { ++recorded; } ); } );
            }
            if( frame.number > 20 && done.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready )
            {
                return false;
            }
            return frame.number < 5000;
        };
    } );
    CHECK( code == 0 );
    REQUIRE( done.valid() );
    CHECK( done.get() );
    CHECK( recorded.load() == 1 );
}

namespace
{
    // asset_revision() だけを返すモジュール(値はゲームスレッドのテストが変える)
    std::atomic<u64> g_asset_revision = 0;

    class revision_module final : public app::runtime_module
    {
    public:
        static const app::module_type type;

        u64 asset_revision() const override { return g_asset_revision.load(); }
    };

    const app::module_type revision_module::type{ "test.revision_module", []( app::runtime& ) -> result<std::unique_ptr<app::runtime_module>> {
                                                      return std::unique_ptr<app::runtime_module>( std::make_unique<revision_module>() );
                                                  } };
}

TEST_CASE( "app::run: changed が false でも、読み込んであるアセットの値を入れ替えた(asset_revision() が変わった)ら settle_frames 描く" )
{
    g_asset_revision = 0;
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 3;
    desc.modules = { &revision_module::type };
    std::vector<u64> drawn;
    const int code = run_test_app( desc, [ & ]( app::runtime&, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            frame.packet.changed = false;
            if( frame.number == 30 )
            {
                ++g_asset_revision;   // 描画スレッドが次に見たときに入れ替わったことになる
            }
            return frame.number < 60;
        };
    } );
    CHECK( code == 0 );
    CAPTURE( drawn );
    REQUIRE( drawn.size() == 4 );   // ウィンドウの最初の 1 回と、入れ替えを見てから settle_frames
    CHECK( drawn[ 0 ] == 0 );
    CHECK( drawn[ 1 ] >= 29 );
    CHECK( drawn[ 3 ] == drawn[ 1 ] + 2 );
}

TEST_CASE( "app::run: テクスチャのビューは変えてから settle_frames 描き続け、その間はスワップチェーンも描く" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { std::string( pipeline_text ) };
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 6;
    std::unique_ptr<app::view_target> target;
    std::vector<u64> drawn;
    std::vector<u64> view_drawn;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        target = std::make_unique<app::view_target>( rt.device(), "panel" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            target->resize( { 16, 16 }, frame );
            frame.packet.changed = false;
            frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target->target(), .changed = frame.number == 10 } );
            return frame.number < 40;
        };
        a.on_destroy = [ & ] { target.reset(); };
    } );
    CHECK( code == 0 );
    CHECK( drawn == std::vector<u64>{ 0, 10, 11, 12, 13, 14, 15 } );
}

TEST_CASE( "app::run: パイプラインを作り直した・パラメータを変えたときに出ていなかったテクスチャのビューは、次に出てきたときに描き直す" )
{
    class build_counter final : public render::render_feature
    {
    public:
        explicit build_counter( std::atomic<int>& count ) : m_count( count ) {}
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& ) override { ++m_count; }

    private:
        std::atomic<int>& m_count;
    };

    app_fixture f;
    std::atomic<int> builds = 0;   // テクスチャのビューを描いた数
    const std::string view_text = std::string( pipeline_text ) + "post_process counter test.build_counter\n";
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { view_text };
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 2;
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.build_counter", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::make_unique<build_counter>( builds );
        } );
    };
    std::unique_ptr<app::view_target> target;
    std::vector<int> builds_at;   // 出てきたフレーム(20、40)の直前の数
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        target = std::make_unique<app::view_target>( rt.device(), "panel" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            target->resize( { 16, 16 }, frame );
            frame.packet.changed = false;
            const bool shown = frame.number < 10 || ( frame.number >= 20 && frame.number < 30 ) || frame.number >= 40;   // ほかの間は別の画面
            if( frame.number == 20 || frame.number == 40 )
            {
                builds_at.push_back( builds.load() );
            }
            if( shown )
            {
                frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target->target(), .changed = frame.number == 0 } );
            }
            if( frame.number == 15 )   // 出ていない間に作り直す
            {
                frame.packet.pipeline_rebuilds.push_back( { .pipeline = 0, .desc = view_text + "# 作り直し\n" } );
            }
            if( frame.number == 35 )   // 出ていない間にパラメータを変える
            {
                frame.packet.pipeline_parameters.push_back( { .id = "tonemap", .name = "bloom_strength", .value = "0.5", .pipeline = 0 } );
            }
            return frame.number < 50;
        };
        a.on_destroy = [ & ] { target.reset(); };
    } );
    CHECK( code == 0 );
    CHECK( builds_at == std::vector<int>{ 2, 4 } );   // 初めの 2 フレーム、作り直しの後に出てきた 2 フレーム
    CHECK( builds.load() == 6 );                       // パラメータの変更の後に出てきた 2 フレーム
}

TEST_CASE( "app::run: レポートの頼みは描かずに返し、GPU の時間を測る頼みはそのパイプラインのビューを数フレーム描いてから返す" )
{
    class build_counter final : public render::render_feature
    {
    public:
        explicit build_counter( std::atomic<int>& count ) : m_count( count ) {}
        void build( render::render_graph&, render::rg_blackboard&, const render::render_view& ) override { ++m_count; }

    private:
        std::atomic<int>& m_count;
    };

    app_fixture f;
    std::atomic<int> builds = 0;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { std::string( pipeline_text ) + "post_process counter test.build_counter\n" };
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 2;
    desc.features = [ & ]( render::feature_registry& registry ) {
        register_test_features( registry );
        registry.add( "test.build_counter", [ & ]( const render::feature_context& ) -> result<std::unique_ptr<render::render_feature>> {
            return std::make_unique<build_counter>( builds );
        } );
    };
    std::unique_ptr<app::view_target> target;
    std::vector<u64> drawn;
    std::vector<app::pipeline_report> reports;
    std::vector<u64> report_frames;
    int before_query = -1;
    int after_query = -1;
    int before_measure = -1;
    int graphics_submits = -1;
    std::vector<bool> vsync_changes;
    bool vsync_after = false;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        target = std::make_unique<app::view_target>( rt.device(), "panel" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            for( const app::pipeline_report& r : frame.pipeline_reports )
            {
                reports.push_back( r );
                report_frames.push_back( frame.number );
            }
            target->resize( { 16, 16 }, frame );
            frame.packet.changed = false;
            frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target->target(), .changed = false } );
            if( frame.number == 20 )
            {
                before_query = builds.load();
                frame.packet.pipeline_query = app::pipeline_request{ .pipeline = 0, .tag = 20 };   // 描かずに返す
            }
            if( frame.number == 30 )
            {
                after_query = builds.load();
                before_measure = builds.load();
                frame.packet.pipeline_query = app::pipeline_request{ .pipeline = 0, .tag = 30, .measure = true };
            }
            return frame.number < 60;
        };
        a.on_destroy = [ & ] {
            graphics_submits = test::fake( rt.device() ).count( "submit G" );
            vsync_changes = rt.swap_chain().internal().vsync_changes;
            vsync_after = rt.swap_chain().vsync();
            target.reset();
        };
    } );
    CHECK( graphics_submits == builds.load() );
    CHECK( vsync_changes == std::vector<bool>{ false, true } );   // 測っている間だけ垂直同期を切る
    CHECK( vsync_after );   // テクスチャのビューは描き終えたらすぐ送る(フレームの最後まで残さない)
    CHECK( code == 0 );
    CHECK( after_query == before_query );   // レポートの頼みでは描かない
    CHECK( std::ranges::count( drawn, 20u ) == 0 );
    REQUIRE( reports.size() == 2 );
    CHECK( reports[ 0 ].tag == 20u );
    CHECK_FALSE( reports[ 0 ].measured );
    CHECK( !reports[ 0 ].features.empty() );         // 描かなくても機能のレポートはある
    CHECK( !reports[ 1 ].graph.passes.empty() );     // 測った: 描いたグラフ
    CHECK( reports[ 1 ].tag == 30u );
    CHECK( reports[ 1 ].measured );
    // 時間が読み戻せるまで + 捨てるフレーム + 集めるフレーム(8)を描いた
    const int measure_draws = static_cast<int>( rhi::frames_in_flight + 1 + desc.measurement.warmup + desc.measurement.samples );
    CHECK( builds.load() - before_measure == measure_draws );
    CHECK( report_frames[ 1 ] > 30u );
    CHECK( std::ranges::count_if( drawn, []( u64 n ) { return n >= 30u && n < 60u; } ) == measure_draws );
}

TEST_CASE( "app::run: 測る頼みの次のパケットのレポートの頼みは、測っている間でもすぐ返す(ビューが毎フレーム描かれなくても)" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.view_pipelines = { std::string( pipeline_text ), std::string( pipeline_text ) };
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 2;
    std::unique_ptr<app::view_target> game_target;
    std::vector<app::pipeline_report> reports;
    std::vector<u64> report_frames;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        game_target = std::make_unique<app::view_target>( rt.device(), "game" );
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::pipeline_report& r : frame.pipeline_reports )
            {
                reports.push_back( r );
                report_frames.push_back( frame.number );
            }
            game_target->resize( { 16, 16 }, frame );
            frame.packet.changed = false;
            frame.packet.offscreen_views.push_back( { .pipeline = 1, .target = game_target->target(), .changed = false } );
            if( frame.number == 20 )
            {
                frame.packet.pipeline_query = app::pipeline_request{ .pipeline = 1, .tag = 20, .measure = true };
            }
            if( frame.number == 21 )
            {
                frame.packet.pipeline_query = app::pipeline_request{ .pipeline = 1, .tag = 21 };
            }
            return frame.number < 60;
        };
        a.on_destroy = [ & ] { game_target.reset(); };
    } );
    CHECK( code == 0 );
    REQUIRE( reports.size() >= 1 );
    CHECK( reports[ 0 ].tag == 21u );   // 描かずに返る頼みが先に届く
    CHECK( report_frames[ 0 ] <= 21u + rhi::frames_in_flight + 2 );
    CHECK( !reports[ 0 ].features.empty() );
}

TEST_CASE( "app::sub_windows: 開くとメインスレッドが作り、変わったフレームだけ描き、閉じると片付けて壊す。ウィンドウは最初の絵を描いてから出す" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 1;
    desc.features = []( render::feature_registry& registry ) {
        register_test_features( registry );
        app::register_ui_features( registry );   // ツールウィンドウは app::ui_pipeline で描く
    };
    app::window_id id = app::no_window;
    ui::draw_list list;
    std::vector<u64> drawn;
    u64 found_at = 0;
    u64 changed_at = 0;
    bool open_after_close = true;
    bool found_after_close = true;
    bool main_visible_at_start = true;
    bool main_visible_later = false;
    bool tool_visible_when_made = true;
    bool tool_visible_later = false;
    std::vector<std::string> errors;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            frame.packet.changed = frame.number == 0;
            if( frame.number == 0 )
            {
                main_visible_at_start = rt.window().visible();   // まだ描いていない
            }
            if( frame.number == 30 )
            {
                main_visible_later = rt.window().visible();
            }
            app::sub_windows& windows = rt.windows();
            if( frame.number == 5 )
            {
                id = windows.open( { .title = "ツール", .width = 200, .height = 100 } );
                CHECK( windows.is_open( id ) );
            }
            if( id != app::no_window && found_at == 0 && windows.find( id ) )
            {
                tool_visible_when_made = windows.find( id )->visible();
                found_at = frame.number;
                changed_at = frame.number + 10;   // 作った直後は描く(スワップチェーンを作った)。落ち着いてから変える
            }
            if( found_at != 0 && frame.number < changed_at + 20 )
            {
                frame.packet.windows.push_back( { .id = id, .ui = &list, .changed = frame.number == changed_at } );
            }
            if( frame.number == changed_at + 19 && found_at != 0 )
            {
                tool_visible_later = windows.find( id ) && windows.find( id )->visible();
            }
            if( frame.number == changed_at + 20 && found_at != 0 )
            {
                windows.close( id );
                open_after_close = windows.is_open( id );
                found_after_close = windows.find( id ) != nullptr;
            }
            return frame.number < 400 && ( found_at == 0 || frame.number < changed_at + 40 );
        };
        a.on_destroy = [ & ] { errors = test::fake( rt.device() ).errors; };
    } );
    CHECK( code == 0 );
    REQUIRE( found_at >= 5u );   // メインスレッドが作った(open() と同じフレームのこともある)
    CHECK( std::ranges::count( drawn, changed_at ) == 1 );   // 変わったフレームは描く
    CHECK( std::ranges::count_if( drawn, [ & ]( u64 n ) { return n > changed_at + 1 && n < changed_at + 20; } ) == 0 );   // 変わらなければ描かない
    CHECK_FALSE( open_after_close );
    CHECK_FALSE( found_after_close );
    CHECK( errors.empty() );
    CHECK_FALSE( main_visible_at_start );   // 作った直後の白い画面を見せない
    CHECK( main_visible_later );
    CHECK_FALSE( tool_visible_when_made );
    CHECK( tool_visible_later );
}

TEST_CASE( "app::run: runtime::debug_draw() の線があれば、changed が false でも描き続ける" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.pacing.idle_wait_ms = 1;
    desc.pacing.settle_frames = 3;
    std::vector<u64> drawn;
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        a.on_update = [ & ]( app::frame_context& frame ) {
            for( const app::render_result& r : frame.rendered )
            {
                drawn.push_back( r.frame );
            }
            frame.packet.changed = false;
            if( frame.number >= 10 && frame.number < 13 )
            {
                rt.debug_draw().line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) );
            }
            return frame.number < 40;
        };
    } );
    CHECK( code == 0 );
    CHECK( drawn == std::vector<u64>{ 0, 10, 11, 12, 13, 14 } );   // 線の最後(12)から 3 フレーム
}

TEST_CASE( "app::load_scene: cook したシーンのファイルを読んで作る。インデックスに無ければ missing、壊れていればエラー" )
{
    app_fixture f;
    std::string text;
    {
        scene::component_registry components;
        scene::register_components( components );
        entt::registry source;
        const entt::entity e = source.create();
        source.emplace<scene::entity_name>( e, "箱" );
        source.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 1.0f, 2.0f, 3.0f ) } );
        text = scene::save_scene( source, components );
    }
    test::asset_folder folder;
    folder.add( guid{ 9, 1 }, "scene", "main.nscene", std::as_bytes( std::span( text ) ) );
    const std::string broken = "{ \"format\": ";
    folder.add( guid{ 9, 2 }, "scene", "broken.nscene", std::as_bytes( std::span( broken ) ) );
    folder.finish();
    app::runtime_desc desc = f.desc();
    desc.asset_directory = folder.path();

    std::optional<app::scene_load> loaded;
    std::optional<app::scene_load> missing;
    bool broken_failed = false;
    glm::vec3 position( 0.0f );
    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        auto main = app::load_scene( rt, "test/main.nscene" );
        REQUIRE( main );
        loaded = main.value();
        auto none = app::load_scene( rt, "test/none.nscene" );
        REQUIRE( none );
        missing = none.value();
        broken_failed = !app::load_scene( rt, "test/broken.nscene" );
        const entt::entity box = scene::find_by_name( rt.scene().registry(), "箱" );
        if( box != entt::null )
        {
            position = rt.scene().registry().get<scene::transform>( box ).position;
        }
        a.on_update = []( app::frame_context& ) { return false; };
    } );
    CHECK( code == 0 );
    CHECK( loaded == app::scene_load::loaded );
    CHECK( missing == app::scene_load::missing );
    CHECK( broken_failed );
    CHECK( position == glm::vec3( 1.0f, 2.0f, 3.0f ) );
}

TEST_CASE( "app::run: 閉じる要求はアプリに聞き、false なら要求を消して続け、true なら終わる(上書きしなければ閉じる)" )
{
    app_fixture f;
    // close_requested() を上書きしたアプリ: 1 回目は断る
    class asking_app final : public app::application
    {
    public:
        explicit asking_app( app::runtime& rt ) : m_rt( rt ) {}
        bool update( app::frame_context& frame ) override
        {
            ++updates;
            if( frame.number == 2 || frame.number == 6 )
            {
                m_rt.window().request_close();
            }
            if( frame.number > 100 )
            {
                FAIL_CHECK( "閉じませんでした" );
                test::allow_message_loop_to_end();
                return false;
            }
            return true;
        }
        bool close_requested() override
        {
            ++asked;
            const bool allow = asked >= 2;
            if( allow )
            {
                test::allow_message_loop_to_end();
            }
            return allow;
        }
        int updates = 0;
        int asked = 0;

    private:
        app::runtime& m_rt;
    };
    int updates = 0;
    int asked = 0;
    const int code = app::run( f.desc(), [ & ]( app::runtime& rt ) -> result<std::unique_ptr<app::application>> {
        struct reporter final : app::application
        {
            asking_app inner;
            int& updates_out;
            int& asked_out;
            reporter( app::runtime& rt, int& u, int& a ) : inner( rt ), updates_out( u ), asked_out( a ) {}
            ~reporter() override
            {
                updates_out = inner.updates;
                asked_out = inner.asked;
            }
            bool update( app::frame_context& frame ) override { return inner.update( frame ); }
            bool close_requested() override { return inner.close_requested(); }
        };
        return std::unique_ptr<app::application>( std::make_unique<reporter>( rt, updates, asked ) );
    } );
    CHECK( code == 0 );
    CHECK( asked == 2 );
    CHECK( updates == 7 );   // 2 で断って続け、6 の次のフレームで聞いて終わる(そのフレームの update() は呼ばない)
}

TEST_CASE( "gpu_measurement: 読み戻せるまでと初めのフレームを捨て、集めたフレームから中央値を返す。測る間だけ垂直同期を切る" )
{
    auto device = test::create_fake_device();
    auto swap = device->create_swap_chain( { .width = 16, .height = 16, .vsync = true } );
    REQUIRE( swap );
    rhi::swap_chain& target = *swap.value();
    const auto frame = []( float total ) {
        return std::vector<render::rg_pass_timing>{ { .name = "a", .scope = "a", .milliseconds = total, .start_ms = 0.0f } };
    };

    app::gpu_measurement m( { .samples = 3, .warmup = 1, .without_vsync = true } );
    CHECK_FALSE( m.active() );
    CHECK_FALSE( m.drawn( frame( 1.0f ) ) );   // 測っていなければ何もしない
    m.start( { .pipeline = 1, .tag = 7, .measure = true }, target );
    CHECK( m.active() );
    CHECK( m.measuring( 1 ) );
    CHECK_FALSE( m.measuring( 0 ) );
    CHECK_FALSE( target.vsync() );

    // 読み戻せるまで(frames_in_flight + 1)と捨てる 1 フレーム。大きな時間を渡しても使わない
    for( u32 i = 0; i < rhi::frames_in_flight + 2; ++i )
    {
        CHECK_FALSE( m.drawn( frame( 100.0f ) ) );
    }
    CHECK_FALSE( m.drawn( frame( 5.0f ) ) );
    m.start( { .pipeline = 1, .tag = 8, .measure = true }, target );   // 置き換え: 数え直す。垂直同期は切ったまま(戻す先は初めの設定)
    for( u32 i = 0; i < rhi::frames_in_flight + 2; ++i )
    {
        CHECK_FALSE( m.drawn( frame( 100.0f ) ) );
    }
    CHECK_FALSE( m.drawn( frame( 3.0f ) ) );
    CHECK_FALSE( m.drawn( frame( 9.0f ) ) );
    const auto done = m.drawn( frame( 4.0f ) );   // 3・9・4 → 中央値 4
    REQUIRE( done );
    CHECK( done->request.tag == 8u );
    REQUIRE( done->timings.size() == 1 );
    CHECK( done->timings[ 0 ].milliseconds == doctest::Approx( 4.0f ) );
    CHECK_FALSE( m.active() );
    CHECK( target.vsync() );   // 戻した

    // やめても戻す。切らない設定なら触らない
    m.start( { .pipeline = 1, .tag = 9, .measure = true }, target );
    CHECK_FALSE( target.vsync() );
    m.cancel();
    CHECK( target.vsync() );
    app::gpu_measurement keep( { .without_vsync = false } );
    keep.start( { .pipeline = 0, .measure = true }, target );
    CHECK( target.vsync() );

    // そのビューを描かないフレームが続いたらやめて、頼みを返す(描けば数え直す)
    app::gpu_measurement hidden( { .samples = 3, .warmup = 1, .max_skipped = 3 } );
    hidden.start( { .pipeline = 1, .tag = 11, .measure = true }, target );
    CHECK_FALSE( hidden.skipped() );
    CHECK_FALSE( hidden.skipped() );
    CHECK_FALSE( hidden.drawn( frame( 1.0f ) ) );   // 描いた: 数え直す
    CHECK_FALSE( hidden.skipped() );
    CHECK_FALSE( hidden.skipped() );
    const auto given_up = hidden.skipped();
    REQUIRE( given_up );
    CHECK( given_up->tag == 11u );
    CHECK_FALSE( hidden.active() );
    CHECK( target.vsync() );
}

TEST_CASE( "app::physics_module: 物理のコンポーネントを登録し、シーンの物体を simulation のステージで進める(落ちる)。advance_scene が false なら止まる" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.modules.push_back( &app::physics_module::type );
    float before_pause = 0.0f;
    float after_pause = 0.0f;
    bool registered = false;
    u64 paused_at = 0;
    entt::entity ball = entt::null;

    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        rt.simulation().set_time_scale( 100.0 );   // フレームが速くても、フレームの上限までに落ちるように
        registered = rt.components().find( "collider" ) != nullptr && rt.components().find( "rigid_body" ) != nullptr;
        entt::registry& registry = rt.scene().registry();
        const entt::entity ground = registry.create();
        registry.emplace<scene::transform>( ground, scene::transform{ .position = glm::vec3( 0.0f, -0.5f, 0.0f ) } );
        registry.emplace<physics::collider>( ground, physics::collider{ .shape = physics::box_shape{ glm::vec3( 10.0f, 0.5f, 10.0f ) } } );
        ball = registry.create();
        registry.emplace<scene::transform>( ball, scene::transform{ .position = glm::vec3( 0.0f, 5.0f, 0.0f ) } );
        registry.emplace<physics::collider>( ball, physics::collider{ .shape = physics::sphere_shape{} } );
        registry.emplace<physics::rigid_body>( ball );
        a.on_update = [ & ]( app::frame_context& frame ) {
            const float y = rt.scene().registry().get<scene::transform>( ball ).position.y;
            if( paused_at == 0 && y < 4.5f )   // 落ち始めたら止める
            {
                paused_at = frame.number;
                before_pause = y;
            }
            frame.advance_scene = paused_at == 0;
            if( paused_at != 0 && frame.number == paused_at + 10 )
            {
                after_pause = y;
                return false;
            }
            return true;
        };
    } );

    CHECK( code == 0 );
    CHECK( registered );
    REQUIRE( paused_at != 0 );
    CHECK( before_pause > 0.0f );
    CHECK( after_pause == before_pause );
}

TEST_CASE( "app::physics_module: エディタの再生を止めるように、シーンを消して読み直しても続けられる" )
{
    app_fixture f;
    app::runtime_desc desc = f.desc();
    desc.modules.push_back( &app::physics_module::type );
    std::string snapshot;
    u64 restored = 0;

    const int code = run_test_app( desc, [ & ]( app::runtime& rt, test_app& a ) {
        entt::registry& registry = rt.scene().registry();
        for( int i = 0; i < 2; ++i )   // 床と、少しずらしたそのコピー
        {
            const entt::entity floor = registry.create();
            registry.emplace<scene::transform>( floor, scene::transform{ .position = glm::vec3( static_cast<float>( i ) * 1.5f, -0.5f, 0.0f ) } );
            registry.emplace<physics::collider>( floor, physics::collider{ .shape = physics::box_shape{ glm::vec3( 5.0f, 0.5f, 5.0f ) } } );
        }
        a.on_update = [ & ]( app::frame_context& frame ) {
            entt::registry& reg = rt.scene().registry();
            if( frame.number == 5 )   // 再生
            {
                snapshot = scene::save_scene( reg, rt.components() );
            }
            if( frame.number == 30 )   // 停止
            {
                rt.clear_scene();
                REQUIRE( scene::load_scene( snapshot, reg, rt.components() ) );
                restored = frame.number;
            }
            frame.advance_scene = frame.number < 30;
            return frame.number < 60;
        };
    } );
    CHECK( code == 0 );
    CHECK( restored == 30 );
}

TEST_CASE( "app::animation_module: シーンの animation_world と揺れものの world を持ち、animation・secondary_animation のステージに登録する" )
{
    app_fixture f;
    std::size_t animation_systems = 0;
    std::size_t secondary_systems = 0;
    u32 frames = 0;

    const int code = run_test_app( f.desc(), [ & ]( app::runtime& rt, test_app& a ) {   // f.desc() は animation_module を足す
        animation_systems = rt.schedule().size( scene::frame_stage::animation );
        secondary_systems = rt.schedule().size( scene::frame_stage::secondary_animation );
        a.on_update = [ & ]( app::frame_context& frame ) {
            app::animation_module& animation = rt.module<app::animation_module>();
            frames += animation.world().statistics().animated == 0 && animation.springs().statistics().entities == 0 ? 1u : 0u;
            return frame.number < 3;
        };
    } );
    CHECK( code == 0 );
    CHECK( animation_systems == 1 );
    CHECK( secondary_systems == 1 );
    CHECK( frames == 4 );   // animator の無いシーンでは何も動かさない
}

TEST_CASE( "app::animation_module: スケルトンとクリップの置き場を持ち、シーンのファイルの animator が参照するものを読んで動かす" )
{
    static constexpr guid rig_id{ 0, 40 };
    static constexpr guid lift_id{ 0, 41 };   // ルートを (0, 0, 0) → (0, 2, 0)(2 秒)
    app_fixture f( []( test::asset_folder& folder ) {
        const test::test_joint joints[] = { { "root", -1, glm::vec3( 0.0f ) }, { "tip", 0, glm::vec3( 0.0f, 1.0f, 0.0f ) } };
        folder.add( rig_id, "skeleton", "rig.nskel", test::make_skeleton_file( rig_id, joints ) );
        asset::animation_file_contents c;
        c.id = lift_id;
        c.skeleton = rig_id;
        c.duration = 2.0f;
        c.frame_count = 2;
        c.frame_stride = 3;
        c.tracks = { { 0, asset::animation_format::property::translation, 0, 0 } };
        c.frames = { 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f };
        folder.add( lift_id, "animation", "lift.nanim", asset::build_animation_file( c ) );
    } );
    auto made = app::runtime::create( f.desc() );
    REQUIRE( made );
    std::unique_ptr<app::runtime> rt = std::move( made ).value();
    app::animation_module& motion = rt->module<app::animation_module>();
    entt::registry& registry = rt->scene().registry();

    // シーンのファイルに書いて読み直す: animator のスケルトンとクリップは、モジュールが登録した読む関数でモジュールの置き場から読む
    {
        const entt::entity e = registry.create();
        registry.emplace<scene::entity_name>( e, "持ち上がる" );
        anim::animator& a = registry.emplace<anim::animator>( e, anim::animator{ .skeleton = motion.skeletons().load( rig_id ) } );
        a.play( motion.clips().load( lift_id ), { .fade = 0.0f } );
    }
    const std::string text = scene::save_scene( registry, rt->components() );
    rt->clear_scene();
    REQUIRE( scene::load_scene( text, registry, rt->components() ) );
    const entt::entity e = scene::find_by_name( registry, "持ち上がる" );
    REQUIRE( ( e != entt::null ) );
    const anim::animator& loaded = registry.get<anim::animator>( e );
    CHECK( loaded.skeleton.id() == rig_id );
    REQUIRE( loaded.layers.size() == 1 );
    CHECK( loaded.layers[ 0 ].clip.id() == lift_id );

    // 描画スレッドの代わりに置き場を最終処理する(読み込み中の数と、値を入れた回数はモジュールのもの)
    const u64 before = motion.asset_revision();
    for( int i = 0; i < 2000 && motion.loading_count() > 0; ++i )
    {
        motion.update_assets();
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    motion.update_assets();
    REQUIRE( loaded.skeleton.ready() );
    REQUIRE( loaded.layers[ 0 ].clip.ready() );
    CHECK( motion.loading_count() == 0 );
    CHECK( motion.asset_revision() > before );
    CHECK( loaded.skeleton.get() == motion.skeletons().load( rig_id ).get() );   // 同じ置き場のもの

    rt->schedule().run( scene::frame_stage::animation, scene::frame_info{ .delta_time = 1.0f } );   // animation のステージで動かす
    const anim::pose* p = registry.try_get<anim::pose>( e );
    REQUIRE( p != nullptr );
    REQUIRE( p->model().size() == 2 );
    CHECK( p->model()[ 0 ][ 3 ].y == doctest::Approx( 1.0f ) );   // 1 秒で半分(ルートが y = 1)
    CHECK( p->model()[ 1 ][ 3 ].y == doctest::Approx( 2.0f ) );

    rt->clear_scene();   // animator がスケルトンとクリップの参照を持つ
}

TEST_CASE( "app::terrain_module: 水の計算は地形を送った後に描画スレッドで始め、ビューへ渡す。地形を入れ替えるか空の setup で止まる" )
{
    app_fixture f;
    app::runtime_desc d = f.desc();
    d.modules.push_back( &app::terrain_module::type );
    auto made = app::runtime::create( d );
    REQUIRE( made );
    app::runtime& rt = *made.value();
    app::terrain_module& module = rt.module<app::terrain_module>();
    const entt::registry& registry = rt.scene().registry();
    app::frame_packet packet;
    scene::scene_delta delta;
    const auto extract = [ & ]( u64 frame, float delta_time ) {
        module.extract( { .registry = registry, .packet = packet, .packet_index = u32( frame % 2 ), .delta = delta, .frame = frame, .delta_time = delta_time } );
    };
    const auto prepared = [ & ]( u64 frame ) {
        render::render_view view;
        module.prepare_view( u32( frame % 2 ), view );
        const terrain::terrain_view* found = view.parameters.find<terrain::terrain_view>();
        return found == nullptr ? terrain::water_simulation_frame{} : found->simulation;
    };

    module.field() = terrain::height_field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f } );
    module.field().modify_water( { 0, 0, 10, 10 }, []( u32, u32, float& w ) { w = 1.0f; } );
    terrain::water_simulation_setup setup;
    setup.sources = { { .x = 5, .z = 5, .flow = 1.0f } };
    setup.water.assign( module.field().water().begin(), module.field().water().end() );
    module.set_water_simulation( std::move( setup ) );   // 地形をまだ extract() していなくても、地形の後に始める
    extract( 1, 0.25f );
    const terrain::water_simulation_frame simulation = prepared( 1 );
    REQUIRE( simulation.system != nullptr );
    CHECK( simulation.frame == 1u );
    CHECK( simulation.seconds == 0.25f );
    CHECK( simulation.system->samples_x() == 65u );
    CHECK( simulation.system->tiles().live().size() == 1u );   // fill_from: 水のあるタイル
    module.set_water_inflow_scale( 3.0f );   // 大雨
    extract( 2, 0.25f );
    REQUIRE( prepared( 2 ).system != nullptr );
    CHECK( prepared( 2 ).system->source_scale() == 3.0f );

    module.field() = terrain::height_field( { .cells_x = 32, .cells_z = 32, .spacing = 2.0f } );   // 入れ替えると止まる
    extract( 2, 0.25f );
    CHECK( prepared( 2 ).system == nullptr );

    terrain::water_simulation_setup again;
    again.sources = { { .x = 1, .z = 1, .flow = 1.0f } };
    module.set_water_simulation( std::move( again ) );
    extract( 3, 0.25f );
    CHECK( prepared( 3 ).system != nullptr );
    module.set_water_simulation( {} );
    extract( 4, 0.25f );
    CHECK( prepared( 4 ).system == nullptr );
    CHECK( module.water_snapshot() == nullptr );   // 計算が無ければスナップショットも無い(作るのは gpu_shallow_water のパス)
}

TEST_CASE( "app::terrain_module: 遠景の層を描画スレッドへ送り、穴は 1 つ内側の層の範囲、LOD の倍率は間隔の比。シーンを空にすると消す" )
{
    app_fixture f;
    app::runtime_desc d = f.desc();
    d.modules.push_back( &app::terrain_module::type );
    auto made = app::runtime::create( d );
    REQUIRE( made );
    app::runtime& rt = *made.value();
    app::terrain_module& module = rt.module<app::terrain_module>();
    const entt::registry& registry = rt.scene().registry();
    app::frame_packet packet;
    scene::scene_delta delta;
    const auto prepared = [ & ]( u64 frame ) {
        module.extract( { .registry = registry, .packet = packet, .packet_index = u32( frame % 2 ), .delta = delta, .frame = frame } );
        render::render_view view;
        module.prepare_view( u32( frame % 2 ), view );
        const terrain::terrain_view* found = view.parameters.find<terrain::terrain_view>();
        return found != nullptr ? std::optional<terrain::terrain_view>( *found ) : std::nullopt;
    };

    module.field() = terrain::height_field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f } );   // 128 m 四方
    std::vector<terrain::far_layer_source> layers;
    const terrain::cell_paint_desc band_cells{ .cells_x = 64, .cells_z = 64, .cell_size = 8.0f, .origin = { -192.0f, -192.0f } };
    layers.push_back( { .field = terrain::height_field( { .cells_x = 32, .cells_z = 32, .spacing = 16.0f, .origin = { -192.0f, -192.0f } } ),
                        .covers = { terrain::cell_paint( band_cells ), terrain::cell_paint(),   // 覆い 0、覆い 1 は無し
                                    terrain::cell_paint( { .cells_x = 8, .cells_z = 8, .cell_size = 64.0f } ),   // 覆い 2 は格子が違うので使わない
                                    terrain::cell_paint( band_cells ) } } );   // 覆い 3(砂浜など)
    layers.push_back( { .field = terrain::height_field( { .cells_x = 32, .cells_z = 32, .spacing = 64.0f, .origin = { -960.0f, -960.0f } } ) } );
    layers.emplace_back();   // 空の層は入れない
    const u64 revision = module.asset_revision();
    module.set_far_layers( std::move( layers ) );
    CHECK( module.asset_revision() != revision );
    std::optional<terrain::terrain_view> view = prepared( 1 );
    REQUIRE( view );
    REQUIRE( view->far_count == 2 );
    const terrain::terrain_far_layer& band = view->far[ 0 ];
    REQUIRE( band.terrain );
    CHECK( band.terrain->samples_x() == 33 );
    CHECK( band.terrain->tree().level_count() == 1 );
    CHECK( band.hole_min == glm::vec2( 0.0f ) );
    CHECK( band.hole_max == glm::vec2( 128.0f ) );
    CHECK( band.lod_scale == 8.0f );
    CHECK( band.terrain->has_cover( 0 ) );   // 塗りが無くても覆い 0 の格子で使う
    CHECK_FALSE( band.terrain->has_cover( 1 ) );
    CHECK_FALSE( band.terrain->has_cover( 2 ) );   // ほかの覆いと格子が違う
    CHECK( band.terrain->has_cover( 3 ) );         // 覆い 0 のほかの覆いも層ごとに持てる
    CHECK( band.terrain->cell_grid().cells_x == 64u );
    CHECK_FALSE( band.terrain->has_cells() );
    const terrain::terrain_far_layer& outer = view->far[ 1 ];
    CHECK( outer.hole_min == glm::vec2( -192.0f ) );
    CHECK( outer.hole_max == glm::vec2( 320.0f ) );
    CHECK( outer.lod_scale == 32.0f );
    CHECK_FALSE( outer.terrain->has_cover( 0 ) );

    rt.clear_scene();
    module.field() = terrain::height_field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f } );
    view = prepared( 2 );
    REQUIRE( view );
    CHECK( view->far_count == 0 );
}

TEST_CASE( "app::terrain_module: 地形を作ると描画スレッドへ全部を送り、書き換えたタイルだけを送る。描かないフレームがあっても失わない。シーンを空にすると消す" )
{
    app_fixture f;
    app::runtime_desc d = f.desc();
    d.modules.push_back( &app::terrain_module::type );
    auto made = app::runtime::create( d );
    REQUIRE( made );
    app::runtime& rt = *made.value();
    app::terrain_module& module = rt.module<app::terrain_module>();
    const entt::registry& registry = rt.scene().registry();
    app::frame_packet packet;
    scene::scene_delta delta;
    const auto extract = [ & ]( u64 frame ) {
        module.extract( { .registry = registry, .packet = packet, .packet_index = u32( frame % 2 ), .delta = delta, .frame = frame } );
    };
    const auto prepared = [ & ]( u64 frame ) {
        render::render_view view;
        module.prepare_view( u32( frame % 2 ), view );
        const terrain::terrain_view* found = view.parameters.find<terrain::terrain_view>();
        return found != nullptr ? std::optional<terrain::terrain_view>( *found ) : std::nullopt;
    };

    extract( 0 );
    CHECK( prepared( 0 ) == std::nullopt );   // 地形が無い
    const u64 revision = module.asset_revision();

    module.field() = terrain::height_field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f } );
    module.look().sea_level = 3.0f;
    extract( 1 );
    CHECK( module.asset_revision() != revision );   // 全ビューを描き直す
    std::optional<terrain::terrain_view> view = prepared( 1 );
    REQUIRE( view );
    REQUIRE( view->terrain );
    CHECK( view->terrain->samples_x() == 65 );
    CHECK( view->look.sea_level == 3.0f );
    CHECK( view->terrain->tree().level_count() == 2 );

    // 書き換えたタイルを、描かないフレーム(prepare_view が呼ばれない)をはさんでも届ける
    module.field().modify( { 40, 40, 42, 42 }, []( u32, u32, float& h ) { h = 10.0f; } );
    extract( 2 );
    extract( 3 );
    view = prepared( 3 );
    REQUIRE( view );
    CHECK( view->terrain->pending_patches() == 1 );
    CHECK( view->terrain->tree().height_range( 0, 1, 1 ).y == 10.0f );

    // tree(): extract() を待たずに書き換えを反映する(入れ替えた地形も取り違えない)
    module.field().modify( { 0, 0, 3, 3 }, []( u32, u32, float& h ) { h = 7.0f; } );
    CHECK( module.tree().height_range( 0, 0, 0 ).y == 7.0f );
    module.field() = terrain::height_field( { .cells_x = 128, .cells_z = 64, .spacing = 1.0f } );
    CHECK( module.tree().nodes_x( 0 ) == 4 );
    CHECK( module.tree().height_range( 0, 0, 0 ).y == 0.0f );

    // 見下ろすカメラの地面: 地面と水面の高いほう。重ねて描くものはビューへ渡る
    const scene::strategy_camera_ground ground = module.camera_ground();
    CHECK( ground( { 10.0f, 10.0f } ) == doctest::Approx( 0.0f ) );
    module.field().modify_water( { 0, 0, 20, 20 }, []( u32, u32, float& w ) { w = 2.5f; } );
    CHECK( ground( { 10.0f, 10.0f } ) == doctest::Approx( 2.5f ) );
    CHECK( ground( { 100.0f, 50.0f } ) == doctest::Approx( 0.0f ) );
    module.overlay().grid.visible = true;
    module.overlay().highlights[ 0 ] = { .visible = true, .min = { 8.0f, 8.0f }, .max = { 16.0f, 16.0f } };
    extract( 5 );
    const std::optional<terrain::terrain_view> with_overlay = prepared( 5 );
    REQUIRE( with_overlay );
    CHECK( with_overlay->overlay.grid.visible );
    CHECK( with_overlay->overlay.highlights[ 0 ].max == glm::vec2( 16.0f ) );

    // マスの塗り: 作ると全部、書き換えると行だけを送る
    module.cells() = terrain::cell_paint( { .cells_x = 16, .cells_z = 8, .cell_size = 8.0f } );
    extract( 6 );
    const std::optional<terrain::terrain_view> with_cells = prepared( 6 );
    REQUIRE( with_cells );
    CHECK( with_cells->terrain->has_cells() );
    CHECK( with_cells->terrain->cells_desc().cells_x == 16u );
    module.cells().set( 2, 3, 1 );
    extract( 7 );
    CHECK( prepared( 7 )->terrain->pending_cell_rows() == 1 );

    // 覆い: 塗りと同じ格子で作ると全部、書き換えると行だけを送る(塗りの変更とは別に)
    module.cover( 1 ) = terrain::cell_paint( module.cells().desc() );
    extract( 8 );
    const std::optional<terrain::terrain_view> with_cover = prepared( 8 );
    REQUIRE( with_cover );
    CHECK( with_cover->terrain->has_cover( 1 ) );
    CHECK_FALSE( with_cover->terrain->has_cover( 0 ) );
    CHECK( with_cover->terrain->has_cells() );
    module.cover( 1 ).set( 1, 1, 128 );
    extract( 9 );
    CHECK( prepared( 9 )->terrain->pending_cover_rows( 1 ) == 1 );

    // 樹冠の高さ: 覆いと同じ(別のマップとして送る)
    module.canopy() = terrain::cell_paint( module.cells().desc() );
    extract( 10 );
    const std::optional<terrain::terrain_view> with_canopy = prepared( 10 );
    REQUIRE( with_canopy );
    CHECK( with_canopy->terrain->has_canopy() );
    CHECK( with_canopy->terrain->has_cover( 1 ) );
    module.canopy().set( 3, 2, 80 );
    extract( 11 );
    CHECK( prepared( 11 )->terrain->pending_canopy_rows() == 1 );
    CHECK( prepared( 11 )->terrain->pending_cover_rows( 1 ) == 1 );   // 前の覆いの行はまだ送っていない(描いていない)

    rt.clear_scene();
    extract( 4 );
    CHECK( prepared( 4 ) == std::nullopt );
}

TEST_CASE( "app::foliage_module: 植物を入れると全部を送り、書き換えた塊だけを送る。種類と見た目はビューへ。シーンを空にすると消す" )
{
    app_fixture f;
    app::runtime_desc d = f.desc();
    d.modules.push_back( &app::foliage_module::type );
    auto made = app::runtime::create( d );
    REQUIRE( made );
    app::runtime& rt = *made.value();
    app::foliage_module& module = rt.module<app::foliage_module>();
    const entt::registry& registry = rt.scene().registry();
    app::frame_packet packet;
    scene::scene_delta delta;
    const auto extract = [ & ]( u64 frame ) {
        module.extract( { .registry = registry, .packet = packet, .packet_index = u32( frame % 2 ), .delta = delta, .frame = frame } );
    };
    const auto prepared = [ & ]( u64 frame ) {
        render::render_view view;
        module.prepare_view( u32( frame % 2 ), view );
        const terrain::foliage_view* found = view.parameters.find<terrain::foliage_view>();
        return found != nullptr ? std::optional<terrain::foliage_view>( *found ) : std::nullopt;
    };

    extract( 0 );
    CHECK_FALSE( prepared( 0 ) );   // 植物も種類も無い

    const u64 revision = module.asset_revision();
    module.set_kinds( { { .lods = { { .mesh = {} } }, .max_distance = 800.0f, .fade = 0.1f, .shadows = false } } );
    module.set().assign( std::vector<terrain::foliage_instance>( 6 ), { 0, 3, 6 } );
    module.look().lod_band = 0.25f;
    extract( 1 );
    CHECK( module.asset_revision() != revision );
    std::optional<terrain::foliage_view> view = prepared( 1 );
    REQUIRE( view );
    REQUIRE( view->foliage );
    CHECK( view->foliage->count() == 6 );
    REQUIRE( view->kinds.size() == 1 );
    CHECK( view->kinds[ 0 ].max_distance == 800.0f );
    CHECK_FALSE( view->kinds[ 0 ].shadows );
    CHECK( view->look.lod_band == 0.25f );
    CHECK( module.loading_count() == 0 );   // メッシュの無い種類は待たない

    // 書き換えた塊を、描かないフレームをはさんでも届ける
    module.set().modify_chunk( 1, []( std::span<terrain::foliage_instance> trees ) { trees[ 0 ].scale = 0.0f; } );
    extract( 2 );
    extract( 3 );
    view = prepared( 3 );
    REQUIRE( view );
    CHECK( view->foliage->pending_patches() == 1 );

    // 種類を入れ替えると kinds_revision が進む(描画の機能が種類の表を作り直す)。変わらなければそのまま
    const u64 kinds_revision = view->kinds_revision;
    CHECK( prepared( 3 )->kinds_revision == kinds_revision );
    module.set_kinds( { { .lods = { { .mesh = {} } }, .max_distance = 600.0f } } );
    extract( 3 );
    view = prepared( 3 );
    REQUIRE( view );
    CHECK( view->kinds_revision != kinds_revision );
    CHECK( view->kinds[ 0 ].max_distance == 600.0f );

    rt.clear_scene();
    extract( 4 );
    CHECK_FALSE( prepared( 4 ) );
}
