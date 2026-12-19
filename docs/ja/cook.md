# cook — アセットの変換(ne_cook)

アセットの変換(cook)。コマンドラインの `ne_cook` と、エディタ(取り込んだもの・新しく作ったものを、その場で変換する)が使う。ライブラリは `ne_cook` と、GPU で環境をベイクする `ne_cook_gpu`。

- `cook.h`: 元のアセットのフォルダを変換し、変換済みのフォルダと一覧を作る。変わっていないものは飛ばす(キーファイルで判定)。
- `model_folder.h`: モデル(`.gltf`・`.glb`・`.fbx`)を取り込み、マテリアル(`Materials/*.nmat`)・画像のメタファイル・メタファイルの `material.<名前>` を作る。
- `mesh_settings.h` / `sound_import.h`: メタファイルの変換の設定(LOD・ライトマップの UV・音の品質など)と、元ファイルを調べること。
- `environment_baker.h` / `gpu_environment_baker.h`: HDR のパノラマから、環境光(プリフィルタしたキューブマップと SH)を作る。

## ヘッダー

- [`ne/cook/cook.h`](#ne-cook-cook-h) — アセットの変換(cook)
- [`ne/cook/environment_baker.h`](#ne-cook-environment_baker-h) — 環境マップのベイク
- [`ne/cook/gpu_environment_baker.h`](#ne-cook-gpu_environment_baker-h) — GPU で環境をベイクする
- [`ne/cook/mesh_settings.h`](#ne-cook-mesh_settings-h) — モデルの変換の設定と、元ファイルを調べること
- [`ne/cook/model_folder.h`](#ne-cook-model_folder-h) — モデルの取り込みとモデルのフォルダ
- [`ne/cook/sound_import.h`](#ne-cook-sound_import-h) — 音の元ファイルのデコードと変換の設定

<a id="ne-cook-cook-h"></a>

## `ne/cook/cook.h`

アセットの変換(cook)。コマンドラインツール ne_cook と、エディタ(取り込んだもの・新規作成したものをその場で変換する)が使う。

- 環境(HDR のパノラマ .hdr / .exr)は cook_options::environment で変換する(GPU を使う。無ければ失敗する。変更が無く変換を省略できるときは要らない)
- 元ファイル(glTF・FBX など)の隣にメタファイル(<元ファイル>.nmeta)を置き、GUID と変換設定を保存する。メタファイルが無ければ作成する。メタファイルは元ファイルと一緒にバージョン管理する。
- 画像(PNG・JPEG・TGA・BMP)は単体のテクスチャ(.ntex、種類 "texture")。用途はメタファイルの usage(base_color・normal・orm・emissive)。
- モデル(glTF・FBX)は 1 つのメッシュ(.nmesh、種類 "mesh"。GUID はモデルのメタファイルのもの)。スケルトンとアニメーションは子アセット(cooked_asset::sub_assets)として一緒に作る。マテリアルとテクスチャは取り込み(ne/cook/model_folder.h)で置いた.nmat と画像で、それぞれ単体で変換する。
- 進み具合: cook_options::progress を、変換のスレッドから段階ごとに呼ぶ(fraction は戻らず、変換できたら最後に 1)。
- 出力は <output_dir>/<GUID>.<拡張子>。元ファイル・メタファイル・変換処理のバージョンが前回と同じなら変換を省略する(<output_dir>/.cache/<GUID>.key で判定)。

### `ne::cook::cook_stage`(列挙)

```cpp
enum class cook_stage : u8
```

変換の段階(今していること)

- `read` — 元ファイルを読んでいる
- `animation` — スケルトンとアニメーションを変換している
- `build` — メッシュ(LOD)・音を作っている
- `write` — 変換済みのファイルを書き出している

### `ne::cook::cook_progress`(構造体)

```cpp
struct cook_progress
```

変換の進み具合(今のアセットと段階)

- `float fraction = 0.0f` — 1 つの元ファイルの中の進み具合(0〜1)
- `cook_stage stage = cook_stage::read` — 今の段階(読む・変換する・書く)

### `ne::cook::cook_options`(構造体)

```cpp
struct cook_options
```

変換の設定

- `std::filesystem::path source_root` — 元ファイルのフォルダ(一覧に書く相対パスの基準)
- `std::filesystem::path output_dir` — 変換済みのファイルを書き出すフォルダ
- `bool force = false` — キャッシュを無視して必ず変換する
- `environment_baker* environment = nullptr` — 環境のベイク(ne/cook/environment_baker.h。持たない)
- `std::function<void( const cook_progress& )> progress` — 進み具合を知らせる関数(変換のスレッドから呼ぶ。無ければ知らせない)

### `ne::cook::cooked_asset`(構造体)

```cpp
struct cooked_asset
```

変換した(または飛ばした)アセット 1 つ

- `guid id` — アセットの GUID
- `std::string type` — アセットの種類("mesh" など)
- `std::string output_file` — 変換済みのファイル(output_dir からの相対パス)
- `std::string source` — source_root からの相対パス(区切りは '/')
- `bool skipped = false` — 変わっていないので変換を省いた
- `std::vector<cooked_asset> sub_assets` — 一緒に作ったアセット(モデルのスケルトン・アニメーション、ライトプローブのブリック。source は "<元ファイル>#<名前>")

### `ne::cook::cook_summary`(構造体)

```cpp
struct cook_summary
```

変換の結果のまとめ

- `std::vector<cooked_asset> assets` — 変換したアセット(一覧に載るもの)
- `u32 cooked = 0` — 変換した数
- `u32 skipped = 0` — 変わっていないので飛ばした数
- `u32 failed = 0` — 失敗した数

### 関数・定数・型の別名・マクロ

- `result<cooked_asset> cook_asset( const std::filesystem::path& source, const cook_options& options )` — アセットを 1 つ変換する(エディタでの読み込み時など)
- `cook_summary cook_assets( std::span<const std::filesystem::path> sources, const cook_options& options )` — 複数のアセットを変換し、成功したものを output_dir/asset_manifest.txt に書き出す(子アセットも項目にする)。1 つでも失敗した場合はマニフェストを書かない(次回のビルドで再実行させるため)。
- `std::vector<std::filesystem::path> source_dependencies( const std::filesystem::path& source )` — 元ファイルの変換が読むファイル(元ファイル・メタファイル・モデルの .bin など)。ビルドの依存(ne_cook --depfile)に使う
- `asset::asset_entry manifest_entry( const cooked_asset& cooked, const std::filesystem::path& output_dir )` — 変換したもの 1 つ(sub_assets は含まない)のマニフェストの項目(path は output_dir の下)

<a id="ne-cook-environment_baker-h"></a>

## `ne/cook/environment_baker.h`

環境マップのベイク: HDR のパノラマ(正距円筒)から、GGX でプリフィルタしたキューブマップ(BC6H)と照度の SH を作る。cook は環境(.hdr / .exr)をこれで変換する(cook_options::environment)。重いので実装は GPU(gpu_environment_baker.h)。

向きは ne の向き(右手系・Y が上・-Z が前)。パノラマの中央が -Z、右へ行くと +X、上端が +Y(u = 0.5 + atan2( x, -z ) ÷ 2π、v = acos( y ) ÷ π)。出力の並びと向きは ne/asset/environment_format.h

### `ne::cook::panorama_image`(構造体)

```cpp
struct panorama_image
```

線形 RGB の HDR 画像(行は上から。width × height × 3 の float)

- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `std::vector<float> rgb` — 画素の値(RGB の順)

### `ne::cook::environment_bake_settings`(構造体)

```cpp
struct environment_bake_settings
```

環境マップのベイクの設定(キューブマップの大きさ・サンプル数など)

- `u32 face_size = 256` — キューブマップの面の一辺(2 の累乗、16〜2048)。mip は 4 × 4 まで
- `u32 sample_count = 256` — プリフィルタで 1 画素あたりに取るサンプルの数
- `bool high_quality = true` — BC6H で 2 つの区画のモードも試す(遅いが品質が良い)

### `ne::cook::baked_environment`(構造体)

```cpp
struct baked_environment
```

ベイクの結果(プリフィルタしたキューブマップの mip と照度の SH)

- `u32 face_size = 0` — キューブマップの 1 面の大きさ(ピクセル)
- `u32 mip_count = 0` — mip の数
- `std::vector<std::byte> cube` — BC6H。面ごとに mip 0 から(environment_format の ECUB の並び)
- `std::array<std::array<float, 3>, 9> sh = {}` — 照度 ÷ π の SH(rgb。基底は ne/interop/sh.h)

### `ne::cook::environment_baker`(クラス)

```cpp
class environment_baker
```

環境マップのベイクのインターフェース(実装は CPU と GPU)

- `virtual result<baked_environment> bake( const panorama_image& panorama, const environment_bake_settings& settings ) = 0` — パノラマから環境光をベイクする
- `virtual u64 version() = 0` — ベイクの中身のバージョン(シェーダーが変われば変わる。変換のキャッシュキーに混ぜる。読めなければ 0)
- `virtual result<std::vector<std::byte>> bake_brdf_lut() = 0` — split-sum の BRDF の表(ne/asset/brdf_lut_format.h の大きさと見本の数。R16G16_FLOAT を行ごとに詰めたもの)

### 関数・定数・型の別名・マクロ

- `constexpr u32 environment_mip_count( u32 face_size ) noexcept` — 面の一辺から mip の数を求める(4 × 4 まで)

<a id="ne-cook-gpu_environment_baker-h"></a>

## `ne/cook/gpu_environment_baker.h`

GPU(rhi の compute)で環境をベイクする environment_baker(ライブラリ ne_cook_gpu)。シェーダーは <shader_directory>/ne_cook.*.cso(tools/cook/shaders/)。

- 1 回のベイクは gpu_runner::run() 1 回(記録して送り、GPU が終えたら読み戻す)
- runner を渡さなければ、最初のベイクのときに自分のデバイスを作る(ne_cook_cli)。エディタは app::gpu_work で描画スレッドに記録させる runner を渡す(D3D12 のデバイスはアダプターごとに 1 つなので、2 つ目の rhi::device を作らない)

### `ne::cook::gpu_runner`(クラス)

```cpp
class gpu_runner
```

GPU で作業を 1 つ動かすインターフェース

- `virtual result<rhi::device*> device() = 0` — 使うデバイス(初めて呼んだときに作ってよい。作れなければエラー)
- `virtual result<void> run( function_ref<void( rhi::command_context& )> record ) = 0` — record に記録させて送り、GPU が終えるまで待つ。record は compute キューで使えるものだけを記録する(compute キューで動かす runner もあるので。描画・レンダーパスと、ピクセルシェーダーの状態への遷移は使わない)

### 関数・定数・型の別名・マクロ

- `std::unique_ptr<gpu_runner> make_frame_runner( rhi::device& device )` — device の上で、フレームを 1 つ使って動かす runner(begin_frame() → end_frame() → wait_idle()。描画のフレームの外から使う。device は持たない)
- `std::unique_ptr<environment_baker> make_gpu_environment_baker( std::filesystem::path shader_directory, std::unique_ptr<gpu_runner> runner = {} )`

<a id="ne-cook-mesh_settings-h"></a>

## `ne/cook/mesh_settings.h`

メタファイルのモデルの変換の設定と、モデルの元ファイルを調べること。ne_cook がメッシュ(.nmesh)を作るのと、エディタのモデルのタブ(変換の設定)が使う

```cpp
optimize = true            重複頂点の統合、頂点キャッシュ・オーバードロー・頂点フェッチの最適化
lod_count = 4              LOD の数(1〜8。1 なら作らない)
lod_reduction = 0.5        LOD ごとに三角形の数をこの割合にする(0.05〜0.95)
lightmap_uv = none         ライトマップの UV: none(作らない)・auto(xatlas で展開)・source(元のファイルの 2 つ目の UV)。
                           無ければ none。スキンのあるメッシュには作れない
lightmap_resolution = 256  ライトマップの UV を並べる解像度(32〜4096)
```

### `ne::cook::lightmap_uv_mode`(列挙)

```cpp
enum class lightmap_uv_mode
```

ライトマップの UV の作り方

- `none` — 作らない
- `automatic` — xatlas で展開する(メタファイルでは auto)
- `source` — 元のファイルの 2 つ目の UV をそのまま使う

### `ne::cook::mesh_settings`(構造体)

```cpp
struct mesh_settings
```

メタファイルのモデルの変換の設定

- `bool optimize = true` — 頂点の並びを最適化する(meshoptimizer)
- `u32 lod_count = 4` — LOD の数(元のメッシュを含む)
- `float lod_reduction = 0.5f` — LOD ごとに三角形を減らす割合
- `lightmap_uv_mode lightmap_uv = lightmap_uv_mode::none` — ライトマップの UV の作り方(なし・自動・元ファイル)
- `u32 lightmap_resolution = 256` — ライトマップの解像度(ピクセル)

### `ne::cook::model_probe`(構造体)

```cpp
struct model_probe
```

モデルの元ファイル(glTF・FBX)の中身のうち、変換の設定を選ぶのに要るもの

- `bool second_uv = false` — 2 つ目の UV がある(lightmap_uv = source にできる)
- `bool skinned = false` — スキンがある(ライトマップの UV は作れない)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 min_lod_count = 1` — LOD の数の下限
- `inline constexpr u32 max_lod_count = 8` — LOD の数の上限
- `inline constexpr float min_lod_reduction = 0.05f` — LOD ごとの割合の下限
- `inline constexpr float max_lod_reduction = 0.95f` — LOD ごとの割合の上限
- `inline constexpr u32 min_lightmap_resolution = 32` — ライトマップの解像度の下限
- `inline constexpr u32 max_lightmap_resolution = 4096` — ライトマップの解像度の上限
- `result<mesh_settings> read_mesh_settings( const asset::meta_file& meta )` — 範囲の外の数は範囲に収める。lightmap_uv の分からない値はエラー
- `void write_mesh_settings( asset::meta_file& meta, const mesh_settings& settings, asset::meta_keys keys = asset::meta_keys::as_needed )` — 書く(ほかのキーは残す。as_needed なら、ライトマップのキーは作るときか書いてあったときだけ)
- `std::string_view lightmap_uv_text( lightmap_uv_mode mode ) noexcept` — メタファイルに書く名前(none・auto・source)
- `result<model_probe> probe_model( const std::filesystem::path& source )` — 元ファイルを読んで調べる(ファイルを全部読むので重い。ワーカーで呼ぶ)

<a id="ne-cook-model_folder-h"></a>

## `ne/cook/model_folder.h`

モデル(.gltf・.glb・.fbx)の取り込みと、モデルのフォルダ(エディタの取り込みと ne_cook --import が使う)。

```cpp
auto imported = cook::import_model( source_root, "models", "D:/download/plaza.gltf" );
// models/plaza/plaza.gltf(と .bin)、models/plaza/Textures/*.png、models/plaza/Materials/*.nmat(どれもメタファイル付き)
```

import_model():

- <folder>/<名前>/ を作り(あれば "<名前> (2)" …)、モデルと .bin をコピーする(.bin は .gltf からの相対の場所のまま。フォルダの外を指すなら失敗)
- 画像は Textures/ に置く: 外の画像はコピー、埋め込み(data:・bufferView)は書き出す。.gltf は画像の URI を Textures/ に書き換える。.glb・.fbx は中身を変えない(埋め込みの画像は続く update_model_folder() が書き出す。FBX の外の画像はコピーする)
- 続けて update_model_folder()。コピーした画像でマテリアルが使わないもの(AO だけの画像など)もテクスチャのアセットにする(用途は既定)。途中で失敗したら、作ったフォルダを消す

update_model_folder(): 置いてあるモデルの隣に、足りないものを足す(取り込み直しにも使う)。すでにあるものは変えない。

```cpp
エディタは変換の前に呼ぶ(asset_cooker。手で置いたモデルも)。ビルドの変換(cook)は元ファイルを書かないので呼ばない
(メタファイルに material.<名前> が無ければ既定のマテリアルにし、警告する)
```

- モデルのメタファイルが無ければ作る
- マテリアルごとに Materials/<名前>.nmat(値とテクスチャの GUID)を書き、モデルのメタファイルに material.<名前> = GUID を書く。書いてある名前はそのまま(.nmat も書かない)。名前はマテリアルの名前(無ければ material_<番号>、重なれば _2 …。= と # は _)
- マテリアルが使う画像はテクスチャのアセット: 元ファイルの置き場の中の画像はそのまま、外の画像と埋め込みは Textures/ に置く(同じ名前のファイルがあれば使う)。メタファイルが無ければ、最初に使ったときの用途で書く(違う用途にも使っていれば警告)
- ORM は metallic-roughness の画像 1 枚(AO が別の画像なら AO は使わない。AO だけなら ORM は無し。どちらも警告)
- 見つからない・読めない形式の画像のテクスチャは無し(警告)
- マテリアルの値とテクスチャにできなかったもの(glTF のシーンとクリアコートの両方、テクスチャごとに違う UV の変換、FBX の別々の粗さと金属度の画像など)は、そのマテリアルの .nmat を書くときに warnings に足す(「<モデル>: マテリアル <キー>: <理由>」)。ログには書かない(取り込みを呼んだ側が知らせる)
- 途中で失敗したら、それまでに書いたものを消す

### `ne::cook::model_folder_changes`(構造体)

```cpp
struct model_folder_changes
```

モデルのフォルダの取り込みで変わったもの(作った・書き直したファイル)

- `std::string model` — モデルの名前(元ファイルのフォルダからの名前)
- `std::vector<std::string> files` — 新しく置いた元ファイル(取り込みならモデルが先頭。.bin・画像・.nmat)
- `std::vector<asset::asset_entry> entries` — 新しく書いたメタファイルの項目(path は空: 変換待ち)
- `std::vector<std::filesystem::path> used` — 読んだ外のファイル(取り込む元のモデル・.bin・画像)
- `std::vector<std::string> warnings` — 知らせること(ログには書いていない)

### 関数・定数・型の別名・マクロ

- `result<model_folder_changes> import_model( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file )` — 外の file を source_root の下の folder("" はルート)へ取り込む
- `result<model_folder_changes> update_model_folder( const std::filesystem::path& source_root, std::string_view model )` — source_root の中のモデル model(元ファイルの置き場からの名前)のフォルダに足りないものを足す
- `std::vector<std::string> material_keys( std::span<const std::string> names )` — material.<名前> のキーにするマテリアルの名前(ファイルの並び。無ければ material_<番号>、重なれば _2 …。= と # と制御文字は _、前後の空白は除く)

<a id="ne-cook-sound_import-h"></a>

## `ne/cook/sound_import.h`

音の元ファイル(WAV / FLAC / MP3 / OGG Vorbis)のデコードと、メタファイルの変換の設定。ne_cook が .nsound を作るのと、エディタの音のタブ(波形・試聴・設定)が使う

### `ne::cook::pcm_sound`(構造体)

```cpp
struct pcm_sound
```

デコードした音(チャンネルを交互に並べた 16bit の PCM)

- `u32 sample_rate = 0` — サンプリング周波数(Hz)
- `u32 channels = 0` — チャンネルの数
- `std::vector<i16> samples` — サンプル(チャンネルを交互に並べたもの)
- `std::optional<u64> loop_start` — 元のファイルにあったループの位置(OGG の LOOPSTART / LOOPLENGTH。フレーム)
- `std::optional<u64> loop_length` — 元ファイルのループの長さ(フレーム。あれば)
- `u64 frame_count() const noexcept` — フレームの数(サンプルの数 ÷ チャンネルの数)

### `ne::cook::sound_settings`(構造体)

```cpp
struct sound_settings
```

メタファイルの音の変換の設定

```cpp
stream = true        Ogg Vorbis で入れ、実行時に少しずつデコードする(BGM など長い音)
quality = 0.4        Vorbis の品質(-0.1〜1.0)
loop_start = 22050   ループの範囲(フレーム)。無いか空なら自動(resolve_loop())
loop_end = 66150
```

- `bool stream = false` — ストリーミングで鳴らす(Ogg Vorbis に変換する)
- `float quality = 0.4f` — Ogg Vorbis の品質(0〜1)
- `std::optional<u64> loop_start` — ループの始まり(フレーム)
- `std::optional<u64> loop_end` — ループの終わり(フレーム)

### `ne::cook::sound_loop`(構造体)

```cpp
struct sound_loop
```

ループの範囲 [start, end)(フレーム)

- `u64 start = 0` — ループの始まり(フレーム)
- `u64 end = 0` — ループの終わり(フレーム。含まない)

### 関数・定数・型の別名・マクロ

- `result<pcm_sound> decode_sound( std::span<const std::byte> data, std::string_view extension )` — ファイルの中身をデコードする。extension は小文字で "." 付き(".wav" など)。3 チャンネル以上はステレオに混ぜる
- `result<sound_settings> read_sound_settings( const asset::meta_file& meta )` — メタファイルの音の設定を読む(品質が範囲の外・フレームの数でない値はエラー)
- `void write_sound_settings( asset::meta_file& meta, const sound_settings& settings )` — 書く(ほかのキーは残す。自動は、書いてあれば空の値にする)
- `sound_loop resolve_loop( const pcm_sound& sound, std::optional<u64> loop_start, std::optional<u64> loop_end ) noexcept` — 設定(メタファイルの loop_start / loop_end。無いか loop_end が 0 なら自動)から決めるループの範囲。自動は元のファイルの LOOPSTART / LOOPLENGTH(loop_start を書いたときは end に使わない)、それも無ければ 0 と最後。範囲は検証しない
- `bool is_sound_extension( std::string_view extension ) noexcept` — 変換できる音の拡張子(小文字で "." 付き)
