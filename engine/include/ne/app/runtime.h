#pragma once

// エンジンの各機能をまとめて作り、決まった順に破棄する(アプリの起動と終了の順を1か所に置く)。
//
// 作る順: platform → ジョブ → device → アセットの一覧 → ウィンドウ → スワップチェーン → テクスチャ → メッシュ → マテリアル → プレハブ →
//         常駐描画シーン → 間接描画 → レンダーパイプライン → renderer → シーン → モジュール(runtime_desc::modules の順)。
//         破棄は逆順(先に GPU を待つ。シーンはモジュールより先に消え、モジュールのアセットへの参照を手放す)。
//
// スレッド: app::run() の間は、機能ごとに触ってよいスレッドが決まっている。
//   ゲームスレッド: scene()、simulation()、schedule()、アセットの load()、window() の入力以外の操作(タイトル・IME・カーソル)
//   描画スレッド:   swap_chain()、gpu_scene()、indirect()、pipeline()、renderer()、textures() / meshes() / materials() の update()
//   どのスレッドでも: jobs()、device() の作成と破棄、assets()、textures() / meshes() / materials() の load()、gpu_work().run()(描画スレッドを除く)
//   モジュールの機能は、それぞれのモジュールのヘッダーに書く
// run() の前(アプリを作る間)と後は、どれを触ってもよい。

#include "ne/app/runtime_module.h"
#include "ne/core/assert.h"
#include "ne/core/function_ref.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/gamepad.h"
#include "ne/platform/window.h"
#include "ne/rhi/device.h"
#include "ne/scene/scene_file.h"
#include "ne/scene/simulation.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::asset
{
    class asset_database;
    struct asset_entry;
    template <class T>
    class file_assets;
}

namespace ne::rhi
{
    class swap_chain;
}

namespace ne::audio
{
    class audio_device;
}

namespace ne::scene
{
    class scene;
    class frame_schedule;
    class component_registry;
    class debug_draw;
}

namespace ne::render
{
    class feature_registry;
    class gpu_scene;
    class indirect_renderer;
    class material_assets;
    class mesh_assets;
    class render_pipeline;
    class renderer;
    class texture_assets;
}

namespace ne::app
{
    class asset_reloader;
    class gpu_work;
    class sub_windows;

    // パイプラインの番号: runtime_desc::view_pipelines の番号か、スワップチェーン(runtime_desc::pipeline)
    inline constexpr u32 swap_chain_pipeline = ~0u;

    // 必要なときだけ描くアプリ(frame_packet::changed / offscreen_view::changed を false にする。エディタ・ランチャー)の描き方
    struct frame_pacing
    {
        u32 settle_frames = 24;   // テクスチャに描くビューは、変化があってからこれだけ描き続ける(TAA・自動露出が落ち着くまで。1 以上)
        u32 idle_wait_ms = 50;    // 何も描かないフレームが続く間、ゲームスレッドは入力かこの時間まで眠る(0 なら眠らない)
    };

    // GPU の時間を測る頼み(pipeline_request::measure): 初めの warmup フレームを捨ててから samples フレーム測り、
    // トータルの時間(最初のパスの始まりから最後のパスの終わりまで)が中央値のフレームを返す
    struct gpu_timing
    {
        u32 samples = 8;   // 測るフレームの数(1 以上。平均を出す)
        u32 warmup = 2;
        // 測っている間はスワップチェーンの垂直同期を切る(Present が待たないので早く測り終え、待ちが時刻に入らない。間はティアリングが
        // 見えることがある)。測り終えたら元に戻す
        bool without_vsync = true;
    };

    struct runtime_desc
    {
        platform::window_desc window;
        // ゲームパッド(XInput)。enabled なら runtime が読み、frame_context::gamepads に渡す
        platform::gamepad_desc gamepad;
        bool vsync = true;
        std::string pipeline;   // レンダーパイプラインの定義(render_pipeline_desc::parse())。スワップチェーンに描く
        // テクスチャに描くビュー(frame_packet::offscreen_views。エディタのシーンのパネルなど)のパイプラインの定義。
        // 番号が offscreen_view::pipeline。それぞれパイプラインと renderer(履歴)を持つ
        std::vector<std::string> view_pipelines;
        // 定義が使う機能を登録する。エンジンは何も登録しない(登録しない機能は実行ファイルに入らない)。
        // 組み込みを全部なら app::register_builtin_features、標準の定義の機能だけなら app::register_standard_features、
        // 1 つずつなら ne/render/builtin_features.h、UI は ui::feature
        std::function<void( render::feature_registry& )> features;
        // 足すモジュール(runtime_module.h。足した順に作り、呼ぶ)。標準の定義なら app::standard_modules()
        std::vector<const module_type*> modules;
        // 音を鳴らす外のデバイス(app::audio_module が自分で作らずに使う。runtime より長く生かす)。エディタが試聴と分け合う。
        // nullptr なら app::audio_module が作る
        audio::audio_device* audio_output = nullptr;
        rhi::device_desc device;
        u32 worker_threads = 0;                   // ワーカースレッドの数(0 なら論理コア数 - 1)
        std::filesystem::path asset_directory;    // アセットのフォルダ(空なら <実行ファイルのフォルダ>/assets)
        bool assets = true;                       // false ならアセットのフォルダを読まない(アセットを使わないツール。一覧は空)
        std::filesystem::path shader_directory;   // シェーダーのフォルダ(空なら <実行ファイルのフォルダ>/shaders)
        scene::simulation_desc simulation;        // 固定ステップの時計の設定(既定は 60 Hz)
        frame_pacing pacing;
        gpu_timing measurement;
    };

