#pragma once

// アプリの1フレームの流れ(app::run())。3 段のフレームパイプライン(frame_pipeline.h)の上で、エンジンが次を受け持つ。
//
//   ゲームスレッド: 入力を読み、時間を測り、固定ステップの時計(runtime::simulation())を進め、パケットを空にして、
//                   フレームのステージ(scene/frame_schedule.h)を順に回す:
//                     game       : application::update() → 登録した関数
//                     animation / simulation / secondary_animation : 登録した関数(anim / physics の register_systems())
//                     late_game  : application::late_update() → 登録した関数
//                     audio      : 登録した関数(app::audio_module の audio::register_systems())
//                   その後でシーンの差分(scene::extract_changes())と光(lighting_from())をパケットに入れ、モジュールの extract() を呼ぶ
//                   (runtime_module.h。スキンの変形・環境光・ライトプローブなど)。
//   描画スレッド:   読み込みの終わったメッシュ・テクスチャ(とモジュールのアセット)を受け取り、差分を常駐描画シーンへ入れる。
//                   リサイズ、最小化の間の待ち、HDR の切り替えと画面の情報を扱い、パケットから render_view を作って描く。
//                   描き終えたら render_result をゲームスレッドへ返す(次の update() の frame_context::rendered)。
//   メインスレッド: メッセージの処理だけ。ウィンドウを閉じる要求で止める。
//
// 止まるのは、update() が false を返したとき、ウィンドウを閉じる要求、スワップチェーンのリサイズか画面の情報の取得に
// 失敗したとき、GPU デバイスが失われたとき(rhi::device::lost()。戻らないので)。描画の失敗はログに出して、次のフレームも描く。
// 終わり方: パイプラインを止める → GPU を待つ → シーンのエンティティを消す → ステージに登録した関数を外す → アプリを破棄 → runtime を破棄。
// (アプリが持つアセットの置き場より先に、それを参照するコンポーネントが消える)

#include "ne/app/frame_pipeline.h"
#include "ne/app/input_focus.h"
#include "ne/app/runtime.h"
#include "ne/app/sub_windows.h"
#include "ne/core/function_ref.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/render/render_feature.h"
#include "ne/render/render_graph.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/render_target.h"
#include "ne/rhi/swap_chain.h"
#include "ne/scene/camera.h"
#include "ne/scene/frame_schedule.h"

#include <glm/glm.hpp>

