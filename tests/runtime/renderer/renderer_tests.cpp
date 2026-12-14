// renderer と描画の機能の土台: 既定のパイプライン、compile() の結果の使い回し、前のフレームのカメラ、ジッター、フレームをまたぐリソース、機能の組み合わせ、view_parameters / view_outputs

#include "renderer_fixture.h"

#include "ne/app/standard_pipeline.h"
#include "ne/app/view_target.h"
#include "ne/core/log.h"
#include "ne/rhi/unique_handle.h"

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "既定のパイプラインを数フレーム描ける" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    fake.timer_milliseconds.assign( rhi::max_gpu_timers, 0.25f );
    for( int frame = 0; frame < 4; ++frame )
    {
        render( *pipeline );
    }
    const rg_statistics& stats = frame_renderer.statistics();
    MESSAGE( stats.passes << " パス、" << stats.barriers << " バリア、非同期 " << stats.async_passes << " パス、待機 " << stats.queue_waits );
    CHECK( stats.async_passes > 0 );
    CHECK( fake.count( "execute_indirect" ) == 8 );   // 深度のプリパスと GBuffer(それぞれ普通の組とフェード中の組)と 4 つのカスケード
    CHECK( fake.has( "draw 3" ) );                     // 出力変換
    CHECK_FALSE( frame_renderer.pass_timings().empty() );
}

TEST_CASE_FIXTURE( renderer_fixture, "標準のパイプライン(app::standard_pipeline)を作って描ける" )
{
    const auto pipeline = create_pipeline( app::standard_pipeline );
    for( int frame = 0; frame < 3; ++frame )
    {
        render( *pipeline );
    }
    CHECK( fake.has( "draw 3" ) );   // 出力変換
}

TEST_CASE_FIXTURE( renderer_fixture, "UI だけのパイプライン(app::ui_pipeline)を、シーンなしで作って描ける" )
{
    with_scene = false;
    const auto pipeline = create_pipeline( app::ui_pipeline );
    for( int frame = 0; frame < 3; ++frame )
    {
        render( *pipeline );
    }
    CHECK( fake.has( "draw 3" ) );                       // 出力変換(背景色の scene_color から)
    CHECK( fake.count( "execute_indirect" ) == 0 );      // シーンは描かない
}

