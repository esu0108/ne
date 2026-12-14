# job — ジョブシステム

ジョブシステム(enkiTS の薄いラッパー)。enkiTS のヘッダーは外に出さない。

- `job::scheduler` を 1 つ作り(`scheduler_desc`)、`parallel_for()` で範囲を分けてワーカーに配る。待つ間は、待つスレッドも処理を手伝う。
- アプリ(`app::run()`)では、ゲームスレッドと描画スレッドを外部スレッドとして登録する(`register_external_thread()`)。そのため、どちらのスレッドからも `parallel_for()` を呼べる(`scheduler_desc::external_threads` を 2 以上にする)。
- アセットの読み込み(`asset::asset_loader`)も、このワーカーでファイルを読む。

## ヘッダー

- [`ne/job/job.h`](#ne-job-job-h) — ジョブシステム(enkiTS)

<a id="ne-job-job-h"></a>

## `ne/job/job.h`

ジョブシステム(enkiTS の薄いラッパー)。enkiTS のヘッダーはここに出さず、差し替えられるようにする。

スレッド番号: 0 がスケジューラーを作ったスレッド(メインスレッド)、1〜 がワーカー、その後ろが外部スレッド。各処理には実行中のスレッド番号が渡されるので、スレッドごとのバッファの添字に使える。

外部スレッド: ゲームスレッドや描画スレッドのような専用スレッド。register_external_thread() で登録すると、そのスレッドからも parallel_for() や wait() を呼べ、待つ間は処理を手伝う。

### `ne::job::range`(構造体)

```cpp
struct range
```

処理する範囲 [begin, end)

- `u32 begin = 0` — 範囲の先頭(含む)
- `u32 end = 0` — 範囲の終わり(含まない)

### `ne::job::scheduler_desc`(構造体)

```cpp
struct scheduler_desc
```

ジョブシステムを作るときの設定(ワーカーの数・外部スレッドの枠の数)

- `u32 worker_threads = 0` — ワーカーのスレッドの数(0 なら「論理コアの数 - 1」)
- `u32 external_threads = 0` — register_external_thread() で登録できる専用スレッドの数

### `ne::job::task`(クラス)

```cpp
class task : non_copyable
```

非同期に実行する処理。派生して execute() を実装する。submit() してから done() になるまで、オブジェクトを破棄・再投入してはならない(デストラクタで確認する)。

- `explicit task( u32 batch_size = 1, u32 min_range = 1 ) noexcept` — set_size 個の要素を、min_range 個以上ずつに分けて並列に execute() する(既定は1回だけ実行)
- `bool done() const noexcept` — execute() が終わった
- `void set_size( u32 batch_size, u32 min_range = 1 ) noexcept` — 次の submit() で処理する要素数を変える(実行中は不可)

### `ne::job::scheduler`(クラス)

```cpp
class scheduler : non_copyable
```

ジョブシステム(enkiTS のスケジューラーを包む)。プロセスに 1 つ作る

- `static result<std::unique_ptr<scheduler>> create( const scheduler_desc& desc = {} )` — ジョブシステムを作る。スレッドを作れなければ失敗
- `~scheduler()` — 実行中の処理の完了を待ってから、ワーカーを止める
- `u32 thread_count() const noexcept` — 処理に加わるスレッドの数(ワーカーに、メインスレッドと外部スレッドを足したもの)
- `bool register_external_thread()` — 呼んだスレッドを外部スレッドとして登録する(枠が無ければ false)。終了前に unregister する
- `void unregister_external_thread()` — register_external_thread() で登録した、呼んだスレッドの登録を外す
- `void parallel_for( u32 count, u32 min_range, function_ref<void( range, u32 thread_index )> function )` — [0, count) を min_range 個以上ずつに分けて並列に処理し、すべて終わるまで待つ。呼んだスレッドも待つ間に処理を手伝う。function はスレッドセーフに書く
- `void submit( task& work )` — task を積む(ワーカーが execute() を呼ぶ。終わりは wait() か done() で待つ)
- `void wait( const task& work )` — work が終わるまで待つ(待つ間、他の処理を手伝う)