#include <array>
#include <entt/entity/registry.hpp>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ne::app
{
    // レンダーパイプラインの機能のパラメータの変更(render_pipeline::set_parameter() と同じ文字列。例: { "tonemap", "mode", "neutral" })
    struct pipeline_parameter
    {
        std::string id;
        std::string name;
        std::string value;
        u32 pipeline = swap_chain_pipeline;
    };

    // パイプラインを定義から作り直す(機能の足し外し・並べ替え。runtime::rebuild_pipeline()。描画スレッドが描く前に。失敗はログに出して前のまま)
    struct pipeline_rebuild
    {
        u32 pipeline = swap_chain_pipeline;
        std::string desc;   // パイプラインの定義(render_pipeline_desc の文字)
    };

    // パイプラインのレポートの頼み(frame_packet::pipeline_query。エディタ向け)
    // - measure が false: 描かずに今の状態を返す(このフレームを描くなら描いた後に)
    // - measure が true: GPU 時間を測る。そのパイプラインを使うテクスチャのビュー(スワップチェーンのパイプラインならスワップチェーン)を
    //   続けて描き、初めの runtime_desc::measurement.warmup フレームを捨ててから samples フレームの時間を集め、トータルの時間
    //   (最初のパスの始まりから最後のパスの終わりまで)が中央値のフレームの時間で返す(measured が true。ばらつきを抑える)
    struct pipeline_request
    {
        u32 pipeline = swap_chain_pipeline;
        u64 tag = 0;            // 頼みとレポートを結ぶ番号(レポートにそのまま返す)
        bool measure = false;
    };

    // パイプラインの今のレポート(frame_context::pipeline_reports で受け取る)
    struct pipeline_report
    {
        u32 pipeline = swap_chain_pipeline;
        u64 tag = 0;                                  // 頼みの番号(pipeline_request::tag)
        bool measured = false;                        // 測った(timings は、この定義で描いたフレームのもの)
        std::vector<render::feature_info> features;   // 定義にある機能とそのパラメータ
        std::vector<render::feature_type_info> types; // 登録した機能の種類と、置けるフェーズ(足せるもの)
        render::rg_description graph;                 // 最後に描いたフレームのパスとリソース
        std::vector<render::rg_pass_timing> timings;  // パスごとの GPU 時間(最後に読み戻せたもの。測っていなければ古いこともある)
    };

    // ゲームスレッドから描画スレッドへ渡すもの。update() の前に毎回空(既定の値)にする。
    // parameters に入れたポインタの先(UI の描画リストなど)は、描き終わるまで書き換えない。
    // frame_context::packet_index ごとにアプリが持てば、同じ番号のパケットが次に渡されるまで描画が読み終わっている。
    // テクスチャに描くビュー(frame_packet::offscreen_views)。エディタのシーンのパネルなど
    struct offscreen_view
    {
        u32 pipeline = 0;                     // runtime_desc::view_pipelines の番号
        render::render_target target;         // 描く先(app::view_target::target())
        // ビューを見分ける番号(app::view_target::id()。LOD の状態などをビューごとに持つ)。0 なら描く先のテクスチャで見分ける
        // (大きさを変えると別のビューになる)
        u64 view_key = 0;
        glm::mat4 view = glm::mat4( 1.0f );
        scene::camera lens;                   // カメラのレンズ(縦横比は target の大きさから決める)
        std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f };
        // 描画の機能への入力(frame_packet::parameters と同じ。デバッグ描画の線・常駐描画シーン・光・モジュールのものはエンジンが足す。
        // scene::debug_lines を入れておけば、runtime::debug_draw() の線はその後ろに足す(このビューだけの線)
        render::view_parameters parameters;
        // 前のフレームから見た目が変わったか。false でも、シーンの差分・アセットの読み込みの進み・runtime::debug_draw() の線があるか、
        // 変わってから runtime_desc::pacing.settle_frames に満たなければ描く。描かなければテクスチャは前の絵のまま(結果の outputs は空)
        bool changed = true;
        // シーンを描くビューか。false ならシーンの差分・アセットの読み込みの進み・runtime::debug_draw() の線では描き直さず、
        // runtime::debug_draw() の線も足さない(シーンを描かない確認のビュー。変わったかは changed だけで決める)
        bool uses_scene = true;
    };

    struct frame_packet
    {
        glm::mat4 view = glm::mat4( 1.0f );   // ビュー行列
        scene::camera lens;                   // カメラのレンズ(縦横比は描画スレッドがスワップチェーンから決める)
        std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f };
        // 描画の機能への入力(型で引く。描くビューの parameters になる)。ui::ui_overlay、ui::world_ui_panels、render::lod_settings、
        // render::output_settings、render::picking(ne.pick)、render::light_probe_readback / light_probe_bake / light_probe_invalidations
        // (ne.light_probes)など。結果は render_result::outputs
        render::view_parameters parameters;
        bool hdr = false;                     // HDR10 で出したい(モニターの HDR が有効なときだけ HDR10 になる)
        // 実行中に機能のパラメータを変える。描画スレッドがこのフレームを描く前に、入れた順に runtime::pipeline().set_parameter() する
        // (失敗はログに出す。変えた値は次のフレームからも残る)。機能の足し外しは、アプリを作る間に runtime::pipeline() で行う
        std::vector<pipeline_parameter> pipeline_parameters;
        std::vector<pipeline_rebuild> pipeline_rebuilds;   // パラメータの変更より先に、入れた順に(作り直したビューは描き直す)
        // ツールウィンドウ(app::sub_windows)に描く UI。入れたウィンドウだけ、変わったときに描く
        std::vector<window_frame> windows;

        // パイプラインのレポートを頼む(結果は frame_context::pipeline_reports。pipeline_request)
        std::optional<pipeline_request> pipeline_query;

        // テクスチャに描くビュー。スワップチェーンの前に、この順に描く(結果は render_result::offscreen_outputs の同じ番号)
        std::vector<offscreen_view> offscreen_views;

        // スワップチェーン(画面)を描き直す要るか。false でも、テクスチャに描いたビューがあるか、ウィンドウの大きさの変化・再描画の
        // 要求があれば描く。何も描かないフレームは GPU のフレームを始めず、render_result も出さない(ゲームのフレームは回る)
        bool changed = true;

        // カメラのエンティティ(transform と scene::camera を持つ)から見る(親があれば今のワールドのトランスフォームで)
        void look_through( const entt::registry& registry, entt::entity camera );
    };

    // 描画スレッドが描き終えた 1 フレームの結果
    struct render_result
    {
        u64 frame = 0;                             // フレームの番号(frame_context::number と同じ数え方)
        double frame_ms = 0.0;                     // 前に描き終えてからの時間(ミリ秒)
        double gpu_ms = 0.0;                       // GPU の1フレームの時間(device::gpu_frame_time_ms()。数フレーム前のもの)
        std::vector<render::rg_pass_timing> passes;   // パスごとの GPU 時間(renderer::pass_timings())
        render::rg_statistics graph;
        u32 instances = 0;                         // 常駐描画シーンのインスタンスの数
        u32 deformed_instances = 0;
        u32 loading = 0;                           // 読み込み中のアセットの数(メッシュ・テクスチャと、モジュールのアセット)
        u32 width = 0;                             // 描いた幅(ピクセル。スワップチェーンの大きさ)
        u32 height = 0;
        bool hdr = false;                          // HDR10 で出した
        rhi::display_info display;                 // モニターの情報
        // 描画の機能の結果(型で引く。renderer::render() の view_outputs)。render::pick_hits(ne.pick)、render::light_probe_snapshots /
        // light_probe_bake_results(ne.light_probes)など。要求したフレームより数フレーム後に出る
        render::view_outputs outputs;
        std::vector<render::view_outputs> offscreen_outputs;   // frame_packet::offscreen_views の順(描かなかったビューは空)
        // ビューによらない結果(render_feature::publish_frame()。全部のパイプラインの機能から。render::lightmap_bake_results・
        // environment_capture_results など、頼んだビューより後のフレームに終わる仕事)
        render::view_outputs frame_outputs;
    };

    struct frame_context
    {
        u64 number = 0;            // フレームの番号(0 から)
        u32 packet_index = 0;      // パケットの番号(0 〜 frame_packet_count - 1)
        float time = 0.0f;         // 起動してからの時間(秒)
        float delta_time = 0.0f;   // 前の update() からの時間(秒)
        scene::simulation_frame simulation;   // このフレームに進める固定ステップ(simulation のステージで world が進める)
        const platform::input_state& input;   // ウィンドウの入力そのまま(UI に渡す)
        std::span<const platform::gamepad_state> gamepads;   // ゲームパッドそのまま(UI に渡す。ゲームの操作は focus.game_gamepads())
        input_focus& focus;                   // どの UI が入力を使うか。ゲームの操作は focus.game_input() で読む(app/input_focus.h)
        frame_packet& packet;
        std::span<const render_result> rendered;   // 前の update() の後に描き終えたフレーム(古い順。空のこともある)
        std::span<const pipeline_report> pipeline_reports;   // 前の update() の後に届いたパイプラインのレポート(届いた順。描かないフレームでも届く。測る頼みは数フレーム後)
        glm::vec2 viewport = glm::vec2( 1.0f );    // 描く先の大きさ(物理ピクセル。app::run() はウィンドウ、エディタはゲームのパネル)。画面の UI を並べる
        // false にすると、update() の後のステージ(animation・simulation など)を時間を進めずに回す(delta_time 0、固定ステップ 0)。
        // エディタが、プレイしていない間と一時停止の間に使う
        bool advance_scene = true;
    };

    class application
    {
    public:
        virtual ~application() = default;

        // ゲームスレッド。game のステージ(入力とゲームのロジック)。false で終わる
        virtual bool update( frame_context& frame ) = 0;

        // ゲームスレッド。late_game のステージ: animation・simulation・secondary_animation のステージの結果(書き戻された transform、接触、揺れたポーズ)を使う
        virtual void late_update( frame_context& frame ) { (void)frame; }

        // ゲームスレッド。ウィンドウを閉じる要求(×・Alt+F4・window::request_close())のとき、update() の前に呼ぶ。
        // false なら閉じずに続ける(保存の確認を出すなど。決めたら window::request_close() をもう一度出す)
        virtual bool close_requested() { return true; }

    protected:
        application() = default;
        application( const application& ) = delete;
        application& operator=( const application& ) = delete;
    };

    using application_factory = function_ref<result<std::unique_ptr<application>>( runtime& )>;

    // runtime を作り、create でアプリを作り、ウィンドウを閉じるまで動かす。戻り値は終了コード(起動の失敗は 1)
    int run( const runtime_desc& desc, application_factory create );
}
