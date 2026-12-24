# app — アプリの骨組み(runtime・モジュール・フレーム)

アプリの骨組み。エンジンの各機能を決まった順に作って壊す `runtime` と、3 段のフレームパイプラインで回す `app::run()` を持つ。ゲームはこの上に作る。

**流れ**

1. `runtime_desc` に、ウィンドウ・使うモジュール・レンダーパイプライン(`standard_pipeline.h`)を書き、`runtime` を作る(`runtime.h`)。
2. `application` を継承したゲームを作り、`app::run()` に渡す(`application.h`)。
3. `app::run()` は、ゲームスレッドでフレーム N、描画スレッドでフレーム N-1、GPU でフレーム N-2 を並行して処理する(`frame_pipeline.h`)。

**モジュール**: 環境光・DDGI・ライトマップ・照度のボリューム・アニメーション・音・物理・ナビゲーション・パーティクルは、`runtime_module` の派生。使うものだけを `runtime_desc::modules` に足す。足さないモジュールのコードは実行ファイルに入らない(`runtime_module.h`)。

```cpp
desc.modules = { &ne::app::environment_module::type, &ne::app::animation_module::type };
auto& sky = rt.module<ne::app::environment_module>().assets().load( id );
```

**ゲームの画面の UI**: `ui_screen`(`.nui` を 1 つ出す)、`ui_fonts` / `ui_font_faces`(フォント)、`ui_images`(画像)、`ui_strings`(文字の表)。入力の振り分けは `input_focus`、ゲームの入力の割り当ては `game_input`(`.ninput`)。

