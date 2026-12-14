# editor — エディタ(ゲームから使う公開部分)

エディタのうち、ゲームのプロジェクトから使う公開の部分。エディタの本体(パネル・ワークスペース・ドキュメント)は `engine/src/editor` にあり、ここには載せない。

- `editor_app` が、ゲームの定義(`app::runtime_desc`)とシーンの作り方・プレイのしかたを受け取り、同じゲームを編集する画面で開く(`editor_app.h`)。ゲームの実行ファイルとエディタの実行ファイルは、同じ定義から作る。
- エディタのテキストは `text_catalog`(キーで引く。日本語と英語)、使う人ごとの設定は `user_settings`。
- 選択・ギズモ・クリックで選ぶ・アセットを置く・プレハブの上書きのマーク・ライトプローブのツールは、エディタのツール。

## ヘッダー

- [`ne/editor/asset_placement.h`](#ne-editor-asset_placement-h) — シーンにアセットを置く
- [`ne/editor/editor_app.h`](#ne-editor-editor_app-h) — ゲームを編集する画面で開くエディタ
- [`ne/editor/editor_fonts.h`](#ne-editor-editor_fonts-h) — エディタの UI のフォント
- [`ne/editor/editor_texts.h`](#ne-editor-editor_texts-h) — エディタのテキストの表(日本語と英語)
- [`ne/editor/gizmo.h`](#ne-editor-gizmo-h) — ギズモ(動かす・回す・大きさを変える)
- [`ne/editor/light_probes.h`](#ne-editor-light_probes-h) — ライトプローブのエディタのツール
- [`ne/editor/prefab_marks.h`](#ne-editor-prefab_marks-h) — プレハブの上書きのマーク
- [`ne/editor/selection.h`](#ne-editor-selection-h) — 選んだものの扱い
- [`ne/editor/selection_picker.h`](#ne-editor-selection_picker-h) — 3D の画面でクリックしてエンティティを選ぶ
- [`ne/editor/text_catalog.h`](#ne-editor-text_catalog-h) — ツールのテキストの翻訳
- [`ne/editor/user_settings.h`](#ne-editor-user_settings-h) — ツールの使う人ごとの設定

<a id="ne-editor-asset_placement-h"></a>

## `ne/editor/asset_placement.h`

シーンにアセットを置く(アセットのパネル・ヒエラルキー・インスペクタが共有する)。

```cpp
if( editor::is_placeable( entry ) ) { auto placed = editor::place_asset( registry, components, *entry ); }
```

- 置けるもの(placeable_types の順): プレハブ(scene)と、メッシュ(mesh = モデル)
- プレハブはインスタンスのルート(scene::place_prefab)、メッシュは名前・transform・mesh_renderer のエンティティ(マテリアルのフィールドは空: メッシュの既定のマテリアル)。どちらも名前はファイルの名前(拡張子を除く)
- 読み込みの関数(type_registry::asset_loader<scene_document>() / <gpu_mesh>())が無ければ置けない

### 関数・定数・型の別名・マクロ

- `inline constexpr std::array<std::string_view, 2> placeable_types = { scene::scene_document::asset_type, asset::mesh_format::asset_type }` — シーンに置けるアセットの種類(シーンとメッシュ)
- `bool is_placeable( const asset::asset_entry* entry ) noexcept` — シーンに置けるアセット(null は置けない)
- `std::vector<const asset::asset_entry*> placeable_assets( const asset::asset_database& database )` — database の置けるもの(placeable_types の順、その中はインデックスの順)
- `std::optional<entt::entity> place_asset( entt::registry& registry, const scene::component_registry& components, const asset::asset_entry& entry )` — 置いたもの(ルート)。置けない種類・読み込みの関数が無ければ無し

<a id="ne-editor-editor_app-h"></a>

## `ne/editor/editor_app.h`

エディタ: ゲームの定義(app::runtime_desc)と、シーンの作り方・プレイのしかたを受け取り、同じゲームを編集する画面で開く。ゲームの実行ファイルは ne_editor をリンクしないので、エディタのコードは入らない。

```cpp
// ゲーム: シーンを作る(build_scene)と、今のシーンでプレイを始める(start。エンティティは作らずにシーンから探す。scene::find_by_name())
ne::result<void> build_scene( ne::app::runtime& rt );
ne::result<std::unique_ptr<ne::app::application>> start( ne::app::runtime& rt );
// src/main.cpp(ゲーム): build_scene → start の順に呼ぶ
int main() { return ne::app::run( desc(), []( ne::app::runtime& rt ) -> ... { build_scene( rt ); return start( rt ); } ); }
// editor/main.cpp(エディタ)
int main() { return ne::editor::run_editor( desc(), { .build_scene = build_scene, .start = start } ); }
```

- 開いたら build_scene() でシーンを作り、編集する。編集の間はシーンの時間を進めない(frame_context::advance_scene。動き・物理の段)
- 再生(タイトルバーの ▶): シーンを文字に残し、start() でプレイする中身を作り、毎フレーム update() / late_update() を呼ぶ。ゲームのパネルに、ゲームが frame_packet に書いたカメラとパラメータで描く(view_pipelines の 1 = ゲームの定義。frame_context::viewport はパネルの大きさ)。ゲームのパネルを押すとゲームが入力を受け、ほかを押すか Shift+F1 で外れる。一時停止は update() を呼ばず、時間を止める。停止(■、もう一度 ▶、ゲームの update() が false)で中身を壊し、シーンを再生する前に戻す(プレイしている間の変更は残らない)。プレイしている間の frame_packet::pipeline_parameters は使わない。編集中のゲームのパネルは、シーンの最初のカメラから見たもの
- シーンのファイル(editor_game::scene_file): 元のアセットのフォルダ(CMake の ne_deploy_editor( <target> SOURCE_ASSETS assets ) がエディタの隣の editor_project.txt に書く)の下に保存する(ファイルメニューと Ctrl+S。一時ファイルに書いてから置き換える)。開いたときファイルがあればそれを読み、無ければ build_scene()。保存してから変わっていれば、ステータスバーと題名に ● を出す。「保存した状態に戻す」(選んでいるタブ)でファイルから読み直す。プレイしている間は保存も戻すもできない。ゲームは app::load_scene() で同じファイルを読む
- ツール: ヒエラルキー(親子の木。作成・アセット(プレハブ・メッシュ)を配置・名前の変更・削除・ドラッグで親を付け替え)、インスペクタ(editor::inspector_panel。選んだものの値)、クリックで選ぶ(editor::selection_picker)、ギズモ(editor::gizmo)、選んだものの輪郭線(ne.outline)。選んでいるものは editor::selection で分け合う
- 視点はエディタのカメラ(シーンのエンティティではないので、インスペクタにも保存にも出ない)。初めはシーンの最初のカメラの所から。右ドラッグで向き、W A S D / E Q で移動、Shift で速く、ホイールで速さ
- 画面: 自分で描くタイトルバー(メニュー・再生のボタン・ギズモの切り替え)、ドッキングのパネル(シーン・ゲーム・ヒエラルキー・インスペクタ・コンソール・アセット。ui::dock_space。配置は %LOCALAPPDATA%\ne\editor_layout.txt に残す)、ステータスバー。シーンのパネルには、その大きさのテクスチャ(app::view_target)に描いた 3D を画像として出す(ギズモ・クリックで選ぶ・視点はその上でだけ。座標と縦横比はパネルのもの)。パネルが見えていなければ 3D を描かない
- 操作: Tab でギズモの 移動 → 回転 → 大きさ、X でワールド / エンティティの軸(タイトルバーのボタンでも)。ウィンドウを閉じて終わる
- 音: 起動時に音のデバイスを 1 つ作り(出力のデバイスが無ければ何も鳴らさないデバイス)、音のタブの試聴と、プレイするシーンの app::audio_module(runtime_desc::audio_output)で分け合う。停止で止めるのはゲームのボイスだけ
- 字は Noto Sans の系統(editor_fonts.h の editor::editor_fonts。ワーカーで読み、読み終わるまでと、無いときは字の無いツール)
- UI の言語(漢字の字形)と大きさは、使う人の設定(user_settings.h。ランチャーの「設定」で変える)。開いたときに読む

### `ne::editor::editor_game`(構造体)

```cpp
struct editor_game
```

ゲームのシーンの作り方とプレイのしかた(関数の名前をそのまま渡せる)

- `std::function<result<void>( app::runtime& )> build_scene` — 初めのシーンを作る関数
- `std::function<result<std::unique_ptr<app::application>>( app::runtime& )> start` — 今のシーンでプレイを始める関数(アプリを作って返す)
- `std::string_view scene_file` — シーンのファイル(元のアセットのフォルダからのパス。例 "scenes/main.nscene"。空なら保存しない。文字は run_editor() の間生かす)
- `std::string_view ui_file` — UI のファイル(同じく。例 "ui/main.nui")。UI のワークスペースに入ったとき、UI を何も開いていなければ開く(<stylesheet src> の .nss も)。空なら開かない
- `std::span<const std::string_view> languages` — ゲームが対応する言語(BCP 47。最初が頼りの言語)。UI のプレビューの言語の選択肢と、assets/strings/<言語>.ntxt を読むのに使う

### 関数・定数・型の別名・マクロ

- `result<app::runtime_desc> editor_runtime_desc( const app::runtime_desc& game )` — エディタの定義: スワップチェーンは UI だけ(app::ui_pipeline)、テクスチャに描くビュー 0(シーンのパネル)は editor_pipeline()、1(ゲームのパネル)はゲームの定義のまま、2・3 はマテリアルの確認・メッシュの確認(editor_pipeline.h の view_pipelines)。機能の登録はゲームの登録の後に ui_pipeline のもの・マテリアルとメッシュの確認・ne.pick・ne.environment_capture・ne.outline・ne.debug_draw。ほかはゲームのまま(ウィンドウの題も)
- `result<std::string> editor_pipeline( std::string_view game_pipeline )` — ゲームのレンダーパイプラインの定義に、無ければ足す: ne.pick(after_opaque の最後)、ne.environment_capture(transparent の最後)、ne.outline(output の ne.debug_draw の前)、ne.debug_draw(output の ne.output の前)。足したものの id は editor_ で始まる
- `int run_editor( const app::runtime_desc& game, const editor_game& entry )` — エディタを動かす。戻り値は app::run() と同じ(起動の失敗は 1)

<a id="ne-editor-editor_fonts-h"></a>

## `ne/editor/editor_fonts.h`

エディタの UI のフォント: Noto Sans の系統だけを使う(ゲームのフォントとは別。OS のフォントにはよらない)。ファイルは CMake の ne_deploy_editor() が、エディタの実行ファイルの隣の editor/fonts/ に置く(言語とフォントの表 ne/core/language_catalog.h のフォントを全部。エディタは自分のテキストと、ユーザーが書いた名前をどの言語でも出すので絞らない)。エディタは置いてあるものを読んで ui::font_library の 1 つの系統に足し、UI の言語(設定。既定は OS の言語)を選ぶ。並べる順は font_library の決まり(UI の言語の CJK のフォント → Noto Sans → ほかの CJK。漢字は同じ文字でも言語で字形が違うので、言語のものを先に)。言語・フォントを足すのは cmake/ne_languages.cmake の表

### `ne::editor::editor_fonts`(クラス)

```cpp
class editor_fonts final : non_copyable
```

ツール(エディタ・ランチャー)の UI のフォント: editor/fonts/ に置いてあるものをワーカーで読み、library() の系統 family に足す。言語は OS の UI の言語。UI には初めから library() を渡しておく(読み終わって足すと並べ直す)。無ければ字の無い UI(ログに出す)

```cpp
editor::editor_fonts fonts( rt.jobs() );
gui.set_fonts( fonts.library() );
// 毎フレーム(ゲームスレッド)
fonts.update();
```

- `explicit editor_fonts( job::scheduler& jobs, std::string_view family = "ne.editor", std::string_view language = {} )` — language: UI の言語(BCP 47。漢字の字形を選ぶ)。空なら OS の UI の言語
- `~editor_fonts()` — 読んでいる途中なら待ってから壊す
- `const ui::font_library& library() const noexcept` — フォントの系統(読み込みの終わったものから使える)
- `void update()` — 読み終わったフォントを系統に足す
- `void set_language( std::string_view language )` — UI の言語を変える(空なら OS の言語。library() を使う UI は並べ直す)

### 関数・定数・型の別名・マクロ

- `std::filesystem::path editor_font_directory()` — エディタのフォントのフォルダ(<実行ファイルのフォルダ>/editor/fonts)

<a id="ne-editor-editor_texts-h"></a>

## `ne/editor/editor_texts.h`

エディタのテキストの表(日本語と英語。ne/editor/text_catalog.h)。キーはツールごとに app. / menu. / panel. / toolbar. / status. / inspector. / prefab.。ログとエラーの文(開発者が読む)は表に入れない。

```cpp
text_catalog texts;
add_editor_texts( texts );
texts.set_language( effective_language( settings, platform::ui_language() ) );
```

### 関数・定数・型の別名・マクロ

- `void add_editor_texts( text_catalog& texts )` — エディタのテキストを表に足す(日本語と英語)

<a id="ne-editor-gizmo-h"></a>

## `ne/editor/gizmo.h`

editor::gizmo: 選んだエンティティを、画面の上のハンドルをドラッグして動かす・回す・大きさを変える。

```cpp
editor::gizmo gizmo;
// ゲームスレッドで毎フレーム。手前の UI の後、カメラの前に
gizmo.update( registry, selected, frame.input, camera, frame.focus.pointer_free() );
frame.focus.add( gizmo );                                  // ハンドルの上とドラッグの間はポインタを使う
gizmo.draw( registry, selected, camera, rt.debug_draw() ); // 物の陰でも見える線で描く
```

- 移動: 3 つの軸の矢印(その軸の向きにだけ動く)
- 回転: 3 つの軸の輪(画面の上でエンティティの周りを回した角度だけ、その軸の周りに回す)
- 大きさ: 3 つの軸の先のボックス(その軸だけ)と中心のボックス(全体を同じ割合で。マウスの左右の動き)
- 軸の向き: ワールドかエンティティ(local)。大きさはいつもエンティティの軸(スケールはエンティティの軸ごとの値なので)
- 画面の上の大きさは、カメラからの距離によらず gizmo_options::size(物理ピクセル)
- 左ボタンでハンドルをつかみ、離すまで動かす。つかんでいる間に Esc で元に戻す(キーボードも使う)。右ボタンを押している間(カメラを回している間)はつかまない
- 書くのは transform(親から見た値)。親を持つエンティティは、ワールドで動かした値を親から見た値に直す。書くたびに patch のシグナルを出す(物理や音にもそのまま伝わる)
- いくつか選んだとき: entity(主)にハンドルを出し、つかんだときの others も一緒に動かす。主のワールドのトランスフォームの変化(つかんだときから)を、それぞれのワールドのトランスフォームに当てる(移動はずらす、回転は主の位置の周りに回す、大きさは主の軸で主の位置から)。others に entity の子孫を入れないこと(親と一緒に二重に動く)。Esc で全部戻す
- app::input_focus のレイヤー(app::input_layer)として渡せる

### `ne::editor::gizmo_mode`(列挙)

```cpp
enum class gizmo_mode : u8
```

ギズモの操作(移動・回転・拡大)

- `translate` — 移動
- `rotate` — 回転
- `scale` — 拡大

### `ne::editor::gizmo_space`(列挙)

```cpp
enum class gizmo_space : u8
```

ギズモの軸の向き(ワールドかローカル)

- `world` — ワールドの X Y Z
- `local` — エンティティの向き(親を含めたワールドの回転)

### `ne::editor::gizmo_options`(構造体)

```cpp
struct gizmo_options
```

ギズモの見た目と操作の設定(大きさ・スナップなど)

- `float size = 110.0f` — 軸の長さ(物理ピクセル)
- `float pick_distance = 8.0f` — ハンドルをつかめる距離(物理ピクセル)
- `float line_width = 3.0f` — 線の太さ(物理ピクセル)

### `ne::editor::gizmo`(クラス)

```cpp
class gizmo final
```

選んだエンティティを画面のハンドルで動かす・回す・大きさを変える

- `explicit gizmo( gizmo_options options = {} )` — 設定を受け取って作る
- `void set_mode( gizmo_mode new_mode ) noexcept` — 操作を変える(つかんでいる間は変えない)
- `gizmo_mode mode() const noexcept` — 今の操作
- `void set_space( gizmo_space new_space ) noexcept` — 軸の向きを変える
- `gizmo_space space() const noexcept` — 今の軸の向き
- `void update( entt::registry& registry, entt::entity entity, const platform::input_state& input, const ui::world_camera& camera, bool pointer_allowed, std::span<const entt::entity> others = {} )` — 入力を処理する。entity が無効か transform を持たなければ何もしない(つかんでいれば離す)。pointer_allowed が false なら、新しくつかまない(手前の UI の上。つかんでいる間は続ける)
- `void draw( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera, scene::debug_draw& debug ) const` — ハンドルを描く(マウスが乗っている・つかんでいるものは黄色)
- `bool dragging() const noexcept` — ドラッグ中
- `bool wants_pointer() const noexcept` — ポインタを使っている(ハンドルの上にある・ドラッグ中。app::input_layer の関数)
- `bool wants_keyboard() const noexcept` — キーボードを使っている(ドラッグ中。Esc で戻す。カメラにキーを渡さない)
- `platform::cursor_shape cursor() const noexcept` — ポインタの下のハンドルに合うカーソルの形
- `std::optional<ui::rect> text_input_area() const noexcept` — 数を打ち込んでいるときの入力の範囲(IME の位置。無ければ nullopt)
- `bool committed_composition() const noexcept` — このフレームに IME の変換が確定した

<a id="ne-editor-light_probes-h"></a>

## `ne/editor/light_probes.h`

ライトプローブのエディタのツール:

- light_probe_bake_session: ボリュームの全体をベイクして(カメラから遠いブリックも)、すべてのブリックの値を集める(render::light_probe_bake。終わったら save_light_probes() で書く)。
- save_light_probes(): ボリュームの値(render::light_probe_volume_values。ne.light_probes が読み戻したもの)を、元ファイルの .nprobes に書く。読み戻すのは GPU に置いているブリックだけなので、前のファイルが同じ形(配置・大きさ・数)なら、それ以外のブリックは前の値を残す。書いたファイルを ne_cook が変換すると、次に起動したときの初めの値になる(ボリュームの配置・大きさ・数が同じなら、ベイクせずに使う)。
- draw_light_probe_bounds(): ボリュームの範囲の枠だけ(エディタのシーンのパネル)。
- draw_light_probe_volume(): ボリュームの範囲(枠と、環境光へ戻していく端の内側の枠)、ブリック(4³ のプローブ)の境目の格子、プローブの位置の十字を、デバッグ描画の線で描く(インスペクタで選んだボリュームに使う。間隔は ne.light_probes と同じ設定で、シーンのすべてのボリュームから決める)。十字が max_marks、格子の線が max_grid_lines を超える広いボリュームは、カメラから mark_distance の中だけを描く(カメラを渡さなければ省く)。

```cpp
// ゲームスレッド: 読み戻しを頼み、数フレーム後の render_result::outputs の render::light_probe_snapshots を書く
frame.packet.parameters.set( render::light_probe_readback{ ++request } );
if( const auto* probes = rendered.outputs.find<render::light_probe_snapshots>() )
    for( const render::light_probe_snapshot& s : probes->snapshots ) { if( s.values ) { editor::save_light_probes( *s.values, path ); } }
```

### `ne::editor::light_probe_bake_session`(クラス)

```cpp
class light_probe_bake_session
```

ボリュームの全体のベイク。start() で頼み(frame_packet::parameters に render::light_probe_bake を入れる)、毎フレーム receive() に描き終えた結果(render_result::outputs の render::light_probe_bake_results)を渡す

```cpp
if( key_pressed ) { session.start( frame.packet, volume ); }
if( auto done = session.receive( frame.rendered ) ) { if( *done ) { editor::save_light_probes( **done, path ); } }
```

- `void start( app::frame_packet& packet, entt::entity volume )` — ボリューム volume(scene::light_probe_volume のエンティティ)の全体のベイクを始める(前のものは捨てる)
- `std::optional<result<render::light_probe_volume_values>> receive( std::span<const app::render_result> rendered )` — 届いた結果を溜める。全部そろったらボリュームの値(すべてのブリック)を、失敗したらエラーを返す。まだなら nullopt
- `bool active() const noexcept` — ベイク中
- `u32 done() const noexcept` — 終わったブリックの数
- `u32 total() const noexcept` — ベイクするブリックの数

### `ne::editor::light_probe_draw_options`(構造体)

```cpp
struct light_probe_draw_options
```

ライトプローブの線の見せ方(枠・プローブ・色)

- `render::light_probe_settings settings` — ne.light_probes の設定(max_probes・min_spacing・stream_distance で間隔が決まる)
- `std::optional<glm::vec3> camera` — カメラの位置(広いボリュームで、カメラの近くだけを描くとき)
- `float mark_distance = 16.0f` — 広いボリュームで描く範囲(カメラからの距離。メートル)
- `u32 max_marks = 8192` — 十字の数の上限(超えるボリュームは近くだけ。十字 1 つは 6 頂点)
- `u32 max_grid_lines = 4096` — ブリックの格子の線の数の上限(超えるボリュームは近くだけ)

### 関数・定数・型の別名・マクロ

- `std::vector<std::byte> light_probe_source_file( const render::light_probe_volume_values& values, std::span<const std::byte> previous = {} )` — ボリュームの値を元ファイル(ブリックの中身を持つ .nprobes)にする。previous が同じ形(配置・大きさ・数)の元ファイルなら、values に無いブリックはそれを残す。ファイルの GUID は空(ne_cook がメタファイルの GUID に直す)
- `result<void> save_light_probes( const render::light_probe_volume_values& values, const std::filesystem::path& path )` — light_probe_source_file() で path に書く(前のファイルがあれば previous にする)。一時ファイルに書いてから置き換える(書いている途中で止まっても、前のファイルが残る)
- `inline constexpr glm::vec4 light_probe_volume_color = { 0.3f, 0.9f, 1.0f, 1.0f }` — 有効なボリュームの枠の色
- `inline constexpr glm::vec4 light_probe_volume_off_color = { 0.6f, 0.6f, 0.6f, 1.0f }` — 無効なボリュームの枠の色
- `bool draw_light_probe_bounds( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, float width = 1.5f )` — ボリュームの範囲の枠だけ(物の陰でも見える。間隔を使わないので、ne.light_probes の設定は要らない)。描いたら true
- `bool draw_light_probe_volume( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, const light_probe_draw_options& options = {} )` — entity が scene::light_probe_volume と transform を持っていれば描く。描いたら true

<a id="ne-editor-prefab_marks-h"></a>

## `ne/editor/prefab_marks.h`

プレハブの上書きのマーク(インスペクタが使う): 選んだエンティティがプレハブのインスタンスのルートかパーツかと、一番外のルートの上書きの一覧。求めるのは refresh() のときだけ(プレハブを別の registry に作って比べるため、毎フレームは求めない)。比べる元は使い回し、reset_baseline() で捨てる(読み直したプレハブを使うとき)。

```cpp
marks.refresh( registry, components, selected );
if( marks.find( "point_light", "range", scene::prefab_change::set_field ) ) { … マーク … }
```

### `ne::editor::prefab_marks`(クラス)

```cpp
class prefab_marks final : non_copyable
```

プレハブの上書きのマーク(選んだエンティティがプレハブのどこにあたるか)

- `prefab_marks()` — 空で作る
- `void refresh( const entt::registry& registry, const scene::component_registry& components, entt::entity e )` — e の場所を調べ直し、一番外のルートの上書きを求め直す(e が null か、プレハブと関わらなければ空)
- `void clear() noexcept` — マークを消す
- `void reset_baseline()` — 今の上書きを、比べる基準にする
- `const std::optional<scene::prefab_location>& location() const noexcept` — 選んだエンティティのプレハブの中の場所(パーツなら)
- `bool instance_root() const noexcept` — 選んだエンティティがインスタンスのルート
- `entt::entity instance() const noexcept` — 一番外のインスタンスのルート(無ければ null)
- `std::span<const scene::prefab_override> overrides() const noexcept` — 一番外のルートの上書きの一覧
- `const scene::prefab_override* find( std::string_view component, std::string_view field, scene::prefab_change change ) const` — 選んだパーツの上書き(field が空なら項目を問わない。パーツでなければ無し)
- `std::vector<std::string_view> removed_components() const` — 選んだパーツから外したコンポーネント

<a id="ne-editor-selection-h"></a>

## `ne/editor/selection.h`

選んだものの扱い(エディタのツール)。

### `ne::editor::selection`(クラス)

```cpp
class selection
```

選んでいるエンティティ(エディタのツールが分け合う: ヒエラルキー・インスペクタ・ギズモ・クリックで選ぶ・輪郭線)。いくつか選べる。entity() は主(最後に選んだもの。ギズモの中心、インスペクタで見せるもの)。revision() は選んだものが変わるたびに増える(ヒエラルキーは、自分の外で変わったら親を開いて見える所までスクロールする)

- `entt::entity entity() const noexcept` — 最後に選んだエンティティ(無ければ entt::null)
- `std::span<const entt::entity> entities() const noexcept` — 選んだエンティティ(選んだ順。最後が主)
- `bool empty() const noexcept` — 何も選んでいない
- `std::size_t size() const noexcept` — 選んでいる数
- `bool contains( entt::entity e ) const noexcept` — e を選んでいる
- `void select( entt::entity e )` — e だけを選ぶ(entt::null なら空にする)
- `void toggle( entt::entity e )` — あれば外し(主なら残りの最後が主)、無ければ足して主にする(Ctrl+クリック)
- `void add( entt::entity e )` — 足して主にする(選んでいれば主にするだけ)
- `void set( std::span<const entt::entity> chosen_entities, entt::entity chosen_primary = entt::null )` — chosen_entities を選ぶ(並びの順。重なりと null は除く)。chosen_primary が含まれればそれを、無ければ最後を主にする
- `void clear()` — 選択を外す
- `void validate( const entt::registry& registry )` — 消されたエンティティを選択から外す(毎フレーム、ツールを動かす前に呼ぶ)
- `std::vector<entt::entity> roots( const entt::registry& registry ) const` — 動かす・消す・複製するもの: 選んだもののうち、先祖を選んでいないもの(選んだ順)
- `u64 revision() const noexcept` — 選択を変えた回数(変わったかを見分ける)

### 関数・定数・型の別名・マクロ

- `std::vector<entt::entity> outline_targets( const entt::registry& registry, entt::entity selected )` — 選んだものの輪郭線(描画の機能 ne.outline、render::selection_outline)で光らせるエンティティ: selected と、その子孫のうちメッシュを持つもの(プレハブのルートや親のグループを選べば、中の物がまとめて光る)。selected が無ければ空
- `std::vector<entt::entity> outline_targets_of( const entt::registry& registry, const selection& selected )` — 輪郭を描くエンティティ(outline_targets() を選んだもの全部に。重なりは 1 つ)

<a id="ne-editor-selection_picker-h"></a>

## `ne/editor/selection_picker.h`

3D の画面でクリックしてエンティティを選ぶ(エディタのツール)。

```cpp
// ゲームスレッドで毎フレーム。input は手前の UI とギズモが使った分を消したもの(focus.game_input())
picker.update( registry, components, frame.focus.game_input(), camera, frame.packet.parameters );
for( const app::render_result& r : frame.rendered )
    if( auto chosen = picker.receive( registry, r.outputs, inspector.selected() ) ) inspector.select( *chosen );
// 選んだものを光らせる(ne/editor/selection.h、描画の機能 ne.outline)
frame.packet.parameters.set( render::selection_outline{ editor::outline_targets( registry, inspector.selected() ) } );
```

- 左ボタンを押して、ほとんど動かさずに離したらクリック(ドラッグは選ばない)。右ボタンを押している間(カメラ)も選ばない
- メッシュは GPU で画素単位に当てる(描画の機能 ne.pick。結果は数フレーム後に receive() に届く)。メッシュの無い、場所だけのもの(component_traits::marker のコンポーネントを持つもの。光・カメラ・音など)は、画面の上の位置から icon_radius 以内なら候補にし、メッシュと近い方(カメラから)を選ぶ
- プレハブ: 最初のクリックは一番外のインスタンスのルートを選ぶ。すでに同じインスタンスの中(ルートかパーツ)を選んでいれば、クリックしたウィジェットを選ぶ。Alt を押しながらなら、いつもクリックしたものを選ぶ
- Ctrl を押しながらのクリックは additive()(エディタは選んだものに足す・外す)
- 何も無い所をクリックすると、選びを外す(entt::null を返す)。新しいクリックは、届いていない前のクリックを捨てる

### `ne::editor::picker_options`(構造体)

```cpp
struct picker_options
```

クリックで選ぶときの設定

- `float click_distance = 4.0f` — 押してから離すまでにこれより動いたらドラッグ(物理ピクセル)
- `float icon_radius = 10.0f` — 光とカメラを当てる半径(論理ピクセル。camera.scale を掛ける)

### `ne::editor::selection_picker`(クラス)

```cpp
class selection_picker final : non_copyable
```

3D の画面でクリックしたエンティティを選ぶ(GPU のピッキングを頼み、結果を selection に反映する)

- `explicit selection_picker( picker_options options = {} )` — 設定を受け取って作る
- `void update( const entt::registry& registry, const scene::component_registry& components, const platform::input_state& input, const ui::world_camera& camera, render::view_parameters& parameters, entt::entity skip = entt::null )` — クリックしたら parameters(frame_packet::parameters)の render::picking に要求を足す。skip はアプリのカメラ(候補にしない)
- `std::optional<entt::entity> receive( const entt::registry& registry, const render::view_outputs& outputs, entt::entity current )` — 描画の結果(render_result::outputs の render::pick_hits)を受け取る。待っていたクリックの結果なら、選ぶもの(何も無ければ entt::null)を返す。current は今選んでいるもの
- `bool waiting() const noexcept` — GPU のピックの結果を待っている
- `bool additive() const noexcept` — 最後に receive() が返したクリックで Ctrl を押していた(選んだものに足す・外す)

### 関数・定数・型の別名・マクロ

- `entt::entity prefab_aware_selection( const entt::registry& registry, entt::entity hit, entt::entity current, bool exact = false )` — クリックで当たったもの hit から、選ぶものを決める(プレハブのルートからパーツへ。selection_picker と同じ決まり)

<a id="ne-editor-text_catalog-h"></a>

## `ne/editor/text_catalog.h`

ツール(ランチャーとエディタ)のテキストの翻訳。テキストはキーで引き、表は言語ごとに足す。

```cpp
text_catalog texts;
texts.add( "ja", japanese );   // text_entry の表(static に置く。文字列は catalog より長く生かす)
texts.add( "en", english );
texts.set_language( "ja-JP" );   // 表の言語のうち一番合うもの(詳しいタグから)。無ければ英語
texts( "nav.projects" );                     // 今の言語 → 英語 → キーそのもの
texts.format( "status.building", name );     // テキストを std::format の書き方として使う({} を埋める)
```

文書(ui::document)の文字は ui::document_localizer( doc, texts ): .nui に "@キー" と書いた文字の要素を覚え、言語が変わると書き直す(ゲームの UI の ui::string_table と同じ仕組み。text_catalog は ui::text_lookup)。

### `ne::editor::text_entry`(構造体)

```cpp
struct text_entry
```

テキスト 1 つ(キーと文)

- `std::string_view key` — キー
- `std::string_view text` — 文

### `ne::editor::text_catalog`(クラス)

```cpp
class text_catalog final : public ui::text_lookup, non_copyable
```

言語ごとのテキストの表(キーで引く)

- `static constexpr std::string_view fallback_language = "en"` — 表に無いときに使う言語
- `void add( std::string_view language_name, std::span<const text_entry> entries )` — language(BCP 47)の表に足す(同じキーは後のものが勝つ)
- `void set_language( std::string_view language_name )` — 使う言語(BCP 47)。表の言語のうち一番合うもの(language_fallbacks() の詳しいタグから)。無ければ英語。変えると version() が増える
- `const std::string& language() const noexcept` — 今の言語(表が無ければ空)
- `std::vector<std::string_view> languages() const` — 表のある言語(足した順)
- `std::string_view text( std::string_view key ) const noexcept` — キーのテキスト(今の言語 → 英語 → キーそのものの順に探す)
- `std::string_view operator()( std::string_view key ) const noexcept` — 今の言語のテキスト(無ければ fallback_language、それも無ければキー)
- `std::span<const std::string_view> keys( std::string_view tag ) const noexcept` — その言語の表のキー(足した順)
- `template <class... Args> std::string format( std::string_view key, const Args&... args ) const` — テキストに引数を入れる(std::format の形)
- `std::optional<std::string_view> find( std::string_view key ) const override` — ui::text_lookup: 今の言語 → 英語 → 無し
- `u64 version() const noexcept override` — 表か言語を変えた回数

<a id="ne-editor-user_settings-h"></a>

## `ne/editor/user_settings.h`

ツール(ランチャーとエディタ)の、使う人ごとの設定。%LOCALAPPDATA%\ne\settings.txt(platform::user_data_directory())に置き、ランチャーの「設定」で変える。エディタは起動するときに読む。

ファイルは「キー = 値」の行(# で始まる行と空行は飛ばす)。読めない値はログに出して既定にし、知らないキーはそのまま書き戻す(新しいバージョンのツールが足した設定を、古いバージョンが消さないように)。

```cpp
language = ja                 UI の言語(BCP 47)。無いか空なら OS の言語
ui_scale = 1.25               UI の大きさ(ui_scales のどれか。DPI に掛ける)
project_folder = C:/games     新しいプロジェクトを置く場所の既定(無いか空なら最近のプロジェクトの親)
assets_view = tree            エディタのアセットのパネルの見せ方(tree / icons)
code_editor = visual_studio   ランチャーの「… で開く」で使う IDE(visual_studio / vscode)
project_order = recent        ランチャーのプロジェクトの一覧の並べ方(recent: 最近使った順 / name: 名前順)
preview_volume = 0.8          エディタの音のタブの試聴の音量(0〜1)
preview_muted = false         試聴をミュートする
```

### `ne::editor::code_editor`(列挙)

```cpp
enum class code_editor : u8
```

コードを開くエディタ

- `visual_studio` — Visual Studio
- `vscode` — Visual Studio Code

### `ne::editor::project_order`(列挙)

```cpp
enum class project_order : u8
```

プロジェクトの一覧の並べ方

- `recent` — 最近開いた順
- `name` — 名前の順

### `ne::editor::user_settings`(構造体)

```cpp
struct user_settings
```

使う人ごとの設定

- `std::string language` — 表示の言語(空なら OS の言語)
- `float ui_scale = 1.0f` — UI の倍率
- `std::filesystem::path project_folder` — 新しいプロジェクトを作るフォルダ(空なら最近のプロジェクトの親)
- `bool assets_icons = false` — アセットのパネルをアイコンのセルで見せる(false なら一覧)
- `code_editor ide = code_editor::visual_studio` — コードを開くエディタ
- `project_order order = project_order::recent` — プロジェクトの一覧の並べ方
- `float preview_volume = 1.0f` — アセットのプレビューの音量(0〜1)
- `bool preview_muted = false` — プレビューの音を消す
- `std::vector<std::pair<std::string, std::string>> unknown` — 知らないキーと値(そのまま書き戻す)

### 関数・定数・型の別名・マクロ

- `inline constexpr std::array<float, 5> ui_scales = { 0.9f, 1.0f, 1.1f, 1.25f, 1.5f }` — 選べる UI の倍率
- `std::filesystem::path user_settings_path()` — <platform::user_data_directory()>/settings.txt(置き場が無ければ空)
- `user_settings load_user_settings( const std::filesystem::path& file )` — 使う人ごとの設定を読む(ファイルが無ければ既定の設定)
- `result<void> save_user_settings( const std::filesystem::path& file, const user_settings& settings )` — 使う人ごとの設定を書く
- `void update_user_settings( const std::function<void( user_settings& )>& change )` — 設定のファイルを読み直し、change で変えて書く(ランチャーやほかのツールが書いたものを消さないように。書けなければログに出す)
- `std::string effective_language( const user_settings& settings, std::string_view os_language )` — 使う UI の言語: settings.language か、空なら os_language(platform::ui_language())
