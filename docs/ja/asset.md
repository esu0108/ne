# asset — アセットの形式と読み込み

アセットの形式(変換済みのファイル)と、読み込みの土台。

**元ファイルと変換済みファイル**

- 元ファイル(`.gltf`・`.png`・`.wav` など)の隣には、メタファイル `<元ファイル>.nmeta`(GUID と変換の設定)を置く(`meta_file.h`)。
- `ne_cook` が元ファイルを変換済みファイル(`.nmesh`・`.ntex`・`.nsound` など)にし、一覧 `asset_manifest.txt` を書く。ゲームは `asset_database` で、GUID か元ファイルの名前から変換済みファイルを引く。
- 拡張子の文字列は `extensions.h` の定数を使う。

**読み込み**

- `asset<T>` は参照カウント付きの強参照で、状態は loading / ready / failed (`asset.h`)。中身は ready になってからだけ読める。
- `asset_loader` が、ファイルの読み込みと前処理をワーカーで、最終処理を所有スレッドの `update()` で行う。同じ GUID は 1 回だけ読み、全参照で共有する(`asset_loader.h`)。
- GPU に送らないアセット(音・スケルトン・クリップ)は `file_assets.h`、GPU へ送るものは `render` の `mesh_assets` / `texture_assets`。

**形式**: 各 `*_format.h` が変換済みファイルの形式、`*_file.h` がコピーせずに読むビューと書き出し。バージョンのある形式は、今のバージョンが 1。

## ヘッダー

