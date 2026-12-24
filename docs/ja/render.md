# render — 描画(レンダーグラフ・描画の機能・常駐描画シーン)

描画。シーンの差分を受け取る常駐描画シーンと、描画の機能(`render_feature`)を並べたレンダーパイプラインで、1 つのビューを描く。描画スレッドで使う。

**流れ(1 フレーム)**

1. ゲームスレッドが、シーンの差分(`scene_delta`)とカメラをフレームパケットに入れる(`app::run()` が行う)。
2. 描画スレッドが、差分を `gpu_scene`(GPU 上のインスタンスのバッファ)に入れる。
3. `renderer` が、パイプラインの機能を順に `build()` してレンダーグラフを組み、`compile()` して `execute()` する。
4. 機能どうしは、ブラックボードのスロット(`slots.h`)だけでリソースを受け渡す。

**主な型**

| 型 | 役割 |
| --- | --- |
| `render_feature` | 描画の機能の単位(GBuffer・ライティング・SSAO・トーンマップなど)。組み込みの機能もユーザーの機能も、同じインターフェースで作る |
| `render_pipeline` / `render_pipeline_desc` | どの機能を、どのフェーズに、どの順で、どの設定で使うか。定義は文字で保存できる(`.nrp`) |
| `feature_registry` | 機能の種類の名前 → 作り方。使う機能だけを登録する(`builtin_features.h`) |
| `render_graph` | パスとリソースの宣言から、不要なパスの除去・一時リソースの確保・バリアを自動で行う |
| `renderer` | 1 つのビューを描く。ビューの履歴(前のフレームのカメラなど)を持つ |
| `gpu_scene` / `indirect_renderer` | 常駐描画シーンと、GPU 駆動の描画(視錐台カリングと ExecuteIndirect) |
| `mesh_assets` / `texture_assets` / `material_assets` | GPU へ送るアセットの読み込み |