    class runtime final : non_copyable
    {
    public:
        static result<std::unique_ptr<runtime>> create( const runtime_desc& desc );
        ~runtime();

        job::scheduler& jobs() noexcept;
        rhi::device& device() noexcept;
        platform::window& window() noexcept;
        platform::gamepad_service* gamepads() noexcept;   // ゲームパッド(使えなければ nullptr。振動はここから)
        sub_windows& windows() noexcept;   // ツールウィンドウ(サブウィンドウ。ne/app/sub_windows.h)
        app::gpu_work& gpu_work() noexcept;   // 描画スレッドの外から GPU の作業を頼むためのインターフェース(ne/app/gpu_work.h)
        rhi::swap_chain& swap_chain() noexcept;
        const asset::asset_database& assets() const noexcept;
        render::texture_assets& textures() noexcept;
        render::mesh_assets& meshes() noexcept;
        render::material_assets& materials() noexcept;   // .nmat(mesh_renderer::materials)
        render::gpu_scene& gpu_scene() noexcept;
        render::indirect_renderer& indirect() noexcept;
        render::render_pipeline& pipeline() noexcept;
        render::renderer& renderer() noexcept;
        // テクスチャに描くビューのパイプラインと renderer(runtime_desc::view_pipelines の番号。描画スレッド)
        u32 view_pipeline_count() const noexcept;
        render::render_pipeline& view_pipeline( u32 index ) noexcept;
        render::renderer& view_renderer( u32 index ) noexcept;
        // パイプラインを定義から作り直して差し替える(描画スレッド。GPU が使い終えるのを待つ。renderer の履歴は捨てる)。
        // index は view_pipelines の番号か swap_chain_pipeline(スワップチェーン)。失敗したら前のまま
        result<void> rebuild_pipeline( u32 index, std::string_view text );
        const render::feature_registry& features() const noexcept;   // 登録した機能の種類
        scene::scene& scene() noexcept;
        // シーンのエンティティを全部消し、モジュールのシーンの状態を消す(runtime_module::clear_scene())。シーンを閉じる・切り替える・
        // エディタの再生を止めるときは、registry().clear() でなくこれを使う(ゲームスレッド)
        void clear_scene();
        scene::simulation& simulation() noexcept;      // 固定ステップの時計(app::run() が毎フレーム進める。一時停止もここで)
        const frame_pacing& pacing() const noexcept;   // runtime_desc::pacing(settle_frames は 1 以上にしたもの)
        const gpu_timing& measurement() const noexcept;   // runtime_desc::measurement(samples は 1 以上にしたもの)
        scene::frame_schedule& schedule() noexcept;    // フレームのステージ(scene/frame_schedule.h)。world の update はここに登録する
        // シーンのファイルに保存するコンポーネント(scene/component_registry.h)。scene のコンポーネントと、メッシュ・プレハブを読む関数は
        // 登録済み。モジュールは自分のもの(環境光、ライトプローブ、アニメーション、音、物理、ナビゲーション)と、そのアセットを読む関数を
        // 登録する(スケルトン・クリップは app::animation_module、音は app::audio_module)。ゲームのコンポーネントはアプリが足す
        scene::component_registry& components() noexcept;
        // デバッグ描画の線(scene/debug_draw.h。ゲームスレッドで足す)。app::run() がフレームの終わりに取り出して描画へ渡す。
        // 描くには、パイプラインの output のフェーズの ne.tonemap と ne.output の間に ne.debug_draw を置く
        scene::debug_draw& debug_draw() noexcept;
        // プレハブ(シーンのファイル。scene/prefab.h)。読み込みを終えたものの反映と、プレハブのインスタンスのパーツを作るのは
        // app::run() が毎フレーム update() の前に行う。読む関数は components() に登録済み
        scene::scene_assets& prefabs() noexcept;
        const std::filesystem::path& shader_directory() const noexcept;
        audio::audio_device* audio_output() const noexcept;   // runtime_desc::audio_output(無ければ nullptr)

        // 足したモジュール。足していなければ find_module() は nullptr、module() はアサート
        template <class T>
        T* find_module() noexcept
        {
            return static_cast<T*>( find_module( T::type ) );
        }
        template <class T>
        T& module() noexcept
        {
            T* found = find_module<T>();
            NE_ASSERT( found );   // runtime_desc::modules に足していない
            return *found;
        }
        runtime_module* find_module( const module_type& type ) noexcept;
        void for_each_module( function_ref<void( runtime_module& )> fn );   // モジュールを足した順に fn を呼ぶ(app::run() が呼ぶ)

        // 変換前のファイルの名前(SOURCE_ROOT からの相対パス)でアセットを探す。無ければエラー
        result<const asset::asset_entry*> find_asset( std::string_view source ) const;

        // アセットの読み直しのインターフェース(ne/app/asset_reloader.h)。エディタからプレイするときだけあり、実行ファイルではいつも nullptr
        asset_reloader* reloader() const noexcept;

        // エディタのフック(ne_editor だけが呼び、ゲームのコードは呼ばない): 読み直しのインターフェースを差し込む・外す(nullptr)。
        // エディタの source_reloader が、持つ間だけ差し込む
        void set_reloader( asset_reloader* next ) noexcept;
        // エディタのフック(ne_editor だけが呼び、ゲームのコードは呼ばない): その場で変換したアセットを一覧に足す・差し替える
        // (asset_database::add_or_replace()。エディタの asset_cooker)
        asset::asset_database& editable_assets() noexcept;

    private:
        runtime();
        struct parts;
        std::unique_ptr<parts> m_parts;
    };
}