- [`ne/asset/animation_file.h`](#ne-asset-animation_file-h) — .nanim の書き出しと読むビュー
- [`ne/asset/animation_format.h`](#ne-asset-animation_format-h) — アニメーションのクリップ(.nanim)の形式
- [`ne/asset/asset.h`](#ne-asset-asset-h) — 参照カウント付きのアセット参照とストレージ
- [`ne/asset/asset_database.h`](#ne-asset-asset_database-h) — 変換済みアセットの一覧(asset_manifest.txt)
- [`ne/asset/asset_loader.h`](#ne-asset-asset_loader-h) — アセットの非同期の読み込みの土台
- [`ne/asset/asset_references.h`](#ne-asset-asset_references-h) — コードの中のアセットの名前を探す
- [`ne/asset/brdf_lut_format.h`](#ne-asset-brdf_lut_format-h) — 環境光の BRDF の表の形式
- [`ne/asset/chunk_file.h`](#ne-asset-chunk_file-h) — チャンクで構成するファイルの共通の形
- [`ne/asset/ddgi_file.h`](#ne-asset-ddgi_file-h) — .nddgi と .nddgibrick の読み書き
- [`ne/asset/ddgi_format.h`](#ne-asset-ddgi_format-h) — DDGI の形式
- [`ne/asset/environment_file.h`](#ne-asset-environment_file-h) — .nibl を読むビュー
- [`ne/asset/environment_format.h`](#ne-asset-environment_format-h) — 環境(.nibl)の形式
- [`ne/asset/extensions.h`](#ne-asset-extensions-h) — ne のファイルの拡張子
- [`ne/asset/file_assets.h`](#ne-asset-file_assets-h) — ファイルを読むだけで使えるアセットのストレージ
- [`ne/asset/font_format.h`](#ne-asset-font_format-h) — フォント(.nfont)の形式
- [`ne/asset/gltf_references.h`](#ne-asset-gltf_references-h) — .gltf が参照するファイルと URI の書き換え
- [`ne/asset/irradiance_volume_file.h`](#ne-asset-irradiance_volume_file-h) — .nirvol の読み書き
- [`ne/asset/irradiance_volume_format.h`](#ne-asset-irradiance_volume_format-h) — 照度のボリューム(.nirvol)の形式
- [`ne/asset/lightmap_file.h`](#ne-asset-lightmap_file-h) — .nlmap の読み書き
- [`ne/asset/lightmap_format.h`](#ne-asset-lightmap_format-h) — ライトマップ(.nlmap)の形式
- [`ne/asset/material_file.h`](#ne-asset-material_file-h) — マテリアルのファイル(.nmat)
- [`ne/asset/material_format.h`](#ne-asset-material_format-h) — マテリアルの値
- [`ne/asset/memory_assets.h`](#ne-asset-memory_assets-h) — 手元の値をそのままアセットにするストレージ
- [`ne/asset/mesh_data.h`](#ne-asset-mesh_data-h) — 実行中に作るメッシュの形と、.nmesh の中身への変換
- [`ne/asset/mesh_file.h`](#ne-asset-mesh_file-h) — .nmesh を読むビュー
- [`ne/asset/mesh_format.h`](#ne-asset-mesh_format-h) — メッシュ(.nmesh)の形式
- [`ne/asset/meta_file.h`](#ne-asset-meta_file-h) — メタファイル(.nmeta)の読み書き
- [`ne/asset/radiance_hdr.h`](#ne-asset-radiance_hdr-h) — Radiance HDR(.hdr)を書く
- [`ne/asset/runtime_settings_file.h`](#ne-asset-runtime_settings_file-h) — ランタイム設定のファイル(runtime.nrs)
- [`ne/asset/shading_models.h`](#ne-asset-shading_models-h) — シェーディングモデルの値の表
- [`ne/asset/skeleton_file.h`](#ne-asset-skeleton_file-h) — .nskel の書き出しと読むビュー
- [`ne/asset/skeleton_format.h`](#ne-asset-skeleton_format-h) — スケルトン(.nskel)の形式
- [`ne/asset/sound_file.h`](#ne-asset-sound_file-h) — .nsound を読むビュー
- [`ne/asset/sound_format.h`](#ne-asset-sound_format-h) — 音(.nsound)の形式
- [`ne/asset/source_types.h`](#ne-asset-source_types-h) — 変換できる元ファイルの拡張子とアセットの種類
- [`ne/asset/texture_file.h`](#ne-asset-texture_file-h) — .ntex を読むビュー
- [`ne/asset/texture_format.h`](#ne-asset-texture_format-h) — テクスチャ(.ntex)の形式

<a id="ne-asset-animation_file-h"></a>

## `ne/asset/animation_file.h`

.nanim(アニメーションのクリップ)の書き出し(build_animation_file())と、コピーせずに読むビュー(animation_file_view)。

### `ne::asset::animation_file_contents`(構造体)

```cpp
struct animation_file_contents
```

.nanim を書き出す中身(ne_cook とテストが使う)。info の数は中身から決める

- `guid id` — アセットの GUID
- `guid skeleton` — 参照するスケルトンの GUID
- `float duration = 0.0f` — 長さ(秒)
- `u32 frame_count = 0` — フレームの数
- `u32 frame_stride = 0` — 1 フレームの値の数
- `std::vector<animation_format::track> tracks` — トラック
- `std::vector<float> frames` — フレームの値(frame_count × frame_stride 個。フレームの順)
- `std::vector<float> constants` — 動かないトラックの値

### `ne::asset::animation_file_view`(クラス)

```cpp
class animation_file_view
```

.nanim の中身をコピーせずに参照するビュー。open() でフレームの数とトラックの位置の範囲を検証する

- `static result<animation_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `guid asset_guid() const noexcept` — アセットの GUID
- `const animation_format::clip_info& info() const noexcept` — クリップの情報
- `std::span<const animation_format::track> tracks() const noexcept` — トラック
- `std::span<const float> frames() const noexcept` — フレームの値
- `std::span<const float> constants() const noexcept` — 動かないトラックの値

### 関数・定数・型の別名・マクロ

- `inline std::vector<std::byte> build_animation_file( const animation_file_contents& contents )` — .nanim のバイト列を作る

<a id="ne-asset-animation_format-h"></a>

## `ne/asset/animation_format.h`

変換済みのアニメーションのクリップ(.nanim)の形式。ne_cook が glTF のアニメーションから書き出し、エンジン(ne::anim)が読み込む。ファイルの構成はチャンク(ne/asset/chunk_file.h)。

- 等間隔のサンプル: frame_count 個のフレームを 0 から duration まで等間隔に置く(最後のフレームは duration ちょうど)。変換時に glTF の補間(STEP / LINEAR / CUBICSPLINE)でサンプルし直すので、再生時はキーフレームを探さずに前後2つのフレームを線形補間(回転は nlerp)するだけでよい
- フレームを順に並べる(1 フレーム = frame_stride 個の float)。同じ時刻の全トラックが並ぶので、1 回のサンプルで読むのは連続した 2 フレーム分
- 値が変わらないトラックはフレームに入れず、constants に 1 つだけ置く
- トラックはスケルトン(skeleton)のジョイントの番号で指す(同じ glTF から変換したスケルトン)。ブレンドシェイプの重み(morph_weight)はメッシュのターゲットの番号で指す(同じ glTF から変換したメッシュ)。スケルトンの無いクリップ(skeleton が無効)は重みだけを持つ

### `ne::asset::animation_format::clip_info`(構造体)

```cpp
struct clip_info
```

INFO チャンクの中身

- `guid skeleton` — 参照するスケルトンの GUID
- `float duration` — 長さ(秒)
- `u32 frame_count` — 2 以上(長さ 0 のクリップは同じフレームを 2 つ置く)
- `u32 frame_stride` — 1 フレームの float の数
- `u32 track_count` — トラックの数
- `u32 constant_count` — 動かないトラックの値の数(float の数)
- `u32 padding[ 3 ]` — 16 バイトに揃える詰め物

### `ne::asset::animation_format::property`(列挙)

```cpp
enum class property : u8
```

トラックが動かす値(移動・回転・拡大・ブレンドシェイプの重み)

- `translation` — 移動(float が 3 つ)
- `rotation` — float × 4(xyzw。隣のフレームとは同じ半球。読み込み側で正規化する)
- `scale` — 拡大(float が 3 つ)
- `morph_weight` — float × 1(track::joint はブレンドシェイプのターゲットの番号)

### `ne::asset::animation_format::track`(構造体)

```cpp
struct track
```

トラック 1 つ(ジョイントか重みと、値の位置)

- `u16 joint` — ジョイントの番号(morph_weight ならターゲットの番号)
- `property target` — 動かす値
- `u8 flags` — フラグ(動かないトラックなど)
- `u32 offset` — フレームの中(か constants の中)の位置(float の数)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'A', 'N' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は clip_info が 1 つ)
- `inline constexpr u32 chunk_tracks = make_fourcc( 'T', 'R', 'C', 'K' )` — TRCK チャンクの id(中身は track が track_count 個)
- `inline constexpr u32 chunk_frames = make_fourcc( 'F', 'R', 'M', 'S' )` — FRMS チャンクの id(中身は float が frame_count × frame_stride 個)
- `inline constexpr u32 chunk_constants = make_fourcc( 'C', 'N', 'S', 'T' )` — CNST チャンクの id(中身は float が constant_count 個)
- `inline constexpr u8 track_flag_constant = 1u << 0` — offset は constants の中(値が変わらない)
- `constexpr u32 component_count( property p ) noexcept` — 値の成分の数(移動は 3、回転は 4 など)

<a id="ne-asset-asset-h"></a>

## `ne/asset/asset.h`

参照カウント付きのアセット参照 asset<T> と、そのストレージ asset_storage<T>。

- asset<T> は強参照。コピーで参照カウントが増え、破棄で減る(どのスレッドからでもよい)。
- 参照カウントはスロット側に置く(asset<T> 自体は「ストレージへのポインタ＋スロット番号」の 16 バイト)。
- 状態は loading / ready / failed。読み込み完了前から asset<T> は存在できる(非同期読み込み)。
- 参照カウントが 0 になったスロットは、ストレージの所有スレッドが collect() で解放する。0 になった時点で他に参照は無く、新しい参照は「所有者の操作」でしか作れないので、復活の競合は起きない。
- 「所有スレッドだけ」の操作(find・allocate・collect など)は、1 つのスレッドから呼ぶか、派生クラスが 1 つのロックでまとめて守る(asset_loader は load() をどのスレッドからでも呼べるように、これらを m_mutex の中で呼ぶ)。
- 中身は ready になってからだけ読める(get() は ready でなければ nullptr)。

ストレージ(asset_storage<T> の派生クラス)は、それを指す asset<T> がすべて破棄されるまで生きている必要がある。

### `ne::asset::asset_state`(列挙)

```cpp
enum class asset_state : u8
```

アセットの状態

- `loading` — 読み込み中
- `ready` — 使える
- `failed` — 読み込めなかった

### `ne::asset::chunked_array`(クラステンプレート)

```cpp
template <class T, u32 ChunkSize = 256, u32 MaxChunks = 4096> class chunked_array final : non_copyable
```

要素のアドレスが変わらない配列。拡張は所有スレッドだけが行い、拡張済みの要素はどのスレッドからでも読める(チャンクへのポインタを atomic で公開する)

- `static constexpr u32 max_size = ChunkSize * MaxChunks` — 要素の数の上限
- `chunked_array() = default` — 空で作る
- `bool ensure( u32 count )` — 要素を count 個まで使えるようにする(足りなければチャンクを足す。所有スレッドだけが呼ぶ)
- `T& operator[]( u32 index ) noexcept` — index の要素
- `const T& operator[]( u32 index ) const noexcept` — index の要素

### `ne::asset::asset_storage_base`(クラス)

```cpp
class asset_storage_base : non_copyable
```

型に依存しない部分(参照カウント、状態、GUID、解放の受け付け)

- `static constexpr u32 invalid_index = 0xFFFFFFFFu` — 無効な番号
- `void add_ref( u32 index ) noexcept` — 参照を足す
- `void release( u32 index ) noexcept` — 参照を減らす(0 になったら所有スレッドが collect() で解放する)
- `asset_state state( u32 index ) const noexcept` — 状態
- `const guid& id( u32 index ) const noexcept` — GUID
- `u32 ref_count( u32 index ) const noexcept` — 参照の数

### `ne::asset::asset`(クラステンプレート)

```cpp
template <class T> class asset
```

アセットへの強参照(持っている間はアセットを捨てない)

- `using value_type = T` — 参照先の型(reflect::asset_reference が見分けに使う)
- `asset() noexcept = default` — 空の参照を作る
- `void reset() noexcept` — 参照を外す
- `void swap( asset& other ) noexcept` — 入れ替える
- `explicit operator bool() const noexcept` — 空でない
- `asset_state state() const noexcept` — 状態
- `bool ready() const noexcept` — 使える
- `bool failed() const noexcept` — 読み込めなかった
- `guid id() const noexcept` — GUID
- `u32 index() const noexcept` — ストレージの中での番号(同じアセットなら同じ値。表のキーに使う)
- `const T* get() const noexcept` — 中身(ready のときだけ。そうでなければ nullptr)

### `ne::asset::asset_storage`(クラステンプレート)

```cpp
template <class T> class asset_storage : public asset_storage_base
```

T 型のアセットのストレージ。読み込み方は派生クラスが決める(例: ne::render::mesh_assets)

- `const T* value( u32 index ) const noexcept` — ready なら中身、そうでなければ nullptr(どのスレッドからでもよい)

<a id="ne-asset-asset_database-h"></a>

## `ne/asset/asset_database.h`

変換済みアセットの一覧(asset_manifest.txt): GUID と元ファイルの名前から、変換済みファイルと種類を引く。

### `ne::asset::asset_entry`(構造体)

```cpp
struct asset_entry
```

一覧の 1 行(GUID・種類・ファイル・元ファイル)

- `guid id` — GUID
- `std::string type` — アセットの種類("mesh" など)
- `std::filesystem::path path` — 変換済みのファイルの絶対パス
- `std::string source` — 元ファイル(SOURCE_ROOT からの相対パス、区切りは '/')

### `ne::asset::asset_database`(クラス)

```cpp
class asset_database
```

変換済みアセットの一覧(ne_cook が書き出す asset_manifest.txt)。アセットは GUID で指定する。元ファイルの名前からも引ける(find_by_source())。

- エディタは変換したものを add_or_replace() で足す・差し替える(どのスレッドからでもよい。find() と同時に呼んでよい)
- find() などが返すポインタは、このオブジェクトが生きている間ずっと使える(差し替えた後は前の中身のまま)

- `asset_database()` — 空の一覧を作る
- `static result<asset_database> load( const std::filesystem::path& assets_directory )` — フォルダの asset_manifest.txt を読む
- `const asset_entry* find( guid id ) const noexcept` — GUID のアセットを探す(無ければ nullptr)
- `const asset_entry* find_by_source( std::string_view source ) const noexcept` — 元ファイルの名前のアセットを探す(無ければ nullptr)
- `std::vector<const asset_entry*> entries() const` — 今の項目(足した順。差し替えたものは新しい方だけ)
- `const asset_entry& add_or_replace( asset_entry entry )` — 足す。同じ GUID か同じ元ファイルがあれば差し替える(前の GUID・元ファイルでは引けなくなる)
- `const std::filesystem::path& directory() const noexcept` — 変換済みのフォルダ

### 関数・定数・型の別名・マクロ

- `inline constexpr const char* manifest_file_name = "asset_manifest.txt"` — マニフェスト(asset_manifest.txt)の中身。directory は変換済みのフォルダ(path をここからの相対で書く)
- `std::string manifest_text( const std::filesystem::path& directory, std::span<const asset_entry* const> entries )` — 一覧(asset_manifest.txt)の文字を作る

<a id="ne-asset-asset_loader-h"></a>

## `ne/asset/asset_loader.h`

アセットの読み込みの土台。GUID で要求すると loading 状態の asset<T> を返し、ファイルの読み込みと前処理(stage)はワーカーで、最終処理(finish)は所有スレッドの update() で行う。同じ GUID は1回だけ読み、全参照で共有する。参照が無くなったものは update() で捨てる(読み込み中なら終わってから)。reload() は読んであるものを読み直す(変換し直したとき)。最終処理が終わるまで前の値のまま、最終処理が終わったら update() で入れ替える(前の値は destroy())。replace() は、ファイルの代わりに渡した中身で読み直す(エディタが保存していない値を見せる)。同じ GUID の読み直しは、後から頼んだものが勝つ(先に頼んだものが後に最終処理が終わっても入れ替えない)。create() は、ファイルの無いアセットを、渡した中身から作る(ゲームが実行中に作る形など)。後の流れは load() と同じ。読み直せなければ前の値のまま(ログに出す)。入れ替えるので、値を読むのは所有スレッドだけにする型で使う。

型ごとの違いは、継承した側が次の関数で書く:

```cpp
stage( file, id )          ワーカー。読んだファイルを検証し、最終処理に渡すもの(Staged)を作る。スレッドセーフに書く
finish( staged, source )   所有スレッド。値(T)を作る。まだ作れないなら nullopt(次の update() でもう一度呼ばれる)
destroy( value )           所有スレッド。値を捨てる前の後片付け(GPU のリソースの破棄など。既定は何もしない)
staged_bytes( staged )     所有スレッド。1 回の update() の上限(upload_budget)に数える大きさ(既定は 0)
```

継承した側のデストラクタは、最初に shutdown() を呼ぶ(読み込み中のジョブを待ち、残っている値を destroy() する。土台のデストラクタからは、継承した側の関数を呼べないため)。

スレッド: load() はどのスレッドから呼んでもよい。update() は所有スレッド(1 つ)から呼ぶ。両者は内部のロックで排他する(finish() の間はロックを持たない)。

ファイルを読んで検証するだけのアセットは file_assets.h、GPU へ送るものは render/gpu_texture.h と render/mesh_assets.h。

### `ne::asset::asset_loader_desc`(構造体)

```cpp
struct asset_loader_desc
```

asset_loader の設定(1 回の update() で最終処理する量の上限など)

- `std::string_view type` — マニフェストの種類("texture" など)。違う種類の GUID は failed にする
- `std::string_view label` — ログに出すアセットの種類の名前(「テクスチャ」など)
- `bool ordered = false` — true なら要求した順に最終処理する(前のものの読み込みが終わるまで、後のものを最終処理しない)。false なら読み終わった順
- `u64 upload_budget = 0` — 1 回の update() で最終処理を始める量の目安(staged_bytes() の合計。超えた分は次の update() に回す。最低1つは最終処理する)。0 なら上限なし

### `ne::asset::asset_loader`(クラステンプレート)

```cpp
template <class T, class Staged> class asset_loader : public asset_storage<T>
```

アセットの読み込みの土台(ワーカーで前処理し、所有スレッドで最終処理する)

- `asset<T> load( const guid& asset_id )` — 見つからない GUID・種類の違う GUID は failed 状態で返す(エラーはログに出す)
- `asset<T> create( const guid& asset_id, std::string name, std::vector<std::byte> contents )` — 一覧に無いアセットを、contents(ファイルと同じ形。中の GUID は asset_id)から作る。name はログに出す名前。asset_id はほかと重ならないもの(guid::generate()。もう読んであるなら空を返す)。どのスレッドから呼んでもよい
- `void reload( const guid& asset_id )` — 読み直す(読んでいない GUID・一覧に無い GUID は何もしない)。どのスレッドから呼んでもよい
- `void reload_all()` — 読んである(読んでいる途中の)ものを全部読み直す(読み方の設定を変えたとき)。どのスレッドから呼んでもよい
- `void replace( const guid& asset_id, std::vector<std::byte> contents )` — ファイルの代わりに contents(ファイルと同じ形)で読み直す(読んでいない GUID・一覧に無い GUID は何もしない)。どのスレッドから呼んでもよい
- `void update()` — 所有スレッドから呼ぶ。読み終わったものを最終処理して ready にし、参照が無くなったものを捨てる
- `u64 revision() const noexcept` — update() で値を入れた(読み直しで入れ替えたものを含む)・失敗にした・edit_loaded() で書き換えた回数。update() のスレッドから。前に見た値と違えば、読み込んであるものの見た目が変わった
- `u32 loading_count() const noexcept` — 読み込み中(最終処理を待っているものを含む)の数。どのスレッドから呼んでもよい

<a id="ne-asset-asset_references-h"></a>

## `ne/asset/asset_references.h`

ゲームのコードの中の、アセットの名前らしい文字列を探す(ne_cook の --check-references と、エディタが名前を変えた・動かしたときに使う)。

アセットの名前らしい文字列: "…" の中身が、元ファイルの拡張子(ne/asset/source_types.h)で終わり、空白・エスケープを含まないもの

```cpp
rt.find_asset( "models/cube.gltf" )、ui_screen::create( rt, "ui/main.nui" )、scene_file = "scenes/main.nscene" など
```

数えないもの: コメントの中、生の文字列(R"(…)")、文字のリテラル。実行時に組み立てる名前("models/" + name)は見つけられない。

### `ne::asset::asset_name_in_text`(構造体)

```cpp
struct asset_name_in_text
```

文字列の中で見つけたアセットの名前らしいもの(位置と名前)

- `u32 line = 1` — 行の番号(1 から)
- `std::string name` — 文字列の中身(アセットの名前。元ファイルの置き場からの相対)

### `ne::asset::asset_reference`(構造体)

```cpp
struct asset_reference
```

ゲームのコードの中のアセットの参照 1 つ

- `std::filesystem::path file` — 参照を書いたコードのファイル
- `u32 line = 1` — 行の番号
- `std::string name` — アセットの名前

### 関数・定数・型の別名・マクロ

- `bool is_code_file( const std::filesystem::path& path )` — C++ のコードのファイル(.cpp .cc .cxx .h .hpp .hh .inl)
- `std::vector<std::filesystem::path> code_files( std::span<const std::filesystem::path> folders )` — folders の下のコードのファイル(ファイルの名前の順。無いフォルダは飛ばす)
- `std::vector<asset_name_in_text> find_asset_names( std::string_view code )` — C++ の文字の中の、アセットの名前らしい文字列(現れた順)
- `std::vector<asset_reference> find_asset_references( std::span<const std::filesystem::path> folders )` — folders の下のコード(.cpp .cc .cxx .h .hpp .hh .inl)すべてから(ファイルの名前の順)
- `std::vector<asset_reference> find_missing_asset_references( std::span<const std::filesystem::path> folders, const std::filesystem::path& source_root )` — そのうち source_root の下にファイルが無いもの(ne_cook --check-references)

<a id="ne-asset-brdf_lut_format-h"></a>

## `ne/asset/brdf_lut_format.h`

split-sum の BRDF の表(環境光のスペキュラ。Karis 2013)。GGX と Smith の高さ相関の可視項(ne/brdf.hlsli)だけで決まり、環境に依らないので、エンジンの共通のデータとして 1 つだけ持つ。

- 元: engine/data/brdf_lut.bin(ne_cook_cli --brdf-lut <出力> で GPU で作り直せる)。ビルドで <シェーダーのフォルダ>/ne.brdf_lut.bin にコピーする
- 中身: size × size の R16G16_FLOAT を行ごとに詰めたもの(ヘッダー無し)。画素 (x, y) の中心は n·v = ( x + 0.5 ) ÷ size、粗さ(見た目の roughness。α = r²)= ( y + 0.5 ) ÷ size。R = F0 の係数、G = F90 の係数(ne_surface_f90。反射率の低い面ほど下がる)
- シェーダーは ne_environment_brdf_lut()(shaders/ne/environment.hlsli)で読む

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 size = 128` — 表の一辺(ピクセル)
- `inline constexpr u32 sample_count = 1024` — 作るときの重要度サンプリングの数
- `inline constexpr u32 pixel_bytes = 4` — 1 ピクセルのバイト数(R16G16_FLOAT)
- `inline constexpr u64 file_size = u64{ size } * size * pixel_bytes` — ファイルの大きさ(バイト)
- `inline constexpr const char* file_name = "ne.brdf_lut.bin"` — ファイルの名前

<a id="ne-asset-chunk_file-h"></a>

## `ne/asset/chunk_file.h`

チャンクで構成する変換済みファイル(.nmesh / .nskel / .nanim)の共通の形と、その読み書き。

ファイルの構成:

```
file_header
chunk_entry × chunk_count        (目次)
各チャンクのデータ                (16 バイト境界に揃える)
```

リトルエンディアン。チャンクの中身は、そのまま型付きの配列として読める並びで置く(読み込み時に変換しない)。書き出し(writer)は ne_cook とテストが使う。

### `ne::asset::chunk_file::file_header`(構造体)

```cpp
struct file_header
```

ファイルのヘッダー

- `u32 magic` — ファイルの種類のマーク
- `u32 version` — 形式のバージョン
- `u32 chunk_count` — チャンクの数
- `u32 flags` — フラグ
- `guid asset_guid` — 元ファイルのメタファイルにある GUID(サブアセットは元の GUID から求めたもの)

### `ne::asset::chunk_file::chunk_entry`(構造体)

```cpp
struct chunk_entry
```

目次の 1 つ(チャンクの id・位置・大きさ)

- `u32 id` — チャンクの id
- `u32 reserved` — 予備
- `u64 offset` — ファイルの先頭からの位置(バイト)
- `u64 size` — 大きさ(バイト)

### `ne::asset::chunk_file::view`(クラス)

```cpp
class view
```

ファイルの中身をコピーせずに参照するビュー。open() でヘッダーと目次を検証する

- `static result<view> open( std::span<const std::byte> data, u32 magic, u32 version, std::string_view kind )` — バイト列を検証してビューを作る(kind はエラーの文に使う名前。「メッシュ」など)
- `const file_header& header() const noexcept` — ヘッダー
- `guid asset_guid() const noexcept` — アセットの GUID
- `std::span<const std::byte> bytes( u32 id ) const noexcept` — id のチャンクの生データ(無ければ空)
- `template <class T> std::span<const T> chunk( u32 id ) const noexcept` — チャンクを T の配列として読む(無い、大きさが割り切れない、境界が合わないなら空)

### `ne::asset::chunk_file::writer`(クラス)

```cpp
class writer
```

チャンクを並べてファイルにする。add() に渡したデータは finish() まで生きている必要がある

- `template <class T> void add( u32 id, std::span<const T> items )` — 要素の並びをチャンクとして足す
- `template <class T> void add( u32 id, const std::vector<T>& items )` — 要素の並びをチャンクとして足す
- `template <class T> void add_value( u32 id, const T& item )` — 値 1 つをチャンクとして足す
- `std::vector<std::byte> finish( u32 magic, u32 version, const guid& id ) const` — ヘッダーと目次を付けてバイト列にする

### 関数・定数・型の別名・マクロ

- `constexpr u32 make_fourcc( char a, char b, char c, char d ) noexcept` — 4 文字から 32bit の値を作る
- `inline constexpr u32 alignment = 16` — チャンクの揃え(バイト)

<a id="ne-asset-ddgi_file-h"></a>

## `ne/asset/ddgi_file.h`

.nddgi(ボリュームのインデックス)と .nddgibrick(ブリック)の読み書き。形式は ne/asset/ddgi_format.h

### `ne::asset::ddgi_file_view`(クラス)

```cpp
class ddgi_file_view
```

ボリュームのインデックスをコピーせずに参照するビュー。open() でチャンクの大きさと並びを確認する

- `static result<ddgi_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `guid asset_guid() const noexcept` — アセットの GUID
- `const ddgi_format::volume_info& info() const noexcept` — ボリュームの情報
- `bool is_inline() const noexcept` — ブリックの中身をインデックスの中に持つ(元ファイル)
- `u64 total_bricks() const noexcept` — ブリックの数
- `std::span<const ddgi_format::brick_entry> bricks() const noexcept` — ブリックの一覧
- `std::span<const std::byte> probes() const noexcept` — 元ファイルだけ: ブリックの順に brick_bytes ずつ
- `std::span<const std::byte> probes_of( std::size_t brick ) const noexcept` — ブリックのプローブ(inline のときだけ)
- `std::span<const ddgi_format::static_signature> statics() const noexcept` — 静的な物のハッシュ
- `std::span<const ddgi_format::static_signature> statics_of( std::size_t brick ) const noexcept` — ブリックに効く静的な物
- `std::optional<ddgi_format::lighting_info> lighting_of( std::size_t brick ) const noexcept` — ブリックをベイクしたときの太陽と環境(無ければ nullopt)

### `ne::asset::ddgi_brick_view`(クラス)

```cpp
class ddgi_brick_view
```

ブリックのファイル(.nddgibrick)のビュー

- `static result<ddgi_brick_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `guid asset_guid() const noexcept` — アセットの GUID
- `const ddgi_format::brick_info& info() const noexcept` — ブリックの情報
- `std::span<const std::byte> probes() const noexcept` — プローブ
- `std::span<const ddgi_format::static_signature> statics() const noexcept` — ブリックに効く静的な物
- `std::optional<ddgi_format::lighting_info> lighting() const noexcept` — ベイクしたときの太陽と環境(無ければ nullopt)

### `ne::asset::ddgi_brick_contents`(構造体)

```cpp
struct ddgi_brick_contents
```

1 つのブリックの中身(ファイルに書くとき)

- `u32 index = 0` — ブリックの番号
- `std::span<const std::byte> probes` — プローブのデータ(brick_bytes バイト)
- `std::span<const ddgi_format::static_signature> statics` — ブリックに効く静的な物
- `std::optional<ddgi_format::lighting_info> lighting` — ベイクしたときの太陽と環境

### `ne::asset::ddgi_file_contents`(構造体)

```cpp
struct ddgi_file_contents
```

インデックスに書く中身。inline なら bricks と contents が同じ数・同じ順(元ファイル)、そうでなければ bricks の GUID だけ(変換後)

- `ddgi_format::volume_info info = {}` — ボリュームの情報(brick_count と flags は書くときに直す)
- `std::span<const ddgi_format::brick_entry> bricks` — index の小さい順。static_first / static_count・brick_lighting は直す
- `std::span<const ddgi_brick_contents> contents` — ブリックの中身(inline のときだけ)
- `bool inline_bricks = false` — ブリックの中身をインデックスの中に持つ

### 関数・定数・型の別名・マクロ

- `inline std::vector<std::byte> write_ddgi_file( const ddgi_file_contents& contents, const guid& id )` — インデックスのバイト列を作る
- `inline std::vector<std::byte> write_ddgi_brick( const ddgi_brick_contents& contents, const guid& id )` — ブリックのバイト列を作る
- `inline ddgi_brick_contents brick_contents_of( const ddgi_file_view& view, std::size_t brick )` — 元ファイル(inline)の、1 つのブリックの中身を取り出す

<a id="ne-asset-ddgi_format-h"></a>

## `ne/asset/ddgi_format.h`

DDGI の形式。ボリュームのプローブは brick_size³(4³ = 64 個)のブリックに分け、ブリックを単位に読み込み・GPU に置く。

ボリュームのインデックス(.nddgi。種類 "ddgi"): エンジン(エディタ)がベイクの結果を書き出し(元ファイル)、ne_cook がブリックごとの子アセット(.nddgibrick。種類 "ddgi_brick"。GUID はインデックスの GUID とブリックの番号から決める)に分け、インデックスにはその GUID だけを残す(変換後)。元ファイルは volume_inline で、ブリックの中身をインデックスの中に持つ。

インデックスのチャンク(ne/asset/chunk_file.h):

```cpp
LINF  volume_info
LBRK  brick_entry × brick_count(値のあるブリック。番号の小さい順)
元ファイル(volume_inline)だけ:
LPRB  brick_bytes × brick_count(LBRK と同じ順。GPU のプローブのバッファと同じ並び(DDGI)。並びは ne/interop/ddgi.h)
LSTA  static_signature(ブリックごとの範囲は brick_entry::static_first / static_count)
LLIT  lighting_info × brick_count(brick_lighting のマークのあるものだけが意味を持つ)
```

ブリックのチャンク:

```
LBIN  brick_info
LPRB  brick_bytes
LSTA  static_signature × static_count
LLIT  lighting_info(任意)
```

プローブはボリューム(ローカルの [-size/2, size/2])を counts で等分したセルの中心に並ぶ。セル ( x, y, z ) はブリック( x, y, z ) / brick_size の、ブリックの中の ( x, y, z ) % brick_size(番号は x が最も速く、次に y、z)。ブリックの番号も同じ順。ボリュームの端のブリックは counts を超える所を使わない(値は 0)。ボリュームの配置(world)・大きさ・数がシーンのボリュームと違えば、読み込んだ値は使わずにベイクし直す。静的な物(境界球と、配置・メッシュ・マテリアル・テクスチャ・影を落とすかのハッシュ)は、実行中に静的な物が足された・消された・動いた・回った・中身が変わったことを見分けるのに使う(同じなら描き直さない)。太陽・環境がブリックの LLIT と違えば、そのブリックをベイクし直す。brick_entry::ambient は、ブリックを読み込んでいない間に使う粗い代わり(ブリックのプローブの 6 軸の照度 ÷ π の平均)。

### `ne::asset::ddgi_format::volume_info`(構造体)

```cpp
struct volume_info
```

INFO チャンクの中身(ボリュームの配置・大きさ・数)

- `u32 counts[ 3 ]` — 各軸のプローブの数
- `u32 brick_count` — ブリックの数(LBRK の要素の数)
- `float size[ 3 ]` — ボリュームの大きさ(ローカル。メートル)
- `u32 flags` — フラグ(volume_inline)
- `float world[ 16 ]` — ボリュームのローカルからワールドへの変換(列優先)
- `float spacing` — ベイクしたときのプローブの間隔(メートル。情報として持つだけ)
- `u32 reserved[ 3 ]` — 予備

### `ne::asset::ddgi_format::brick_entry`(構造体)

```cpp
struct brick_entry
```

ブリックの一覧の 1 つ(GUID か位置・静的な物の数・粗い代わりの値)

- `u32 index` — ブリックの番号(x + bx × ( y + by × z )。bx, by は各軸のブリックの数)
- `u32 flags` — brick_lighting | brick_ambient
- `u32 static_first` — 元ファイルのとき: 効く静的な物の LSTA の中の範囲の始まり
- `u32 static_count` — 効く静的な物の数
- `guid brick` — 変換後のとき: ブリックのアセットの GUID(元ファイルでは空)
- `u16 ambient[ 6 ][ 4 ]` — 6 軸(+X, −X, +Y, −Y, +Z, −Z)の照度 ÷ π(half。rgb、a は 0)

### `ne::asset::ddgi_format::brick_info`(構造体)

```cpp
struct brick_info
```

ブリックのファイルの INFO チャンクの中身

- `u32 index` — ブリックの番号
- `u32 static_count` — 効く静的な物の数
- `u32 reserved[ 2 ]` — 予備

### `ne::asset::ddgi_format::static_signature`(構造体)

```cpp
struct static_signature
```

静的な物: 境界球を 1 mm 単位の整数にしたもの(近いかを調べる)と、中身のハッシュ(render::ddgi_static_hash()。実行のたびに同じ値になり、比べられる)

- `i32 center[ 3 ]` — 境界球の中心(mm)
- `i32 radius` — 境界球の半径(mm)
- `u64 hash` — 中身のハッシュ

### `ne::asset::ddgi_format::lighting_info`(構造体)

```cpp
struct lighting_info
```

ベイクしたときの光(太陽と環境光。変わったら焼き直す判定に使う)

- `float sun_direction[ 3 ]` — 太陽の光が進む向き
- `float sun_illuminance[ 3 ]` — 太陽の照度(RGB)
- `float sky_ambient[ 3 ]` — 空の環境光(RGB。環境マップが無いときの半球の色)
- `float ground_ambient[ 3 ]` — 地面の環境光(RGB)
- `guid environment` — 環境マップのアセットの GUID(無ければ空)
- `float environment_intensity` — 環境マップの強さ
- `float environment_rotation` — 環境マップの回転(ラジアン)
- `u32 reserved[ 2 ]` — 予備

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'P' )` — インデックスのファイルの先頭のマーク
- `inline constexpr u32 brick_magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'B' )` — ブリックのファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'L', 'I', 'N', 'F' )` — LINF チャンクの id(中身は volume_info が 1 つ)
- `inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'L', 'B', 'R', 'K' )` — LBRK チャンクの id(中身はブリックの一覧。brick_entry が brick_count 個)
- `inline constexpr u32 chunk_brick_info = chunk_file::make_fourcc( 'L', 'B', 'I', 'N' )` — LBIN チャンクの id(中身は brick_info が 1 つ。ブリックのファイル)
- `inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'L', 'P', 'R', 'B' )` — LPRB チャンクの id(中身はプローブのデータ)
- `inline constexpr u32 chunk_static = chunk_file::make_fourcc( 'L', 'S', 'T', 'A' )` — LSTA チャンクの id(中身は効く静的な物。static_signature の並び)
- `inline constexpr u32 chunk_lighting = chunk_file::make_fourcc( 'L', 'L', 'I', 'T' )` — LLIT チャンクの id(中身は lighting_info が 1 つ)
- `inline constexpr u32 probe_bytes = 1088` — 1 つのプローブ(shader::ddgi_stride と同じ)
- `inline constexpr u32 brick_size = 4` — ブリックの一辺のプローブの数(shader::ddgi_brick_size)
- `inline constexpr u32 brick_probes = brick_size * brick_size * brick_size` — 1 つのブリックのプローブの数(4 × 4 × 4 = 64)
- `inline constexpr u32 brick_bytes = brick_probes * probe_bytes` — 1 つのブリックのバイト数(69632)
- `inline constexpr u32 max_axis_probes = 1u << 14` — 1 つの軸のプローブの数の上限
- `inline constexpr u32 max_bricks = 1u << 20` — 1 つのボリュームのブリックの数の上限
- `inline constexpr u32 volume_inline = 1u` — volume_info::flags: ブリックの中身をインデックスが持つ(元ファイル)
- `inline constexpr u32 brick_lighting = 1u` — brick_entry::flags: LLIT の値がある
- `inline constexpr u32 brick_ambient = 2u` — brick_entry::flags: ambient がある(使えるプローブがあった)
- `inline constexpr u32 bricks_along( u32 probes ) noexcept` — プローブの数から、各軸のブリックの数を求める

<a id="ne-asset-environment_file-h"></a>

## `ne/asset/environment_file.h`

.nibl(環境光)をコピーせずに読むビュー。形式は ne/asset/environment_format.h。

### `ne::asset::environment_file_view`(クラス)

```cpp
class environment_file_view
```

.nibl ファイルの中身をコピーせずに参照するビュー。open() でチャンクの大きさを確認する

- `static result<environment_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `guid asset_guid() const noexcept` — アセットの GUID
- `const environment_format::environment_info& info() const noexcept` — 環境の情報
- `std::array<environment_format::sh_coefficient, environment_format::sh_count> irradiance() const noexcept` — 照度の SH の係数
- `std::span<const std::byte> cube_bytes( u32 face, u32 mip ) const noexcept` — 面 face の mip の中身(並びは environment_format::layout_of())

<a id="ne-asset-environment_format-h"></a>

## `ne/asset/environment_format.h`

変換済みの環境(.nibl)の形式。ne_cook が HDR のパノラマから書き出し、エンジンが読み込む(render::environment_assets)。中身は、スペキュラの環境光(GGX でプリフィルタしたキューブマップ)とディフューズの環境光(SH)。split-sum の BRDF の表は環境に依らないので、ここには入れない(エンジンの共通のデータ。ne/asset/brdf_lut_format.h)。

チャンクのファイル(ne/asset/chunk_file.h):

```cpp
EINF  environment_info
ESH9  sh_coefficient × 9(照度 ÷ π。下の基底)
ECUB  キューブマップ(BC6H): 面(+X、-X、+Y、-Y、+Z、-Z)ごとに mip 0 から順に、各 mip はブロックの行を詰めて並べる
```

座標は ne の向き(右手系・Y が上)。キューブマップの面は Direct3D の TextureCube の決まり(左手系)なので、ne の向き (x, y, z) は (x, y, -z) で読む(shaders/ne/environment.hlsli)。SH は ne の向き。mip m の roughness(見た目の roughness。α = r²)は m ÷ ( mip_count − 1 )。

SH の基底と並びは ne/interop/sh.h(shader::sh9_basis_at())。ディフューズ = albedo × max( 0, Σ sh[ i ] × Y_i( N ) )

### `ne::asset::environment_format::pixel_format`(列挙)

```cpp
enum class pixel_format : u32
```

キューブマップの形式(BC6H だけ。ne_cook が GPU で圧縮する)

- `bc6h` — BC6H_UF16(4 × 4 ピクセル 16 バイト。面の一辺は 4 の倍数)

### `ne::asset::environment_format::environment_info`(構造体)

```cpp
struct environment_info
```

INFO チャンクの中身

- `pixel_format format` — 画素の形式
- `u32 face_size` — キューブマップの面の一辺(ピクセル)
- `u32 mip_count` — mip の数
- `u32 padding = 0` — 詰め物

### `ne::asset::environment_format::sh_coefficient`(構造体)

```cpp
struct sh_coefficient
```

SH の係数 1 つ(RGB)

- `float r, g, b` — RGB の値

### `ne::asset::environment_format::subresource_layout`(構造体)

```cpp
struct subresource_layout
```

1 つの面の 1 つの mip の並び(ブロックの行を詰める。4 × 4 より小さい mip も 1 ブロック)

- `u32 row_pitch` — ブロックの 1 行のバイト数
- `u32 rows` — ブロックの行の数
- `u64 size() const noexcept` — 大きさ(バイト)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'E', 'V' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'E', 'I', 'N', 'F' )` — EINF チャンクの id(中身は environment_info が 1 つ)
- `inline constexpr u32 chunk_sh = chunk_file::make_fourcc( 'E', 'S', 'H', '9' )` — ESH9 チャンクの id(中身は照度の SH の係数。sh_coefficient が sh_count 個)
- `inline constexpr u32 chunk_cube = chunk_file::make_fourcc( 'E', 'C', 'U', 'B' )` — ECUB チャンクの id(中身は BC6H のキューブマップ。面ごとに mip 0 から順に並べる)
- `inline constexpr u32 face_count = 6` — キューブマップの面の数
- `inline constexpr u32 sh_count = 9` — SH の係数の数(3 次)
- `inline constexpr u32 max_mips = 16` — mip の数の上限
- `constexpr subresource_layout layout_of( u32 face_size, u32 mip ) noexcept` — 面の大きさと mip から、並びを求める
- `constexpr u64 cube_size( u32 face_size, u32 mip_count ) noexcept` — キューブマップの全体のバイト数(面 × mip)

<a id="ne-asset-extensions-h"></a>

## `ne/asset/extensions.h`

ne のファイルの拡張子(どれも .n で始まる小文字)。拡張子を書く所はここの定数を使う。変換できる元ファイルの拡張子と種類の表は ne/asset/source_types.h。

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view meta = ".nmeta"` — 元ファイル(assets/ に置き、ne_cook が変換する。テキストのものは変換しても同じ拡張子)
- `inline constexpr std::string_view scene = ".nscene"` — シーン・プレハブ
- `inline constexpr std::string_view ddgi = ".nddgi"` — DDGI のインデックス
- `inline constexpr std::string_view lightmaps = ".nlmap"` — ライトマップ
- `inline constexpr std::string_view irradiance_volume = ".nirvol"`
- `inline constexpr std::string_view navmesh = ".nnav"` — NavMesh
- `inline constexpr std::string_view ui = ".nui"` — UI の要素の木
- `inline constexpr std::string_view style = ".nss"` — UI のスタイルシート
- `inline constexpr std::string_view render_pipeline = ".nrp"` — レンダーパイプライン
- `inline constexpr std::string_view runtime_settings = ".nrs"` — ランタイム設定
- `inline constexpr std::string_view input = ".ninput"` — 入力の割り当て
- `inline constexpr std::string_view material = ".nmat"` — マテリアル
- `inline constexpr std::string_view strings = ".ntxt"` — UI のテキストの表
- `inline constexpr std::string_view mesh = ".nmesh"` — 変換済みのファイル(ne_cook が書き出す)
- `inline constexpr std::string_view skeleton = ".nskel"` — スケルトン(変換済み)
- `inline constexpr std::string_view animation = ".nanim"` — アニメーションのクリップ(変換済み)
- `inline constexpr std::string_view sound = ".nsound"` — 音(変換済み)
- `inline constexpr std::string_view font = ".nfont"` — フォント(変換済み)
- `inline constexpr std::string_view texture = ".ntex"` — テクスチャ(変換済み)
- `inline constexpr std::string_view environment = ".nibl"` — 環境光(変換済み)
- `inline constexpr std::string_view ddgi_brick = ".nddgibrick"` — DDGI のブリック(変換済み)

<a id="ne-asset-file_assets-h"></a>

## `ne/asset/file_assets.h`

ファイルを読んで検証するだけで使えるアセット(GPU に送らないもの)のストレージ。音・スケルトン・アニメーションのクリップが使う。

読み込みの流れは asset_loader.h(GUID で要求すると loading 状態の asset<T> を返し、ファイルの読み込みと検証(T::load)はワーカーで行う。読み終わったものは update() で ready にする。参照が無くなったものは update() で解放する)。

T に必要なもの:

```cpp
static constexpr std::string_view asset_type   マニフェストの種類("sound" など)
static constexpr std::string_view label        ログに出す名前(「音」など)
static result<T> load( std::vector<std::byte> file, const guid& id )   ワーカーで呼ぶ(スレッドセーフに)
```

スレッド: load() はどのスレッドから呼んでもよい。update() は所有スレッド(ゲームスレッド)から呼ぶ。

### `ne::asset::file_assets`(クラステンプレート)

```cpp
template <class T> class file_assets final : public asset_loader<T, T>
```

ファイルを読んで検証するだけで使えるアセットのストレージ

- `file_assets( const asset_database& database, job::scheduler& jobs )` — アセットの一覧とジョブシステムを受け取って作る
- `~file_assets()` — 読み込み中のジョブを待つ

<a id="ne-asset-font_format-h"></a>

## `ne/asset/font_format.h`

変換済みのフォントのファイル(.nfont)の形式。ne_cook が TrueType / OpenType のファイルから書き出し、エンジン(ne::ui)が読み込む。ファイルの構成はチャンク(ne/asset/chunk_file.h)。

元のフォントのファイルをそのまま持つ(字の並べ方と輪郭の取り出しは実行時に HarfBuzz が行う)。字の輪郭は使う字だけを実行時に GPU 用のデータにする(ne/ui/text.h)ので、事前に焼いた画像は持たない。

### `ne::asset::font_format::font_info`(構造体)

```cpp
struct font_info
```

INFO チャンクの中身

- `u32 face_index` — TTC(複数のフォントをまとめたファイル)のうち使うもの。それ以外は 0
- `float weight` — 可変フォントの太さ(wght 軸。100〜900)。0 なら 400(軸の範囲に無ければ軸の既定)
- `u32 reserved[ 2 ]` — 予備

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'F', 'T' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は font_info が 1 つ)
- `inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' )` — DATA チャンクの id(中身は元のフォントのファイル。TTF / OTF / TTC)

<a id="ne-asset-gltf_references-h"></a>

## `ne/asset/gltf_references.h`

.gltf が参照する外のファイル(buffers と images の URI)と、画像の URI の書き換え。モデルの取り込み(ne/cook/model_folder.h)が使う。

- URI は % から戻した相対パス('/' で区切る)。data:(中に埋め込んだもの)と bufferView から読む画像は外のファイルではないので除く
- 読めない JSON は空(.gltf の書き間違いは変換が知らせる)

### 関数・定数・型の別名・マクロ

- `std::vector<std::string> gltf_dependencies( std::string_view json )` — buffers と images の URI(重なりは 1 つ。buffers が先)
- `std::vector<std::string> gltf_images( std::string_view json )` — glTF の JSON から、images の URI だけを取り出す(埋め込みの data: は除く)
- `std::vector<std::string> gltf_buffers( std::string_view json )` — glTF の JSON から、buffers の URI だけを取り出す(埋め込みの data: は除く)
- `bool is_inside_relative( std::string_view uri ) noexcept` — .gltf のフォルダの中を指す相対パス(.. ・絶対パス・スキーム・\ ・空の区切りが無い)
- `std::optional<std::string> set_gltf_image_uris( std::string_view json, std::span<const std::string> uris )` — images[ i ] の URI を uris[ i ](相対パス。% にして書く)にする(空なら変えない)。bufferView・mimeType は消す(外のファイルを読む)。ほかはそのまま(書き方は整える)。読めない JSON は nullopt

<a id="ne-asset-irradiance_volume_file-h"></a>

## `ne/asset/irradiance_volume_file.h`

.nirvol の読み書き。形式は ne/asset/irradiance_volume_format.h

### `ne::asset::irradiance_volume_file_contents`(構造体)

```cpp
struct irradiance_volume_file_contents
```

ファイルの中身(書くときに渡す。読むときは irradiance_volume_file_view が同じ形で返す)

- `irradiance_volume_format::volume_info info = {}` — ボリュームの情報
- `std::span<const u32> top` — レベル 0 のブリックごとの参照(top_counts の x・y・z の積)
- `std::span<const u32> nodes` — ノードごとの 8 つの子の参照(node_count × 8)
- `std::span<const irradiance_volume_format::brick_info> bricks` — 葉のブリック(brick_count)
- `std::span<const irradiance_volume_format::probe> probes` — プローブの値(葉のブリックの順に brick_probe_count 個ずつ)

### `ne::asset::irradiance_volume_file_view`(クラス)

```cpp
class irradiance_volume_file_view
```

照度のボリュームをコピーせずに参照するビュー。open() で大きさと参照の範囲を確かめる

- `static result<irradiance_volume_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る(チャンクの大きさ、参照の範囲)
- `const irradiance_volume_file_contents& contents() const noexcept` — 中身(元のバイト列を指す)
- `guid asset_guid() const noexcept` — アセットの GUID

### 関数・定数・型の別名・マクロ

- `inline std::vector<std::byte> write_irradiance_volume_file( const irradiance_volume_file_contents& contents, const guid& id )` — 中身からファイルを作る(info の brick_count・node_count・top_counts に各並びの大きさを合わせること)

<a id="ne-asset-irradiance_volume_format-h"></a>

## `ne/asset/irradiance_volume_format.h`

照度のボリュームの形式(.nirvol。種類 "irradiance_volume")。エディタがライトマップと一緒にベイクして書き出す。

プローブは疎な階層のブリックに並ぶ(並びと参照の決まりは ne/interop/irradiance_volume.h)。レベル 0 のブリックは、ボリューム(ローカルの [-size/2, size/2])の −size/2 の角から一辺 brick_cells × coarse_spacing の格子に並び、レベルが 1 つ増えるごとにプローブの間隔が半分になる(子は 8 つ)。値を持つのは葉のブリックだけ。

チャンク(ne/asset/chunk_file.h):

```cpp
VINF  volume_info
VTOP  u32 × top_counts の積(レベル 0 のブリックごとの参照。番号は x が最も速く、次に y、z)
VNOD  u32 × 8 × node_count(ノードごとの 8 つの子の参照)
VBRK  brick_info × brick_count(葉のブリックのレベルと位置)
VPRB  probe × brick_probe_count × brick_count(VBRK と同じ順。ブリックの中はプローブの番号の順)
```

### `ne::asset::irradiance_volume_format::volume_info`(構造体)

```cpp
struct volume_info
```

ボリュームの情報

- `float size[ 3 ]` — ボリュームの大きさ(ローカル。メートル)
- `u32 levels` — レベルの数(1〜max_levels)
- `float world[ 16 ]` — ボリュームのローカルからワールドへの変換(列優先)
- `float coarse_spacing` — レベル 0 のプローブの間隔(メートル)
- `u32 top_counts[ 3 ]` — レベル 0 の各軸のブリックの数
- `u32 brick_count` — 葉のブリックの数
- `u32 node_count` — ノードの数
- `u32 reserved[ 2 ]` — 予約(0)

### `ne::asset::irradiance_volume_format::brick_info`(構造体)

```cpp
struct brick_info
```

葉のブリック

- `u32 level` — レベル
- `u32 coord[ 3 ]` — レベル level のブリックの格子の位置

### `ne::asset::irradiance_volume_format::probe`(構造体)

```cpp
struct probe
```

1 つのプローブ: GPU の 3 枚のテクセル(t0・t1・t2)の RGBA の順の half

- `u16 values[ 12 ]` — SH L1 の RGB(half。r0 g0 b0 r1 g1 b1 r2 g2 b2 r3 g3 b3)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'I', 'V' )` — ファイルの種類の値
- `inline constexpr u32 version = 1` — 形式の版
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'V', 'I', 'N', 'F' )` — チャンク: ボリュームの情報(volume_info)
- `inline constexpr u32 chunk_top = chunk_file::make_fourcc( 'V', 'T', 'O', 'P' )` — チャンク: レベル 0 のブリックごとの参照(u32)
- `inline constexpr u32 chunk_nodes = chunk_file::make_fourcc( 'V', 'N', 'O', 'D' )` — チャンク: ノードごとの 8 つの子の参照(u32 × 8)
- `inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'V', 'B', 'R', 'K' )` — チャンク: 葉のブリック(brick_info)
- `inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'V', 'P', 'R', 'B' )` — チャンク: プローブの値(probe)
- `inline constexpr u32 brick_cells = 4` — ブリックの一辺のセルの数(shader::irradiance_brick_cells)
- `inline constexpr u32 brick_probes = brick_cells + 1` — ブリックの一辺のプローブの数
- `inline constexpr u32 brick_probe_count = brick_probes * brick_probes * brick_probes` — 1 つのブリックのプローブの数(125)
- `inline constexpr u32 max_levels = 5` — レベルの数の上限(shader::irradiance_max_levels)
- `inline constexpr u32 max_top_axis = 4096` — レベル 0 の 1 つの軸のブリックの数の上限
- `inline constexpr u32 max_bricks = 1u << 18` — 葉のブリックの数の上限
- `inline constexpr u32 max_nodes = 1u << 18` — ノードの数の上限
- `inline constexpr u32 entry_empty = 0xFFFFFFFFu` — 値が無い
- `inline constexpr u32 entry_node = 0x80000000u` — 下の 31 ビットがノードの番号
- `inline constexpr u32 brick_bytes = brick_probe_count * static_cast<u32>( sizeof( probe ) )` — 1 つのブリックのバイト数(3000)

<a id="ne-asset-lightmap_file-h"></a>

## `ne/asset/lightmap_file.h`

.nlmap の読み書き。形式は ne/asset/lightmap_format.h

### `ne::asset::lightmap_file_view`(クラス)

```cpp
class lightmap_file_view
```

ライトマップをコピーせずに参照するビュー。open() で大きさを確認する

- `static result<lightmap_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `const lightmap_format::lightmap_info& info() const noexcept` — ライトマップの情報
- `guid asset_guid() const noexcept` — アセットの GUID
- `std::span<const std::byte> color( u32 page ) const noexcept` — page の色のテクスチャ(BC6H)
- `std::span<const std::byte> direction( u32 page ) const noexcept` — page の向きのテクスチャ

### 関数・定数・型の別名・マクロ

- `inline std::vector<std::byte> write_lightmap_file( const lightmap_format::lightmap_info& info, std::span<const std::byte> color, std::span<const std::byte> direction, const guid& id )` — ページを順につなげた色と向きから、ファイルを作る(info.page_count・resolution・direction に大きさを合わせること)

<a id="ne-asset-lightmap_format-h"></a>

## `ne/asset/lightmap_format.h`

ライトマップ(.nlmap。種類 "lightmaps")の形式。エディタがベイクの結果を書き出し(元ファイル。向きは RGBA8)、ne_cook が向きを BC7 にする(変換後)。ファイルの構成はチャンク(ne/asset/chunk_file.h)。リトルエンディアン。

ページ(resolution × resolution のテクスチャ)ごとに 2 枚: 色(BC6H 符号なし。照度 ÷ π)と向き(xyz 主な向き × 0.5 + 0.5、w ベイクした法線の half Lambert。ne/render/lightmaps.h)。どちらも mip 無し、ブロックの行の順に詰める。

### `ne::asset::lightmap_format::direction_encoding`(列挙)

```cpp
enum class direction_encoding : u32
```

向きのテクスチャの持ち方

- `rgba8` — RGBA8(元ファイル。エディタが書く)
- `bc7` — BC7(変換後)

### `ne::asset::lightmap_format::lightmap_info`(構造体)

```cpp
struct lightmap_info
```

INFO チャンクの中身(解像度・ページの数・向きの形式)

- `u32 page_count` — ページの数
- `u32 resolution` — 解像度(1 辺のテクセル数。4 の倍数)
- `direction_encoding direction` — 向きの形式(RGBA8 か BC7)
- `u32 reserved` — 予備

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'L', 'M' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は lightmap_info が 1 つ)
- `inline constexpr u32 chunk_color = make_fourcc( 'C', 'O', 'L', 'R' )` — COLR チャンクの id(中身は色のページを順に。color_page_bytes ずつ)
- `inline constexpr u32 chunk_direction = make_fourcc( 'D', 'I', 'R', 'S' )` — DIRS チャンクの id(中身は向きのページを順に。direction_page_bytes ずつ)
- `inline constexpr u32 max_resolution = 4096` — 解像度の上限
- `inline constexpr u32 max_pages = 256` — ページの数の上限
- `constexpr u64 color_page_bytes( u32 resolution ) noexcept` — 1 ページのバイト数(BC6H / BC7 は 4×4 で 16 バイト)
- `constexpr u64 direction_page_bytes( u32 resolution, direction_encoding encoding ) noexcept` — 向きのテクスチャ 1 ページのバイト数

<a id="ne-asset-material_file-h"></a>

## `ne/asset/material_file.h`

マテリアルのファイル(.nmat)。エディタで作る・モデルの取り込みが書くマテリアルで、mesh_renderer がメッシュのマテリアルのスロットに割り当てる。文字の「キー = 値」の行(# から始まる行はコメント)。書いていないキーは既定の値(default_material())。

```cpp
# ne material
base_color = 1 1 1 1
base_color_texture = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   (テクスチャは変換済みテクスチャの GUID。無ければ書かない)
metallic = 0
roughness = 0.5
emissive = 0 0 0
normal_scale = 1
occlusion_strength = 1
alpha = opaque                                          (opaque / mask / blend。blend は不透明として描く)
alpha_cutoff = 0.5
double_sided = false
shading_model = sheen                                   (default_lit / unlit / sheen / clearcoat / subsurface / hair。
                                                         default_lit なら書かない。続けてそのモデルのキーだけ)
sheen_color = 0.8 0.8 0.8       sheen_roughness = 0.5      sheen_texture = …(rgb 色 a 粗さ)
clearcoat = 1                   clearcoat_roughness = 0.1  clearcoat_texture = …(r 強さ g 粗さ)
subsurface_color = 1 0.3 0.2    opacity = 0.5              subsurface_texture = …(rgb 色 a 不透明度)
hair_scatter = 0.5              hair_backlit = 0.5         hair_bitangent = false(毛の向きは従接線)
```

値は material_format::material(glTF のメタリック・ラフネス)と同じ意味。モデルのキーは ne/asset/shading_models.h の表のもの。知らないキー・読めない値・ほかのモデルのキーはエラー(行の番号を添える)。モデルのキーで書いていないものはモデルの既定の値(set_shading_model())。ne_cook は書き間違いを確認して文字のままコピー、実行時はこれで読む。

### 関数・定数・型の別名・マクロ

- `material_format::material default_material() noexcept` — 書いていないキーの値(白、金属でない、ラフネス 0.5、不透明、片面、default_lit)
- `result<material_format::material> parse_material( std::string_view text )` — .nmat の文字を読む
- `std::string serialize_material( const material_format::material& material )` — 全部のキーを決まった順に書く(テクスチャは有効なものだけ)。parse_material() で読むと同じ値

<a id="ne-asset-material_format-h"></a>

## `ne/asset/material_format.h`

マテリアルの値(.nmat の中身。ne/asset/material_file.h が文字との行き来をする)。モデルの取り込み(ne_cook)が glTF・FBX から作り、実行時は render::material_assets が GPU の形(shader::material)にする

### `ne::asset::material_format::alpha_mode`(列挙)

```cpp
enum class alpha_mode : u32
```

アルファの扱い

- `opaque` — 不透明
- `mask` — しきい値で切り抜く
- `blend` — 混ぜる(半透明)

### `ne::asset::material_format::shading_model`(列挙)

```cpp
enum class shading_model : u32
```

シェーディングモデル(シェーダーの ne_shading_model_* と同じ番号。光の受け方は ne/brdf.hlsli)

- `default_lit` — GGX のスペキュラ + Lambert のディフューズ(glTF の標準)
- `unlit` — 光を受けない(KHR_materials_unlit)
- `sheen` — 布(KHR_materials_sheen)
- `clearcoat` — 上にもう 1 枚のレイヤー(KHR_materials_clearcoat)
- `subsurface` — 皮膚など(光が回り込むディフューズと、薄い所の透過。簡易)
- `hair` — 髪(Marschner / Karis のモデル)

### `ne::asset::material_format::material`(構造体)

```cpp
struct material
```

glTF のメタリック・ラフネス PBR と、シェーディングモデルの値。テクスチャはテクスチャのアセット(.ntex)の GUID で参照する(無効な GUID は無し)。係数はテクスチャの値に掛ける(glTF と同じ)。モデルの値(model_color・model_values・model_texture)の意味はモデルごと:

```cpp
sheen       model_color rgb: シーンの色  values[0]: シーンの粗さ  texture: rgb 色 a 粗さ(sRGB)
clearcoat   values[0]: 強さ  values[1]: 粗さ  texture: r 強さ g 粗さ(線形)
subsurface  model_color rgb: 表面下の色  values[0]: 不透明度  texture: rgb 色 a 不透明度(sRGB)
hair        values[0]: 散乱  values[1]: 逆光  model_flags: material_model_flag_hair_bitangent
```

- `float base_color[ 4 ]` — 基本色(線形 RGBA)
- `float emissive[ 3 ]` — 自己発光(線形 RGB)
- `float metallic` — 金属度(0〜1)
- `float roughness` — 粗さ(0〜1)
- `float alpha_cutoff` — 切り抜きのしきい値(mask のとき)
- `alpha_mode alpha` — アルファの扱い
- `u32 flags` — フラグ(両面など)
- `float normal_scale` — 法線マップの強さ(xy に掛ける)
- `float occlusion_strength` — AO の強さ(0 で無効、1 でテクスチャのまま)
- `shading_model model` — シェーディングモデル
- `u32 model_flags` — シェーディングモデルのフラグ
- `guid base_color_texture` — 基本色のテクスチャの GUID(BC7 sRGB)
- `guid normal_texture` — 法線マップの GUID(BC5。接線空間の xy)
- `guid orm_texture` — BC7(R = AO、G = roughness、B = metallic)
- `guid emissive_texture` — 自己発光のテクスチャの GUID(BC7 sRGB)
- `float model_color[ 4 ]` — シェーディングモデルの色
- `float model_values[ 4 ]` — シェーディングモデルの値
- `guid model_texture` — シェーディングモデルのテクスチャの GUID

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 material_flag_double_sided = 1u << 0` — 両面を描く
- `inline constexpr u32 material_model_flag_hair_bitangent = 1u << 0` — hair: 毛の向きは従接線(UV の V)。無ければ接線(UV の U)

<a id="ne-asset-memory_assets-h"></a>

## `ne/asset/memory_assets.h`

手元の値をそのままアセットにするストレージ(ファイルから読まない。すぐに ready)。エディタが元ファイルから作った音を試聴するときなど。

```cpp
asset::memory_assets<audio::sound> previews;
audio::sound_asset s = previews.add( std::move( value ) );   // GUID はストレージの中だけの番号
previews.collect();                                          // 参照が無くなったものを捨てる(所有スレッドで時々)
```

ストレージは、作ったアセットの参照がすべて無くなってから破棄する。

### `ne::asset::memory_assets`(クラステンプレート)

```cpp
template <class T> class memory_assets final : public asset_storage<T>
```

手元の値をそのままアセットにするストレージ(すぐに ready)

- `asset<T> add( T loaded )` — value を入れて ready のアセットを返す(入れられなければ空)
- `void collect()` — 参照が無くなったアセットを捨てる

<a id="ne-asset-mesh_data-h"></a>

## `ne/asset/mesh_data.h`

実行中に頂点と三角形から作るメッシュの形と、.nmesh の中身への変換。

```cpp
asset::mesh_data data;
const u32 stone = data.add_slot( "stone", stone_material_guid );
data.positions.push_back( { 0.0f, 0.0f, 0.0f } ); ...                    // 頂点と、スロットごとの三角形(反時計回りが表)
data.slots[ stone ].indices.insert( data.slots[ stone ].indices.end(), { 0, 1, 2 } );
const guid id = guid::generate();
render::mesh_asset mesh = rt.meshes().create( id, "wall", asset::write_mesh( data, id ) );
```

LOD・スキン・ブレンドシェイプ・ライトマップの UV は持たない。元ファイルのあるモデルは ne_cook が変換する。

### `ne::asset::mesh_data`(構造体)

```cpp
struct mesh_data
```

- `std::vector<glm::vec3> positions`
- `std::vector<mesh_format::vertex_attributes> attributes` — positions と同じ並び
- `std::vector<slot> slots` — マテリアルのスロットと、それで描く三角形(`name`・`material`(既定のマテリアルの GUID)・`indices`)
- `u32 add_slot( std::string name, const guid& material )` — スロットを足し、番号を返す
- `bool empty() const noexcept` — 三角形が無い

### 関数

- `std::vector<std::byte> write_mesh( const mesh_data& data, const guid& id )` — .nmesh の中身にする(mesh_assets::create() に渡す)。三角形の無いスロットはサブメッシュにしない。data は空でないこと

<a id="ne-asset-mesh_file-h"></a>

## `ne/asset/mesh_file.h`

.nmesh(メッシュ)をコピーせずに読むビュー。形式は ne/asset/mesh_format.h。

### `ne::asset::mesh_file_view`(クラス)

```cpp
class mesh_file_view
```

.nmesh ファイルの中身をコピーせずに参照するビュー。open() でヘッダーと目次、チャンクの大きさを検証し、各チャンクを型付きの span として返す。

- `static result<mesh_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `const mesh_format::file_header& header() const noexcept` — ヘッダー
- `const mesh_format::mesh_info& info() const noexcept` — メッシュの情報
- `guid asset_guid() const noexcept` — アセットの GUID
- `std::span<const float[ 3 ]> positions() const noexcept` — 頂点の位置
- `std::span<const mesh_format::vertex_attributes> attributes() const noexcept` — 位置以外の頂点属性
- `std::span<const u32> indices() const noexcept` — インデックス
- `std::span<const mesh_format::submesh> submeshes() const noexcept` — サブメッシュ
- `std::span<const mesh_format::material_slot> material_slots() const noexcept` — マテリアルのスロット(サブメッシュの material_index の番号)と名前
- `guid material_slot_default( u32 slot ) const noexcept` — スロットの既定のマテリアルの GUID
- `std::string_view material_slot_name( u32 slot ) const noexcept` — スロットの名前
- `std::span<const mesh_format::lod> lods() const noexcept` — LOD(無ければ lods は空。そのときは LOD 0 だけ)。lod_ranges は LOD 1 から、LOD ごとにサブメッシュの順
- `std::span<const mesh_format::lod_range> lod_ranges() const noexcept` — LOD ごと・サブメッシュごとのインデックスの範囲
- `const std::optional<mesh_format::skin_info>& skin_info() const noexcept` — スキン(無ければ skin_info は無し、skin は空)
- `std::span<const mesh_format::skin_vertex> skin() const noexcept` — スキンの頂点(無ければ空)
- `std::span<const mesh_format::joint_bounds> joint_bounds() const noexcept` — ジョイントごとの境界球(無ければ空)
- `const std::optional<mesh_format::morph_info>& morph_info() const noexcept` — ブレンドシェイプ(無ければ morph_info は無し、他は空)
- `std::span<const mesh_format::morph_target> morph_targets() const noexcept` — ブレンドシェイプのターゲット(無ければ空)
- `std::span<const char> morph_names() const noexcept` — ターゲットの名前を続けて並べた文字
- `std::string_view morph_name( const mesh_format::morph_target& t ) const noexcept` — ターゲットの名前
- `std::span<const u32> morph_ranges() const noexcept` — 頂点ごとの差分の範囲
- `std::span<const mesh_format::morph_delta> morph_deltas() const noexcept` — 差分
- `const std::optional<mesh_format::lightmap_info>& lightmap_info() const noexcept` — ライトマップの UV(無ければ lightmap_info は無し、lightmap_uvs は空)
- `std::span<const float[ 2 ]> lightmap_uvs() const noexcept` — ライトマップの UV(無ければ空)
- `std::span<const std::byte> chunk_bytes( u32 id ) const noexcept` — id のチャンクの生データ(GPU へのアップロード用)

<a id="ne-asset-mesh_format-h"></a>

## `ne/asset/mesh_format.h`

変換済みメッシュファイル(.nmesh)の形式。ne_cook が書き出し、エンジンが読み込む。ファイルの構成はチャンク(ne/asset/chunk_file.h)。

頂点データとインデックスは GPU にそのままアップロードできる並びで格納する。読み込み時の変換処理は行わない。リトルエンディアン。

座標系は右手系・Y 軸が上・単位はメートル。表面は反時計回り。

### `ne::asset::mesh_format::bounds`(構造体)

```cpp
struct bounds
```

境界(境界球と AABB)

- `float center[ 3 ]` — 球の中心
- `float radius` — 球の半径
- `float aabb_min[ 3 ]` — AABB の最小
- `float padding0` — 詰め物
- `float aabb_max[ 3 ]` — AABB の最大
- `float padding1` — 詰め物

### `ne::asset::mesh_format::mesh_info`(構造体)

```cpp
struct mesh_info
```

INFO チャンクの中身

- `u32 vertex_count` — 頂点の数
- `u32 index_count` — インデックスの数(元のメッシュ)
- `u32 submesh_count` — サブメッシュの数
- `u32 material_count` — マテリアルのスロットの数
- `bounds mesh_bounds` — メッシュ全体の境界

### `ne::asset::mesh_format::vertex_attributes`(構造体)

```cpp
struct vertex_attributes
```

位置以外の頂点属性(位置は深度パスやカリングで単独で使うので別ストリームにする)

- `float normal[ 3 ]` — 法線
- `float tangent[ 4 ]` — 接線(w は従法線の向き。±1)
- `float uv[ 2 ]` — UV

### `ne::asset::mesh_format::submesh`(構造体)

```cpp
struct submesh
```

サブメッシュ(同じマテリアルで描く範囲)

- `u32 index_offset` — インデックスの先頭
- `u32 index_count` — インデックスの数
- `u32 material_index` — マテリアルのスロットの番号
- `u32 padding` — 詰め物
- `bounds submesh_bounds` — サブメッシュの境界

### `ne::asset::mesh_format::material_slot`(構造体)

```cpp
struct material_slot
```

マテリアルのスロット(material_count 個。サブメッシュの material_index はこの番号)。名前は MSLN の中。メッシュはマテリアルの値を持たない: 描くマテリアル(.nmat)は mesh_renderer::materials がスロットごとに指し、空のフィールドは material(モデルのメタファイルの material.<名前>。無効なら既定のマテリアル)

- `guid material` — 既定のマテリアル(.nmat)の GUID
- `u32 name_offset` — 名前の位置(MSLN チャンクの中のバイト位置)
- `u32 name_length` — 名前の長さ(バイト)

### `ne::asset::mesh_format::skin_info`(構造体)

```cpp
struct skin_info
```

スキン: 頂点を動かすジョイント(最大 4 つ)。位置・法線・接線はバインドポーズのメッシュ空間(位置 = Σ 重み × skin_palette[ ジョイント ] × 頂点。skin_palette はスケルトンの skin_joints の順)

- `guid skeleton` — スケルトン(.nskel)の GUID
- `u32 joint_count` — スケルトンの skin_joint_count(ジョイントの番号はこれより小さい)
- `u32 padding[ 3 ]` — 詰め物

### `ne::asset::mesh_format::skin_vertex`(構造体)

```cpp
struct skin_vertex
```

スキンの頂点 1 つ

- `u16 joints[ skin_influences ]` — 効くジョイントの番号
- `u16 weights[ skin_influences ]` — 重み(unorm16。合計は 65535。重みの大きい順)

### `ne::asset::mesh_format::morph_info`(構造体)

```cpp
struct morph_info
```

ブレンドシェイプ: 頂点ごとに、動かすターゲットの差分だけを持つ(疎)。変形した頂点 = 頂点 + Σ ( 重み − 既定の重み ) × 差分(頂点は既定の重みを焼き込んだ形。法線と接線は足してから正規化する)。LOD はどれも同じ頂点を使うので、そのまま効く

- `u32 target_count` — ターゲットの数
- `u32 delta_count` — 差分の数
- `u32 padding[ 2 ]` — 詰め物

### `ne::asset::mesh_format::morph_target`(構造体)

```cpp
struct morph_target
```

ブレンドシェイプのターゲット 1 つ

- `u32 name_offset` — 名前の位置(MRPN チャンクの中のバイト位置)
- `u32 name_length` — 名前の長さ(バイト)
- `float default_weight` — glTF の既定の重み(頂点に焼き込み済み)
- `float max_displacement` — 位置の差分の長さの最大(重み 1 あたり。カリングの境界を広げる)

### `ne::asset::mesh_format::morph_delta`(構造体)

```cpp
struct morph_delta
```

頂点 1 つ・ターゲット 1 つの差分

- `u32 target` — ターゲットの番号
- `float position[ 3 ]` — 位置の差分
- `float normal[ 3 ]` — 法線の差分
- `float tangent[ 3 ]` — 接線の差分

### `ne::asset::mesh_format::lod`(構造体)

```cpp
struct lod
```

LOD の 1 つ。LOD 1 からは、同じ頂点を使う減らしたインデックス(INDX の続き)を、サブメッシュごとに lod_range で持つ

- `float error` — 元のメッシュとの形の差(メッシュ空間の距離。LOD 0 は 0)。画面上でこれが小さければこの LOD を使える
- `u32 index_count` — この LOD のインデックスの数(サブメッシュの合計)
- `u32 padding[ 2 ]` — 詰め物

### `ne::asset::mesh_format::lod_range`(構造体)

```cpp
struct lod_range
```

1 つの LOD・1 つのサブメッシュのインデックスの範囲

- `u32 index_offset` — インデックスの先頭
- `u32 index_count` — インデックスの数

### `ne::asset::mesh_format::lightmap_info`(構造体)

```cpp
struct lightmap_info
```

ライトマップの UV の情報。UV はこの解像度(1 辺のテクセル数)で、チャートの間に隙間ができるように並べてある。シーンのアトラスはこれ以上の解像度で割り当てる(小さくするとチャートの色がにじむ)

- `u32 resolution` — 解像度(1 辺のテクセル数)
- `float surface_area` — 表面積(メッシュ空間の m²。テクセル密度から解像度を決めるのに使う)
- `u32 padding[ 2 ]` — 詰め物

### `ne::asset::mesh_format::joint_bounds`(構造体)

```cpp
struct joint_bounds
```

スキンのジョイントごとの境界球(バインドポーズのメッシュ空間)。そのジョイントの重みが最も大きい頂点を囲む。実行時はスキンの行列で動かした球を合わせて、インスタンスの境界にする(カリング用)。radius < 0 は頂点が無いジョイント

- `float center[ 3 ]` — 中心
- `float radius` — 半径

### 関数・定数・型の別名・マクロ

- `using file_header = chunk_file::file_header` — ファイルのヘッダー
- `using chunk_entry = chunk_file::chunk_entry` — 目次の 1 つ
- `inline constexpr std::string_view asset_type = "mesh"` — アセットの種類の名前
- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'M', 'S' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は mesh_info が 1 つ)
- `inline constexpr u32 chunk_positions = make_fourcc( 'V', 'P', 'O', 'S' )` — VPOS チャンクの id(中身は float3 が vertex_count 個)
- `inline constexpr u32 chunk_attributes = make_fourcc( 'V', 'A', 'T', 'R' )` — VATR チャンクの id(中身は vertex_attributes が vertex_count 個)
- `inline constexpr u32 chunk_indices = make_fourcc( 'I', 'N', 'D', 'X' )` — INDX チャンクの id(中身は u32 が index_count 個)
- `inline constexpr u32 chunk_submeshes = make_fourcc( 'S', 'U', 'B', 'M' )` — SUBM チャンクの id(中身は submesh が submesh_count 個)
- `inline constexpr u32 chunk_material_slots = make_fourcc( 'M', 'S', 'L', 'T' )` — MSLT チャンクの id(中身は material_slot が material_count 個)
- `inline constexpr u32 chunk_material_names = make_fourcc( 'M', 'S', 'L', 'N' )` — MSLN チャンクの id(中身はスロットの名前をつなげた文字。UTF-8、終端なし)
- `inline constexpr u32 chunk_skin_info = make_fourcc( 'S', 'K', 'N', 'I' )` — SKNI チャンクの id(中身は skin_info が 1 つ。スキンのあるメッシュだけ)
- `inline constexpr u32 chunk_skin = make_fourcc( 'S', 'K', 'I', 'N' )` — SKIN チャンクの id(中身は skin_vertex が vertex_count 個。スキンのあるメッシュだけ)
- `inline constexpr u32 chunk_joint_bounds = make_fourcc( 'S', 'K', 'B', 'D' )` — SKBD チャンクの id(中身は joint_bounds が skin_info::joint_count 個。スキンのあるメッシュだけ)
- `inline constexpr u32 chunk_lods = make_fourcc( 'L', 'O', 'D', 'S' )` — LODS チャンクの id(中身は lod が LOD の数だけ。LOD 0 は元のメッシュ。無ければ LOD 0 だけ)
- `inline constexpr u32 chunk_lod_ranges = make_fourcc( 'L', 'O', 'D', 'R' )` — LODR チャンクの id(中身は lod_range が ( LOD の数 - 1 ) × submesh_count 個。LOD 1 から、LOD ごとにサブメッシュの順)
- `inline constexpr u32 chunk_morph_info = make_fourcc( 'M', 'R', 'P', 'I' )` — MRPI チャンクの id(中身は morph_info が 1 つ。ブレンドシェイプのあるメッシュだけ)
- `inline constexpr u32 chunk_morph_targets = make_fourcc( 'M', 'R', 'P', 'T' )` — MRPT チャンクの id(中身は morph_target が target_count 個)
- `inline constexpr u32 chunk_morph_names = make_fourcc( 'M', 'R', 'P', 'N' )` — MRPN チャンクの id(中身はターゲットの名前をつなげた文字。UTF-8、終端なし)
- `inline constexpr u32 chunk_morph_ranges = make_fourcc( 'M', 'R', 'P', 'V' )` — MRPV チャンクの id(中身は u32 が ( vertex_count + 1 ) 個。頂点 v の差分は [ v, v + 1 ))
- `inline constexpr u32 chunk_morph_deltas = make_fourcc( 'M', 'R', 'P', 'D' )` — MRPD チャンクの id(中身は morph_delta が delta_count 個。頂点の順)
- `inline constexpr u32 chunk_lightmap_info = make_fourcc( 'L', 'M', 'A', 'P' )` — LMAP チャンクの id(中身は lightmap_info が 1 つ。2 つ目の UV のあるメッシュだけ)
- `inline constexpr u32 chunk_lightmap_uvs = make_fourcc( 'L', 'M', 'U', 'V' )` — LMUV チャンクの id(中身は float2 が vertex_count 個。[0, 1]。チャートは重ならない)
- `inline constexpr u32 skin_influences = 4` — 頂点に効くジョイントの数の上限

<a id="ne-asset-meta_file-h"></a>

## `ne/asset/meta_file.h`

アセットのメタファイル(<元ファイル>.nmeta)の読み書き。

### `ne::asset::meta_keys`(列挙)

```cpp
enum class meta_keys : u8
```

設定をメタファイルに書くときに書くキー(read_* / write_* の組で使う)

- `as_needed` — 既定と違うものと、書いてあったもの(メタファイルを短く保つ)
- `all` — すべて(書いて読み直せば同じ値になる。エディタの元に戻すの状態など)

### `ne::asset::meta_file`(クラス)

```cpp
class meta_file
```

アセットのメタファイル(<元ファイル>.nmeta。ne_cook が読み書きし、エディタが作る)

```cpp
# ne asset meta
guid = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071
type = model
scale = 1
optimize = true
```

「キー = 値」の行の並び。# から始まる行はコメント。キーの順序は保持する。editor. で始まるキーはエディタだけが使う値(ne_cook は使わず、変えても変換し直さない。without_editor_keys())。

- `static result<meta_file> parse( std::string_view text )` — メタファイルの文字を読む
- `static result<meta_file> load( const std::filesystem::path& path )` — ファイルから読む(読めない・書き間違いはパスを付けたエラー)
- `std::string serialize() const` — メタファイルの文字にする
- `guid id() const noexcept` — アセットの GUID
- `void set_id( guid value ) noexcept` — GUID を書く
- `const std::string& type() const noexcept` — アセットの種類
- `void set_type( std::string value )` — 種類を書く
- `std::string_view get( std::string_view key, std::string_view fallback = {} ) const` — 変換の設定の値(キーが無ければ fallback)
- `float get_float( std::string_view key, float fallback ) const` — キーの値を数として読む(無いか読めなければ fallback)
- `bool get_bool( std::string_view key, bool fallback ) const` — キーの値を真偽値として読む(無いか読めなければ fallback)
- `bool set_default( std::string_view key, std::string_view value )` — キーが無ければ値を追加する(追加したら true)
- `void set( std::string_view key, std::string_view value )` — 値を変える(キーが無ければ追加する)
- `static bool is_editor_key( std::string_view key ) noexcept` — エディタだけが使うキー(変換に影響しない)
- `meta_file without_editor_keys() const` — エディタだけが使うキーを除いたコピー(ne_cook が変換し直すかを決めるのに使う)

### 関数・定数・型の別名・マクロ

- `std::filesystem::path meta_path_for( const std::filesystem::path& source )` — source のメタファイルのパス(<source>.nmeta)

<a id="ne-asset-radiance_hdr-h"></a>

## `ne/asset/radiance_hdr.h`

Radiance HDR(.hdr。RGBE)を書く。環境マップの撮影(エディタ)が使う。読むのは ne_cook(panorama_reader)。幅が 8〜32767 なら行ごとに新しい RLE の形(そのまま並べる塊だけ)、それ以外は画素をそのまま並べる。負・NaN・無限大は 0

### 関数・定数・型の別名・マクロ

- `std::vector<std::byte> write_radiance_hdr( u32 width, u32 height, std::span<const glm::vec3> radiance )` — width × height の線形の値(行の順。上の行から)のファイルの中身

<a id="ne-asset-runtime_settings_file-h"></a>

## `ne/asset/runtime_settings_file.h`

ランタイム設定のファイル(元のアセットのフォルダのルートの runtime.nrs。プロジェクトに 1 つ)。ゲームが起動するときに読む値で(ne/app/runtime_settings.h)、エディタのパイプラインのワークスペースの「ゲームで使う」が書く。ne_cook が種類 runtime_settings として書き方を確認、文字のままコピーする。

```cpp
# ne runtime settings
pipeline = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   ← ゲームが描くレンダーパイプライン(.nrp)の GUID
input = 8d1e…                                  ← ゲームの入力の割り当て(.ninput)の GUID(app::game_input::create( rt ))
```

「キー = 値」の行(# から始まる行はコメント)。書いていないキーは既定(どれも無し)。知らないキー・読めない値はエラー(行の番号を添える)

### `ne::asset::runtime_settings`(構造体)

```cpp
struct runtime_settings
```

ランタイム設定(最初のシーン・ウィンドウ・言語など)

- `guid pipeline` — レンダーパイプライン(.nrp)の GUID(無効なら標準のもの)
- `guid input` — 入力の割り当て(.ninput)の GUID(無効なら無し)

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view runtime_settings_asset_type = "runtime_settings"` — ランタイム設定のアセットの種類
- `inline constexpr std::string_view runtime_settings_file = "runtime.nrs"` — ランタイム設定のファイルの名前
- `result<runtime_settings> parse_runtime_settings( std::string_view text )` — ランタイム設定の文字を読む
- `std::string serialize_runtime_settings( const runtime_settings& settings )` — 全部のキーを書く(無効な GUID のキーは書かない)。parse_runtime_settings() で読むと同じ値

<a id="ne-asset-shading_models-h"></a>

## `ne/asset/shading_models.h`

シェーディングモデルの値の表(material_format::material の汎用のフィールド model_color・model_values・model_texture・model_flags の、モデルごとの意味)。.nmat のキー(material_file)、モデルの既定の値(set_shading_model())、エディタのマテリアルのタブの行は、すべてこの表から作る。シェーダー(ne/material.hlsli)は GPU の形(shader::material)の同じフィールドを同じ意味で読む。

```cpp
for( const model_parameter& p : shading_model_parameters( m.model ) )
{
    std::span<float> values = parameter_values( m, p );   // 色は 3 つ、値は 1 つ(テクスチャ・フラグは空)
}
```

### `ne::asset::model_slot`(列挙)

```cpp
enum class model_slot : u8
```

シェーディングモデルの値を入れる、マテリアルのフィールド

- `color` — model_color の rgb(線形)
- `value0` — model_values[ 0 ]
- `value1` — model_values[ 1 ]
- `texture` — model_texture
- `flag` — model_flags の 1 bit(model_parameter::flag)

### `ne::asset::color_default`(列挙)

```cpp
enum class color_default : u8
```

色の既定(モデルを選んだときの base_color から)

- `base_color` — 基本色と同じ色
- `sqrt_base_color` — √(同じ色味で少し明るい。Filament のシーンの既定)

### `ne::asset::model_parameter`(構造体)

```cpp
struct model_parameter
```

シェーディングモデルの値 1 つ(名前・フィールド・範囲)

- `std::string_view key` — .nmat のキー。エディタのテキストは "material.<key>"
- `model_slot slot` — 値を入れるフィールド
- `float default_value = 0.0f` — 既定の値(slot が value0 / value1 のとき)
- `color_default color = color_default::base_color` — 既定の色(slot が color のとき)
- `texture_format::usage usage = texture_format::usage::base_color` — テクスチャの用途(slot が texture のとき)
- `u32 flag = 0` — 使うときに立てる model_flags のビット(slot が flag のとき)

### 関数・定数・型の別名・マクロ

- `inline constexpr material_format::shading_model all_shading_models[] = { material_format::shading_model::default_lit, material_format::shading_model::unlit, material_format::shading_model::sheen, material_format::shading_model::clearcoat, material_format::shading_model::subsurface, material_format::shading_model::hair, }` — すべてのシェーディングモデル(エディタの一覧の順)
- `constexpr std::span<const model_parameter> shading_model_parameters( material_format::shading_model model ) noexcept` — シェーディングモデルの値の一覧(default_lit・unlit は無し)
- `constexpr const model_parameter* shading_model_texture( material_format::shading_model model ) noexcept` — シェーディングモデルのテクスチャの値(無ければ nullptr)
- `std::string_view shading_model_name( material_format::shading_model model ) noexcept` — シェーディングモデルの名前(.nmat に書く値。"default_lit" など)
- `std::optional<material_format::shading_model> parse_shading_model( std::string_view name ) noexcept` — 名前のシェーディングモデル(無ければ nullopt)
- `void set_shading_model( material_format::material& material, material_format::shading_model model ) noexcept` — モデルを替え、モデルの値をそのモデルの既定にする(値の意味がモデルで違うため)
- `std::span<float> parameter_values( material_format::material& material, const model_parameter& parameter ) noexcept` — 値の場所(色は 3 つ、値は 1 つ。テクスチャ・フラグは空)
- `std::span<const float> parameter_values( const material_format::material& material, const model_parameter& parameter ) noexcept` — マテリアルの中の、値の場所

<a id="ne-asset-skeleton_file-h"></a>

## `ne/asset/skeleton_file.h`

.nskel(スケルトン)の書き出しと、コピーせずに読むビュー(skeleton_file_view)。

### `ne::asset::skeleton_file_contents`(構造体)

```cpp
struct skeleton_file_contents
```

.nskel を書き出す中身(ne_cook とテストが使う)

- `guid id` — アセットの GUID
- `std::vector<skeleton_format::joint> joints` — ジョイント
- `std::vector<skeleton_format::joint_name> names` — ジョイントの名前(joints と同じ数)
- `std::vector<u32> skin_joints` — スキンのジョイントの番号
- `std::vector<skeleton_format::matrix> inverse_bind` — バインドポーズの逆行列(skin_joints と同じ数)

### `ne::asset::skeleton_file_view`(クラス)

```cpp
class skeleton_file_view
```

.nskel の中身をコピーせずに参照するビュー。open() でジョイントの並び(親が先)と番号の範囲を検証する

- `static result<skeleton_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `guid asset_guid() const noexcept` — アセットの GUID
- `const skeleton_format::skeleton_info& info() const noexcept` — スケルトンの情報
- `std::span<const skeleton_format::joint> joints() const noexcept` — ジョイント
- `std::span<const skeleton_format::joint_name> names() const noexcept` — ジョイントの名前
- `std::span<const u32> skin_joints() const noexcept` — スキンのジョイントの番号
- `std::span<const skeleton_format::matrix> inverse_bind() const noexcept` — スキンのジョイントのバインドポーズの逆行列

### 関数・定数・型の別名・マクロ

- `inline std::vector<std::byte> build_skeleton_file( const skeleton_file_contents& contents )` — .nskel のバイト列を作る

<a id="ne-asset-skeleton_format-h"></a>

## `ne/asset/skeleton_format.h`

変換済みのスケルトンファイル(.nskel)の形式。ne_cook が glTF のスキンから書き出し、エンジン(ne::anim)が読み込む。ファイルの構成はチャンク(ne/asset/chunk_file.h)。

- ジョイントは glTF のノードのうち、スキンのジョイントとその先祖(シーンのルートまで)。親は必ず子より前に並ぶ(先頭から順に、親の行列 × 自分の行列 を求めればモデル空間になる)
- スキンのジョイント(skin_joints)はメッシュの頂点が指す番号の並び。バインドポーズの逆行列もこの並び
- 変換時の拡大(メタファイルの scale)は、移動の成分(初期のポーズ、アニメーション、バインドポーズの逆行列)とメッシュの頂点に焼き込んである(一様な拡大は親子の行列の外へ出せるので、ルートに行列を掛けなくてよい)

### `ne::asset::skeleton_format::matrix`(構造体)

```cpp
struct matrix
```

4x4 の行列(列優先)

- `float m[ 16 ]` — 要素(列優先。GLM と同じ)

### `ne::asset::skeleton_format::skeleton_info`(構造体)

```cpp
struct skeleton_info
```

INFO チャンクの中身

- `u32 joint_count` — ジョイントの数
- `u32 skin_joint_count` — スキンのジョイントの数
- `u32 padding[ 2 ]` — 詰め物

### `ne::asset::skeleton_format::joint`(構造体)

```cpp
struct joint
```

ジョイントと初期のポーズ(アニメーションが動かさないジョイントはこのポーズのまま)

- `i32 parent` — 親のジョイントの番号(no_parent か、自分より前の番号)
- `u32 padding0[ 3 ]` — 詰め物
- `float translation[ 3 ]` — 移動
- `float padding1` — 詰め物
- `float rotation[ 4 ]` — 回転(クォータニオン。xyzw)
- `float scale[ 3 ]` — 拡大
- `float padding2` — 詰め物

### `ne::asset::skeleton_format::joint_name`(構造体)

```cpp
struct joint_name
```

ジョイントの名前(固定の長さ)

- `char text[ 64 ]` — 名前(UTF-8、NUL 終端)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'S', 'K' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は skeleton_info が 1 つ)
- `inline constexpr u32 chunk_joints = make_fourcc( 'J', 'O', 'I', 'N' )` — JOIN チャンクの id(中身は joint が joint_count 個)
- `inline constexpr u32 chunk_names = make_fourcc( 'N', 'A', 'M', 'E' )` — NAME チャンクの id(中身は joint_name が joint_count 個)
- `inline constexpr u32 chunk_skin_joints = make_fourcc( 'S', 'K', 'J', 'T' )` — SKJT チャンクの id(中身はスキンのジョイントの番号。u32 が skin_joint_count 個)
- `inline constexpr u32 chunk_inverse_bind = make_fourcc( 'I', 'B', 'N', 'D' )` — IBND チャンクの id(中身は matrix が skin_joint_count 個)
- `inline constexpr i32 no_parent = -1` — ルートのジョイントの親の番号

<a id="ne-asset-sound_file-h"></a>

## `ne/asset/sound_file.h`

.nsound(音)をコピーせずに読むビュー。形式は ne/asset/sound_format.h。

### `ne::asset::sound_file_view`(クラス)

```cpp
class sound_file_view
```

.nsound ファイルの中身をコピーせずに参照するビュー。open() で形式・長さ・ループの範囲・データの大きさを検証する

- `static result<sound_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `const sound_format::sound_info& info() const noexcept` — 音の情報
- `guid asset_guid() const noexcept` — アセットの GUID
- `std::span<const i16> samples() const noexcept` — pcm_s16: チャンネルを交互に並べたサンプル(16 バイト境界にあるので i16 として読める)
- `std::span<const std::byte> encoded() const noexcept` — Ogg Vorbis のストリーム(codec が vorbis のとき)

<a id="ne-asset-sound_format-h"></a>

## `ne/asset/sound_format.h`

変換済みの音のファイル(.nsound)の形式。ne_cook が書き出し、エンジンが読み込む(chunk_file.h の形)。

チャンク:

```cpp
INFO  sound_info(形式・サンプリングレート・チャンネル数・長さ・ループの範囲)
DATA  pcm_s16 … チャンネルを交互に並べた 16bit 符号付き整数(frame_count × channels 個)
      vorbis  … Ogg Vorbis のストリーム(実行時に少しずつデコードする。ストリーミングの音)
```

元のサンプリングレートとチャンネル数(1 か 2)をそのまま持つ。出力のデバイスのレートへの変換は再生側(XAudio2)が行う。ループの範囲はフレームで [loop_start, loop_end)。ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る(イントロを付けて途中から繰り返せる)。リトルエンディアン。

### `ne::asset::sound_format::codec`(列挙)

```cpp
enum class codec : u32
```

中身の形式

- `pcm_s16` — 16bit の PCM
- `vorbis` — Ogg Vorbis

### `ne::asset::sound_format::sound_info`(構造体)

```cpp
struct sound_info
```

INFO チャンクの中身

- `codec format` — 中身の形式
- `u32 sample_rate` — サンプリングレート(Hz)
- `u32 channels` — チャンネルの数(1 か 2)
- `u32 reserved` — 予備
- `u64 frame_count` — フレームの数(1 チャンネルあたりのサンプルの数)
- `u64 loop_start` — ループの始まり(フレーム)
- `u64 loop_end` — フレーム(loop_start < loop_end <= frame_count)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'S', 'D' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 max_channels = 2` — チャンネルの数の上限
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は sound_info が 1 つ)
- `inline constexpr u32 chunk_data = chunk_file::make_fourcc( 'D', 'A', 'T', 'A' )` — DATA チャンクの id(中身は音のデータ。PCM か Ogg Vorbis)

<a id="ne-asset-source_types-h"></a>

## `ne/asset/source_types.h`

変換できる元ファイルの拡張子と、そのアセットの種類(ne_cook の cook_asset() の振り分け、エディタが作る・取り込むときのメタファイル)。拡張子の一覧は cmake/ne_assets.cmake の ne_asset_extensions() とテストで比べる。種類の名前は各部の定数(render::gpu_mesh::asset_type など。ne_core からは読めないので文字で持つ)ともテストで比べる。

### `ne::asset::source_type`(構造体)

```cpp
struct source_type
```

変換できる元ファイルの種類 1 つ(拡張子と種類)

- `std::string_view extension` — 拡張子(小文字。".gltf" など)
- `std::string_view type` — メタファイルの種類("model")。変換したインデックスの種類と違うことがある(モデルは mesh)

### 関数・定数・型の別名・マクロ

- `std::span<const source_type> source_types() noexcept` — 全部(拡張子の重なりは無い)。モデル、音、フォント、環境、テクスチャ(画像。.gltf が使う画像は変換で飛ばす)、UI、スタイルシート、シーン、DDGI、レンダーパイプライン、入力の割り当て、マテリアル
- `std::string lower_extension( const std::filesystem::path& path )` — 拡張子を ASCII の小文字で(".GLTF" → ".gltf"。".gltf" だけの名前・フォルダの区切りで終わる名前は拡張子なし)
- `std::optional<std::string_view> source_type_of( const std::filesystem::path& path )` — path(元ファイル)のアセットの種類(変換できない拡張子なら無し)
- `bool is_source_file( const std::filesystem::path& path )` — 変換できる元ファイル

<a id="ne-asset-texture_file-h"></a>

## `ne/asset/texture_file.h`

.ntex(テクスチャ)をコピーせずに読むビューと、用途だけを読む関数。形式は ne/asset/texture_format.h。

### `ne::asset::texture_file_view`(クラス)

```cpp
class texture_file_view
```

.ntex ファイルの中身をコピーせずに参照するビュー。open() でヘッダーと mip の表を検証する

- `static result<texture_file_view> open( std::span<const std::byte> data )` — バイト列を検証してビューを作る
- `const texture_format::file_header& header() const noexcept` — ヘッダー
- `guid asset_guid() const noexcept` — アセットの GUID
- `u32 mip_count() const noexcept` — mip の数
- `const texture_format::mip_entry& mip( u32 index ) const noexcept` — mip の表の 1 つ
- `std::span<const std::byte> mip_bytes( u32 index ) const noexcept` — mip のバイト列

### 関数・定数・型の別名・マクロ

- `inline std::optional<texture_format::usage> read_texture_usage( const std::filesystem::path& path )` — .ntex ファイルの用途(ヘッダーだけ読む。エディタがマテリアルの行に合うかを見る)。読めない・違うバージョンなら無し

<a id="ne-asset-texture_format-h"></a>

## `ne/asset/texture_format.h`

変換済みテクスチャファイル(.ntex)の形式。ne_cook が書き出し、エンジンが読み込む。

ファイルの構成:

```
file_header
mip_entry × mip_count     (mip 0 が最大)
各 mip のデータ           (16 バイト境界に揃える)
```

各 mip はブロック(BC は 4×4 ピクセル)の行を row_pitch バイトずつ詰めて並べる(GPU の行の揃えは読み込み側で行う)。リトルエンディアン。

### `ne::asset::texture_format::pixel_format`(列挙)

```cpp
enum class pixel_format : u32
```

画素の形式

- `bc7_srgb` — BC7 の sRGB(色。基本色・自己発光)
- `bc7` — 線形のデータ(ORM: R = AO、G = roughness、B = metallic)
- `bc5` — 法線(接線空間の xy。z は sqrt( 1 - x² - y² ))

### `ne::asset::texture_format::usage`(列挙)

```cpp
enum class usage : u32
```

テクスチャの用途(変換の仕方と、マテリアルでの意味)

- `base_color` — 基本色(sRGB)
- `normal` — 法線マップ
- `orm` — 遮蔽・粗さ・金属度
- `emissive` — 自己発光(sRGB)

### `ne::asset::texture_format::file_header`(構造体)

```cpp
struct file_header
```

ファイルのヘッダー

- `u32 magic` — ファイルの先頭のマーク
- `u32 version` — 形式のバージョン
- `guid asset_guid` — アセットの GUID
- `pixel_format format` — 画素の形式
- `u32 width` — 幅
- `u32 height` — 高さ
- `u32 mip_count` — mip の数
- `usage texture_usage` — 用途
- `u32 reserved[ 3 ]` — 予備

### `ne::asset::texture_format::mip_entry`(構造体)

```cpp
struct mip_entry
```

mip の表の 1 つ(位置・大きさ)

- `u64 offset` — ファイルの先頭からの位置(バイト)
- `u64 size` — 大きさ(バイト。row_pitch × rows)
- `u32 width` — 幅(ピクセル)
- `u32 height` — 高さ
- `u32 row_pitch` — ブロックの 1 行のバイト数
- `u32 rows` — ブロックの行の数

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'T', 'X' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン
- `inline constexpr u32 data_alignment = 16` — データの揃え(バイト)
- `inline constexpr u32 max_mips = 16` — mip の数の上限
- `constexpr std::string_view usage_name( usage u ) noexcept` — 用途の名前(メタファイルの usage。base_color・normal・orm・emissive)
- `inline constexpr usage all_usages[] = { usage::base_color, usage::normal, usage::orm, usage::emissive }` — すべての用途(メニューの並び)と、メタファイルに無いときの用途
- `inline constexpr usage default_usage = usage::base_color` — 既定の用途
- `constexpr std::optional<usage> parse_usage( std::string_view name ) noexcept` — 名前の用途(無ければ nullopt)
- `constexpr u32 block_bytes( pixel_format ) noexcept` — 1ブロック(4×4 ピクセル)のバイト数。BC5 / BC7 はどちらも 16