**スレッド**: どの機能をどのスレッドから触ってよいかは、[`runtime.h`](#ne-app-runtime-h) の冒頭の表にある。描画スレッドの外から GPU の作業(compute)を頼むときは `gpu_work`(`runtime::gpu_work()`。`gpu_work.h`)。

## ヘッダー

- [`ne/app/animation_module.h`](#ne-app-animation_module-h) — アニメーションのモジュール
- [`ne/app/application.h`](#ne-app-application-h) — アプリの 1 フレームの流れ(app::run())
- [`ne/app/asset_reloader.h`](#ne-app-asset_reloader-h) — アセットのホットリロード(エディタからのプレイだけ)
- [`ne/app/audio_module.h`](#ne-app-audio_module-h) — 音のモジュール
- [`ne/app/camera_input.h`](#ne-app-camera_input-h) — 入力からカメラの操作の量を作る
- [`ne/app/ddgi_module.h`](#ne-app-ddgi_module-h) — DDGI のモジュール
- [`ne/app/environment_module.h`](#ne-app-environment_module-h) — 環境光(IBL)と背景のモジュール
- [`ne/app/foliage_module.h`](#ne-app-foliage_module-h) — 植物のモジュール
- [`ne/app/frame_pipeline.h`](#ne-app-frame_pipeline-h) — 3 段のフレームパイプライン(ゲーム・描画・GPU)
- [`ne/app/game_input.h`](#ne-app-game_input-h) — ゲームの入力の割り当て(.ninput)からアクションを作る
- [`ne/app/gpu_work.h`](#ne-app-gpu_work-h) — 描画スレッドの外から GPU の作業を頼む
- [`ne/app/input_focus.h`](#ne-app-input_focus-h) — 1 フレームの入力を UI とゲームに振り分ける
- [`ne/app/irradiance_volume_module.h`](#ne-app-irradiance_volume_module-h) — 照度のボリュームのモジュール
- [`ne/app/lighting.h`](#ne-app-lighting-h) — シーンの光のコンポーネントから描画の光を作る
- [`ne/app/lightmap_module.h`](#ne-app-lightmap_module-h) — ライトマップのモジュール
- [`ne/app/nav_module.h`](#ne-app-nav_module-h) — ナビゲーションのモジュール
- [`ne/app/particle_module.h`](#ne-app-particle_module-h) — GPU パーティクルのモジュール
- [`ne/app/physics_module.h`](#ne-app-physics_module-h) — 物理のモジュール
- [`ne/app/pipeline_file.h`](#ne-app-pipeline_file-h) — レンダーパイプラインのファイル(.nrp)を読む
- [`ne/app/runtime.h`](#ne-app-runtime-h) — エンジンの各機能を決まった順に作り、破棄する
- [`ne/app/runtime_module.h`](#ne-app-runtime_module-h) — runtime に足すモジュールの仕組み
- [`ne/app/runtime_settings.h`](#ne-app-runtime_settings-h) — ランタイム設定を読む(ゲームの起動)
- [`ne/app/scene_loading.h`](#ne-app-scene_loading-h) — シーンのファイル(.nscene)を読んで作る
- [`ne/app/standard_pipeline.h`](#ne-app-standard_pipeline-h) — 標準のレンダーパイプラインと、それが使う機能とモジュール
- [`ne/app/sub_windows.h`](#ne-app-sub_windows-h) — ツールウィンドウ(UI だけを描くサブウィンドウ)
- [`ne/app/system_clipboard.h`](#ne-app-system_clipboard-h) — OS のクリップボードを入力フィールドに渡す形にしたもの
- [`ne/app/terrain_module.h`](#ne-app-terrain_module-h) — 地形のモジュール
- [`ne/app/ui_font_faces.h`](#ne-app-ui_font_faces-h) — .nss の @font-face のフォントを読む
- [`ne/app/ui_fonts.h`](#ne-app-ui_fonts-h) — 画面の UI のフォント(ne の言語とフォントの表から)
- [`ne/app/ui_images.h`](#ne-app-ui_images-h) — .nui の画像のテクスチャを読む
- [`ne/app/ui_screen.h`](#ne-app-ui_screen-h) — UI のファイル(.nui)を画面に重ねて出す
- [`ne/app/ui_strings.h`](#ne-app-ui_strings-h) — ゲームの UI の文字の表(.ntxt)
- [`ne/app/view_target.h`](#ne-app-view_target-h) — テクスチャに描くビューの描く先

<a id="ne-app-animation_module-h"></a>

## `ne/app/animation_module.h`

アニメーションのモジュール(runtime_module.h)。ne_app に置き、ne_anim を PRIVATE でリンクする(anim は scene の上だけで動き、アプリを知らない。anim のヘッダーを使うゲームは ne_anim をリンクする)。

```cpp
desc.modules.push_back( &ne::app::animation_module::type );
app::animation_module& motion = rt.module<app::animation_module>();
registry.emplace<anim::animator>( hero, anim::animator{ .skeleton = motion.skeletons().load( rig ) } );
const anim::animation_statistics& s = motion.world().statistics();
```

- anim のコンポーネント(animator、揺れもの、ジョイントアタッチメントなど)と、スケルトン(.nskel)・クリップ(.nanim)を読む関数を runtime::components() に登録する(シーンのファイルの animator が参照するスケルトンとクリップを読む)。置き場(anim::skeleton_assets・anim::clip_assets)を持ち、描画スレッドの update_assets() で読み終えたものを最終処理する
- シーンの anim::animation_world と anim::spring_bone_world を持ち、anim::register_systems() でステージに登録する(animation のステージでポーズを作り、secondary_animation のステージで揺れものを揺らしてジョイントアタッチメントをジョイントに合わせる)
- スキンの行列とブレンドシェイプの重み(anim::pose、scene::morph_weights)を、描画へ渡す差分に加える(anim::extract_deformations())。スキンのあるメッシュやブレンドシェイプを変形して描くには、このモジュールが要る。
- シーンより先に world を壊す(release_scene()。揺れものの world はシーンのシグナルにつないでいる)

### `ne::app::animation_module`(クラス)

```cpp
class animation_module final : public runtime_module
```

アニメーションのモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit animation_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `asset::file_assets<anim::skeleton>& skeletons() noexcept` — スケルトンのアセット(anim::skeleton_assets と同じ)
- `asset::file_assets<anim::clip>& clips() noexcept` — アニメーションのクリップのアセット(anim::clip_assets と同じ)
- `anim::animation_world& world() noexcept` — シーンのアニメーション
- `anim::spring_bone_world& springs() noexcept` — シーンの揺れもの
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。描画へ渡すものをパケットに集める
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数
- `void release_scene() override` — runtime を壊すとき、シーンより先にシーンにつないだものを手放す

<a id="ne-app-application-h"></a>

## `ne/app/application.h`

アプリの1フレームの流れ(app::run())。3 段のフレームパイプライン(frame_pipeline.h)の上で、エンジンが次を受け持つ。

```cpp
ゲームスレッド: 入力を読み、時間を測り、固定ステップの時計(runtime::simulation())を進め、パケットを空にして、
                フレームのステージ(scene/frame_schedule.h)を順に回す:
                  game       : application::update() → 登録した関数
                  animation / simulation / secondary_animation : 登録した関数(anim / physics の register_systems())
                  late_game  : application::late_update() → 登録した関数
                  audio      : 登録した関数(app::audio_module の audio::register_systems())
                その後でシーンの差分(scene::extract_changes())と光(lighting_from())をパケットに入れ、モジュールの extract() を呼ぶ
                (runtime_module.h。スキンの変形・環境光・DDGI など)。
描画スレッド:   読み込みの終わったメッシュ・テクスチャ(とモジュールのアセット)を受け取り、差分を常駐描画シーンへ入れる。
                リサイズ、最小化の間の待ち、HDR の切り替えと画面の情報を扱い、パケットから render_view を作って描く。
                描き終えたら render_result をゲームスレッドへ返す(次の update() の frame_context::rendered)。
メインスレッド: メッセージの処理だけ。ウィンドウを閉じる要求で止める。
```

止まるのは、update() が false を返したとき、ウィンドウを閉じる要求、スワップチェーンのリサイズか画面の情報の取得に失敗したとき、GPU デバイスが失われたとき(rhi::device::lost()。戻らないので)。描画の失敗はログに出して、次のフレームも描く。終わり方: パイプラインを止める → GPU を待つ → シーンのエンティティを消す → ステージに登録した関数を外す → アプリを破棄 → runtime を破棄。(アプリが持つアセットの置き場より先に、それを参照するコンポーネントが消える)

### `ne::app::pipeline_parameter`(構造体)

```cpp
struct pipeline_parameter
```

レンダーパイプラインの機能のパラメータの変更(render_pipeline::set_parameter() と同じ文字列。例: { "tonemap", "mode", "neutral" })

- `std::string id` — 機能の id
- `std::string name` — パラメータの名前
- `std::string value` — 値(文字)
- `u32 pipeline = swap_chain_pipeline` — 対象のパイプライン(swap_chain_pipeline か、テクスチャに描くビューの番号)

### `ne::app::pipeline_rebuild`(構造体)

```cpp
struct pipeline_rebuild
```

パイプラインを定義から作り直す(機能の足し外し・並べ替え。runtime::rebuild_pipeline()。描画スレッドが描く前に。失敗はログに出して前のまま)

- `u32 pipeline = swap_chain_pipeline` — 対象のパイプライン
- `std::string desc` — パイプラインの定義(render_pipeline_desc の文字)

### `ne::app::pipeline_request`(構造体)

```cpp
struct pipeline_request
```

パイプラインのレポートの頼み(frame_packet::pipeline_query。エディタ向け)

- measure が false: 描かずに今の状態を返す(このフレームを描くなら描いた後に)
- measure が true: GPU 時間を測る。そのパイプラインを使うテクスチャのビュー(スワップチェーンのパイプラインならスワップチェーン)を続けて描き、初めの runtime_desc::measurement.warmup フレームを捨ててから samples フレームの時間を集め、トータルの時間(最初のパスの始まりから最後のパスの終わりまで)が中央値のフレームの時間で返す(measured が true。ばらつきを抑える)

- `u32 pipeline = swap_chain_pipeline` — 対象のパイプライン
- `u64 tag = 0` — 頼みとレポートを結ぶ番号(レポートにそのまま返す)
- `bool measure = false` — パスごとの GPU 時間も測る

### `ne::app::pipeline_report`(構造体)

```cpp
struct pipeline_report
```

パイプラインの今のレポート(frame_context::pipeline_reports で受け取る)

- `u32 pipeline = swap_chain_pipeline` — 対象のパイプライン
- `u64 tag = 0` — 頼みの番号(pipeline_request::tag)
- `bool measured = false` — 測った(timings は、この定義で描いたフレームのもの)
- `std::vector<render::feature_info> features` — 定義にある機能とそのパラメータ
- `std::vector<render::feature_type_info> types` — 登録した機能の種類と、置けるフェーズ(足せるもの)
- `render::rg_description graph` — 最後に描いたフレームのパスとリソース
- `std::vector<render::rg_pass_timing> timings` — パスごとの GPU 時間(最後に読み戻せたもの。測っていなければ古いこともある)

### `ne::app::offscreen_view`(構造体)

```cpp
struct offscreen_view
```

ゲームスレッドから描画スレッドへ渡すもの。update() の前に毎回空(既定の値)にする。parameters に入れたポインタの先(UI の描画リストなど)は、描き終わるまで書き換えない。frame_context::packet_index ごとにアプリが持てば、同じ番号のパケットが次に渡されるまで描画が読み終わっている。テクスチャに描くビュー(frame_packet::offscreen_views)。エディタのシーンのパネルなど

- `u32 pipeline = 0` — runtime_desc::view_pipelines の番号
- `render::render_target target` — 描く先(app::view_target::target())
- `u64 view_key = 0` — ビューを見分ける番号(app::view_target::id()。LOD の状態などをビューごとに持つ)。0 なら描く先のテクスチャで見分ける(大きさを変えると別のビューになる)
- `glm::mat4 view = glm::mat4( 1.0f )` — ビュー行列
- `scene::camera lens` — カメラのレンズ(縦横比は target の大きさから決める)
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — 消す色(線形)
- `render::view_parameters parameters` — 描画の機能への入力(frame_packet::parameters と同じ。デバッグ描画の線・常駐描画シーン・光・モジュールのものはエンジンが足す。scene::debug_lines を入れておけば、runtime::debug_draw() の線はその後ろに足す(このビューだけの線)
- `bool changed = true` — 前のフレームから見た目が変わったか。false でも、シーンの差分・アセットの読み込みの進み・runtime::debug_draw() の線があるか、変わってから runtime_desc::pacing.settle_frames に満たなければ描く。描かなければテクスチャは前の絵のまま(結果の outputs は空)
- `bool uses_scene = true` — シーンを描くビューか。false ならシーンの差分・アセットの読み込みの進み・runtime::debug_draw() の線では描き直さず、runtime::debug_draw() の線も足さない(シーンを描かない確認のビュー。変わったかは changed だけで決める)

### `ne::app::frame_packet`(構造体)

```cpp
struct frame_packet
```

ゲームスレッドから描画スレッドへ渡す 1 フレーム分の値(シーンの差分・カメラ・光など)

- `glm::mat4 view = glm::mat4( 1.0f )` — ビュー行列
- `scene::camera lens` — カメラのレンズ(縦横比は描画スレッドがスワップチェーンから決める)
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — 消す色(線形)
- `render::view_parameters parameters` — 描画の機能への入力(型で引く。描くビューの parameters になる)。ui::ui_overlay、ui::world_ui_panels、render::lod_settings、render::output_settings、render::picking(ne.pick)、render::ddgi_readback / ddgi_bake / ddgi_invalidations(ne.ddgi)など。結果は render_result::outputs
- `bool hdr = false` — HDR10 で出したい(モニターの HDR が有効なときだけ HDR10 になる)
- `std::vector<pipeline_parameter> pipeline_parameters` — 実行中に機能のパラメータを変える。描画スレッドがこのフレームを描く前に、入れた順に runtime::pipeline().set_parameter() する(失敗はログに出す。変えた値は次のフレームからも残る)。機能の足し外しは、アプリを作る間に runtime::pipeline() で行う
- `std::vector<pipeline_rebuild> pipeline_rebuilds` — パラメータの変更より先に、入れた順に(作り直したビューは描き直す)
- `std::vector<window_frame> windows` — ツールウィンドウ(app::sub_windows)に描く UI。入れたウィンドウだけ、変わったときに描く
- `std::optional<pipeline_request> pipeline_query` — パイプラインのレポートを頼む(結果は frame_context::pipeline_reports。pipeline_request)
- `std::vector<offscreen_view> offscreen_views` — テクスチャに描くビュー。スワップチェーンの前に、この順に描く(結果は render_result::offscreen_outputs の同じ番号)
- `bool changed = true` — スワップチェーン(画面)を描き直す要るか。false でも、テクスチャに描いたビューがあるか、ウィンドウの大きさの変化・再描画の要求があれば描く。何も描かないフレームは GPU のフレームを始めず、render_result も出さない(ゲームのフレームは回る)
- `void look_through( const entt::registry& registry, entt::entity camera )` — カメラのエンティティ(transform と scene::camera を持つ)から見る(親があれば今のワールドのトランスフォームで)

### `ne::app::render_result`(構造体)

```cpp
struct render_result
```

描画スレッドが描き終えた 1 フレームの結果

- `u64 frame = 0` — フレームの番号(frame_context::number と同じ数え方)
- `double frame_ms = 0.0` — 前に描き終えてからの時間(ミリ秒)
- `double gpu_ms = 0.0` — GPU の1フレームの時間(device::gpu_frame_time_ms()。数フレーム前のもの)
- `std::vector<render::rg_pass_timing> passes` — パスごとの GPU 時間(renderer::pass_timings())
- `render::rg_statistics graph` — レンダーグラフの計測値
- `u32 instances = 0` — 常駐描画シーンのインスタンスの数
- `u32 deformed_instances = 0` — 変形したインスタンスの数
- `u32 loading = 0` — 読み込み中のアセットの数(メッシュ・テクスチャと、モジュールのアセット)
- `u32 width = 0` — 描いた幅(ピクセル。スワップチェーンの大きさ)
- `u32 height = 0` — 描いた高さ(ピクセル)
- `bool hdr = false` — HDR10 で出した
- `rhi::display_info display` — モニターの情報
- `render::view_outputs outputs` — 描画の機能の結果(型で引く。renderer::render() の view_outputs)。render::pick_hits(ne.pick)、render::ddgi_snapshots /ddgi_bake_results(ne.ddgi)など。要求したフレームより数フレーム後に出る
- `std::vector<render::view_outputs> offscreen_outputs` — frame_packet::offscreen_views の順(描かなかったビューは空)
- `render::view_outputs frame_outputs` — ビューによらない結果(render_feature::publish_frame()。全部のパイプラインの機能から。render::lightmap_bake_results・environment_capture_results など、頼んだビューより後のフレームに終わる仕事)

### `ne::app::frame_context`(構造体)

```cpp
struct frame_context
```

application::update() に渡す、1 フレームの入力と結果

- `u64 number = 0` — フレームの番号(0 から)
- `u32 packet_index = 0` — パケットの番号(0 〜 frame_packet_count - 1)
- `float time = 0.0f` — 起動してからの時間(秒)
- `float delta_time = 0.0f` — 前の update() からの時間(秒)
- `scene::simulation_frame simulation` — このフレームに進める固定ステップ(simulation のステージで world が進める)
- `const platform::input_state& input` — ウィンドウの入力そのまま(UI に渡す)
- `std::span<const platform::gamepad_state> gamepads` — ゲームパッドそのまま(UI に渡す。ゲームの操作は focus.game_gamepads())
- `input_focus& focus` — どの UI が入力を使うか。ゲームの操作は focus.game_input() で読む(app/input_focus.h)
- `frame_packet& packet` — このフレームに書くパケット
- `std::span<const render_result> rendered` — 前の update() の後に描き終えたフレーム(古い順。空のこともある)
- `std::span<const pipeline_report> pipeline_reports` — 前の update() の後に届いたパイプラインのレポート(届いた順。描かないフレームでも届く。測る頼みは数フレーム後)
- `glm::vec2 viewport = glm::vec2( 1.0f )` — 描く先の大きさ(物理ピクセル。app::run() はウィンドウ、エディタはゲームのパネル)。画面の UI を並べる
- `bool advance_scene = true` — false にすると、update() の後のステージ(animation・simulation など)を時間を進めずに回す(delta_time 0、固定ステップ 0)。エディタが、プレイしていない間と一時停止の間に使う

### `ne::app::application`(クラス)

```cpp
class application
```

ゲームの基底。update() と late_update() を書く

- `virtual bool update( frame_context& frame ) = 0` — ゲームスレッド。game のステージ(入力とゲームのロジック)。false で終わる
- `virtual void late_update( frame_context& frame )` — ゲームスレッド。late_game のステージ: animation・simulation・secondary_animation のステージの結果(書き戻された transform、接触、揺れたポーズ)を使う
- `virtual bool close_requested()` — ゲームスレッド。ウィンドウを閉じる要求(×・Alt+F4・window::request_close())のとき、update() の前に呼ぶ。false なら閉じずに続ける(保存の確認を出すなど。決めたら window::request_close() をもう一度出す)

### 関数・定数・型の別名・マクロ

- `using application_factory = function_ref<result<std::unique_ptr<application>>( runtime& )>` — アプリを作る関数
- `int run( const runtime_desc& desc, application_factory create )` — runtime を作り、create でアプリを作り、ウィンドウを閉じるまで動かす。戻り値は終了コード(起動の失敗は 1)

<a id="ne-app-asset_reloader-h"></a>

## `ne/app/asset_reloader.h`

アセットの読み直し(ホットリロード)のインターフェース。エディタからプレイするときだけある。

```cpp
if( app::asset_reloader* r = rt.reloader() )   // 実行ファイルではいつも nullptr
{
    m_watch = app::asset_watch( *r, entry, [ this ] { m_dirty = true; } );
}
read( app::asset_file( rt.reloader(), entry ) );   // 読むファイル
```

- 実装(元のファイルの場所を知り、更新の時刻を監視する)はエディタ(ne_editor)にあり、エディタが runtime に差し込む。ゲームの実行ファイルは ne_editor をリンクしないので、読み直しは入らない(差し込むのはエディタのフック runtime::set_reloader() だけ)
- 読むファイル: asset_reloader があれば元のファイル(エディタで直した、変換していないもの)、無ければ変換済みのファイル(asset_entry::path)
- changed はゲームスレッドで呼ぶ(エディタのフレームの始め。ゲームの update() の前)

### `ne::app::asset_reloader`(クラス)

```cpp
class asset_reloader
```

アセットの読み直しのインターフェース(エディタからプレイするときだけある)

- `using changed_function = std::function<void()>` — 変わったときに呼ぶ関数
- `virtual std::filesystem::path file_of( const asset::asset_entry& entry ) const = 0` — 今読むファイル(元ファイルを監視するなら元ファイル)
- `virtual u64 watch( const asset::asset_entry& entry, changed_function changed ) = 0` — 元のファイルが変わったら changed を呼ぶ。返す番号(0 でない)を unwatch() に渡すまで監視し続ける
- `virtual void unwatch( u64 id ) noexcept = 0` — 監視を外す

### `ne::app::asset_watch`(クラス)

```cpp
class asset_watch
```

監視を 1 つ持つ(壊すと外す。ムーブできる)

- `asset_watch() = default` — 空で作る
- `asset_watch( asset_reloader& reloader, const asset::asset_entry& entry, asset_reloader::changed_function changed )` — アセットを監視する
- `bool active() const noexcept` — 監視している
- `void reset() noexcept` — 監視を外す

### 関数・定数・型の別名・マクロ

- `inline std::filesystem::path asset_file( const asset_reloader* reloader, const asset::asset_entry& entry )` — 読むファイル(reloader が無ければ変換済みのファイル)

<a id="ne-app-audio_module-h"></a>

## `ne/app/audio_module.h`

音のモジュール(runtime_module.h)。ne_app に置き、ne_audio を PRIVATE でリンクする(audio は scene の上だけで動き、アプリを知らない。audio のヘッダーを使うゲームは ne_audio をリンクする)。

```cpp
desc.modules.push_back( &ne::app::audio_module::type );
app::audio_module& sound = rt.module<app::audio_module>();
registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sound.sounds().load( hum ) } );
sound.world().play_one_shot( sound.sounds().load( hit ), { .position = point } );
```

- audio のコンポーネント(audio_source、audio_listener、music_source)と、音(.nsound)を読む関数を runtime::components() に登録する(エディタのメニューに出て、シーンのファイルに保存・読み込みできる)
- 音を鳴らすデバイス(audio::audio_device)は runtime_desc::audio_output があればそれを使い(エディタが試聴と分け合う。止めるのは自分のボイスだけ)、無ければ作る。音の出力のデバイスが無ければ、警告をログに出して何も鳴らさないデバイスで動かす(audio_device::create_or_null())
- 音のアセットの置き場(audio::sound_assets)と、シーンの audio::audio_world を持ち、audio のステージで進める。時間が止まっている間(frame_context::advance_scene が false。エディタの編集中・一時停止)は進めない(音源は鳴り始めず、鳴っているボイスはそのまま)
- シーンを空にしたら(runtime::clear_scene()。閉じる・切り替える・エディタの再生を止める)一回だけの音と BGM も止める(clear_scene())
- シーンより先に audio_world を壊す(release_scene()。ボイスの状態をシーンに置いている)

### `ne::app::audio_module`(クラス)

```cpp
class audio_module final : public runtime_module
```

音のモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit audio_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `audio::audio_device& device() noexcept` — オーディオデバイス
- `asset::file_assets<audio::sound>& sounds() noexcept` — 音のアセット(audio::sound_assets と同じ)
- `audio::audio_world& world() noexcept` — シーンの音
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数
- `void clear_scene() override` — シーンのエンティティを全部消した後に、シーンにつないだ状態を消す
- `void release_scene() override` — runtime を壊すとき、シーンより先にシーンにつないだものを手放す

<a id="ne-app-camera_input-h"></a>

## `ne/app/camera_input.h`

カメラの操作の量(scene の *_camera_input)を入力から作る。カメラの種類ごとに *_camera_input_from() が 1 つある。

```cpp
scene::update_third_person_cameras( registry, app::third_person_camera_input_from( input.actions() ), frame.delta_time,
                                    rt.module<app::physics_module>().camera_obstruction() );
```

- 自由に飛べるカメラ(エディタとデバッグ用)は、キーとマウスの状態から作る(割り当ては fly_camera_input_from() に固定)
- ゲームのカメラは、ゲームの入力の割り当て(.ninput のアクション)から作る。アクションの名前はどのカメラでも同じで、カメラは使うものだけを読む(どれを読むかは、それぞれの *_camera_input_from() に書く):

```
camera_look    2 軸     マウスの移動量で回す                       例: camera_look mouse.delta
camera_turn    2 軸     スティックで回す                           例: camera_turn pad.right_stick
camera_zoom    1 軸     寄る・引く(正で寄る)                     例: camera_zoom mouse.wheel
camera_pan     2 軸     見る点を動かす(右・奥が正)               例: camera_pan pad.left_stick
camera_rotate  1 軸     キーで回す(正で右回り)                   例: camera_rotate key.e / camera_rotate key.q -
camera_orbit   ボタン   押している間だけ camera_look で回す         例: camera_orbit mouse.right
camera_drag    ボタン   押している間、camera_look で地面をつかんで動かす   例: camera_drag mouse.middle
```

### 関数・定数・型の別名・マクロ

- `scene::fly_camera_input fly_camera_input_from( const platform::input_state& input ) noexcept` — 自由に飛べるカメラ(scene::fly_camera)。割り当てはここに固定する(Unreal Engine のビューポートに近い):右ドラッグで回す、W A S D で前後左右、E Q で上下(ワールドの上下)、Shift で速く、ホイールで移動の速さを変える。UI がキーを使っている間は、キーを消した input_state を渡す(マウスとホイールは効く)
- `scene::third_person_camera_input third_person_camera_input_from( const platform::input_actions& actions ) noexcept` — 三人称のカメラ(scene::third_person_camera)。読むアクション: camera_look・camera_turn・camera_zoom
- `scene::strategy_camera_input strategy_camera_input_from( const platform::input_actions& actions, float viewport_height ) noexcept` — 地面を見下ろすカメラ(scene::strategy_camera)。読むアクション: camera_pan・camera_rotate・camera_turn(x で回す)・camera_zoom と、camera_orbit・camera_drag を押している間の camera_look。viewport_height は画面の高さ(物理ピクセル。地面をつかんで動かす量に使う)

<a id="ne-app-ddgi_module-h"></a>

## `ne/app/ddgi_module.h`

DDGI のモジュール(runtime_module.h。描画の機能 ne.ddgi と使う)。

```cpp
desc.modules.push_back( &ne::app::ddgi_module::type );
registry.emplace<scene::ddgi_volume>( e, scene::ddgi_volume{ .size = …, .probes = rt.module<app::ddgi_module>().assets().load( id ) } );
```

- インデックス(.nddgi)とブリック(.nddgibrick)の置き場を持ち、描画スレッドで読み込みを最終処理する。
- コンポーネント scene::ddgi_volume と、インデックスを読む関数を runtime::components() に登録する。
- シーンの enabled なボリュームを render::ddgi_volumes として渡す。読み戻し・全体のベイク・知らせる変化は、アプリが frame_packet::parameters に入れる(render::ddgi_readback / ddgi_bake / ddgi_invalidations)。結果は render_result::outputs の render::ddgi_snapshots / ddgi_bake_results。

### `ne::app::ddgi_module`(クラス)

```cpp
class ddgi_module final : public runtime_module
```

DDGI のモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit ddgi_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `render::ddgi_assets& assets() noexcept` — インデックスの置き場(load() はどのスレッドでも)。ブリックは ne.ddgi が描画スレッドで読み込む
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。描画へ渡すものをパケットに集める
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — 描画スレッド。パケットの値をビューに入れる
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数

### 関数・定数・型の別名・マクロ

- `void ddgi_volumes_from( const entt::registry& registry, std::vector<render::ddgi_volume>& out )` — シーンの enabled なボリューム(transform を持つもの。エンティティの並びの順)。out を作り直す(領域は使い回す)
- `std::vector<render::ddgi_volume> ddgi_volumes_from( const entt::registry& registry )` — シーンの DDGI のボリュームを集める

<a id="ne-app-environment_module-h"></a>

## `ne/app/environment_module.h`

環境マップの環境光(IBL)と背景のモジュール(runtime_module.h)。

```cpp
desc.modules.push_back( &ne::app::environment_module::type );
registry.emplace<scene::environment_light>( e, scene::environment_light{ .environment = rt.module<app::environment_module>().assets().load( id ) } );
```

- 環境(.nibl)の置き場を持ち、描画スレッドで読み込みを最終処理する。
- コンポーネント scene::environment_light・scene::environment_capture(撮る所。エディタが撮る)と、環境を読む関数を runtime::components() に登録する。
- シーンの最初の environment_light を、描画の機能(ne.lighting)へ render::environment_lighting として渡す。

### `ne::app::environment_module`(クラス)

```cpp
class environment_module final : public runtime_module
```

環境光のモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit environment_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `render::environment_assets& assets() noexcept` — 環境光のアセットのストレージ(load() はどのスレッドからでも呼べる)
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。描画へ渡すものをパケットに集める
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — 描画スレッド。パケットの値をビューに入れる
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数

### 関数・定数・型の別名・マクロ

- `void register_environment_components( scene::component_registry& components )` — scene::environment_light と scene::environment_capture を登録する(environment_module が使う。環境の読み込みは別に登録する)
- `std::optional<render::environment_lighting> environment_from( const entt::registry& registry )` — シーンの最初の environment_light(無ければ値なし)

<a id="ne-app-foliage_module-h"></a>

## `ne/app/foliage_module.h`

木などの植物のモジュール(runtime_module.h)。ne_app に置き、ne_terrain を PRIVATE でリンクする(植物のヘッダー ne/terrain/foliage.h を使うゲームは ne_terrain をリンクし、描画の機能を terrain::register_features() で登録する)。

```cpp
desc.modules.push_back( &ne::app::foliage_module::type );
auto& foliage = rt.module<ne::app::foliage_module>();
foliage.set_kinds( { { .lods = { { .mesh = rt.meshes().load( cedar ) } }, .max_distance = 3000.0f } } );
foliage.set().assign( std::move( instances ), std::move( chunk_starts ) );
foliage.set().modify_chunk( chunk, []( std::span<ne::terrain::foliage_instance> trees ) { trees[ 0 ].scale = 0.0f; } );
```

- ゲームスレッドで set() を書き換える。extract() で変わった塊を集め、描画スレッドへ渡す(描画しないフレームがあっても失わない)
- 描画スレッド(prepare_view): 変更を terrain::gpu_foliage に入れる。種類の LOD のメッシュが全部読み終わったら、マテリアルの無い LOD はメッシュの既定のマテリアルを読む。ビューの parameters に terrain::foliage_view を入れる(種類か読み込みの具合が変われば kinds_revision を進める)
- シーンを空にしたら(runtime::clear_scene())植物も消す。植物はシーンのファイルに入らない(ゲームが作る)

### `ne::app::foliage_module`(クラス)

```cpp
class foliage_module final : public runtime_module
```

- `static const module_type type`
- `explicit foliage_module( runtime& rt )`
- `terrain::foliage_set& set() noexcept` — 全部の植物(ゲームスレッド)
- `terrain::foliage_look& look() noexcept` — 全体の見た目(ゲームスレッド。次のフレームから)
- `void set_kinds( std::vector<terrain::foliage_kind> kinds )` — 種類(foliage_instance::kind の番号の順。ゲームスレッド。次のフレームから)
- `void extract( const module_extract_context& context ) override`
- `void prepare_view( u32 packet_index, render::render_view& view ) override`
- `u32 loading_count() const override`
- `u64 asset_revision() const override`
- `void clear_scene() override`
- `void release_scene() override`

<a id="ne-app-frame_pipeline-h"></a>

## `ne/app/frame_pipeline.h`

3 段のフレームパイプライン: ゲームがフレーム N、描画がフレーム N-1、GPU がフレーム N-2 を並行して処理する。

```cpp
メインスレッド : Win32 のメッセージ処理だけを行う(ウィンドウのドラッグ・リサイズ中も他の段は止まらない)
ゲームスレッド : game( frame, packet ) で system を更新し、描画に渡すもの(差分、カメラなど)を packet 番目の
                 フレームパケットに書く
描画スレッド   : render( frame, packet ) でパケットを受け取り、rhi のコマンドを記録して提出する
                 (rhi はこのスレッドだけが使う。GPU は rhi のフレームのフェンスで最大2フレーム遅れて追いかける)
```

フレームパケットは frame_packet_count(2)個を順番に使う。packet 番目のパケットは、ゲームが書いている間は描画が読まず、描画が読み終わるまでゲームは次に書かない(ロックはパケットの受け渡しのときだけ)。

ゲームスレッドと描画スレッドはジョブシステムの外部スレッドとして登録されるので、どちらからも parallel_for() を呼べる(ジョブシステムは external_threads を 2 以上にして作ること)。

### `ne::app::frame_pipeline_callbacks`(構造体)

```cpp
struct frame_pipeline_callbacks
```

フレームパイプラインの各段で呼ぶ関数

- `function_ref<bool( u64 frame, u32 packet )> game` — ゲームスレッド。false を返すと、そのフレームのパケットは描画に渡さずに停止する
- `function_ref<void( u64 frame, u32 packet )> render` — 描画スレッド。ゲームが書き終えたパケットを、フレームの順に1つずつ処理する
- `function_ref<bool()> main` — メインスレッド。メッセージを処理するたびに呼ぶ。false を返すと停止を要求する(ウィンドウを閉じたときなど)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 frame_packet_count = 2` — フレームパケットの数
- `void run_frame_pipeline( job::scheduler& jobs, const frame_pipeline_callbacks& callbacks )` — パイプラインを動かし、停止するまで戻らない(呼んだスレッドがメインスレッドになる)。停止の要求後、描画スレッドは書き終わったパケットを処理し終えてから終わる。戻った時点で両スレッドは終了しており、そこで作られたものはメインスレッドから安全に破棄できる

<a id="ne-app-game_input-h"></a>

## `ne/app/game_input.h`

app::game_input: ゲームの入力の割り当て(.ninput)を読み、毎フレーム UI が取った分を除いた入力からアクションを作る。

```cpp
auto input = app::game_input::create( rt );   // ランタイム設定(runtime.nrs)の input の .ninput
… 毎フレーム(ゲームの update() の中。画面の UI の process() の後)…
m_input->update( frame );                  // frame.focus.game_input()・game_gamepads() から
if( m_input->pressed( "menu" ) ) { … }
glm::vec2 move = m_input->axis2( "move" );
```

- 書き方と決まりは ne/platform/input_map.h(platform::input_actions)。actions() でコードから足すこともできる(ファイルを読み直すと、ファイルの割り当てだけになる)
- エディタからプレイする間は、元のファイルを保存するとすぐ読み直す(app::asset_reloader。実行ファイルでは読み直さない)。書き間違いのある行はログに出して飛ばす

ゲームスレッドで使う。

### `ne::app::game_input_desc`(構造体)

```cpp
struct game_input_desc
```

game_input を作る設定

- `const asset::asset_database& assets` — アセットの一覧
- `std::string source` — .ninput の元のファイルの名前
- `asset_reloader* reloader = nullptr` — 監視に使う asset_reloader(runtime::reloader()。無ければ読み直さない)

### `ne::app::game_input`(クラス)

```cpp
class game_input final : non_copyable
```

ゲームの入力の割り当て(.ninput)を読み、UI が取った分を除いた入力からアクションを作る

- `static result<std::unique_ptr<game_input>> create( game_input_desc desc )` — game_input を作る(割り当てのファイルを読む)
- `static result<std::unique_ptr<game_input>> create( runtime& rt, std::string_view source )` — 元のファイルの名前で割り当てを読んで作る
- `static result<std::unique_ptr<game_input>> create( runtime& rt )` — ランタイム設定の input で。設定・割り当てが無ければエラー
- `void update( frame_context& frame )` — 読み直し(変わっていれば)→ UI が取った分を除いた入力からアクションを作る
- `platform::input_actions& actions() noexcept` — アクション
- `const platform::input_actions& actions() const noexcept`
- `bool down( std::string_view action ) const noexcept` — アクションの入力を押している
- `bool pressed( std::string_view action ) const noexcept` — このフレームにアクションの入力を押した
- `bool released( std::string_view action ) const noexcept` — このフレームにアクションの入力を離した
- `float axis( std::string_view action ) const noexcept` — アクションの軸の値(-1〜1)
- `glm::vec2 axis2( std::string_view action ) const noexcept` — アクションの 2 軸の値
- `const std::vector<std::string>& messages() const noexcept` — 割り当てのファイルの書き間違い

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view input_asset_type = "input"` — 入力の割り当てのアセットの種類
- `result<std::string> runtime_input_source( const asset::asset_database& database )` — ランタイム設定(read_runtime_settings)の input が指す .ninput の元のファイルの名前(設定・割り当てが無ければエラー)

<a id="ne-app-gpu_work-h"></a>

## `ne/app/gpu_work.h`

描画スレッドの外(エディタの変換のスレッドなど)から GPU の作業を頼むためのインターフェース。rhi のフレームとコマンドリストは描画スレッドだけが使うので、ほかのスレッドは記録する関数を預け、描画スレッドがフレームの中で compute キューに記録する。

```cpp
const bool done = rt.gpu_work().run( [ & ]( rhi::command_context& commands ) { ... } );   // GPU が終えるまで待つ
```

- 記録する関数は描画スレッドが begin_frame() の後に呼ぶ。渡すのは compute キューのコマンドリスト(描画・レンダーパスと、compute キューで使えない状態への遷移は使えない)。関数が使うリソースは run() が戻るまで生かしておく
- 終わるのは、記録したフレームを GPU が終えたとき(frames_in_flight フレーム後の begin_frame())。頼みがある間、描画スレッドは描くものが無くてもフレームを回す。エディタのフレームは compute キューの完了を待つので、重い作業はその分フレームを遅らせる
- app::run() の前に頼んだものは、フレームが始まってから記録する。app::run() が終わると残りの頼みは失敗にし(run() が false)、次の app::run() までの run() もすぐ false を返す

### `ne::app::gpu_work`(クラス)

```cpp
class gpu_work final : non_copyable
```

- `using record_function = std::function<void( rhi::command_context& )>`
- `bool run( record_function record )` — どのスレッドからでも(描画スレッドを除く。描画スレッドから呼ぶとアサート)。GPU が終えたら true、受け付けなかった・終わる前に止めたら false

<a id="ne-app-input_focus-h"></a>

## `ne/app/input_focus.h`

app::input_focus: 1 フレームに、どの UI がポインタとキーボードを使うかを決め、残りの入力をゲームに渡す。

app::run() が frame_context::focus に渡す。update() の前に空にし、late_update() の後にウィンドウへ反映する。アプリは入力を受ける UI を、上(手前)のものから順に add() する:

```cpp
m_gui.begin_frame( frame.input, dt );
frame.focus.add( m_gui );                                   // 画面の UI
m_world.process( ..., frame.focus.pointer_free() );         // 画面の UI の上ではポインタを渡さない
frame.focus.add( m_world );                                 // 3D 空間の UI
if( frame.focus.keyboard_free() && frame.input.pressed( key::f1 ) ) { ... }   // ホットキー
update_fly_cameras( registry, fly_camera_input_from( frame.focus.game_input() ), dt );
```

- ポインタとキーボード(と、レイヤーが wants_gamepad() を持てばゲームパッド)は、add() したときに欲しがっていた最初のレイヤーが取る(後のレイヤーは取れない)。ゲームの操作は game_input()・game_gamepads() で読む。
- 反映(apply): カーソルはポインタを取ったレイヤーの形(無ければ矢印)、IME はキーボードを取ったレイヤーのキャレットの近く(無ければ IME を使わない)。どれかのレイヤーが変換中の文字列を確定していれば、変換中の文字列を捨てる。ウィンドウには変わったときだけ送る。apply() の時点でレイヤーの値を読むので、レイヤーは end_frame() / update() まで済ませておく。一度も add() しないアプリには何もしない(カーソルと IME を自分で決めてよい)。
- レイヤーは input_layer を満たす型(ui::immediate、ui::world_ui、画面の UI の ui::interaction、editor::gizmo)。apply() まで生きていること(一時オブジェクトを渡さない。add() はレイヤーの場所を覚え、apply() で読む)。

### `ne::app::input_focus`(クラス)

```cpp
class input_focus
```

1 フレームに、どの UI がポインタ・キーボード・ゲームパッドを使うかを決める

- `void begin_frame( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads = {} )` — app::run() が update() の前に呼ぶ(gamepads はそのフレームのゲームパッド)
- `template <input_layer T> void add( const T& layer )` — レイヤーが wants_gamepad() を持っていれば、true のときゲームパッドも取る(UI の項目を十字キーで選んでいる間など)
- `bool pointer_free() const noexcept` — どの UI もポインタを使っていない
- `bool keyboard_free() const noexcept` — どの UI もキーボードを使っていない
- `bool gamepad_free() const noexcept` — どの UI もゲームパッドを使っていない
- `platform::input_state game_input() const` — UI が使った分を消した入力。ポインタを取られていればボタン・移動量・ホイール・ボタンのイベントを、キーボードを取られていればキー・文字の入力を消す(カーソルの位置は残す)
- `platform::gamepad_states game_gamepads() const` — UI が使った分を消したゲームパッド(取られていれば、つながっているかだけを残してボタン・スティック・トリガーを 0 に)
- `void apply( platform::window& window )` — app::run() が late_update() の後に呼ぶ

<a id="ne-app-irradiance_volume_module-h"></a>

## `ne/app/irradiance_volume_module.h`

照度のボリュームのモジュール(runtime_module.h)。

```cpp
desc.modules.push_back( &ne::app::irradiance_volume_module::type );
registry.emplace<scene::irradiance_volume>( e, scene::irradiance_volume{ .size = …,
                                            .data = rt.module<app::irradiance_volume_module>().assets().load( id ) } );
```

- ベイクした値(.nirvol)の置き場を持つ。
- コンポーネント scene::irradiance_volume と、値を読む関数を runtime::components() に登録する。
- シーンの enabled なボリュームの値を render::irradiance_volumes として渡す(描くのは ne.irradiance_volume。ベイクしたときの配置に描く)。
- irradiance_volume_shape_of() はコンポーネントから形を作る(エディタがベイクと、ベイクしたときとの比較に使う)。

### `ne::app::irradiance_volume_module`(クラス)

```cpp
class irradiance_volume_module final : public runtime_module
```

照度のボリュームのモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit irradiance_volume_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `render::irradiance_volume_assets& assets() noexcept` — 値の置き場(load() はどのスレッドでも)
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。enabled なボリュームの今の配置と値をパケットに集める
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — 描画スレッド。パケットのボリュームを render::irradiance_volumes としてビューに入れる
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数

### 関数・定数・型の別名・マクロ

- `render::irradiance_volume_shape irradiance_volume_shape_of( const scene::irradiance_volume& volume, const glm::mat4& world ) noexcept` — コンポーネント volume と、そのエンティティのワールド行列 world から、ボリュームの形を作る

<a id="ne-app-lighting-h"></a>

## `ne/app/lighting.h`

シーンの光のコンポーネント(scene::directional_light、scene::ambient_light、scene::point_light、scene::spot_light)から、描画の光(render::directional_light、render::local_light の配列)を作る。環境マップと DDGI はモジュール(app::environment_module、app::ddgi_module)が渡す。scene は描画を知らないので、変換はここに置く。app::run() が update() の後に毎フレーム呼ぶ。

今の描画が使う平行光源は1つ。2 つ以上あれば最初の1つ(エンティティの並びの順)を使う。光のエンティティが無ければ render::directional_light の既定の値。

### `ne::app::scene_lighting`(構造体)

```cpp
struct scene_lighting
```

シーンの光(平行光源・環境光・点光源・スポットライト)

- `render::directional_light light` — 平行光源
- `std::size_t directional_lights = 0` — シーンの平行光源の数(2 つ以上なら、使わないものがある)
- `std::vector<render::local_light> local_lights` — 点光源とスポットライト(エンティティの並びの順)

### 関数・定数・型の別名・マクロ

- `scene_lighting lighting_from( const entt::registry& registry )` — シーンの光のコンポーネントから scene_lighting を作る
- `void lighting_from( const entt::registry& registry, scene_lighting& out )` — out を作り直す(local_lights の領域を使い回す)

<a id="ne-app-lightmap_module-h"></a>

## `ne/app/lightmap_module.h`

ライトマップのモジュール(runtime_module.h)。

- コンポーネント scene::lightmaps(設定と結果)と scene::lightmap_instance(割り当て)を runtime::components() に登録する。
- ライトマップ(.nlmap)の置き場を持ち、シーンの最初の enabled な scene::lightmaps の data を render::lightmap_view として渡す(ne.gbuffer が読む)。
- plan_lightmaps() は静的な物にアトラスの領域を割り当てる(ベイクの前にエディタが使う)。

### `ne::app::lightmap_module`(クラス)

```cpp
class lightmap_module final : public runtime_module
```

ライトマップのモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit lightmap_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `render::lightmap_assets& assets() noexcept` — ライトマップのアセットのストレージ(load() はどのスレッドからでも呼べる)
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。描画へ渡すものをパケットに集める
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — 描画スレッド。パケットの値をビューに入れる
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数

### `ne::app::lightmap_target`(構造体)

```cpp
struct lightmap_target
```

ライトマップをベイクする物 1 つ

- `entt::entity entity` — エンティティ
- `render::lightmap_placement placement` — アトラスの中の配置

### `ne::app::lightmap_layout`(構造体)

```cpp
struct lightmap_layout
```

ライトマップのアトラスの配置

- `u32 page_count = 0` — ページの数
- `std::vector<lightmap_target> targets` — ベイクする物(エンティティの並びの順)
- `u32 loading = 0` — メッシュが読み込み中で入れなかった静的な物の数

### 関数・定数・型の別名・マクロ

- `void register_lightmap_components( scene::component_registry& components )` — scene::lightmaps と scene::lightmap_instance を登録する(lightmap_module が使う。ライトマップの読み込みは別に登録する)
- `render::lightmap_asset scene_lightmap( const entt::registry& registry )` — シーンの最初の enabled な scene::lightmaps の結果(無ければ空)
- `bool uses_lightmap( const entt::registry& registry, entt::entity entity )` — ライトマップを使う静的な物: static_object で lightmap_scale > 0、world_transform を持ち、メッシュにライトマップの UV がある
- `lightmap_layout plan_lightmaps( const entt::registry& registry, const scene::lightmaps& settings )` — 静的な物にアトラスの領域を割り当てる。表面積はメッシュの表面積をワールドの拡大で変える(拡大が軸ごとに違えば近い値)

<a id="ne-app-nav_module-h"></a>

## `ne/app/nav_module.h`

ナビゲーションのモジュール(runtime_module.h)。ne_app に置き、ne_nav を PRIVATE でリンクする(nav は scene の上だけで動き、アプリを知らない。nav のヘッダーを使うゲームは ne_nav をリンクする)。

```cpp
desc.modules.push_back( &ne::app::nav_module::type );
if( const nav::nav_mesh* mesh = nav::baked_nav_mesh( registry ) ) { nav::nav_query query( *mesh ); … }
```

- nav のコンポーネント(nav_mesh_settings、nav_modifier)と、NavMesh(.nnav)を読む関数を runtime::components() に登録する。シーンを読むと nav_mesh_settings::baked の NavMesh を読み込む(読み終わるまで baked_nav_mesh() は nullptr)
- nav::nav_world を持ち、game のステージ(ゲームの update() の後、物理の前)で、障害物(nav_obstacle)の穴を開け・戻し、nav_agent をシーンの NavMesh の上で動かす(目的地は nav::set_destination()。止めている間は動かさない)。障害物の穴を含む今の NavMesh は world().mesh()(焼いたものは nav::baked_nav_mesh())
- 問い合わせ(nav_query)はゲームがスレッドごとに作る
- シーンを空にしたら(runtime::clear_scene()。閉じる・切り替える・エディタの再生を止める)nav_world の状態を消す(clear_scene())。読み込み中の NavMesh の数はアセットの置き場のもの(シーンに依らない)

### `ne::app::nav_module`(クラス)

```cpp
class nav_module final : public runtime_module
```

ナビゲーションのモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit nav_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `nav::nav_world& world() noexcept` — シーンのナビゲーション
- `void update_assets() override` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `u32 loading_count() const override` — 読み込み中のアセットの数
- `u64 asset_revision() const override` — 読み込んであるアセットを入れ替えた回数
- `void clear_scene() override` — シーンのエンティティを全部消した後に、シーンにつないだ状態を消す

<a id="ne-app-particle_module-h"></a>

## `ne/app/particle_module.h`

GPU パーティクルのモジュール(runtime_module.h。ne/render/particles.h)。

```cpp
desc.modules.push_back( &ne::app::particle_module::type );   // app::standard_modules() に入っている
```

- コンポーネント scene::particle_emitter と、テクスチャを読む関数を runtime::components() に登録する。
- ゲームスレッド(extract): エミッターごとに、このフレームに出す数を決める(毎秒の数 × シーンの経過時間。端数は次へ持ち越す。burst は時計が進み始めて初めて見たときに 1 回)。シーンの時計が止まっている間(エディタで再生していない・一時停止)は出さない。
- 描画スレッド(prepare_view): render::particle_frame をビューに入れる。パーティクルの状態(render::particle_system)はここが 1 つ持つ。
- clear_scene(): シーンが替わった(エディタの再生を止めた)ら、パーティクルを全部消す。

### `ne::app::particle_emitter_state`(構造体)

```cpp
struct particle_emitter_state
```

エミッター(エンティティ)ごとにモジュールが覚えておくこと

- `float carry = 0.0f` — 出し切れなかった粒子の端数(0〜1。次のフレームに繰り越す)
- `bool started = false` — burst を出した
- `bool warned_keys = false` — キーが多すぎると知らせた(1 回だけ知らせる)

### `ne::app::particle_module`(クラス)

```cpp
class particle_module final : public runtime_module
```

パーティクルのモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `explicit particle_module( runtime& rt )` — runtime を受け取って作る(runtime が作る)
- `void extract( const module_extract_context& context ) override` — ゲームスレッド。描画へ渡すものをパケットに集める
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — 描画スレッド。パケットの値をビューに入れる
- `void clear_scene() override` — シーンのエンティティを全部消した後に、シーンにつないだ状態を消す
- `const render::particle_statistics& statistics() const noexcept` — 計測値(描画スレッドで読む)

### 関数・定数・型の別名・マクロ

- `u32 particles_to_spawn( const scene::particle_emitter& emitter, particle_emitter_state& state, float delta_time )` — 経過時間 delta_time で出す数(0 以下なら 0。state を進める)
- `render::particle_settings particle_settings_from( const scene::particle_emitter& emitter )` — 描画の設定(キーを time の順に並べて先頭から 4 つ、色に明るさを掛ける)
- `void register_particle_components( scene::component_registry& components )` — scene::particle_emitter(と、その列挙型)を登録する

<a id="ne-app-physics_module-h"></a>

## `ne/app/physics_module.h`

物理のモジュール(runtime_module.h)。ne_app に置き、ne_physics を PRIVATE でリンクする(physics は scene の上だけで動き、アプリを知らない。physics のヘッダーを使うゲームは ne_physics をリンクする)。

```cpp
desc.modules.push_back( &ne::app::physics_module::type );
rt.module<app::physics_module>().world().raycast( … );   // 問い合わせ(physics/physics_world.h)
scene::update_third_person_cameras( registry, input, dt, rt.module<app::physics_module>().camera_obstruction() );
```

- physics のコンポーネント(collider、rigid_body、character_controller)を runtime::components() に登録する(エディタのメニューに出て、シーンのファイルに保存できる)
- physics::context(メッシュコライダーは runtime のアセットとジョブで読む)と、runtime のシーンの physics_world を持ち、simulation のステージで進める(エディタではプレイしている間だけ)
- シーンより先に physics_world を壊す(release_scene())

### `ne::app::physics_module`(クラス)

```cpp
class physics_module final : public runtime_module
```

物理のモジュール

- `static const module_type type` — モジュールの種類(runtime_desc::modules に入れる)
- `physics::context& context() noexcept` — 物理の全体の状態
- `physics::physics_world& world() noexcept` — シーンの物理の世界
- `void release_scene() override` — runtime を壊すとき、シーンより先にシーンにつないだものを手放す
- `scene::camera_obstruction camera_obstruction()` — 三人称のカメラが寄るための、物理の球のキャスト(scene::camera_obstruction。追うものの物体には当たらない。シーンが無ければ 1)

<a id="ne-app-pipeline_file-h"></a>

## `ne/app/pipeline_file.h`

レンダーパイプラインのファイル(.nrp。render_pipeline_desc の定義をそのまま書いたもの。ne_cook が種類 render_pipeline として文字のままコピーする)。ゲームはランタイム設定が指すものを読んで runtime_desc::pipeline に入れ(ne/app/runtime_settings.h)、エディタは元ファイルを読み書きする。

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view pipeline_asset_type = "render_pipeline"` — レンダーパイプラインのアセットの種類
- `result<std::string> read_pipeline_file( const std::filesystem::path& file )` — 元ファイルを読み、書き方を確認して文字を返す
- `result<void> write_pipeline_file( const std::filesystem::path& file, std::string_view text )` — 書く(一度別の名前に書いてから置き換える。フォルダが無ければ作る)

<a id="ne-app-runtime-h"></a>

## `ne/app/runtime.h`

エンジンの各機能をまとめて作り、決まった順に破棄する(アプリの起動と終了の順を1か所に置く)。

作る順: platform → ジョブ → device → アセットの一覧 → ウィンドウ → スワップチェーン → テクスチャ → メッシュ → マテリアル → プレハブ →

```cpp
常駐描画シーン → 間接描画 → レンダーパイプライン → renderer → シーン → モジュール(runtime_desc::modules の順)。
破棄は逆順(先に GPU を待つ。シーンはモジュールより先に消え、モジュールのアセットへの参照を手放す)。
```

スレッド: app::run() の間は、機能ごとに触ってよいスレッドが決まっている。

```cpp
ゲームスレッド: scene()、simulation()、schedule()、アセットの load()、window() の入力以外の操作(タイトル・IME・カーソル)
描画スレッド:   swap_chain()、gpu_scene()、indirect()、pipeline()、renderer()、textures() / meshes() / materials() の update()
どのスレッドでも: jobs()、device() の作成と破棄、assets()、textures() / meshes() / materials() の load()、gpu_work().run()(描画スレッドを除く)
モジュールの機能は、それぞれのモジュールのヘッダーに書く
```

run() の前(アプリを作る間)と後は、どれを触ってもよい。

### `ne::app::frame_pacing`(構造体)

```cpp
struct frame_pacing
```

必要なときだけ描くアプリ(frame_packet::changed / offscreen_view::changed を false にする。エディタ・ランチャー)の描き方

- `u32 settle_frames = 24` — テクスチャに描くビューは、変化があってからこれだけ描き続ける(TAA・自動露出が落ち着くまで。1 以上)
- `u32 idle_wait_ms = 50` — 何も描かないフレームが続く間、ゲームスレッドは入力かこの時間まで眠る(0 なら眠らない)

### `ne::app::gpu_timing`(構造体)

```cpp
struct gpu_timing
```

GPU の時間を測る頼み(pipeline_request::measure): 初めの warmup フレームを捨ててから samples フレーム測り、トータルの時間(最初のパスの始まりから最後のパスの終わりまで)が中央値のフレームを返す

- `u32 samples = 8` — 測るフレームの数(1 以上。平均を出す)
- `u32 warmup = 2` — 捨てるフレームの数
- `bool without_vsync = true` — 測っている間はスワップチェーンの垂直同期を切る(Present が待たないので早く測り終え、待ちが時刻に入らない。間はティアリングが見えることがある)。測り終えたら元に戻す

### `ne::app::runtime_desc`(構造体)

```cpp
struct runtime_desc
```

runtime を作る設定

- `platform::window_desc window` — ウィンドウの設定
- `platform::gamepad_desc gamepad` — ゲームパッド(XInput)。enabled なら runtime が読み、frame_context::gamepads に渡す
- `bool vsync = true` — 垂直同期を待つ
- `std::string pipeline` — レンダーパイプラインの定義(render_pipeline_desc::parse())。スワップチェーンに描く
- `std::vector<std::string> view_pipelines` — テクスチャに描くビュー(frame_packet::offscreen_views。エディタのシーンのパネルなど)のパイプラインの定義。番号が offscreen_view::pipeline。それぞれパイプラインと renderer(履歴)を持つ
- `std::function<void( render::feature_registry& )> features` — 定義が使う機能を登録する。エンジンは何も登録しない(登録しない機能は実行ファイルに入らない)。組み込みを全部なら app::register_builtin_features、標準の定義の機能だけなら app::register_standard_features、1 つずつなら ne/render/builtin_features.h、UI は ui::feature
- `std::vector<const module_type*> modules` — 足すモジュール(runtime_module.h。足した順に作り、呼ぶ)。標準の定義なら app::standard_modules()
- `audio::audio_device* audio_output = nullptr` — 音を鳴らす外のデバイス(app::audio_module が自分で作らずに使う。runtime より長く生かす)。エディタが試聴と分け合う。nullptr なら app::audio_module が作る
- `rhi::device_desc device` — GPU デバイスの設定
- `u32 worker_threads = 0` — ワーカースレッドの数(0 なら論理コア数 - 1)
- `std::filesystem::path asset_directory` — アセットのフォルダ(空なら <実行ファイルのフォルダ>/assets)
- `bool assets = true` — false ならアセットのフォルダを読まない(アセットを使わないツール。一覧は空)
- `std::filesystem::path shader_directory` — シェーダーのフォルダ(空なら <実行ファイルのフォルダ>/shaders)
- `scene::simulation_desc simulation` — 固定ステップの時計の設定(既定は 60 Hz)
- `frame_pacing pacing` — フレームの速さの決め方
- `gpu_timing measurement` — GPU の時間の測り方

### `ne::app::runtime`(クラス)

```cpp
class runtime final : non_copyable
```

エンジンの各機能をまとめて作り、決まった順に破棄する

- `static result<std::unique_ptr<runtime>> create( const runtime_desc& desc )` — runtime を作る
- `job::scheduler& jobs() noexcept` — ジョブシステム
- `rhi::device& device() noexcept` — GPU デバイス
- `platform::window& window() noexcept` — メインのウィンドウ
- `platform::gamepad_service* gamepads() noexcept` — ゲームパッド(使えなければ nullptr。振動はここから)
- `sub_windows& windows() noexcept` — ツールウィンドウ(サブウィンドウ。ne/app/sub_windows.h)
- `app::gpu_work& gpu_work() noexcept` — 描画スレッドの外から GPU の作業を頼むためのインターフェース(ne/app/gpu_work.h)
- `rhi::swap_chain& swap_chain() noexcept` — メインのウィンドウのスワップチェーン
- `const asset::asset_database& assets() const noexcept` — アセットの一覧
- `render::texture_assets& textures() noexcept` — テクスチャのアセット
- `render::mesh_assets& meshes() noexcept` — メッシュのアセット
- `render::material_assets& materials() noexcept` — .nmat(mesh_renderer::materials)
- `render::gpu_scene& gpu_scene() noexcept` — 常駐描画シーン
- `render::indirect_renderer& indirect() noexcept` — GPU 駆動の描画
- `render::render_pipeline& pipeline() noexcept` — メインのビューのレンダーパイプライン
- `render::renderer& renderer() noexcept` — メインのビューの renderer
- `u32 view_pipeline_count() const noexcept` — テクスチャに描くビューのパイプラインと renderer(runtime_desc::view_pipelines の番号。描画スレッド)
- `render::render_pipeline& view_pipeline( u32 index ) noexcept` — テクスチャに描くビュー index のレンダーパイプライン
- `render::renderer& view_renderer( u32 index ) noexcept` — テクスチャに描くビュー index の renderer
- `result<void> rebuild_pipeline( u32 index, std::string_view text )` — パイプラインを定義から作り直して差し替える(描画スレッド。GPU が使い終えるのを待つ。renderer の履歴は捨てる)。index は view_pipelines の番号か swap_chain_pipeline(スワップチェーン)。失敗したら前のまま
- `const render::feature_registry& features() const noexcept` — 登録した機能の種類
- `scene::scene& scene() noexcept` — シーン
- `void clear_scene()` — シーンのエンティティを全部消し、モジュールのシーンの状態を消す(runtime_module::clear_scene())。シーンを閉じる・切り替える・エディタの再生を止めるときは、registry().clear() でなくこれを使う(ゲームスレッド)
- `scene::simulation& simulation() noexcept` — 固定ステップの時計(app::run() が毎フレーム進める。一時停止もここで)
- `const frame_pacing& pacing() const noexcept` — runtime_desc::pacing(settle_frames は 1 以上にしたもの)
- `const gpu_timing& measurement() const noexcept` — runtime_desc::measurement(samples は 1 以上にしたもの)
- `scene::frame_schedule& schedule() noexcept` — フレームのステージ(scene/frame_schedule.h)。world の update はここに登録する
- `scene::component_registry& components() noexcept` — シーンのファイルに保存するコンポーネント(scene/component_registry.h)。scene のコンポーネントと、メッシュ・プレハブを読む関数は登録済み。モジュールは自分のもの(環境光、DDGI、アニメーション、音、物理、ナビゲーション)と、そのアセットを読む関数を登録する(スケルトン・クリップは app::animation_module、音は app::audio_module)。ゲームのコンポーネントはアプリが足す
- `scene::debug_draw& debug_draw() noexcept` — デバッグ描画の線(scene/debug_draw.h。ゲームスレッドで足す)。app::run() がフレームの終わりに取り出して描画へ渡す。描くには、パイプラインの output のフェーズの ne.tonemap と ne.output の間に ne.debug_draw を置く
- `scene::scene_assets& prefabs() noexcept` — プレハブ(シーンのファイル。scene/prefab.h)。読み込みを終えたものの反映と、プレハブのインスタンスのパーツを作るのは app::run() が毎フレーム update() の前に行う。読む関数は components() に登録済み
- `const std::filesystem::path& shader_directory() const noexcept` — コンパイル済みのシェーダーのフォルダ
- `audio::audio_device* audio_output() const noexcept` — runtime_desc::audio_output(無ければ nullptr)
- `template <class T> T* find_module() noexcept` — 足したモジュール。足していなければ find_module() は nullptr、module() はアサート
- `template <class T> T& module() noexcept` — T のモジュール(足していなければ止める)
- `runtime_module* find_module( const module_type& type ) noexcept` — 種類のモジュールを探す(無ければ nullptr)
- `void for_each_module( function_ref<void( runtime_module& )> fn )` — モジュールを足した順に fn を呼ぶ(app::run() が呼ぶ)
- `result<const asset::asset_entry*> find_asset( std::string_view source ) const` — 変換前のファイルの名前(SOURCE_ROOT からの相対パス)でアセットを探す。無ければエラー
- `asset_reloader* reloader() const noexcept` — アセットの読み直しのインターフェース(ne/app/asset_reloader.h)。エディタからプレイするときだけあり、実行ファイルではいつも nullptr
- `void set_reloader( asset_reloader* next ) noexcept` — エディタのフック(ne_editor だけが呼び、ゲームのコードは呼ばない): 読み直しのインターフェースを差し込む・外す(nullptr)。エディタの source_reloader が、持つ間だけ差し込む
- `asset::asset_database& editable_assets() noexcept` — エディタのフック(ne_editor だけが呼び、ゲームのコードは呼ばない): その場で変換したアセットを一覧に足す・差し替える(asset_database::add_or_replace()。エディタの asset_cooker)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 swap_chain_pipeline = ~0u` — パイプラインの番号: runtime_desc::view_pipelines の番号か、スワップチェーン(runtime_desc::pipeline)

<a id="ne-app-runtime_module-h"></a>

## `ne/app/runtime_module.h`

runtime に足すモジュール。フレームの流れに加わるもの(環境光、DDGI、アニメーション、音、物理、ナビゲーション)はモジュールにし、使うものだけを runtime_desc::modules で足す。足さないモジュールのコードは、どこからも参照されないので実行ファイルに入らない。

```cpp
desc.modules = { &ne::app::environment_module::type, &ne::app::animation_module::type };
auto& sky = rt.module<ne::app::environment_module>().assets().load( id );
```

モジュールは自分のコンポーネントとアセットを読む関数を、作るときに runtime::components() へ登録する(エディタがシーンを読む前に要るので、シーンに保存するコンポーネントはモジュールで登録する。物理は app::physics_module、ナビゲーションは app::nav_module、音は app::audio_module、アニメーションは app::animation_module)。シーンの world(物理・ナビ・音・アニメーション)もモジュールが持ち、作るときに runtime::schedule() のステージへ登録する(アプリやエディタは world を作らない)。

呼ばれる時点(app::run()。どれも既定は何もしない):

```cpp
ゲームスレッド: extract()       update() とステージの後、シーンの差分を取り出した後。パケットごとの場所に描画へ渡すものを集める
描画スレッド:   update_assets() 描く前。読み込みの終わったアセットを最終処理する
                prepare_view()  そのパケットを描くビューに入れる
                loading_count() 読み込み中の数(render_result::loading に足す)
                asset_revision() 読み込んであるアセットの値を入れた・入れ替えた回数(asset_loader::revision() の和)。
                                 変われば全ビューを描き直す
ゲームスレッド: clear_scene()    runtime::clear_scene() がシーンのエンティティを全部消した後(シーンを閉じる・切り替える、
                                 エディタの再生を止める)。シーンにつないだ状態(鳴っているボイス、障害物の穴、群衆など)を消す
破棄の前:       release_scene()  runtime を壊すとき、シーンより先に(シーンにつないだものを手放す)
```

同じパケットの extract() と prepare_view() は重ならない(パケットはゲームスレッドと描画スレッドが交互に使う)。

### `ne::app::module_extract_context`(構造体)

```cpp
struct module_extract_context
```

ゲームスレッドで描画へ渡すものを集めるときの入力

- `const entt::registry& registry` — シーンの registry
- `const frame_packet& packet` — アプリがこのフレームに書いたパケット
- `u32 packet_index = 0` — パケットの番号(0 〜 frame_packet_count - 1)
- `scene::scene_delta& delta` — 取り出したシーンの差分(モジュールが足してよい)
- `u64 frame = 0` — フレームの番号
- `float delta_time = 0.0f` — シーンの時計が進んだ秒数(エディタで再生していない・一時停止中は 0)

### `ne::app::runtime_module`(クラス)

```cpp
class runtime_module
```

runtime に足すモジュールの基底。フレームの流れの決まった時点で呼ばれる

- `virtual void extract( const module_extract_context& context )` — ゲームスレッド。描画へ渡すものをパケットに集める
- `virtual void update_assets()` — 描画スレッド。読み込みの終わったアセットを最終処理する
- `virtual void prepare_view( u32 packet_index, render::render_view& view )` — 描画スレッド。パケットの値をビューに入れる
- `virtual u32 loading_count() const` — 読み込み中のアセットの数
- `virtual u64 asset_revision() const` — 読み込んであるアセットを入れ替えた回数
- `virtual void clear_scene()` — シーンのエンティティを全部消した後に、シーンにつないだ状態を消す
- `virtual void release_scene()` — runtime を壊すとき、シーンより先にシーンにつないだものを手放す

### `ne::app::module_type`(構造体)

```cpp
struct module_type
```

モジュールの種類: 名前と作り方の組。モジュールのクラスは static const module_type type を持つ(runtime::module<T>() が引く)

- `using create_function = result<std::unique_ptr<runtime_module>> ( * )( runtime& rt )` — モジュールを作る関数
- `std::string_view name` — 名前
- `create_function create = nullptr` — 作る関数

<a id="ne-app-runtime_settings-h"></a>

## `ne/app/runtime_settings.h`

変換済みのランタイム設定(ne/asset/runtime_settings_file.h)を読む。ゲームが起動するときに使う。

```cpp
auto pipeline = ne::app::load_runtime_pipeline();   // 変換済みのアセット(<実行ファイルのフォルダ>/assets)
desc.pipeline = pipeline ? std::move( pipeline ).value() : std::string( ne::app::standard_pipeline );
```

動き出してからは runtime のアセットの一覧から読む(read_runtime_settings( rt.assets() )。app::game_input::create( rt ) が使う)

### 関数・定数・型の別名・マクロ

- `result<asset::runtime_settings> load_runtime_settings( const std::filesystem::path& assets_directory = {} )` — assets_directory が空なら <実行ファイルのフォルダ>/assets
- `result<asset::runtime_settings> read_runtime_settings( const asset::asset_database& database )` — 読み込んだアセットの一覧(runtime::assets())から。設定のアセットが無い・読めなければエラー
- `result<std::string> load_runtime_pipeline( const std::filesystem::path& assets_directory = {} )` — ランタイム設定の pipeline の定義(変換済みの .nrp)。設定・パイプラインが無い・読めなければエラー

<a id="ne-app-scene_loading-h"></a>

## `ne/app/scene_loading.h`

シーンのファイル(.nscene。cook は文字のままコピーする)を読んで、今のシーンに作る。ゲームの始めに使う。

```cpp
auto loaded = ne::app::load_scene( rt, "scenes/main.nscene" );   // 元ファイルの assets/ からのパス
if( !loaded ) return loaded.error();                                 // 壊れている
if( loaded.value() == ne::app::scene_load::missing ) build_scene( rt );   // 無ければコードで作る
```

- 読むのは同期(シーンの文字は小さい)。メッシュなどのアセットは、いつもどおり読み込みが終わってから描かれる
- 知らないコンポーネントなど飛ばしたものはログに出す(warning)

### `ne::app::scene_load`(列挙)

```cpp
enum class scene_load : u8
```

load_scene() の結果(読んだ・シーンが無い)

- `loaded` — 読んで作った
- `missing` — そのアセットが無い(アセットの一覧に無い)

### 関数・定数・型の別名・マクロ

- `result<scene_load> load_scene( runtime& rt, std::string_view source )` — シーンのファイルを読んで今のシーンに作る

<a id="ne-app-standard_pipeline-h"></a>

## `ne/app/standard_pipeline.h`

標準のレンダーパイプライン(app::runtime_desc::pipeline にそのまま入れる定義)と、それが使う機能とモジュール:

```cpp
desc.pipeline = std::string( ne::app::standard_pipeline );
desc.features = ne::app::register_builtin_features;   // 組み込みの機能を全部(定義を後から変えても足りる。エディタで選べる)
desc.features = ne::app::register_standard_features;  // standard_pipeline が使う機能だけ(実行ファイルが小さい)
desc.modules = ne::app::standard_modules();
```

遅延ライティング(GBuffer → ライティング)に、影・AO・点光源・DDGI・レイトレーシングの反射・背景(環境、空と大気)・TAA・ブルーム・自動露出・トーンマッピング・デバッグ描画の線・UI を並べたもの。書き方と機能の一覧は render/render_pipeline.h、足し外しは runtime::pipeline()。

使わない機能は、描くものが無ければ何もしない(点光源・DDGI のボリューム・静的な物の加速構造(と、それを使うレイトレーシングの反射)・空と大気・UI・デバッグ描画の線が無いシーンなど)。

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view standard_pipeline = R"( prepare scene_upload ne.scene_upload prepare raytracing ne.scene_raytracing opaque opaque ne.gbuffer after_opaque gtao ne.gtao after_opaque shadows ne.directional_shadows after_opaque light_clusters ne.light_clusters after_opaque local_shadows ne.local_shadows after_opaque ddgi ne.ddgi after_opaque lightmaps ne.lightmaps after_opaque irradiance ne.irradiance_volume after_opaque reflections ne.reflections lighting lighting ne.lighting after_lighting background ne.environment_background after_lighting atmosphere ne.atmosphere after_lighting taa ne.taa transparent particles ne.particles post_process bloom ne.bloom post_process exposure ne.exposure output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output after_output ui ne.ui compose compose ne.compose )"`
- `void register_standard_features( render::feature_registry& registry )` — standard_pipeline に並べた機能(と、それだけ)を登録する。ほかの機能は足して登録する(ne/render/builtin_features.h)
- `void register_builtin_features( render::feature_registry& registry )` — 組み込みの機能を全部登録する(render::register_builtin_features() と ne.ui)。定義(.nrp)をエディタや後から変えても、組み込みの機能なら足りる。機能は定義に書いたときだけ作るので、登録だけなら描画は重くならない(実行ファイルが大きくなるだけ)
- `inline constexpr std::string_view forward_pipeline = R"( prepare scene_upload ne.scene_upload after_opaque shadows ne.directional_shadows lighting forward ne.forward after_lighting background ne.environment_background output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output after_output ui ne.ui compose compose ne.compose )"` — フォワードで描く簡単な定義: 1 パスで描いて光を求め(ne.forward)、環境の背景を描き、トーンマッピングして出す。平行光源の影だけを使う(影も要らなければ shadows の行を消す)。機能は register_builtin_features() で登録する
- `inline constexpr std::string_view ui_pipeline = R"( opaque background ne.background output output ne.output after_output ui ne.ui compose compose ne.compose )"` — UI だけを描く定義(シーンを描かないツール。ランチャーなど): 背景色で塗り、出力変換して、UI を重ねる
- `void register_ui_features( render::feature_registry& registry )` — ui_pipeline に並べた機能(と、それだけ)を登録する
- `inline constexpr std::string_view material_preview_pipeline = R"( lighting preview ne.material_preview after_lighting background ne.environment_background output tonemap ne.tonemap output output ne.output )"` — マテリアルの確認(エディタのマテリアルのタブ): 球を描き(ne.material_preview。render/material_preview.h)、環境の背景を描き、トーンマッピングして出す。常駐描画シーンは描かない
- `void register_material_preview_features( render::feature_registry& registry )` — material_preview_pipeline に並べた機能(と、それだけ)を登録する
- `inline constexpr std::string_view mesh_preview_pipeline = R"( lighting preview ne.mesh_preview after_lighting background ne.environment_background output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output )"` — メッシュの確認(エディタのメッシュのタブ): メッシュを描き(ne.mesh_preview。render/mesh_preview.h)、環境の背景を描き、トーンマッピングして、線(ワイヤーフレーム・境界・ボーン。scene::debug_lines)を重ねて出す。常駐描画シーンは描かない
- `void register_mesh_preview_features( render::feature_registry& registry )` — mesh_preview_pipeline に並べた機能(と、それだけ)を登録する
- `std::vector<const module_type*> standard_modules()` — standard_pipeline の機能に光を渡すモジュール: 環境光(app::environment_module)、DDGI(app::ddgi_module)、ライトマップ(app::lightmap_module)、照度のボリューム(app::irradiance_volume_module)。空と大気は ne.atmosphere のパラメータ(シーンのコンポーネントは要らない)。スキンやブレンドシェイプを描くなら app::animation_module も足す

<a id="ne-app-sub_windows-h"></a>

## `ne/app/sub_windows.h`

ツールウィンドウ(サブウィンドウ。OS のウィンドウ)。メインのウィンドウとは別に開き、UI だけを描く(エディタの「描画パスの詳細」など)。

```cpp
app::sub_windows& windows = rt.windows();
const app::window_id id = windows.open( { .title = "描画パスの詳細", .width = 1400, .height = 600 } );   // ゲームスレッド
// 毎フレーム(ゲームスレッド)
if( platform::window* w = windows.find( id ) )
{
    const platform::input_state input = w->read_input();   // 入力・大きさ・DPI・閉じる要求はウィンドウから読む
    ...
    frame.packet.windows.push_back( { .id = id, .ui = &list, .changed = dirty } );
}
windows.close( id );
```

- スレッド: open() / close() / find() / is_open() はゲームスレッドから(ロックを取るので、どのスレッドでもよい)。ウィンドウはメインスレッドが app::run() のメッセージの処理の合間に作り・壊す。スワップチェーンと描くツールは描画スレッドが持つ
- 作る: open() の後、メインスレッドが次に起きたときに作る(数フレーム後に find() で見つかる)。メインのウィンドウの持ち物にする(メインを最小化すると隠れ、メインより手前に出る)。作れなければログに出して閉じたことにする
- 描く: frame_packet::windows に入れたフレームのうち、changed か、大きさの変化・再描画の要求があったときだけ描く。SDR・垂直同期なし(メインのスワップチェーンの待ちと重ねない)。背景色で塗り、UI を重ねる(app::ui_pipeline。ne.background・ne.output・ne.ui・ne.compose を登録しておく)
- 閉じる: close() の後、描画スレッドが GPU を待ってスワップチェーンを捨て、メインスレッドがウィンドウを壊す。OS の閉じるボタンは platform::window::close_requested() を立てるだけ(閉じるかはアプリが決めて close() する)
- find() が返すウィンドウは、そのフレームの間だけ使う(close() の後は返さない)

### `ne::app::window_frame`(構造体)

```cpp
struct window_frame
```

ゲームスレッドから描画スレッドへ渡す、サブウィンドウの 1 フレーム(frame_packet::windows)

- `window_id id = no_window` — サブウィンドウの番号
- `const ui::draw_list* ui = nullptr` — 物理ピクセル。描き終わるまで書き換えない(frame_packet の決まりと同じ)
- `std::array<float, 4> background = { 0.11f, 0.12f, 0.14f, 1.0f }` — 消す色(線形)
- `bool changed = true` — false なら、大きさの変化・再描画の要求が無い限り描かない

### `ne::app::sub_windows`(クラス)

```cpp
class sub_windows final : non_copyable
```

サブウィンドウ(UI だけを描く OS のウィンドウ)をまとめる

- `sub_windows()` — 空で作る
- `window_id open( const platform::window_desc& desc )` — サブウィンドウを開くよう頼む(ゲームスレッドから呼ぶ。作るのはメインスレッドで、数フレーム後)
- `void close( window_id id )` — サブウィンドウを閉じる
- `platform::window* find( window_id id ) noexcept` — サブウィンドウ(作り終えていない・閉じたなら nullptr。そのフレームの間だけ使う)
- `bool is_open( window_id id ) const noexcept` — open() して close() していない(まだ作っていなくても)
- `bool update_main( platform::window& main )` — --- app::run() が呼ぶ ---メインスレッド: 頼まれたウィンドウを作り(main の持ち物にし、入力で main の待ちも起こす)、片付け終えたものを壊す。作る・壊すものがあれば true
- `bool prepare( rhi::device& device, const render::feature_registry& registry, const std::filesystem::path& shaders, std::span<const window_frame> frames )` — 描画スレッド(フレームの外): 閉じるものの GPU を待って片付け、描くものの準備(スワップチェーン・大きさ)。描くものがあれば true
- `void draw( rhi::command_context& commands )` — 描画スレッド(device の begin_frame() と end_frame() の間): prepare() で決めたものを描く
- `void release_rendering()` — 描画スレッド(終わるとき。GPU は待ってある): スワップチェーンと描くツールを捨てる
- `void set_waker( std::function<void()> wake )` — メインスレッドを起こす(片付け終えたものを壊すため)。app::run() が入れる

### 関数・定数・型の別名・マクロ

- `using window_id = u32` — サブウィンドウの番号
- `inline constexpr window_id no_window = 0` — サブウィンドウが無いことを表す番号

<a id="ne-app-system_clipboard-h"></a>

## `ne/app/system_clipboard.h`

app::system_clipboard: OS のクリップボードを、入力フィールド(ui::text_field_options::board など)に渡す形にしたもの。

### `ne::app::system_clipboard`(クラス)

```cpp
class system_clipboard final : public ui::clipboard
```

OS のクリップボード

- `std::string text() override` — クリップボードの文字
- `void set_text( std::string_view utf8 ) override` — 文字をクリップボードに入れる

<a id="ne-app-terrain_module-h"></a>

## `ne/app/terrain_module.h`

地形のモジュール(runtime_module.h)。ne_app に置き、ne_terrain を PRIVATE でリンクする(地形のヘッダーを使うゲームは ne_terrain をリンクし、描画の機能を terrain::register_features() で登録する)。

```cpp
desc.modules.push_back( &ne::app::terrain_module::type );
ne::terrain::height_field& field = rt.module<ne::app::terrain_module>().field();
field = ne::terrain::height_field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );
field.modify( field.bounds(), []( ne::u32 x, ne::u32 z, float& h ) { h = ...; } );
auto hit = ne::terrain::raycast( field, module.tree(), origin, direction );
```

- ゲームスレッドで field() を書き換える。extract() で変わったタイルを集め、描画スレッドへ渡す(描画しないフレームがあっても失わない。全ビューを描き直す)
- 描画スレッド(prepare_view): 受け取った変更を terrain::gpu_terrain に入れ、ビューの parameters に terrain::terrain_view を入れる
- 水の計算(set_water_simulation())は描画スレッドが持つ(GPU)
- シーンを空にしたら(runtime::clear_scene()。エディタの再生を止めるなど)地形も消す。地形はシーンのファイルに入らない(ゲームが作る。保存は後で)

### `ne::app::terrain_module`(クラス)

```cpp
class terrain_module final : public runtime_module
```

- `static const module_type type`
- `explicit terrain_module( runtime& rt )`
- `terrain::height_field& field() noexcept` — 地形の高さ(ゲームスレッド)。入れ替えてもよい(大きさが変われば全部を送り直す)
- `const terrain::lod_tree& tree()` — field() の高さの最小・最大(ゲームスレッド。レイキャスト terrain::raycast() に渡す)。前に呼んでから field() を書き換えていれば、変わったタイルだけを反映してから返す
- `terrain::lod_settings& lod() noexcept` — LOD の選び方と、仮の見た目(ゲームスレッド。次のフレームから使う)
- `terrain::terrain_look& look() noexcept`
- `terrain::water_look& water() noexcept` — 水の見た目(ne.terrain_water)
- `terrain::grass_look& grass() noexcept` — 草の見た目と生やし方(ne.terrain_grass。enabled で生やす)
- `terrain::terrain_overlay& overlay() noexcept` — 地形に重ねて描くグリッドと範囲の強調(ne.terrain)
- `terrain::cell_paint& cells() noexcept` — マスごとに塗るレイヤー(道など。ゲームスレッド。入れ替えてもよい。変わった行を描画へ送る)
- `terrain::cell_paint& cover( u32 index ) noexcept` — マスごとの覆い(index は terrain::max_covers まで。0〜255 = 0〜1。森の地面・苔など。terrain_material::covers[ index ] をこの重みで混ぜる。覆い 0 は草も減らす)。格子は cells() と同じにする(違えば描かない)。書き換え方は cells() と同じ
- `terrain::cell_paint& canopy() noexcept` — マスごとの樹冠の上端の、地面からの高さ(terrain::canopy_unit 単位。0 は樹冠が無い)。ne.terrain_canopy が森の密度の覆いと合わせて、樹冠の中に入るほど空の光を減らす(無ければ高さ一定)。格子と書き換え方は cover() と同じ
- `scene::strategy_camera_ground camera_ground()` — 地面を見下ろすカメラ(scene::strategy_camera)が使う地面の高さ(地面と水面の高いほう。ゲームスレッドで呼ぶ)
- `void set_material( terrain::terrain_material material )` — テクスチャのレイヤー(terrain/material.h。次のフレームから使う。テクスチャはゲームが rt.textures() で読む)
- `terrain::waterfall_look& falls() noexcept` — 滝(ne.terrain_waterfalls。水の計算が見つけたもの)の見た目
- `void set_far_layers( std::vector<terrain::far_layer_source> layers )` — 遠景の層(本体の地形の外を粗い格子で。内側から terrain::max_far_layers まで。ゲームスレッド。空で消す。clear_scene() でも消える。terrain/far_layer.h)。層の穴は 1 つ内側の層(最初の層は field())の範囲。高さと描く水面は height_field の heights() と surface()、覆い 0(森など)があれば地面に混ぜる。ne.terrain が地面を、ne.terrain_water が水面を描く(影・草・マスの塗り・覆い 1・2・水の計算は無い。terrain::terrain_far_layer)
- `void set_water_simulation( terrain::water_simulation_setup setup )` — 浅水方程式で水を流す(GPU。ne.terrain_water_simulation がフレームごとにシーンの時計の分だけ進め、描く水面を書く)。地形を送った後に始める(field() を入れ替えたら呼び直す。湧く所も海も水も無い setup で止める。clear_scene() でも止まる)。field() の水は生成の水のまま(計算の水は water_snapshot())
- `void set_water_inflow_scale( float scale ) noexcept` — 湧く量の倍率(大雨・干ばつ。1 が平常。次のフレームから)
- `float water_inflow_scale() const noexcept`
- `float water_warm_up_remaining() const noexcept` — 始める前の先回し(water_simulation_setup::warm_up)の残りの秒(0 なら終わった。描画スレッドから少し遅れて届く)
- `std::unique_ptr<terrain::water_report> take_water_report()`
- `std::shared_ptr<const terrain::water_snapshot> water_snapshot() const` — 計算の水深のスナップショット(ゲームの判定用。どのスレッドからでも。計算が無い・まだ作っていなければ nullptr。gpu_shallow_water が snapshot_settings().interval フレームごとに作り、描画スレッドから少し遅れて届く)
- `void extract( const module_extract_context& context ) override`
- `void prepare_view( u32 packet_index, render::render_view& view ) override`
- `u64 asset_revision() const override`
- `void clear_scene() override`
- `void release_scene() override`

<a id="ne-app-ui_font_faces-h"></a>

## `ne/app/ui_font_faces.h`

app::ui_font_faces: .nss の @font-face { font-family: 系統; src: "fonts/Title.ttf"; } のフォントを読み、系統に足す(ui_screen とエディタのプレビューが使う)。

```cpp
app::ui_font_faces faces( rt.assets(), rt.jobs(), &m_fonts.library() );   // base: コピーして使う系統(無ければ nullptr)
doc.set_fonts( faces.library() );
faces.request( sheets, "ui/main.nui" );   // スタイルシートを読み直したら、そのつど
faces.update();                           // 毎フレーム: 読み終わったフォントを足す(base が変わったらコピー直す)
```

- library() は base の系統をコピーしたものに、@font-face の系統を足したもの(既定の系統は base の既定。無い字はそのフォントで出る)
- src は assets/ からのパス(アセットの元のファイルの名前)。アセットに無ければログに出す
- 一度読んだフォントは、@font-face を消しても持っておく(系統からは外す)

ゲームスレッドで使う。壊す順: library() を使う document を先に壊す

### `ne::app::ui_font_faces`(クラス)

```cpp
class ui_font_faces final : non_copyable
```

.nss の @font-face のフォントを読み、系統に足す

- `ui_font_faces( const asset::asset_database& assets, job::scheduler& jobs, const ui::font_library* base )` — アセットの一覧・ジョブシステム・元にする系統を受け取って作る
- `const ui::font_library& library() const noexcept` — 足したフォントの系統
- `void request( std::span<const ui::style_sheet* const> sheets, std::string_view owner )` — sheets の @font-face を使う(新しいものは読み始める。owner はログに出す名前)
- `bool update()` — フォントの系統を更新する(作り直したら true)

<a id="ne-app-ui_fonts-h"></a>

## `ne/app/ui_fonts.h`

app::ui_fonts: 画面の UI のフォント。ne の言語とフォントの表(ne/core/language_catalog.h)のうち、アセットの fonts/ にあるものを読み、読み終わったものから系統(既定 "body")に足す。

```cpp
app::ui_fonts fonts( rt );
doc.set_fonts( fonts.library() );   // 系統と言語が変わると document が並べ直す
fonts.update();                     // 毎フレーム(ゲームスレッド)
```

- 足す順は表の順。言語を付けたフォントは、その言語のときに先に使う(font_library::add())
- 自分で選んだフォントを使うなら、library() に直接足す
- 壊す順: このフォントを使う document を先に壊す(library() はフォントを参照する)

### `ne::app::ui_fonts`(クラス)

```cpp
class ui_fonts final : non_copyable
```

画面の UI のフォント(アセットの fonts/ にあるものを読む)

- `ui_fonts( const asset::asset_database& assets, job::scheduler& jobs, std::string_view family = "body" )` — アセットの一覧とジョブシステムを受け取って作る
- `explicit ui_fonts( runtime& rt, std::string_view family = "body" )` — runtime を受け取って作る
- `void update()` — 読み終わったフォントを系統に足す
- `ui::font_library& library() noexcept` — フォントの系統
- `void set_language( std::string_view tag )` — 言語を変える(BCP 47。言語に合うフォントを先に使う)
- `std::size_t count() const noexcept` — 読むフォントの数(アセットにあったもの)
- `bool ready() const noexcept` — すべてのフォントを系統に足した

<a id="ne-app-ui_images-h"></a>

## `ne/app/ui_images.h`

app::ui_images: .nui の <image src="textures/coin.png"/> と、.nss の url( textures/panel.png )(背景の画像・枠の画像)のテクスチャを読み、ui::document に同じ名前で登録する(ui_screen とエディタのプレビューが使う)。

```cpp
app::ui_images images( rt.assets(), rt.textures() );
images.request( markup, sheets, "ui/main.nui" );  // .nui か .nss を読み直したら、そのつど(使わなくなったものは放す)
… 毎フレーム …
images.update( doc, markup, instance );           // 読み終わったら登録し、作ってある要素の絵を替える
```

- src と url() は assets/ からのパス(アセットの元のファイルの名前)。アセットに無ければログに出し、場所だけ空ける
- 読み直したテクスチャ(変換し直した)も update() で替わる
- テンプレートから作った要素は、作るときに登録してあれば絵が付く(登録より前に作ったものは呼ぶ側が作り直す)

ゲームスレッドで使う。

### `ne::app::ui_images`(クラス)

```cpp
class ui_images final : non_copyable
```

.nui の <image> のテクスチャを読み、document に登録する

- `ui_images( const asset::asset_database& assets, render::texture_assets& textures )` — アセットの一覧とテクスチャのアセットを受け取って作る
- `void request( const ui::markup& markup, std::span<const ui::style_sheet* const> sheets, std::string_view owner )` — markup の <image src>・style の url() と、sheets の規則の url() を読み始める(owner はログに出す名前)
- `bool update( ui::document& doc, const ui::markup& markup, const ui::markup_instance& instance )` — 読み終わった(替わった)テクスチャを doc に登録し、instance の要素の絵を替える。何か替えたら true

<a id="ne-app-ui_screen-h"></a>

## `ne/app/ui_screen.h`

app::ui_screen: UI のファイル(.nui)を 1 つ読み、画面に重ねて出す(ゲームの画面の UI)。

```cpp
app::ui_fonts m_fonts{ rt };
auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library() );   // アセットの元のファイルの名前
screen->on_rebuild( [ this ] { m_title = m_screen->find( "title" ); } );   // 読み直して要素を作り直したら引き直す
… 毎フレーム(ゲームの update() の中)…
m_fonts.update();
screen->process( frame );                  // 1. 読み直し・入力(UI の上のポインタは UI が取る)
if( screen->clicked( "start" ) ) { … }     // 2. 押されたものを聞き、要素を変える
screen->draw( frame, rt.window().dpi_scale() );   // 3. 並べて描く(frame.packet に ui::ui_overlay を入れる)
```

- 入力: ui::interaction を持つ。乗っている・押している要素に :hover・:pressed が付き(.nss で見た目を変える)、clicked() で押されたかを聞く。id で聞けば、読み直して要素を作り直しても引き直さなくてよい。UI の上のポインタと、入力フィールドに打っている間のキーはゲームに渡らない(input_focus。ゲームの操作は frame.focus.game_input() で読む)。何も無い所(ルート)はゲームに渡る
- キーボード・ゲームパッドで選ぶ(set_navigation( true, "start" ) など。既定は切ってある): 矢印キー・十字キー・左スティックで focusable の要素を移り(.nss の focusable: true。:focus で見た目を変える)、Enter・Space・A で押す(clicked() に届く)。有効な間は、キーボードとゲームパッドを UI が取る(ゲームには渡らない)。Esc・B は cancelled() で知らせる(閉じるのはゲームが決める)。マウスで何も無い所を押してフォーカスが外れたら、選ぶのをやめる(navigation() が false になり、キーとゲームパッドはゲームへ)
- 入力のウィジェットは .nui に <slider id="volume" max="100" step="5"/> のように書き(ne/ui/markup.h)、毎フレーム process() の後に if( screen->edit( "volume", settings.volume ) ) { … } で変数とつなぐ(人が変えていれば書いて true、そうでなければ変数の値を見せる)。読み直して要素を作り直しても、そのままつながる。変数の型・選択肢の替え方は widgets()(ne/ui/markup_widgets.h)
- 閉じるまでほかを操作させない窓は ui::confirm_dialog( screen->doc(), screen->input() )(ne/ui/confirm_dialog.h)。開いている間は、選ぶのを切っていてもキーボード・ゲームパッドで操作でき、どちらもゲームには渡らない
- ui::dropdown・ui::context_menu は popups() に出す(ui::dropdown( screen->doc(), screen->input(), screen->popups(), 置く要素, 選択肢 ))。開いている間は、ポインタ・キーボード・ゲームパッドをメニューが使い、ゲームにも後ろの画面にも渡らない。見た目は .nui のシートではなく組み込みのもの(変えるなら popups().add_style_sheet())
- .nui の tooltip 属性(document::set_tooltip())の文字は、要素に乗るか、選んでしばらくすると出す(ui::tooltip。見た目は .ne-tooltip)
- ほかの UI を同じ画面に重ねるなら、draw() の extra で同じ描く物に描き足す(ui::ui_overlay はパケットに 1 つ)
- <stylesheet src> は .nui の元のファイルの名前からの相対で、アセットの一覧から引く(変換しても名前で見つかる)
- <image src> と .nss の url() は assets/ からのパスで、テクスチャを読み終わったら process() で絵が付く(app::ui_images)
- .nss の @font-face は、fonts の系統をコピーしたものに足して使う(app::ui_font_faces。読み終わったら process() で並べ直す)
- strings(app::ui_strings::table())があれば、文字の "@キー" を訳す。言語を変えると process() で書き直す。後から作った要素は localize()
- 読み直し(エディタからプレイするときだけ。app::asset_reloader):.nss が変わったら見た目だけが変わる(要素はそのまま)。.nui が変わったら要素を作り直し、on_rebuild を呼ぶ。書き間違いのある .nui は読まない(前のまま。ログに出す)。実行ファイルでは何もしない

ゲームスレッドで使う。

### `ne::app::ui_screen_desc`(構造体)

```cpp
struct ui_screen_desc
```

ui_screen を作る設定

- `const asset::asset_database& assets` — アセットの一覧
- `std::string source` — .nui の元のファイルの名前("ui/main.nui")
- `asset_reloader* reloader = nullptr` — 監視に使う asset_reloader(runtime::reloader()。無ければ読み直さない)
- `const ui::font_library* fonts = nullptr` — フォントの系統(nullptr なら既定)
- `render::texture_assets* textures = nullptr` — <image src> を読む(runtime::textures()。無ければ src の画像は出ない)
- `job::scheduler* jobs = nullptr` — .nss の @font-face を読む(runtime::jobs()。無ければ fonts をそのまま使う)
- `const ui::text_lookup* strings = nullptr` — "@キー" の文字を訳す(app::ui_strings::table()。無ければ書いたまま)
- `bool navigation = false` — キーボード・ゲームパッドで選ぶ(set_navigation())

### `ne::app::ui_screen`(クラス)

```cpp
class ui_screen final : non_copyable
```

UI のファイル(.nui)を 1 つ読み、画面に重ねて出す

- `static result<std::unique_ptr<ui_screen>> create( ui_screen_desc desc )` — ui_screen を作る
- `static result<std::unique_ptr<ui_screen>> create( runtime& rt, std::string_view source, const ui::font_library* fonts = nullptr, const ui::text_lookup* strings = nullptr )` — runtime と UI のファイルの名前から ui_screen を作る
- `ui::document& doc() noexcept` — 要素の木
- `ui::interaction& input() noexcept` — 入力
- `ui::ui_root& popups() noexcept` — メニューを出すレイヤー(画面の UI の手前)
- `ui::markup_widgets& widgets() noexcept` — .nui に書いたウィジェット
- `template <ui::widget_variable T> bool edit( std::string_view id, T& variable )` — id のウィジェットと変数をつなぐ(ui::markup_widgets::edit())
- `template <ui::widget_variable T> bool edit( ui::node n, T& variable )` — 要素のウィジェットと変数をつなぐ(テンプレートから作ったものなど)
- `ui::markup_instance instantiate_template( std::string_view name, ui::node parent )` — テンプレートの中身を parent の子に作る(ウィジェットも作り、"@キー" も訳す)
- `ui::node find( std::string_view id ) const noexcept` — id の要素(無ければ無効)
- `bool clicked( std::string_view id ) const noexcept` — このフレームに id の要素を押した
- `bool clicked( ui::node n ) const noexcept` — このフレームに要素を押した
- `bool hovered( std::string_view id ) const noexcept` — id の要素の上にポインタがある
- `bool hovered( ui::node n ) const noexcept` — 要素の上にポインタがある
- `const ui::markup& markup() const noexcept` — 読んだ .nui
- `const ui::markup_instance& instance() const noexcept` — 作った要素の表
- `void on_rebuild( std::function<void()> fn )` — 読み直したときに呼ぶ関数を決める
- `void localize( ui::node root )` — 後から作った要素(テンプレートなど)の "@キー" を訳す(strings があるとき。言語が変わると書き直す)
- `void set_navigation( bool on, std::string_view first = {} )` — キーボード・ゲームパッドで選ぶ。有効にするとき first の id があれば、そこにフォーカスを置く。切るとフォーカスを外す
- `bool navigation() const noexcept` — キーかゲームパッドで操作している
- `bool cancelled() const noexcept` — このフレームに戻る操作をした(Esc・B ボタン)
- `ui::node focus() const noexcept` — フォーカスのある要素
- `bool focused( std::string_view id ) const noexcept` — id の要素にフォーカスがある
- `void process( frame_context& frame )` — 1 フレーム: process() → (ゲームが聞く・変える)→ draw() apply_reloads() と入力(当たり判定は前のフレームの並び)。frame.focus に足す
- `void draw( frame_context& frame, float scale )` — layout() → paint()(→ extra で描き足す)して、frame.packet に ui::ui_overlay を入れる
- `void draw( frame_context& frame, float scale, function_ref<void( ui::draw_list& )> extra )` — 描く(extra で線などを足せる)
- `bool apply_reloads()` — ウィジェットごと(テスト・自分で描くとき) 変わったファイルを読み直す。要素を作り直したら true
- `void layout( glm::vec2 viewport, float scale, float delta_time )` — 並べる
- `ui::draw_list& paint( u32 packet_index )` — packet_index のパケットの描く物(描き終わるまで書き換えない)

<a id="ne-app-ui_strings-h"></a>

## `ne/app/ui_strings.h`

app::ui_strings: ゲームの UI の文字の表。assets/strings/<言語>.ntxt(ゲームが対応する言語ごと)を読み、ui::string_table に入れる。

```cpp
app::ui_strings strings( rt, languages, &m_fonts );   // languages の最初が頼りの言語(訳の無いキーはこの言語で)
auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library(), &strings.table() );   // "@キー" を訳す
strings.set_language( "ja" );                          // 文字とフォントの言語を一緒に切り替える
strings.text( "hud.stop" );                            // C++ で書く文字(無ければ "@hud.stop")
strings.format( "hud.score", { { "points", "120" } } ); // {points} を埋める(ui::format_string())
strings.update();                                      // 毎フレーム: 書き換えた .ntxt を読み直す(エディタからプレイするときだけ)
```

- 表の無い言語はログに出す(その言語のときは頼りの言語で出す)。書き間違いの行もログに出して飛ばす

ゲームスレッドで使う

### `ne::app::ui_strings`(クラス)

```cpp
class ui_strings final : non_copyable
```

ゲームの UI のテキストの表(言語ごとの .ntxt を読む)

- `ui_strings( const asset::asset_database& assets, asset_reloader* reloader, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr )` — fonts があれば set_language() でフォントの言語も替える
- `ui_strings( runtime& rt, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr )` — runtime と対応する言語を受け取って作る
- `const ui::string_table& table() const noexcept` — テキストの表
- `void set_language( std::string_view tag )` — 言語を変える
- `const std::string& language() const noexcept` — 今の言語(set_language() に渡したもの)
- `std::string text( std::string_view key ) const` — キーのテキスト(今の言語 → フォールバックの言語 → "@キー" の順に探す)
- `std::string format( std::string_view key, std::initializer_list<ui::string_arg> args ) const` — テキストに引数を入れる
- `void update()` — 書き換えた表を読み直す
- `static std::string source_of( std::string_view tag )` — 言語の .ntxt のファイルの名前("strings/<言語>.ntxt")

<a id="ne-app-view_target-h"></a>

## `ne/app/view_target.h`

テクスチャに描くビューの描く先(frame_packet::offscreen_views)。エディタのシーンのパネルなど、UI の中に 3D を描くときに使う。

```cpp
app::view_target target( rt.device() );
// ゲームスレッド、毎フレーム(パネルが隠れていても呼ぶ。今の大きさを渡せばよい)
target.resize( panel_size, frame );   // 物理ピクセル。変われば作り直す
frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target.target(), .view = …, .lens = … } );
doc.set_image( panel_image, { .texture = target.bindless(), .size = … } );   // UI(スワップチェーンのビュー)に画像として出す
```

- 前のテクスチャは、それを使ったパケットを描画スレッドが描き終えるまで(frame_context::rendered で分かる)残してから破棄する。すぐに破棄すると、まだ描いていないパケットが消えたテクスチャを指す
- 形式は r8g8b8a8_unorm_srgb(SDR。UI がそのまま画像として読める)。描画スレッドは、描き終えたテクスチャを shader_resource の状態に戻す(同じフレームの後のビューの UI が読める)
- ゲームスレッドで使う。作り直すときの rhi::device の作成・破棄は、描画中のフレームが終わるまで待つ(device のロック)

### `ne::app::view_target`(クラス)

```cpp
class view_target final : non_copyable
```

テクスチャに描くビューの描く先

- `static constexpr rhi::format format = rhi::format::r8g8b8a8_unorm_srgb` — テクスチャの形式
- `explicit view_target( rhi::device& device, std::string_view name = "view_target" )` — デバイスを受け取って作る
- `void resize( glm::uvec2 extent, const frame_context& frame )` — 大きさを合わせる(物理ピクセル)。0 を含むならテクスチャを捨てる。作れなければ空のまま(ログに出す)。描き終えたフレーム(frame.rendered)を見て、退けたテクスチャを破棄する
- `bool valid() const noexcept` — テクスチャがある
- `glm::uvec2 size() const noexcept` — テクスチャの大きさ
- `rhi::texture_handle texture() const noexcept` — テクスチャ
- `u32 bindless() const noexcept` — UI の画像(image_content::texture)に渡す
- `render::render_target target() const noexcept` — offscreen_view::target に入れる(空なら描かない)
- `u64 id() const noexcept` — offscreen_view::view_key に入れる(ビューごとに違う。大きさを変えても同じ)