機能を足すときは、`render_feature` を継承して `build()` を書き、`feature_registry::add()` で登録し、パイプラインの定義に 1 行足す。レンダーグラフの使い方は [`render_graph.h`](#ne-render-render_graph-h) の例にある。

## ヘッダー

- [`ne/render/atmosphere.h`](#ne-render-atmosphere-h) — 空と大気(ne.atmosphere)の値
- [`ne/render/blackboard.h`](#ne-render-blackboard-h) — 描画の機能どうしでリソースを受け渡すブラックボード
- [`ne/render/builtin_features.h`](#ne-render-builtin_features-h) — 組み込みの描画の機能の種類
- [`ne/render/ddgi.h`](#ne-render-ddgi-h) — DDGI(実行時に更新するプローブの間接光)
- [`ne/render/ddgi_planner.h`](#ne-render-ddgi_planner-h) — DDGI の置き場とベイクの計画
- [`ne/render/depth_of_field.h`](#ne-render-depth_of_field-h) — 被写界深度(カメラのレンズとぼけの大きさ)
- [`ne/render/environment.h`](#ne-render-environment-h) — 環境光(IBL)
- [`ne/render/environment_bake.h`](#ne-render-environment_bake-h) — CPU で環境光を作る
- [`ne/render/environment_capture.h`](#ne-render-environment_capture-h) — 環境マップの撮影
- [`ne/render/gpu_mesh.h`](#ne-render-gpu_mesh-h) — GPU に転送したメッシュ
- [`ne/render/gpu_scene.h`](#ne-render-gpu_scene-h) — 常駐描画シーン(差分だけを GPU に書く)
- [`ne/render/gpu_texture.h`](#ne-render-gpu_texture-h) — GPU に転送したテクスチャと、その読み込み
- [`ne/render/indirect_renderer.h`](#ne-render-indirect_renderer-h) — GPU 駆動の描画(カリングと ExecuteIndirect)
- [`ne/render/irradiance_volume.h`](#ne-render-irradiance_volume-h) — 照度のボリューム(動的な物のベイクした間接光)
- [`ne/render/lightmap_atlas.h`](#ne-render-lightmap_atlas-h) — ライトマップのアトラス
- [`ne/render/lightmaps.h`](#ne-render-lightmaps-h) — ライトマップ(静的な物の間接光)
- [`ne/render/local_lights.h`](#ne-render-local_lights-h) — 点光源とスポットライト
- [`ne/render/local_shadows.h`](#ne-render-local_shadows-h) — 点光源・スポットライトの影の計画
- [`ne/render/material_assets.h`](#ne-render-material_assets-h) — マテリアルのアセット(.nmat)
- [`ne/render/material_preview.h`](#ne-render-material_preview-h) — マテリアルの確認のビューの入力
- [`ne/render/mesh_assets.h`](#ne-render-mesh_assets-h) — メッシュのアセットの読み込み
- [`ne/render/mesh_preview.h`](#ne-render-mesh_preview-h) — メッシュの確認のビューの入力
- [`ne/render/outline.h`](#ne-render-outline-h) — 選んだ物の輪郭線
- [`ne/render/parameter.h`](#ne-render-parameter-h) — 描画の機能のパラメータ
- [`ne/render/particles.h`](#ne-render-particles-h) — GPU パーティクル
- [`ne/render/picking.h`](#ne-render-picking-h) — 画面の点に描かれたものを GPU で調べる
- [`ne/render/render_feature.h`](#ne-render-render_feature-h) — 描画の機能のインターフェース
- [`ne/render/render_graph.h`](#ne-render-render_graph-h) — レンダーグラフ
- [`ne/render/render_pipeline.h`](#ne-render-render_pipeline-h) — レンダーパイプラインの定義と実体
- [`ne/render/render_target.h`](#ne-render-render_target-h) — 描く先(スワップチェーンかテクスチャ)
- [`ne/render/renderer.h`](#ne-render-renderer-h) — 1 つのビューをレンダーパイプラインで描く
- [`ne/render/scene_raytracing.h`](#ne-render-scene_raytracing-h) — シーンのレイトレーシングの加速構造
- [`ne/render/shadow_cascades.h`](#ne-render-shadow_cascades-h) — カスケードシャドウの計算
- [`ne/render/shared_resources.h`](#ne-render-shared_resources-h) — 描画の機能どうしで共有するリソース
- [`ne/render/slots.h`](#ne-render-slots-h) — 組み込みのブラックボードのスロット
- [`ne/render/view_constants.h`](#ne-render-view_constants-h) — ビューごとの共通の定数

<a id="ne-render-atmosphere-h"></a>

## `ne/render/atmosphere.h`

空と大気(Hillaire 2020)を描く機能 ne.atmosphere(after_lighting)の値。式と表の形は ne/interop/atmosphere.h。

大気の値(atmosphere_settings)は ne.atmosphere のパラメータ(レンダーパイプラインの定義・render_pipeline::set_parameter())。ne.atmosphere は prepare_view() で、その値とビューの平行光源(太陽)から atmosphere_lighting を作ってビューに入れる(apply_atmosphere())。パラメータ enabled が false なら何もしない。ne.atmosphere は何も描かれていない所に空と太陽の円盤を描き(ne.lighting が描いた背景は使わない)、描かれた物には空気遠近を掛ける。表は、透過率と多重散乱は大気が変わったとき、空の見え方と空気遠近はカメラの高さ・太陽の天頂角が変わったときだけ作り直す(どちらもカメラの向きによらない)。パラメータ sky_lighting なら、シーンに環境光の環境(environment_light::environment)が無いとき、地面から見た空を環境光(environment_lighting::lighting)にする(シーンの環境があればそれが勝つ)。CPU で同じ式を積み(atmosphere_tables、atmosphere_sky_panorama())、キューブマップと SH にする(ne/render/environment_bake.h)。

### `ne::render::atmosphere_settings`(構造体)

```cpp
struct atmosphere_settings
```

大気の値(既定は地球)。km と 1/km

- `float ground_height = 0.0f` — 地面(惑星の表面)のワールドの高さ(m)
- `float planet_radius = 6360.0f` — 惑星の半径(km)
- `float atmosphere_height = 100.0f` — 大気の厚さ(km)
- `glm::vec3 rayleigh_scattering = glm::vec3( 0.005802f, 0.013558f, 0.033100f )` — レイリー散乱の係数(1/km。空気の分子による散乱で、空が青くなる)
- `float rayleigh_scale_height = 8.0f` — レイリー散乱の高さのスケール(km)
- `glm::vec3 mie_scattering = glm::vec3( 0.003996f )` — ミー散乱の係数(1/km。エアロゾルによる散乱で、地平線の霞と太陽の周りの明るさになる)
- `glm::vec3 mie_absorption = glm::vec3( 0.000444f )` — ミー散乱の吸収係数(1/km)
- `float mie_scale_height = 1.2f` — ミー散乱の高さのスケール(km)
- `float mie_anisotropy = 0.8f` — ミー散乱の前方への偏り(0 で等方。1 に近いほど光の進む向きに散る)
- `glm::vec3 ozone_absorption = glm::vec3( 0.000650f, 0.001881f, 0.000085f )` — オゾンのレイヤーの中心での吸収係数(1/km。夕方の空の色になる)
- `float ozone_center = 25.0f` — オゾンの層の中心の高さ(km)
- `float ozone_width = 30.0f` — オゾンのレイヤーの厚さ(km。中心で最も濃い三角の分布)
- `glm::vec3 ground_albedo = glm::vec3( 0.3f )` — 地面の反射率(多重散乱に入る)
- `float multiple_scattering = 1.0f` — 多重散乱に掛ける倍率(1 が物理的に正しい値)
- `float sun_angular_radius = 0.004669f` — 太陽の円盤の半径(ラジアン。0.2675 度。0 なら描かない)
- `bool tint_sun = true` — 太陽の光を、大気を通って届く分(夕方は赤く暗い)にする

### `ne::render::atmosphere_lighting`(構造体)

```cpp
struct atmosphere_lighting
```

大気の中の光(太陽の照度と空の環境光。CPU の表から求める)

- `shader::atmosphere::parameters parameters{}` — 大気の値(シェーダーの形。単位は km と 1/km)
- `float ground_height = 0.0f` — 地面(惑星の表面)のワールドの高さ(m)
- `glm::vec3 sun_direction = glm::vec3( 0.0f, 1.0f, 0.0f )` — 太陽への向き(単位。平行光源の進む向きの逆)
- `glm::vec3 sun_illuminance = glm::vec3( 0.0f )` — 大気の外での太陽の照度(線形 RGB)
- `float sun_angular_radius = 0.0f` — 太陽の円盤の半径(ラジアン。0 なら描かない)

### `ne::render::atmosphere_tables`(クラス)

```cpp
class atmosphere_tables
```

CPU の透過率・多重散乱の表(GPU の表と同じ大きさ・割り付け・式)。作るのに数十 ms かかる

- `explicit atmosphere_tables( const shader::atmosphere::parameters& values )` — 大気の値から表を作る
- `const shader::atmosphere::parameters& parameters() const noexcept` — 表を作った大気の値
- `glm::vec3 transmittance( float r, float mu ) const noexcept` — 高さ r から cos μ の向きに大気の上までの透過率
- `glm::vec3 multiple_scattering( float r, float sun_zenith_cos ) const noexcept` — 高さ r・太陽の天頂角の cos から、2 回目より後の散乱(多重散乱)の量

### 関数・定数・型の別名・マクロ

- `shader::atmosphere::parameters to_gpu( const atmosphere_settings& settings ) noexcept` — 大気の値をシェーダーの形にする
- `void apply_atmosphere( const atmosphere_settings& settings, render_view& view )` — ビューに大気を入れる: 太陽はビューの平行光源(照度は大気の外の値として扱う)。tint_sun なら平行光源をカメラの所の透過率で減らす
- `glm::vec3 atmosphere_position( const atmosphere_lighting& lighting, const glm::vec3& world_position ) noexcept` — ワールドの位置(m)→ 大気の座標(km。惑星の中心が原点。軸はワールドと同じ)
- `glm::vec3 atmosphere_sun_transmittance( const shader::atmosphere::parameters& parameters, const glm::vec3& position, const glm::vec3& sun ) noexcept` — 大気の座標の position から太陽(sun。単位)へ、大気の外から届く割合(惑星の陰なら 0)。CPU で直接積む
- `environment_panorama atmosphere_sky_panorama( const atmosphere_tables& tables, const atmosphere_lighting& lighting, u32 width, u32 height )` — 地面(atmosphere.ground_height)から見た空の放射輝度のパノラマ(ne/render/environment_bake.h の割り付け)。太陽の照度(大気の外)を掛ける。太陽の円盤は入れない(平行光源が受け持つ)。地平線より下は地面で反射した光

<a id="ne-render-blackboard-h"></a>

## `ne/render/blackboard.h`

ブラックボード: render_feature どうしがリソースを受け渡すための、名前付きの型付きスロット。

スロットの「名前・形式・意味」は公開の仕様(ne/render/slots.h)。組み込みの機能を置き換えるときは、元と同じスロットに同じ仕様のリソースを書けば、前後の機能はそのまま動く。

- set():  書く。形式が仕様と違えばエラー(どの機能かはグラフのスコープで分かる)
- get():  読む。必須のスロットが書かれていなければエラー。任意のスロットのテクスチャなら、既定値で塗った 1x1 の

```cpp
テクスチャを作って返す(書く機能を構成から外しても、読む側は壊れない)
```

- find(): 書かれていれば返し、無ければ無効なハンドルを返す(既定値を作らない。既定値では意味が合わない

```cpp
任意のスロット(シャドウ、露出など)は、こちらで読んで無ければその機能なしで描く)
```

get() は add_pass() の setup の外で呼ぶこと(既定値のパスを追加することがあるため)。

CPU の値のスロット(rg_value_slot<T>): GPU のリソースではなく、後の機能が CPU で使う値(影のカスケードの行列など)を渡す。値は書いた機能が作ってコピーし、フレームの終わり(reset())まで有効。無ければ find() が nullptr を返す。

### `ne::render::rg_slot`(クラステンプレート)

```cpp
template <class Handle> struct rg_slot
```

ブラックボードのスロット(名前と型。受け付ける形式)

- `std::string_view name` — スロットの名前
- `std::array<rhi::format, 2> formats = {}` — 認める形式(2 つ目は無くてもよい)。1 つ目が unknown なら何でもよい
- `bool optional = false` — 無くてもよい(get() が失敗しない)
- `std::array<float, 4> default_value = { 0.0f, 0.0f, 0.0f, 0.0f }` — 任意のスロットで、テクスチャが書かれていないときに作るテクスチャの値
- `bool accepts( rhi::format format ) const noexcept` — 形式を受け付ける

### `ne::render::rg_value_slot`(クラステンプレート)

```cpp
template <class T> struct rg_value_slot
```

CPU の値のスロット(名前と型。値の意味はスロットを定義するヘッダーが決める)

- `std::string_view name`

### `ne::render::rg_blackboard`(クラス)

```cpp
class rg_blackboard final : non_copyable
```

ブラックボード: 描画の機能どうしがリソースを受け渡す、名前付きの型付きスロット

- `explicit rg_blackboard( render_graph& graph )` — レンダーグラフを受け取って作る
- `void reset()` — フレームの初めに空にする
- `void set( const rg_slot<rg_texture>& slot, rg_texture texture )` — テクスチャを書く
- `void set( const rg_slot<rg_buffer>& slot, rg_buffer buffer )` — バッファを書く
- `void set( const rg_slot<rg_acceleration_structure>& slot, rg_acceleration_structure structure )` — 加速構造を書く
- `rg_texture get( const rg_slot<rg_texture>& slot )` — テクスチャを読む(無ければエラー)
- `rg_buffer get( const rg_slot<rg_buffer>& slot )` — バッファを読む(任意のスロットで書かれていなければ無効なハンドル)
- `rg_acceleration_structure get( const rg_slot<rg_acceleration_structure>& slot )` — 加速構造を読む(任意のスロットで書かれていなければ無効なハンドル)
- `rg_texture find( const rg_slot<rg_texture>& slot ) const noexcept` — テクスチャを探す(無ければ無効)
- `rg_buffer find( const rg_slot<rg_buffer>& slot ) const noexcept` — バッファを探す(無ければ無効)
- `rg_acceleration_structure find( const rg_slot<rg_acceleration_structure>& slot ) const noexcept` — 加速構造を探す(無ければ無効)
- `template <class T> void set( const rg_value_slot<T>& slot, T value )` — CPU の値を書く・読む(同じ名前の値は置き換える。名前が同じで型が違えば find() は nullptr)
- `template <class T> const T* find( const rg_value_slot<T>& slot ) const noexcept`
- `template <class Handle> bool contains( const rg_slot<Handle>& slot ) const noexcept` — スロットに値がある

#### `entry`(構造体)

```cpp
struct entry
```

どのスロットを、どの機能が書いたか(デバッグ表示用)。文字列はグラフのフレームのアリーナにあり、グラフの次の reset() まで有効

- `std::string_view name` — スロットの名前
- `std::string_view writer` — 書いた機能の id
- `rg_texture texture` — テクスチャ
- `rg_buffer buffer` — バッファ
- `rg_acceleration_structure acceleration_structure` — 加速構造

- `const std::vector<entry>& entries() const noexcept` — 書いたスロットの一覧

<a id="ne-render-builtin_features-h"></a>

## `ne/render/builtin_features.h`

組み込みの描画機能の種類。使う機能だけを登録する:

```cpp
registry.add( ne::render::builtin::lighting );   // "ne.lighting"
```

種類はそれぞれの機能の実装ファイルにあるので、登録しない機能のコードは実行ファイルに入らない。標準の定義(app::standard_pipeline)の機能をまとめて登録するのは app::register_standard_features()、組み込みを全部(UI も)登録するのは app::register_builtin_features()。UI(ne.ui)は ui::feature(ne/ui/render_feature.h)。

### 関数・定数・型の別名・マクロ

- `extern const feature_type scene_upload` — prepare ne.scene_upload: 常駐描画シーンの転送と変形
- `extern const feature_type scene_raytracing` — ne.scene_raytracing: 静的な物の BLAS / TLAS(DXR 1.1)
- `extern const feature_type gbuffer` — opaque / after_opaque / lighting ne.gbuffer: 不透明な物を GBuffer に描く(ライトマップの間接光もここで足す)
- `extern const feature_type background` — ne.background: 背景色の scene_color だけ(シーンを描かない UI のツール)
- `extern const feature_type directional_shadows` — ne.directional_shadows: 平行光源のカスケードシャドウマップ
- `extern const feature_type gtao` — ne.gtao: 画面空間のアンビエントオクルージョン(GTAO)
- `extern const feature_type light_clusters` — ne.light_clusters: 点光源・スポットライトを視錐台のクラスタに振り分ける
- `extern const feature_type local_shadows` — ne.local_shadows: 点光源・スポットライトの影(アトラス)
- `extern const feature_type ddgi` — ne.ddgi: DDGI(拡散の間接光)のベイクと配置(render/ddgi.h)
- `extern const feature_type lightmaps` — ne.lightmaps: ライトマップのベイク(render/lightmaps.h)
- `extern const feature_type irradiance_volume` — ne.irradiance_volume: 照度のボリュームを GPU に置く(render/irradiance_volume.h)
- `extern const feature_type reflections` — ne.reflections: レイトレーシングのスペキュラ反射(DXR 1.1)
- `extern const feature_type lighting` — ne.lighting: GBuffer から光を求める(平行光源・点光源・環境光・DDGI)
- `extern const feature_type forward` — ne.forward: 1 パスで描いて光を求める(GBuffer なし。平行光源と環境光だけ)
- `extern const feature_type environment_background` — after_lighting / post_process ne.environment_background: 何も描かれていない所に環境のキューブマップ
- `extern const feature_type atmosphere` — ne.atmosphere: 空と大気(Hillaire 2020。render/atmosphere.h)
- `extern const feature_type environment_capture` — ne.environment_capture: 環境マップの撮影の読み戻し(render/environment_capture.h)
- `extern const feature_type taa` — ne.taa: テンポラル アンチエイリアシング(ジッターと前のフレームの積み上げ)
- `extern const feature_type particles` — transparent ne.particles: GPU パーティクル(render/particles.h)
- `extern const feature_type depth_of_field` — ne.depth_of_field: 被写界深度(ぼけ。render/depth_of_field.h)
- `extern const feature_type motion_blur` — ne.motion_blur: モーションブラー
- `extern const feature_type bloom` — ne.bloom: ブルーム(明るい所のにじみ)
- `extern const feature_type exposure` — ne.exposure: 露出(自動・手動)を求める
- `extern const feature_type tonemap` — output / compose ne.tonemap: トーンマップ(HDR の scene_color を表示の値にする)
- `extern const feature_type debug_draw` — ne.debug_draw: scene::debug_draw の線(ne.tonemap と ne.output の間)
- `extern const feature_type outline` — ne.outline: 選んだ物の輪郭線
- `extern const feature_type output` — ne.output: scene_color を出力先(final_output)の形式に変換して書く
- `extern const feature_type compose` — ne.compose: HDR10 のとき、シーンと UI を合成して final_output に書く
- `extern const feature_type pick` — エディタのツール ne.pick: 画面の点に写っている物
- `extern const feature_type material_preview` — ne.material_preview: マテリアルの確認の球(render/material_preview.h)
- `extern const feature_type mesh_preview` — ne.mesh_preview: メッシュの確認(render/mesh_preview.h)
- `extern const feature_type debug_ambient_occlusion` — デバッグ表示 ne.debug.ambient_occlusion: アンビエントオクルージョンを灰色で見せる
- `extern const feature_type debug_motion_vectors` — ne.debug.motion_vectors: 画面空間の動き(モーションベクトル)の大きさを色で見せる
- `extern const feature_type debug_light_clusters` — ne.debug.light_clusters: ピクセルのクラスタの光源の数を色で重ねる
- `extern const feature_type debug_ddgi` — ne.debug.ddgi: DDGI のプローブを球で見せる
- `extern const feature_type debug_circle_of_confusion` — ne.debug.circle_of_confusion: ぼけの大きさを色で見せる
- `extern const feature_type debug_raytrace` — ne.debug.raytrace: カメラから光線をシーンの TLAS に飛ばし、当たった面を見せる
- `extern const feature_type debug_reflections` — ne.debug.reflections: ne.reflections の途中のデータを見せる
- `void register_builtin_features( feature_registry& registry )` — 組み込みの機能をすべて登録する(エディタのツールの ne.pick・ne.outline も。UI の ne.ui は ui::feature で別に足す。すべての機能が実行ファイルに入る)。アプリは app::register_builtin_features()(ne.ui も足す)

<a id="ne-render-ddgi-h"></a>

## `ne/render/ddgi.h`

DDGI(ディフューズの間接光)。ボリューム(scene::ddgi_volume)の中に等間隔に並べたプローブが、照度 ÷ π と周りの面までの距離をオクタヘドラルの小さなマップで持つ(並びは ne/interop/ddgi.h)。ne.lighting がピクセルごとに近くの 8 個を、三線形 × 面の裏を下げる重み × 距離のマップによる見え方(チェビシェフ)で混ぜる(壁の向こうの光が漏れない。ボリュームの外と端は環境光へなめらかに戻す)。

- 間隔は自動: GPU のバッファ(max_probes)を最大まで使う間隔を、すべてのボリュームから 1 つ決める(ddgi_spacing()。ボリュームごとに、カメラの周り stream_distance の中に入りうるブリックの数で数える。min_spacing より細かくはしない)。ボリュームを足す・動かす・大きさを変えると間隔が変わり、すべてをベイクし直す。
- プローブは 4³ のブリックに分け、カメラから stream_distance までのブリックだけを GPU に置く(近い順。バッファのスロットに入らない遠いものは置かない。離れたら stream_distance × unload_ratio で外す)。ファイルのブリック(.nddgibrick)は置くときに読み込み、読み終わったら数フレームに分けて送る。読み込んでいないブリックは、インデックスの粗い代わり(ブリックの平均の照度)を使い、読み込んだら fade_time かけてプローブに移る。外したブリックはスロットに値を残して待機させ(空きが無くなったら古い順に取り上げる)、戻ってきたら送り直さずに使う。ファイルと値が違うブリックは外したときに読み戻して CPU に残し(cache_bytes まで)、また置くときの初めの値にする(値の優先順: 待機のスロット → CPU → ファイル → ベイク)。読み戻した値から粗い代わりも作り直す。
- 初めの値はインデックス(.nddgi。ddgi_data)のボリュームと形が同じならファイルの値、違えば(まだベイクしていない)GPU でベイクする(bounces 回。2 回目からは前の結果で照らす)。
- 静的な物の変化は gpu_scene::changes() のエンティティだけを調べ(マーカーはエンティティごとに覚える)、変化の近くのブリックだけを比べ直す(静的な物はワールドの格子で引ける。変化 1 回の費用は周りのブリックの数ほど)。自動で見分けられない変化は ddgi_invalidations(アプリは frame_packet::parameters に入れる)で範囲を知らせる。
- 実行中に描き直すのは、静的な物(instance_flag_static)が足された・消された・動いたとき(その物の近く(influence_distance)のプローブ)と、太陽・環境光が変わったとき(置いているブリックすべて。bounces 回)。1 フレームに max_updates 個ずつ、カメラに近いブリックから。環境マップの読み込み中はベイクしない(読み終わってから比べる)。
- ボリュームの mode が dynamic なら、光が変わってもベイクし直さず、光が変わっている間とその後しばらく(前の値の残りが 5% を下回るまで)、ベイクの終わったプローブを近い順に撮り直して前の値と混ぜる(1 − hysteresis だけ新しい値。ベイクの残りがあればそれが先)。静的な物の変化はどちらも近くをベイクし直す(置き換え)。静的な物は境界球(1 mm 単位)と中身のハッシュ(配置・回転・メッシュ・マテリアル・テクスチャ・影を落とすか)で見分ける。ファイルにはベイクしたときの静的な物を書いておき、「ファイルにあり、今は無い物」は、シーンの静的な物がそろうまでは消えたことにしない(シーンの読み込み中に描き直さない)。そろった後は消えた(動いた・変わった元)として近くをベイクし直す。
- ベイク(ne.ddgi): プローブの周りの全方向の静的な物を見て(自己発光 + 太陽 × 影 + ディフューズ × 今のプローブ/環境光)、照度と距離のマップにする。何も見えない向きは環境マップ(無ければ半球の環境光)。見方は 2 つ(ddgi_bake_settings):レイ(DXR 1.1。scene_tlas_complete があるとき。太陽の影は影のレイ)と、ラスター(キューブの 6 面に描く。太陽の影はベイク専用の影のマップ。置いているブリックを shadow_margin 広げて囲む正射影に、静的な物だけを描き、太陽の向き・静的な物・範囲が変わったときだけ描き直す)。どちらもメインのカメラによらない。初めのベイクと静的な物が変わったときは、先に relocation_passes 回、プローブを壁や床の外・表面から離れた所へ動かす(再配置。ずれはセルの短い辺の 0.45 倍まで)。それでも裏面が多く見えるプローブは「中にある」として使わない。
- ボリュームの大きさは各軸 0.01 以上の絶対値にそろえる。配置の行列が壊れている(行列式がほぼ 0・有限でない)ボリュームは使わない。
- ピクセルからボリュームを探すのはワールドの格子(各軸 32 セルまで。セルに 4 つのボリュームまで)で 1 回。ボリュームは max_ddgi_volumes 個まで。

使い方: シーンに scene::ddgi_volume を置き、パイプラインの after_opaque に ne.ddgi を ne.lighting より前に置く(太陽の影は自分で持つので、ne.directional_shadows の後でなくてよい)。ベイクの結果は view.parameters の ddgi_readback で読み戻せる(数フレーム後の view_outputs の ddgi_snapshots。ne_editor の editor::save_ddgi() で .nddgi に書く。置いていないブリックは前のファイルの値を残す)。どのブリックをどこに置き、どのプローブをいつベイクするかは ne/render/ddgi_planner.h(ne.ddgi が使う)。

### `ne::render::ddgi_data`(構造体)

```cpp
struct ddgi_data
```

ボリュームのインデックス(.nddgi の変換後。asset::file_assets で読む。CPU だけ)

- `guid id` — アセットの GUID
- `asset::ddgi_format::volume_info info = {}` — ボリュームの情報
- `std::vector<asset::ddgi_format::brick_entry> bricks` — 値のあるブリックの一覧(番号の小さい順)
- `glm::uvec3 counts() const noexcept` — プローブの数(xyz)
- `glm::vec3 size() const noexcept` — ボリュームの大きさ(m)
- `glm::mat4 world() const noexcept` — ワールド行列
- `const asset::ddgi_format::brick_entry* find( u32 brick ) const noexcept` — ブリックを探す(無ければ nullptr)
- `static constexpr std::string_view asset_type = "ddgi"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "DDGI"`
- `static result<ddgi_data> load( std::vector<std::byte> file, const guid& asset_id )` — 変換済みのファイルを検証して読む

### `ne::render::ddgi_brick`(構造体)

```cpp
struct ddgi_brick
```

1 つのブリック(.nddgibrick)

- `guid id` — アセットの GUID
- `u32 index = 0` — ブリックの番号
- `std::vector<std::byte> probes` — ブリックのプローブの値(brick_bytes バイト。GPU のバッファと同じ並び)
- `std::vector<asset::ddgi_format::static_signature> statics` — このブリックに効く静的な物
- `std::optional<asset::ddgi_format::lighting_info> lighting` — ベイクしたときの太陽と環境
- `static constexpr std::string_view asset_type = "ddgi_brick"` — アセットの種類の名前
- `static constexpr std::string_view label = "DDGI のブリック"`
- `static result<ddgi_brick> load( std::vector<std::byte> file, const guid& asset_id )` — 変換済みのファイルを検証して読む

### `ne::render::ddgi_volume`(構造体)

```cpp
struct ddgi_volume
```

1 つのボリューム(app::ddgi_volumes_from() が scene::ddgi_volume から作る)

- `u64 key = 0` — ボリュームを見分ける値(エンティティ)。同じボリュームはフレームをまたいで同じ値
- `glm::mat4 world = glm::mat4( 1.0f )` — ボリュームのローカル([-size/2, size/2])→ ワールド
- `glm::vec3 size = glm::vec3( 1.0f )` — 大きさ(m)
- `ddgi_mode mode = ddgi_mode::baked` — ボリュームの更新のしかた(baked / dynamic。変えるとベイクを初めからやり直す)
- `ddgi_asset probes` — インデックス(空・失敗ならベイクする。読み込み中はボリュームを使わない)

### `ne::render::ddgi_volumes`(構造体)

```cpp
struct ddgi_volumes
```

view.parameters に入れる型

- `std::vector<ddgi_volume> volumes` — ボリューム(先頭から max_ddgi_volumes 個まで使う)
- `ddgi_brick_assets* bricks = nullptr` — ブリックを読み込む(無ければファイルのブリックも GPU でベイクする)

### `ne::render::ddgi_readback`(構造体)

```cpp
struct ddgi_readback
```

ベイクした値を読み戻す要求(view.parameters に入れる。request が 0 なら無し)

- `u64 request = 0` — 頼みの番号

### `ne::render::ddgi_region`(構造体)

```cpp
struct ddgi_region
```

自動では見分けられない変化(実行中のマテリアルの値など)を知らせる: 範囲の近く(influence_distance)のプローブをベイクし直す(view.parameters に入れる。置いているブリックは範囲の近くを、置いていないブリックは後でファイルから置くときにブリックごと)

- `glm::vec3 center = glm::vec3( 0.0f )` — 中心
- `float radius = 0.0f` — 半径(m)

### `ne::render::ddgi_invalidations`(構造体)

```cpp
struct ddgi_invalidations
```

DDGI を描き直す範囲の知らせ(view.parameters に入れる)

- `std::vector<ddgi_region> regions` — ベイクし直す範囲

### `ne::render::ddgi_bake`(構造体)

```cpp
struct ddgi_bake
```

ボリュームの全体をベイクして読み戻す要求(view.parameters に入れる。新しい request を入れたフレームに始める。0 なら無し)。カメラによらずボリュームのすべてのブリックを置いてベイクし、終わったブリックから ddgi_bake_results で返す。ボリュームがスロットの bake_slot_ratio(3/4)に入れば全部を同時に置き(今と同じ品質)、入らなければ組に分ける: 1 巡目は bounces の 1 回目までをベイクして読み戻し(粗い代わりを作り直す)、2 巡目にその値から残りの bounces をベイクする(置いていない隣のブリックは粗い代わりで照らす)

- `u64 request = 0` — 頼みの番号
- `u64 key = 0` — ベイクするボリュームの識別子(ddgi_volume::key)

### `ne::render::ddgi_brick_values`(構造体)

```cpp
struct ddgi_brick_values
```

1 つのブリックの値(GPU と同じ並び)と、写っている静的な物、ベイクに使った光

- `u32 index = 0` — ブリックの番号
- `std::vector<std::byte> probes` — ブリックのプローブの値(brick_bytes バイト)
- `std::vector<asset::ddgi_format::static_signature> statics` — 写っている静的な物
- `std::optional<asset::ddgi_format::lighting_info> lighting` — ベイクに使った光

### `ne::render::ddgi_volume_values`(構造体)

```cpp
struct ddgi_volume_values
```

1 つのボリュームの形とブリックの値(ne_editor の editor::save_ddgi() が .nddgi に書く)

- `asset::ddgi_format::volume_info info = {}` — ボリュームの形(counts・size・world・spacing)
- `std::vector<ddgi_brick_values> bricks` — ブリックの値(番号の小さい順)

### `ne::render::ddgi_snapshot`(構造体)

```cpp
struct ddgi_snapshot
```

ddgi_readback の結果: 1 つのボリュームの、GPU に置いていてベイクの終わったブリック

- `u64 request = 0` — 頼みの番号
- `u64 key = 0` — ボリュームの識別子
- `std::optional<ddgi_volume_values> values` — ボリュームの値(置いているブリックのベイクがまだ終わっていなければ無し)

### `ne::render::ddgi_snapshots`(構造体)

```cpp
struct ddgi_snapshots
```

view_outputs に出る型(要求ごとに、使っていたボリュームの数だけ)

- `std::vector<ddgi_snapshot> snapshots` — ボリュームごとの結果

### `ne::render::ddgi_bake_result`(構造体)

```cpp
struct ddgi_bake_result
```

全体のベイク(ddgi_bake)の結果: このフレームに終わったブリックと、進み具合

- `u64 request = 0` — 頼みの番号
- `u64 key = 0` — ボリュームの識別子
- `ddgi_volume_values values` — ボリュームの値(bricks はこのフレームに終わったブリックだけ)
- `u32 total = 0` — ボリュームのブリックの数
- `u32 done = 0` — 終わったブリックの数(これまでの合計)
- `bool finished = false` — 最後の結果(すべてのブリックが終わった)
- `bool failed = false` — 失敗した(ボリュームが無くなった・形が変わった)

### `ne::render::ddgi_bake_results`(構造体)

```cpp
struct ddgi_bake_results
```

view_outputs に出る型

- `std::vector<ddgi_bake_result> results` — 結果

### `ne::render::ddgi_lighting`(構造体)

```cpp
struct ddgi_lighting
```

ベイクに使う光(太陽と環境光)。変われば、置いているブリックをベイクし直す

- `glm::vec3 sun_direction = glm::vec3( 0.0f, -1.0f, 0.0f )` — 太陽の光が進む向き
- `glm::vec3 sun_illuminance = glm::vec3( 0.0f )` — 太陽の照度(RGB)
- `glm::vec3 sky_ambient = glm::vec3( 0.0f )` — 空の環境光(RGB)
- `glm::vec3 ground_ambient = glm::vec3( 0.0f )` — 地面の環境光(RGB)
- `guid environment` — 環境マップの GUID(無ければ空)
- `float environment_intensity = 1.0f` — 環境マップの強さ
- `float environment_rotation = 0.0f` — 環境マップの回転(ラジアン)
- `static constexpr float direction_cos = 0.99996f` — 太陽の向きを同じとみなす cos の下限(約 0.5 度)
- `static constexpr float relative_tolerance = 0.01f` — 明るさ・色・強さを同じとみなす差(大きい方の値に対する割合。0.01 で 1%)
- `static constexpr float rotation_tolerance = 0.01f` — 環境マップの回転を同じとみなす差(ラジアン)
- `bool matches( const ddgi_lighting& other ) const noexcept` — ベイクし直すほどの違いが無い
- `asset::ddgi_format::lighting_info to_info() const noexcept` — ファイルに書く形にする
- `static ddgi_lighting from( const asset::ddgi_format::lighting_info& info ) noexcept` — ファイルの形から作る

### `ne::render::ddgi_ray_tracing`(列挙)

```cpp
enum class ddgi_ray_tracing : u8
```

ベイクにレイトレーシング(DXR 1.1)を使うか

- `automatic` — スロット scene_tlas_complete(ne.scene_raytracing)があるフレームはレイ、無ければラスター(6 面を描く)
- `off` — いつもラスター(6 面に描く)でベイクする

### `ne::render::ddgi_raster_settings`(構造体)

```cpp
struct ddgi_raster_settings
```

ラスターのベイク(キューブの 6 面に描く)

- `u32 max_updates = 8` — 1 フレームにベイクするプローブの数
- `u32 face_size = 32` — キューブの 1 面の解像度(ピクセル。16 の倍数にそろえる)
- `u32 shadow_resolution = 2048` — ベイク専用の影のマップの一辺(テクセル)
- `float shadow_margin = 16.0f` — 影のマップがブリックの外を覆う広さ(メートル。プローブはボリュームの外の面も見る)

### `ne::render::ddgi_ray_settings`(構造体)

```cpp
struct ddgi_ray_settings
```

レイのベイク(DXR 1.1)

- `ddgi_ray_tracing mode = ddgi_ray_tracing::automatic` — レイでベイクするか(自動・いつも・しない)
- `u32 max_updates = 32` — 1 フレームにベイクするプローブの数(レイは 6 面を描くより軽い)
- `u32 rays_per_block = 1` — 区画(キューブの 6 面 × 16²)ごとのレイの数(1 なら 1 プローブ 1536 本)

### `ne::render::ddgi_bake_settings`(構造体)

```cpp
struct ddgi_bake_settings
```

ベイクのしかた(ne.ddgi が使う。planner は ddgi_settings だけを読む)

- `ddgi_raster_settings raster` — ラスタライズでのベイクの設定
- `ddgi_ray_settings ray` — レイでのベイクの設定

### `ne::render::ddgi_settings`(構造体)

```cpp
struct ddgi_settings
```

DDGI の計画の設定(スロットの数・1 フレームのベイクの量など)

- `u32 max_probes = 16384` — GPU のバッファに置けるプローブの数(64 個のスロットにそろえる。1 つ 1088 バイト)
- `float min_spacing = 0.5f` — 自動の間隔の下限(メートル。細かすぎるとベイクに時間がかかる)
- `float stream_distance = 48.0f` — カメラからこの距離までのブリックを GPU に置く(メートル)
- `float unload_ratio = 1.25f` — 置いたブリックは stream_distance × これより遠くなったら外す
- `float fade_time = 0.5f` — 読み込んだブリックを粗い代わりからプローブへ移す時間(秒)
- `u32 max_updates = 8` — 1 フレームにベイクするプローブの数(dynamic の撮り直しも含む。ne.ddgi は、そのフレームのベイクのしかたの max_updates(ddgi_bake_settings)を入れる)
- `float hysteresis = 0.85f` — dynamic: 撮り直したときに前の値を残す割合(大きいほど遅れてなめらか)
- `float bake_slot_ratio = 0.75f` — 全体のベイクが使うスロットの割合(残りはカメラの近くの表示に使う)
- `u32 settle_frames = 30` — 静的な物が読み込み中でなく、この数のフレームのあいだ変わらなければ「そろった」
- `u32 bounces = 2` — 初めからベイクするときの回数(2 回目からは前の回の結果で照らす)
- `u32 relocation_passes = 2` — 初めと静的な物が変わったときに、先にプローブを動かすベイクの回数
- `u32 max_upload_bytes = 4u << 20` — 1 フレームに GPU へ送るブリックの初めの値の量(バイト)
- `u32 cache_bytes = 64u << 20` — 外したブリックの値を CPU に残す上限(ファイルと値が違うものだけ。1 つ約 70 KB。0 なら残さない)
- `float influence_distance = 4.0f` — 静的な物が変わったとき、ベイクし直すプローブの距離(境界球の面から)
- `float normal_bias = 0.1f` — 読む位置を法線の向きにずらす距離(メートル。壁の裏の光が漏れないように)
- `float view_bias = 0.2f` — 読む位置をカメラの向きにずらす距離(メートル)
- `u32 slot_count() const noexcept` — GPU に置けるブリックの数

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 max_ddgi_volumes = shader::max_ddgi_volumes` — ボリュームの数の上限
- `inline constexpr u32 ddgi_brick_probes = shader::ddgi_brick_probes` — 1 つのブリックのプローブの数
- `using ddgi_asset = asset::asset<ddgi_data>` — ボリュームのインデックスのアセット参照
- `using ddgi_assets = asset::file_assets<ddgi_data>` — ボリュームのインデックスのアセットのストレージ
- `using ddgi_brick_asset = asset::asset<ddgi_brick>` — ブリックのアセット参照
- `using ddgi_brick_assets = asset::file_assets<ddgi_brick>` — ブリックのアセットのストレージ
- `using ddgi_mode = scene::ddgi_mode` — ボリュームの更新のしかた(baked / dynamic。scene と同じ型)
- `glm::vec3 ddgi_box_size( glm::vec3 size ) noexcept` — ボリュームの大きさ(各軸 0.01 以上の絶対値にそろえたもの)
- `bool ddgi_usable_world( const glm::mat4& world ) noexcept` — 配置に使える行列(有限で、つぶれていない)
- `float ddgi_spacing( std::span<const ddgi_volume> volumes, const ddgi_settings& settings ) noexcept` — すべてのボリューム(先頭の max_ddgi_volumes 個のうち使えるもの)に共通のプローブの間隔(メートル)。カメラの周りに置きうるブリックの数がスロットに収まる、min_spacing 以上で一番細かい間隔(ボリュームが無ければ min_spacing)
- `glm::uvec3 ddgi_counts( const glm::mat4& world, glm::vec3 size, float spacing ) noexcept` — 間隔から、ボリュームの各軸のプローブの数(ワールドの長さ ÷ 間隔を四捨五入。1 以上)
- `glm::vec3 ddgi_position( const glm::mat4& world, glm::vec3 size, glm::uvec3 counts, glm::uvec3 cell ) noexcept` — セル cell のワールドの位置
- `asset::ddgi_format::static_signature static_signature_of( glm::vec3 center, float radius, u64 hash = 0 ) noexcept` — 境界球を 1 mm 単位にする。hash は ddgi_static_hash()
- `u64 ddgi_static_hash( const math::affine_rows& world, u64 mesh_hash, bool cast_shadows ) noexcept` — 静的な物の中身のハッシュ: ワールド行列(移動は 1 mm、回転と拡大は 1e-4 に丸める)、メッシュの中身(gpu_mesh::content_hash。形・マテリアル・テクスチャ)、影を落とすか
- `std::optional<std::array<glm::vec3, 6>> ddgi_ambient( std::span<const std::byte> probes ) noexcept` — ブリックのプローブの値(brick_bytes)から、粗い代わり(6 軸の照度 ÷ π の平均。使えるプローブが無ければ nullopt)

<a id="ne-render-ddgi_planner-h"></a>

## `ne/render/ddgi_planner.h`

DDGI(ne/render/ddgi.h)の計画: どのブリックを GPU のどのスロットに置き、どのプローブをいつベイクするか。CPU だけで動き、GPU に依存しない(ne.ddgi がフレームごとに plan() を呼び、結果をパスにする)。実装は engine/src/render/ddgi/(planner.cpp がフレームの順に呼ぶ)

### `ne::render::ddgi_record`(構造体)

```cpp
struct ddgi_record
```

このフレームに GPU にあるボリューム(並びはインデックスのボリュームの並び)

- `u64 key = 0` — ボリュームの識別子
- `glm::uvec3 counts = glm::uvec3( 1u )` — プローブの数(xyz)
- `glm::mat4 world = glm::mat4( 1.0f )` — ワールド行列
- `glm::vec3 size = glm::vec3( 1.0f )` — 大きさ(m)
- `float spacing = 1.0f` — プローブの間隔(m)

### `ne::render::ddgi_resident_brick`(構造体)

```cpp
struct ddgi_resident_brick
```

GPU に置いているブリック(読み戻しに使う)

- `u32 index = 0` — ボリュームの中のブリックの番号
- `u32 slot = 0` — ブリックを置いた GPU のバッファのスロット
- `bool complete = false` — ベイクを待つプローブが無い(このフレームの分を GPU が終えれば)
- `std::span<const asset::ddgi_format::static_signature> accepted` — プローブに写っている静的な物(小さい順)
- `std::optional<ddgi_lighting> lighting` — ベイクしたときの光(太陽と環境)

### `ne::render::ddgi_bounds`(構造体)

```cpp
struct ddgi_bounds
```

ワールドの軸に沿ったボックス

- `glm::vec3 min = glm::vec3( 0.0f )` — 最小
- `glm::vec3 max = glm::vec3( 0.0f )` — 最大

### `ne::render::ddgi_shadow_view`(構造体)

```cpp
struct ddgi_shadow_view
```

ベイク専用の影のマップの射影(太陽から見た正射影。reversed-Z で光源の側が深度 1)

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ワールド → 影のマップのクリップ空間の行列
- `float texel_size = 0.0f` — 影のマップの 1 テクセルのワールドの大きさ(メートル)

### `ne::render::ddgi_upload`(構造体)

```cpp
struct ddgi_upload
```

GPU のプローブのバッファへ直接書く値(ブリックの初めの値。まだ値が無ければ 0)

- `u32 first_probe = 0` — 最初のプローブの番号
- `std::vector<std::byte> bytes` — 書く値

### `ne::render::ddgi_index_write`(構造体)

```cpp
struct ddgi_index_write
```

インデックスのバッファ(スロット ddgi_index)の書き直す範囲

- `u32 offset = 0` — 書き直す範囲の始まり(バイト)
- `u32 size = 0` — 大きさ(バイト)

### `ne::render::ddgi_update`(構造体)

```cpp
struct ddgi_update
```

このフレームにベイクするプローブ

- `u32 probe = 0` — GPU のバッファの中の番号(スロット × 64 + ブリックの中の番号)
- `glm::vec3 position = glm::vec3( 0.0f )` — プローブの格子の点(ワールド。再配置のずれは GPU が足す)
- `bool relocate = false` — このベイクで、プローブを壁などから離れた所へ動かす
- `float blend = 1.0f` — 新しい値の割合(1 なら置き換える。dynamic の撮り直しは 1 − hysteresis)
- `float min_front = 0.0f` — 表面からの最小の距離(セルの短い辺 × 0.3)
- `float max_offset = 0.0f` — 動かす量の上限(セルの短い辺 × 0.45)
- `float max_distance = 0.0f` — 距離のマップに書く距離の上限(セルの対角 × 1.5)

### `ne::render::ddgi_bake_brick`(構造体)

```cpp
struct ddgi_bake_brick
```

全体のベイクで、このフレームに読み戻すブリック

- `u32 index = 0` — ブリックの番号
- `u32 slot = 0` — GPU のスロット
- `bool final = false` — 最後の値(false なら 1 巡目の値で、ddgi_full_bake::deliver() で返す)
- `std::vector<asset::ddgi_format::static_signature> accepted` — 受け入れた静的な物
- `std::optional<ddgi_lighting> lighting` — ベイクしたときの太陽と環境

### `ne::render::ddgi_bake_status`(構造体)

```cpp
struct ddgi_bake_status
```

全体のベイクの進み具合

- `u64 request = 0` — 頼みの番号
- `u64 key = 0` — ボリュームの識別子
- `u32 total = 0` — ベイクするブリックの数
- `u32 done = 0` — 終わったブリックの数
- `bool finished = false` — 終わった
- `bool failed = false` — 失敗した(ボリュームが無くなった・形が変わった)

### `ne::render::ddgi_statistics`(構造体)

```cpp
struct ddgi_statistics
```

DDGI の計測値(置いているブリック・ベイクの数など)

- `float spacing = 0.0f` — このフレームのプローブの間隔(メートル)
- `u32 volumes = 0` — 使っているボリュームの数
- `u32 bricks = 0` — GPU に置いて使っているブリックの数
- `u32 probes = 0` — 置いているブリックのプローブの数(ボリュームの中のもの)
- `u32 updates = 0` — このフレームにベイクするプローブの数
- `u32 pending = 0` — ベイクを待っているプローブの数(このフレームの分を除く)
- `u32 dropped = 0` — 配置の行列が壊れていて使えないボリュームの数
- `u32 loading = 0` — インデックス・ブリックを読み込み中か、GPU へ送っている途中のもの
- `u32 waiting = 0` — 置きたいがスロットに入らないブリックの数
- `u32 refreshing = 0` — dynamic で撮り直しを続けているブリックの数
- `u32 parked = 0` — 外したが、スロットに値を残しているブリックの数
- `u32 cached = 0` — 外して、値を CPU に残しているブリックの数

### `ne::render::ddgi_eviction`(構造体)

```cpp
struct ddgi_eviction
```

外したブリックの値を読み戻す(このフレームに。読んだら ddgi_planner::store_evicted() で返す)

- `u64 key = 0` — ボリュームの識別子
- `u32 brick = 0` — ブリックの番号
- `u32 slot = 0` — GPU のスロット

### `ne::render::ddgi_full_bake`(クラス)

```cpp
class ddgi_full_bake final : non_copyable
```

ボリュームの全体のベイク(ddgi_planner::full_bake())。カメラによらずボリュームのすべてのブリックを置いてベイクし、終わったブリックから読み戻しに出す。ボリュームがスロットの bake_slot_ratio に入れば全部を同時に置き、入らなければ組に分ける(1 巡目の値を deliver() で返してもらう)

- `void start( u64 request, u64 key )` — ボリューム key のベイクを始める(前のものは捨てる)。次の plan() から進む
- `std::optional<ddgi_bake_status> status() const noexcept` — 進み具合(ベイクしていなければ nullopt)と、このフレームに読み戻すブリック
- `std::span<const ddgi_bake_brick> bricks() const noexcept` — このフレームに読み戻すブリック
- `void deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes )` — 組に分けたベイクの 1 巡目の値(読み戻したもの)を返す

### `ne::render::ddgi_planner`(クラス)

```cpp
class ddgi_planner final : non_copyable
```

どのブリックをどこに置き、どのプローブをいつベイクするかを決める(CPU 側。GPU に依存しない)

- `ddgi_planner()` — 空で作る

#### `scene_state`(構造体)

```cpp
struct scene_state
```

静的な物(static_signature_of() したもの)は差分で渡す: statics_removed は消えた・変わる前のもの、statics_added は足された・変わった後のもの。変化の近くのブリックだけを比べ直す。statics_reset なら planner の一覧を空にしてから statics_added を足し、すべてのブリックを比べ直す(初めと、変化を読めなかったとき)。statics_settled: シーンの静的な物がそろった(読み込み中のものが無い)。そろった後は、ファイルにあって今は無い静的な物を消えたとして近くをベイクし直す(そろう前は、まだ現れていないだけとみなす)。そろう前に置いたブリックは、そろったときに比べ直す。lighting: 今の光。nullopt なら光がまだ決まっていない(環境マップの読み込み中)ので、ベイクしない。camera: ブリックを選ぶ位置。bricks: ブリックを読み込む(無ければファイルのブリックも使わずにベイクする)

- `bool statics_reset = false` — 静的な物を全部入れ直す(statics_added がすべて)
- `std::span<const asset::ddgi_format::static_signature> statics_removed` — 消えた静的な物
- `std::span<const asset::ddgi_format::static_signature> statics_added` — 足された静的な物
- `bool statics_settled = false` — 静的な物がそろった(読み込み中のものが無い)
- `std::optional<ddgi_lighting> lighting` — ベイクに使う光(無ければベイクしない)
- `glm::vec3 camera = glm::vec3( 0.0f )` — カメラの位置(近いブリックから置く)
- `float delta_time = 0.0f` — 前のフレームからの時間(秒)
- `ddgi_brick_assets* bricks = nullptr` — ブリックのアセット(nullptr ならブリックを読まない)

- `void plan( std::span<const ddgi_volume> volumes, const scene_state& scene_info, const ddgi_settings& settings )` — このフレームの計画を立てる
- `void invalidate() noexcept` — GPU のバッファの中身が無くなった(作り直した)。次の plan() で、すべてを初めから始める
- `void invalidate_region( glm::vec3 center, float radius )` — 範囲の近く(+ influence_distance)のプローブをベイクし直す。次の plan() で、置いているブリックは範囲の近くを、置いていないブリックはマークを付けておき、後でファイルから置くときにブリックごとベイクする(範囲そのものは覚えない)
- `ddgi_full_bake& full_bake() noexcept` — ボリュームの全体のベイク
- `const ddgi_full_bake& full_bake() const noexcept` — 全体のベイクの状態
- `std::span<const ddgi_eviction> evictions() const noexcept` — このフレームに外し、読み戻す値(ファイルと値が違い、ベイクの終わったもの)と、その読み戻した値を返す(読めなければ空)
- `void store_evicted( u64 key, u32 brick, std::span<const std::byte> probes )` — 読み戻した、外したブリックの値を覚える
- `std::span<const ddgi_record> records() const noexcept` — このフレームに GPU にあるボリューム
- `std::span<const ddgi_upload> uploads() const noexcept` — このフレームに GPU へ書く値
- `std::span<const ddgi_update> updates() const noexcept` — このフレームにベイクするプローブ
- `const ddgi_statistics& statistics() const noexcept` — 計測値
- `std::span<const std::byte> index() const noexcept` — インデックスのバッファの中身(GPU と同じ並び)と、このフレームに書き直す範囲(index_rewrite() ならすべて)
- `std::span<const ddgi_index_write> index_writes() const noexcept` — インデックスのバッファの、このフレームに書き直す範囲
- `bool index_rewrite() const noexcept` — インデックスのバッファを全部書き直す
- `std::optional<ddgi_bounds> resident_bounds() const noexcept` — 置いているブリックを囲むボックス(無ければ nullopt。ベイク専用の影のマップの範囲)
- `std::vector<ddgi_resident_brick> resident( u64 key ) const` — ボリュームの置いているブリック(番号の小さい順)
- `bool complete( u64 key ) const noexcept` — ボリュームの置いているブリックのベイクがすべて終わり、置きたいブリックがすべて置けている

### 関数・定数・型の別名・マクロ

- `ddgi_shadow_view ddgi_shadow_projection( const ddgi_bounds& bounds, glm::vec3 sun_direction, float margin, u32 resolution ) noexcept` — bounds を margin 広げて囲む影のマップの射影。sun_direction は光が進む向き

<a id="ne-render-depth_of_field-h"></a>

## `ne/render/depth_of_field.h`

被写界深度: カメラのレンズ(view.parameters に入れる型)と、錯乱円(ぼけの大きさ)の計算。app::run() が scene::camera から camera_lens を入れ、描画の機能 ne.depth_of_field(ぼかす)と ne.debug.circle_of_confusion(大きさを色で出す)が circle_of_confusion で読む。

### `ne::render::camera_lens`(構造体)

```cpp
struct camera_lens
```

レンズの、ぼけを決める値(scene::camera と同じ意味)

- `float focus_distance = 10.0f` — ピントの合う距離(メートル)
- `float f_stop = 0.0f` — F 値。0 ならピンホール(ぼけない)
- `float sensor_height = 0.024f` — センサーの高さ(メートル)。出力の高さに対応させる

### `ne::render::circle_of_confusion`(構造体)

```cpp
struct circle_of_confusion
```

薄いレンズの錯乱円。半径(ピクセル、手前が負)= scale × ( 1 − ピントの距離 ÷ 距離 )。scale = f² ÷ ( F値 × ( ピントの距離 − f ) ) ÷ 2 × 出力の高さ ÷ センサーの高さ(f は縦の画角とセンサーの高さから)。シェーダーと同じ式(shader::dof_coc_radius)で求める

- `float scale = 0.0f` — 無限遠での錯乱円の半径(ピクセル)
- `float focus_ratio = 0.0f` — ピントの距離 ÷ 近い面の距離(半径の式に使う)
- `static std::optional<circle_of_confusion> of( const camera_lens& lens, const render_camera& camera, u32 height ) noexcept` — camera の射影(縦の画角・近い面)と出力の高さ height で求める。ぼけないとき(ピンホール、ピントの距離が焦点距離以下、近い面が正でない)は無し
- `float radius_at_depth( float depth ) const noexcept` — reversed-Z・遠方無限の深度(1 = 近い面、0 = 無限遠)での半径
- `float largest_radius() const noexcept` — 近い面から無限遠までで一番大きい |半径|

<a id="ne-render-environment-h"></a>

## `ne/render/environment.h`

環境光(IBL): スペキュラはプリフィルタしたキューブマップと共通の BRDF の表(split-sum。ne/asset/brdf_lut_format.h)、ディフューズは SH(照度 ÷ π)。アセットは .nibl(ne/asset/environment_format.h。ne_cook が HDR のパノラマ(.hdr / .exr)から作る)。

シーンの scene::environment_light を app::run() が environment_lighting にして view.parameters に入れ、ne.lighting / ne.forward が使う(無ければ render_view::light の半球の環境光)。背景(何も描かれていない所)は ne.environment_background がキューブマップの mip 0 で描く。背景には環境光とは別の環境を使える(environment_lighting::background)。環境はアセットか、実行中に作ったもの(ne.atmosphere の空。environment_source)。

### `ne::render::gpu_environment`(構造体)

```cpp
struct gpu_environment
```

GPU に送った環境

- `static constexpr std::string_view asset_type = "environment"` — アセットの種類の名前
- `guid id` — アセットの GUID
- `rhi::texture_handle cube` — プリフィルタしたキューブマップ(全 mip。g_cube_textures[] で読む)
- `u32 cube_bindless = rhi::invalid_bindless_index` — キューブマップのバインドレス番号
- `u32 face_size = 0` — 1 面の大きさ(ピクセル)
- `u32 mip_count = 0` — mip の数
- `std::array<glm::vec3, shader::sh9_count> irradiance_sh = {}` — 照度 ÷ π の SH(ne の向き。基底は ne/interop/sh.h)

### `ne::render::environment_assets`(クラス)

```cpp
class environment_assets final : public asset::asset_loader<gpu_environment, std::vector<std::byte>>
```

環境のアセット(種類 "environment")。読み込みの流れは texture_assets と同じ(検証はワーカー、GPU への転送は update())。スレッド: load() はどのスレッドからでも。update() は rhi を使うスレッドから

- `environment_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — デバイス・アセットの一覧・ジョブシステムを受け取って作る

### `ne::render::environment_source`(クラス)

```cpp
class environment_source
```

環境 1 つ: アセット(強参照。描いている間に解放されない)か、実行中に作ったもの(ne.atmosphere の空)

- `environment_source() = default` — 空で作る
- `environment_source( environment_asset environment ) noexcept` — アセットの環境
- `environment_source( std::shared_ptr<const gpu_environment> generated ) noexcept` — 実行中に作った環境
- `const gpu_environment* get() const noexcept` — 環境(読み終わっていなければ nullptr)
- `bool loading() const noexcept` — 読み込み中
- `explicit operator bool() const noexcept` — 環境がある

### `ne::render::environment_layer`(構造体)

```cpp
struct environment_layer
```

環境と、それに掛ける明るさ・回す角度(Y 軸の周り。ラジアン。上から見て反時計回り)

- `environment_source environment` — 環境
- `float intensity = 1.0f` — 明るさの倍率
- `float rotation = 0.0f` — 回転(ラジアン)

### `ne::render::environment_lighting`(構造体)

```cpp
struct environment_lighting
```

view.parameters に入れる環境光。読み込み中の環境は使わない

- `environment_layer lighting` — ディフューズとスペキュラの環境光に使う環境
- `std::optional<environment_layer> background` — 背景(何も描かれていない所)。無ければ lighting を描く。読み込み中は背景を描かない(render_view::background の色。環境光の環境に一瞬切り替わらない)

### `ne::render::environment_background`(構造体)

```cpp
struct environment_background
```

背景に描く環境と、その明るさ・回転

- `const gpu_environment* environment = nullptr` — 環境(無ければ背景を描かない)
- `float intensity = 1.0f` — 明るさの倍率
- `float rotation = 0.0f` — 回転(ラジアン)

### 関数・定数・型の別名・マクロ

- `using environment_asset = asset::asset<gpu_environment>` — 環境のアセット参照
- `result<gpu_environment> create_gpu_environment( rhi::device& device, const asset::environment_file_view& file, std::string_view debug_name )` — .nibl から GPU の環境を作る
- `void destroy_gpu_environment( rhi::device& device, gpu_environment& environment )` — GPU の環境を壊す
- `result<std::shared_ptr<const gpu_environment>> create_gpu_environment( rhi::device& device, const baked_environment& baked, const guid& id, std::string_view debug_name )` — CPU で作った環境(ne/render/environment_bake.h)を GPU に送る(半精度のキューブマップ)。戻り値を捨てると、GPU が使い終わってからキューブマップを解放する(device はそれより長く生きていること)
- `inline std::optional<environment_background> background_of( const environment_lighting& lighting ) noexcept` — 背景に描く環境(background か lighting。読み終わっていなければ値なし)

<a id="ne-render-environment_bake-h"></a>

## `ne/render/environment_bake.h`

CPU で環境光(プリフィルタしたキューブマップとディフューズの SH)を作る。実行中に作る環境(ne.atmosphere の空)に使う。アセットの環境(.nibl)は ne_cook が GPU で作る。作り方と向きの決まりは同じで、向きの割り付け(パノラマ・キューブマップ)と見本の選び方は共有の ne/interop/sampling.h:

```cpp
mip 0 はぼかさず、mip m は roughness m ÷ ( mip_count − 1 ) の GGX(N = V = R)で重要度サンプリングする。
見本はパノラマの mip を確率密度から選ぶ(filtered importance sampling)
SH は照度 ÷ π(基底は ne/interop/sh.h)
```

### `ne::render::environment_panorama`(構造体)

```cpp
struct environment_panorama
```

放射輝度のパノラマ(行の順。上の行が真上。割り付けは shader::sampling::panorama_uv())

- `u32 width = 0` — パノラマの幅(ピクセル)
- `u32 height = 0` — パノラマの高さ(ピクセル)
- `std::vector<glm::vec3> radiance` — 放射輝度(線形 RGB)

### `ne::render::environment_bake_settings`(構造体)

```cpp
struct environment_bake_settings
```

CPU のベイクの設定(面の大きさ・サンプル数)

- `u32 face_size = 32` — キューブマップの面の一辺(ピクセル。mip は 1 × 1 まで作る)
- `u32 sample_count = 64` — mip 1 から先の、画素ごとの GGX の見本の数

### `ne::render::baked_environment`(構造体)

```cpp
struct baked_environment
```

作った環境

- `u32 face_size = 0` — 1 面の大きさ(ピクセル)
- `u32 mip_count = 0` — mip の数
- `std::vector<u16> texels` — RGBA の半精度。面(+X、−X、+Y、−Y、+Z、−Z)ごとに mip 0 から、各 mip は行の順
- `std::array<glm::vec3, shader::sh9_count> irradiance_sh = {}` — 照度 ÷ π の SH(基底は ne/interop/sh.h)

### 関数・定数・型の別名・マクロ

- `std::size_t baked_texel_offset( const baked_environment& environment, u32 face, u32 mip ) noexcept` — face の mip の画素の位置(texels の添字。RGBA の 4 つで 1 画素)
- `baked_environment bake_environment( const environment_panorama& panorama, const environment_bake_settings& settings = {} )` — パノラマから環境(キューブマップの mip と SH)を作る

<a id="ne-render-environment_capture-h"></a>

## `ne/render/environment_capture.h`

環境マップの撮影(エディタの「ライティング → 環境マップを作る」。scene::environment_capture)。

1. 位置から 6 面を、90° の正方形のビュー(cube_face_view())で描く。ビューの parameters には environment_capture_request と render::still_view(ジッターも履歴も使わない)を入れる
2. ne.environment_capture(エディタがシーンのパネルのパイプラインの transparent の最後に足す)が、ポストプロセスの手前の scene_color(線形 HDR、露出をかける前。描く大きさは面の大きさと違ってもよい)を読み戻し、数フレーム後に environment_capture_results に出す(app::render_result::frame_outputs)
3. 6 面をパノラマにし(cube_to_panorama())、Radiance HDR(.hdr。asset::write_radiance_hdr())にする。ne_cook が .nibl にする

面の割り付けは共有の ne/interop/sampling.h(TextureCube の面。ne の向きの z を反転)。面の画像は行の順で、上の行が面の t = −1

### `ne::render::environment_capture_request`(構造体)

```cpp
struct environment_capture_request
```

ビューの parameters に入れる頼み(このビューの scene_color を読み戻す)

- `u64 request = 0` — 頼む側が決める 0 でない番号(結果にそのまま返す)
- `u32 face = 0` — 撮るキューブマップの面の番号

### `ne::render::environment_capture_face`(構造体)

```cpp
struct environment_capture_face
```

読み戻した 1 面(線形 HDR の放射輝度。行の順)

- `u64 request = 0` — 頼みの番号
- `u32 face = 0` — 面の番号
- `u32 width = 0` — 面の幅(ピクセル)
- `u32 height = 0` — 面の高さ(ピクセル)
- `std::vector<glm::vec3> radiance` — 放射輝度(線形 RGB)

### `ne::render::environment_capture_results`(構造体)

```cpp
struct environment_capture_results
```

ne.environment_capture の結果(frame_outputs)

- `std::vector<environment_capture_face> faces` — 読み戻した面

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 cube_face_count = 6` — キューブマップの面の数
- `glm::mat4 cube_face_view( u32 face, const glm::vec3& position ) noexcept` — 面 face を position から撮るビュー行列(右手系。縦の画角 90°、縦横比 1 の射影と組む)
- `environment_panorama cube_to_panorama( std::span<const environment_capture_face, cube_face_count> faces, u32 width, u32 height )` — 6 面(faces[ i ] が面 i。大きさは面ごと)を width × height のパノラマにする(面の中は双線形、端で止める)

<a id="ne-render-gpu_mesh-h"></a>

## `ne/render/gpu_mesh.h`

GPU に転送したメッシュ(gpu_mesh): 頂点・インデックスのバッファと、サブメッシュ・LOD の範囲。

### `ne::render::gpu_submesh`(構造体)

```cpp
struct gpu_submesh
```

GPU のサブメッシュ

- `u32 index_offset = 0` — インデックスのバッファの中の、このサブメッシュの先頭
- `u32 index_count = 0` — インデックスの数
- `u32 material_index = 0` — マテリアルのスロットの番号
- `asset::mesh_format::bounds bounds = {}` — サブメッシュの境界(球と AABB)

### `ne::render::gpu_lod`(構造体)

```cpp
struct gpu_lod
```

LOD の 1 つ(サブメッシュの順に、その LOD のインデックスの範囲。マテリアルと境界は LOD 0 と同じ)

- `float error = 0.0f` — 元のメッシュとの形の差(メッシュ空間の距離)。画面でこれが小さければ、この LOD を使える
- `u32 index_count = 0` — この LOD のインデックスの数(三角形の数 × 3)
- `std::vector<gpu_submesh> submeshes` — この段のサブメッシュごとのインデックスの範囲

### `ne::render::gpu_mesh`(構造体)

```cpp
struct gpu_mesh
```

GPU に転送したメッシュ。シェーダーはバインドレス番号で各バッファを ByteAddressBuffer として読む(vertex pulling)

```cpp
positions  : float3 × vertex_count
attributes : shader::vertex_attributes(= mesh_format::vertex_attributes)× vertex_count
indices    : u32 のインデックスバッファ(ByteAddressBuffer としても読める。レイが当たった三角形の頂点)
skin       : shader::skin_vertex × vertex_count(スキンのあるメッシュだけ。スキニングの compute shader が読む)
morph_ranges / morph_deltas : ブレンドシェイプ(u32 × ( vertex_count + 1 ) と shader::morph_delta。差分のあるメッシュだけ)
lightmap_uvs : float2 × vertex_count(ライトマップの UV のあるメッシュだけ)
```

マテリアルは持たない: サブメッシュの material_index はマテリアルのスロット(material_slots。名前付き)で、描くマテリアルは mesh_renderer::materials がスロットごとに指す(空のフィールドは default_materials、それも無ければ既定のマテリアル。gpu_scene)

- `static constexpr std::string_view asset_type = asset::mesh_format::asset_type` — アセットの種類の名前(インスペクタが、アセットのフィールドに入れられるものを選ぶのに使う)
- `guid id` — アセットの GUID
- `std::string source` — 元ファイルの名前(ログに出す。無ければ空)
- `rhi::buffer_handle positions` — 頂点の位置のバッファ
- `rhi::buffer_handle attributes` — 位置以外の頂点属性のバッファ
- `rhi::buffer_handle indices` — インデックスのバッファ
- `u32 vertex_count = 0` — 頂点の数
- `u32 index_count = 0` — インデックスの数(1 段目=元のメッシュ)
- `std::vector<gpu_submesh> submeshes` — サブメッシュ(LOD 0 = 元のメッシュ)
- `std::vector<gpu_lod> lods` — LOD(LOD 0 を含む。少なくとも 1 つ。頂点とインデックスのバッファは共有する)
- `asset::mesh_format::bounds bounds = {}` — メッシュ全体の境界(球と AABB)
- `std::vector<std::string> material_slots` — マテリアルのスロットの名前(サブメッシュの material_index の番号)
- `std::vector<guid> default_materials` — スロットの既定のマテリアル(.nmat の GUID。無効なら既定のマテリアル)
- `u64 content_hash = 0` — 形の中身のハッシュ(mesh_assets が読み込んだときだけ。同じ GUID でも作り直せば変わる。DDGI が静的な物の変化を見分ける)
- `rhi::buffer_handle skin` — スキン(skin が無効ならスキンの無いメッシュ)
- `guid skeleton` — スケルトンの GUID(スキンが無ければ無効)
- `u32 skin_joint_count = 0` — スキンのジョイントの数
- `std::vector<asset::mesh_format::joint_bounds> joint_bounds` — スキンのジョイントごとの境界球(バインドポーズ。カリングの境界に使う)
- `rhi::buffer_handle morph_ranges` — ブレンドシェイプ(morph_deltas が無効なら無し。頂点は既定の重みを焼き込んだ形)
- `rhi::buffer_handle morph_deltas` — ブレンドシェイプの差分のバッファ

#### `morph_target`(構造体)

```cpp
struct morph_target
```

ブレンドシェイプのターゲット

- `std::string name` — ターゲットの名前
- `float default_weight = 0.0f` — 既定の重み(頂点に焼き込んである重み)
- `float max_displacement = 0.0f` — 重み 1 あたりの位置の差分の最大(カリングの境界を広げる)

- `std::vector<morph_target> morph_targets` — ブレンドシェイプのターゲット
- `rhi::buffer_handle lightmap_uvs` — ライトマップの UV(lightmap_uvs が無効なら無し。そのとき lightmap.resolution は 0)
- `asset::mesh_format::lightmap_info lightmap = {}` — ライトマップの UV の情報
- `i32 find_morph_target( std::string_view name ) const noexcept` — 名前のブレンドシェイプの番号(scene::morph_weights の番号)。無ければ -1

### 関数・定数・型の別名・マクロ

- `result<gpu_mesh> create_gpu_mesh( rhi::device& device, const asset::mesh_file_view& file, std::string_view debug_name )` — .nmesh から GPU のメッシュを作る
- `void destroy_gpu_mesh( rhi::device& device, gpu_mesh& mesh )` — GPU のメッシュを壊す

<a id="ne-render-gpu_scene-h"></a>

## `ne/render/gpu_scene.h`

常駐描画シーン(gpu_scene): シーンの差分だけを受け取り、GPU 上のインスタンスのバッファの変わった所だけ書き換える。

### `ne::render::gpu_scene`(クラス)

```cpp
class gpu_scene final : non_copyable
```

常駐描画シーン(GPU Scene)。シーンの差分(scene_delta)だけを受け取り、GPU 上の常駐バッファの変化した部分だけを書き換える。

GPU 上のデータ(すべて ByteAddressBuffer としてバインドレスで読む):

```cpp
instances       : shader::instance × インスタンス数(詰めて並べる)
previous_worlds : shader::affine_rows × インスタンス数(前のフレームのワールド行列。モーションベクトル用)
instance_meshes : u32 × インスタンス数(下位 24bit がメッシュ番号、上位 8bit がフラグ shader::instance_flag_*)
instance_deforms  : shader::instance_deform × インスタンス数(変形済みの頂点の場所。スキンが無ければ base が無効)
instance_lightmaps: shader::instance_lightmap × インスタンス数(ライトマップの割り当てと、メッシュのライトマップの UV)
mesh_draws      : shader::mesh_draws × メッシュ数
groups          : shader::draw_group × 描画グループ数((メッシュ, LOD, サブメッシュ) ごと。[0, normal_group_count())
                  が普通の組、その後ろに同じ並びの LOD の切り替え中の組(fade_group)。group_count() は両方の合計)
lod_states      : u32 × インスタンス数 × 2 組 × LOD の状態の枠(前のフレームの LOD。カリングが読み、メインのパスが
                  次の組に書く。apply() ごとに組を入れ替える)。枠はビューごと(lod_slot_for( ビューの番号 ) が返す番号を
                  scene_source::lod_slot に入れる。カメラの違うビューが同じ状態を取り合わない)。しばらく使わない枠は捨てる
                  (0 番はビューの番号 0 のもので残す)
```

変形(GPU スキニングとブレンドシェイプ): 差分の skins / morphs(anim::extract_deformations())から、変形するインスタンスと変形済みの頂点の場所を決める(engine/src/render/deformer.h。範囲の取り方、境界球もそこに書いてある)。ne.scene_upload が deform_batches() を変形の compute shader で処理し、描くパスは instance_deforms から読む。

apply() はフレームに1回呼ぶ。前のフレームのワールド行列は、前の apply() で動いたインスタンスだけ書き換える(動いたフレームは動く前の行列、止まった次のフレームで今の行列になる。新しいインスタンスは今の行列)。インスタンスの削除は、末尾の要素を空いた位置へ移す(移した要素も書き換え対象になる)。描画グループの表は、メッシュの種類やメッシュごとのインスタンス数が変わったとき、またはメッシュの読み込みが終わったときだけ作り直す。描画グループ g の可視リストは [ visible_base, visible_base + そのメッシュのインスタンス数 ) を使う。

メッシュが読み込み中のインスタンスも登録はするが、描画グループを持たない(mesh_draws が空)ので描かれない。読み込みが終わると、そのメッシュのインスタンスの境界球を計算し直して描画対象になる。メッシュへの強参照はメッシュごとに1つ持ち、インスタンスが無くなったら手放す。

マテリアル(mesh_renderer::materials): meshes() の 1 つは「メッシュとマテリアルのスロットごとのマテリアルの組」(同じ組のインスタンスはまとめて描く)。使っているマテリアルを materials バッファ(shader::material の並び。0 番は既定のマテリアル)に並べ、サブメッシュの描画グループはそのスロット(gpu_submesh::material_index)のマテリアルを指す。描き分けの種類(両面・アルファで抜く)もマテリアルで決める。マテリアルのどれかが読み込み中の組は描かない。空のスロット・失敗したマテリアルは既定のマテリアル。マテリアルを読み直す(content_hash が変わる)と表を作り直す。

#### `instance`(構造体)

```cpp
struct instance
```

インスタンス 1 つ(CPU 側の写し)

- `entt::entity entity = entt::null` — エンティティ
- `u32 mesh_index = 0` — メッシュの番号(meshes() の番号)
- `u32 flags = 0` — インスタンスのフラグ(shader::instance_flag_*)

#### `mesh_record`(構造体)

```cpp
struct mesh_record
```

メッシュ 1 つの記録

- `mesh_asset mesh` — メッシュ(空ならこの番号は使っていない)
- `std::vector<material_asset> materials` — マテリアルのスロットごと(空の参照はメッシュの既定。後ろの空は詰める)
- `std::vector<material_asset> defaults` — 空のフィールドのメッシュの既定のマテリアル(gpu_mesh::default_materials。読めたメッシュの分)
- `std::optional<u64> defaults_for` — defaults を求めたメッシュの content_hash(求めていなければ無し)
- `u32 instance_count = 0` — このメッシュのインスタンスの数
- `u32 first_group = 0` — 描画グループの番号(LOD ごとに、サブメッシュの順に並ぶ。LOD 0 が先頭)。ready のときだけ有効
- `bool ready = false` — 描画グループの表に入っている(読み終わり、描ける)
- `u64 material_hash = 0` — 表を作ったときのマテリアルの中身(静的な物の変化を見分ける)
- `u64 material_version = 0` — 同じく、テクスチャの番号の入れ直しも加えたもの(変われば表を作り直す)

#### `instance_change`(構造体)

```cpp
struct instance_change
```

apply() で形・場所が変わったインスタンスの境界球(ワールド)。動いたもの・メッシュを変えたものは前と後の2つ、足したもの・読み込みが終わったものは後、消したものは前、変形(スキン・ブレンドシェイプ)するものは毎フレームの前と後。影を使い回す機能(ne.local_shadows)が、描き直す所を決めるのに使う

- `glm::vec3 center = glm::vec3( 0.0f )` — 変わったインスタンスの境界球の中心(ワールド)
- `float radius = 0.0f` — 変わったインスタンスの境界球の半径
- `u32 flags = 0` — インスタンスのフラグ(shader::instance_flag_*)
- `entt::entity entity = entt::null` — エンティティ

#### `draw_tables`(構造体)

```cpp
struct draw_tables
```

GPU 駆動描画に渡すもの

- `rhi::buffer_handle instances` — インスタンスのバッファ
- `rhi::buffer_handle previous_worlds` — 前のフレームのワールド行列のバッファ
- `rhi::buffer_handle instance_meshes` — インスタンスのメッシュのバッファ
- `rhi::buffer_handle mesh_draws` — メッシュの描画の表のバッファ
- `rhi::buffer_handle groups` — 描画グループのバッファ
- `rhi::buffer_handle instance_deforms` — インスタンスの変形のバッファ
- `rhi::buffer_handle instance_lightmaps` — インスタンスのライトマップのバッファ
- `rhi::buffer_handle lod_states` — 前のフレームに選んだ LOD のバッファ(読む)
- `rhi::buffer_handle next_lod_states` — このフレームに選ぶ LOD のバッファ(メインのパスが書く)
- `rhi::buffer_handle deformed_positions` — 変形済みの頂点の位置のバッファ(変形するものが無ければ無効)
- `rhi::buffer_handle deformed_previous_positions` — 変形した前のフレームの位置のバッファ
- `rhi::buffer_handle deformed_attributes` — 変形した頂点属性のバッファ
- `u32 instance_count = 0` — インスタンスの数
- `u32 group_count = 0` — 描画グループの数(普通の組とフェード中の組の合計)
- `u32 normal_group_count = 0` — 普通の組の数(LOD のフェード中の組は、その後ろに同じ数だけ並ぶ)
- `u32 normal_visible_capacity = 0` — 普通の組の可視リストに必要な要素数(フェード中の組も同じ数だけ。その後ろ)
- `std::array<u32, shader::material_class_count> class_group_counts = {}` — 普通の組のうち、マテリアルの種類ごとの組の数 (shader::material_class_*。フェード中の組も同じ数)

#### `deform_batch`(構造体)

```cpp
struct deform_batch
```

変形(ブレンドシェイプとスキニング)の compute shader の1回の dispatch(変形するメッシュごと)

- `rhi::buffer_handle positions` — メッシュの頂点の位置のバッファ
- `rhi::buffer_handle attributes` — 変形した頂点属性を書くバッファ
- `rhi::buffer_handle skin` — スキンのバッファ(スキンの無いメッシュは無効)
- `rhi::buffer_handle morph_ranges` — 頂点ごとのブレンドシェイプの差分の範囲のバッファ(ブレンドシェイプの無いメッシュは無効)
- `rhi::buffer_handle morph_deltas` — ブレンドシェイプの差分のバッファ
- `u32 vertex_count = 0` — 頂点の数
- `u32 first_job = 0` — このメッシュのジョブの、deform_jobs() の中の先頭
- `u32 job_count = 0` — このメッシュのジョブの数(変形するインスタンスの数)

- `using material_loader = std::function<material_asset( const guid& id )>` — load_material: メッシュの既定のマテリアル(gpu_mesh::default_materials)を読む関数(runtime は material_assets::load)。空の関数なら、空のフィールドはエンジンの既定のマテリアル。読んだマテリアルはメッシュの組が持つ(material_assets はこのオブジェクトより長く生きる)
- `gpu_scene( rhi::device& device, material_loader load_material )` — デバイスとマテリアルを読む関数を受け取って作る
- `void apply( const scene::scene_delta& delta )` — フレーム境界で差分を適用する(CPU 側の更新のみ)。読み込みが終わったメッシュもここで反映する。mesh_assets::update() の後に呼ぶ
- `void upload( rhi::command_context& context )` — 変化した部分を GPU へ書き込む(update_buffer によるコピー)。書き込み先のバッファは copy_dest の状態にしておく(レンダーグラフでは ne.scene_upload のパスが upload_targets() のバッファを copy_dest で宣言する)
- `void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const` — 次の upload() で書き込むバッファ
- `draw_tables tables( u32 lod_slot = 0 ) const noexcept` — lod_slot の LOD の状態で(無ければ 0 番)
- `u32 lod_slot_for( u64 view_key )` — ビュー(view_key。0 はスワップチェーンなど既定のビュー)の LOD の状態の枠の番号。無ければ作る(次の upload() で 0 にする)。描画スレッドがビューを描く前に呼び、scene_source::lod_slot に入れる
- `std::span<const deform_batch> deform_batches() const noexcept` — このフレームの変形(apply() が作る。upload() がパレット、ジョブ、ブレンドシェイプの重みを書き込む)
- `rhi::buffer_handle skin_palettes() const noexcept` — このフレームのスキンの行列のバッファ(shader::affine_rows の並び)
- `rhi::buffer_handle deform_jobs() const noexcept` — このフレームの変形のジョブのバッファ(shader::deform_job の並び)
- `rhi::buffer_handle morph_weights() const noexcept` — float(ジョブの weights_offset から、重み − 既定の重み)
- `u32 deformed_instance_count() const noexcept` — 変形するインスタンスの数
- `u32 deformed_vertex_capacity() const noexcept` — 変形済みの頂点の領域の大きさ(頂点の数)
- `const std::vector<shader::affine_rows>& previous_worlds() const noexcept` — 前のフレームのワールド行列
- `std::span<const instance_change> changes() const noexcept` — 最後の apply() で、形か場所が変わったインスタンス
- `u64 revision() const noexcept` — apply() の回数。changes() を毎フレーム読む機能が、読まなかったフレーム(描かなかったフレーム)があったことを見分ける
- `const std::vector<instance>& instances() const noexcept` — インスタンス
- `std::optional<u32> find_instance( entt::entity entity ) const noexcept` — エンティティのインスタンスの番号(instances() の番号)
- `const std::vector<shader::instance>& instance_data() const noexcept` — GPU 上の instances と同じ値の、CPU 側のコピー
- `const std::vector<shader::instance_deform>& instance_deforms() const noexcept` — インスタンスの変形
- `const std::vector<shader::instance_lightmap>& instance_lightmaps() const noexcept` — インスタンスのライトマップ
- `const std::vector<mesh_record>& meshes() const noexcept` — メッシュの記録
- `const std::vector<shader::draw_group>& groups() const noexcept` — 描画グループ
- `const std::vector<shader::material>& materials() const noexcept` — マテリアルの並び(groups() の material_index。0 番は既定)
- `rhi::buffer_handle material_buffer() const noexcept` — マテリアルのバッファ
- `u32 instance_count() const noexcept` — インスタンスの数
- `u32 group_count() const noexcept` — 描画グループの数
- `u32 normal_group_count() const noexcept` — 普通の組の描画グループの数

<a id="ne-render-gpu_texture-h"></a>

## `ne/render/gpu_texture.h`

GPU に転送したテクスチャ(gpu_texture)と、テクスチャのアセットの読み込み(texture_assets)。

### `ne::render::gpu_texture`(構造体)

```cpp
struct gpu_texture
```

GPU に転送したテクスチャ(全 mip。texture_assets::set_skipped_mips() で大きい方を省いたものは、残りの mip)。シェーダーはバインドレス番号で g_textures[] から読む

- `static constexpr std::string_view asset_type = "texture"` — アセットの種類の名前
- `guid id` — アセットの GUID
- `rhi::texture_handle texture` — テクスチャ
- `u32 bindless = rhi::invalid_bindless_index` — バインドレス番号
- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `u32 mip_count = 0` — mip の数
- `asset::texture_format::usage usage = asset::texture_format::usage::base_color` — 用途
- `u64 content_hash = 0` — ファイルの中身のハッシュ(同じ GUID でも作り直せば変わる。DDGI が静的な物の変化を見分ける)

### `ne::render::staged_texture`(構造体)

```cpp
struct staged_texture
```

テクスチャのアセット。読み込みの流れは asset/asset_loader.h: GUID で要求すると loading 状態の asset<gpu_texture> を返し、ファイルの読み込みと検証はワーカーで、GPU への転送(copy キュー)は update() で行う(読み終わった順。1 回の update() で転送する量の目安は 64 MiB)。

スレッド: load() はどのスレッドから呼んでもよい(内部のロックで排他する)。update() は rhi を使うスレッドから呼ぶ読み込んで検証したテクスチャ(ワーカーで中身のハッシュも求める)

- `std::vector<std::byte> file` — ファイルの中身
- `u64 content_hash = 0` — 中身のハッシュ(同じ中身なら作り直さない)

### `ne::render::texture_assets`(クラス)

```cpp
class texture_assets final : public asset::asset_loader<gpu_texture, staged_texture>
```

テクスチャのアセット(ワーカーで検証し、描画スレッドの update() で GPU に送る)

- `texture_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — デバイス・アセットの一覧・ジョブシステムを受け取って作る
- `~texture_assets()` — 読み込み中のジョブを待ち、残っているテクスチャをすべて破棄する
- `void set_skipped_mips( u32 count )` — テクスチャの解像度を下げる: 大きい方から count 個の mip を GPU へ送らない(1 で縦横が半分、VRAM は約 4 分の 1)。一番大きい mip が 32 ピクセルより小さくなる分は省かない。変えると、読んであるものも読み直す(終わるまで前のまま描く)。どのスレッドから呼んでもよい
- `u32 skipped_mips() const noexcept` — 省いている数
- `void keep_full_resolution( const guid& asset_id )` — このテクスチャは解像度を下げない(UI の画像はエンジンが頼む)。load() より前でなくてもよい。どのスレッドから呼んでもよい

### 関数・定数・型の別名・マクロ

- `result<gpu_texture> create_gpu_texture( rhi::device& device, const asset::texture_file_view& file, std::string_view debug_name, u32 skipped_mips = 0 )` — .ntex から GPU のテクスチャを作る(skipped_mips は大きい方から省く mip の数)
- `void destroy_gpu_texture( rhi::device& device, gpu_texture& texture )` — GPU のテクスチャを壊す
- `using texture_asset = asset::asset<gpu_texture>` — テクスチャのアセット参照

<a id="ne-render-indirect_renderer-h"></a>

## `ne/render/indirect_renderer.h`

常駐描画シーンのインスタンスを GPU 駆動で描く(視錐台カリングと ExecuteIndirect)。

### `ne::render::indirect_draw_set`(構造体)

```cpp
struct indirect_draw_set
```

描く組: 普通の組とフェード中の組(LOD の切り替え中。write のパスで fade_step > 0 のときだけある)それぞれの、マテリアルの種類(ビット k が shader::material_class k。両面・アルファで抜く)。indirect_renderer::draw() が選ぶ

- `static constexpr u8 all_classes = static_cast<u8>( ( 1u << shader::material_class_count ) - 1u )` — すべてのマテリアルの種類のビット
- `static constexpr u8 class_bit( u32 material_class ) noexcept` — マテリアルの種類のビット
- `u8 normal = all_classes` — 普通の組で描くマテリアルの種類
- `u8 fade = all_classes` — フェード中の組で描くマテリアルの種類

### `ne::render::indirect_draw_list`(構造体)

```cpp
struct indirect_draw_list
```

視錐台カリングの結果(1 つの視点・条件ごと)。レンダーグラフの一時バッファ

- `rg_buffer commands` — インスタンスのあるコマンドだけを範囲ごとに前へ詰めたもの(command_stride バイト)。[0, normal_groups) が普通の組、[normal_groups, normal_groups + fade_groups) がフェード中の組で、それぞれの中はマテリアルの種類の順の範囲(class_group_counts 個ずつ)
- `rg_buffer counts` — 範囲ごとの詰めたコマンドの数(u32 × shader::cull_range_count。ExecuteIndirect のカウントバッファ)
- `rg_buffer visible` — 見えるインスタンスのリスト(u32 のインスタンス番号)
- `rg_buffer instances` — インスタンスのバッファ(常駐描画シーン。読むだけ)
- `rg_buffer previous_worlds` — 前のフレームのワールド行列
- `rg_buffer instance_meshes` — インスタンスのメッシュ
- `rg_buffer groups` — 描画グループ
- `rg_buffer instance_deforms` — インスタンスの変形
- `rg_buffer deformed_positions` — 変形済みの頂点の位置(スキンのあるインスタンスが無ければ無効)
- `rg_buffer deformed_previous_positions` — 変形した前のフレームの位置
- `rg_buffer deformed_attributes` — 変形した頂点属性
- `u32 normal_groups = 0` — 普通の組の数(範囲ごとのコマンドの数の最大)
- `u32 fade_groups = 0` — フェード中の組の数(LOD の切り替えのフェードを使うパスだけ。使わなければ 0 で、可視リストも普通の組の分だけ)
- `std::array<u32, shader::material_class_count> class_group_counts = {}` — 普通の組のうち、マテリアルの種類ごとの組の数(フェード中の組も同じ)
- `u32 command_offset = 0` — まとめてカリングした視点ごとの先頭(コマンドの番号、数のバッファの u32 の番号、可視リストの要素の番号。1 つなら 0)
- `u32 count_offset = 0` — 数のバッファの中のずれ
- `u32 visible_offset = 0` — 見えるインスタンスのリストの中のずれ
- `explicit operator bool() const noexcept` — カリングした
- `bool has_groups( const indirect_draw_set& set ) const noexcept` — set のどれかの組があるか(描くパイプラインに切り替える前に見る)

### `ne::render::lod_selection`(構造体)

```cpp
struct lod_selection
```

LOD の選び方(カリングの compute shader がインスタンスごとに選ぶ)。LOD l は「誤差(メッシュ空間)× インスタンスの倍率 × factor ≤ カメラから境界球までの距離」なら使え、使える中で一番粗い LOD を描く。前のフレームの LOD より粗くするときは距離に 0.8 を掛ける(境目で行き来しない)。前のフレームの LOD は gpu_scene が2組持ち、write のパス(メインのカメラ)が次の組に書く。どのパスも前のフレームの LOD を読むので、同じフレームのパスは同じ LOD を選ぶ

- `glm::vec3 camera = glm::vec3( 0.0f )` — LOD を選ぶ基準の位置(影のパスでもメインのカメラの位置)
- `float factor = 0.0f` — 画面の高さの半分 × 投影の倍率 ÷ 許す画素数。0 なら LOD 0 だけ
- `u32 forced = ~0u` — ~0u でなければ、この LOD に固定する
- `u32 offset = 0` — 選んだ LOD に足す数(粗くする)
- `bool write = false` — 選んだ LOD を GPU に残す(メインのパスだけ true にする)
- `float fade_step = 0.0f` — write のとき、切り替えのフェードを 1 フレームに進める割合(0 ならすぐ切り替える)
- `u32 slot = 0` — LOD の状態の枠(scene_source::lod_slot。ビューごと)
- `static lod_selection from( const render_view& view, u32 byte_offset = 0, bool writable = false ) noexcept` — ビューのメインのカメラ(ジッターなし)と lod_settings(render_view::parameters)から作る(write なら fade_time と delta_time から fade_step も)

### `ne::render::cull_options`(構造体)

```cpp
struct cull_options
```

カリングの条件(視点ごと)

- `u32 required_flags = 0` — このフラグ(shader::instance_flag_*)をすべて持つインスタンスだけを描く
- `u32 excluded_flags = 0` — このフラグをどれか持つインスタンスは描かない(shader::instance_flag_*)
- `bool ignore_near_plane = false` — 近平面で切らない(シャドウマップ: 光源の手前にある遮蔽物も描く)
- `lod_selection lod` — LOD の選び方(既定は LOD 0 だけ)

### `ne::render::cull_view_desc`(構造体)

```cpp
struct cull_view_desc
```

1 つの視点(複数の視点をまとめてカリングするときの1つ)

- `math::frustum frustum` — 視錐台
- `cull_options options` — カリングの設定

### `ne::render::indirect_renderer`(クラス)

```cpp
class indirect_renderer final : non_copyable
```

GPU 駆動描画: 常駐描画シーンのインスタンスを GPU で視錐台カリングし、描画グループ(メッシュ, サブメッシュ)ごとに1コマンドの ExecuteIndirect で描く。

使い方(レンダーグラフ):

```cpp
indirect_draw_list list = indirect.add_cull_passes( graph, scene, frustum, "main" );
graph.add_pass<...>( "opaque", ..., [ & ]( rg_builder& builder, ... ) {
    indirect.read( builder, list );             // 描くパスで読み取りを宣言する
    builder.color_target( ... );
}, [ = ]( ..., rg_context& context ) {
    context.commands().set_pipeline( pipeline );  // 頂点シェーダーは ne_resolve_instance() でインスタンスを求める
    context.commands().set_constant_buffer( frame );
    indirect.draw( context, list );
} );
```

パス: {name}.cull_reset(コマンドをインスタンス数 0 で書く)→ {name}.cull(数える)→ {name}.cull_compact(インスタンスのあるコマンドだけを詰める)。描くのは ExecuteIndirect にカウントバッファを渡して、詰めた数だけ(空の描画コマンドを処理させない)。コマンド(40 バイト): index_buffer_view(16) + ルート定数 draw_id(4) + draw_indexed(20)

- `static constexpr u32 command_stride = 40` — 間接描画のコマンドの大きさ(バイト)
- `static constexpr u32 max_views = 256` — 1 回のカリングで扱える視点の数の上限
- `static result<std::unique_ptr<indirect_renderer>> create( rhi::device& device, const std::filesystem::path& shader_directory )` — shader_directory: ne.instance_cull.*.cso のあるフォルダ(通常は <実行ファイルのフォルダ>/shaders)
- `indirect_draw_list add_cull_passes( render_graph& graph, const gpu_scene& gpu, const math::frustum& frustum, std::string_view name, const cull_options& options = {}, std::optional<std::span<const u32>> instances = std::nullopt )` — コマンドの作成(reset)とカリング(cull)のパスを追加する。描くものが無ければ空の一覧を返す。instances を渡すと、そのインスタンス(gpu_scene::instances() の番号)だけをカリングする(選んだ物の輪郭線など。範囲の外の番号は捨てる。空なら描くものは無い)。絞ったカリングは LOD を書かない(lod.write はアサート)
- `std::vector<indirect_draw_list> add_cull_passes( render_graph& graph, const gpu_scene& gpu, std::span<const cull_view_desc> views, std::string_view name, std::optional<std::span<const u32>> instances = std::nullopt )` — 複数の視点(点光源の 6 面、カスケードなど)を、まとめて同じ 3 パスでカリングする(dispatch の y が視点)。返す一覧は views と同じ順で、バッファを共有し先頭(command_offset など)だけが違う。視点ごとに条件(フラグ・LOD)を変えられる。LOD を書く(lod.write)のは視点が1つのときだけ。視点は max_views まで
- `void read( rg_builder& builder, const indirect_draw_list& list ) const` — 描くパスの setup で呼ぶ(コマンド・可視リスト・シーンのバッファの読み取りを宣言する)
- `using draw_set = indirect_draw_set` — 描く組
- `void draw( rg_context& context, const indirect_draw_list& list, draw_set set = {} ) const` — 描くパスの execute で呼ぶ。パイプラインと b1 の定数は呼ぶ側で設定しておく。組の種類ごとに別のパイプライン(両面なら裏面を捨てない、抜くならピクセルを捨てる、など)で描くなら、set でその種類を選んで呼ぶ(無い種類は何もしない)。set を省くと全部を同じパイプラインで描く

<a id="ne-render-irradiance_volume-h"></a>

## `ne/render/irradiance_volume.h`

照度のボリューム(ディフューズの間接光)。光が変わらない場面で、静的な物を照らすライトマップと組み、動的な物とライトマップの無い物を照らす(光が変わる場面は DDGI。ne/render/ddgi.h)。プローブはライトマップと同じ光から求めた SH L1(ne/interop/sh.h の sh_l1)を持ち、静的な物の面の近くだけを細かくした疎な階層のブリックに並ぶ(形式は ne/asset/irradiance_volume_format.h、ブリックの並びは ne/interop/irradiance_volume.h)。

- 置き方(place_irradiance_volume()): レベル 0 のブリック(一辺 4 × coarse_spacing)でボリュームを覆い、静的な物の範囲を surface_distance だけ広げた箱にかかるブリックを、間隔が fine_spacing になるまで 8 つに分ける。ボリュームにかからない子は値を持たない。葉のブリックが max_bricks を超えるときは、そこから先のレベルに分けない(ログに出す)。
- 引き方(irradiance_volume_layout::find()): レベル 0 の表から子をたどり、位置を含む葉のブリックと、その中のプローブの単位の位置を返す。
- CPU で読む(irradiance_volume_data::sample()): ブリックの中の 8 つのプローブを三線形で混ぜて、法線の照度 ÷ π にする。
- ベイク(ne.lightmaps。ne/render/lightmaps.h): エディタが irradiance_probe_set_of() で同じ位置のプローブ(ブリックの縁)を 1 つにまとめてベイクを頼み、届いた値を finish_irradiance_volume() で .nirvol の値にする。物の中のプローブ(最初に裏から当たった経路が多いもの)は使わず、ブリックの中の隣の使えるプローブの平均で埋める。
- 描画(ne.irradiance_volume): view.parameters の irradiance_volumes の読み終わったボリュームを GPU に置き(アトラスと参照の表。ne/interop/irradiance_volume.h)、スロット irradiance_volumes に書く。ne.lighting がライトマップの無いピクセルのディフューズの環境光をそこから読む(シェーダーは ne/irradiance_volume.hlsli)。使い方: シーンに scene::irradiance_volume を置き(app::irradiance_volume_module)、パイプラインの after_opaque に ne.irradiance_volume を ne.lighting より前に置く。
- ボリュームは、ベイクしたときの配置(irradiance_volume_data::world)に描く。値はその場所の光なので、エンティティを動かしてもついて行かない(ベイクし直す。エディタは、配置や形がベイクしたときと違うボリュームの枠を別の色で描く)。

### `ne::render::irradiance_volume_shape`(構造体)

```cpp
struct irradiance_volume_shape
```

ボリュームの形(scene::irradiance_volume と、そのエンティティの配置から作る)

- `glm::mat4 world = glm::mat4( 1.0f )` — ローカルからワールドへ
- `glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f )` — ローカルの [-size/2, size/2](メートル)
- `float coarse_spacing = 8.0f` — レベル 0 のプローブの間隔(メートル)
- `float fine_spacing = 1.0f` — 一番細かいレベルのプローブの間隔(メートル。coarse_spacing を 2 の累乗で割った値に丸める)
- `float surface_distance = 2.0f` — 静的な物からこの距離(メートル)以内のブリックを細かくする

### `ne::render::irradiance_volume_layout`(構造体)

```cpp
struct irradiance_volume_layout
```

葉のブリックと、それをたどる表

- `glm::vec3 size = glm::vec3( 0.0f )` — ボリュームの大きさ(メートル)
- `float coarse_spacing = 0.0f` — レベル 0 のプローブの間隔(メートル)
- `u32 levels = 0` — レベルの数
- `glm::uvec3 top_counts = glm::uvec3( 0 )` — レベル 0 のブリックの数(xyz)
- `std::vector<u32> top` — レベル 0 のブリックごとの参照
- `std::vector<u32> nodes` — ノードごとの 8 つの子の参照
- `std::vector<asset::irradiance_volume_format::brick_info> bricks` — 葉のブリック

#### `hit`(構造体)

```cpp
struct hit
```

位置を含む葉のブリック。position はブリックの中のプローブの単位の位置(0〜4)

- `u32 brick = 0` — 葉のブリックの番号
- `glm::vec3 position = glm::vec3( 0.0f )` — ブリックの中のプローブの単位の位置(0〜4)

- `float spacing( u32 level ) const noexcept` — レベル level のプローブの間隔
- `float normal_bias() const noexcept` — 読む位置を法線の向きにずらす長さ(一番細かい間隔の 1/4。面の裏のプローブを避ける)
- `float fade_width() const noexcept` — 端で重みを 0 にしていく幅(レベル 0 の間隔の半分。一番短い辺の 1/4 を超えない)
- `glm::vec3 brick_origin( u32 brick ) const noexcept` — 葉のブリックの −x −y −z の角(ローカル)
- `glm::vec3 probe_position( u32 brick, u32 probe ) const noexcept` — プローブの位置(ローカル)
- `std::optional<hit> find( glm::vec3 local ) const noexcept` — 無ければ(ボリュームの外か値が無い)無し

### `ne::render::irradiance_volume_data`(構造体)

```cpp
struct irradiance_volume_data
```

ベイクした値(.nirvol)

- `guid id` — アセットの GUID
- `u64 serial = next_serial()` — 値を見分ける番号(値を作るたびに変わる。読み直した値は同じ GUID でも別の番号)
- `glm::mat4 world = glm::mat4( 1.0f )` — ベイクしたときのボリュームの配置(描くときもこの配置)
- `irradiance_volume_layout layout` — 葉のブリックと、それをたどる表
- `std::vector<asset::irradiance_volume_format::probe> probes` — 葉のブリックの順に brick_probe_count 個ずつ
- `std::optional<glm::vec3> sample( glm::vec3 local, glm::vec3 normal ) const noexcept` — ローカルの位置 local の、ワールドの単位の法線 normal の照度 ÷ π(無ければ無し)
- `static constexpr std::string_view asset_type = "irradiance_volume"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "照度のボリューム"` — ログに出す種類の名前
- `static result<irradiance_volume_data> load( std::vector<std::byte> file, const guid& asset_id )` — ファイルから読む(asset::file_assets が使う)
- `static u64 next_serial() noexcept` — 新しい serial(どのスレッドからでもよい)

### `ne::render::irradiance_atlas_layout`(構造体)

```cpp
struct irradiance_atlas_layout
```

アトラスの並び(葉のブリックの数から。1 つのブリックは shader::irradiance_atlas_brick_width × irradiance_atlas_brick_height)

- `u32 row_bricks = 1` — 1 行のブリックの数
- `u32 width = 0` — テクセル
- `u32 height = 0` — テクセル

### `ne::render::irradiance_volumes`(構造体)

```cpp
struct irradiance_volumes
```

view.parameters に入れる型(app::irradiance_volume_module がシーンの enabled な scene::irradiance_volume の data から作る)。先頭から shader::max_irradiance_volumes 個まで使い、読み込み中・失敗の値は飛ばす

- `std::vector<irradiance_volume_asset> volumes`

### `ne::render::irradiance_probe_set`(構造体)

```cpp
struct irradiance_probe_set
```

ベイクするプローブ: 同じ位置のもの(ブリックの縁)を 1 つにまとめたワールドの位置と、ブリックのプローブ(ブリック × brick_probe_count + 番号)から、まとめた番号への表

- `std::vector<glm::vec3> positions` — まとめたプローブのワールドの位置
- `std::vector<u32> of_probe` — ブリックのプローブからまとめた番号への表

### 関数・定数・型の別名・マクロ

- `u32 irradiance_volume_levels( float coarse_spacing, float fine_spacing ) noexcept` — レベルの数(1 + log2( coarse_spacing ÷ fine_spacing ) を四捨五入したもの。1〜max_levels)
- `irradiance_volume_layout place_irradiance_volume( const irradiance_volume_shape& shape, std::span<const math::box> statics, u32 max_bricks = asset::irradiance_volume_format::max_bricks )` — statics は静的な物の範囲(ワールドの軸に沿った箱)
- `asset::irradiance_volume_format::probe pack_irradiance_probe( const shader::sh_l1::rgb& sh ) noexcept` — SH と形式の値(half)の変換
- `shader::sh_l1::rgb unpack_irradiance_probe( const asset::irradiance_volume_format::probe& probe ) noexcept` — 形式の値から SH へ
- `using irradiance_volume_asset = asset::asset<irradiance_volume_data>` — 照度のボリュームのアセット
- `using irradiance_volume_assets = asset::file_assets<irradiance_volume_data>` — 照度のボリュームのアセットのストレージ
- `std::vector<std::byte> write_irradiance_volume( const irradiance_volume_data& data )` — ファイルにする(エディタが保存に使う。GUID は data.id)
- `bool irradiance_volume_matches( const irradiance_volume_shape& shape, const irradiance_volume_data& data ) noexcept` — 形 shape が、値 data をベイクしたときと同じか(配置・大きさ・レベル 0 の間隔・レベルの数を、place_irradiance_volume() と同じ決まりにそろえて比べる。静的な物の変化は見ない)。違えばベイクし直す
- `irradiance_atlas_layout irradiance_atlas_layout_of( u32 bricks ) noexcept` — 葉のブリックの数から、アトラスの並びを決める
- `std::array<std::vector<u16>, 3> irradiance_atlas_texels( const irradiance_volume_data& data, const irradiance_atlas_layout& atlas )` — アトラスの 3 枚(t0・t1・t2。RGBA16F の half × 4、行の順)
- `std::vector<u32> irradiance_tree_of( const irradiance_volume_layout& layout )` — GPU の参照の表(レベル 0 の参照の後にノードの参照)と、葉のブリック(uint4 × 数。xyz 位置、w レベル)
- `std::vector<u32> irradiance_bricks_of( const irradiance_volume_layout& layout )` — 葉のブリックの位置とレベル(u32 × 4 × 数)
- `irradiance_probe_set irradiance_probe_set_of( const irradiance_volume_layout& layout, const glm::mat4& world )` — ベイクするプローブを作る(world はボリュームの配置)
- `irradiance_volume_data finish_irradiance_volume( irradiance_volume_layout layout, const glm::mat4& world, const irradiance_probe_set& set, std::span<const shader::sh_l1::rgb> sh, std::span<const float> back_ratio, float inside_ratio )` — ベイクした値(まとめた番号の順)から値を作る。back_ratio が inside_ratio を超えるプローブは物の中として使わず、ブリックの中の隣の使えるプローブの平均で埋める(埋まらなければ、使えるプローブ全体の平均)

<a id="ne-render-lightmap_atlas-h"></a>

## `ne/render/lightmap_atlas.h`

ライトマップのアトラス: 静的なメッシュのインスタンスごとに、ライトマップの正方形の領域をページ(page_size × page_size のテクスチャ)に割り当てる。メッシュのライトマップの UV([0, 1]。mesh_format::chunk_lightmap_uvs)をページの UV にするには

```cpp
page_uv = uv * scale_offset.xy + scale_offset.zw
```

領域の 1 辺は、表面積とテクセル密度(1 m あたりのテクセル数)から決める(4 の倍数。BC 圧縮のブロックを他と共有しない)。

### `ne::render::lightmap_atlas_settings`(構造体)

```cpp
struct lightmap_atlas_settings
```

ライトマップのアトラスの設定

- `float texels_per_meter = 10.0f` — 1 m あたりのテクセルの数
- `u32 page_size = 1024` — ページ(テクスチャ)の一辺(テクセル。4 の倍数)
- `u32 min_size = 8` — 小さい物でも取る領域の一辺(テクセル。4 の倍数)

### `ne::render::lightmap_request`(構造体)

```cpp
struct lightmap_request
```

割り当てるインスタンス

- `float surface_area = 0.0f` — インスタンスの表面積(ワールド空間、m²)
- `float scale = 1.0f` — テクセル密度に掛ける(scene::mesh_renderer::lightmap_scale)

### `ne::render::lightmap_placement`(構造体)

```cpp
struct lightmap_placement
```

アトラスの中の配置 1 つ

- `u32 page = 0` — ページの番号
- `u32 x = 0` — 左上の x(テクセル)
- `u32 y = 0` — 左上の y(テクセル)
- `u32 size = 0` — 領域の一辺(テクセル)
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — メッシュの UV → ページの UV の倍率(xy)とずれ(zw)

### `ne::render::lightmap_atlas`(構造体)

```cpp
struct lightmap_atlas
```

アトラスの配置の結果

- `u32 page_count = 0` — ページの数
- `std::vector<lightmap_placement> placements` — 配置(lightmap_request を頼んだ順)

### 関数・定数・型の別名・マクロ

- `u32 lightmap_size( const lightmap_request& request, const lightmap_atlas_settings& settings ) noexcept` — 領域の 1 辺(テクセル。min_size から page_size まで)
- `lightmap_atlas pack_lightmaps( std::span<const lightmap_request> requests, const lightmap_atlas_settings& settings )` — 大きい順に、ページの下から詰める(スカイライン)。入らなくなったら次のページ

<a id="ne-render-lightmaps-h"></a>

## `ne/render/lightmaps.h`

ライトマップ(静的な物の間接光。方向付き)。静的な物ごとにアトラスの領域(ne/render/lightmap_atlas.h)を割り当て、ページ(テクスチャ)のテクセルに、その面へ来る間接光を焼き込む:

```cpp
色: 照度 ÷ π(RGB。太陽の直接光を除く。空・自己発光・太陽が他の面で跳ね返った光)
向き: 主な向き × 向きの偏り(長さ 0〜1)と、ベイクした法線の half Lambert(実行時に法線マップで光を偏らせる)
```

ベイク(ne.lightmaps。after_opaque、ne.ddgi の後): view.parameters に lightmap_bake を入れている間、ページの順にベイクし、lightmap_bake_results(app::render_result::frame_outputs。render_feature::publish_frame())で進み具合と終わったページの値を返す。入れるのをやめる(か request を 0 にする)と止める。request を変えると初めからやり直す。1 ページは:

1. ラスター: 物の三角形をライトマップの UV でページに置き、テクセルがコピーする面の位置と法線を求める(縁にかかるだけのテクセルも)
2. トレース(DXR 1.1。スロット scene_tlas_complete があるフレームだけ。無ければ待つ): テクセルごとに samples 本の経路を、1 フレームに samples_per_frame 本ずつたどる(パストレーシング。当たった面ごとに自己発光 + 太陽 × 影のレイを足し、ディフューズで bounces の面まで跳ね返る。何にも当たらなければ空)
3. 平均 → ノイズ除去(À-trous を denoise_passes 回)→ 値の無いテクセルを dilation 回まわりから埋める → 色を BC6H にして読み戻す

ページの後に、照度のボリューム(ne/render/irradiance_volume.h)のプローブを同じ光でベイクする(lightmap_bake::probes。max_probe_batch 個ずつ)。プローブの位置から全方向に probe_samples 本の経路をたどり、放射輝度を SH L1 に射影する。最初に裏から当たった経路の割合も返す(物の中のプローブを見分ける)。物のメッシュが読み込み中なら待つ。ライトマップの UV が無い・読めなかった物は飛ばす。

実行時: ベイクした結果は .nlmap(ne/asset/lightmap_format.h)。lightmap_assets で gpu_lightmap(ページごとの色 BC6H と向き BC7 のテクスチャ)にし、view.parameters の lightmap_view で渡す。ne.gbuffer は、割り当て(gpu_scene の instance_lightmaps。scene::lightmap_instance から)とライトマップの UV のある物で、ライトマップの間接光(ディフューズ)を求めて scene_color に足し、GBuffer に ne_gbuffer_flag_lightmap を立てる。ne.lighting はその画素の環境光のディフューズを足さない(スペキュラは足す)。実行時の照度 ÷ π = 色 × ( 0.5 × n·d + 0.5 ) ÷ w(d = 向き.xyz × 2 − 1、w = 向き.w。n は法線マップ込みの法線)

### `ne::render::lightmap_bake_target`(構造体)

```cpp
struct lightmap_bake_target
```

ベイクする物(ページの中の領域)

- `asset::asset<gpu_mesh> mesh` — メッシュ
- `glm::mat4 world = glm::mat4( 1.0f )` — ワールド行列
- `u32 page = 0` — ページの番号
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — ライトマップの UV → ページの UV の変換(xy が倍率、zw がずれ)

### `ne::render::lightmap_bake`(構造体)

```cpp
struct lightmap_bake
```

ベイクの要求(view.parameters に入れる。request が 0 なら無し)

- `u64 request = 0` — 頼みの番号
- `u32 page_resolution = 1024` — ページの一辺(テクセル)
- `u32 page_count = 0` — ページの数
- `std::vector<lightmap_bake_target> targets` — ベイクする物
- `std::vector<glm::vec3> probes` — 照度のボリュームのプローブ(ワールドの位置)

### `ne::render::lightmap_bake_settings`(構造体)

```cpp
struct lightmap_bake_settings
```

ベイクのしかた(ne.lightmaps のパラメータ)

- `u32 samples = 512` — テクセルごとにたどる経路の数
- `u32 samples_per_frame = 4` — 1 フレームにたどる経路の数(テクセルごと)
- `u32 bounces = 4` — 経路で光を集める面の数の上限(3 つ目からはロシアンルーレットで打ち切る)
- `u32 denoise_passes = 4` — ノイズ除去(À-trous)の回数(間隔 1, 2, 4, …)
- `u32 dilation = 4` — 値の無いテクセルを埋める回数(チャートの外へ広げるテクセル数)
- `float inside_ratio = 0.25f` — 裏から当たったレイの割合がこれを超えるテクセルは物の中(値なし。周りから埋める)
- `u32 probe_samples = 1024` — プローブごとにたどる経路の数
- `u32 probe_samples_per_frame = 16` — 1 フレームにプローブごとに足すサンプルの数

### `ne::render::lightmap_page_values`(構造体)

```cpp
struct lightmap_page_values
```

1 ページの値(テクセルの行の順)

- `u32 page = 0` — ページの番号
- `u32 resolution = 0` — 解像度
- `std::vector<std::byte> color` — BC6H(符号なし。4×4 のブロックの行の順。照度 ÷ π)
- `std::vector<std::byte> direction` — RGBA8(xyz 向き × 0.5 + 0.5、w ベイクした法線の half Lambert)

### `ne::render::irradiance_probe_values`(構造体)

```cpp
struct irradiance_probe_values
```

プローブのまとまりの値(lightmap_bake::probes の first から順に)

- `u32 first = 0` — 最初のプローブの番号(lightmap_bake::probes の中)
- `std::vector<shader::sh_l1::rgb> sh` — 放射輝度の SH L1
- `std::vector<float> back_ratio` — 最初に裏から当たった経路の割合(大きければ物の中)

### `ne::render::lightmap_bake_state`(列挙)

```cpp
enum class lightmap_bake_state : u8
```

ベイクの状態

- `waiting` — 物のメッシュの読み込みか、加速構造(scene_tlas_complete)を待っている
- `baking` — ベイク中
- `finished` — 終わった(最後のページを返した)
- `failed` — 続けられない(内容は error)

### `ne::render::lightmap_bake_result`(構造体)

```cpp
struct lightmap_bake_result
```

ベイクの結果(状態と、終わったページの値)

- `u64 request = 0` — 頼みの番号
- `lightmap_bake_state state = lightmap_bake_state::baking` — 状態
- `u32 page = 0` — ベイクしているページの番号
- `u32 page_count = 0` — ページの数
- `float progress = 0.0f` — 全体の進み具合(0〜1)
- `std::optional<lightmap_page_values> values` — このフレームに終わったページの値(無ければ無し)
- `std::optional<irradiance_probe_values> probes` — このフレームに終わったプローブのまとまりの値(無ければ無し)
- `std::string error` — 失敗したときの内容

### `ne::render::lightmap_bake_results`(構造体)

```cpp
struct lightmap_bake_results
```

frame_outputs に出る型(ベイクしている間、フレームごとに 1 つ)

- `std::vector<lightmap_bake_result> results` — 結果

### `ne::render::gpu_lightmap`(構造体)

```cpp
struct gpu_lightmap
```

GPU に送ったライトマップ

- `static constexpr std::string_view asset_type = "lightmaps"` — アセットの種類の名前
- `guid id` — アセットの GUID
- `u32 page_count = 0` — ページの数
- `u32 resolution = 0` — 解像度
- `std::vector<rhi::texture_handle> textures` — ページのテクスチャ(ページごとに、色(BC6H)・向き(BC7)の順)
- `rhi::buffer_handle pages` — uint2 × page_count(色と向きのバインドレス番号。ne.gbuffer が読む)
- `u32 pages_bindless = rhi::invalid_bindless_index` — ページのテクスチャ配列のバインドレス番号

### `ne::render::lightmap_assets`(クラス)

```cpp
class lightmap_assets final : public asset::asset_loader<gpu_lightmap, std::vector<std::byte>>
```

ライトマップのアセット(種類 "lightmaps"。変換後の向きが BC7 のもの)。検証はワーカー、GPU への転送は update()

- `lightmap_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — デバイス・アセットの一覧・ジョブシステムを受け取って作る

### `ne::render::lightmap_view`(構造体)

```cpp
struct lightmap_view
```

view.parameters に入れるライトマップ(app::lightmap_module が scene::lightmaps から入れる)。読み込み中なら使わない

- `lightmap_asset lightmap` — ライトマップ

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 max_probe_batch = 1u << 18` — 1 回にベイクするプローブの数
- `using lightmap_asset = asset::asset<gpu_lightmap>` — ライトマップのアセット参照
- `result<gpu_lightmap> create_gpu_lightmap( rhi::device& device, const asset::lightmap_file_view& file, std::string_view debug_name )` — .nlmap から GPU のライトマップを作る
- `void destroy_gpu_lightmap( rhi::device& device, gpu_lightmap& lightmap )` — GPU のライトマップを壊す

<a id="ne-render-local_lights-h"></a>

## `ne/render/local_lights.h`

点光源とスポットライト(render_view::parameters に入れる型)。ne.light_clusters がクラスタに分け、ne.lighting が使う。app::run() がシーンの scene::point_light / scene::spot_light から作って入れる(app::lighting_from())。

### `ne::render::local_light`(構造体)

```cpp
struct local_light
```

点光源かスポットライト 1 つ

- `glm::vec3 position = glm::vec3( 0.0f )` — 光源の位置(ワールド)
- `float range = 10.0f` — 光の届く距離(メートル。ここで光が 0 になる)
- `glm::vec3 intensity = glm::vec3( 1.0f )` — 光度(線形 RGB。距離 d での照度 = intensity / d²)
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )` — スポットライトの光が進む向き(ワールド)
- `float inner_angle = 0.0f` — スポットの角度(半角、ラジアン)。outer_angle が 0 なら点光源
- `float outer_angle = 0.0f` — スポットライトの外側の角(半角、ラジアン。ここで光が 0 になる)
- `bool cast_shadows = false` — 影を落とす(ne.local_shadows が描く)
- `u32 shadow_key = 0` — 影を使い回す鍵(フレームをまたいで同じ光に同じ値。app はエンティティ)
- `bool spot() const noexcept` — スポットライト

### `ne::render::local_lights`(構造体)

```cpp
struct local_lights
```

描き終わるまで、指す先を書き換えない。GPU の光の番号(ne.light_clusters のバッファの光、ne.local_shadows の光の項目)は、gpu_lights() の並びの番号。光を GPU に並べる機能は、どれも gpu_lights() を使う(番号がずれない)

- `std::span<const local_light> lights` — 光源
- `std::span<const local_light> gpu_lights() const noexcept` — GPU に送る光(先頭から shader::max_local_lights 個まで。超えた分は使わない)
- `bool truncated() const noexcept` — 上限を超えて捨てた光源がある

<a id="ne-render-local_shadows-h"></a>

## `ne/render/local_shadows.h`

点光源・スポットライトの影の計画(CPU 側。GPU に依存しない)。描くのは ne.local_shadows(features/local_shadows.cpp)。

重くしないための3つ:

1. 選ぶ: 影を落とすマーク(cast_shadows)のある光から、カメラの視錐台に範囲が入るものを、画面の上の大きさの順に max_lights 個まで。選ばれなかった光は影なしで照らす。
2. 1 枚のアトラス: 面ごとに 2 の累乗の区画を、四分木(バディ)で貸し出す。区画の大きさは画面の上の大きさで決める(遠い光ほど小さい)。点光源は 6 面(キューブ)、スポットは 1 面(半角が 60 度を超えれば 6 面)。
3. 使い回す: 区画の中身は残し、描き直すのは「光が動いた・区画が変わった・面の視錐台の中で影を落とす物が変わった」ときだけ(gpu_scene::changes())。static_cache なら静的な物(instance_flag_static)だけの深度を別のアトラスに残し、動く物が変わっただけなら、それをコピーしてから動く物だけを描く。カメラの視錐台と重ならない面は描かない。1 フレームに描き直す面は max_updates まで(残りは次のフレーム。まだ一度も描いていない面は影なし)。

### `ne::render::local_shadow_settings`(構造体)

```cpp
struct local_shadow_settings
```

点光源・スポットライトの影の設定(アトラスの大きさ・数の上限など)

- `u32 atlas_size = 4096` — アトラスの一辺(テクセル。2 の累乗)
- `u32 max_resolution = 1024` — 1 面に割り当てる区画の一辺の最大(テクセル。2 の累乗)
- `u32 min_resolution = 64` — 1 面に割り当てる区画の一辺の最小(テクセル。2 の累乗)
- `float resolution_scale = 1.0f` — 画面の上の大きさ(範囲の球の半径 ÷ 画面の高さの半分)が 1 で max_resolution
- `u32 max_lights = 16` — 影を描く光源の数の上限
- `u32 max_updates = 12` — 1 フレームに描き直す面の数の上限
- `bool static_cache = true` — 静的な物だけの深度を別に持つ(動く物だけが変わったときに描き直しを減らす。アトラスがもう 1 枚要る)
- `float normal_offset = 1.5f` — 影を読む位置を法線の向きにずらす量(テクセル単位)
- `i32 depth_bias = -4` — ラスタライザーの深度バイアス(reversed-Z なので負)
- `float slope_scaled_depth_bias = -2.0f` — 傾きに応じた深度のずれ

### `ne::render::shadow_tile`(構造体)

```cpp
struct shadow_tile
```

アトラスの区画(テクセル)

- `u32 x = 0` — 区画の左上の x(テクセル)
- `u32 y = 0` — 区画の左上の y(テクセル)
- `u32 size = 0` — 区画の一辺(テクセル。0 なら区画が無い)
- `explicit operator bool() const noexcept` — 区画がある

### `ne::render::shadow_atlas`(クラス)

```cpp
class shadow_atlas
```

正方形のアトラスを 2 の累乗の区画に分けて貸し出す(四分木のバディ。返した区画は隣と合わせて大きな区画に戻す)

- `void reset( u32 tile_size, u32 min_tile )` — すべて空きにする(size と min_size は 2 の累乗)
- `shadow_tile allocate( u32 tile_size )` — size を min_size〜size() に丸める。空きが無ければ空の区画
- `void release( shadow_tile tile )` — 区画を返す
- `u32 size() const noexcept` — アトラスの一辺(テクセル)
- `u32 min_size() const noexcept` — 区画の一辺の下限(テクセル)
- `u64 free_area() const noexcept` — 空いているテクセルの数

### `ne::render::local_shadow_camera`(構造体)

```cpp
struct local_shadow_camera
```

計画に使うカメラ(ジッターなし)

- `glm::vec3 position = glm::vec3( 0.0f )` — 位置
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ビュー × 射影の行列
- `float projection_y = 1.0f` — 射影の行列の [1][1](画面の高さの半分に対する倍率。画面での大きさを求めるのに使う)

### `ne::render::local_shadow_targets`(構造体)

```cpp
struct local_shadow_targets
```

GPU に渡すアトラスの状態(render_graph::persistent_texture() の valid と writes)

- `bool atlas_valid = false` — アトラスの中身がまだ使える
- `u64 atlas_writes = 0` — アトラスを書いた回数
- `bool cache_valid = false` — 静的な物のアトラスの中身がまだ使える(static_cache のときだけ見る)

### `ne::render::local_shadow_face`(構造体)

```cpp
struct local_shadow_face
```

このフレームに使う面(並びは GPU のバッファの面の並び)

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ワールド → 面のクリップ空間(reversed-Z、遠い面は range)
- `shadow_tile tile` — アトラスの区画
- `float texel_size = 0.0f` — 光から距離 1 の所での、1 テクセルの大きさ
- `bool ready = false` — 中身がある(このフレームに描くものも含む)
- `u32 light = 0` — 光源の番号(gpu_lights() の番号)
- `glm::vec3 light_position = glm::vec3( 0.0f )` — 静的な物の LOD を選ぶ基準の位置(光源の位置。カメラによらない)

### `ne::render::local_shadow_update`(構造体)

```cpp
struct local_shadow_update
```

このフレームに描く面

- `u32 face = 0` — 描く面の番号(faces() の番号)
- `bool static_layer = false` — 静的な物の深度(static_cache)も描き直す

### `ne::render::local_shadow_statistics`(構造体)

```cpp
struct local_shadow_statistics
```

影の計画の計測値

- `u32 candidates = 0` — 影を落とすマークがあり、範囲が視錐台に入る光源の数
- `u32 lights = 0` — 影を描く光源の数(区画を持つもの)
- `u32 faces = 0` — このフレームに使う面の数
- `u32 updates = 0` — このフレームに描く面の数
- `u32 pending = 0` — 描き直したいが max_updates を超えたので次に回した面
- `u32 dropped = 0` — 区画が足りず、影を描けなかった光源の数

### `ne::render::local_shadow_planner`(クラス)

```cpp
class local_shadow_planner final : non_copyable
```

点光源・スポットライトの影の計画(アトラスの区画の割り当てと描き直す面)

- `static constexpr u32 guard_texels = 2` — 面の外側に余分に描く幅(PCF が隣の区画を読まないように)
- `local_shadow_planner()` — 空で作る
- `void plan( const local_lights& lights, const local_shadow_camera& camera, std::span<const gpu_scene::instance_change> changes, const local_shadow_targets& targets, const local_shadow_settings& settings )` — 1 フレームの計画を作る。使うのは lights.gpu_lights()(その番号が、light_entries() と light_clusters の光の番号)
- `std::span<const u32> light_entries() const noexcept` — 光ごとの項目(バッファの shader::local_shadow_lights_offset からの並び): 影が無ければ invalid_index、あれば最初の面の番号(6 面なら shader::local_shadow_cube を立てる)
- `std::span<const local_shadow_face> faces() const noexcept` — このフレームに使う面
- `std::span<const local_shadow_update> updates() const noexcept` — このフレームに描き直す面
- `const local_shadow_statistics& statistics() const noexcept` — 計測値
- `static glm::mat4 face_view_projection( const local_light& light, bool cube, u32 face, u32 resolution, float* texel_size = nullptr )` — 面の行列(テスト・デバッグ表示用)。cube なら face は 0〜5(+X, −X, +Y, −Y, +Z, −Z)
- `static bool uses_cube( const local_light& light ) noexcept` — 光源がキューブ(6 面)の影を使う(点光源)

<a id="ne-render-material_assets-h"></a>

## `ne/render/material_assets.h`

マテリアルのアセット(.nmat。ne/asset/material_file.h)。mesh_renderer::materials がメッシュのマテリアルのスロットごとに指す。

- GUID で要求すると loading の asset<gpu_material> を返し、ワーカーで文字を読み、update() でテクスチャを要求して、全部読み終わってから(失敗したものは無しとして)ready にする
- reload()(asset_loader): 変換し直したもの(エディタでマテリアルを保存した)を読み直す。終わるまで前の値のまま。値を読むのは所有スレッド(描画スレッド。gpu_scene)だけ。gpu_scene は content_hash の変化で描画の表を書き直す
- テクスチャだけが読み直されて番号が変わったときは、sync_textures() が入れ直す

スレッド: load() / reload() はどのスレッドからでもよい。update() は描画スレッド(テクスチャのバインドレス番号を使う)。

### `ne::render::texture_binding`(構造体)

```cpp
struct texture_binding
```

マテリアルが参照するテクスチャの GUID → バインドレス番号(見つからない・失敗したものは無し)

- `guid id` — テクスチャの GUID
- `u32 bindless = rhi::invalid_bindless_index` — バインドレス番号

### `ne::render::gpu_material`(構造体)

```cpp
struct gpu_material
```

GPU に送ったマテリアル(マテリアルのバッファの中の場所)

- `static constexpr std::string_view asset_type = "material"` — アセットの種類の名前
- `guid id` — アセットの GUID
- `asset::material_format::material source = {}` — ファイルの値(テクスチャは GUID で指す)
- `shader::material gpu = {}` — GPU の形(テクスチャはバインドレス番号で指す)
- `u32 group_flags = 0` — 描画グループのフラグのうち、マテリアルから決まるもの(両面・切り抜き)
- `std::vector<texture_asset> textures` — 使うテクスチャ(マテリアルが生きている間は持っておく)
- `u64 content_hash = 0` — 値とテクスチャの中身のハッシュ(読み直すと変わる)
- `u32 texture_changes = 0` — 読んだ後にテクスチャの番号を入れ直した回数(sync_textures()。content_hash は変わらない)

### `ne::render::staged_material`(構造体)

```cpp
struct staged_material
```

読み終わったマテリアル(テクスチャの読み込みを待つ)

- `guid id` — アセットの GUID
- `asset::material_format::material value = {}` — マテリアルの値
- `std::vector<texture_asset> textures` — 参照するテクスチャ
- `bool textures_requested = false` — テクスチャを頼んだ

### `ne::render::material_assets`(クラス)

```cpp
class material_assets final : public asset::asset_loader<gpu_material, staged_material>
```

マテリアルのアセット(テクスチャがそろってから GPU に送る)

- `material_assets( const asset::asset_database& database, job::scheduler& jobs, texture_assets& textures )` — アセットの一覧・ジョブシステム・テクスチャのアセットを受け取って作る
- `void sync_textures()` — テクスチャを読み直して番号が変わっていれば、使っているマテリアルに入れる(revision() も進む)。textures.update() の後、描く前に、update() と同じスレッドから呼ぶ(application が毎フレーム呼ぶ)

### 関数・定数・型の別名・マクロ

- `std::vector<guid> material_textures( const asset::material_format::material& material )` — マテリアルのテクスチャの GUID を集める(重複なし)
- `shader::material gpu_material_of( const asset::material_format::material& material, std::span<const texture_binding> textures ) noexcept` — マテリアルの GPU の形(テクスチャの GUID をバインドレス番号に。見つからないものは無し)
- `u32 material_group_flags( const asset::material_format::material& material ) noexcept` — マテリアルの描き方 → 描画グループのフラグ(shader::draw_group_flag_double_sided / alpha_mask)
- `shader::material default_gpu_material() noexcept` — マテリアルの無いスロット(空でメッシュの既定も無い・読み込みに失敗した)を描くマテリアル: 明るい灰色・金属でない・粗さ 0.5(片面・不透明)
- `using material_asset = asset::asset<gpu_material>` — マテリアルのアセット参照

<a id="ne-render-material_preview-h"></a>

## `ne/render/material_preview.h`

マテリアルの確認(ne.material_preview。エディタのマテリアルのタブ)のビューの入力。

```cpp
render::material_preview preview{ .material = gpu_material_of( value, bindings ), .group_flags = material_group_flags( value ),
                                  .textures = loaded };
view.parameters.set( std::move( preview ) );
```

- 原点の半径 1 の球を描く。カメラはビューのもの(球の外に置く)
- 光は light_direction から(影なし)と環境光(environment_lighting があれば IBL、無ければ render_view::light の半球の色)
- textures は描き終えるまでテクスチャを生かしておくためのもの(material のバインドレス番号のテクスチャを入れる)

### `ne::render::material_preview`(構造体)

```cpp
struct material_preview
```

マテリアルの確認のビューの入力(マテリアルの値とテクスチャ)

- `shader::material material = {}` — 描くマテリアル(GPU の形。gpu_material_of() で作る)
- `u32 group_flags = 0` — material_group_flags()(両面・アルファで抜く)
- `glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) )` — 光が進む向き(ワールド空間)
- `glm::vec3 light_illuminance = glm::vec3( 8.0f )` — 照度(線形 RGB。directional_light の既定と同じ)
- `std::vector<texture_asset> textures` — マテリアルが参照するテクスチャ

<a id="ne-render-mesh_assets-h"></a>

## `ne/render/mesh_assets.h`

メッシュのアセットの読み込み(mesh_assets): ファイルの読み込みはワーカー、GPU への転送は描画スレッドの update()。

### `ne::render::staged_mesh`(構造体)

```cpp
struct staged_mesh
```

読み終わったメッシュのファイル(mesh_assets の最終処理を待つもの)

- `std::vector<std::byte> file` — ファイルの中身
- `u64 file_hash = 0` — ファイルの中身のハッシュ(ワーカーで求める)

### `ne::render::mesh_assets`(クラス)

```cpp
class mesh_assets final : public asset::asset_loader<gpu_mesh, staged_mesh>
```

メッシュのアセット。読み込みの流れは asset/asset_loader.h: GUID で要求すると、すぐに loading 状態の asset<gpu_mesh> を返し、ファイルの読み込みと検証はジョブシステムのワーカーで行う。GPU バッファの作成(copy キューへの転送)は、フレーム境界の update() で、rhi を使うスレッド(描画スレッド)が行う(要求した順。1 回の update() で転送する量の目安は 64 MiB)。

メッシュはマテリアルを持たない(マテリアルのスロットの名前だけ。描くマテリアルは material_assets)。

同じ GUID は1回だけ読み込み、全参照で共有する。参照が無くなったメッシュは update() で解放する(GPU の使用が終わってから、rhi の遅延破棄で解放される)。

スレッド: load() はゲームスレッド、update() は描画スレッド(rhi を使うスレッド)から呼んでよい。両者は内部のロックで排他する(GPU への転送中はロックを持たない)。

- `mesh_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — デバイス・アセットの一覧・ジョブシステムを受け取って作る
- `~mesh_assets()` — 読み込み中のジョブを待ち、残っているメッシュをすべて破棄する

### 関数・定数・型の別名・マクロ

- `using mesh_asset = asset::asset<gpu_mesh>` — メッシュのアセット参照

<a id="ne-render-mesh_preview-h"></a>

## `ne/render/mesh_preview.h`

メッシュの確認(ne.mesh_preview。エディタのメッシュのタブ)のビューの入力。

```cpp
render::mesh_preview preview{ .mesh = meshes.load( id ), .lod = 0, .mode = mesh_preview_mode::normals };
view.parameters.set( std::move( preview ) );
```

- メッシュをメッシュ空間のまま(原点に)描く。カメラはビューのもの。読み込み中・失敗したメッシュは描かない(背景だけ)
- サブメッシュごとに、そのマテリアルのスロットの materials で描く(片面は裏を捨てる。アルファで抜くものは抜く)。空・読み込み中・失敗したもの、shader::mesh_preview_max_materials を超えるスロットは既定の白
- ブレンドシェイプは morph_weights の重みで変える(ターゲットの順。足りなければ既定の重み。shader::mesh_preview_max_morph_targets まで)。スキンはバインドポーズのまま
- 光は light_direction から(影なし)と環境光(material_preview と同じ)

### `ne::render::mesh_preview_mode`(列挙)

```cpp
enum class mesh_preview_mode : u32
```

メッシュの確認の見せ方(マテリアル・法線・UV など)

- `material` — マテリアルで描き、光を当てる
- `normals` — 法線を色で見せる
- `tangents` — 接線を色で見せる
- `uv_checker` — UV を市松模様で見せる
- `submeshes` — サブメッシュごとに色を分ける
- `lods` — LOD ごとに色を分ける
- `bone_weights` — ボーンの重み(selected_joint。無ければ影響するボーンの数)

### `ne::render::mesh_preview`(構造体)

```cpp
struct mesh_preview
```

メッシュの確認のビューの入力

- `mesh_asset mesh` — メッシュ
- `std::vector<material_asset> materials` — 描くマテリアル(マテリアルのスロットの順)
- `u32 lod = 0` — 描く LOD(LOD の数を超えれば最後の LOD)
- `mesh_preview_mode mode = mesh_preview_mode::material` — 見せ方
- `i32 selected_joint = -1` — ボーンの重みで見るボーン(スキンのジョイントの番号)。-1 なら無し
- `std::vector<float> morph_weights` — ブレンドシェイプの重み(ターゲットの順)
- `glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) )` — 光が進む向き(ワールド空間)
- `glm::vec3 light_illuminance = glm::vec3( 8.0f )` — 光の照度(線形 RGB)

<a id="ne-render-outline-h"></a>

## `ne/render/outline.h`

選んだ物の輪郭線(描画の機能 ne.outline)で光らせるもの。view.parameters に入れる。線の見た目(太さ・色・濃さ)は機能のパラメータ。エディタは editor::outline_targets()(ne/editor/selection.h)で、選んだエンティティとその子孫のメッシュを集める。

### `ne::render::selection_outline`(構造体)

```cpp
struct selection_outline
```

選んだ物の輪郭線で光らせるインスタンス

- `std::vector<entt::entity> entities` — 常駐描画シーンのインスタンスのエンティティ(無いものは飛ばす)

<a id="ne-render-parameter-h"></a>

## `ne/render/parameter.h`

render_feature のパラメータ(調整できる値)。

機能は parameters() で、自分のメンバー変数を名前・型・範囲と組にして並べる:

```cpp
void parameters( parameter_list& list ) override
{
    list.add( "strength", m_strength, 0.0f, 1.0f );
    list.add( "mode", m_mode, mode_names );   // enum。名前の並びが値 0, 1, ... に対応する
    list.add( "color", m_color, 0.0f, 1.0f );  // 色(線形 RGB。文字列は "r,g,b")
}
```

並べた値は、レンダーパイプラインの定義(「<フェーズ> <id> <種類> 名前=値 ...」)、render_pipeline::set_parameter()、エディタのパイプラインの編集から、文字列か数値で読み書きされる。parameter はメンバー変数を直接指すので、機能より長く持たない。値を書き換えてよいのは描画スレッド(build() を呼ぶスレッド)だけ。

### `ne::render::parameter_type`(列挙)

```cpp
enum class parameter_type : u8
```

パラメータの型

- `boolean` — 真偽値
- `integer` — 整数
- `real` — 実数
- `choice` — 名前の付いた選択肢(enum)
- `color` — 色(線形 RGB。成分ごとに範囲を持つ)

### `ne::render::parameter`(クラス)

```cpp
class parameter final
```

描画の機能のパラメータ 1 つ(調整できる値)

- `std::string_view name() const noexcept` — 名前
- `parameter_type type() const noexcept` — 型
- `double min() const noexcept` — integer / real / color(成分ごと)の範囲(両端を含む)。boolean は 0〜1、choice は 0〜選択肢の数 - 1
- `double max() const noexcept` — 最大
- `std::span<const std::string_view> choices() const noexcept` — 選択肢(無ければ空)
- `double value() const noexcept` — 数値としての読み書き(boolean は 0 / 1、choice は選択肢の番号)。範囲外や整数でない値はエラー。color は数値 1 つでは表せないので value() は 0、set_value() はエラー(color() / set_color() を使う)
- `result<void> set_value( double number )` — 数で書く(範囲を外れればエラー)
- `std::optional<glm::vec3> color() const noexcept` — color の読み書き(color でなければ値なし・エラー。範囲外の成分はエラー)
- `result<void> set_color( const glm::vec3& rgb )` — 色で書く
- `std::string to_text() const` — 文字列としての読み書き("true" / "3" / "0.25" / 選択肢の名前 / "1,0.5,0"(色))
- `result<void> set_text( std::string_view text )` — 文字で書く(選択肢の名前など)

### `ne::render::parameter_list`(クラス)

```cpp
class parameter_list final
```

パラメータの並び(render_feature::parameters() が足す)

- `void add( std::string_view name, bool& value )` — 真偽値のパラメータを足す
- `void add( std::string_view name, i32& value, i32 min, i32 max )` — 整数のパラメータを足す
- `void add( std::string_view name, u32& value, u32 min, u32 max )` — 符号なし整数のパラメータを足す
- `void add( std::string_view name, float& value, float min, float max )` — 実数のパラメータを足す
- `void add( std::string_view name, glm::vec3& value, float min, float max )` — 色のパラメータを足す(成分ごとに min〜max の範囲)
- `template <class E> requires std::is_enum_v<E> void add( std::string_view name, E& value, std::span<const std::string_view> names )` — enum の値は 0 から順に names と対応させる(names は静的な配列にする)
- `parameter* find( std::string_view name ) noexcept` — 名前のパラメータを探す(無ければ nullptr)
- `std::span<parameter> items() noexcept` — パラメータ
- `std::span<const parameter> items() const noexcept` — パラメータ
- `bool empty() const noexcept` — パラメータが無い

<a id="ne-render-particles-h"></a>

## `ne/render/particles.h`

GPU パーティクル。生成・更新・描画を GPU で行い、CPU はエミッターごとの「このフレームに出す数」と設定を渡すだけ。

- app::particle_module がシーンの scene::particle_emitter から particle_frame を作り、ビューの parameters に入れる。
- 状態(パーティクルのプール)は particle_system が持つ(モジュールが 1 つ持ち、どのビューのパイプラインの ne.particles も同じものを使う)。更新は 1 フレーム(particle_frame::frame)に 1 回だけで、最初に描くビューのグラフに足す。描くのはビューごと。
- パーティクルはワールド空間か、エミッターの空間(particle_space::local。エミッターに付いて行く)で動く。
- 深度バッファでの衝突は、最初に描くビューの scene_depth を使う(画面の外・隠れた所では当たらない)。

GPU の形とパスは shaders/interop/particles.h

### `ne::render::particle_curve`(クラステンプレート)

```cpp
template <class T> struct particle_curve
```

寿命の割合(0〜1)のキーの間を線形に補間する値。count は 1〜max_particle_curve_keys(particle_system が times を 0〜1 に収めて昇順に並べ、count を収める)

- `u32 count = 1` — キーの数
- `std::array<float, max_particle_curve_keys> times = {}` — キーの寿命の割合
- `std::array<T, max_particle_curve_keys> values = {}` — キーの値

### `ne::render::particle_settings`(構造体)

```cpp
struct particle_settings
```

エミッターの設定。範囲の外の値は particle_system が整えて使う(min > max なら max = min、カーブ、scattering など)

- `u32 capacity = 1000` — 同時に生きていられるパーティクルの数の上限
- `particle_shape shape = particle_shape::cone` — 出す形
- `float radius = 0.1f` — 出す形の半径(m)
- `float angle = 0.44f` — cone の形の半角(ラジアン)
- `glm::vec3 box_size = glm::vec3( 1.0f )` — ボックスの形の大きさ(m)
- `float speed_min = 1.0f` — 初速の最小(m/s)
- `float speed_max = 2.0f` — 初速の最大(m/s)
- `float lifetime_min = 1.0f` — 寿命の最小(秒)
- `float lifetime_max = 2.0f` — 寿命の最大(秒)
- `glm::vec3 acceleration = glm::vec3( 0.0f )` — 加速度(ワールド、m/s²。重力など)
- `float drag = 0.0f` — 空気の抵抗(1/s。大きいほど早く遅くなる)
- `float noise_strength = 0.0f` — カールノイズによる加速度の強さ(m/s²。0 なら使わない)
- `float noise_frequency = 0.5f` — カールノイズの細かさ(1/m)
- `float noise_scroll = 0.3f` — カールノイズを時間で流す速さ
- `particle_collision collision = particle_collision::none` — 当たり方(なし・深度・平面)
- `float bounce = 0.3f` — 跳ね返りの係数
- `float friction = 0.1f` — 当たったときの摩擦
- `float collision_thickness = 0.5f` — 深度の面の後ろ何 m までを当たりとみなすか(m)
- `particle_space space = particle_space::world` — 動かす空間
- `particle_curve<float> size = { .count = 1, .times = {}, .values = { 0.1f } }` — 大きさ(板の一辺、m)の寿命による変化
- `particle_curve<glm::vec4> color = { .count = 1, .times = {}, .values = { glm::vec4( 1.0f ) } }` — 色(線形 RGBA。明るさの倍率を掛けた値)の寿命による変化
- `float rotation_min = 0.0f` — 出すときの板の角度の最小(ラジアン)
- `float rotation_max = 0.0f` — 初めの回転の最大(ラジアン)
- `float spin_min = 0.0f` — 板の回る速さの最小(ラジアン/秒)
- `float spin_max = 0.0f` — 回転の速さの最大(ラジアン/秒)
- `texture_asset texture` — 板に貼るテクスチャ(空か読めていなければ丸い柔らかい点)
- `u32 flipbook_columns = 1` — フリップブックの列の数(テクスチャを縦横に分けたコマ。1 × 1 ならフリップブックなし)
- `u32 flipbook_rows = 1` — フリップブックの行の数
- `particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life` — フリップブックのコマの進め方
- `float flipbook_fps = 10.0f` — フリップブックのコマの速さ(コマ/秒)
- `bool flipbook_random_start = false` — fps のとき: 始めのコマをパーティクルごとにばらす
- `particle_blend blend = particle_blend::additive` — 混ぜ方(加算かアルファ)
- `float soft_distance = 0.2f` — 後ろの面に近い所を薄くする幅(m)
- `bool lit = false` — 光を受ける(太陽・影・DDGI か環境光)
- `float scattering = 0.0f` — 光を受けるとき: 位相関数の g(−0.9〜0.9。正なら逆光で明るい)
- `float emission = 0.0f` — 光を受けるとき: 光と関係なく出す明るさ(色に掛ける)

### `ne::render::particle_emitter_frame`(構造体)

```cpp
struct particle_emitter_frame
```

1 つのエミッターのこのフレーム

- `u64 id = 0` — フレームをまたいで同じエミッターに同じ値(app はエンティティ)
- `glm::mat4 world = glm::mat4( 1.0f )` — 出す形のローカル → ワールドの行列
- `u32 spawn = 0` — このフレームに出す数
- `particle_settings settings` — 設定

### `ne::render::particle_frame`(構造体)

```cpp
struct particle_frame
```

ビューの parameters に入れる型

- `particle_system* system = nullptr` — パーティクルの仕組み
- `u64 frame = 0` — フレームの番号(同じ値のフレームは 1 回だけ更新する)
- `u64 generation = 0` — シーンの世代(変わったらパーティクルを全部消す。シーンを読み直したとき)
- `float delta_time = 0.0f` — このフレームに進んだシーンの時間(秒。止めている間は 0)
- `float time = 0.0f` — シーンの時計(秒。ノイズを流すのに使う)
- `std::span<const particle_emitter_frame> emitters` — このフレームのエミッター

### `ne::render::particle_pipelines`(構造体)

```cpp
struct particle_pipelines
```

更新のパスのパイプライン(ne.particles が作って渡す。particles_simulate.hlsl)

- `rhi::pipeline_handle begin` — 初期化のパイプライン
- `rhi::pipeline_handle simulate` — 更新のパイプライン
- `rhi::pipeline_handle emit` — 出すパイプライン
- `rhi::pipeline_handle args` — 描画の引数を作るパイプライン

### `ne::render::rg_particles`(構造体)

```cpp
struct rg_particles
```

ビューのグラフに取り込んだ、描くもの。コマンドは加算のものが先、アルファのものが後

- `rg_buffer emitters` — interop の particle_emitter の表
- `rg_buffer particles` — パーティクルのバッファ
- `rg_buffer alive` — 生きているパーティクルの番号のバッファ
- `rg_buffer commands` — 描画のコマンドのバッファ(particle_draw_command の並び)
- `u32 additive = 0` — 先頭から並ぶ、加算のコマンドの数
- `u32 alpha = 0` — 加算に続く、アルファのコマンドの数
- `rg_buffer counters` — particle_counters(並べ替えが生きている数を読む)
- `u32 sort_length = 0` — アルファを並べ替える列の長さ(2 の累乗。0 なら並べ替えない)
- `u32 sort_used = 0` — 並べ替えの列のうち、アルファの区間の合計
- `bool lit = false` — 光を受けるエミッターがある(描画が particle_light を置く)
- `explicit operator bool() const noexcept` — 描くものがある

### `ne::render::particle_statistics`(構造体)

```cpp
struct particle_statistics
```

パーティクルの計測値

- `u32 emitters = 0` — エミッターの数
- `u32 capacity = 0` — エミッターの区画の合計(同時に生きられるパーティクルの数)
- `u32 pool = 0` — プールの大きさ(パーティクルの数)
- `u32 spawned = 0` — このフレームに出そうとした数
- `u32 resets = 0` — このフレームに作り直した区画の数
- `u64 simulated_frame = 0` — 最後に更新したフレーム

### `ne::render::particle_system`(クラス)

```cpp
class particle_system final : non_copyable
```

GPU パーティクルの仕組み(パーティクルのバッファを持ち、更新と描画のパスを足す)

- `explicit particle_system( rhi::device& device )` — デバイスを受け取って作る
- `rg_particles add_passes( render_graph& graph, const particle_frame& frame, const particle_pipelines& pipelines, rg_texture depth )` — frame をまだ更新していなければ更新のパスを graph に足し、描くもの(このフレームの最後に更新した状態)を取り込んで返す。depth はこのビューの scene_depth(衝突。無ければ当たらない)。何も無ければ空
- `const particle_statistics& statistics() const noexcept` — 計測値

### 関数・定数・型の別名・マクロ

- `using particle_shape = scene::particle_shape` — 設定の列挙型は scene の型をそのまま使う(scene/particle_types.h)
- `using particle_blend = scene::particle_blend` — パーティクルの混ぜ方
- `using particle_flipbook_mode = scene::particle_flipbook_mode` — フリップブックのコマの進め方
- `using particle_collision = scene::particle_collision` — パーティクルの当たり方
- `using particle_space = scene::particle_space` — パーティクルを動かす空間

<a id="ne-render-picking-h"></a>

## `ne/render/picking.h`

画面の点に描かれたもの(常駐描画シーンのインスタンス)を GPU で調べる(描画の機能 ne.pick)。

```cpp
// 要求は view.parameters に入れる(アプリは frame_packet::parameters に入れる。editor::selection_picker が入れる)
view.parameters.set( render::picking{ .requests = requests } );
renderer.render( target, pipeline, view, &outputs );
// 数フレーム後(GPU が描き終えてから)の render() で、outputs の pick_hits に結果が足される(アプリは render_result::outputs で読む)
```

- 要求ごとに、その画素だけを 1×1 の描く先にコピーする射影(ジッター無し)で、GBuffer と同じ形(スキン・ブレンドシェイプで変形した後)を描き、一番手前のインスタンスと深度を読み戻す。要求の無いフレームはパスを作らない
- 結果のエンティティは、要求したフレームのスロットからエンティティへの表(クリックのあったフレームだけコピーする)で引く。結果が届くまでに消えたものもあるので、受け取った側で registry.valid() を確認する
- 1 フレームに受け付ける要求は max_pick_requests まで(超えた分は何も当たらなかった結果を返す)

### `ne::render::pick_request`(構造体)

```cpp
struct pick_request
```

ピッキングの要求 1 つ(画面の点)

- `u64 id = 0` — 結果と組にする番号(要求する側が決める)
- `glm::vec2 pixel = glm::vec2( 0.0f )` — 調べる点(出力先の物理ピクセル。左上が原点)

### `ne::render::pick_hit`(構造体)

```cpp
struct pick_hit
```

ピッキングの結果 1 つ(当たったインスタンス)

- `u64 id = 0` — 要求の番号(pick_request::id)
- `entt::entity entity = entt::null` — 当たったエンティティ(何も描かれていなければ null)
- `glm::vec3 position = glm::vec3( 0.0f )` — 当たった点(ワールド。entity があるときだけ)

### `ne::render::picking`(構造体)

```cpp
struct picking
```

view.parameters に入れる型(このフレームの要求)

- `std::vector<pick_request> requests` — 要求

### `ne::render::pick_hits`(構造体)

```cpp
struct pick_hits
```

view_outputs に出る型(読み戻せた結果。要求した順)

- `std::vector<pick_hit> hits` — 結果

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 max_pick_requests = 8` — 1 フレームの要求の数の上限
- `glm::mat4 pick_matrix( glm::vec2 pixel, glm::vec2 viewport ) noexcept` — 出力先の点 pixel だけを [-1, 1] の 1 画素に移す行列(view_projection の前に掛ける。gluPickMatrix と同じ)

<a id="ne-render-render_feature-h"></a>

## `ne/render/render_feature.h`

render_feature: 描画の機能の単位(GBuffer、ライティング、SSAO、ポストエフェクトなど)。組み込みの機能もユーザーの機能も、同じこのインターフェースで作る。

- フレームをまたぐ状態(パイプライン、設定値など)を持つ。
- 毎フレーム build() で、レンダーグラフにパスを追加する。他の機能とのリソースの受け渡しはブラックボードのスロット(ne/render/slots.h)だけで行う。
- 調整できる値は parameters() で並べる(ne/render/parameter.h)。
- render_pipeline に「フェーズ」と「id」を付けて登録する。同じ id の機能を差し替えれば置き換えになる。

### `ne::render::render_phase`(列挙)

```cpp
enum class render_phase : u8
```

挿入位置。build() はフェーズの順(同じフェーズの中は登録順)に呼ばれる

- `prepare` — シーンのデータの転送など(最初に動く)
- `opaque` — 不透明な物を描く(GBuffer か forward)
- `after_opaque` — 影・SSAO など(不透明な物の後)
- `lighting` — ライティング
- `after_lighting` — ライティングの後(空・背景など)
- `transparent` — 半透明
- `post_process` — ポストプロセス
- `output` — トーンマッピング、scene_color → final_output の出力変換
- `after_output` — UI など(出力の変換の後)
- `compose` — HDR10 のとき: シーンと UI を合わせて final_output に符号化する(SDR では何もしない)

### `ne::render::render_phase_set`(クラス)

```cpp
class render_phase_set
```

フェーズの集合(機能の種類が置けるフェーズ。feature_type::phases)

- `constexpr render_phase_set() noexcept = default` — 空の組を作る(フェーズを含まない)
- `constexpr render_phase_set( std::initializer_list<render_phase> phases ) noexcept` — フェーズを並べて作る
- `static constexpr render_phase_set all() noexcept` — すべてのフェーズ
- `constexpr bool contains( render_phase phase ) const noexcept` — フェーズを含む
- `constexpr bool empty() const noexcept` — 空
- `constexpr u16 bits() const noexcept` — フェーズのビット

### `ne::render::render_camera`(構造体)

```cpp
struct render_camera
```

カメラ。射影は ne::math::perspective_reversed_z(reversed-Z、遠方無限)を前提にする projection / view_projection はジッター(サブピクセルのずらし)を含む。ラスタライズとその深度から位置を戻す処理に使う。ジッターを含まない行列(unjittered_*)は、モーションベクトル、履歴の読み戻し、シャドウのカスケードなど、フレームごとに揺れてほしくない処理に使う

- `glm::mat4 view = glm::mat4( 1.0f )` — ビュー行列
- `glm::mat4 projection = glm::mat4( 1.0f )` — 射影行列(ジッターあり)
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ビュー × 射影(ジッターあり)
- `glm::mat4 unjittered_projection = glm::mat4( 1.0f )` — ジッターなしの射影行列
- `glm::mat4 unjittered_view_projection = glm::mat4( 1.0f )` — ジッターなしのビュー × 射影
- `glm::vec3 position = glm::vec3( 0.0f )` — カメラの位置
- `glm::vec2 jitter = glm::vec2( 0.0f )` — ジッター(ピクセル単位。右・下が正。-0.5〜0.5)
- `static render_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix ) noexcept` — view と projection から残りを求める(ジッターなし)
- `void set_jitter( const glm::vec2& pixels, u32 width, u32 height ) noexcept` — 画面を pixels だけずらす(width × height の出力のピクセル単位)。projection と view_projection だけが変わる
- `glm::vec3 forward() const noexcept` — 視線の向き(ワールド空間。ビュー空間の -Z)
- `float near_plane() const noexcept` — 近い面の距離(射影の z = near。距離 = near ÷ 深度)
- `float vertical_fov() const noexcept` — 縦の画角(ラジアン。射影の行列から求める)

### `ne::render::directional_light`(構造体)

```cpp
struct directional_light
```

平行光源と、一定の環境光(既定のライティングが使う)

- `glm::vec3 direction = glm::normalize( glm::vec3( -0.4f, -1.0f, -0.6f ) )` — 光が進む向き(ワールド空間)
- `glm::vec3 illuminance = glm::vec3( 8.0f )` — 照度(線形 RGB)
- `glm::vec3 sky_ambient = glm::vec3( 0.30f, 0.34f, 0.40f )` — 上(空)からの環境光(放射輝度、線形 RGB)
- `glm::vec3 ground_ambient = glm::vec3( 0.10f, 0.09f, 0.08f )` — 下(地面)からの環境光(放射輝度、線形 RGB)

### `ne::render::output_mode`(列挙)

```cpp
enum class output_mode : u8
```

出力の形式(renderer::render() がスワップチェーンから決める)

- `sdr` — sRGB。トーンマッピングの後は 0〜1。UI は final_output に重ねる
- `hdr10` — PQ、Rec.2020(R10G10B10A2)。トーンマッピングの後は「1 = 紙の白」で peak / paper_white まで。UI は ui_overlay に描き、compose のフェーズで合わせる

### `ne::render::output_settings`(構造体)

```cpp
struct output_settings
```

HDR10 で出すときの明るさ(nit)。0 ならモニターの値(renderer::render() が埋める)。SDR では使わない

- `float paper_white = 0.0f` — シーンの白(トーンマッピングの 1)。0 なら Windows の「SDR コンテンツの明るさ」
- `float ui_white = 0.0f` — UI の白(UI の色 #fff)。0 なら paper_white と同じ
- `float peak = 0.0f` — 一番明るい所。0 ならモニターの最大(分からなければ 1000)
- `output_mode mode = output_mode::sdr` — renderer::render() が決める

### `ne::render::lod_settings`(構造体)

```cpp
struct lod_settings
```

LOD の選び方(GPU のカリングがインスタンスごとに LOD を選ぶ。ne/render/indirect_renderer.h の lod_selection)

- `float pixel_error = 1.0f` — 画面上で許す形の差(物理ピクセル)。大きいほど粗い LOD を使う
- `i32 forced = -1` — 0 以上ならすべてこの LOD に固定する(デバッグ。LOD の数 - 1 で抑える)
- `u32 shadow_offset = 1` — 影のパスは、メインのカメラで選んだ LOD にこれを足す(影は粗くてよい)
- `float fade_time = 0.25f` — LOD を切り替えるとき、この秒数だけ前の LOD とディザで混ぜる(0 ならすぐ切り替える。影は混ぜない)
- `bool keep_state = true` — 選んだ LOD とフェードの進み具合を常駐描画シーンに残す。同じシーンを複数のビューで描くときは、1 つのビュー以外を false にする(残すのは 1 組だけなので。false のビューは自分のカメラで LOD を選び、フェードしない)

### `ne::render::view_parameters`(クラス)

```cpp
class view_parameters
```

機能ごとのパラメータ(型で引く)。機能はパラメータの型をヘッダーに置き、build() で view.parameters.get<型>() で読む(入れていなければ既定の値)。ビューを作る側が set() で入れる。機能を足しても render_view の型は変わらない

```cpp
view.parameters.set( render::lod_settings{ .pixel_error = 2.0f } );
const render::lod_settings& lod = view.parameters.get<render::lod_settings>();
```

- `template<class T> void set( T value )` — 型 T のパラメータを入れる
- `template<class T> void share( std::shared_ptr<const T> value )` — 作ってある値をコピーせずに入れる(毎フレーム同じ大きな値を渡す側。変わったときだけ作り直す)
- `template<class T> const T* find() const noexcept` — 型 T のパラメータ(無ければ nullptr)
- `template<class T> const T& get() const noexcept` — 型 T のパラメータ(無ければ止める)
- `std::size_t size() const noexcept` — パラメータの数

### `ne::render::still_view`(構造体)

```cpp
struct still_view
```

ビューの parameters に入れるマーク: 1 枚だけ描くビュー(環境マップの撮影など)。時間方向にためる機能(ne.taa)はジッターも履歴も使わず、temporal_accumulation も立てない(ほかの機能はためない前提の品質で描く)

### `ne::render::view_outputs`(クラス)

```cpp
class view_outputs
```

機能が出す結果(型で引く。view_parameters の出力の側)。ビューを描く側が renderer::render() に渡し、描いた後に読む。機能は結果の型をヘッダーに置き、publish() で outputs.get<型>() に書き足す。読んだ側が clear() する

```cpp
renderer.render( target, pipeline, view, &outputs );
if( render::pick_hits* hits = outputs.find<render::pick_hits>() ) { ... }
outputs.clear();
```

- `template<class T> T& get()` — T の結果(無ければ既定の値で作る)
- `template<class T> T* find() noexcept` — 型 T の結果(無ければ nullptr)
- `template<class T> const T* find() const noexcept` — 型 T の結果(無ければ nullptr)
- `void clear() noexcept` — 空にする
- `bool empty() const noexcept` — 結果が無い

### `ne::render::scene_source`(構造体)

```cpp
struct scene_source
```

描くシーン(常駐描画シーンと、GPU 駆動描画)。render_view::parameters に入れる。入れなければ、シーンを描く機能(ne.scene_upload、ne.gbuffer、ne.directional_shadows)は何もしない

- `gpu_scene* scene = nullptr` — 描く常駐描画シーン
- `indirect_renderer* indirect = nullptr` — GPU 駆動描画(カリングと間接描画)。無ければ影とカリングなし
- `u32 lod_slot = 0` — LOD の状態の枠(ビューごと。gpu_scene::lod_slot_for())
- `bool deform = true` — 変形(スキニングとブレンドシェイプ)をこのビューで計算する。1 フレームに複数のビューを描くときは最初のビューだけ true にし、後のビューはその結果を読む(app::run() の描画ループが決める)

### `ne::render::render_view`(構造体)

```cpp
struct render_view
```

1 つのビューを描くのに必要なもの(フレームごとのスナップショット)。どの機能も使う共通のものだけを持ち、機能ごとのもの(シーン・UI・LOD・HDR の明るさなど)は parameters に入れる

- `render_camera camera` — カメラ
- `directional_light light` — 平行光源
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — 何も描かれていない所の色(線形 RGBA)
- `float time = 0.0f` — シーンの時刻(秒。時間で動く表現に使う)
- `float delta_time = 0.0f` — 前のフレームからの時間(秒。自動露出の順応などに使う)
- `view_parameters parameters` — 機能ごとのパラメータ: scene_source(描くシーン)、output_settings(HDR10 の明るさ。mode と 0 の値は renderer::render() が決めて入れ直す)、lod_settings(LOD の選び方)、ui::ui_overlay・ui::world_ui_panels(ne.ui。ne/ui/render_feature.h)など
- `u32 width = 0` — renderer::render() が設定する 出力先の大きさ
- `u32 height = 0` — 描く高さ(ピクセル)
- `render_camera previous_camera` — 前のフレームのカメラ(最初と reset_history() の後は camera と同じ)
- `bool history_reset = false` — 最初のフレームと reset_history() の後: 前のフレームの結果を使わない
- `u64 frame_index = 0` — このビューで描いたフレームの数(初めは 0)
- `bool temporal_accumulation = false` — prepare_view() で機能が設定する 前のフレームと混ぜる機能(TAA)がある。ノイズをフレームごとに変えてよい

### `ne::render::graphics_shaders`(構造体)

```cpp
struct graphics_shaders
```

頂点シェーダーとピクセルシェーダーの組。パイプラインを作り直す機能(出力の形式ごと、深度バイアスの変更など)が持ち続ける

- `std::vector<std::byte> vertex` — 頂点シェーダー(DXIL)
- `std::vector<std::byte> pixel` — ピクセルシェーダー(DXIL。空なら深度だけを書く)
- `result<rhi::unique_pipeline> create_pipeline( rhi::device& device, rhi::graphics_pipeline_desc desc ) const` — desc のシェーダーをこの組にしてパイプラインを作る(desc にはシェーダー以外を書く)

### `ne::render::feature_context`(構造体)

```cpp
struct feature_context
```

機能を作るときに渡すもの

- `rhi::device& device` — GPU デバイス
- `std::filesystem::path shader_directory` — コンパイル済みのシェーダーのフォルダ(普通は <実行ファイルのフォルダ>/shaders)
- `job::scheduler* jobs = nullptr` — 重い CPU の処理を裏で進めるとき(無ければ機能がその場で処理する)
- `std::shared_ptr<shared_resources> shared = std::make_shared<shared_resources>()` — 機能どうしで共有するリソースの置き場。同じものを渡したパイプラインの機能が 1 つを使う(runtime は 1 つを全部のパイプラインに渡す。省くとこの context とそのコピーの間だけで共有する)
- `result<std::vector<std::byte>> load_shader( std::string_view name ) const` — <shader_directory>/<name>.cso を読む(name の例: "ne.lighting.cs")
- `result<graphics_shaders> load_graphics_shaders( std::string_view vertex, std::string_view pixel = {} ) const` — 頂点シェーダーとピクセルシェーダーを読む。pixel を省くと頂点シェーダーだけ
- `result<rhi::unique_pipeline> create_compute_pipeline( std::string_view shader_name ) const` — compute シェーダー1つのパイプライン。デバッグ名はシェーダーの名前
- `result<rhi::unique_pipeline> create_graphics_pipeline( std::string_view vertex, std::string_view pixel, const rhi::graphics_pipeline_desc& desc ) const`

  グラフィックスのパイプライン。シェーダーは名前で指定し、desc にはそれ以外を書く

  ```cpp
  context.create_graphics_pipeline( "ne.gbuffer.vs", "ne.gbuffer.ps", { .render_target_formats = { ... }, ... } )
  ```

- `result<shared_texture> brdf_lut() const` — スペキュラの環境光の BRDF の表(shared の 1 つを使う。最初に要ったときに読む)

### `ne::render::render_feature`(クラス)

```cpp
class render_feature
```

描画の機能の基底。build() でレンダーグラフにパスを足す

- `virtual void prepare_view( render_view& )` — 毎フレーム、すべての機能の build() の前に呼ばれる。ビューを変えてよい(TAA がカメラにジッターを入れるなど)。変えたビューが、すべての機能の build() に渡る
- `virtual void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) = 0` — 毎フレーム呼ばれる。グラフにパスを追加し、ブラックボードのスロットを読み書きする。device::begin_frame() の後に呼ばれる(このフレーム番号を前に使ったフレームの GPU は終わっている)ので、フレームごとに持つ upload ヒープの領域(frame_number() % frames_in_flight)にここで書いてよい
- `virtual void build_depth( render_graph&, rg_blackboard&, const render_view& )` — デプスプリパス: opaque のフェーズの機能だけ、毎フレーム、opaque のどの機能の build() よりも前に(登録順に)呼ばれる。深度だけを scene_depth に描き足す(ne.gbuffer が作る)。build() では、深度が等しいピクセルだけを GBuffer に描く(先に描く物も後に描く物も、隠れたピクセルをシェーディングしない)。プリパスを持たない機能は build() で深度も書く
- `virtual void publish( view_outputs& )` — すべての機能の build() の後に呼ばれる(renderer::render() に view_outputs を渡したときだけ)。結果を outputs に書き足す
- `virtual void publish_frame( view_outputs& )` — フレームの終わりに 1 回呼ばれる(どのビューを描いたかによらない。app::render_result::frame_outputs)。頼んだビューより後のフレームに終わる仕事(読み戻しなど)の結果を書き足す
- `virtual bool waiting() const` — 終わっていない仕事(読み戻しなど)がある。描くものが無くても、描画スレッドはフレームを回す(publish_frame() に届くまで)
- `virtual void parameters( parameter_list& )` — 調整できる値を並べる(既定では無し)。書き換えた値は次の build() から使われる
- `virtual void parameters_changed()` — render_pipeline::set_parameter() で値を書き換えた後に呼ばれる(作るときの定義の値も)。値から作るもの(見本の数ごとのパイプラインなど)はここで作り直す。build() は描くだけにする(描画スレッド。前のフレームの GPU が使っているパイプラインを放してよい: rhi が GPU の終わりまで待って消す)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 render_phase_count = 10` — フェーズの数
- `std::string_view to_string( render_phase phase ) noexcept` — フェーズの名前
- `std::optional<render_phase> parse_render_phase( std::string_view text ) noexcept` — 名前のフェーズ(無ければ nullopt)

<a id="ne-render-render_graph-h"></a>

## `ne/render/render_graph.h`

レンダーグラフ。1 フレームの描画を「パス」と「リソース」の宣言として組み立て、不要なパスの除去、一時リソースの確保、バリアの挿入、レンダーパスの開始と終了を自動で行う。

使い方(毎フレーム):

```cpp
graph.reset();
rg_texture color = ...;
struct pass_data { rg_texture color; };
graph.add_pass<pass_data>( "forward", queue_type::graphics,
    [ & ]( rg_builder& builder, pass_data& data ) {            // 宣言(その場で呼ばれる)
        data.color = builder.create_texture( "scene_color", { width, height, rhi::format::r16g16b16a16_float } );
        builder.color_target( data.color, rhi::load_op::clear );
        builder.depth_target( depth, { .load = rhi::load_op::clear } );
    },
    [ = ]( const pass_data& data, rg_context& context ) {     // 記録(execute() のときに呼ばれる)
        context.commands().set_pipeline( pipeline );
        ...
    } );
if( graph.compile() ) graph.execute( commands );
```

ルール:

- setup はその場で1回呼ばれる。execute のラムダと pass_data はフレームのアリーナに置かれ、reset() で破棄される。execute のラムダは、スタック上の変数を参照でキャプチャしてはならない(値か、フレームより長生きするものへのポインタ)。
- 一時リソース(create_texture / create_buffer)の最初のアクセスは書き込みにする(内容は未定義のため)。色・深度のターゲットなら load_op::clear か discard にする。
- 1 つのパスの中で、同じリソースに書き込みと別の種類のアクセスを混ぜない。
- 書き込んだものがインポートしたリソースでも、残るパスが読むリソースでもないパスは除去される(side_effect() で除去を止められる)。

実装の範囲:

- パスは宣言の順に記録する(並べ替えない)。async_compute のパスは compute キューに記録し、キューをまたぐ依存があるところだけ送信して GPU 上で待つ。その間に graphics キューが進められるパスが無ければ、async_compute のパスも graphics キューで動かす(並ばないのに、キューの受け渡しの時間だけがかかるため)。
- 一時リソースはプールから確保し、寿命が重ならないものは実体を使い回すか、同じ GPU メモリに重ねて置く(エイリアシング)。
- バリアは従来の ResourceBarrier。同じキューで連続する読み取りはまとめて1回の遷移にする。
- パスごとの GPU 時間を計る(pass_timings())。

### `ne::render::queue_type`(列挙)

```cpp
enum class queue_type : u8
```

パスを動かすキュー

- `graphics` — graphics キューで順に動かす(描画も compute のディスパッチもできる)
- `async_compute` — compute キューで、graphics キューのパスと並んで動かす(描画のターゲットは使えない)。並んで進められる graphics のパスが無いときと、set_async_compute( false ) のときは、graphics キューで順に動かす

### `ne::render::rg_access`(列挙)

```cpp
enum class rg_access : u8
```

パスがリソースをどう使うか

- `shader_read` — 読み取り SRV(全シェーダーステージ)
- `indirect_argument` — 間接描画の引数
- `index_buffer` — インデックスバッファ
- `copy_source` — コピー元
- `depth_read` — 深度のターゲットとして読むだけ(depth_read の状態)
- `acceleration_structure_read` — 加速構造をレイで読む(RayQuery)か、TLAS の作成で BLAS として読む
- `resolve_source` — MSAA のテクスチャを resolve() で読む(テクスチャだけ)
- `render_target` — 書き込み
- `depth_write` — 深度の書き込み
- `unordered_access` — UAV として読み書きする
- `copy_dest` — コピー先
- `acceleration_structure_build` — 加速構造を作る(build_blas / build_tlas の書き先)
- `resolve_dest` — resolve() の書き先(見本の数 1 のテクスチャだけ)

### `ne::render::rg_texture`(構造体)

```cpp
struct rg_texture
```

レンダーグラフのテクスチャ

- `static constexpr u32 invalid = 0xFFFFFFFFu` — 無効な番号
- `u32 index = invalid` — グラフの中の番号
- `explicit operator bool() const noexcept` — 有効(グラフの中のテクスチャを指す)

### `ne::render::rg_buffer`(構造体)

```cpp
struct rg_buffer
```

レンダーグラフのバッファ

- `static constexpr u32 invalid = 0xFFFFFFFFu` — 無効な番号
- `u32 index = invalid` — グラフの中の番号
- `explicit operator bool() const noexcept` — 有効(グラフの中のバッファを指す)

### `ne::render::rg_acceleration_structure`(構造体)

```cpp
struct rg_acceleration_structure
```

加速構造(取り込むだけ。実体は所有者が持ち続ける)。状態の遷移は無く、作った後に読む・作り直すときに UAV バリアを入れる

- `static constexpr u32 invalid = 0xFFFFFFFFu` — 無効な番号
- `u32 index = invalid` — グラフの中の番号
- `explicit operator bool() const noexcept` — 有効(グラフの中の加速構造を指す)

### `ne::render::rg_texture_desc`(構造体)

```cpp
struct rg_texture_desc
```

一時テクスチャの作り方

- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `rhi::format format = rhi::format::unknown` — 形式
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — 消す色(レンダーターゲットのクリアを速くする値)
- `float clear_depth = 0.0f` — 消す深度
- `u32 array_size = 1` — 配列の要素の数(2 以上でテクスチャ配列。深度だけ)
- `u32 mip_levels = 1` — 2 以上は mip 付き(UAV で書く色のテクスチャのみ。パスは全 mip をまとめて読み書きする)
- `u32 sample_count = 1` — 1 ピクセルの見本の数(MSAA。1 / 2 / 4 / 8)。2 以上は描く先(color_target / depth_target)・resolve_source・shader_read に使える(UAV やコピーには使えない)。平均でよければ add_resolve_pass()(resolve_source と見本の数 1 の resolve_dest)、見本ごとに読むなら shader_read して、シェーダーで Texture2DMS g_ms_textures[ rg_context::bindless() ] を Load する

### `ne::render::rg_color_target`(構造体)

```cpp
struct rg_color_target
```

色のターゲットの使い方(rg_builder::color_target())

- `rhi::load_op load = rhi::load_op::load` — 始めるときの中身の扱い
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — 消す色
- `bool raw_view = false` — sRGB の変換をしないビューで書く(バックバッファのみ。rhi::color_attachment::raw_view)

### `ne::render::rg_depth_target`(構造体)

```cpp
struct rg_depth_target
```

深度のターゲットの使い方(rg_builder::depth_target())

- `rhi::load_op load = rhi::load_op::load` — 始めるときの中身の扱い
- `float clear_depth = 0.0f` — 深度を消す値(reversed-Z なので、遠くを表す 0 が普通)
- `bool read_only = false` — depth_read にする(同じパスで SRV として読むこともできる。load_op::load のみ)
- `u32 array_slice = 0` — テクスチャ配列なら、描くスライス(load_op もそのスライスだけ)

### `ne::render::rg_buffer_desc`(構造体)

```cpp
struct rg_buffer_desc
```

一時バッファの作り方

- `u64 size = 0` — バッファの大きさ(バイト。4 の倍数)

### `ne::render::rg_resource_pool`(クラス)

```cpp
class rg_resource_pool final : non_copyable
```

一時リソースの実体のプール。フレームをまたいで使い回し、しばらく使われなかったものは解放する。render_graph より長く生かす

- `explicit rg_resource_pool( rhi::device& device )` — デバイスを受け取って作る
- `void set_max_idle_frames( u32 frames ) noexcept` — 使わなければ解放するまでのフレームの数を変える
- `u32 texture_count() const noexcept` — 今あるテクスチャの数

### `ne::render::rg_context`(クラス)

```cpp
class rg_context final : non_copyable
```

execute のラムダに渡すもの

- `rhi::command_context& commands() noexcept` — コマンドの記録
- `rhi::device& device() noexcept` — GPU デバイス
- `const rg_texture_desc& desc( rg_texture graph_texture ) const` — テクスチャの作り方
- `const rg_buffer_desc& desc( rg_buffer graph_buffer ) const` — バッファの作り方
- `rhi::texture_handle texture( rg_texture graph_texture ) const noexcept` — 実体(バックバッファは無効なハンドル)
- `rhi::buffer_handle buffer( rg_buffer graph_buffer ) const noexcept` — バッファの実体
- `rhi::acceleration_structure_handle acceleration_structure( rg_acceleration_structure structure ) const noexcept` — 加速構造の実体
- `u32 bindless( rg_texture graph_texture ) const noexcept` — バインドレス番号(Texture2D g_textures[] / ByteAddressBuffer g_buffers[] /RaytracingAccelerationStructure g_acceleration_structures[]。加速構造は TLAS だけ)。バックバッファも読める(sRGB の変換をしないので、sRGB の値がそのまま読める)
- `u32 bindless( rg_buffer graph_buffer ) const noexcept` — バッファのバインドレス番号
- `u32 bindless( rg_acceleration_structure structure ) const noexcept` — 加速構造のバインドレス番号
- `rhi::unordered_access_view uav( rg_texture graph_texture, u32 mip = 0 ) const noexcept` — set_unordered_access() に渡す形
- `rhi::unordered_access_view uav( rg_buffer graph_buffer ) const noexcept` — バッファの UAV

### `ne::render::rg_builder`(クラス)

```cpp
class rg_builder final : non_copyable
```

setup のラムダに渡すもの。このパスが使うリソースを宣言する

- `rg_texture create_texture( std::string_view name, const rg_texture_desc& texture_desc )` — 一時テクスチャを作る
- `rg_buffer create_buffer( std::string_view name, const rg_buffer_desc& buffer_desc )` — 一時バッファを作る
- `rg_texture read( rg_texture texture, rg_access access = rg_access::shader_read )` — テクスチャを読む
- `rg_texture write( rg_texture texture, rg_access access = rg_access::unordered_access )` — テクスチャに書く
- `rg_buffer read( rg_buffer buffer, rg_access access = rg_access::shader_read )` — バッファを読む
- `rg_buffer write( rg_buffer buffer, rg_access access = rg_access::unordered_access )` — バッファに書く
- `rg_acceleration_structure read( rg_acceleration_structure structure )` — 加速構造: read は acceleration_structure_read、write は acceleration_structure_build。作る入力(頂点・インデックス・インスタンスの並び)はバッファの shader_read、作業用は unordered_access
- `rg_acceleration_structure write( rg_acceleration_structure structure )` — 加速構造を作る(書く)
- `void color_target( rg_texture texture, rhi::load_op load = rhi::load_op::load, const std::array<float, 4>& clear_color = { 0.0f, 0.0f, 0.0f, 0.0f } )` — 色のターゲット(呼んだ順に SV_Target0, 1, ...)。render_target への書き込みとして扱う
- `void color_target( rg_texture texture, const rg_color_target& target )` — 色のターゲットにする
- `void depth_target( rg_texture texture, const rg_depth_target& target = {} )` — 深度のターゲット(rg_depth_target で読み込み方、読み取り専用、テクスチャ配列のスライスを指定する)
- `void side_effect() noexcept` — 出力が使われなくても除去しない
- `const rg_texture_desc& desc( rg_texture texture ) const` — テクスチャの作り方
- `const rg_buffer_desc& desc( rg_buffer buffer ) const` — バッファの作り方

### `ne::render::rg_statistics`(構造体)

```cpp
struct rg_statistics
```

グラフの計測値

- `u32 passes = 0` — パスの数
- `u32 culled_passes = 0` — 除去したパスの数
- `u32 transient_textures = 0` — 一時テクスチャの数
- `u32 transient_buffers = 0` — 一時バッファの数
- `u32 barriers = 0` — バリアの数
- `u32 queue_waits = 0` — キューの間の待ちの数
- `u32 async_passes = 0` — compute キューで動かしたパスの数
- `u32 aliasing_barriers = 0` — エイリアシングのバリアの数
- `u64 aliased_memory = 0` — エイリアシングで重ねて置いた一時リソースのメモリ(バイト)
- `u64 unaliased_memory = 0` — 同じリソースを、エイリアシングせずに置いた場合のメモリ(バイト)
- `bool reused_plan = false` — compile() が前のフレームの結果を使い回した(set_plan_cache())

### `ne::render::rg_texture_history`(構造体)

```cpp
struct rg_texture_history
```

フレームをまたいで中身を残すテクスチャ(render_graph::history_texture())。2 枚を交互に使う

- `rg_texture previous` — 前のフレームに current として書いたもの(読むだけ)
- `rg_texture current` — このフレームに書くもの(次のフレームの previous)
- `bool valid = false` — previous に前のフレームの中身がある

### `ne::render::rg_persistent_texture`(構造体)

```cpp
struct rg_persistent_texture
```

フレームをまたいで中身を残すテクスチャ1枚(render_graph::persistent_texture())。一部だけを書き直して使い続ける

- `rg_texture texture` — テクスチャ
- `bool valid = false` — 前のフレームまでの中身がある(false なら中身は未定義)
- `u64 writes = 0` — 中身が残ったフレームの数(書いたパスが実際に動くと 1 増える。書いたはずのフレームが compile の失敗などで捨てられたことを、次のフレームに見分ける)

### `ne::render::rg_persistent_content`(クラス)

```cpp
class rg_persistent_content
```

persistent_texture() の中身を、自分が書いたものとして持ち続けているか(フレームをまたいで使い回す表・影のマップ)。書くパスを足したフレームに wrote() を呼ぶ。holds() は、そのパスが実際に動き(writes が 1 増えた)、その後に作り直し・invalidate_history() で捨てられていなければ true(compile() の失敗などで書くはずのフレームが失われたら false)

- `bool holds( const rg_persistent_texture& texture ) const noexcept` — 中身を持ち続けている
- `void wrote( const rg_persistent_texture& texture ) noexcept` — 書いたことを覚える

### `ne::render::rg_persistent_buffer`(構造体)

```cpp
struct rg_persistent_buffer
```

フレームをまたいで中身を残すバッファ(render_graph::persistent_buffer())。1 つを読み書きし続ける

- `rg_buffer buffer` — バッファ
- `bool valid = false` — 前のフレームの中身がある(false なら中身は未定義)

### `ne::render::rg_pass_timing`(構造体)

```cpp
struct rg_pass_timing
```

パスの GPU 時間(render_graph::pass_timings())

- `std::string name` — パスの名前
- `std::string scope` — パスを足した機能の id
- `queue_type queue = queue_type::graphics` — パスが実際に動いたキュー
- `float milliseconds = 0.0f` — パスの GPU 時間(ミリ秒。パスの前のバリアを含む)
- `float start_ms = 0.0f` — GPU 上で動き始めた時刻(ミリ秒。このグラフの最初に動いたパスが 0)。キューをまたいで比べられる(compute の並走が分かる)

### `ne::render::rg_resource_info`(構造体)

```cpp
struct rg_resource_info
```

組み上がったグラフの説明(render_graph::describe()。エディタがパスとリソースの表を出す)

- `std::string name` — リソースの名前
- `bool imported = false` — 外から取り込んだもの(フレームをまたぐもの・バックバッファなど)
- `bool texture = true` — テクスチャ(false ならバッファか加速構造)

### `ne::render::rg_pass_info`(構造体)

```cpp
struct rg_pass_info
```

パスの説明

- `std::string name` — パスの名前
- `std::string scope` — パスを足した機能の id
- `queue_type queue = queue_type::graphics` — パスが実際に動くキュー(compile() の後に決まる)
- `bool culled = false` — 出力が使われないので除いた
- `std::vector<u32> reads` — rg_description::resources の番号(重ねない)
- `std::vector<u32> writes` — 書くリソースの番号

### `ne::render::rg_description`(構造体)

```cpp
struct rg_description
```

組み上がったグラフの説明

- `std::vector<rg_pass_info> passes` — パス(足した順)
- `std::vector<rg_resource_info> resources` — リソース

### `ne::render::render_graph`(クラス)

```cpp
class render_graph final : non_copyable
```

レンダーグラフ: 1 フレームの描画をパスとリソースの宣言として組み立てる

- `render_graph( rhi::device& rhi_device, rg_resource_pool& pool )` — デバイスと一時リソースのプールを受け取って作る
- `void reset()` — 新しいフレームのグラフを始める(前のフレームの宣言とアリーナを捨てる)
- `rg_texture import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current, rhi::resource_state final_state )` — 外部のリソースを取り込む。current は今の状態、final_state は execute() の最後に戻す状態。同じ実体を2回取り込むと、同じハンドルを返す
- `rg_buffer import_buffer( std::string_view debug_name, rhi::buffer_handle buffer, rhi::resource_state current = rhi::resource_state::common )` — バッファは各フレームの先頭で common に戻るので、通常は current = common
- `rg_texture import_back_buffer( std::string_view debug_name, rhi::swap_chain& target )` — スワップチェーンの現在のバックバッファ(最後に present の状態に戻す)
- `bool is_back_buffer( rg_texture texture ) const noexcept` — texture がバックバッファ(sRGB の変換をしないビュー rg_color_target::raw_view が使える)
- `rg_acceleration_structure import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure )` — 加速構造(ずっと RAYTRACING_ACCELERATION_STRUCTURE の状態なので、状態は渡さない)
- `rg_texture_history history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage = rhi::texture_usage::shader_resource | rhi::texture_usage::unordered_access )` — フレームをまたいで中身を残すリソース。実体はプールが持ち、鍵は「今のスコープ(機能の id)+ name」。GPU の上の状態はグラフが覚える(テクスチャはフレームの終わりに shader_resource、バッファは common に戻る)。valid が false になるのは: 初めて使うとき、desc・usage が変わって作り直したとき、invalidate_history() のフレーム。execute() で書き込みのパスが動いたフレームだけ中身が残る(compile() に失敗したフレームや、書くパスが除去されたフレームは、前の状態のまま)。max_idle_frames のあいだ使われなかったものは捨てる。前の中身を残すので、エイリアシングの対象にはならない。1 フレームに同じ名前で2回は呼べない。同じグラフで1フレームに2つのビューを描くと、同じ実体を使ってしまう(ビューごとには分けない)
- `rg_persistent_texture persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage = rhi::texture_usage::shader_resource | rhi::texture_usage::unordered_access )` — 1 枚を読み書きし続ける(書かなかった部分は前の中身のまま)。usage は描く先(depth_stencil など)も選べる
- `rg_persistent_buffer persistent_buffer( std::string_view debug_name, const rg_buffer_desc& buffer_desc )` — usage は shader_resource | unordered_access
- `void invalidate_history() noexcept` — このフレームは前の中身を使わない(valid を false にする。renderer がカメラを切り替えたとき = view.history_reset に呼ぶ)
- `template <class Data, class Setup, class Execute> const Data& add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn )` — パスを足す(setup はその場で呼び、execute は execute() のときに呼ぶ)
- `rg_texture add_resolve_pass( std::string_view debug_name, rg_texture source )` — MSAA のテクスチャ source の見本を平均して、見本の数 1 の新しいテクスチャ(一時テクスチャの名前 name、パスの名前も name)に書くパス(graphics キュー)を足し、そのテクスチャを返す。大きさと形式は source と同じ
- `const rg_texture_desc& desc( rg_texture texture ) const` — 返す参照はリソースを追加(取り込み・作成)すると無効になるので、続けて使うときは値で受ける
- `const rg_buffer_desc& desc( rg_buffer buffer ) const` — バッファの作り方
- `std::string_view name( rg_texture texture ) const` — テクスチャの名前
- `void set_scope( std::string_view scope_name )` — エラーメッセージの先頭に付ける名前(レンダーパイプラインが機能の id を設定する)
- `std::string_view scope() const noexcept` — 今の名前の前置き(機能の id)
- `void error( std::string_view message )` — 宣言の誤りを記録する(compile() が失敗する)
- `result<void> compile()` — 不要なパスの除去、検証、一時リソースの確保、バリアの計画(宣言が前のフレームと同じなら、前の結果を使う)
- `void execute( rhi::command_context& commands )` — 記録する。compile() が成功した後に1回だけ呼ぶ。commands は graphics のコマンドリスト(begin_frame() のもの)。非同期コンピュートのパスは device の compute キューに記録し、キュー間の同期のために、フレームの途中で送信(device::submit)することがある
- `void set_view_constants( const shader::view_constants& constants )` — このビューの共通の定数(b2。shader::view_constants)。execute() が graphics と compute のリストに 1 回ずつ置く(renderer がビューごとに設定する。設定しなければ置かない)。reset() で消える
- `void set_async_compute( bool enabled ) noexcept` — queue_type::async_compute のパスを、並んで進められるときに compute キューで動かすか(false なら、いつも graphics キューで順に動かす)。次の compile() から反映する
- `void set_aliasing( bool enabled ) noexcept` — 寿命が重ならない一時リソースを、同じ GPU メモリに重ねて置くか(メモリのエイリアシング)。対象は、1 つのキューだけで使い、初期化の要らない(レンダーターゲット・深度なら最初にクリアか discard する)もの
- `void set_plan_cache( bool enabled ) noexcept` — 宣言が前のフレームと同じとき、compile() の結果(パスの除去、状態の遷移、エイリアシングの格納先、一時リソースの実体)を使い回すか(既定は使い回す)。比べるのはパスの並びとキュー、アクセス、一時リソースの定義、グラフの設定。プールの実体が増えたり捨てられたりしたフレームは作り直す。false にすると毎フレーム作り直す
- `void set_pass_timing( bool enabled ) noexcept` — パスごとの GPU 時間を計るか(既定は計る)。次の execute() から反映する
- `std::span<const rg_pass_timing> pass_timings() const noexcept` — GPU の完了を待ち終えた最新のフレーム(rhi::frames_in_flight フレーム前)の、パスごとの GPU 時間。記録した順に並ぶ。キューの違うパスは並んで動くので、合計はフレームの時間と一致しない。execute() で更新される
- `const rg_statistics& statistics() const noexcept` — 計測値
- `rg_description describe() const` — 今のフレームのパスとリソース(次の reset() まで。キューと除いたかは compile() の後に決まる)
- `frame_arena& arena() noexcept` — フレームの間だけ生きるメモリ(reset() で捨てる)
- `std::string_view numbered_name( std::string_view prefix, u32 number )` — 「prefix + 番号」の名前(arena に書く。毎フレーム作るパス・リソースの名前を、ヒープを使わずに作る)
- `rhi::device& device() noexcept` — GPU デバイス

### 関数・定数・型の別名・マクロ

- `constexpr bool is_write( rg_access access ) noexcept` — 書き込みのアクセス
- `float frame_span_ms( std::span<const rg_pass_timing> timings ) noexcept` — 1 フレームのトータルの GPU 時間(最初のパスの始まりから最後のパスの終わりまで。ミリ秒。空なら 0)
- `std::size_t median_frame( std::span<const std::vector<rg_pass_timing>> frames )` — いくつかのフレームの時間から、トータルの時間が中央値のフレームの番号(偶数なら小さい方の真ん中。空なら 0)
- `template <class Data, class Setup, class Execute> const Data& render_graph::add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn )` — パスを足す(定義)

<a id="ne-render-render_pipeline-h"></a>

## `ne/render/render_pipeline.h`

レンダーパイプライン: 「どの render_feature を、どのフェーズに、どの順で、どの設定で使うか」の定義と、その実体。

- render_pipeline_desc は保存・読み込みできるデータ(エディタで編集する)。1 行が1つの機能:

```cpp
    <フェーズ> <id> <種類> [<パラメータ>=<値> ...]
    例: "output tonemap ne.tonemap mode=neutral bloom_strength=0.05"
'#' から行末まではコメント。
```

- 種類の名前は feature_registry に登録した作り方で実体にする。使う機能だけを登録する(ne/render/builtin_features.h)。
- 置き換えは replace( id, 種類 )。組み込みの機能も同じ仕組みで差し替えられる。
- パラメータは render_feature::parameters() が並べたもの。定義に残るのは、明示的に設定したものだけ。

render_pipeline は描画スレッドから使う。

### `ne::render::render_pipeline_desc`(構造体)

```cpp
struct render_pipeline_desc
```

レンダーパイプラインの定義(機能の並びと設定。文字で保存できる)

#### `parameter_setting`(構造体)

```cpp
struct parameter_setting
```

パラメータの設定 1 つ

- `std::string name` — パラメータの名前
- `std::string value` — 値(文字)

#### `entry`(構造体)

```cpp
struct entry
```

機能 1 つ(フェーズ・id・種類・パラメータ)

- `render_phase phase = render_phase::opaque` — フェーズ
- `std::string id` — 機能の id(構成の中で一意。置き換えるときに指す)
- `std::string type` — 機能の種類の名前(feature_registry に登録した名前)
- `std::vector<parameter_setting> parameters` — パラメータの設定

- `std::vector<entry> entries` — 機能の並び
- `std::string to_text() const` — 文字にする
- `static result<render_pipeline_desc> parse( std::string_view text )` — 文字を読む

### `ne::render::feature_parameter_info`(構造体)

```cpp
struct feature_parameter_info
```

機能とパラメータの説明(エディタが描画スレッドから受け取る。render_pipeline::describe())

- `std::string name` — パラメータの名前
- `parameter_type type = parameter_type::real` — 型
- `double min = 0.0` — 最小
- `double max = 0.0` — 最大
- `std::vector<std::string> choices` — parameter_type::choice のときの選択肢
- `std::string value` — 今の値(文字。parameter::to_text())
- `bool set = false` — 定義に書いてある(既定の値のままでない)

### `ne::render::feature_info`(構造体)

```cpp
struct feature_info
```

機能の説明

- `render_phase phase = render_phase::opaque` — フェーズ
- `std::string id` — id
- `std::string type` — 種類
- `std::vector<feature_parameter_info> parameters` — パラメータ

### `ne::render::feature_type`(構造体)

```cpp
struct feature_type
```

機能の種類: 名前と作り方と置けるフェーズの組。組み込みの機能は ne/render/builtin_features.h、UI は ne/ui/render_feature.h。登録した種類だけが実行ファイルに入る(登録しない機能のコードは、どこからも参照されない)。phases は置けるフェーズ(エディタはそのフェーズの「＋」にだけ出す。ほかのフェーズに置くとパイプラインを作るときに警告する)

- `using create_function = result<std::unique_ptr<render_feature>> ( * )( const feature_context& )` — 機能を作る関数
- `std::string_view name` — 定義に書く種類の名前(例: "ne.lighting")
- `create_function create = nullptr` — 作る関数
- `render_phase_set phases = render_phase_set::all()` — 置けるフェーズ

### `ne::render::feature_type_info`(構造体)

```cpp
struct feature_type_info
```

登録した種類の名前と置けるフェーズ(エディタ向け。app::pipeline_report::types)

- `std::string name` — 種類の名前
- `render_phase_set phases = render_phase_set::all()` — 置けるフェーズ

### `ne::render::feature_registry`(クラス)

```cpp
class feature_registry final
```

機能の種類の名前 → 作り方と置けるフェーズ

- `using factory = std::function<result<std::unique_ptr<render_feature>>( const feature_context& )>` — 機能を作る関数
- `void add( std::string type, factory factory_fn, render_phase_set allowed = render_phase_set::all() )` — 同じ名前なら作り方とフェーズを置き換える。フェーズを省くとどのフェーズにも置ける
- `void add( const feature_type& type )` — 種類を登録する
- `bool contains( std::string_view type ) const noexcept` — 種類を登録している
- `result<std::unique_ptr<render_feature>> create( std::string_view type, const feature_context& context ) const` — 種類の機能を作る
- `std::vector<std::string> types() const` — 登録した種類の名前
- `std::vector<feature_type_info> type_infos() const` — 登録した種類の名前と置けるフェーズ
- `render_phase_set phases( std::string_view type ) const noexcept` — その種類を置けるフェーズ(登録していなければどのフェーズでも)

### `ne::render::render_pipeline`(クラス)

```cpp
class render_pipeline final : non_copyable
```

レンダーパイプライン: 機能の実体を並べて持つ(描画スレッド)

- `static result<std::unique_ptr<render_pipeline>> create( const render_pipeline_desc& pipeline_desc, const feature_registry& registry, const feature_context& context )` — 定義から作る
- `result<void> add( render_phase phase, std::string_view id, std::string_view type )` — 機能を追加する(同じ id があれば失敗)。同じフェーズの中では最後に入る
- `result<void> replace( std::string_view id, std::string_view type )` — id の機能を、別の種類の機能に置き換える(パラメータは新しい機能の既定値になる)
- `static constexpr std::string_view code_type = "(code)"` — コードで作った機能を、定義に載らない形で差し込む(id が同じなら置き換え。describe() には種類 code_type で出る)
- `void set( render_phase phase, std::string_view id, std::unique_ptr<render_feature> feature )` — id の機能を置く(同じ id があれば置き換える)
- `bool remove( std::string_view id )` — id の機能を外す
- `result<void> set_parameter( std::string_view id, std::string_view name, std::string_view value )` — id の機能のパラメータを文字列で設定する(定義にも残る)
- `parameter_list parameters( std::string_view id )` — id の機能のパラメータの一覧(エディタ向け。直接書き換えた値は定義に残らない)。id が無ければ空
- `render_feature* find( std::string_view id ) noexcept` — id の機能(無ければ nullptr)
- `bool has_phase( render_phase phase ) const noexcept` — そのフェーズの機能が 1 つ以上ある
- `bool has_type( std::string_view type ) const noexcept` — その種類の機能がある
- `const render_pipeline_desc& desc() const noexcept` — 今の定義
- `std::vector<feature_info> describe()` — 機能をフェーズの順に、パラメータの今の値と範囲を付けて(エディタ向け。set() で差し込んだ機能も入る)
- `void prepare_view( render_view& view )` — フェーズの順に、各機能の prepare_view() を呼ぶ
- `void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view )` — フェーズの順に、各機能の build() を呼ぶ(グラフのスコープに id を設定する)。opaque の最初の機能の前に、opaque の機能の build_depth()(デプスプリパス)を登録順に呼ぶ
- `void publish( view_outputs& outputs )` — 機能の結果を outputs に書き足す
- `void publish_frame( view_outputs& outputs )` — すべての機能の publish_frame() を呼ぶ
- `bool waiting() const` — どれかの機能が待っている(waiting())

<a id="ne-render-render_target-h"></a>

## `ne/render/render_target.h`

描く先(renderer::draw())。スワップチェーンのバックバッファか、テクスチャ(使い方 render_target | shader_resource)。テクスチャは描き終えると shader_resource の状態になる(UI が画像として読める。app::view_target)

### `ne::render::render_target`(構造体)

```cpp
struct render_target
```

描く先(スワップチェーンかテクスチャ)

- `rhi::swap_chain* swap_chain = nullptr` — スワップチェーン(テクスチャに描くなら nullptr)
- `rhi::texture_handle texture` — テクスチャ
- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `rhi::format format = rhi::format::unknown` — 形式
- `rhi::resource_state state = rhi::resource_state::common` — テクスチャの、描く前の状態
- `static render_target back_buffer( rhi::swap_chain& target ) noexcept` — スワップチェーンの今のバックバッファを描く先にする
- `bool valid() const noexcept` — 描く先がある

<a id="ne-render-renderer-h"></a>

## `ne/render/renderer.h`

renderer: 1 つのビューを、レンダーパイプラインに従って描く(スワップチェーンかテクスチャへ)。ビューの履歴(前のフレームのカメラ、フレームの数)を持ち、render_view に設定する。ビューごとの共通の定数(b2。make_view_constants())を作り、グラフの全部のパスに置く。レンダーグラフ・一時リソースのプール・ブラックボードを持ち、グラフの構築(各機能の build)→ compile → execute を行う。

- render(): 1 フレームに1ビュー。device の begin_frame() と end_frame()(present)も行う
- draw(): 1 フレームにいくつものビュー(エディタのシーンのパネルなど)。呼ぶ側が begin_frame() と end_frame() の間で、ビューごとの renderer の draw() を呼ぶ(テクスチャに描くビューを先に、スワップチェーンを最後に)。ビューごとに履歴が別になる

rhi を使うスレッド(描画スレッド)から呼ぶ。

### `ne::render::renderer`(クラス)

```cpp
class renderer final : non_copyable
```

1 つのビューを、レンダーパイプラインに従って描く

- `explicit renderer( rhi::device& device )` — デバイスを受け取って作る
- `result<void> render( rhi::swap_chain& target, render_pipeline& pipeline, render_view view, view_outputs* outputs = nullptr )` — グラフの構築に失敗した場合はエラーを返す(そのフレームは何も描かず、フレームだけ進める)。同じエラーは続けてログに出さない。outputs があれば、機能の結果(render_feature::publish())を書き足す
- `result<void> draw( rhi::command_context& commands, const render_target& target, render_pipeline& pipeline, render_view view, view_outputs* outputs = nullptr )` — device の begin_frame() と end_frame() の間で呼ぶ(commands は begin_frame() のもの)。エラーは render() と同じ
- `void reset_history() noexcept` — カメラが飛んだとき(シーンの切り替えなど)に呼ぶ。次のフレームは前のフレームのカメラを今のカメラと同じにする
- `const rg_statistics& statistics() const noexcept` — 直前のフレームのグラフの計測値
- `std::span<const rg_pass_timing> pass_timings() const noexcept` — パスごとの GPU 時間
- `rg_description describe() const` — 最後に描いたフレームのグラフの説明(次に描くまで)
- `void set_async_compute( bool enabled ) noexcept` — 非同期コンピュートを使う
- `void set_aliasing( bool enabled ) noexcept` — 一時リソースを重ねて置く
- `void set_pass_timing( bool enabled ) noexcept` — パスごとの GPU 時間を測る

### 関数・定数・型の別名・マクロ

- `void resolve_output( output_settings& output, const rhi::swap_chain& target ) noexcept` — output の 0 の値をスワップチェーンのモニターの値で埋め、mode を決める(renderer::render() が呼ぶ)
- `void resolve_output( output_settings& output ) noexcept` — テクスチャに描くとき: いつも SDR。0 の値は既定の明るさ

<a id="ne-render-scene_raytracing-h"></a>

## `ne/render/scene_raytracing.h`

シーンのレイトレーシングの加速構造(DXR 1.1 のインライン。device_caps::inline_raytracing())。

- TLAS には静的なインスタンス(shader::instance_flag_static。マスク raytracing_mask_static)と、settings の dynamic_objects なら静的でないインスタンス(マスク raytracing_mask_dynamic)を入れる。ベイク(DDGI・ライトマップ)は静的な物のマスクだけでレイを飛ばす。番号(InstanceID())は常駐描画シーンのインスタンスの番号(gpu_scene::instances() の番号)、行列は instance_data() のワールド行列。すべて不透明(force_opaque)。
- BLAS はメッシュ(gpu_scene::meshes() の番号)ごとに 1 つ。LOD 0 の位置(float3)とインデックスで、三角形の組はサブメッシュの順(GeometryIndex() がサブメッシュの番号)。
- 変形するインスタンス(スキン・ブレンドシェイプ。deformed_objects)は、変形済みの頂点の領域からインスタンスごとに BLAS を作り(allow_update)、変形したフレームは合わせ直し(refit)、deformed_rebuild_frames ごとと変形済みの頂点の場所が変わったときに作り直す。マスクは静的でない物と同じ(ベイクは当てない)。当たった面は ne_hit_surface() が変形済みの頂点を読む。
- 入れるインスタンスを集め直すのは、入れる物が替わったときだけ: gpu_scene::changes() に、TLAS に入れる物が増えた・TLAS に入っている物のメッシュか静的かどうかが変わった・入れられなくなった、インスタンスの数が変わった(消すと番号が動く)、apply() を読まなかったフレームがあった、dynamic_objects が変わった。動いただけの物は集め直さない。TLAS は、入れる物が替わったとき・BLAS ができたときと、動く物を入れているあいだは毎フレーム、すべて作り直す。BLAS は 1 フレームに settings の数まで少しずつ作る。
- 作る・作り直すことにしたのは、パスが実際に動いたとき(compile() に失敗したフレームは次のフレームにもう一度)。

### `ne::render::scene_raytracing_settings`(構造体)

```cpp
struct scene_raytracing_settings
```

シーンのレイトレーシングの設定

- `u32 max_blas_builds = 16` — 1 フレームに作る BLAS の数の上限
- `u32 max_blas_triangles = 1u << 20` — 1 フレームに作る BLAS の三角形の数(1 つ目はこれを超えても作る)
- `bool dynamic_objects = true` — 静的でない(変形しない)物も入れる(TLAS を毎フレーム作り直す)
- `bool deformed_objects = true` — 変形する物(スキン・ブレンドシェイプ)も入れる(インスタンスごとの BLAS)
- `u32 deformed_rebuild_frames = 60` — 変形する物の BLAS は合わせ直し(refit)を続け、このフレーム数ごとに作り直す(0 なら作り直さない)

### `ne::render::scene_raytracing_statistics`(構造体)

```cpp
struct scene_raytracing_statistics
```

シーンのレイトレーシングの計測値(BLAS の数など)

- `u32 meshes = 0` — BLAS を作り終えたメッシュの数
- `u32 pending_meshes = 0` — BLAS を作るのを待っているメッシュの数
- `u32 instances = 0` — TLAS のインスタンスの数(最後に作った分)
- `u32 dynamic_instances = 0` — そのうち静的でない物の数(変形する物を含む)
- `u32 deformed_instances = 0` — BLAS のある、変形する物の数
- `u32 blas_builds = 0` — このフレームに作った BLAS(変形する物の作り直しを含む)
- `u32 blas_updates = 0` — このフレームに合わせ直した(refit)、変形する物の BLAS の数
- `bool tlas_build = false` — このフレームに TLAS を作り直した
- `u64 memory = 0` — 加速構造と、作るときの入力・作業用のバッファのメモリ(バイト)

### `ne::render::rg_raytracing_scene`(構造体)

```cpp
struct rg_raytracing_scene
```

レイを飛ばすパスが読むシーンの表: TLAS(スロット scene_tlas)と、当たった面を読む常駐描画シーンのバッファ。パスの setup で read() し、記録で bind() したものをルート定数に入れる(シェーダーは ne/raytracing.hlsli)。メッシュの頂点・インデックス・マテリアルはバインドレスで読む(描画のパスと同じく、グラフでは宣言しない)

- `rg_acceleration_structure tlas` — TLAS
- `rg_buffer instances` — インスタンスのバッファ
- `rg_buffer instance_meshes` — インスタンスのメッシュのバッファ
- `rg_buffer mesh_draws` — メッシュの描画の表のバッファ
- `rg_buffer groups` — 描画グループのバッファ
- `rg_buffer instance_deforms` — インスタンスの変形のバッファ
- `rg_buffer deformed_positions` — 変形済みの頂点の位置のバッファ(変形するインスタンスがあるときだけ。読むと宣言する)
- `rg_buffer deformed_attributes` — 変形した頂点属性のバッファ
- `static rg_raytracing_scene read( rg_builder& builder, render_graph& graph, const gpu_scene& gpu, rg_acceleration_structure graph_tlas )` — パスでシーンの表を読む宣言をする
- `shader::raytracing_scene bind( const rg_context& context ) const noexcept` — シェーダーに渡す番号の組

### `ne::render::rg_scene_tlas`(構造体)

```cpp
struct rg_scene_tlas
```

add_passes() の結果

- `rg_acceleration_structure tlas` — シーンの TLAS(無効なら TLAS が無い)
- `bool complete = false` — 静的な物の BLAS がすべてそろっている(BLAS を作るのを待っているメッシュが無い)

### `ne::render::scene_raytracing`(クラス)

```cpp
class scene_raytracing final : non_copyable
```

シーンのレイトレーシングの加速構造(BLAS と TLAS)を作り、保つ

- `explicit scene_raytracing( rhi::device& device, const scene_raytracing_settings& options = {} )` — デバイスと設定を受け取って作る
- `rg_scene_tlas add_passes( render_graph& graph, const gpu_scene& gpu )` — 変わった所の BLAS と TLAS を作るパスを足し、TLAS を返す。DXR 1.1 に対応していない、まだ一度も作っていない、静的なインスタンスが無いときは無効なハンドル。BLAS を作っている途中なら、作り終えた物だけの TLAS(complete = false)。フレームに 1 回、gpu_scene::apply() の後(描画スレッド)
- `scene_raytracing_settings& settings() noexcept` — 次の add_passes() から使う
- `const scene_raytracing_statistics& statistics() const noexcept` — 計測値

<a id="ne-render-shadow_cascades-h"></a>

## `ne/render/shadow_cascades.h`

平行光源のカスケードシャドウ(CSM)の計算(CPU 側。GPU に依存しない)。

- 分割: カメラの近平面から影の距離までを、対数と線形の混合(λ)で分ける。
- 各カスケードは、視錐台の区間を囲む境界球で決める(カメラが回転しても大きさが変わらない)。
- 光源の正射影は reversed-Z(光源に近いほど深度 1)。
- テクセル単位のスナップ: ワールドの原点がシャドウマップのテクセルの格子に乗るように射影をずらす(カメラが動いても影の縁が揺れない)。
- カメラの射影は ne::math::perspective_reversed_z(対称な透視投影)を前提にし、行列から近平面と画角を読む。

### `ne::render::shadow_settings`(構造体)

```cpp
struct shadow_settings
```

平行光源の影の設定(カスケードの数・距離・解像度など)

- `u32 cascade_count = 4` — カスケードの数(1〜4)
- `u32 resolution = 2048` — 1 カスケードのシャドウマップの一辺(テクセル)
- `float distance = 100.0f` — 影を落とす最大の距離(カメラの前方向、メートル)
- `float split_lambda = 0.75f` — 分割のしかた(0 で線形、1 で対数。間は混ぜる)
- `float blend_ratio = 0.1f` — カスケードの境目で次のカスケードと混ぜる幅(区間の長さに対する割合)
- `float normal_offset = 1.5f` — 影を読む位置を法線の向きにずらす量(テクセル単位)
- `i32 depth_bias = -4` — ラスタライザーの深度バイアス(reversed-Z なので負)
- `float slope_scaled_depth_bias = -2.0f` — 傾きに応じた深度のずれ

### `ne::render::shadow_cascade`(構造体)

```cpp
struct shadow_cascade
```

カスケード 1 つ

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ワールド → シャドウマップのクリップ空間の行列
- `float split_near = 0.0f` — このカスケードの近い側の距離(カメラの前方向、メートル)
- `float split_far = 0.0f` — このカスケードの遠い側の距離(カメラの前方向、メートル)
- `float radius = 0.0f` — このカスケードが覆う境界球の半径(メートル)
- `float texel_size = 0.0f` — 1 テクセルのワールドでの大きさ(メートル)
- `std::array<glm::vec4, 6> receivers = { glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ) }` — 影を受ける所(カメラに見えていて、このカスケードを読む区間。混ぜる幅と、影を読むときのずれの分だけ広げる)に影が届かない物を捨てる面。球がどれかの面の外(dot( n, 中心 ) + w < −半径)なら、光の進む向きへ動かしても入らない。使わない面は (0, 0, 0, 1)

### `ne::render::shadow_cascade_set`(構造体)

```cpp
struct shadow_cascade_set
```

カスケードの組

- `std::array<shadow_cascade, max_shadow_cascades> cascades = {}` — カスケード
- `u32 count = 0` — 使うカスケードの数

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 max_shadow_cascades = shader::max_shadow_cascades` — カスケードの数の上限
- `shadow_cascade_set compute_shadow_cascades( const glm::mat4& view, const glm::mat4& projection, const glm::vec3& light_direction, const shadow_settings& settings )` — view / projection はカメラのもの。light_direction は光が進む向き
- `shader::shadow_cascades to_gpu( const shadow_cascade_set& set, const shadow_settings& settings )` — GPU に渡す形(スロット shadow_cascades のバッファ。並びは ne/interop/shadow_cascades.h)

<a id="ne-render-shared_resources-h"></a>

## `ne/render/shared_resources.h`

shared_resources: 描画の機能どうしで共有する、変わらないリソースの置き場(feature_context::shared で機能に渡る)。作るのはここだけ: 最初に要ったときに作り、所有者(この置き場と、受け取った機能)がみな消えたときに消える。runtime は 1 つを全部のパイプラインに渡す。

```cpp
brdf_lut(): スペキュラの環境光の BRDF の表(ne.lighting・ne.forward・マテリアルとメッシュの確認が使う)
```

### `ne::render::shared_texture`(構造体)

```cpp
struct shared_texture
```

共有のテクスチャ(持っている間は消えない)

- `std::shared_ptr<const rhi::unique_texture> texture` — テクスチャ
- `u32 bindless = rhi::invalid_bindless_index` — バインドレス番号

### `ne::render::shared_resources`(クラス)

```cpp
class shared_resources final : non_copyable
```

描画の機能どうしで共有する、変わらないリソースの置き場

- `result<shared_texture> brdf_lut( rhi::device& device, const std::filesystem::path& shader_directory )` — スペキュラの BRDF の表(<shader_directory>/ne.brdf_lut.bin)。初めて呼ばれたときに読む(読めなければエラーを返し、次にまた試す)

<a id="ne-render-slots-h"></a>

## `ne/render/slots.h`

組み込みのブラックボードのスロット(公開の仕様)。render_feature を置き換えるときは、同じスロットに同じ仕様のリソースを書く。任意のスロットのうち、既定値で意味が合わないもの(シャドウ、露出、ブルーム)は、読む側が rg_blackboard::find() で読み、無ければその機能なしで描く。

### `ne::render::directional_shadow_views`(構造体)

```cpp
struct directional_shadow_views
```

平行光源の影のカスケード(CPU の値。ne.directional_shadows が directional_shadow と一緒に書く)。常駐描画シーンに入れない物(機能が自分で描く物)が影を落とすには、after_opaque の ne.directional_shadows より後の機能が、directional_shadow のスライス i に load で深度を描き足し、directional_shadow に書き直す。描き方は ne.directional_shadows と同じにする: 視点 = set.cascades[ i ].view_projection、深度テスト greater_equal と書き込み、深度クリップなし(光源の手前の物を押し込む)、このラスタライザーの深度バイアス

- `shadow_cascade_set set`
- `u32 resolution = 0` — シャドウマップの一辺(テクセル)
- `i32 depth_bias = 0`
- `float slope_scaled_depth_bias = 0.0f`

### 関数・定数・型の別名・マクロ

- `inline constexpr rg_slot<rg_texture> final_output{ .name = "final_output" }` — 最終的な出力先(ビューのバックバッファ)。renderer がフレームの最初に書く。形式はスワップチェーンによる
- `inline constexpr rg_slot<rg_texture> scene_color{ .name = "scene_color", .formats = { rhi::format::r16g16b16a16_float, rhi::format::r11g11b10_float } }` — シーンの色。線形 HDR(RGBA16F か R11G11B10F)。トーンマッピングの後は表示用の線形な値(0〜1、Rec.709 の原色)
- `inline constexpr rg_slot<rg_texture> scene_depth{ .name = "scene_depth", .formats = { rhi::format::d32_float } }` — シーンの深度。D32F、reversed-Z(近くが 1、遠くが 0)、遠方無限
- `inline constexpr rg_slot<rg_texture> gbuffer_a{ .name = "gbuffer_a", .formats = { rhi::format::r8g8b8a8_unorm_srgb } }`

  GBuffer(中身は ne/gbuffer.hlsli の ne_decode_gbuffer() で読む。d はシェーディングモデルごとの値)

  描き足し: 常駐描画シーンに入れない不透明な物(機能が自分で描く物)は、opaque のフェーズで ne.gbuffer より後の機能が描き足してよい。scene_depth(深度テスト greater_equal と書き込み)と gbuffer_a〜d・scene_color・motion_vectors を load で描く先にし、ピクセルシェーダーは ne_encode_gbuffer() で GBuffer を書き、scene_color に自己発光(無ければ 0)、motion_vectors に画面上の動きを書く。描いた後は同じスロットに書き直す(後の機能が描き足した結果を読む)

- `inline constexpr rg_slot<rg_texture> gbuffer_b{ .name = "gbuffer_b", .formats = { rhi::format::r10g10b10a2_unorm } }` — GBuffer の B(法線)
- `inline constexpr rg_slot<rg_texture> gbuffer_c{ .name = "gbuffer_c", .formats = { rhi::format::r8g8b8a8_unorm } }` — GBuffer の C(マテリアル)
- `inline constexpr rg_slot<rg_texture> gbuffer_d{ .name = "gbuffer_d", .formats = { rhi::format::r8g8b8a8_unorm } }` — GBuffer の D(モデルの値)
- `inline constexpr rg_slot<rg_texture> ambient_occlusion{ .name = "ambient_occlusion", .formats = { rhi::format::r8_unorm }, .optional = true, .default_value = { 1.0f, 1.0f, 1.0f, 1.0f } }` — 環境光の遮蔽。R8、1 が遮蔽なし。間接光に掛ける(任意。書く機能が無ければ 1)
- `inline constexpr rg_slot<rg_texture> specular_reflection{ .name = "specular_reflection", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }` — スペキュラ反射(任意。ne.reflections が書く。無ければスペキュラの環境光は環境マップだけ)。scene_depth と同じ大きさの RGBA16F で、rgb = 下のレイヤーのスペキュラに入ってくる放射輝度(線形)、a = 環境マップの代わりに使う重み(0〜1。粗い面・何も無い所は 0)
- `inline constexpr rg_slot<rg_texture> reflection_trace{ .name = "reflection_trace", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }`

  ne.reflections の途中(任意。デバッグ用: ne.debug.reflections が読む)。トレースの大きさの RGBA16F で、中身は shaders/interop/reflections.h

  ```cpp
  reflection_trace    : トレースの出力(rgb = 放射輝度、a = 当たった距離)
  reflection_temporal : 時間方向の出力(rgb = 混ぜた放射輝度、a = 履歴の長さ)。temporal が無効なら無い
  reflection_source   : どこで求めたか(R8_UNORM。画面内・DXR・空)。ne.reflections の hybrid は次のフレームの判断にも使う
  ```

- `inline constexpr rg_slot<rg_texture> reflection_temporal{ .name = "reflection_temporal", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }` — 反射の時間の積み上げ
- `inline constexpr rg_slot<rg_texture> reflection_source{ .name = "reflection_source", .formats = { rhi::format::r8_unorm }, .optional = true }` — 反射の元
- `inline constexpr rg_slot<rg_texture> motion_vectors{ .name = "motion_vectors", .formats = { rhi::format::r16g16_float }, .optional = true }` — 画面上の動き(任意。R16G16F)。UV の単位で「このフレームの位置 − 前のフレームの位置」(前のフレームの位置は uv − 動き)。ジッターを含まない。物体とカメラの両方の動きを含み、何も描かれていない所(背景)は 0。読む側は find() で読み、無い所・背景はカメラの動きを深度から求める
- `inline constexpr rg_slot<rg_texture> directional_shadow{ .name = "directional_shadow", .formats = { rhi::format::d32_float }, .optional = true }` — 平行光源のカスケードシャドウ(任意。書く機能が無ければ影なし) directional_shadow: D32F のテクスチャ配列(スライス = カスケード)、reversed-Z(光源に近いほど 1) shadow_cascades: カスケードの行列と分割(ne/interop/shadow_cascades.h の shader::shadow_cascades、ne/shadow.hlsli で読む)
- `inline constexpr rg_slot<rg_buffer> shadow_cascades{ .name = "shadow_cascades", .optional = true }` — 平行光源の影のカスケードの表
- `inline constexpr rg_value_slot<directional_shadow_views> directional_shadow_views{ .name = "directional_shadow_views" }` — 平行光源の影のカスケード(任意。CPU の値。render::directional_shadow_views)
- `inline constexpr rg_slot<rg_buffer> light_clusters{ .name = "light_clusters", .optional = true }` — 点光源・スポットライトと、視錐台のクラスタごとの光の一覧(任意。ne.light_clusters が書く。無ければ平行光源と環境光だけ)。並びは ne/interop/light_clusters.h、シェーダーは ne/light_clusters.hlsli で読む
- `inline constexpr rg_slot<rg_buffer> local_shadows{ .name = "local_shadows", .optional = true }` — 点光源・スポットライトの影(任意。ne.local_shadows が書く。無ければ影なし)。local_shadows: 光ごとの面とアトラスの中の場所(ne/interop/local_shadows.h、シェーダーは ne/local_shadows.hlsli で読む)。local_shadow_atlas: D32F の 2D テクスチャ(面ごとの区画に分ける。reversed-Z で光に近いほど 1)
- `inline constexpr rg_slot<rg_texture> local_shadow_atlas{ .name = "local_shadow_atlas", .formats = { rhi::format::d32_float }, .optional = true }` — 点光源・スポットライトの影のアトラス
- `inline constexpr rg_slot<rg_buffer> ddgi{ .name = "ddgi", .optional = true }` — DDGI(任意。ne.ddgi が書く。無ければディフューズの環境光は環境マップか半球の色だけ)。ddgi: プローブ(DDGI。64 個ずつのスロット)、ddgi_index: インデックス(ボリューム・スロット・格子・ブリックの表・粗い代わり。ne/interop/ddgi.h、シェーダーは ne/ddgi.hlsli で読む)
- `inline constexpr rg_slot<rg_buffer> ddgi_index{ .name = "ddgi_index", .optional = true }` — DDGI のインデックス
- `inline constexpr rg_slot<rg_buffer> irradiance_volumes{ .name = "irradiance_volumes", .optional = true }` — 照度のボリューム(任意。ne.irradiance_volume が書く。並びは ne/interop/irradiance_volume.h、シェーダーは ne/irradiance_volume.hlsli で読む)。ne.lighting はライトマップの無いピクセルのディフューズの環境光を、ボリュームの中ではこれから読む(DDGI より先)
- `inline constexpr rg_slot<rg_acceleration_structure> scene_tlas{ .name = "scene_tlas", .optional = true }` — シーンのレイトレーシングの TLAS(任意。ne.scene_raytracing が書く。DXR 1.1 に対応していなければ無い)。静的なインスタンスだけを入れ、インスタンスの番号(InstanceID())は常駐描画シーンのインスタンスの番号、三角形の組の番号(GeometryIndex())は LOD 0 のサブメッシュの番号。すべて不透明。シェーダーは ne/raytracing.hlsli の NE_ACCELERATION_STRUCTURE( 番号 ) で読む。scene_tlas: メッシュの BLAS を作っている途中なら、作り終えた物だけの TLAS(見た目に使うもの向け)。scene_tlas_complete: 同じ TLAS を、静的な物の BLAS がすべてそろったフレームだけ書く(DDGI のベイクのように、入っていない物があると結果が残ってしまうもの向け)
- `inline constexpr rg_slot<rg_acceleration_structure> scene_tlas_complete{ .name = "scene_tlas_complete", .optional = true }` — 作り終わった TLAS
- `inline constexpr rg_slot<rg_buffer> exposure{ .name = "exposure", .optional = true }` — ポストエフェクト(任意) exposure: 露出の状態(ne/interop/exposure_state.h の shader::exposure_state)。無ければ倍率 1 bloom: ブルーム(scene_color の半分の解像度、線形 HDR、露出をかける前)。トーンマッピングが scene_color と混ぜる
- `inline constexpr rg_slot<rg_texture> bloom{ .name = "bloom", .optional = true }` — ブルーム
- `inline constexpr rg_slot<rg_texture> ui_overlay{ .name = "ui_overlay", .formats = { rhi::format::r8g8b8a8_unorm }, .optional = true }` — HDR10 のときの UI(任意。output_mode::hdr10 のときだけ ne.ui が書く)。final_output と同じ大きさの RGBA8、premultiplied alpha の sRGB の値(SDR で final_output に重ねるのと同じ値)。compose のフェーズで合わせる

<a id="ne-render-view_constants-h"></a>

## `ne/render/view_constants.h`

ビューごとの共通の定数(b2。shader::view_constants)を render_view から作る。renderer::draw() がビューごとに 1 回呼び、render_graph::set_view_constants() で全部のパスに置く。テストは偽の rhi に送られた値とこれを比べる

### 関数・定数・型の別名・マクロ

- `shader::view_constants make_view_constants( const render_view& view ) noexcept` — prepare_view()(ジッター)と前のフレームのカメラを入れた後の view から作る
