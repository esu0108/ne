# core — 基本の型と道具

ne のどのモジュールも使う、基本の型と小さなツール。ほかのモジュールに依らず、OS にも依らない(`ne_core`)。

- **型**: `u8`〜`u64`・`i32`・`f32` などの別名と、コピーもムーブもできない基底の `non_copyable`(`types.h`)。
- **失敗の返し方**: 例外は使わず、`result<T>` と `error`(`result.h`)で返す。続けられない誤りは `NE_ASSERT` と `fatal_error()`(`assert.h`)。
- **ハンドルとプール**: GPU のリソースなどは、世代付きの `handle<Tag>` で指し、`pool<Tag, T>` に置く(`handle.h`・`pool.h`)。
- **文字列**: ne の文字列はどこでも UTF-8 の `std::string`。パスとの行き来は `path_to_utf8()` / `utf8_to_path()`(`utf8.h`)を使い、`path::string()` は使わない。
- **ファイル**: 丸ごと読む・書くのは `read_binary_file()` / `read_text_file()` / `write_file_atomically()`(`file.h`)。
- **ログ**: `log_info()` / `log_warning()` / `log_error()`(`log.h`)。どのスレッドからでも書ける。
- **その他**: フレームごとのアリーナ(`frame_arena.h`)、GUID(`guid.h`)、ハッシュ(`hash.h`)、「キー = 値」の読み取り(`key_value.h`)、リフレクション(`reflect.h`)。

```cpp
ne::result<std::string> text = ne::read_text_file( path );
if( !text )
{
    ne::log_error( "読めない: {}", text.error().message );
    return;
}
```

## ヘッダー

