# rhi — GPU(Direct3D 12)

GPU の薄い抽象(Render Hardware Interface)。実装は Direct3D 12 だけで、D3D12 の型は外に出さない。

- **デバイス**: `rhi::device` がリソースとパイプラインを作り、フレームを始めて提出する(`device.h`)。GPU は CPU より最大 2 フレーム遅れて追いかけ、リソースの破棄はそのフレームが終わるまで待つ。
- **ハンドル**: テクスチャ・バッファ・パイプラインは `rhi::texture_handle` などのハンドルで指す(`types.h`)。所有者を決めるときは `unique_handle`(`unique_handle.h`)を使う。
- **記録**: `command_context` で、バリア・レンダーパス・描画・ディスパッチ・コピーを記録する(`command_context.h`)。普段はレンダーグラフ(`render::render_graph`)がバリアとレンダーパスを入れるので、直接書くのは機能の中の記録だけ。
- **スワップチェーン**: ウィンドウ 1 つ分で、HDR10 の出力と画面の情報も扱う(`swap_chain.h`)。
- **スレッド**: rhi は描画スレッドだけが使う(作成と破棄は、どのスレッドからでもよい)。

## ヘッダー

- [`ne/rhi/agility_sdk.h`](#ne-rhi-agility_sdk-h) — DirectX Agility SDK を有効にするエクスポート
- [`ne/rhi/command_context.h`](#ne-rhi-command_context-h) — コマンドの記録
- [`ne/rhi/device.h`](#ne-rhi-device-h) — GPU デバイス(D3D12)
- [`ne/rhi/swap_chain.h`](#ne-rhi-swap_chain-h) — スワップチェーンとモニターの情報
- [`ne/rhi/types.h`](#ne-rhi-types-h) — rhi の共通の型
- [`ne/rhi/unique_handle.h`](#ne-rhi-unique_handle-h) — rhi のハンドルの所有者

<a id="ne-rhi-agility_sdk-h"></a>

## `ne/rhi/agility_sdk.h`

DirectX Agility SDK を有効にするためのエクスポート。

D3D12 ランタイムは「実行ファイル」がエクスポートするこの2つの値を見て、実行ファイルの隣の D3D12/ フォルダにある D3D12Core.dll を読み込む。静的ライブラリの中に置くとリンク時に捨てられることがあるため、実行ファイルのソース(main.cpp など)のグローバルスコープで1回だけ書く。

```cpp
NE_AGILITY_SDK_EXPORTS()
```

D3D12/ への DLL の配置は、CMake の ne_deploy_runtime() が行う。

### 関数・定数・型の別名・マクロ

- `NE_AGILITY_SDK_EXPORTS()` — DirectX Agility SDK を有効にする 2 つのエクスポート(実行ファイルの .cpp に 1 回だけ書く)

<a id="ne-rhi-command_context-h"></a>

## `ne/rhi/command_context.h`

コマンドの記録(command_context): バリア、レンダーパス、描く・ディスパッチ・コピーの命令。

### `ne::rhi::resource_ref`(クラス)

```cpp
class resource_ref
```

コマンドが対象にするリソース1つ: バッファ・テクスチャ・スワップチェーンの今のバックバッファのどれか(か、空)

- `resource_ref() noexcept = default` — 空の参照を作る(何も指さない)
- `resource_ref( buffer_handle handle ) noexcept` — バッファを指す
- `resource_ref( texture_handle handle ) noexcept` — テクスチャを指す
- `static resource_ref back_buffer( swap_chain& target ) noexcept` — スワップチェーンの今のバックバッファを指す
- `buffer_handle buffer() const noexcept` — その種類でなければ空(無効なハンドル / nullptr)
- `texture_handle texture() const noexcept` — 指しているテクスチャ(テクスチャでなければ無効)
- `swap_chain* back_buffer_of() const noexcept` — バックバッファのスワップチェーン(バックバッファでなければ nullptr)
- `explicit operator bool() const noexcept` — 空か、無効なハンドルなら false
- `template <class Fn> decltype( auto ) visit( Fn&& fn ) const` — 種類ごとに fn を呼ぶ(fn( buffer_handle ) / fn( texture_handle ) / fn( swap_chain* ) / fn( std::monostate ))

### `ne::rhi::color_attachment`(構造体)

```cpp
struct color_attachment
```

レンダーパスの色のターゲット。target はテクスチャか resource_ref::back_buffer()

- `resource_ref target` — 描く先
- `load_op load = load_op::clear` — 始めるときの中身の扱い(消す・残す・捨てる)
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — 消す色
- `bool raw_view = false` — true なら、sRGB の形式でも sRGB の変換をしないビュー(格納形式そのまま)で書く。バックバッファだけで使える(sRGB の値のまま混ぜる UI など)。パイプラインの形式は rhi::without_srgb() にする

### `ne::rhi::depth_attachment`(構造体)

```cpp
struct depth_attachment
```

レンダーパスの深度のターゲット

- `texture_handle texture` — 深度のテクスチャ(無効なら深度を使わない)
- `load_op load = load_op::clear` — 始めるときの中身の扱い
- `float clear_depth = 0.0f` — 深度を消す値(reversed-Z なので、遠くを表す 0 にするのが普通)
- `bool read_only = false` — 読むだけ(depth_read の状態で使う)
- `u32 array_slice = 0` — テクスチャ配列の何番目に描くか(クリアもそのスライスだけ)

### `ne::rhi::viewport`(構造体)

```cpp
struct viewport
```

描く範囲(ピクセル。左上が原点)

- `u32 x = 0` — 描く範囲の左上の x(ピクセル)
- `u32 y = 0` — 描く範囲の左上の y(ピクセル)
- `u32 width = 0` — 描く範囲の幅(ピクセル)
- `u32 height = 0` — 描く範囲の高さ(ピクセル)

### `ne::rhi::render_pass_desc`(構造体)

```cpp
struct render_pass_desc
```

ターゲットはあらかじめ render_target / depth_write(read_only なら depth_read)の状態にしておく

- `std::span<const color_attachment> colors` — 色のターゲット(最大 max_color_attachments 個。SV_Target0 から順)
- `depth_attachment depth` — 深度のターゲット

### `ne::rhi::unordered_access_view`(構造体)

```cpp
struct unordered_access_view
```

UAV テーブルの1つ分: バッファか、テクスチャの mip 1 つ。空なら null ディスクリプタ

- `static unordered_access_view of( buffer_handle buffer ) noexcept` — バッファの UAV
- `static unordered_access_view of( texture_handle texture, u32 level = 0 ) noexcept` — テクスチャの mip level の UAV
- `resource_ref resource` — UAV にするリソース(バッファかテクスチャ)
- `u32 mip = 0` — テクスチャのとき、UAV にする mip の番号

### `ne::rhi::resource_barrier`(構造体)

```cpp
struct resource_barrier
```

バリア1つ。作るのは transition() / uav() / aliasing() で

#### `type`(列挙)

```cpp
enum class type : u8
```

バリアの種類

- `transition` — 状態を before から after へ変える
- `uav` — 同じ UAV への書き込みどうしの順序を保つ
- `aliasing` — 同じメモリに置いた別のリソースから、このリソースへ使い替える

- `static resource_barrier transition( resource_ref target, resource_state from, resource_state to ) noexcept` — 状態を from から to に変えるバリア
- `static resource_barrier uav( resource_ref target ) noexcept` — UAV への書き込みの終わりを待つバリア
- `static resource_barrier aliasing( resource_ref target ) noexcept` — 同じメモリに重ねたリソースを切り替えるバリア
- `resource_ref resource` — 対象のリソース
- `type kind = type::transition` — 種類
- `resource_state before = resource_state::common` — transition のときの、変える前の状態
- `resource_state after = resource_state::common` — 変えた後の状態

### `ne::rhi::command_context`(クラス)

```cpp
class command_context final : non_copyable
```

コマンド記録(graphics キュー)。device::begin_frame() から受け取る。

ルート引数(定数、CBV、UAV テーブル)は、最後に set_pipeline() したパイプラインの種類(グラフィックス / コンピュート)の側に設定される。先にパイプラインを設定すること。

全シェーダー共通のルートシグネチャ:

```cpp
b0 space0 : ルート定数(最大 max_root_constants 個の 32bit 値)
b1 space0 : ルート CBV
b2 space0 : ルート CBV(ビューごとの共通の定数。set_view_constants())
t0 space1 : 境界なしの SRV テーブル(バインドレス、ByteAddressBuffer)
t0 space2 : 境界なしの SRV テーブル(バインドレス、Texture2D)
t0 space3 : 境界なしの SRV テーブル(バインドレス、Texture2DArray)
t0 space4 : 境界なしの SRV テーブル(バインドレス、TextureCube)
u0 space0 : UAV テーブル(uav_table_size 個)
s0〜s3    : 静的サンプラー(線形・繰り返し、線形・端、点・繰り返し、点・端)
s4        : 比較サンプラー(線形、端、GREATER_EQUAL。reversed-Z のシャドウマップ用)
s5        : 異方性 16、繰り返し(マテリアルのテクスチャ用)
```

- `static constexpr u32 max_root_constants = 16` — ルート定数の数の上限(32bit 単位)
- `static constexpr u32 uav_table_size = 16` — UAV テーブルの大きさ
- `static constexpr u32 max_color_attachments = 8` — 色のターゲットの数の上限

#### `impl`(構造体)

```cpp
struct impl
```

実装(engine/src/rhi の中だけ)

- `void begin_render_pass( const render_pass_desc& desc )` — レンダーパスを始める(ターゲットの設定、load_op の処理、ビューポートとシザーを全体に設定)。バリアは入れない(レンダーグラフが入れる)
- `void end_render_pass()` — レンダーパスを終える
- `void set_viewport( const viewport& area )` — レンダーパスの中で、描く範囲(ビューポートとシザー)を変える。次の begin_render_pass() で全体に戻る
- `void set_pipeline( pipeline_handle pipeline )` — パイプラインを置く(グラフィックスでもコンピュートでもよい。ルートの引数はこの後に置く)
- `void set_constants( std::span<const u32> values, u32 offset = 0 )` — ルート定数を置く
- `template <class T> void set_constants( const T& value, u32 offset = 0 )` — 構造体をルート定数として置く
- `void set_constant_buffer( std::span<const std::byte> data )` — b1 のルート CBV に、このフレーム用の領域へコピーした定数を設定する(256 バイト境界に揃える)
- `template <class T> void set_constant_buffer( const T& value )` — 構造体をこのフレームの一時領域にコピーし、定数バッファとして置く
- `void set_view_constants( frame_constants constants )` — b2 のルート CBV に、ビューごとの共通の定数(shader::view_constants。device::upload_constants() でコピーしたもの)を置く。描画とコンピュートの両方の側に置き(compute キューのリストはコンピュートの側だけ)、set_pipeline() をまたいで残り、device::submit() で開き直したリストにも置き直す。次の set_view_constants() か、フレームの終わりまで有効
- `void set_index_buffer( buffer_handle buffer )` — インデックスバッファを置く(インデックスは 32bit)
- `void set_unordered_access( std::span<const buffer_handle> buffers )` — u0〜 の UAV テーブルに、unordered_access のバッファ(RWByteAddressBuffer)やテクスチャ(RWTexture2D)を並べる。残りの番号は null ディスクリプタで埋める(このフレームのリング領域にコピーする)
- `void set_unordered_access( std::span<const unordered_access_view> views )` — UAV テーブルを置く
- `void barriers( std::span<const resource_barrier> list )` — 状態遷移をまとめて発行する(レンダーグラフが使う)
- `void barrier( buffer_handle buffer, resource_state before, resource_state after )` — バッファの状態を 1 つ変えるバリアを置く
- `void uav_barrier( buffer_handle buffer )` — 同じ UAV のバッファへの書き込みどうしの順序を保つバリアを置く
- `void uav_barrier( acceleration_structure_handle structure )` — 加速構造を作り終えてから読む(引く・TLAS に入れる)までの順序を保証する
- `void build_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 )` — 加速構造を作る(レンダーパスの外。graphics キューか compute キュー)。dst は desc / インスタンスの数で問い合わせた大きさ以上、scratch は unordered_access の状態のバッファ(scratch_offset から大きさ分。acceleration_structure_alignment に揃える)。BLAS の頂点・インデックスと、TLAS のインスタンスの並び(raytracing_instance)は shader_resource の状態
- `void update_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 )` — 作った BLAS を、同じ三角形の組の数と頂点・インデックスの数のまま新しい頂点に合わせ直す(refit。その場で)。dst は allow_update を付けて作ったもの、desc.flags も同じ、scratch は update_scratch の大きさ
- `void build_tlas( acceleration_structure_handle dst, buffer_handle instances, u64 instance_offset, u32 instance_count, buffer_handle scratch, u64 scratch_offset = 0, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace )` — TLAS を作る
- `void discard( texture_handle texture )` — 描く先にできるテクスチャの内容を捨てて、使える状態にする(D3D12 は、描く先にできるテクスチャをクリアか discard で初期化してから使うことを求める)。render_target か depth_write の状態で呼ぶ。レンダーグラフが使う
- `void resolve( texture_handle dst, texture_handle src )` — MSAA のテクスチャ src の見本を平均して、見本の数 1 の dst に書く(ResolveSubresource)。形式と大きさは同じにする。src は resolve_source、dst は resolve_dest の状態で呼ぶ
- `void update_buffer( buffer_handle dst, u64 dst_offset, std::span<const std::byte> data )` — このフレームの一時領域を経由して、GPU 専用バッファの一部を書き換える。呼ぶ前に dst を copy_dest にしておくこと
- `void copy_buffer( buffer_handle dst, u64 dst_offset, buffer_handle src, u64 src_offset, u64 size )` — バッファの一部をコピーする。dst は GPU 専用のバッファで copy_dest の状態。src は upload ヒープのバッファ(状態は持たない)か、copy_source の状態の GPU 専用のバッファ
- `void draw( u32 vertex_count, u32 instance_count = 1, u32 first_vertex = 0, u32 first_instance = 0 )` — 描く
- `void draw_indexed( u32 index_count, u32 instance_count = 1, u32 first_index = 0, u32 first_instance = 0 )` — base_vertex は使わない(SV_VertexID に含まれるかどうかが分かりにくいため、インデックスに焼き込む)
- `void dispatch( u32 x, u32 y = 1, u32 z = 1 )` — コンピュートシェーダーを実行する
- `void execute_indirect( command_signature_handle signature, u32 max_count, buffer_handle arguments, u64 arguments_offset = 0, buffer_handle count_buffer = {}, u64 count_offset = 0 )` — 引数バッファ(indirect_argument 状態)の内容で、最大 max_count 個のコマンドを実行する。count_buffer を渡すと、実際の個数をそこ(u32)から読む
- `gpu_timer begin_timer()` — GPU の時間の計測。begin_timer() から end_timer() までの GPU の時間が、frames_in_flight フレーム後に device::timer_results() で読める。同じコマンドリスト(同じキュー)の、レンダーパスの外で呼ぶ。計測できない(GPU が対応していない、そのフレームのタイマーを使い切った)ときは無効なタイマーを返し、end_timer() は無効なタイマーを無視する
- `void end_timer( gpu_timer timer )` — GPU のタイマーを止める
- `explicit command_context( impl& context_impl )` — 実装から作る(内部用)
- `impl& internal() noexcept` — 実装(engine/src/rhi の中だけ)

<a id="ne-rhi-device-h"></a>

## `ne/rhi/device.h`

GPU デバイス(rhi::device。D3D12): リソースとパイプラインの作成、フレームの開始と提出。

### `ne::rhi::device_desc`(構造体)

```cpp
struct device_desc
```

デバイスを作る設定(デバッグレイヤー・GPU の選び方)

- `bool debug_layer = is_debug_build` — D3D12 のデバッグレイヤーを使う
- `bool gpu_based_validation = false` — GPU-based validation(重いので既定は OFF)
- `bool dred = is_debug_build` — デバイスが失われたときの原因を調べる仕組み(DRED)を使う

### `ne::rhi::device`(クラス)

```cpp
class device final : non_copyable
```

GPU デバイス。プロセスに1つだけ作り、すべてのウィンドウ(スワップチェーン)で共有する。

フレームの流れ:

```cpp
command_context& ctx = device.begin_frame();
...   // レンダーグラフ(render::renderer)が ctx に記録する。スワップチェーンのバックバッファもグラフのリソース
device.end_frame();   // 送信して、描画したスワップチェーンを Present する
```

描画が不要なフレームでは begin_frame() を呼ばなくてよい。

スレッド: フレーム(begin_frame() から end_frame() まで)と command_context は 1 つのスレッド(描画スレッド)から使う。リソースの作成・破棄とハンドルの問い合わせ(bindless_index など)は、どのスレッドから呼んでもよい。内部のロックで排他し、描画スレッドはフレームの間ずっとロックを持つので、ほかのスレッドからの呼び出しは描画中のフレームが終わるまで待つ(大きさが変わったときの作り直しなど、たまに呼ぶものに使う)。frame_number()・timer_results()・gpu_frame_time_ms() はロックを取らないので描画スレッドから呼ぶ

#### `impl`(構造体)

```cpp
struct impl
```

実装(engine/src/rhi の中だけ)

- `static result<std::unique_ptr<device>> create( const device_desc& desc = {} )` — デバイスを作る
- `const device_caps& caps() const noexcept` — GPU の機能
- `result<std::unique_ptr<swap_chain>> create_swap_chain( const swap_chain_desc& desc )` — ウィンドウのスワップチェーンを作る
- `result<pipeline_handle> create_graphics_pipeline( const graphics_pipeline_desc& desc )` — グラフィックスのパイプラインを作る
- `result<pipeline_handle> create_compute_pipeline( const compute_pipeline_desc& desc )` — コンピュートのパイプラインを作る
- `void destroy( pipeline_handle pipeline )` — パイプラインを壊す(GPU が使い終わってから解放する)
- `result<command_signature_handle> create_command_signature( const command_signature_desc& desc )` — ExecuteIndirect の引数の形。constants を含む場合は共通のルートシグネチャに結び付ける
- `void destroy( command_signature_handle signature )` — コマンドシグネチャを壊す(GPU が使い終わってから)
- `result<buffer_handle> create_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data = {} )` — バッファ。initial_data を渡すと copy キューで転送する(graphics キューは転送の完了を GPU 上で待つ)
- `void destroy( buffer_handle buffer )` — バッファを壊す(GPU が使い終わってから)
- `u32 bindless_index( buffer_handle buffer ) const noexcept` — shader_resource のバッファのバインドレス番号(シェーダーの g_buffers[] の添字)
- `u32 bindless_index( texture_handle texture ) const noexcept` — Texture2D g_textures[] : register( t0, space2 )
- `texture_desc texture_description( texture_handle texture ) const noexcept` — テクスチャの作り方
- `static resource_state texture_initial_state( const texture_desc& desc ) noexcept` — desc で作ったテクスチャの、作った直後の状態
- `bool supports_sample_count( format f, u32 count ) const noexcept` — 描く先にできる形式 f の MSAA で、見本の数 count(2 / 4 / 8)を使えるか(1 はいつも true)
- `indirect_index_buffer_view index_buffer_view( buffer_handle buffer ) const noexcept` — index のバッファを ExecuteIndirect で切り替えるための値(32bit インデックス)
- `std::byte* mapped_data( buffer_handle buffer ) const noexcept` — memory_type::upload のバッファの書き込み先、memory_type::readback のバッファの読み出し元
- `result<texture_handle> create_texture( const texture_desc& desc, std::span<const texture_subresource_data> initial_data = {} )` — テクスチャ。initial_data: mip ごとの初期データ(copy キューで転送する。ブロック圧縮の形式は必須)。転送後のテクスチャは COMMON で、シェーダーから読むと暗黙に SRV へ遷移する
- `void destroy( texture_handle texture )` — テクスチャを壊す(GPU が使い終わってから)
- `memory_requirements texture_memory_requirements( const texture_desc& desc ) const` — エイリアシング用の GPU メモリ。texture_desc::memory / buffer_desc::placement で、この中にリソースを置く。中に置いたリソースを先に destroy すること
- `memory_requirements buffer_memory_requirements( const buffer_desc& desc ) const` — バッファを置くのに要るメモリの大きさと揃え
- `result<memory_handle> create_memory( u64 size, memory_category category, std::string_view debug_name = {} )` — GPU のメモリ(ヒープ)を作る(リソースを重ねて置く)
- `void destroy( memory_handle memory )` — メモリを壊す(GPU が使い終わってから)
- `acceleration_structure_sizes blas_sizes( const blas_desc& desc ) const` — レイトレーシングの加速構造(caps().inline_raytracing() のときだけ。そうでなければエラー / 0)。types.h の説明を見ること
- `acceleration_structure_sizes tlas_sizes( u32 instance_count, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace ) const` — TLAS に要る大きさ
- `result<acceleration_structure_handle> create_acceleration_structure( const acceleration_structure_desc& desc )` — 加速構造を作る
- `void destroy( acceleration_structure_handle structure )` — 加速構造を壊す(GPU が使い終わってから解放する)
- `u64 acceleration_structure_address( acceleration_structure_handle structure ) const noexcept` — raytracing_instance::blas_address
- `u32 bindless_index( acceleration_structure_handle structure ) const noexcept` — TLAS のバインドレス番号(シェーダーの g_acceleration_structures[] の添字。BLAS は無効な番号)
- `command_context& begin_frame()` — フレームを始め、graphics キューのコマンドを記録する command_context を返す
- `void end_frame()` — 残りを送信して present する。compute キューの作業があれば、その完了も待つ
- `command_context& compute_context()`

  非同期コンピュート(begin_frame() と end_frame() の間で使う)

  - compute_context(): このフレームの compute キューのコマンドリスト(初回に開く。描画・レンダーパスは使えない)
  - submit(): 記録したコマンドを送信してシグナルし、その値を返す。リストは開き直すので続けて記録できる。レンダーパスの中では呼べない。バッファの状態は送信の完了で common に戻る(D3D12 の暗黙の状態遷移)
  - queue_wait(): waiter のキューで、以後に送信するコマンドの前に signaler の値まで GPU 上で待つ

- `u64 submit( queue_type queue )` — 記録したコマンドを提出し、フェンスの値を返す
- `void queue_wait( queue_type waiter, queue_type signaler, u64 value )` — signaler の value まで waiter のキューを GPU 上で待たせる
- `frame_constants upload_constants( std::span<const std::byte> data )` — 定数をこのフレームの一時領域にコピーする(begin_frame() と end_frame() の間。描画スレッドから)。返した値は、このフレームの間どちらのキューの command_context でも置ける。失敗すれば空
- `template <class T> frame_constants upload_constants( const T& value )` — 構造体をこのフレームの一時領域にコピーする
- `u64 frame_number() const noexcept` — 提出したフレームの数
- `gpu_timer_results timer_results() const noexcept` — GPU の時間の計測の結果。frames_in_flight フレーム前(GPU の完了を待ち終えた最新のフレーム)のもので、begin_frame() で更新される
- `double gpu_frame_time_ms() const noexcept` — GPU でのフレームの時間(graphics キューの最初のコマンドから最後のコマンドまで。compute キューの待ちを含む)。timer_results() と同じフレームの値。まだ無ければ 0
- `driver_optimization_state set_driver_optimization( driver_optimization mode )` — ドライバーが裏で行うシェーダーの最適化を、続けさせる(always)かドライバーに任せる(automatic)か。今の最適化の進み(unsupported / working / finished)を返す。同じシェーダーでも最適化の前後で時間が変わるので、測るときは always で毎フレーム呼び、finished になってから測る(finished にならないこともあるので、待つ時間に上限を付ける)。測り終えたら automatic に戻す。どのスレッドから呼んでもよい
- `void wait_idle()` — すべてのキューの完了を待つ
- `bool lost() const noexcept` — GPU を使い続けられない(デバイスの喪失。TDR・ドライバの更新・GPU の取り外しなど。または毎フレームのコマンドリスト・キュー・Present の呼び出しの失敗)。どのスレッドから呼んでもよい。戻らない(作り直しは無い)。失われた後の呼び出しは何もしないか失敗し、CPU は GPU を待たない。app::run() はこれで終わる
- `void* native_device() const noexcept` — D3D12 のデバイス(ID3D12Device*)。同じデバイスで計算する外部のライブラリなどに渡す。どのスレッドから呼んでもよい。参照カウントは増やさない。長く持つ側は AddRef() する。外部で作ったキューの完了は wait_idle() では待たないので、外部の作業を終えてから rhi::device を破棄する。デバッグレイヤーの設定(EnableDebugLayer() など)は変えない(デバイスが失われる)
- `impl& internal() noexcept` — 実装(engine/src/rhi の中だけ)

<a id="ne-rhi-swap_chain-h"></a>

## `ne/rhi/swap_chain.h`

ウィンドウ 1 つ分のスワップチェーン(rhi::swap_chain)と、ウィンドウがいるモニターの情報。

### `ne::rhi::swap_chain_desc`(構造体)

```cpp
struct swap_chain_desc
```

スワップチェーンを作る設定

- `void* window = nullptr` — HWND(ne::platform::window::native_handle())
- `u32 width = 0` — バックバッファの幅(ピクセル)
- `u32 height = 0` — バックバッファの高さ(ピクセル)
- `format view_format = format::r8g8b8a8_unorm_srgb` — バックバッファのビュー(RTV)の形式(sRGB でもよい)
- `u32 buffer_count = 3` — バックバッファの数
- `bool vsync = true` — 垂直同期を待つ
- `bool hdr = false` — モニターの HDR が有効なら HDR10(R10G10B10A2、PQ、Rec.2020)で出す
- `std::string_view debug_name` — デバッグ用の名前

### `ne::rhi::display_info`(構造体)

```cpp
struct display_info
```

ウィンドウが今いるモニター(swap_chain::display())

- `bool hdr = false` — Windows の設定で HDR が有効(出力の色空間が PQ / Rec.2020)
- `float min_luminance = 0.0f` — モニターの最小の輝度(nit。0 なら分からない)
- `float max_luminance = 0.0f` — モニターの最大の輝度(nit。画面の小さな範囲で出せる明るさ。0 なら分からない)
- `float max_full_frame_luminance = 0.0f` — モニターの最大の輝度(nit。画面全体で出せる明るさ。0 なら分からない)
- `float sdr_white = 0.0f` — Windows の「SDR コンテンツの明るさ」(SDR の白の nit。0 なら分からない)

### `ne::rhi::swap_chain`(クラス)

```cpp
class swap_chain final : non_copyable
```

ウィンドウ1つ分のスワップチェーン。device が1つで、ウィンドウごとにこれを持つ。device より先に破棄すること。

#### `impl`(構造体)

```cpp
struct impl
```

実装(engine/src/rhi の中だけ)

- `u32 width() const noexcept` — バックバッファの幅(ピクセル)
- `u32 height() const noexcept` — バックバッファの高さ(ピクセル)
- `format view_format() const noexcept` — バックバッファのビューの形式
- `u32 bindless_index() const noexcept` — 今のバックバッファのバインドレス番号(sRGB の変換をしない: 書いた値がそのまま読める)。読む間は shader_resource の状態にする
- `result<void> resize( u32 pixel_width, u32 pixel_height )` — サイズを変える。このスワップチェーンを最後に使ったフレームの完了だけを待つ
- `void set_vsync( bool enabled ) noexcept` — 垂直同期を待つかを変える(次の Present から。どのスレッドからでもよい)
- `bool vsync() const noexcept` — 垂直同期を待つ
- `void set_hdr( bool enabled ) noexcept` — HDR10 で出すか(モニターの HDR が有効なときだけ)。次の update_display() から
- `bool hdr_requested() const noexcept` — HDR10 で出すように頼まれている
- `bool hdr() const noexcept` — 今 HDR10 で出している(view_format() は r10g10b10a2_unorm)
- `result<bool> update_display()` — フレームの外で毎フレーム呼ぶ(resize() と同じ所)。ウィンドウが別のモニターへ動いた・モニターの設定が変わったら調べ直し、HDR10 と SDR を切り替える(バックバッファを作り直す)。形式が変わったら true
- `const display_info& display() const noexcept` — ウィンドウがいるモニターの情報
- `impl& internal() noexcept` — 実装(engine/src/rhi の中だけ)
- `explicit swap_chain( std::unique_ptr<impl> swap_chain_impl )` — 実装を受け取って作る(device::create_swap_chain() が使う)

<a id="ne-rhi-types-h"></a>

## `ne/rhi/types.h`

rhi の共通の型: ハンドル、リソースとパイプラインの定義、状態、形式。

### `ne::rhi::queue_type`(列挙)

```cpp
enum class queue_type : u8
```

コマンドのキューの種類

- `graphics` — グラフィックス
- `compute` — コンピュート
- `copy` — コピー

### `ne::rhi::driver_optimization`(列挙)

```cpp
enum class driver_optimization : u8
```

ドライバーが動作中にシェーダーを最適化し直すこと(device::set_driver_optimization())

- `automatic` — ドライバーに任せる(既定。CPU の負荷などで入ったり切れたりする)
- `always` — いつも続けさせる(GPU の時間を測るとき。CPU の負荷は増える)

### `ne::rhi::driver_optimization_state`(列挙)

```cpp
enum class driver_optimization_state : u8
```

ドライバーのシェーダーの最適化の進み

- `unsupported` — 指定できない
- `working` — 最適化の途中(まだ描いて様子を見たい、または裏でコンパイルしている)
- `finished` — 終わっている

### `ne::rhi::format`(列挙)

```cpp
enum class format : u16
```

テクスチャの形式

- `unknown` — 不明
- `r8g8b8a8_unorm` — RGBA 8bit
- `r8g8b8a8_unorm_srgb` — RGBA 8bit(sRGB)
- `b8g8r8a8_unorm` — BGRA 8bit
- `b8g8r8a8_unorm_srgb` — BGRA 8bit(sRGB)
- `r10g10b10a2_unorm` — RGB 10bit + A 2bit
- `r16g16b16a16_float` — RGBA 16bit 浮動小数
- `r11g11b10_float` — RG 11bit + B 10bit 浮動小数
- `r8_unorm` — R 8bit
- `r16_float` — R 16bit 浮動小数
- `r16g16_float` — RG 16bit 浮動小数
- `r32_float` — R 32bit 浮動小数
- `d32_float` — 深度 32bit 浮動小数
- `bc5_unorm` — ブロック圧縮(4×4 ピクセル 16 バイト)。シェーダーから読むだけ(初期データで作る)
- `bc7_unorm` — BC7
- `bc7_unorm_srgb` — BC7(sRGB)
- `bc6h_ufloat` — BC6H(HDR。符号なしの半精度の範囲。環境マップに使う)

### `ne::rhi::cull_mode`(列挙)

```cpp
enum class cull_mode : u8
```

三角形を描かない面

- `none` — 描かない面なし
- `front` — 表を描かない
- `back` — 裏を描かない

### `ne::rhi::primitive_topology`(列挙)

```cpp
enum class primitive_topology : u8
```

プリミティブの並び方

- `triangle_list` — 三角形のリスト
- `triangle_strip` — 三角形のストリップ
- `line_list` — 線分のリスト
- `point_list` — 点のリスト

### `ne::rhi::frame_constants`(構造体)

```cpp
struct frame_constants
```

device::upload_constants() でこのフレームの一時領域にコピーした定数。このフレームの間、どちらのキューのリストでも command_context::set_view_constants() で置ける(1 回コピーして、graphics と compute の両方に置く)

- `u64 address = 0` — 定数を置いた GPU のアドレス(0 なら無し)
- `u32 size = 0` — 定数の大きさ(バイト)
- `explicit operator bool() const noexcept` — 有効(定数を置けた)

### `ne::rhi::gpu_timer`(構造体)

```cpp
struct gpu_timer
```

GPU のタイマー 1 つ(begin_timer() が返す)

- `static constexpr u32 invalid = 0xFFFFFFFFu` — 無効な値
- `u32 index = invalid` — device::timer_results() の milliseconds の添字
- `explicit operator bool() const noexcept` — 有効(タイマーを始められた)

### `ne::rhi::gpu_timer_results`(構造体)

```cpp
struct gpu_timer_results
```

あるフレームのタイマーの結果

- `u64 frame_number = 0` — 計測したフレームの番号(device::frame_number())
- `std::span<const float> milliseconds` — gpu_timer::index ごとの時間。結果が無ければ空
- `std::span<const float> begin_ms` — gpu_timer::index ごとの開始の時刻(ミリ秒。そのフレームの最初のタイマーの開始が 0)。graphics と compute のキューの時計は GetClockCalibration で CPU の時計に合わせてあるので、キューをまたいで比べられる(milliseconds と同じ数)

### `ne::rhi::memory_category`(列挙)

```cpp
enum class memory_category : u8
```

GPU メモリの区分。D3D12 の Resource Heap Tier 1 では、1 つのヒープに置けるのはこのうち1種類だけ

- `buffers` — バッファ
- `textures` — テクスチャ(レンダーターゲットと深度を除く)
- `render_targets` — レンダーターゲットと深度のテクスチャ

### `ne::rhi::memory_requirements`(構造体)

```cpp
struct memory_requirements
```

リソースを置くのに要るメモリ

- `u64 size = 0` — 大きさ(バイト)
- `u64 alignment = 0` — 揃え(バイト)
- `memory_category category = memory_category::buffers` — 区分

### `ne::rhi::enable_flags`(クラステンプレート)

```cpp
template <class E> struct enable_flags : std::false_type
```

ビット演算できる列挙型

### `ne::rhi::buffer_usage`(列挙)

```cpp
enum class buffer_usage : u32
```

バッファの使い方(フラグ)

- `none` — なし
- `shader_resource` — シェーダーから ByteAddressBuffer として読む(バインドレス)
- `unordered_access` — シェーダーから RWByteAddressBuffer として書く(set_unordered_access で u0〜 に設定)
- `index` — インデックスバッファ(インデックスは 32bit)
- `indirect_argument` — ExecuteIndirect の引数のバッファ

### `ne::rhi::enable_flags`(構造体)

```cpp
template <> struct enable_flags<buffer_usage> : std::true_type
```

buffer_usage をフラグにする

### `ne::rhi::memory_type`(列挙)

```cpp
enum class memory_type : u8
```

バッファを置くメモリ(GPU・アップロード・読み戻し)

- `gpu` — GPU だけが使うメモリ(初めのデータは copy キューで送る)
- `upload` — CPU から書き込めるメモリ(いつもマップしている)
- `readback` — GPU から CPU へ読み戻す(常時マップ。copy_buffer のコピー先だけに使い、ずっと copy_dest のまま。usage は none。書いたフレームの GPU が終わってから mapped_data() を読む)

### `ne::rhi::buffer_desc`(構造体)

```cpp
struct buffer_desc
```

バッファの作り方

- `u64 size = 0` — バイト数(shader_resource の場合は 4 の倍数)
- `buffer_usage usage = buffer_usage::shader_resource` — 使い方
- `memory_type memory = memory_type::gpu` — 置くメモリ
- `std::string_view debug_name` — デバッグ用の名前
- `memory_handle placement` — 有効なら、このメモリの placement_offset に置く(memory_type::gpu のみ。エイリアシング用)
- `u64 placement_offset = 0` — create_memory() のメモリの中のずれ(重ねて置くとき)

### `ne::rhi::resource_state`(列挙)

```cpp
enum class resource_state : u32
```

リソースの状態(D3D12 の従来のリソースステート)。読み取りの状態は | で組み合わせられる。GPU 専用バッファは各フレームの先頭で common に戻っている(D3D12 の暗黙の状態遷移)。テクスチャの状態はフレームをまたいで残る。

- `common` — 共通の状態(バックバッファを画面に出すときもこれ)
- `copy_dest` — コピー先
- `copy_source` — コピー元
- `shader_resource` — シェーダーから読む(すべてのシェーダーステージ)
- `index_buffer` — インデックスバッファ
- `unordered_access` — UAV
- `indirect_argument` — 間接描画の引数
- `render_target` — レンダーターゲット
- `depth_write` — 深度の書き込み
- `depth_read` — 深度の読み取り
- `compute_shader_resource` — compute シェーダーからの読み取りだけ(compute キューで使える読み取りの状態)
- `resolve_source` — MSAA のテクスチャを resolve() で読む
- `resolve_dest` — resolve() の書き先
- `present` — 画面に出す

### `ne::rhi::enable_flags`(構造体)

```cpp
template <> struct enable_flags<resource_state> : std::true_type
```

resource_state をフラグにする

### `ne::rhi::load_op`(列挙)

```cpp
enum class load_op : u8
```

レンダーパスの開始時に、ターゲットの中身をどうするか

- `load` — 前の中身を残す
- `clear` — 指定した値で消す
- `discard` — 前の中身は要らない(全体を上書きするとき)

### `ne::rhi::texture_usage`(列挙)

```cpp
enum class texture_usage : u32
```

テクスチャの使い方(フラグ)

- `none` — なし
- `shader_resource` — シェーダーから読む
- `render_target` — レンダーターゲット
- `depth_stencil` — 深度ステンシル
- `unordered_access` — シェーダーから RWTexture2D として書く(sRGB の形式は不可)

### `ne::rhi::enable_flags`(構造体)

```cpp
template <> struct enable_flags<texture_usage> : std::true_type
```

texture_usage をフラグにする

### `ne::rhi::texture_dimension`(列挙)

```cpp
enum class texture_dimension : u8
```

テクスチャの次元(2D・キューブマップ・配列)

- `texture_2d` — Texture2D(array_size が 2 以上なら Texture2DArray)
- `cube` — キューブマップ(array_size = 6。面の順は +X、-X、+Y、-Y、+Z、-Z。TextureCube g_cube_textures[] で読む)

### `ne::rhi::texture_desc`(構造体)

```cpp
struct texture_desc
```

テクスチャの作り方

- `u32 width = 1` — 幅(ピクセル)
- `u32 height = 1` — 高さ(ピクセル)
- `format texture_format = format::unknown` — 形式
- `texture_usage usage = texture_usage::shader_resource` — 使い方
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — 消す色(レンダーターゲットの最適な値)
- `float clear_depth = 0.0f` — 深度を消す値(reversed-Z なので、遠くを表す 0 にするのが普通)
- `texture_dimension dimension = texture_dimension::texture_2d` — 次元
- `u32 array_size = 1` — 2 以上はテクスチャ配列(深度とキューブマップのみ。Texture2DArray g_texture_arrays[] で読む)
- `u32 mip_levels = 1` — 2 以上は mip 付き(深度・レンダーターゲット以外。UAV なら mip ごとに UAV を作る)
- `u32 sample_count = 1` — 1 ピクセルの見本の数(MSAA。1 / 2 / 4 / 8)。2 以上は描く先(render_target か depth_stencil)で、mip 1・配列 1・UAV 無し・初期データ無し。shader_resource を付ければシェーダーから見本ごとに読める(Texture2DMS g_ms_textures[]。番号は bindless_index())。平均でよければ resolve() で見本の数 1 のテクスチャにする。対応している数は device::supports_sample_count() で調べる
- `std::string_view debug_name` — デバッグ用の名前
- `memory_handle memory` — 有効なら、このメモリの memory_offset に置く(placed resource。メモリは所有しない。エイリアシング用)。他のリソースと重なる場所に置いたら、使い始めに aliasing バリアを入れ、レンダーターゲット・深度ならクリアか discard で初期化してから使う
- `u64 memory_offset = 0` — create_memory() のメモリの中のずれ(重ねて置くとき)

### `ne::rhi::texture_subresource_data`(構造体)

```cpp
struct texture_subresource_data
```

初期データ(create_texture)。スライス(キューブマップなら面)ごとに全 mip を並べる(D3D12 のサブリソースの順)。mip ごとに、行(ブロック圧縮ならブロックの行)を row_pitch バイトずつ詰めたもの

- `std::span<const std::byte> data` — 中身
- `u32 row_pitch = 0` — 1 行のバイト数
- `u32 rows = 0` — 行の数

### `ne::rhi::blend_mode`(列挙)

```cpp
enum class blend_mode : u8
```

色の合成(すべてのレンダーターゲットで共通)

- `none` — 混ぜずに上書きする
- `premultiplied_alpha` — dst = src + dst × (1 - src.a)。src は不透明度を掛けた色(アルファも同じ式)
- `additive` — 加算(dst = src + dst)
- `max` — dst = max( src, dst )(成分ごと。アルファも)

### `ne::rhi::compare_op`(列挙)

```cpp
enum class compare_op : u8
```

深度テストの比べ方(reversed-Z)

- `greater_equal` — 手前(深度が大きい)なら通す
- `always` — いつも通す(深度を上書きする全画面の描画など)
- `equal` — 深度が同じなら通す(深度のプリパスの後で、同じ位置を描き直すとき)

### `ne::rhi::graphics_pipeline_desc`(構造体)

```cpp
struct graphics_pipeline_desc
```

グラフィックスのパイプラインの作り方

- `std::span<const std::byte> vertex_shader` — 頂点シェーダー(DXIL)
- `std::span<const std::byte> pixel_shader` — ピクセルシェーダー(DXIL)
- `std::array<format, 8> render_target_formats = {}` — レンダーターゲットの形式。先頭から詰めて書き、使わない所は format::unknown のままにする
- `format depth_format = format::unknown` — 深度の形式(unknown なら深度なし)
- `primitive_topology topology = primitive_topology::triangle_list` — プリミティブの並び方
- `cull_mode cull = cull_mode::back` — 描かない面(表面は反時計回り。glTF と同じ)
- `blend_mode blend = blend_mode::none` — 混ぜ方
- `bool depth_test = false` — 深度テストをする(比べ方は depth_compare。reversed-Z)
- `compare_op depth_compare = compare_op::greater_equal` — 深度の比べ方
- `bool depth_write = false` — 深度を書く
- `bool depth_clip = true` — false にすると近平面・遠平面で切らずに深度を [0, 1] に押し込む(シャドウマップ用)
- `i32 depth_bias = 0` — ラスタライザーの深度バイアス(reversed-Z なので、奥へずらすには負の値)
- `float slope_scaled_depth_bias = 0.0f` — 傾きに応じた深度のずれ
- `float depth_bias_clamp = 0.0f` — 深度のずれの上限
- `u32 sample_count = 1` — 描く先の見本の数(MSAA。描く先のテクスチャの sample_count と同じにする)
- `std::string_view debug_name` — デバッグ用の名前

### `ne::rhi::compute_pipeline_desc`(構造体)

```cpp
struct compute_pipeline_desc
```

コンピュートのパイプラインの作り方

- `std::span<const std::byte> compute_shader` — コンピュートシェーダー(DXIL)
- `std::string_view debug_name` — デバッグ用の名前

### `ne::rhi::indirect_argument_type`(列挙)

```cpp
enum class indirect_argument_type : u8
```

ExecuteIndirect の引数の種類。引数バッファの1コマンドは、arguments の順に詰めて並べる

- `draw` — 描画(indirect_draw。16 バイト)
- `draw_indexed` — indirect_draw_indexed(20 バイト)
- `dispatch` — ディスパッチ(indirect_dispatch。12 バイト)
- `index_buffer` — indirect_index_buffer_view(16 バイト)
- `constants` — b0 のルート定数の一部(4 × constant_count バイト)

### `ne::rhi::indirect_argument`(構造体)

```cpp
struct indirect_argument
```

間接実行の引数 1 つ

- `indirect_argument_type type = indirect_argument_type::draw` — 引数の種類
- `u32 constant_offset = 0` — constants のとき: b0 の何番目の値から書き換えるか
- `u32 constant_count = 0` — constants のとき: 書き換える 32bit の値の数

### `ne::rhi::command_signature_desc`(構造体)

```cpp
struct command_signature_desc
```

コマンドシグネチャの作り方

- `std::span<const indirect_argument> arguments` — 引数の並び
- `u32 stride = 0` — 1 コマンドのバイト数(0 なら引数を詰めた大きさ)
- `std::string_view debug_name` — デバッグ用の名前

### `ne::rhi::indirect_draw`(構造体)

```cpp
struct indirect_draw
```

引数バッファに書くデータ(D3D12 の構造体と同じ並び。シェーダーからも同じ並びで書く)

- `u32 vertex_count = 0` — 頂点の数
- `u32 instance_count = 0` — インスタンスの数
- `u32 first_vertex = 0` — 最初の頂点
- `u32 first_instance = 0` — 最初のインスタンス

### `ne::rhi::indirect_draw_indexed`(構造体)

```cpp
struct indirect_draw_indexed
```

インデックス付きの描画の引数

- `u32 index_count = 0` — インデックスの数
- `u32 instance_count = 0` — インスタンスの数
- `u32 first_index = 0` — 最初のインデックス
- `i32 base_vertex = 0` — 頂点の番号に足す値
- `u32 first_instance = 0` — 最初のインスタンス

### `ne::rhi::indirect_dispatch`(構造体)

```cpp
struct indirect_dispatch
```

ディスパッチの引数

- `u32 x = 0` — x のグループ数
- `u32 y = 0` — y のグループ数
- `u32 z = 0` — z のグループ数

### `ne::rhi::indirect_index_buffer_view`(構造体)

```cpp
struct indirect_index_buffer_view
```

インデックスのバッファを ExecuteIndirect で切り替えるための16バイト(device::index_buffer_view() が埋める)。中身は API ごとの形(D3D12 では D3D12_INDEX_BUFFER_VIEW)なので、使う側は読まずに、そのまま GPU のバッファへコピーする

- `std::array<u32, 4> bits = {}` — D3D12_INDEX_BUFFER_VIEW の中身

### `ne::rhi::device_caps`(構造体)

```cpp
struct device_caps
```

起動時に調べた GPU の機能

- `std::string adapter_name` — GPU の名前
- `u64 dedicated_video_memory = 0` — 専用のビデオメモリ(バイト)
- `u32 feature_level = 0` — Direct3D の機能レベル(例: 0xc100 = 12_1)
- `u32 shader_model = 0` — 使えるシェーダーモデル(例: 0x66 = 6.6)
- `u32 resource_binding_tier = 0` — リソースバインディングの Tier
- `u32 resource_heap_tier = 0` — リソースヒープの Tier
- `u32 root_signature_version = 0` — ルートシグネチャのバージョン(0x10 = 1.0、0x11 = 1.1)
- `bool enhanced_barriers = false` — Enhanced Barriers に対応
- `u32 raytracing_tier = 0` — DXR: 0 = 無し、0x10 = 1.0、0x11 = 1.1
- `bool mesh_shader = false` — メッシュシェーダーに対応
- `bool wave_ops = false` — Wave の命令に対応
- `bool tearing = false` — DXGI_FEATURE_PRESENT_ALLOW_TEARING
- `bool inline_raytracing() const noexcept` — compute シェーダーから RayQuery で光線を飛ばせる(DXR 1.1 とシェーダーモデル 6.5)。加速構造を作れるのもこのときだけ

### `ne::rhi::acceleration_structure_kind`(列挙)

```cpp
enum class acceleration_structure_kind : u8
```

加速構造の種類(BLAS か TLAS)

- `bottom_level` — 三角形の組を持つ加速構造(BLAS)
- `top_level` — BLAS を置いたインスタンスの組を持つ加速構造(TLAS)

### `ne::rhi::acceleration_structure_flags`(列挙)

```cpp
enum class acceleration_structure_flags : u8
```

加速構造を作るときのフラグ

- `none` — なし
- `prefer_fast_trace` — 作るのは遅くてよいので、光線を速く引けるようにする
- `prefer_fast_build` — 速く作れるようにする(毎フレーム作り直すもの)
- `allow_update` — 作り直さずに更新(refit)できるようにする

### `ne::rhi::enable_flags`(構造体)

```cpp
template <> struct enable_flags<acceleration_structure_flags> : std::true_type
```

acceleration_structure_flags をフラグにする

### `ne::rhi::blas_geometry`(構造体)

```cpp
struct blas_geometry
```

BLAS の三角形の組 1 つ。位置は float3 の並び(頂点の間隔 vertex_stride)、インデックスは 32 ビット。どちらのバッファも shader_resource の状態であること

- `buffer_handle vertices` — 頂点のバッファ
- `u64 vertex_offset = 0` — 頂点のバッファの中の始まり(バイト。4 の倍数)
- `u32 vertex_count = 0` — 頂点の数
- `u32 vertex_stride = 12` — 頂点と頂点の間隔(バイト。4 の倍数)
- `buffer_handle indices` — インデックスのバッファ
- `u64 index_offset = 0` — インデックスのバッファの中の始まり(バイト。4 の倍数)
- `u32 index_count = 0` — インデックスの数(3 の倍数)
- `bool opaque = true` — false なら、RayQuery の候補として返す(アルファで抜く)

### `ne::rhi::blas_desc`(構造体)

```cpp
struct blas_desc
```

BLAS の作り方

- `std::span<const blas_geometry> geometries` — 三角形の組
- `acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace` — フラグ

### `ne::rhi::raytracing_instance_flags`(列挙)

```cpp
enum class raytracing_instance_flags : u8
```

TLAS のインスタンスのフラグ

- `none` — なし
- `triangle_cull_disable` — 三角形の裏も表も当てる(両面)
- `triangle_front_counterclockwise` — 反時計回りを表にする
- `force_opaque` — すべて不透明にする
- `force_non_opaque` — すべて不透明でないものにする

### `ne::rhi::enable_flags`(構造体)

```cpp
template <> struct enable_flags<raytracing_instance_flags> : std::true_type
```

raytracing_instance_flags をフラグにする

### `ne::rhi::raytracing_instance`(構造体)

```cpp
struct raytracing_instance
```

TLAS のインスタンス 1 つ(D3D12_RAYTRACING_INSTANCE_DESC と同じ並び。GPU のバッファに並べて build_tlas() に渡す)

- `float transform[ 3 ][ 4 ] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }` — オブジェクト → ワールドの行列(行優先の 3×4)
- `u32 id_and_mask = 0xFF000000u` — 下位 24 ビットが番号(InstanceID())、上位 8 ビットがマスク
- `u32 contribution_and_flags = 0` — 下位 24 ビットは使わない(インラインでは 0)、上位 8 ビットが raytracing_instance_flags
- `u64 blas_address = 0` — device::acceleration_structure_address()
- `void set_id( u32 instance_id ) noexcept` — InstanceID() の値を書く(24bit)
- `void set_mask( u8 mask ) noexcept` — 光線のマスクを書く
- `void set_flags( raytracing_instance_flags value ) noexcept` — フラグを書く
- `u32 id() const noexcept` — InstanceID() の値
- `raytracing_instance_flags flags() const noexcept` — フラグ

### `ne::rhi::acceleration_structure_sizes`(構造体)

```cpp
struct acceleration_structure_sizes
```

加速構造に要る大きさ(結果と作業用)

- `u64 structure = 0` — 加速構造の大きさ(バイト)
- `u64 scratch = 0` — 作るときに要る作業用のバッファの大きさ(バイト)
- `u64 update_scratch = 0` — 更新するときの作業用のバッファの大きさ(allow_update のとき)

### `ne::rhi::acceleration_structure_desc`(構造体)

```cpp
struct acceleration_structure_desc
```

加速構造の作り方

- `acceleration_structure_kind kind = acceleration_structure_kind::bottom_level` — 種類
- `u64 size = 0` — acceleration_structure_sizes::result 以上
- `std::string_view debug_name` — デバッグ用の名前

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 frames_in_flight = 2` — GPU 上で同時に実行中にできるフレームの数(ゲーム N / 描画 N-1 / GPU N-2 の3段のうち GPU 側)
- `inline constexpr u32 queue_type_count = 3` — キューの種類の数
- `using pipeline_handle = handle<struct pipeline_tag>` — パイプラインのハンドル
- `using buffer_handle = handle<struct buffer_tag>` — バッファのハンドル
- `using texture_handle = handle<struct texture_tag>` — テクスチャのハンドル
- `using command_signature_handle = handle<struct command_signature_tag>` — コマンドシグネチャのハンドル
- `using memory_handle = handle<struct memory_tag>` — リソースを置くための GPU のメモリのハンドル(エイリアシング用)
- `using acceleration_structure_handle = handle<struct acceleration_structure_tag>` — レイトレーシングの加速構造(BLAS / TLAS)のハンドル
- `constexpr u32 group_count( u32 threads, u32 group_size ) noexcept` — compute のディスパッチのグループ数(threads 個を group_size 個ずつ。端数は切り上げ)
- `inline constexpr u32 max_gpu_timers = 256` — GPU の時間の計測(command_context::begin_timer() / end_timer())。1 フレームに max_gpu_timers 個まで
- `inline constexpr u32 memory_category_count = 3` — メモリの区分の数
- `inline constexpr u32 invalid_bindless_index = 0xFFFFFFFFu` — バインドレスのディスクリプタ番号(シェーダーで g_buffers[ index ] のように使う)が無いことを表す値
- `template <class E> requires enable_flags<E>::value constexpr E operator|( E a, E b ) noexcept` — フラグを組み合わせる
- `template <class E> requires enable_flags<E>::value constexpr E& operator|=( E& a, E b ) noexcept` — フラグを足す
- `template <class E> requires enable_flags<E>::value constexpr bool has_flag( E value, E flag ) noexcept` — value に flag がある
- `constexpr bool is_compute_queue_state( resource_state state ) noexcept` — compute キュー(のコマンドリスト)で遷移の前後に使える状態だけか
- `inline constexpr u32 max_texture_array_size = 8` — テクスチャの配列の要素の数の上限
- `inline constexpr u32 max_texture_mip_levels = 16` — mip の数の上限
- `inline constexpr u32 max_texture_uav_mip_levels = 8` — UAV を作れる mip の数の上限
- `inline constexpr u32 max_sample_count = 8` — MSAA の見本の数の上限
- `constexpr bool is_valid_sample_count( u32 count ) noexcept` — MSAA の見本の数として使える(1・2・4・8)
- `constexpr std::optional<std::string_view> sample_count_error( const texture_desc& desc ) noexcept` — texture_desc の見本の数(MSAA)の条件に合わなければ、その理由(D3D12 の実装と偽の rhi が同じものを使う)
- `constexpr format without_srgb( format value ) noexcept` — sRGB の形式を、同じ格納形式で sRGB の変換をしない形式にする(それ以外はそのまま)
- `constexpr bool is_block_compressed( format value ) noexcept` — ブロック圧縮の形式
- `inline constexpr u64 acceleration_structure_alignment = 256` — 加速構造と作業用のバッファの先頭の揃え(バイト)
- `inline constexpr u64 raytracing_instance_alignment = 16` — インスタンスの並び(raytracing_instance の配列)の先頭の揃え(バイト)

<a id="ne-rhi-unique_handle-h"></a>

## `ne/rhi/unique_handle.h`

rhi のハンドルの所有者(std::unique_ptr のハンドル版)。破棄すると device::destroy() を呼ぶ(GPU の使用が終わってから解放される)。device はこれより長く生きていること。

```cpp
auto pipeline = rhi::adopt( device, device.create_compute_pipeline( desc ) );   // result<unique_pipeline>
```

### `ne::rhi::unique_handle`(クラステンプレート)

```cpp
template <class Handle> class unique_handle final
```

rhi のハンドルの所有者。壊すと device::destroy() を呼ぶ

- `unique_handle() noexcept = default` — 空で作る
- `unique_handle( device& owner, Handle handle ) noexcept` — デバイスとハンドルを受け取る
- `Handle get() const noexcept` — ハンドル
- `explicit operator bool() const noexcept` — ハンドルを持っている
- `void reset() noexcept` — ハンドルを壊して空にする

### 関数・定数・型の別名・マクロ

- `using unique_pipeline = unique_handle<pipeline_handle>` — パイプラインの所有者
- `using unique_buffer = unique_handle<buffer_handle>` — バッファの所有者
- `using unique_texture = unique_handle<texture_handle>` — テクスチャの所有者
- `using unique_memory = unique_handle<memory_handle>` — メモリの所有者
- `using unique_acceleration_structure = unique_handle<acceleration_structure_handle>` — 加速構造の所有者
- `template <class Handle> result<unique_handle<Handle>> adopt( device& owner, result<Handle> created )` — device::create_*() の結果を所有者に渡す
