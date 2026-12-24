#include "ne/app/application.h"

#include "ne/app/gpu_work.h"
#include "ne/app/lighting.h"
#include "ne/app/sub_windows.h"
#include "ne/core/log.h"
#include "ne/platform/platform.h"
#include "ne/render/builtin_features.h"
#include "ne/render/depth_of_field.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/renderer.h"
#include "ne/scene/debug_draw.h"
#include "ne/scene/prefab.h"
#include "ne/scene/scene.h"

#include "gpu_work_frames.h"
#include "pipeline_control.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ne::app
{
    void frame_packet::look_through( const entt::registry& registry, entt::entity camera )
    {
        view = scene::view_matrix( scene::world_pose( registry, camera ) );
        lens = registry.get<scene::camera>( camera );
    }

    namespace
    {
        using clock = std::chrono::steady_clock;

        // パケットの中身(アプリが書く部分と、エンジンが入れる部分)
        struct packet_slot
        {
            frame_packet packet;
            scene::scene_delta delta;
            scene_lighting lighting;   // シーンの光のコンポーネントから(点光源の配列は描き終わるまで使う)
            u64 frame = 0;
            float time = 0.0f;
            bool engine_lines = false;   // runtime::debug_draw() の線があった(動くものとして描き続ける)
        };

        // 描画スレッドが、描く先(スワップチェーンとテクスチャのビュー)ごとに覚えること: あと描くフレームの数と、最後に描き直したときの
        // パイプラインのバージョン。描き直すのは、見た目が変わったとき(changed)か、そのパイプラインを作り直した・パラメータを変えたとき
        // (そのとき描いていなかった描く先も、次に出てきたときに)。それから settle_frames の間描く
        struct settle_state
        {
            u32 remaining = 0;
            u64 revision = 0;

            // このフレームに描くか
            bool due( bool changed, u64 pipeline_revision, u32 settle_frames ) noexcept
            {
                if( changed || revision != pipeline_revision )
                {
                    remaining = settle_frames;
                    revision = pipeline_revision;
                }
                if( remaining == 0 )
                {
                    return false;
                }
                --remaining;
                return true;
            }
        };

        class frame_loop final : non_copyable
        {
        public:
            frame_loop( runtime& rt, application& owner ) : m_runtime( rt ), m_app( owner ) {}

            void run()
            {
                m_start = clock::now();
                m_last_game = m_start;
                m_last_render = m_start;
                const auto game = [ this ]( u64 frame, u32 packet ) { return game_frame( frame, packet ); };
                const auto render_packet = [ this ]( u64 frame, u32 packet ) { render_frame( frame, packet ); };
                sub_windows& windows = m_runtime.windows();
                windows.set_waker( [ this ] { m_runtime.window().wake(); } );   // ツールウィンドウを作る・壊すためにメインスレッドを起こす
                gpu_work& work = m_runtime.gpu_work();
                gpu_work_frames::open( work, [ this ] { m_runtime.window().wake(); } );   // 頼まれたら、眠っているフレームを回す
                const auto main_tick = [ this, &windows ] {
                    show_window();
                    windows.update_main( m_runtime.window() );   // ツールウィンドウを作る・壊す(メインスレッド)
                    return !m_closing.load( std::memory_order_acquire );         // 閉じるかはゲームスレッドが決める
                };
                run_frame_pipeline( m_runtime.jobs(), { game, render_packet, main_tick } );
                m_runtime.device().wait_idle();
                gpu_work_frames::close( work );   // GPU を待ち終えたので、記録済みの頼みは終わっている
                windows.release_rendering();   // ツールウィンドウのスワップチェーン(ウィンドウより先に)
                windows.set_waker( {} );
                for( packet_slot& slot : m_slots )
                {
                    slot = {};   // 差分が持つメッシュの参照を手放す
                }
            }

            // 続けられない誤りで止まったならその文、そうでなければ空(run() の後に読む)
            const std::string& failure_message() const noexcept { return m_failure; }

        private:
            // メインスレッド: 最初の絵を Present したらウィンドウを出す(作った直後の白い画面を見せない)。描かないアプリでも
            // show_timeout が過ぎたら出す
            void show_window()
            {
                platform::window& window = m_runtime.window();
                if( window.visible() )
                {
                    return;
                }
                if( m_presented.load( std::memory_order_acquire ) || clock::now() - m_start > show_timeout )
                {
                    window.show();
                }
            }

            bool game_frame( u64 frame, u32 packet_index )
            {
                if( m_failed.load( std::memory_order_acquire ) )
                {
                    return false;
                }
                // 閉じる要求: アプリに聞く(false なら要求を消して続ける)
                if( platform::window& window = m_runtime.window(); window.close_requested() )
                {
                    window.clear_close_request();
                    if( m_app.close_requested() )
                    {
                        m_closing.store( true, std::memory_order_release );
                        return false;
                    }
                }
                // 何も描かないフレームが続いている(エディタ・ランチャーで変化が無い): 入力か idle_wait_ms まで眠る
                if( m_idle.load( std::memory_order_acquire ) && m_runtime.pacing().idle_wait_ms > 0 )
                {
                    (void)m_runtime.window().wait_for_events( std::chrono::milliseconds( m_runtime.pacing().idle_wait_ms ) );
                }
                const clock::time_point now = clock::now();
                const float time = std::chrono::duration<float>( now - m_start ).count();
                const float delta_time = std::chrono::duration<float>( now - m_last_game ).count();
                m_last_game = now;

                {
                    std::scoped_lock lock( m_results_mutex );
                    m_rendered.swap( m_pending_results );
                    m_pending_results.clear();
                    m_reports.swap( m_pending_reports );
                    m_pending_reports.clear();
                }

                packet_slot& slot = m_slots[ packet_index ];
                slot.packet = {};
                slot.engine_lines = false;
                slot.frame = frame;
                slot.time = time;
                const platform::input_state input = m_runtime.window().read_input();
                platform::gamepad_states gamepads{};
                if( platform::gamepad_service* service = m_runtime.gamepads() )
                {
                    gamepads = service->read();
                }
                m_focus.begin_frame( input, gamepads );
                const float frame_delta = frame == 0 ? 0.0f : delta_time;
                frame_context context{ .number = frame,
                                       .packet_index = packet_index,
                                       .time = time,
                                       .delta_time = frame_delta,
                                       .simulation = m_runtime.simulation().advance( frame_delta ),
                                       .input = input,
                                       .gamepads = gamepads,
                                       .focus = m_focus,
                                       .packet = slot.packet,
                                       .rendered = m_rendered,
                                       .pipeline_reports = m_reports,
                                       .viewport = window_viewport() };
                // 読み終わったプレハブを受け取り、置いたプレハブのパーツを作る(update() がパーツを見られるように、その前に)
                m_runtime.prefabs().update();
                scene::build_prefab_instances( m_runtime.scene().registry(), m_runtime.components() );
                if( !run_stages( context ) )
                {
                    return false;
                }
                m_focus.apply( m_runtime.window() );   // カーソル・IME(UI が add() したレイヤーから)
                scene::scene& world = m_runtime.scene();
                slot.delta = world.extract_changes();
                lighting_from( world.registry(), slot.lighting );
                const module_extract_context extract{ .registry = world.registry(),
                                                      .packet = slot.packet,
                                                      .packet_index = packet_index,
                                                      .delta = slot.delta,
                                                      .frame = frame,
                                                      .delta_time = context.advance_scene ? context.delta_time : 0.0f };
                m_runtime.for_each_module( [ & ]( runtime_module& added ) { added.extract( extract ); } );
                if( scene::debug_lines lines = m_runtime.debug_draw().take( frame_delta ); !lines.empty() )
                {
                    slot.engine_lines = true;
                    for( offscreen_view& view : slot.packet.offscreen_views )   // ne.debug_draw はどのビューのパイプラインにあってもよい
                    {
                        if( !view.uses_scene )
                        {
                            continue;
                        }
                        // ビューに自分の線があれば足す(エディタのツールの線はシーンのビューだけにある)
                        if( const scene::debug_lines* own = view.parameters.find<scene::debug_lines>() )
                        {
                            scene::debug_lines merged = *own;
                            merged.depth_tested.insert( merged.depth_tested.end(), lines.depth_tested.begin(), lines.depth_tested.end() );
                            merged.overlay.insert( merged.overlay.end(), lines.overlay.begin(), lines.overlay.end() );
                            view.parameters.set( std::move( merged ) );
                        }
                        else
                        {
                            view.parameters.set( lines );
                        }
                    }
                    slot.packet.parameters.set( std::move( lines ) );
                }
                if( slot.lighting.directional_lights > 1 && !m_warned_lights )
                {
                    log_warning( "シーンに平行光源が {} つあります。描画は最初の1つだけを使います", slot.lighting.directional_lights );
                    m_warned_lights = true;
                }
                return true;
            }

            glm::vec2 window_viewport() const
            {
                const auto size = m_runtime.window().client_size();
                return glm::vec2( static_cast<float>( std::max( size.width, 1u ) ), static_cast<float>( std::max( size.height, 1u ) ) );
            }

            // フレームのステージを順に回す(scene/frame_schedule.h)。update() が false なら false
            bool run_stages( frame_context& context )
            {
                const scene::frame_schedule& schedule = m_runtime.schedule();
                if( !m_app.update( context ) )
                {
                    return false;
                }
                // ステージの時間(アプリが止めていれば進めない。補間係数は止めたときのまま: 物理などの描くトランスフォームが前のステップへ戻らない)
                if( context.advance_scene )
                {
                    m_held_alpha = context.simulation.alpha;
                }
                else
                {
                    m_runtime.simulation().skip( context.simulation );   // 進めないステップは数えない(時計は止まっている)
                }
                const scene::frame_info info{ .number = context.number,
                                              .time = context.time,
                                              .delta_time = context.advance_scene ? context.delta_time : 0.0f,
                                              .simulation = context.advance_scene ? context.simulation
                                                                                  : scene::simulation_frame{ .steps = 0, .step = context.simulation.step, .alpha = m_held_alpha } };
                schedule.run( scene::frame_stage::game, info );
                schedule.run( scene::frame_stage::animation, info );
                schedule.run( scene::frame_stage::simulation, info );
                schedule.run( scene::frame_stage::secondary_animation, info );
                m_app.late_update( context );
                schedule.run( scene::frame_stage::late_game, info );
                schedule.run( scene::frame_stage::audio, info );
                return true;
            }

            void render_frame( u64, u32 packet_index )
            {
                packet_slot& slot = m_slots[ packet_index ];
                m_pipelines.apply_rebuilds( slot.packet );
                const bool scene_changed = upload_scene( slot ) || slot.engine_lines;
                m_pipelines.apply_parameters( slot.packet );   // 描かないフレームでも変更は残す
                m_pipelines.begin( slot.packet );
                const bool drew = draw_frame( slot, packet_index, scene_changed );
                if( m_failed.load() )
                {
                    return;
                }
                m_pipelines.finish( slot.packet, drew, m_drawn_pipelines );
                if( std::vector<pipeline_report> reports = m_pipelines.take_reports(); !reports.empty() )
                {
                    std::scoped_lock lock( m_results_mutex );
                    std::ranges::move( reports, std::back_inserter( m_pending_reports ) );
                }
            }

            // 描くものがあれば描く。描いたら true(頼まれた GPU の作業だけのフレームは false)
            bool draw_frame( packet_slot& slot, u32 packet_index, bool scene_changed )
            {
                // 描かなくても、頼まれた GPU の作業(app::gpu_work)のためにフレームを回す
                const bool gpu_requests = gpu_work_frames::pending( m_runtime.gpu_work() );
                if( !prepare_target( slot.packet.hdr ) )
                {
                    // 最小化などで描けない: 頼まれた作業だけは進める(最小化している間の環境のベイクなど)
                    if( gpu_requests && !m_failed.load() )
                    {
                        (void)submit_frame( slot, packet_index, false, false );
                    }
                    return false;
                }
                const frame_packet& packet = slot.packet;
                // 描くもの: テクスチャのビューは変化から settle_frames の間、スワップチェーンはそれを出すときと変わったとき。
                // GPU の時間を測っている間は、そのパイプラインのビュー(とスワップチェーン)も
                const bool any_view = choose_views( packet, scene_changed );
                const bool redraw = m_runtime.window().consume_redraw() || m_resized_now;
                const bool swap_due = m_swap_settle.due( scene_changed, m_pipelines.revision( swap_chain_pipeline ), m_runtime.pacing().settle_frames );
                const bool draw_swap = packet.changed || any_view || redraw || swap_due || m_pipelines.measuring() || pipelines_waiting();
                // ツールウィンドウ: 変わったものだけ(閉じたものはここで片付ける)
                const bool draw_windows = m_runtime.windows().prepare( m_runtime.device(), m_runtime.features(), m_runtime.shader_directory(),
                                                                      packet.windows );
                m_idle.store( !draw_swap && !draw_windows && !gpu_requests, std::memory_order_release );
                if( !draw_swap && !draw_windows && !gpu_requests )
                {
                    return false;   // GPU のフレームを始めない(画面は前の絵のまま)
                }
                return submit_frame( slot, packet_index, draw_swap, draw_windows ) && ( draw_swap || draw_windows );
            }

            // GPU のフレームを 1 つ記録して送る。頼まれた GPU の作業はいつも記録する。デバイスが失われたら false
            bool submit_frame( packet_slot& slot, u32 packet_index, bool draw_swap, bool draw_windows )
            {
                const frame_packet& packet = slot.packet;
                if( draw_swap || draw_windows )
                {
                    m_view_delta = m_last_view_time >= 0.0f ? slot.time - m_last_view_time : 0.0f;
                    m_last_view_time = slot.time;
                }
                // 先にフレームを始める(このフレーム番号を前に使ったフレームの GPU の完了を待つ。機能の build() が upload ヒープに書く前に)。
                // テクスチャに描くビューを先に、スワップチェーン(それを画像として出す UI)を最後に描く。失敗はログに出ている
                rhi::device& device = m_runtime.device();
                rhi::command_context& commands = device.begin_frame();
                // ほかのスレッドから頼まれた GPU の作業を compute キューに記録し、GPU が終えたものを知らせる
                gpu_work_frames::process( m_runtime.gpu_work(), device.frame_number(),
                                          [ & ]( const gpu_work::record_function& record ) { record( device.compute_context() ); } );
                // 変形(スキニング)は、このフレームに最初に描く「常駐描画シーンを転送する(ne.scene_upload)」ビューだけが計算する
                // (後のビューは結果を読む。転送しないビュー(マテリアルの確認など)は数えない)
                bool deform = true;
                if( draw_swap )
                {
                    render_offscreen( commands, packet_index, deform );
                }
                if( draw_windows )
                {
                    m_runtime.windows().draw( commands );
                }
                if( draw_swap )
                {
                    const rhi::swap_chain& target = m_runtime.swap_chain();
                    const float aspect = static_cast<float>( target.width() ) / static_cast<float>( target.height() );
                    (void)m_runtime.renderer().draw( commands, render::render_target::back_buffer( m_runtime.swap_chain() ), m_runtime.pipeline(),
                                                     make_view( packet_index, packet.view, packet.lens, packet.background, packet.parameters, aspect,
                                                                view_scene( 0, deform ) ),
                                                     &m_outputs );
                }
                device.end_frame();
                if( draw_swap && !m_presented.exchange( true, std::memory_order_acq_rel ) )
                {
                    m_runtime.window().wake();   // メインスレッドがウィンドウを出す
                }
                if( device.lost() )   // 戻らない(デバイスの作り直しは無い)ので、決まった順で片付けて終わる
                {
                    fail( "GPU デバイスが失われたので終わります" );
                    return false;
                }
                publish_result( slot.frame );
                return true;
            }

            // 読み込みの終わった資源を GPU へ送り、ゲームスレッドの差分を GPU シーンへ移す。描くものが変わったら true
            // (描画するインスタンスの差分があったか、読み込み中のアセットの数が変わった)
            bool upload_scene( packet_slot& slot )
            {
                m_runtime.meshes().update();     // 読み込みの終わったメッシュを GPU へ送り、参照の無いものを解放する
                m_runtime.materials().update();  // 読み込み・読み直しの終わったマテリアル(テクスチャを待つ)
                m_runtime.textures().update();   // マテリアルが手放したテクスチャもここで解放される
                m_runtime.materials().sync_textures();   // 読み直したテクスチャの新しい番号をマテリアルへ
                m_runtime.for_each_module( []( runtime_module& added ) { added.update_assets(); } );
                const bool instances = !slot.delta.empty();
                m_runtime.gpu_scene().apply( slot.delta );
                slot.delta = {};   // メッシュの参照を手放す
                const u32 loading = loading_count();
                const bool loaded = loading != m_last_loading;
                m_last_loading = loading;
                // 読み込んであるアセットの値を入れ替えた(読み直し・エディタでの編集)。インスタンスは同じでも見た目が変わる
                const u64 revision = asset_revision();
                const bool replaced = revision != m_last_asset_revision;
                m_last_asset_revision = revision;
                return instances || loaded || replaced;
            }

            // テクスチャに描くビューのうち、このフレームに描くもの(m_draw_views)を決める。どれか描くなら true
            bool choose_views( const frame_packet& packet, bool scene_changed )
            {
                m_draw_views.assign( packet.offscreen_views.size(), false );
                bool any = false;
                for( std::size_t i = 0; i < packet.offscreen_views.size(); ++i )
                {
                    const offscreen_view& o = packet.offscreen_views[ i ];
                    if( !o.target.texture )
                    {
                        continue;
                    }
                    const bool due = m_view_settle[ o.target.texture.value() ].due( o.changed || ( o.uses_scene && scene_changed ), m_pipelines.revision( o.pipeline ),
                                                                                   m_runtime.pacing().settle_frames );
                    if( due || m_pipelines.measuring( o.pipeline ) )   // GPU の時間を測っている間も
                    {
                        m_draw_views[ i ] = true;
                        any = true;
                    }
                }
                return any;
            }

            // ウィンドウの大きさと HDR をスワップチェーンへ移す。描かないフレームなら false
            bool prepare_target( bool hdr )
            {
                platform::window& window = m_runtime.window();
                rhi::swap_chain& target = m_runtime.swap_chain();
                m_resized_now = false;
                if( window.consume_resize() )
                {
                    m_resized_now = true;
                    const platform::window::size size = window.client_size();
                    if( size.width > 0 && size.height > 0 )
                    {
                        if( auto resized = target.resize( size.width, size.height ); !resized )
                        {
                            fail( resized.error().message );
                            return false;
                        }
                    }
                }
                if( window.minimized() || window.width() == 0 || window.height() == 0 )
                {
                    std::this_thread::sleep_for( std::chrono::milliseconds( 16 ) );   // 描かない間は CPU を使い過ぎない
                    return false;
                }
                target.set_hdr( hdr );
                if( auto display = target.update_display(); !display )
                {
                    fail( display.error().message );
                    return false;
                }
                return true;
            }

            // テクスチャに描くビュー(frame_packet::offscreen_views)。描いた結果は m_offscreen_outputs の同じ番号
            void render_offscreen( rhi::command_context& commands, u32 packet_index, bool& deform )
            {
                const frame_packet& packet = m_slots[ packet_index ].packet;
                m_offscreen_outputs.clear();
                m_drawn_pipelines.clear();
                m_offscreen_outputs.resize( packet.offscreen_views.size() );
                ++m_render_count;
                for( std::size_t i = 0; i < packet.offscreen_views.size(); ++i )
                {
                    const offscreen_view& o = packet.offscreen_views[ i ];
                    if( i < m_draw_views.size() && !m_draw_views[ i ] )
                    {
                        continue;   // 変わっていない(テクスチャは前の絵のまま)
                    }
                    if( o.pipeline >= m_runtime.view_pipeline_count() || !o.target.valid() || !o.target.texture )
                    {
                        if( !m_warned_views )
                        {
                            log_warning( "テクスチャに描くビューのパイプライン({})か描く先がありません(runtime_desc::view_pipelines)", o.pipeline );
                            m_warned_views = true;
                        }
                        continue;
                    }
                    render::render_target target = o.target;
                    if( m_drawn_targets.contains( target.texture.value() ) )
                    {
                        target.state = rhi::resource_state::shader_resource;   // 前に描いた(描き終えると shader_resource)
                    }
                    const float aspect = static_cast<float>( target.width ) / static_cast<float>( target.height );
                    // ビューの番号: ゲームスレッドが付けたもの(view_target::id())、無ければ描く先のテクスチャ
                    const u64 view_key = o.view_key != 0 ? o.view_key : ( u64( 1 ) << 32 ) | target.texture.value();
                    const render::scene_source source = view_scene( view_key, deform );
                    const auto drawn = m_runtime.view_renderer( o.pipeline )
                                           .draw( commands, target, m_runtime.view_pipeline( o.pipeline ),
                                                  make_view( packet_index, o.view, o.lens, o.background, o.parameters, aspect, source ),
                                                  &m_offscreen_outputs[ i ] );
                    if( drawn )
                    {
                        m_drawn_targets.insert( target.texture.value() );
                        m_drawn_pipelines.push_back( o.pipeline );
                        if( m_runtime.view_pipeline( o.pipeline ).has_type( render::builtin::scene_upload.name ) )
                        {
                            deform = false;   // 後のビューはこの変形の結果を読む
                        }
                    }
                    // 描き終えたビューはすぐ送る(フレームの最後まで残すと、GPU がビューの途中で CPU と垂直同期を待ち、
                    // パスの時刻の間が空く。早く描き終えるので、UI がこの絵を使うまでの遅れも減る)
                    (void)m_runtime.device().submit( rhi::queue_type::graphics );
                }
                // 捨てたテクスチャを忘れる(しばらく描かなくても、生きているものは shader_resource のまま。ハンドルは世代が違えば別の値)
                if( m_render_count % 120 == 0 )
                {
                    const rhi::device& device = m_runtime.device();
                    std::erase_if( m_drawn_targets, [ & ]( u32 value ) {
                        return device.texture_description( rhi::texture_handle::from_value( value ) ).width == 0;
                    } );
                    std::erase_if( m_view_settle, [ & ]( const auto& entry ) {
                        return device.texture_description( rhi::texture_handle::from_value( entry.first ) ).width == 0;
                    } );
                }
            }

            // ビューが描くシーン: ビュー(view_key。スワップチェーンは 0)ごとの LOD の状態の枠を用意する(カメラの違うビューが
            // LOD とフェードを取り合わない)。deform はこのビューで変形を計算するか
            render::scene_source view_scene( u64 view_key, bool deform )
            {
                return { .scene = &m_runtime.gpu_scene(),
                         .indirect = &m_runtime.indirect(),
                         .lod_slot = m_runtime.gpu_scene().lod_slot_for( view_key ),
                         .deform = deform };
            }

            render::render_view make_view( u32 packet_index, const glm::mat4& view_matrix, const scene::camera& lens, const std::array<float, 4>& background,
                                           const render::view_parameters& parameters, float aspect, const render::scene_source& source ) const
            {
                const packet_slot& slot = m_slots[ packet_index ];
                render::render_view view;
                view.camera = render::render_camera::from( view_matrix, lens.projection( aspect ) );
                view.light = slot.lighting.light;
                view.background = background;
                view.time = slot.time;
                view.delta_time = m_view_delta;
                view.parameters = parameters;
                view.parameters.set( source );
                view.parameters.set( render::camera_lens{ .focus_distance = lens.focus_distance,
                                                          .f_stop = lens.f_stop,
                                                          .sensor_height = lens.sensor_height } );
                if( !slot.lighting.local_lights.empty() )
                {
                    view.parameters.set( render::local_lights{ slot.lighting.local_lights } );
                }
                m_runtime.for_each_module( [ & ]( runtime_module& added ) { added.prepare_view( packet_index, view ); } );
                return view;
            }

            // 描いた結果をゲームスレッドへ渡す
            void publish_result( u64 frame )
            {
                const render::renderer& renderer = m_runtime.renderer();
                const render::gpu_scene& gpu = m_runtime.gpu_scene();
                const rhi::swap_chain& target = m_runtime.swap_chain();
                const clock::time_point end = clock::now();
                render_result out{ .frame = frame,
                                      .frame_ms = std::chrono::duration<double, std::milli>( end - m_last_render ).count(),
                                      .gpu_ms = m_runtime.device().gpu_frame_time_ms(),
                                      .passes = std::vector<render::rg_pass_timing>( renderer.pass_timings().begin(),
                                                                                     renderer.pass_timings().end() ),
                                      .graph = renderer.statistics(),
                                      .instances = gpu.instance_count(),
                                      .deformed_instances = gpu.deformed_instance_count(),
                                      .loading = loading_count(),
                                      .width = target.width(),
                                      .height = target.height(),
                                      .hdr = target.hdr(),
                                      .display = target.display() };
                out.outputs = std::exchange( m_outputs, {} );   // 描画の機能の結果
                out.offscreen_outputs = std::exchange( m_offscreen_outputs, {} );
                for_each_pipeline( [ & ]( render::render_pipeline& pipeline ) { pipeline.publish_frame( out.frame_outputs ); } );
                m_last_render = end;
                std::scoped_lock lock( m_results_mutex );
                m_pending_results.push_back( std::move( out ) );
            }

            // スワップチェーンとテクスチャのビューのパイプライン
            template<class F>
            void for_each_pipeline( F&& f )
            {
                f( m_runtime.pipeline() );
                for( u32 i = 0; i < m_runtime.view_pipeline_count(); ++i )
                {
                    f( m_runtime.view_pipeline( i ) );
                }
            }

            // 終わっていない仕事(読み戻しなど)のある機能がある(描くものが無くてもフレームを回す)
            bool pipelines_waiting()
            {
                bool any = false;
                for_each_pipeline( [ & ]( const render::render_pipeline& pipeline ) { any = any || pipeline.waiting(); } );
                return any;
            }

            u32 loading_count()
            {
                u32 count = m_runtime.meshes().loading_count() + m_runtime.materials().loading_count() + m_runtime.textures().loading_count();
                m_runtime.for_each_module( [ & ]( runtime_module& added ) { count += added.loading_count(); } );
                return count;
            }

            // 読み込んであるアセットの値を入れた・入れ替えた回数(描画スレッド。メッシュは読み直さないので数えない)
            u64 asset_revision()
            {
                u64 revision = m_runtime.materials().revision() + m_runtime.textures().revision();
                m_runtime.for_each_module( [ & ]( runtime_module& added ) { revision += added.asset_revision(); } );
                return revision;
            }

            // 続けられない誤りでループを止める。最初の文だけを覚える(run() の後に failure_message() で読む)
            void fail( const std::string& message )
            {
                log_error( "{}", message );
                if( !m_failed.exchange( true, std::memory_order_acq_rel ) )
                {
                    m_failure = message;
                }
            }

            runtime& m_runtime;
            application& m_app;
            std::array<packet_slot, frame_packet_count> m_slots;
            clock::time_point m_start;
            clock::time_point m_last_game;     // ゲームスレッド
            float m_held_alpha = 0.0f;         // ゲームスレッド: 最後に進めたフレームの補間係数(止めている間のステージに渡す)
            clock::time_point m_last_render;   // 描画スレッド
            float m_last_view_time = -1.0f;    // 描画スレッド
            float m_view_delta = 0.0f;         // 描画スレッド: このフレームのビューの delta_time
            render::view_outputs m_outputs;   // 描画スレッド: 機能の結果(毎フレーム render_result に移して空にする)
            std::vector<render::view_outputs> m_offscreen_outputs;   // 描画スレッド: テクスチャに描いたビューの結果
            std::unordered_set<u32> m_drawn_targets;        // 描画スレッド: 描いたことのある(今は shader_resource の)テクスチャのハンドルの値
            u64 m_render_count = 0;                         // 描画スレッド
            std::unordered_map<u32, settle_state> m_view_settle;   // 描画スレッド: テクスチャのビューの描く先(ハンドルの値)ごと
            std::vector<bool> m_draw_views;                 // 描画スレッド: このフレームに描くテクスチャのビュー
            std::vector<u32> m_drawn_pipelines;             // 描画スレッド: このフレームに描いたテクスチャのビューのパイプライン
            settle_state m_swap_settle;                     // 描画スレッド: スワップチェーン
            pipeline_control m_pipelines{ m_runtime };      // 描画スレッド: パイプラインの作り直し・パラメータ・状態と GPU の時間
            u32 m_last_loading = 0;                         // 描画スレッド: 前のフレームの読み込み中の数
            u64 m_last_asset_revision = 0;                  // 描画スレッド: 前のフレームの asset_revision()
            bool m_resized_now = false;                     // 描画スレッド: このフレームにウィンドウの大きさが変わった
            std::atomic<bool> m_idle = false;               // 描画スレッドが最後のフレームで何も描かなかった(ゲームスレッドが眠る)
            bool m_warned_views = false;                    // 描画スレッド
            std::atomic<bool> m_failed = false;
            std::string m_failure;   // 最初に fail() に渡した文(書くのは最初の 1 回だけ。読むのはスレッドを join した後)
            std::atomic<bool> m_presented = false;   // 描画スレッドがスワップチェーンを 1 度 Present した(メインスレッドがウィンドウを出す)
            static constexpr std::chrono::milliseconds show_timeout{ 1000 };
            std::atomic<bool> m_closing = false;   // アプリが閉じてよいと答えた(メインスレッドが見る)
            bool m_warned_lights = false;      // ゲームスレッド
            input_focus m_focus;               // ゲームスレッド

            std::mutex m_results_mutex;
            std::vector<render_result> m_pending_results;   // 描画スレッドが足し、ゲームスレッドが受け取る
            std::vector<render_result> m_rendered;          // ゲームスレッド: このフレームの update() に渡す
            std::vector<pipeline_report> m_pending_reports;   // 描画スレッドが足し、ゲームスレッドが受け取る
            std::vector<pipeline_report> m_reports;           // ゲームスレッド: このフレームの update() に渡す
        };
    }

    int run( const runtime_desc& desc, application_factory create )
    {
        auto created = runtime::create( desc );
        if( !created )
        {
            log_error( "{}", created.error().message );
            platform::show_error( desc.window.title, created.error().message );
            return 1;
        }
        std::unique_ptr<runtime> rt = std::move( created ).value();

        auto instance = create( *rt );
        if( !instance )
        {
            log_error( "{}", instance.error().message );
            platform::show_error( desc.window.title, instance.error().message );
            return 1;
        }

        std::string failed_with;   // 実行中の続けられない誤り(片付けた後に見せる)
        {
            frame_loop loop( *rt, *instance.value() );
            loop.run();
            failed_with = loop.failure_message();
        }

        rt->device().wait_idle();
        rt->clear_scene();   // アプリが持つアセットの置き場より先に、参照するコンポーネントを消す
        rt->gpu_scene().apply( rt->scene().extract_changes() );
        rt->schedule().clear();            // 登録した関数はアプリの world を参照している
        instance.value().reset();
        rt.reset();
        if( !failed_with.empty() )
        {
            platform::show_error( desc.window.title, failed_with );
            return 1;
        }
        return 0;
    }
}