TEST_CASE_FIXTURE( renderer_fixture, "カメラが動いても、4フレーム目からはレンダーグラフの compile() の結果を使い回す" )
{
    // 光、影を落とす光、DOF、輪郭線を含む機能の組み合わせ
    const auto pipeline = create_pipeline( R"(
prepare        scene_upload   ne.scene_upload
opaque         opaque         ne.gbuffer
after_opaque   gtao           ne.gtao
after_opaque   shadows        ne.directional_shadows
after_opaque   light_clusters ne.light_clusters
after_opaque   local_shadows  ne.local_shadows
lighting       lighting       ne.lighting
after_lighting taa            ne.taa
post_process   depth_of_field ne.depth_of_field
post_process   motion_blur    ne.motion_blur
post_process   bloom          ne.bloom
post_process   exposure       ne.exposure
output         tonemap        ne.tonemap
output         outline        ne.outline
output         output         ne.output
)" );
    lights.push_back( { .position = glm::vec3( 0, 2, -5 ), .cast_shadows = true, .shadow_key = 1 } );
    lens = camera_lens{ .focus_distance = 5.0f, .f_stop = 2.8f };
    outline = selection_outline{ .entities = { *scene.registry().view<scene::mesh_renderer>().begin() } };
    // 最初のフレームは常駐描画シーンの転送と光の影の作成があるので、2 フレーム目は宣言が違う。3 フレーム目は宣言が同じでも、
    // 最初のフレームだけで使った実体を捨てた(プールの番号がずれた)ので作り直す
    for( int frame = 0; frame < 8; ++frame )
    {
        CAPTURE( frame );
        render( *pipeline, glm::vec3( 0.1f * static_cast<float>( frame ), 5, 10 ) );
        CHECK( frame_renderer.statistics().reused_plan == ( frame >= 3 ) );
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "renderer は前のフレームのカメラとフレームの数を渡し、reset_history() で前のカメラを今と同じにする" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    std::vector<render_view> views;
    auto recorder = std::make_unique<view_recorder>( views, fake );
    view_recorder& recorded = *recorder;
    pipeline->set( render_phase::after_opaque, "recorder", std::move( recorder ) );

    render( *pipeline, glm::vec3( 0, 5, 10 ) );
    render( *pipeline, glm::vec3( 1, 5, 10 ) );
    frame_renderer.reset_history();
    render( *pipeline, glm::vec3( 2, 5, 10 ) );

    REQUIRE( views.size() == 3 );
    CHECK( views[ 0 ].previous_camera.position == views[ 0 ].camera.position );   // 最初のフレーム
    CHECK( views[ 1 ].previous_camera.position == views[ 0 ].camera.position );
    CHECK( views[ 2 ].previous_camera.position == views[ 2 ].camera.position );   // reset_history() の後
    CHECK( views[ 0 ].frame_index == 0 );
    CHECK( views[ 2 ].frame_index == 2 );
    CHECK( views[ 0 ].history_reset );
    CHECK_FALSE( views[ 1 ].history_reset );
    CHECK( views[ 2 ].history_reset );
    CHECK( recorded.motion_vectors );   // ne.gbuffer が motion_vectors を書く
    // build() は begin_frame() の後(このフレーム番号を前に使ったフレームの GPU を待った後)。ne.ui は build() で
    // フレームごとの upload ヒープの領域に書くので、前だと GPU が読んでいる途中の中身を書き換える
    CHECK( recorded.built_in_frame );
}

TEST_CASE( "set_jitter は NDC をちょうど 2 × ピクセル / 大きさ だけずらし、ジッターなしの行列は変えない" )
{
    render_camera camera = render_camera::from( glm::lookAt( glm::vec3( 0, 2, 5 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ),
                                                math::perspective_reversed_z( glm::radians( 60.0f ), 2.0f, 0.1f ) );
    const glm::mat4 unjittered = camera.unjittered_view_projection;
    camera.set_jitter( glm::vec2( 0.25f, -0.5f ), 200, 100 );
    for( const glm::vec4 p : { glm::vec4( 0.3f, 0.1f, -1.0f, 1.0f ), glm::vec4( -2.0f, 1.0f, -20.0f, 1.0f ) } )
    {
        const glm::vec4 a = unjittered * p;
        const glm::vec4 b = camera.view_projection * p;
        CHECK( b.x / b.w - a.x / a.w == doctest::Approx( 2.0f * 0.25f / 200.0f ) );
        CHECK( b.y / b.w - a.y / a.w == doctest::Approx( 2.0f * 0.5f / 100.0f ) );   // 下が正なので NDC では上へ
        CHECK( b.z / b.w == doctest::Approx( a.z / a.w ) );                          // 深度は変わらない
    }
    CHECK( camera.unjittered_view_projection == unjittered );
}

namespace
{
    // フレームをまたぐバッファを毎フレーム書き、前の中身があったか(valid)を記録する
    class persistent_probe final : public render_feature
    {
    public:
        explicit persistent_probe( std::vector<bool>& valid ) : m_valid( valid ) {}
        void build( render_graph& graph, rg_blackboard&, const render_view& ) override
        {
            const rg_persistent_buffer state = graph.persistent_buffer( "state", { 16 } );
            m_valid.push_back( state.valid );
            struct pass_data
            {
            };
            graph.add_pass<pass_data>(
                "probe", queue_type::graphics, [ & ]( rg_builder& builder, pass_data& ) { builder.write( state.buffer ); },
                []( const pass_data&, rg_context& ) {} );
        }

    private:
        std::vector<bool>& m_valid;
    };
}

TEST_CASE_FIXTURE( renderer_fixture, "フレームをまたぐリソースは、reset_history() の後のフレームだけ前の中身を使わない" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    std::vector<bool> valid;
    pipeline->set( render_phase::after_lighting, "probe", std::make_unique<persistent_probe>( valid ) );
    render( *pipeline );
    render( *pipeline );
    frame_renderer.reset_history();
    render( *pipeline );
    render( *pipeline );
    CHECK( valid == std::vector<bool>{ false, true, false, true } );
}

TEST_CASE_FIXTURE( renderer_fixture, "機能の組み合わせとパラメータを変えても描ける" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    const std::pair<std::string_view, std::string_view> settings[][ 2 ] = {
        { { "gtao", "half_resolution=true" }, { "gtao", "denoise_passes=0" } },
        { { "shadows", "cascades=1" }, { "shadows", "depth_bias=-20" } },
        { { "exposure", "mode=manual" }, { "tonemap", "mode=none" } },
        { { "bloom", "levels=1" }, { "gtao", "quality=ultra" } },
    };
    for( const auto& pair : settings )
    {
        for( const auto& [ feature, setting ] : pair )
        {
            const std::size_t equal = setting.find( '=' );
            REQUIRE( pipeline->set_parameter( feature, setting.substr( 0, equal ), setting.substr( equal + 1 ) ) );
        }
        render( *pipeline );
    }

    SUBCASE( "非同期コンピュートとエイリアシングを止める" )
    {
        frame_renderer.set_async_compute( false );
        frame_renderer.set_aliasing( false );
        render( *pipeline );
        CHECK( fake.count( "submit" ) == 0 );
    }
    SUBCASE( "AO・ブルーム・露出を外す" )
    {
        for( const std::string_view id : { "gtao", "bloom", "exposure" } )
        {
            REQUIRE( pipeline->remove( id ) );
        }
        render( *pipeline );
    }
    SUBCASE( "AO のデバッグ表示を加える" )
    {
        REQUIRE( pipeline->add( render_phase::post_process, "debug_ao", "ne.debug.ambient_occlusion" ) );
        render( *pipeline );
    }
}

TEST_CASE( "view_parameters: 型で引き、無ければ既定の値。コピーしたビューでも同じ値、set は置き換える" )
{
    render_view view;
    CHECK( view.parameters.find<lod_settings>() == nullptr );
    CHECK( view.parameters.get<lod_settings>().pixel_error == 1.0f );   // 既定
    view.parameters.set( lod_settings{ .pixel_error = 3.0f } );
    view.parameters.set( output_settings{ .peak = 800.0f } );
    CHECK( view.parameters.get<lod_settings>().pixel_error == 3.0f );
    CHECK( view.parameters.get<output_settings>().peak == 800.0f );
    CHECK( view.parameters.find<ui::ui_overlay>() == nullptr );
    const render_view copy = view;
    view.parameters.set( lod_settings{ .pixel_error = 5.0f } );   // 置き換える(コピーは前の値のまま)
    CHECK( view.parameters.size() == 2 );
    CHECK( view.parameters.get<lod_settings>().pixel_error == 5.0f );
    CHECK( copy.parameters.get<lod_settings>().pixel_error == 3.0f );
}

TEST_CASE_FIXTURE( renderer_fixture, "scene_source を入れなければ、シーンを描く機能は何もしない(カリングも間接描画も無い)" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    render( *pipeline );
    CHECK( fake.count( "execute_indirect" ) > 0 );

    with_scene = false;
    render( *pipeline );   // エラーにならず、ライティングと出力だけが動く
    CHECK( fake.count( "execute_indirect" ) == 0 );

    with_scene = true;
    render( *pipeline );
    CHECK( fake.count( "execute_indirect" ) > 0 );
}

TEST_CASE( "unique_memory: 所有者が消えると GPU メモリを解放する(作り直しでは前のものを解放する)" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::fake_device& fake = test::fake( *device );
    {
        rhi::unique_memory memory( *device, device->create_memory( 1 << 16, rhi::memory_category::buffers ).value() );
        CHECK( fake.live_memories == 1 );
        memory = rhi::unique_memory( *device, device->create_memory( 1 << 17, rhi::memory_category::buffers ).value() );
        CHECK( fake.live_memories == 1 );
        CHECK( memory );
    }
    CHECK( fake.live_memories == 0 );
}

TEST_CASE( "view_outputs: 型で引き、get() は無ければ作り、const の find() も同じものを返し、clear() で空になる" )
{
    view_outputs outputs;
    CHECK( outputs.empty() );
    CHECK( outputs.find<pick_hits>() == nullptr );
    outputs.get<pick_hits>().hits.push_back( { .id = 3 } );
    outputs.get<pick_hits>().hits.push_back( { .id = 4 } );   // 同じものに足す
    const view_outputs& read = outputs;
    REQUIRE( read.find<pick_hits>() != nullptr );
    CHECK( read.find<pick_hits>() == outputs.find<pick_hits>() );
    CHECK( read.find<pick_hits>()->hits.size() == 2 );
    CHECK( read.find<lod_settings>() == nullptr );
    outputs.clear();
    CHECK( outputs.empty() );
}

TEST_CASE_FIXTURE( renderer_fixture, "draw(): テクスチャの描く先に描き、shader_resource に戻す。2つの renderer が1つのフレームを分け合える" )
{
    const auto scene_pipeline = create_pipeline( app::standard_pipeline );
    const auto ui_pipeline = create_pipeline( app::ui_pipeline );
    renderer back_renderer{ *device };
    app::view_target target( *device, "test_view" );
    platform::input_state input;
    app::input_focus focus;
    app::frame_packet packet;
    target.resize( { 200, 120 }, app::frame_context{ .input = input, .focus = focus, .packet = packet } );
    REQUIRE( target.valid() );
    const std::string name = rhi::fake_name( target.texture() );

    render_view scene_view;
    scene_view.camera = render_camera::from( glm::lookAt( glm::vec3( 0, 5, 10 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ),
                                             math::perspective_reversed_z( glm::radians( 50.0f ), 200.0f / 120.0f, 0.1f ) );
    scene_view.delta_time = 1.0f / 60.0f;
    scene_view.parameters.set( scene_source{ &gpu, indirect.get() } );
    render_view ui_view;
    ui_view.delta_time = 1.0f / 60.0f;

    for( int frame = 0; frame < 3; ++frame )
    {
        gpu.apply( scene.extract_changes() );
        render_target offscreen = target.target();
        if( frame > 0 )
        {
            offscreen.state = rhi::resource_state::shader_resource;   // 前のフレームで描いた(フレームループが覚えておく)
        }
        fake.log.clear();
        rhi::command_context& commands = device->begin_frame();
        const result<void> drawn = frame_renderer.draw( commands, offscreen, *scene_pipeline, scene_view );
        REQUIRE_MESSAGE( drawn, ( drawn ? std::string() : drawn.error().message ) );
        const result<void> composed = back_renderer.draw( commands, render_target::back_buffer( *swap_chain ), *ui_pipeline, ui_view );
        REQUIRE_MESSAGE( composed, ( composed ? std::string() : composed.error().message ) );
        device->end_frame();

        CHECK_MESSAGE( fake.errors.empty(), fake.errors.front() );
        const auto& record = fake.textures.at( target.texture().value() );
        CHECK( record.state == rhi::resource_state::shader_resource );
        const std::size_t offscreen_pass = fake.find_prefix( "begin " + name );
        const std::size_t back_pass = fake.find_prefix( "begin BB" );
        REQUIRE( offscreen_pass != std::string::npos );
        REQUIRE( back_pass != std::string::npos );
        CHECK( offscreen_pass < back_pass );   // 記録した順(テクスチャを UI が読む前に描く)
    }
    CHECK( frame_renderer.statistics().passes > back_renderer.statistics().passes );   // 履歴と統計は renderer ごと
}

TEST_CASE( "view_target: 大きさを変えた前のテクスチャは、それを使ったフレームを描き終えるまで破棄しない" )
{
    const std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::fake_device& fake = test::fake( *device );
    platform::input_state input;
    app::input_focus focus;
    app::frame_packet packet;
    std::vector<app::render_result> rendered;
    const auto frame = [ & ]( u64 number ) {
        return app::frame_context{ .number = number, .input = input, .focus = focus, .packet = packet, .rendered = rendered };
    };
    app::view_target target( *device, "test_view" );
    target.resize( { 64, 32 }, frame( 0 ) );
    const rhi::texture_handle first = target.texture();
    REQUIRE( first );

    target.resize( { 80, 32 }, frame( 5 ) );   // フレーム 4 までのパケットは first を指すかもしれない
    CHECK( target.texture() != first );
    CHECK( target.size() == glm::uvec2( 80, 32 ) );
    CHECK( fake.textures.contains( first.value() ) );

    rendered.push_back( {} );
    rendered.back().frame = 4;
    target.resize( { 80, 32 }, frame( 6 ) );
    CHECK( fake.textures.contains( first.value() ) );   // まだ(フレーム 5 は描いていない)
    rendered.clear();
    target.resize( { 80, 32 }, frame( 7 ) );            // 描き終えた番号は覚えている
    CHECK( fake.textures.contains( first.value() ) );
    rendered.push_back( {} );
    rendered.back().frame = 5;
    target.resize( { 80, 32 }, frame( 8 ) );
    CHECK_FALSE( fake.textures.contains( first.value() ) );
    CHECK( fake.textures.contains( target.texture().value() ) );
}