- [`ne/core/ascii.h`](#ne-core-ascii-h) — ASCII の空白と、前後の空白を除く関数
- [`ne/core/assert.h`](#ne-core-assert-h) — 前提条件の確認と、続けられない誤り
- [`ne/core/engine_component.h`](#ne-core-engine_component-h) — エンジンが値を決めるコンポーネントを作る道具
- [`ne/core/file.h`](#ne-core-file-h) — ファイルを丸ごと読む・書く
- [`ne/core/frame_arena.h`](#ne-core-frame_arena-h) — フレームごとのアリーナ
- [`ne/core/function_ref.h`](#ne-core-function_ref-h) — 呼び出し可能なものへの所有しない参照
- [`ne/core/guid.h`](#ne-core-guid-h) — 128bit の GUID
- [`ne/core/handle.h`](#ne-core-handle-h) — 世代付きハンドル
- [`ne/core/hash.h`](#ne-core-hash-h) — 変更検出用のハッシュ
- [`ne/core/image.h`](#ne-core-image-h) — CPU の画像と、大きさ・mip・色の空間の変換
- [`ne/core/key_value.h`](#ne-core-key_value-h) — 「キー = 値」の行を読む
- [`ne/core/language.h`](#ne-core-language-h) — 言語のタグ(BCP 47)
- [`ne/core/language_catalog.h`](#ne-core-language_catalog-h) — ne が扱う言語とフォントの表
- [`ne/core/log.h`](#ne-core-log-h) — ログと、ログを受け取る購読
- [`ne/core/math.h`](#ne-core-math-h) — 数学の補助関数(GLM)
- [`ne/core/overloaded.h`](#ne-core-overloaded-h) — std::visit に渡す型ごとの関数をまとめる
- [`ne/core/pool.h`](#ne-core-pool-h) — 世代付きハンドルで管理するプール
- [`ne/core/reflect.h`](#ne-core-reflect-h) — 型の情報(リフレクション)
- [`ne/core/result.h`](#ne-core-result-h) — 成功の値か失敗を持つ result<T>
- [`ne/core/string_map.h`](#ne-core-string_map-h) — 文字列をキーにする表
- [`ne/core/types.h`](#ne-core-types-h) — 基本の型の別名と non_copyable
- [`ne/core/utf8.h`](#ne-core-utf8-h) — UTF-8 の変換

<a id="ne-core-ascii-h"></a>

## `ne/core/ascii.h`

ASCII の空白と、前後の空白を除く関数(設定ファイル・定義ファイル・マークアップを読むところで使う)。改行に意味がある所があるので、空白の範囲で 3 つに分ける:

| 関数                         | 空白とみなすもの            | 使う所                                         |
| --- | --- | --- |
| is_blank / trim_blanks       | スペース・タブ              | 行の中の文(改行は文の一部。リッチテキスト)    |
| is_line_space / trim_line    | スペース・タブ・CR          | 行ごとの定義(LF は行の区切り。CRLF の CR は空白) |
| is_space / trim              | スペース・タブ・CR・LF      | ファイル全体・改行を区切りに使わない形式       |

Unicode の空白(全角スペースなど)は空白にしない。

### 関数・定数・型の別名・マクロ

- `constexpr bool is_blank( char c ) noexcept` — スペースかタブ
- `constexpr bool is_line_space( char c ) noexcept` — スペース・タブ・CR
- `constexpr bool is_space( char c ) noexcept` — スペース・タブ・CR・LF
- `constexpr std::string_view trim_blanks( std::string_view s ) noexcept` — 前後のスペースとタブを除く
- `constexpr std::string_view trim_line( std::string_view s ) noexcept` — 前後のスペース・タブ・CR を除く
- `constexpr std::string_view trim( std::string_view s ) noexcept` — 前後のスペース・タブ・CR・LF を除く

<a id="ne-core-assert-h"></a>

## `ne/core/assert.h`

前提条件の確認(NE_ASSERT など。Debug でだけ有効)と、続けられない誤り(fatal_error())。

### 関数・定数・型の別名・マクロ

- `NE_ASSERT( expression )` — Debug で expression が偽なら、ログに出して止める(Release では何もしない)
- `NE_ASSERT_FAIL( message )` — 到達してはいけない場所(無効なハンドルなど)

<a id="ne-core-engine_component-h"></a>

## `ne/core/engine_component.h`

エンジンが値を決めるコンポーネント(ユーザーは読むだけ)を作るための道具。

registry はユーザーにも開いているので、エンジンが持つ不変条件(親子の並び、ワールドの行列、プレハブのパーツのマーク、アニメーションのポーズなど)を型で守る:

- フィールドは private で、読む関数だけを公開する。書くのは、その型が friend にした中のエントリポイント(src の中の *_access)だけ
- コンストラクタは engine_component_key<エントリポイント> を受け取る。鍵を作れるのはエントリポイントだけなので、registry.emplace<T>() をユーザーは書けない
- pinned_component を継承し、コピーもムーブもできない(EnTT の pinned type。置き場は in-place delete になる)。registry.replace() / patch() の中の代入や、ほかのエンティティの値のコピーでも書き換えられない
- registry.remove() と破棄はできる(型ごとに、外れても壊れないようにする)

### `ne::engine_component_key`(クラステンプレート)

```cpp
template <class Access> class engine_component_key final
```

エンジンが値を決めるコンポーネントを作る鍵(Access だけが作れる)

### `ne::pinned_component`(クラス)

```cpp
class pinned_component
```

コピーもムーブもできないコンポーネントの基底(EnTT の pinned type)

<a id="ne-core-file-h"></a>

## `ne/core/file.h`

ファイルを丸ごと読む・書く(std::fstream。どのスレッドからでもよい)。

```cpp
auto text = read_text_file( path );            // 失敗は「ファイルを開けません: <パス>」など
auto written = write_file_atomically( path, text );
```

- read_binary_file() / read_text_file(): 中身をそのまま(文字は UTF-8 のまま。改行も変えない)
- write_file_atomically(): 先祖のフォルダが無ければ作り、隣の一時ファイル(<名前>.saving)に書いてから置き換える(途中で失敗しても前のファイルは残り、一時ファイルも消す)

アセットの非同期の読み込みは platform::read_file()(テストで差し替える)を使う。

### 関数・定数・型の別名・マクロ

- `result<std::vector<std::byte>> read_binary_file( const std::filesystem::path& path )` — ファイルの中身をそのまま読む
- `result<std::string> read_text_file( const std::filesystem::path& path )` — ファイルの中身を文字列として読む(UTF-8 のまま。改行も変えない)
- `result<void> write_file_atomically( const std::filesystem::path& path, std::span<const std::byte> data )` — バイト列を一時ファイルに書いてから置き換える
- `result<void> write_file_atomically( const std::filesystem::path& path, std::string_view text )` — 文字列を一時ファイルに書いてから置き換える

<a id="ne-core-frame_arena-h"></a>

## `ne/core/frame_arena.h`

フレームごとのアリーナ(frame_arena): 先頭から詰めて確保し、reset() でまとめて捨てる。

### `ne::frame_arena`(クラス)

```cpp
class frame_arena final : non_copyable
```

フレームごとのアリーナ。確保は先頭から詰めるだけで、reset() でまとめて捨てる。create<T>() で作ったオブジェクトのデストラクタは reset() のときに逆順で呼ぶ(自明なものは呼ばない)。ブロックは解放せずに使い回すので、慣れてくるとフレーム中のメモリ確保は起きない。スレッドセーフではない(スレッドごと、または用途ごとに持つ)。

- `explicit frame_arena( std::size_t block_size = 64 * 1024 )` — ブロックの大きさ(バイト)を受け取って作る
- `void* allocate( std::size_t size, std::size_t alignment )` — size バイトを alignment(2 のべき乗)の境界に置いて返す。揃えるのはアドレスそのもの(ブロックの先頭は普通の型の境界にしか揃わないので、オフセットではなくアドレスで揃える)。大きすぎて計算があふれる size は続けられない誤り(detail::fatal_error。例外は使わない)
- `template <class T, class... Args> T* create( Args&&... args )` — T をアリーナに作る(デストラクタは reset() のときに呼ぶ)
- `std::string_view join( std::initializer_list<std::string_view> parts )` — parts をつないだ文字列をアリーナにコピーする(reset() まで有効)。毎フレームの名前(レンダーグラフのパス・リソースなど)をヒープに確保せずに持つのに使う
- `void reset() noexcept` — 中身を捨てる(デストラクタを逆順に呼び、先頭に戻る)

<a id="ne-core-function_ref-h"></a>

## `ne/core/function_ref.h`

呼び出し可能なものへの、所有しない参照(function_ref)。

### `ne::function_ref`(クラステンプレート)

```cpp
template <class R, class... Args> class function_ref<R( Args... )>
```

呼び出し可能なものへの、所有しない参照(C++26 の std::function_ref 相当)。メモリ確保をしない。参照先は function_ref を使い終わるまで生きている必要がある。

- `template <class F> requires( !std::is_same_v<std::remove_cvref_t<F>, function_ref> && std::is_invocable_r_v<R, F&, Args...> ) function_ref( F&& function ) noexcept` — NOLINT: 呼べるもの(関数・ラムダ)から暗黙に変換して作る(引数にそのまま渡せるように)
- `R operator()( Args... args ) const` — 参照先を呼ぶ

<a id="ne-core-guid-h"></a>

## `ne/core/guid.h`

128bit の GUID(アセットの識別子)と、その文字列への変換。

### `ne::guid`(構造体)

```cpp
struct guid
```

128bit の GUID。アセットの識別子に使う(メタファイルに保存し、移動や改名でも変わらない)

文字列表現は小文字の16進数32桁(区切りなし)。例: 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071

- `u64 high = 0` — 上位 64bit
- `u64 low = 0` — 下位 64bit
- `static guid generate()` — 新しい GUID を作る
- `static std::optional<guid> parse( std::string_view text ) noexcept` — 文字列(32 桁の 16 進数)を読む。読めなければ nullopt
- `std::string to_string() const` — 32 桁の 16 進数の文字列にする
- `constexpr bool valid() const noexcept` — 有効な GUID(0 でない)
- `constexpr explicit operator bool() const noexcept` — 有効な GUID(0 でない)

### `::hash`(構造体)

```cpp
template <> struct std::hash<ne::guid>
```

guid をキーにする std::hash

- `std::size_t operator()( const ne::guid& g ) const noexcept` — ハッシュの値

<a id="ne-core-handle-h"></a>

## `ne/core/handle.h`

世代付きハンドル(handle<Tag>)。プール(ne/core/pool.h)の要素を指す。

### `ne::handle`(クラステンプレート)

```cpp
template <class Tag> class handle
```

世代付きハンドル(32bit: インデックス20bit / 世代12bit)

Tag で型を区別する。例: using pipeline_handle = handle<struct pipeline_tag>;全ビットが1の値を無効値とする。プールは世代が最大値に達したスロットを退役させるので、有効なハンドルが無効値と一致することはない。

- `static constexpr u32 index_bits = 20` — インデックスのビット数
- `static constexpr u32 generation_bits = 12` — 世代のビット数
- `static constexpr u32 index_mask = ( 1u << index_bits ) - 1` — インデックスのマスク
- `static constexpr u32 generation_mask = ( 1u << generation_bits ) - 1` — 世代のマスク
- `static constexpr u32 max_generation = generation_mask - 1` — 使う世代の最大値(世代がこれに達した番号は、もう使わない)
- `static constexpr u32 invalid_value = 0xFFFFFFFFu` — 無効なハンドルの値
- `constexpr handle() noexcept = default` — 無効なハンドルを作る
- `constexpr handle( u32 slot_index, u32 slot_generation ) noexcept` — index は index_mask まで、generation は max_generation まで(超えると切り詰められて別のハンドルになる。両方とも最大だと無効な値と同じになる)。Debug では範囲を確認する
- `static constexpr handle from_value( u32 packed ) noexcept` — 詰めた値からハンドルを作る
- `constexpr u32 index() const noexcept` — 要素の番号(プールの中の位置)
- `constexpr u32 generation() const noexcept` — 世代(同じ番号を使い直すたびに増え、古いハンドルと見分ける)
- `constexpr u32 value() const noexcept` — インデックスと世代を詰めた値
- `constexpr bool valid() const noexcept` — 有効なハンドル(無効な値でない。要素がまだあるかはプールに聞く)
- `constexpr explicit operator bool() const noexcept` — 有効なハンドル(無効な値でない。要素がまだあるかはプールに聞く)

### `::hash`(クラステンプレート)

```cpp
template <class Tag> struct std::hash<ne::handle<Tag>>
```

handle をキーにする std::hash

- `std::size_t operator()( ne::handle<Tag> h ) const noexcept` — ハッシュの値

<a id="ne-core-hash-h"></a>

## `ne/core/hash.h`

変更検出・識別用のハッシュ(FNV-1a など。暗号用途ではない)。

### `ne::fnv1a64`(クラス)

```cpp
class fnv1a64
```

FNV-1a 64bit。変更検出や識別用(暗号用途ではない)

- `static constexpr u64 offset_basis = 0xcbf29ce484222325ull` — FNV-1a 64bit の初期値
- `static constexpr u64 prime = 0x100000001b3ull` — FNV-1a 64bit の素数
- `constexpr fnv1a64& update( std::span<const std::byte> data ) noexcept` — バイト列を足す
- `constexpr fnv1a64& update( std::string_view text ) noexcept` — 文字列を足す
- `constexpr fnv1a64& update( u64 raw ) noexcept` — 64bit の値を足す
- `constexpr u64 value() const noexcept` — 今のハッシュの値

### 関数・定数・型の別名・マクロ

- `inline u64 hash_bytes( std::span<const std::byte> data ) noexcept` — 大きなデータの中身のハッシュ(8 バイトずつ混ぜる。FNV-1a より速い。変更検出用)

<a id="ne-core-image-h"></a>

## `ne/core/image.h`

CPU の画像(RGBA)と、大きさの変更・mip・色の空間の変換。アセットの変換(ne_cook)とツール(アイコン)が使う。

- rgba8: 8bit の RGBA。色が sRGB か線形かは使う側が決める(encoding)。不透明度は掛けていない
- rgba32f: 浮動小数の RGBA。補間と平均はこちらでする(色は線形、不透明度を掛けてから。color_* の関数がそうする)
- resize: 分けて横と縦にかけるテントのフィルター。広げるときは双線形と同じ、縮めるときは幅を倍率に合わせて広げる(双線形のまま大きく縮めると、間の画素を飛ばしてちらつく)

### `ne::image::rgba8`(構造体)

```cpp
struct rgba8
```

8bit の RGBA の画像

- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `std::vector<u8> pixels` — 画素の値(width × height × 4。上の行から順に RGBA)
- `bool empty() const noexcept` — 画素が無い
- `u8* at( u32 x, u32 y ) noexcept` — 画素 (x, y) の先頭(4 バイト)
- `const u8* at( u32 x, u32 y ) const noexcept` — 画素 (x, y) の先頭(4 バイト)

### `ne::image::rgba32f`(構造体)

```cpp
struct rgba32f
```

浮動小数の RGBA の画像

- `u32 width = 0` — 幅(ピクセル)
- `u32 height = 0` — 高さ(ピクセル)
- `std::vector<float> pixels` — 画素の値(width × height × 4。上の行から順に RGBA)
- `bool empty() const noexcept` — 画素が無い
- `float* at( u32 x, u32 y ) noexcept` — 画素 (x, y) の先頭(4 つの float)
- `const float* at( u32 x, u32 y ) const noexcept` — 画素 (x, y) の先頭(4 つの float)

### `ne::image::encoding`(列挙)

```cpp
enum class encoding
```

8bit の RGB の値の意味(不透明度はいつも線形)

- `srgb` — 色(sRGB の伝達関数。浮動小数では線形にする)
- `linear` — データ(粗さ・金属・法線など。そのまま 0〜1)

### 関数・定数・型の別名・マクロ

- `float srgb_to_linear( float value ) noexcept` — sRGB の値(0〜1)を線形にする
- `float linear_to_srgb( float value ) noexcept` — 線形の値を sRGB の値にする(0〜1 に収める)
- `rgba32f to_float( const rgba8& pixels, encoding rgb )` — 8bit の画像を浮動小数にする(rgb が sRGB なら線形にする)
- `rgba8 to_rgba8( const rgba32f& pixels, encoding rgb )` — 浮動小数の画像を 8bit の画像にする(0〜1 に収めて丸める。rgb は RGB の値の意味)
- `void premultiply( rgba32f& pixels ) noexcept` — RGB に不透明度を掛ける
- `void unpremultiply( rgba32f& pixels ) noexcept` — RGB を不透明度で割り、掛ける前の色に戻す(不透明度が 0 の画素の色は 0)
- `rgba32f resize( const rgba32f& pixels, u32 width, u32 height )` — 大きさを変える(4 つの値を別々に補間する。色なら先に premultiply する)。どちらかが 0 なら空
- `rgba32f half_size( const rgba32f& pixels )` — 次の mip(幅と高さを半分、1 より小さくしない。2×2 の平均。奇数の辺は端を繰り返す)
- `rgba8 pad_to_square( const rgba8& pixels )` — 透明の余白を足して正方形にする(絵は真ん中)
- `rgba8 color_resize( const rgba8& pixels, u32 width, u32 height )` — 色の画像(sRGB、不透明度あり)の大きさを変える。線形の空間で、不透明度を掛けて補間する
- `std::vector<rgba8> color_mips( const rgba8& pixels )` — 色の画像の mip を 1x1 まで作る(先頭は image そのもの)。同じく線形の空間で、不透明度を掛けて平均する

<a id="ne-core-key_value-h"></a>

## `ne/core/key_value.h`

「キー = 値」の行の並びを読む(.nmeta・.nmat・.ntxt・設定・プロジェクトのファイル)。

```cpp
for( const key_value::line& l : key_value::lines( text ) )
{
    if( !l.has_equal ) { /* '=' の無い行(エラーにするか飛ばすかは読む側) */ continue; }
    if( l.key == "guid" ) { ... l.value ... }
}
```

- 行は LF で分ける(CRLF の CR は空白)。先頭の BOM は飛ばす
- 空の行と、# から始まる行(コメント)は渡さない
- key と value は最初の '=' の前と後(前後のスペース・タブ・CR を除く)。値の中の '=' はそのまま

### `ne::key_value::line`(構造体)

```cpp
struct line
```

「キー = 値」の 1 行

- `u32 number = 0` — 行の番号(1 から)
- `std::string_view text` — 行の中身(前後の空白を除いたもの)
- `std::string_view key` — キー('=' の前。'=' が無ければ空)
- `std::string_view value` — 値('=' の後。'=' が無ければ空)
- `bool has_equal = false` — '=' がある

### `ne::key_value::lines`(クラス)

```cpp
class lines
```

テキストの「キー = 値」の行を順に読む範囲(空行と # のコメントは飛ばす)

- `explicit lines( std::string_view text ) noexcept` — テキストを受け取って作る(コピーしない)

#### `iterator`(クラス)

```cpp
class iterator
```

行の反復子

- `using value_type = line` — 行
- `using difference_type = std::ptrdiff_t` — 差の型
- `iterator() noexcept = default` — 終わりの反復子を作る
- `explicit iterator( std::string_view rest ) noexcept` — 残りのテキストから作る
- `const line& operator*() const noexcept` — 今の行
- `const line* operator->() const noexcept` — 今の行
- `iterator& operator++() noexcept` — 次の行へ
- `iterator operator++( int ) noexcept` — 次の行へ(前の値を返す)

- `iterator begin() const noexcept` — 最初の行
- `std::default_sentinel_t end() const noexcept` — 終わり

<a id="ne-core-language-h"></a>

## `ne/core/language.h`

言語のタグ(BCP 47。"ja-JP"、"zh-Hant-TW" など)。言語ごとに違うもの(フォントの並び、テキスト)を引くときに使う。

### 関数・定数・型の別名・マクロ

- `std::vector<std::string> language_fallbacks( std::string_view tag )` — tag を詳しいものから順に短くした並び(小文字、区切りは -)。"zh_Hant_TW" → { "zh-hant-tw", "zh-hant", "zh" }。空なら空

<a id="ne-core-language_catalog-h"></a>

## `ne/core/language_catalog.h`

ne が扱う言語とフォントの表(cmake/ne_languages.cmake から生成。言語やフォントを足すのはそちら)。

- フォント: Noto Sans の系統。先頭は Noto Sans(ラテン・ギリシャ・キリル。いつも入れる)。CJK は漢字の字形が地域で違うので言語ごと。エディタ(editor::ui_fonts)は全部を、ゲームのプロジェクト(ne_project)は対応する言語に要るものだけを持つ。
- 言語: ゲームが対応できる言語と、その字を出すのに要るフォント。

どこでも使える(OS・GPU によらない)。

### `ne::catalog_font`(構造体)

```cpp
struct catalog_font
```

言語とフォントの表のフォント 1 つ

- `std::string_view key` — 言語の表から引く名前("latin"、"ja"、"sc" …)
- `std::string_view name` — 見せる名前("Noto Sans JP")
- `std::string_view file` — 置くファイルの名前("NotoSansJP.ttf"。ライセンスは license_file_name())
- `u64 bytes = 0` — フォントのファイルの大きさ(バイト)
- `std::span<const std::string_view> languages` — 先に使う言語(BCP 47。font_library::add() に渡す。空ならどの言語でも)

### `ne::catalog_language`(構造体)

```cpp
struct catalog_language
```

言語とフォントの表の言語 1 つ(タグと使うフォントの並び)

- `std::string_view tag` — 言語のタグ(BCP 47。"ja"、"zh-Hans")
- `std::string_view native_name` — その言語での名前("日本語"、"简体中文")
- `std::string_view english_name` — 英語での名前("Japanese"。一覧で探すときに使う)
- `std::string_view font` — 字を出すのに要るフォントの key(Noto Sans で足りるなら "latin")

### 関数・定数・型の別名・マクロ

- `std::span<const catalog_font> catalog_fonts() noexcept` — 表のフォントの一覧(先頭は Noto Sans)
- `std::span<const catalog_language> catalog_languages() noexcept` — 表の言語の一覧(表の順)
- `const catalog_font* find_catalog_font( std::string_view key ) noexcept` — キーのフォントを探す(無ければ nullptr)
- `const catalog_language* find_catalog_language( std::string_view tag ) noexcept` — タグの言語を探す(表のタグそのものと比べる。大文字・小文字は区別しない。無ければ nullptr)
- `std::string license_file_name( const catalog_font& font )` — ライセンスのファイルの名前("NotoSansJP.ttf" → "NotoSansJP.OFL.txt")
- `std::vector<const catalog_font*> fonts_for_languages( std::span<const std::string> tags )` — 言語の字を出すのに要るフォント(先頭は Noto Sans。同じフォントは 1 回。表の順)。知らないタグは飛ばす
- `std::string_view default_language( std::string_view os_language ) noexcept` — OS の言語(BCP 47。"ja-JP"、"zh-TW")に合う表の言語。詳しいタグから探し、フォントの言語(zh-TW → 繁體中文)も見る。無ければ "en"
- `bool language_matches( const catalog_language& language, std::string_view query ) noexcept` — 探す: query(空白を除いた文字列)がタグ・その言語での名前・英語の名前のどれかに含まれる(英字は大文字・小文字を区別しない)。空なら true

<a id="ne-core-log-h"></a>

## `ne/core/log.h`

ログ(log_info() など)と、書いたログを受け取る log_subscription。スレッドセーフ。

### `ne::log_level`(列挙)

```cpp
enum class log_level
```

ログの重さ

- `trace` — 詳しい情報(Debug だけ)
- `info` — 情報
- `warning` — 警告
- `error` — エラー

### `ne::log_subscription`(クラス)

```cpp
class log_subscription
```

生きている間、書いたログを受け取る(エディタのコンソール)。listener はどのスレッドからも、ログのロックの中で呼ぶ:コピーして返すだけにする(中でログを書かない・待たない)。作るのと壊すのもスレッドセーフ(壊した後は呼ばない)

- `using listener = std::function<void( log_level, std::string_view )>` — ログを受け取る関数
- `explicit log_subscription( listener fn )` — ログを受け取る関数を登録する

### 関数・定数・型の別名・マクロ

- `void write_log( log_level level, std::string_view message )` — デバッガの出力ウィンドウと標準エラー出力の両方に書き、log_subscription に渡す。スレッドセーフ
- `template <class... Args> void log( log_level level, std::format_string<Args...> format, Args&&... args )` — level のログを書く(std::format の形)
- `template <class... Args> void log_info( std::format_string<Args...> format, Args&&... args )` — 情報のログを書く
- `template <class... Args> void log_warning( std::format_string<Args...> format, Args&&... args )` — 警告のログを書く
- `template <class... Args> void log_error( std::format_string<Args...> format, Args&&... args )` — エラーのログを書く

<a id="ne-core-math-h"></a>

## `ne/core/math.h`

数学の補助関数(GLM)。座標系は右手系・Y 軸が上。深度は reversed-Z(近くが 1、遠くが 0)。

### `ne::math::affine_rows`(構造体)

```cpp
struct affine_rows
```

HLSL の row_major float3x4 に渡すアフィン変換(4x4 の上3行、行ごとに並べた12個の float)

- `float rows[ 3 ][ 4 ]` — 3 行 × 4 列の値

### `ne::math::box`(構造体)

```cpp
struct box
```

軸に沿った箱(最小の角と最大の角)

- `glm::vec3 min = glm::vec3( 0.0f )` — 最小の角
- `glm::vec3 max = glm::vec3( 0.0f )` — 最大の角
- `glm::vec3 center() const noexcept` — 中心
- `float radius() const noexcept` — 外接球の半径
- `glm::vec3 corner( u32 index ) const noexcept` — 8 つの角の index 番目(index の 1・2・4 のビットが立っていれば、x・y・z は max の側)
- `bool overlaps( const box& other ) const noexcept` — 内側が重なる(面が接するだけなら重ならない)
- `box merged( const box& other ) const noexcept` — 両方を囲む箱

### `ne::math::frustum`(構造体)

```cpp
struct frustum
```

視錐台。平面は (法線, d) で、内側が dot( 法線, p ) + d >= 0。法線は正規化済み

- `std::array<glm::vec4, 6> planes` — 視錐台の 6 つの面(左・右・下・上・近・遠の順)

### 関数・定数・型の別名・マクロ

- `inline constexpr float pi = 3.14159265358979323846f` — 円周率
- `inline float damp_factor( float delta_time, float time_constant ) noexcept` — 時定数 time_constant(秒)で目標へ指数的に近づけるとき、delta_time 秒で縮める差の割合(フレームの速さによらず同じ動き)。time_constant <= 0 ならすぐ(1)、delta_time <= 0 なら進まない(0)
- `template <class T> T damp( const T& value, const T& target, float delta_time, float time_constant ) noexcept` — value を target へ近づける(差を damp_factor の割合だけ縮める)
- `inline float damp_log( float value, float target, float delta_time, float time_constant ) noexcept` — 正の値を対数で近づける(拡大率や距離: 大きくするのも小さくするのも同じ速さに見える)
- `inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z )` — 右手系・reversed-Z・遠方無限の透視投影。ビュー空間の z = -near_z で深度 1、無限遠で深度 0 になる(深度テストは GREATER_EQUAL)。
- `inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z, float far_z )` — 右手系・reversed-Z の、遠い面のある透視投影(点光源・スポットライトのシャドウマップ)。ビュー空間の z = -near_z で深度 1、z = -far_z で深度 0
- `inline glm::mat4 crop_matrix( glm::vec2 origin, glm::vec2 size, glm::vec2 viewport )` — 画面の長方形(ピクセル。左上が原点、y は下向き)だけを [-1, 1] に移す行列。射影の前に掛けると、その長方形を描く先いっぱいに描ける(gluPickMatrix の長方形版。1 ピクセルなら picking の行列)
- `inline affine_rows to_affine_rows( const glm::mat4& m )` — 4x4 の行列を、上 3 行の affine_rows にする
- `inline box transform_box( const glm::mat4& m, const box& b ) noexcept` — 箱 b を行列 m で移し、それを囲む軸に沿った箱にする(8 つの角を移して囲む)
- `inline float halton( u32 index, u32 base )` — Halton 列の index 番目(1 から)。base は素数。0〜1 に一様に散らばる(TAA のジッターなど)
- `inline frustum extract_frustum( const glm::mat4& view_projection )` — ビュー射影行列(clip = M * world)から視錐台の平面を取り出す(Gribb-Hartmann)。reversed-Z(近くが 1、遠くが 0)の深度範囲を前提にする。遠方無限の射影では遠平面が退化するので、常に内側になる平面 (0, 0, 0, 1) にする

<a id="ne-core-overloaded-h"></a>

## `ne/core/overloaded.h`

std::visit に渡す、型ごとの関数をまとめたもの。

```cpp
std::visit( ne::overloaded{ []( const box& b ) { … }, []( const sphere& s ) { … } }, shape );
```

### `ne::overloaded`(クラステンプレート)

```cpp
template <class... F> struct overloaded : F...
```

ラムダをまとめ、std::visit で型ごとに呼び分ける関数オブジェクト

### 関数・定数・型の別名・マクロ

- `template <class... F> overloaded( F... ) -> overloaded<F...>` — overloaded の推論ガイド

<a id="ne-core-pool-h"></a>

## `ne/core/pool.h`

世代付きハンドルで要素を管理するプール(pool<Tag, T>)。

### `ne::pool`(クラステンプレート)

```cpp
template <class Tag, class T> class pool
```

世代付きハンドルで要素を管理するプール。スレッドセーフではない

- destroy() したスロットは世代を進めて再利用する
- 世代が handle::max_generation に達したスロットは退役させ、二度と使わない

- `using handle_type = handle<Tag>` — 要素のハンドルの型
- `static constexpr u32 capacity = handle_type::index_mask + 1` — 要素の数の上限
- `template <class... Args> handle_type create( Args&&... args )` — 要素を作り、ハンドルを返す
- `void destroy( handle_type h )` — 要素を壊す(ハンドルは無効になる)
- `bool contains( handle_type h ) const noexcept` — h の要素がある
- `T* get( handle_type h ) noexcept` — h の要素(無ければ nullptr)
- `const T* get( handle_type h ) const noexcept` — h の要素(無ければ nullptr)
- `u32 size() const noexcept` — 要素の数
- `bool empty() const noexcept` — 要素が無い
- `template <class F> void for_each( F&& f )` — 生きている要素をすべて走査する。f( handle_type, T& )
- `void clear()` — すべて destroy() する(世代を進めるので、前のハンドルは無効のまま。退役したスロットは使わない)

<a id="ne-core-reflect-h"></a>

## `ne/core/reflect.h`

型の情報(リフレクション)。値を名前で読み書きするために、型の形(項目、列挙子、要素の型)を実行時に持つ。シーンのファイル(ne/scene/scene_file.h)と、値を見て直すツールが使う。

```cpp
reflect::type_registry types;
types.enumeration<motion_type>( "motion_type", { { "kinematic", motion_type::kinematic }, { "dynamic", motion_type::dynamic } } );
types.structure<rigid_body>( "rigid_body" )
    .field<&rigid_body::motion>( "motion" )
    .field<&rigid_body::mass>( "mass" );
```

扱える型:

```cpp
- 組み込み: bool、整数(8〜64 bit)、float / double、std::string、glm::vec2〜4、glm::quat、guid
- コンテナ: std::optional<T>、std::vector<T>、std::variant<T...>(T はどれも扱える型。初めて使ったときに作る)
- アセットの参照(asset::asset<T>。GUID で読み書きする。読むときの関数は asset_loader<T>() で登録する)。reflect は asset の型を
  名指ししない(core は asset より下のレイヤー): 参照の形(asset_reference)で見分ける
- 構造体と列挙型(先に structure() / enumeration() で登録する)
- エンティティ(entity_type<E>() で登録する。ne_core は EnTT を知らないので、32 bit の列挙型として扱う)
```

名前と項目の名前は文字列リテラルを渡す(登録した型が持ち続ける)。登録はゲームスレッドで起動のときに行う。登録が終わった後は、どのスレッドから読んでもよい。

### `ne::reflect::kind`(列挙)

```cpp
enum class kind : u8
```

値の型の種類

- `boolean` — 真偽値
- `signed_integer` — 符号付き整数
- `unsigned_integer` — 符号なし整数
- `floating` — 浮動小数(float / double)
- `string` — 文字列(std::string)
- `vector` — glm::vec2〜4(components が要素の数)
- `quaternion` — クォータニオン(glm::quat)
- `guid` — GUID
- `enumeration` — 列挙型
- `structure` — 構造体
- `optional` — std::optional(element が中身の型)
- `array` — 配列(std::vector。element が要素の型)
- `variant` — alternatives が選択肢の型(並びは std::variant の順)
- `entity` — エンティティ(entt::entity など、32bit の列挙型)
- `asset` — アセットの参照(asset_reference。asset::asset<T>)

### `ne::reflect::field_info`(構造体)

```cpp
struct field_info
```

構造体の項目

- `std::string_view name` — 項目の名前
- `const type_info* type = nullptr` — 項目の型
- `void* ( *address )( void* object ) = nullptr` — object の中の、この項目の場所
- `std::string_view editor` — エディタ向け(struct_builder::editor() / edited()) インスペクタのウィジェットの名前(空なら型のウィジェット)
- `void ( *edited )( void* object ) = nullptr` — インスペクタで人がこの項目を直した後に、所有者に呼ぶ
- `void* in( void* object ) const` — 構造体の中の項目の位置
- `const void* in( const void* object ) const` — 構造体の中の項目の位置

### `ne::reflect::enumerator`(構造体)

```cpp
struct enumerator
```

列挙子 1 つ

- `std::string_view name` — 列挙子の名前
- `i64 value = 0` — 列挙子の値

### `ne::reflect::type_info`(構造体)

```cpp
struct type_info
```

型の形と、型を消した操作。kind で使うものが決まる(ほかは空)

- `std::string name` — 型の名前
- `reflect::kind kind = kind::structure` — 型の種類
- `u32 size = 0` — 型の大きさ(sizeof。バイト)
- `u32 components = 0` — kind::vector のときの成分の数
- `std::vector<field_info> fields` — kind::structure のときの項目
- `std::vector<enumerator> enumerators` — kind::enumeration のときの列挙子
- `const type_info* element = nullptr` — kind::optional のときは中身の型、kind::array のときは要素の型
- `std::vector<const type_info*> alternatives` — kind::variant のときの選択肢の型
- `u32 null_entity = 0` — kind::entity のときの、何も指していないことを表す値
- `bool signed_values = false` — kind::enumeration のとき、元の整数の型に符号がある
- `bool ( *has_value )( const void* ) = nullptr` — optional のとき: 値がある
- `void* ( *emplace_value )( void* ) = nullptr` — optional のとき: 既定の値を入れて、中身の場所を返す
- `void ( *reset_value )( void* ) = nullptr` — optional のとき: 値を空にする
- `const void* ( *value_of )( const void* ) = nullptr` — optional のとき: 中身の場所(無ければ nullptr)
- `std::size_t ( *array_size )( const void* ) = nullptr` — array のとき: 要素の数
- `void ( *array_resize )( void*, std::size_t ) = nullptr` — array のとき: 配列の長さを変える
- `void* ( *array_at )( void*, std::size_t ) = nullptr` — array のとき: 要素の場所
- `void ( *array_insert )( void*, std::size_t ) = nullptr` — array のとき: index の前に既定の値を入れる(index == size なら最後)
- `void ( *array_erase )( void*, std::size_t ) = nullptr` — array のとき: 要素を消す
- `void ( *array_swap )( void*, std::size_t, std::size_t ) = nullptr` — array のとき: 2 つの要素を入れ替える
- `void ( *array_duplicate )( void*, std::size_t ) = nullptr` — array のとき: index のコピーを直後に入れる(コピーできない要素なら nullptr)
- `std::size_t ( *variant_index )( const void* ) = nullptr` — variant のとき: 今の選択肢の番号
- `void* ( *variant_emplace )( void*, std::size_t ) = nullptr` — variant のとき: index の選択肢を既定の値で入れて、その場所を返す
- `const void* ( *variant_value )( const void* ) = nullptr` — variant のとき: 今の選択肢の値の場所
- `guid ( *asset_id )( const void* ) = nullptr` — asset のとき: 参照しているアセットの GUID
- `bool ( *asset_ready )( const void* ) = nullptr` — asset のとき: 読み終わった
- `bool ( *asset_failed )( const void* ) = nullptr` — asset のとき: 読めなかった(空の参照も)。ready でも failed でもなければ読み込み中
- `void ( *asset_reset )( void* ) = nullptr` — asset のとき: アセット参照を空にする
- `std::function<void( void*, const guid& )> asset_load` — asset_loader<T>() で登録する(無ければ読めない)
- `std::string_view asset_type` — asset_loader<T>() で、T::asset_type があれば(asset_entry::type と比べる)
- `const field_info* find_field( std::string_view field_name ) const noexcept` — 名前の項目を探す(無ければ nullptr)
- `const enumerator* find_enumerator( std::string_view enumerator_name ) const noexcept` — 名前の列挙子を探す(無ければ nullptr)
- `const enumerator* find_enumerator( i64 value ) const noexcept` — 値の列挙子を探す(無ければ nullptr)
- `std::size_t find_alternative( std::string_view alternative_name ) const noexcept` — 名前の選択肢の番号(無ければ alternatives.size())

### `ne::reflect::struct_builder`(クラステンプレート)

```cpp
template <class T> class struct_builder
```

構造体の項目を並べる(type_registry::structure() が返す)

- `struct_builder( type_registry& types, type_info& entry ) noexcept` — 登録先と型の情報を受け取って作る(type_registry::structure() が使う)
- `template <auto Member> struct_builder& field( std::string_view name )` — Member は &T::項目。項目の型は扱える型であること
- `struct_builder& editor( std::string_view name )` — 直前の項目を、インスペクタで名前のウィジェットで見せる(型のウィジェットでは足りないもの)
- `template <void ( *Fn )( T& )> struct_builder& edited()` — 直前の項目をインスペクタで人が直したら、同じ操作の中で所有者に Fn を呼ぶ(例: メッシュを替えたらマテリアルの差し替えを外す)
- `const type_info& info() const noexcept` — 並べている型の情報

### `ne::reflect::type_registry`(クラス)

```cpp
class type_registry : non_copyable
```

型の情報の表

- `type_registry()` — 組み込みの型を登録して作る
- `template <class T> const type_info& of()` — T の型の情報。組み込みの型とコンテナは初めてのときに作る。構造体・列挙型・エンティティは登録されていなければアサート
- `template <class T> const type_info* find() const noexcept` — 登録済みの型だけを探す(作らない)
- `const type_info* find( std::string_view name ) const noexcept` — 名前で探す(構造体、列挙型、組み込みの型の名前)
- `template <class T> struct_builder<T> structure( std::string_view name )` — 構造体の型を登録し、項目を並べる struct_builder を返す
- `template <class E> void enumeration( std::string_view name, std::initializer_list<std::pair<std::string_view, E>> values )` — 列挙型の型を登録する(名前と値の組)
- `template <class E> void enumeration( std::string_view name, std::span<const std::pair<std::string_view, E>> values )` — 値の名前は登録の後も生きていること(文字列の定数など)
- `template <class E> void entity_type( std::string_view name, E null )` — エンティティを表す 32 bit の列挙型(entt::entity)。null は指していない値
- `template <class T, class Load> void asset_loader( Load load )` — アセットの参照(asset::asset<T>)を GUID から読む関数(シーンを読むときに使う)。T は参照先の型、load は参照を返す。同じ T に登録し直すと置き換える

### 関数・定数・型の別名・マクロ

- `bool read_bool( const void* value ) noexcept` — --- 数の読み書き(bool、整数、浮動小数点、列挙型、エンティティ。size で幅を決める) ---
- `void write_bool( void* value, bool b ) noexcept` — 真偽値を書く
- `i64 read_signed( const type_info& type, const void* value ) noexcept` — 符号付き整数を読む(幅は型による)
- `void write_signed( const type_info& type, void* value, i64 v ) noexcept` — 符号付き整数を書く
- `u64 read_unsigned( const type_info& type, const void* value ) noexcept` — 符号なし整数を読む
- `void write_unsigned( const type_info& type, void* value, u64 v ) noexcept` — 符号なし整数を書く
- `double read_floating( const type_info& type, const void* value ) noexcept` — 浮動小数を読む
- `void write_floating( const type_info& type, void* value, double v ) noexcept` — 浮動小数を書く
- `bool fits( const type_info& type, i64 v ) noexcept` — 整数の型(signed_integer / unsigned_integer)に v が入るか
- `bool fits( const type_info& type, u64 v ) noexcept` — v が型の範囲に入る
- `i64 read_enum( const type_info& type, const void* value ) noexcept` — enumeration は enumerators の値で読み書きする(幅と符号は元の型の通り)
- `void write_enum( const type_info& type, void* value, i64 v ) noexcept` — 列挙型の値を書く
- `u32 read_entity( const void* value ) noexcept` — エンティティの番号を読む
- `void write_entity( void* value, u32 v ) noexcept` — エンティティの番号を書く
- `template <auto Member> struct_builder<T>& struct_builder<T>::field( std::string_view name )` — メンバーを項目として足す
- `template <class T> type_info& type_registry::describe()` — T の型の情報(初めてなら作る)
- `template <class T> type_info& type_registry::describe_scalar()` — 組み込みの型(bool、整数、浮動小数点、string、vec、quat、guid)
- `template <class T> type_info& type_registry::describe_optional()` — std::optional<T> の型の情報
- `template <class T> type_info& type_registry::describe_array()` — std::vector<T> の型の情報
- `template <class T> type_info& type_registry::describe_variant()` — std::variant の型の情報
- `template <class T> type_info& type_registry::describe_asset()` — アセット参照の型の情報

<a id="ne-core-result-h"></a>

## `ne/core/result.h`

成功の値か失敗(error)のどちらかを持つ result<T>(std::expected の代わり)。

### `ne::error`(構造体)

```cpp
struct error
```

失敗の内容。code には HRESULT などの元のエラーコードを入れる

- `std::string message` — 失敗の内容(日本語。そのまま人に見せられる文)
- `i32 code = 0` — 元のエラーコード(OS の HRESULT など。無ければ 0)

### `ne::result`(クラステンプレート)

```cpp
template <class T> class [[nodiscard]] result
```

成功時の値か、失敗時の error のどちらか一方を持つ(C++23 の std::expected に相当。C++20 なので自前)。

- T は参照・配列・const / volatile 付き・ne::error 自体でないオブジェクトの型(値の無い成功は result<void>)
- value() / operator* / operator-> は成功のときだけ、error() は失敗のときだけ呼ぶ。逆に呼ぶのは使い方の誤りで、ビルドの種類によらず、ログに出して止める(value() のときは失敗の内容も出す)
- value_or( 既定の値 ): 失敗なら既定の値

- `result( T success )` — 成功の値で作る
- `result( ne::error failure )` — 失敗で作る
- `template <class U> requires( std::is_convertible_v<U &&, T> && !std::is_same_v<std::remove_cvref_t<U>, T> && !std::is_same_v<std::remove_cvref_t<U>, ne::error> ) result( U&& success ) : m_state( std::in_place_index<0>, std::forward<U>( success ) )` — T に変換できる値(例: std::unique_ptr<derived> → result<std::unique_ptr<base>>)
- `bool has_value() const noexcept` — 成功している
- `explicit operator bool() const noexcept` — 成功している
- `T& value() &` — 成功の値
- `const T& value() const&` — 成功の値
- `T&& value() &&` — 成功の値(ムーブ)
- `template <class U> T value_or( U&& fallback ) const&` — 成功の値か、失敗なら fallback
- `template <class U> T value_or( U&& fallback ) &&` — 成功の値か、失敗なら fallback(ムーブ)
- `T* operator->()` — 成功の値のメンバー
- `const T* operator->() const` — 成功の値のメンバー
- `T& operator*() &` — 成功の値
- `const T& operator*() const&` — 成功の値
- `const ne::error& error() const` — 失敗の内容

### `ne::result`(クラス)

```cpp
template <> class [[nodiscard]] result<void>
```

値の無い result(成功か失敗だけ)

- `result() = default` — 成功で作る
- `result( ne::error failure )` — 失敗で作る
- `bool has_value() const noexcept` — 成功している
- `explicit operator bool() const noexcept` — 成功している
- `const ne::error& error() const` — 失敗の内容

### 関数・定数・型の別名・マクロ

- `inline ne::error make_error( std::string message, i32 code = 0 )` — error を作る

<a id="ne-core-string_map-h"></a>

## `ne/core/string_map.h`

文字列をキーにする表(std::string を持ち、std::string_view でも引ける。作り直さずに探せる)。エディタのインデックス(アセットの一覧の行、ローカライズのキー、使われ方の数)と、レンダーグラフのフレームをまたぐリソースの表が使う。

```cpp
string_map<std::size_t> index;
index.find( std::string_view( "screen.title" ) );
```

### `ne::string_hash`(構造体)

```cpp
struct string_hash
```

std::string と std::string_view のどちらでも引けるハッシュ

- `using is_transparent = void` — 透過的な比較にするマーク
- `std::size_t operator()( std::string_view s ) const noexcept` — ハッシュの値

### 関数・定数・型の別名・マクロ

- `template<typename T> using string_map = std::unordered_map<std::string, T, string_hash, std::equal_to<>>` — 文字列をキーにする表(std::string_view でも引ける)

<a id="ne-core-types-h"></a>

## `ne/core/types.h`

基本の型の別名(u8・u32・i64 など)と、コピーもムーブもできない基底クラス non_copyable。

### `ne::non_copyable`(クラス)

```cpp
class non_copyable
```

コピーもムーブも禁止する基底クラス

### 関数・定数・型の別名・マクロ

- `using u8 = std::uint8_t` — 符号なし 8bit 整数
- `using u16 = std::uint16_t` — 符号なし 16bit 整数
- `using u32 = std::uint32_t` — 符号なし 32bit 整数
- `using u64 = std::uint64_t` — 符号なし 64bit 整数
- `using i8 = std::int8_t` — 符号付き 8bit 整数
- `using i16 = std::int16_t` — 符号付き 16bit 整数
- `using i32 = std::int32_t` — 符号付き 32bit 整数
- `using i64 = std::int64_t` — 符号付き 64bit 整数
- `inline constexpr bool is_debug_build = true` — Debug のビルド(NE_DEBUG)

<a id="ne-core-utf8-h"></a>

## `ne/core/utf8.h`

UTF-8 の変換。ne の文字列は UTF-8(std::string)。OS の API に渡すときだけ wide にする。

- utf8_to_utf16 / utf16_to_utf8: UTF-8 と UTF-16
- utf8_to_wide / wide_to_utf8: UTF-8 と wchar_t の文字列(Windows では UTF-16、それ以外では UTF-32)
- path_to_utf8 / path_to_generic_utf8 / utf8_to_path: std::filesystem::path と UTF-8。path の std::string での出し入れ(string()・path(std::string))は Windows では ANSI になるので、使わずにこちらを使う

正しくない並びは U+FFFD にする。UTF-8 では、Unicode の勧める置き換え方(正しく始まった並びの、壊れたところまでで 1 つ)。どの OS でも同じ実装なので、結果も同じ。

### 関数・定数・型の別名・マクロ

- `std::u16string utf8_to_utf16( std::string_view utf8 )` — UTF-8 を UTF-16 にする
- `std::string utf16_to_utf8( std::u16string_view utf16 )` — UTF-16 を UTF-8 にする
- `std::wstring utf8_to_wide( std::string_view utf8 )` — UTF-8 を wchar_t の文字列にする(Windows の API 用)
- `std::string wide_to_utf8( std::wstring_view wide )` — wchar_t の文字列を UTF-8 にする
- `std::string path_to_utf8( const std::filesystem::path& path )` — path を UTF-8 の文字列にする(区切りは OS のもの。Windows では \)
- `std::string path_to_generic_utf8( const std::filesystem::path& path )` — path を UTF-8 の文字列にする(区切りは /)
- `std::filesystem::path utf8_to_path( std::string_view utf8 )` — UTF-8 の文字列を path にする
