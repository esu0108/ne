#include "ne/editor/editor_app.h"

#include "ne/app/nav_module.h"
#include "ne/audio/audio_device.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/editor/selection.h"
#include "ne/editor/user_settings.h"
#include "ne/nav/nav_world.h"
#include "ne/platform/platform.h"
#include "ne/platform/window.h"
#include "ne/scene/scene.h"

#include "console_panel.h"
#include "editor_assets.h"
#include "editor_camera.h"
#include "document_support.h"
#include "editor_command_table.h"
#include "editor_commands.h"
#include "editor_documents.h"
#include "editor_frame.h"
#include "editor_pipeline.h"
#include "editor_project.h"
#include "editor_ui.h"
#include "editor_workspaces.h"
#include "entity_label.h"
#include "log_buffer.h"
#include "environment_capture_tool.h"
#include "lightmap_tool.h"
#include "nav_tool.h"
#include "pipeline_workspace.h"
#include "play_controller.h"
#include "scene_viewport.h"
#include "status_display.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    namespace
    {
        // エディタの隣の editor_project.txt(CMake の ne_deploy_editor( SOURCE_ASSETS … CODE … ))
        std::filesystem::path editor_project_file()
        {
            return platform::executable_directory() / "editor_project.txt";
        }

        std::optional<float> aspect_of( const std::optional<ui::rect>& area )
        {
            if( !area || area->width() < 1.0f || area->height() < 1.0f )
            {
                return std::nullopt;
            }
            return area->width() / area->height();
        }

        // エディタのアプリ: ウィジェットを持ち、1 フレームの段階を順に呼ぶ
        class editor_application final : public app::application
        {
        public:
            struct options
            {
                play_session::start_function start;          // 空なら再生できない
                std::function<result<void>()> build_scene;   // シーンのファイルが無いときにシーンを作る(空なら作らない)
                std::filesystem::path scene_path;            // シーンのファイル(空なら保存できない)
                bool scene_wanted = false;                   // ゲームがシーンのファイルを使う(保存先が無ければステータスバーに出す)
                std::string title;                           // ウィンドウの題(未保存なら ● を付ける)
                std::string game_pipeline;                   // ゲームのパイプラインの定義(runtime_desc::pipeline)
                std::filesystem::path ui_path;               // ゲームの UI のファイル(.nui。UI のワークスペースが開く。空なら無し)
                std::vector<std::string> languages;          // ゲームが対応する言語(最初が頼りの言語)
                user_settings settings;
                log_buffer* log = nullptr;                   // コンソールのログ(run_editor() が app::run() より先に作る)
                audio::audio_device* audio_output = nullptr;   // 試聴とプレイするシーンが分け合う音のデバイス(run_editor() が作る)
                editor_project project;                      // エディタの隣の editor_project.txt(元のアセットとコードのフォルダ)
            };

            static result<std::unique_ptr<app::application>> create( app::runtime& rt, options o )
            {
                std::function<result<void>()> build = std::move( o.build_scene );
                std::unique_ptr<editor_application> editor_app( new editor_application( rt, std::move( o ) ) );
                if( auto ready = editor_app->prepare_scene( build ); !ready )
                {
                    return ready.error();
                }
                return std::unique_ptr<app::application>( std::move( editor_app ) );
            }

            // 段階の順: 入力(外枠・確認・パネル)→ シーン → コマンド → 描く → ゲーム → 元に戻す・シーンのファイル
            bool update( app::frame_context& frame ) override
            {
                m_ui.update_fonts();
                platform::window& window = m_rt.window();
                const glm::vec2 viewport = editor_ui::viewport( window );
                const float scale = m_ui.scale( window );
                m_frame_input = &frame.input;
                editor_shell& shell = m_ui.shell();
                game_viewport& game = m_play.game();
                const play_session& play = m_play.session();

                // パネルの四角は前のフレームのレイアウト(外枠の begin_frame() の前に読む)
                const std::optional<ui::rect> scene_area = shell.scene_area();
                game.prepare( frame, shell.game_area() );

                // 1. 入力: 外枠(メニュー・ドッキング・タイトルバー)・確認・パネル
                m_documents.choose_history( frame.input );
                m_ui.begin_frame( frame );
                if( const auto chosen = m_ui.dialog().chosen(); chosen && m_documents.manager().answer( *chosen ) )
                {
                    window.request_close();   // 次の要求は通る
                }
                process_panels( frame, scale );
                m_ui.order_input( frame );
                game.update_input( frame.input, shell.root().pointer_free() );
                shell.set_game_input( game.input_active() );

                // 2. シーン: 3D の画面に渡すのは、ポインタがシーンのパネルの中身の上にあって、どの UI も使っていないときだけ
                m_scene.update( frame,
                                { .area = scene_area,
                                  .viewport = viewport,
                                  .scale = scale,
                                  .pointer_over = shell.scene_pointer(),
                                  .keyboard_taken = !shell.root().keyboard_free() || typing() || game.input_active(),
                                  .game_aspect = aspect_of( shell.game_area() ) },
                                m_selection );

                // 3. コマンド: キー・メニューとタイトルバーのボタン・アセットのパネルからの頼み・ウィンドウのボタン
                m_commands.handle_keys( keys(), key_stage::tools );
                m_commands.run( shell.commands() );
                m_assets.handle_requests( m_scene, m_selection );
                apply_window_action( shell.window_action() );

                // 4. 描く: ライトマップのベイク(シーンのビューに頼む)→ シーンのツール → ステータスバー → 並べて描く
                if( play.playing() && m_lightmaps.baking() )
                {
                    m_lightmaps.cancel();
                }
                if( play.playing() && m_captures.capturing() )
                {
                    m_captures.cancel();
                }
                m_captures.update( frame );   // 環境マップを撮る面をテクスチャに描かせる
                if( m_lightmaps.update( frame.rendered, m_scene.view_parameters() ) )
                {
                    m_scene.request_draw();
                }
                shell.set_scene_image( m_scene.image(), m_scene.image_size() );
                m_selection.validate( m_rt.scene().registry() );
                m_scene.finish( frame, m_selection );
                m_status.update( frame.delta_time, frame.rendered, status() );
                m_ui.finish_frame( frame, window );

                // 5. ゲーム(元のファイルが変わっていれば、ゲームの update() の前に知らせる)
                m_assets.poll_sources( frame.delta_time );
                if( play.stop_requested() )
                {
                    m_play.stop();   // ゲームが update() で false を返した
                }
                game.run( frame, m_scene.scene_changed() );
                m_support.preview_targets().update( frame );   // 閉じたタブの描く先を、描き終えてから捨てる
                m_documents.manager().submit_views( frame );     // マテリアルの確認の球
                shell.set_game_image( game.image(), game.size() / scale );
                shell.set_play_state( play.can_play(), play.playing(), play.state() == play_state::paused );

                // 6. 開いている対象: 元に戻すの記録・ファイルの状態
                track_history( frame.delta_time );
                m_documents.show_state( m_commands );
                show_tool_state();
                m_support.update();   // ランタイム設定が替わったら、ほかのワークスペースのパネルのパイプラインを替える
                m_support.preview().exchange( frame.packet, frame.pipeline_reports );   // 編集しているパイプラインを映す・レポートを受け取る
                frame.packet.background = { 0.07f, 0.075f, 0.09f, 1.0f };
                frame.advance_scene = play.running();   // 編集と一時停止の間は、動き・物理などの段を進めない
                return true;   // 終わるのはウィンドウを閉じたとき(Esc はギズモの取り消し)
            }

            // 閉じる要求: 保存していない変更があれば確認する(プレイしていれば先に止めてシーンを戻す)
            bool close_requested() override
            {
                if( m_play.session().playing() )
                {
                    m_play.stop();
                }
                return m_documents.manager().request_close();
            }

            void late_update( app::frame_context& frame ) override { m_play.game().late_update( frame ); }

        private:
            explicit editor_application( app::runtime& rt, options o )
                : m_rt( rt ),
                  m_log( *o.log ),
                  m_ui( rt.jobs(), std::move( o.settings ) ),
                  m_project( std::move( o.project ) ),
                  m_console( { .doc = m_ui.shell().doc(),
                               .input = m_ui.shell().input(),
                               .content = m_ui.shell().panel_content( panels::console ),
                               .texts = m_ui.texts(),
                               .log = *o.log,
                               .clipboard = &m_ui.clipboard() } ),
                  m_scene( { .device = rt.device(),
                             .registry = rt.scene().registry(),
                             .components = rt.components(),
                             .doc = m_ui.shell().doc(),
                             .content = m_ui.shell().panel_content( panels::scene ) } ),
                  m_pipelines( m_ui.shell().doc(), m_ui.shell().input(), m_ui.shell().panel_content( panels::profiler ), m_ui.texts() ),
                  m_support( { .rt = rt,
                               .project = m_project,
                               .texts = m_ui.texts(),
                               .game_pipeline = std::move( o.game_pipeline ),
                               .languages = std::move( o.languages ),
                               .audio_output = *o.audio_output,
                               .preview_volume = m_ui.settings().preview_volume,
                               .preview_muted = m_ui.settings().preview_muted } ),
                  m_documents( { .rt = rt,
                                 .ui = m_ui,
                                 .project = m_project,
                                 .selected = m_selection,
                                 .support = m_support,
                                 .scene_path = std::move( o.scene_path ),
                                 .scene_wanted = o.scene_wanted,
                                 .title = std::move( o.title ),
                                 .ui_path = std::move( o.ui_path ) } ),
                  m_assets( rt, m_ui, m_project, m_documents ),
                  m_play( { .rt = rt,
                            .start = std::move( o.start ),
                            .log = *o.log,
                            .console = m_console,
                            .scene = m_documents.scene(),
                            .shell = m_ui.shell(),
                            .selected = m_selection } ),
                  m_nav( { .registry = rt.scene().registry(),
                           .components = rt.components(),
                           .assets = &rt.assets(),
                           .jobs = rt.jobs(),
                           .source_root = m_project.source_assets,
                           .cook = [ this ]( std::string_view source ) { m_assets.request_cook( source ); },
                           .selected = &m_selection,
                           .runtime_mesh = [ this ]() -> const nav::nav_mesh* {
                               app::nav_module* module = m_rt.find_module<app::nav_module>();
                               return module != nullptr && m_play.session().playing() ? module->world().mesh() : nullptr;
                           } } ),
                  m_lightmaps( { .registry = rt.scene().registry(),
                                 .components = rt.components(),
                                 .source_root = m_project.source_assets,
                                 .cook = [ this ]( std::string_view source ) { return m_assets.request_cook( source ); } } ),
                  m_captures( { .registry = rt.scene().registry(),
                                .components = rt.components(),
                                .device = rt.device(),
                                .source_root = m_project.source_assets,
                                .cook = [ this ]( std::string_view source ) { return m_assets.request_cook( source ); },
                                .jobs = &rt.jobs() } ),
                  m_status( m_ui.shell(), m_ui.texts() )
            {
                // 開いている対象は、後から作った再生とアセットに結び付ける
                m_documents.connect( { .playing = [ this ] { return m_play.session().playing(); },
                                       .cook = [ this ]( std::string_view source ) { return m_assets.request_cook( source ); } } );
                m_support.connect( { .write = [ this ]( std::string_view source, std::string_view contents, std::string_view undo_name ) {
                                         if( !m_assets.panel().write_file( source, contents, undo_name ) )   // アセットの操作
                                         {
                                             return false;
                                         }
                                         m_documents.workspace().focus_assets();   // 続く Ctrl+Z で戻す
                                         return true;
                                     },
                                     .find = [ this ]( const guid& id ) { return m_assets.panel().catalog().find_id( id ); },   // 元ファイル側(変換を待たない)
                                     .list = [ this ]( std::string_view type ) { return m_assets.panel().catalog().entries_of( type ); } } );
                m_scene.set_tool( &m_nav );
                add_window_commands( m_commands, rt.window() );
                add_file_commands( m_commands, m_documents.manager(), [ this ]() -> edit_history& {
                    return m_documents.current_history( m_assets.panel().history() );
                } );
                add_layout_commands( m_commands, m_ui.shell(), m_documents );
                add_gizmo_commands( m_commands, m_scene.tools() );
                add_play_commands( m_commands, m_play );
                add_selection_commands( m_commands, m_documents.scene().hierarchy(), m_selection, m_scene );
                add_navigation_commands( m_commands, m_nav, m_documents.scene(), m_play.session() );
                add_lighting_commands( m_commands, m_lightmaps, m_captures, m_documents.scene(), m_play.session() );
                add_log_commands( m_commands, m_ui.shell(), m_console );
            }

            // シーンのファイルがあれば読み、無ければ build で作る。初めの視点は、できたシーンの最初のカメラ
            result<void> prepare_scene( const std::function<result<void>()>& build )
            {
                if( auto opened = m_documents.scene().open( build ); !opened )
                {
                    return opened.error();
                }
                m_scene.view() = initial_view( m_rt.scene().registry() );
                return {};
            }

            bool typing() const
            {
                return m_console.typing() || m_assets.panel().typing() || m_documents.manager().typing();
            }

            // パネル: 変換し終えたものを配り、各パネルが入力を受ける
            void process_panels( const app::frame_context& frame, float scale )
            {
                // ドラッグしているものは、パネルを呼ぶ前にコピーする(どのパネルも、離したフレームまで同じものを見る)
                const editor_frame panel_frame{ .raw = frame.input,
                                                .input = m_ui.shell().layer_input(),
                                                .delta_time = frame.delta_time,
                                                .selected = m_selection,
                                                .drag = { .asset = m_assets.panel().dragging(), .entity = m_documents.scene().hierarchy().dragging() },
                                                .gamepads = frame.gamepads,
                                                .game_input = m_play.game().game_input(),
                                                .game_gamepads = m_play.game().game_gamepads() };
                const cook_results results = m_assets.take_cooked();
                const std::vector<asset::asset_entry>& cooked = results.cooked;
                m_documents.manager().assets_cooked( cooked );   // 開いているマテリアルの、テクスチャの用途の注意
                m_support.runtime_settings().assets_cooked( cooked );   // ランタイム設定を書いた・元に戻した
                if( !results.failed.empty() )
                {
                    m_documents.manager().assets_cook_failed( results.failed );   // 保存して変換を待っているタブ
                }
                m_nav.assets_cooked( cooked );                   // 焼いた NavMesh をシーンの nav_mesh_settings に入れる
                m_lightmaps.assets_cooked( cooked );             // ベイクしたライトマップをシーンの scene::lightmaps に入れる
                m_captures.assets_cooked( cooked );              // 撮った環境マップを environment_capture(と environment_light)に入れる
                m_pipelines.process( frame.input, scale, frame.delta_time, m_documents.manager().active() );   // GPU プロファイラと選んでいる対象(無ければ nullptr)
                m_documents.process( panel_frame );
                m_console.process( panel_frame );
                m_assets.process( panel_frame );
            }

            key_state keys() const
            {
                return { .viewport = m_scene.input(),
                         .window = *m_frame_input,
                         .scene_active = m_scene.active(),
                         .hierarchy_active = m_documents.scene().hierarchy().active(),
                         .typing = typing(),
                         .blocked = m_play.game().input_active() || m_ui.dialog().is_open() };
            }

            void apply_window_action( ui::title_bar_action action )
            {
                platform::window& window = m_rt.window();
                switch( action )
                {
                case ui::title_bar_action::minimize: window.minimize(); break;
                case ui::title_bar_action::toggle_maximize: window.toggle_maximize(); break;
                case ui::title_bar_action::close: window.request_close(); break;
                case ui::title_bar_action::none: break;
                }
            }

            // ツールが対象を変えた後に: 操作にまとめ(ドラッグと入力の間はまとめる)、Ctrl+Z などを受け、編集メニューに出す
            void track_history( float delta_time )
            {
                m_documents.manager().update( delta_time, m_frame_input->buttons_down.any() || typing() );
                m_commands.handle_keys( keys(), key_stage::history );
                m_documents.show_history( m_documents.current_history( m_assets.panel().history() ) );
            }

            // ステータスバーに出す値
            status_values status() const
            {
                const entt::registry& registry = m_rt.scene().registry();
                const entt::entity primary = m_selection.entity();
                return { .selected = m_selection.size(),
                         .primary = primary != entt::null && registry.valid( primary ) ? entity_label( registry, primary ) : std::string(),
                         .running = m_play.session().running(),
                         .mode = m_scene.tools().mode(),
                         .space = m_scene.tools().space(),
                         .can_copy = m_commands.enabled( editor_command::copy ),
                         .warnings = m_log.total( log_level::warning ),
                         .errors = m_log.total( log_level::error ),
                         .camera_speed = m_scene.speed_hint(),
                         .lightmap_bake = m_lightmaps.progress() };
            }

            // ナビゲーションとライティングのメニュー
            void show_tool_state()
            {
                m_ui.shell().set_lighting_commands( { .lightmaps = m_lightmaps.available(),
                                                      .bake = m_commands.enabled( editor_command::bake_lightmaps ),
                                                      .cancel = m_lightmaps.baking(),
                                                      .environments = m_captures.available(),
                                                      .capture = m_commands.enabled( editor_command::capture_environments ) } );
                m_ui.shell().set_navigation_commands( { .available = m_nav.available(),
                                                        .bake = m_commands.enabled( editor_command::bake_nav_mesh ),
                                                        .shown = m_nav.shown(),
                                                        .path = m_nav.testing_path(),
                                                        .agents = m_nav.agents_shown() } );
            }

            // 並びの逆の順に壊れる: コマンド → ステータスバー → ツール → 再生 → アセット → 開いている対象 → 対象の種類が分け合うもの → パネル → UI(フォントは最後)
            app::runtime& m_rt;
            log_buffer& m_log;
            editor_ui m_ui;                  // 外枠・即時の UI・確認・フォント・テキスト・設定
            selection m_selection;           // 選んでいるもの(ヒエラルキー・インスペクタ・ギズモ・クリックで選ぶ・輪郭線)
            editor_project m_project;        // 元のアセットのフォルダ(開く対象のファイルはここから)とコードのフォルダ
            console_panel m_console;         // m_ui の外枠の document に作る(先に壊れる)
            scene_viewport m_scene;          // シーンのパネル
            pipeline_workspace m_pipelines;  // レンダーパイプラインのワークスペース(GPU プロファイラ)
            document_support m_support;      // 対象の種類が分け合うもの(パイプラインのプレビュー・確認の描く先・ローカライズ。開いている対象より長く生かす)
            editor_documents m_documents;    // 開いている対象・シーンのタブ・元に戻すの履歴
            editor_assets m_assets;          // 読み直し・その場の変換・アセットのパネル(開いている対象を参照する)
            play_controller m_play;          // プレイする中身とゲームのパネル
            nav_tool m_nav;                  // ナビゲーションメニュー(m_scene のツール。m_scene より先に壊れる)
            lightmap_tool m_lightmaps;       // ライティングメニュー(ライトマップのベイク)
            environment_capture_tool m_captures;   // ライティングメニュー(環境マップの撮影)
            status_display m_status;
            editor_commands m_commands;      // 登録したコマンドは上のウィジェットを指す(先に壊れる)
            const platform::input_state* m_frame_input = nullptr;   // このフレームのウィンドウの入力
        };
    }

    int run_editor( const app::runtime_desc& game, const editor_game& entry )
    {
        auto desc = editor_runtime_desc( game );
        if( !desc )
        {
            log_error( "エディタ: ゲームのレンダーパイプラインの定義を読めません: {}", desc.error().message );
            return 1;
        }
        const user_settings settings = load_user_settings( user_settings_path() );
        text_catalog texts;
        prepare_texts( texts, settings );
        log_buffer log;   // ランタイムを作るときのログから集める(アプリより長く生かす)
        const std::string title = texts.format( "app.title", game.window.title );   // window.title は文字列を持たない(run() の間生かす)
        desc.value().window.title = title;
        desc.value().window.custom_title_bar = true;   // タイトルバーはエディタが描く(メニュー・再生のボタン・ギズモの切り替え)
        // 音のデバイスは 1 つ: 試聴と、プレイするシーンの app::audio_module が分け合う(作れなければ何も鳴らさないデバイス。runtime より長く生かす)
        const std::unique_ptr<audio::audio_device> speaker = audio::audio_device::create_or_null();
        desc.value().audio_output = speaker.get();
        return app::run( desc.value(), [ & ]( app::runtime& rt ) -> result<std::unique_ptr<app::application>> {
            editor_application::options o;
            o.project = read_editor_project( editor_project_file() );
            if( entry.start )
            {
                o.start = [ &rt, start_game = entry.start ] { return start_game( rt ); };
            }
            if( entry.build_scene )
            {
                o.build_scene = [ &rt, build = entry.build_scene ] { return build( rt ); };
            }
            if( !entry.scene_file.empty() )
            {
                o.scene_wanted = true;
                if( !o.project.source_assets.empty() )
                {
                    o.scene_path = o.project.source_assets / utf8_to_path( entry.scene_file );
                }
            }
            if( !entry.ui_file.empty() && !o.project.source_assets.empty() )
            {
                o.ui_path = o.project.source_assets / utf8_to_path( entry.ui_file );
            }
            o.languages.assign( entry.languages.begin(), entry.languages.end() );
            o.game_pipeline = game.pipeline;
            o.title = title;
            o.settings = settings;
            o.log = &log;
            o.audio_output = speaker.get();
            return editor_application::create( rt, std::move( o ) );
        } );
    }
}
