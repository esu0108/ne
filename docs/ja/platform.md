# platform — OS(ウィンドウ・入力・ファイルのダイアログ)

OS に触れる部分(Windows / Win32)。ウィンドウ、キーボード・マウス・ゲームパッドの入力、クリップボード、ファイルを選ぶダイアログを受け持つ。

- **起動**: `platform::initialize()` でプロセス全体を準備し、メインスレッドでウィンドウメッセージを処理する(`platform.h`)。
- **ウィンドウ**: `platform::window` で作り、大きさ・最小化・閉じる要求・IME・カーソルを扱う(`window.h`)。自分で描くタイトルバーの当たり判定は `title_bar.h`。
- **入力**: `input_state` は 1 フレーム分の入力のコピー(`input.h`)。ゲームは名前の付いたアクション(`input_map.h`、ファイルは `.ninput`)で聞く。
- アプリから使うときは、`app::run()` がメッセージの処理とスレッドの振り分けを行う。ゲームのコードは、`frame_context` の入力を読むだけで足りる。

## ヘッダー

- [`ne/platform/clipboard.h`](#ne-platform-clipboard-h) — クリップボード(文字だけ)
- [`ne/platform/file_dialog.h`](#ne-platform-file_dialog-h) — ファイルを選ぶダイアログと、エクスプローラーで見せる
- [`ne/platform/gamepad.h`](#ne-platform-gamepad-h) — ゲームパッド(XInput)
- [`ne/platform/input.h`](#ne-platform-input-h) — キーボード・マウス・ゲームパッドの入力
- [`ne/platform/input_map.h`](#ne-platform-input_map-h) — 入力の割り当て(アクション)
- [`ne/platform/platform.h`](#ne-platform-platform-h) — プロセスの初期化とウィンドウメッセージの処理
- [`ne/platform/title_bar.h`](#ne-platform-title_bar-h) — 自分で描くタイトルバーの当たり判定
- [`ne/platform/window.h`](#ne-platform-window-h) — ウィンドウ

<a id="ne-platform-clipboard-h"></a>

## `ne/platform/clipboard.h`

OS のクリップボード(文字だけ。UTF-8)。メインスレッド以外からも呼べる(短い間だけクリップボードを開く)

### 関数・定数・型の別名・マクロ

- `std::string clipboard_text()` — クリップボードの文字列(UTF-8。文字が無ければ空)
- `bool set_clipboard_text( std::string_view utf8 )` — クリップボードに文字列を書く(失敗したら false。ほかのアプリが開いている、など)

<a id="ne-platform-file_dialog-h"></a>

## `ne/platform/file_dialog.h`

OS のファイルとフォルダを選ぶダイアログ(Windows の「開く」ダイアログ)、エクスプローラーで見せる。選び終わるまで呼んだスレッドを止める(ゲームスレッドから呼ぶとその間フレームが進まない。ツール向け)。

### `ne::platform::file_filter`(構造体)

```cpp
struct file_filter
```

ファイルの種類の絞り込み(UTF-8)。patterns は ; で区切ったワイルドカード("*.png;*.jpg")

- `std::string_view name` — 表示名(「画像」など)
- `std::string_view patterns` — ワイルドカード(; で区切る)

### 関数・定数・型の別名・マクロ

- `std::optional<std::filesystem::path> choose_folder( std::string_view title, const std::filesystem::path& start = {} )` — フォルダを選ぶ。title は題名(UTF-8)、start は初めに開くフォルダ(空なら OS の決めた所)。キャンセルなら空
- `std::optional<std::filesystem::path> choose_file( std::string_view title, std::span<const file_filter> filters, const std::filesystem::path& start = {} )` — 開くファイルを 1 つ選ぶ。filters の最初のものを初めに選ぶ(空なら全部のファイル)。キャンセルなら空
- `std::vector<std::filesystem::path> choose_files( std::string_view title, std::span<const file_filter> filters, const std::filesystem::path& start = {} )` — 開くファイルをいくつも選ぶ(Ctrl・Shift+クリック)。キャンセルなら空
- `bool reveal_in_explorer( const std::filesystem::path& file )` — エクスプローラーで file のあるフォルダを開き、file を選ぶ(止めない)。file は相対・「/」混じりでもよい。開けなければ false(理由はログに)

<a id="ne-platform-gamepad-h"></a>

## `ne/platform/gamepad.h`

ゲームパッド(XInput)。

XInput は状態を読み続ける(ポーリングする)しかないので、メッセージを待って眠るアプリ(エディタやツール)の眠りを妨げないよう、読み取りをメッセージのループやフレームのループから切り離す:

- 専用のスレッドが、有効にされていて、しかもゲームパッドがつながっているときだけ、待てるタイマーで一定の間隔ごとに読む。それ以外(無効、つながっていない)は何もせず眠ったまま。
- つながった・外れたは WM_DEVICECHANGE(window が知らせる)で知り、つながっている番号だけを読む(つながっていない番号を読み続けると重い)。
- 状態が変わったときだけ gamepad_accumulator に書き、set_wake_window() のウィンドウを起こす(window::wake())。
- 振動は set_vibration()。時間を指定すると、読み取りのスレッドがその時間で止める。

read() はゲームスレッドから、ほかの呼び出しはどのスレッドからでもよい。

### `ne::platform::gamepad_desc`(構造体)

```cpp
struct gamepad_desc
```

ゲームパッドの読み取りの設定

- `bool enabled = true` — ツールでは false にしておき、必要なときだけ有効にできる
- `std::chrono::microseconds interval{ 4000 }` — ゲームパッドを読む間隔(つながっている間)
- `float left_stick_deadzone = 7849.0f / 32767.0f` — 左スティックの遊び(0〜1。初めの値は XInput の推奨値)
- `float right_stick_deadzone = 8689.0f / 32767.0f` — 右スティックの遊び(0〜1。初めの値は XInput の推奨値)
- `float trigger_threshold = 30.0f / 255.0f` — トリガーの遊び(0〜1。これより浅い押し込みは 0 にする)

### `ne::platform::gamepad_service`(クラス)

```cpp
class gamepad_service final : non_copyable
```

ゲームパッド(XInput)を別のスレッドで読み、積み上げる

- `static result<std::unique_ptr<gamepad_service>> create( const gamepad_desc& desc = {} )` — 読み取りのスレッドを作って始める
- `gamepad_states read()` — 前回の read() からの状態(押した・離したボタンは、その間のすべて)
- `void set_enabled( bool on )` — 読み取りを止める・始める
- `bool enabled() const noexcept` — 読み取っている
- `void set_interval( std::chrono::microseconds interval )` — 読み取りの間隔を変える
- `u32 connected_mask() const noexcept` — つながっているゲームパッドの番号のビット(ビット i が立っていれば番号 i がつながっている)
- `void set_vibration( u32 index, float low, float high, std::chrono::milliseconds duration = {} )` — 振動。low は左(低い周波数の重い)モーター、high は右(高い周波数の軽い)モーターの強さ(0〜1)。duration が 0 なら stop_vibration() まで続ける
- `void stop_vibration( u32 index )` — 振動を止める
- `void set_wake_window( window* target )` — 状態が変わったときに起こすウィンドウ(nullptr で止める)。ウィンドウより先に nullptr にするか、このサービスを破棄する

#### `impl`(構造体)

```cpp
struct impl
```

実装(engine/src/platform の中だけ)

<a id="ne-platform-input-h"></a>

## `ne/platform/input.h`

キーボード・マウス・ゲームパッドの入力(OS に依存しない部分)。

ウィンドウ(メインスレッド)がメッセージから input_accumulator に書き込み、ゲームスレッドがフレームの初めに read() で input_state として取り出す。押しているキーとボタンは取り出しても残り、押した瞬間・移動量・ホイール・ボタンのイベントの並びは取り出すたびに空に戻る(前回の read() からの分)。

ゲームパッドは platform::gamepad_service(ne/platform/gamepad.h)が読み、gamepad_accumulator に書き込む。

文字の入力(ui::text_field が使う)は、押し続けたときの繰り返しも含めたキーと、入力した文字(IME で確定した文字列を含む)を起きた順に text_events に並べる。IME で変換中の文字列は composition(今の状態)。

エクスプローラーから落としたファイル(window_desc::accept_files のウィンドウだけ)は file_drops(前回の read() からの分)。

### `ne::platform::key`(列挙)

```cpp
enum class key : u8
```

キー。値は Win32 の仮想キーコードと同じ(文字と数字は ASCII の大文字・数字)

- `backspace` — Backspace キー
- `tab` — Tab キー
- `enter` — Enter キー
- `shift` — Shift キー
- `control` — Ctrl キー
- `alt` — Alt キー
- `escape` — Esc キー
- `space` — スペース キー
- `page_up` — Page Up キー
- `page_down` — Page Down キー
- `end` — End キー
- `home` — Home キー
- `left` — ← キー
- `up` — ↑ キー
- `right` — → キー
- `down` — ↓ キー
- `delete_key` — Delete キー
- `apps` — アプリケーションキー(右クリックのメニュー)
- `digit_0` — 数字の 0 キー
- `digit_1` — 数字の 1 キー
- `digit_2` — 数字の 2 キー
- `digit_3` — 数字の 3 キー
- `digit_4` — 数字の 4 キー
- `digit_5` — 数字の 5 キー
- `digit_6` — 数字の 6 キー
- `digit_7` — 数字の 7 キー
- `digit_8` — 数字の 8 キー
- `digit_9` — 数字の 9 キー
- `a` — A キー
- `b` — B キー
- `c` — C キー
- `d` — D キー
- `e` — E キー
- `f` — F キー
- `g` — G キー
- `h` — H キー
- `i` — I キー
- `j` — J キー
- `k` — K キー
- `l` — L キー
- `m` — M キー
- `n` — N キー
- `o` — O キー
- `p` — P キー
- `q` — Q キー
- `r` — R キー
- `s` — S キー
- `t` — T キー
- `u` — U キー
- `v` — V キー
- `w` — W キー
- `x` — X キー
- `y` — Y キー
- `z` — Z キー
- `f1` — F1 キー
- `f2` — F2 キー
- `f3` — F3 キー
- `f4` — F4 キー
- `f5` — F5 キー
- `f6` — F6 キー
- `f7` — F7 キー
- `f8` — F8 キー
- `f9` — F9 キー
- `f10` — F10 キー
- `f11` — F11 キー
- `f12` — F12 キー

### `ne::platform::mouse_button`(列挙)

```cpp
enum class mouse_button : u8
```

マウスのボタン

- `left` — 左ボタン
- `right` — 右ボタン
- `middle` — 真ん中のボタン

### `ne::platform::cursor_shape`(列挙)

```cpp
enum class cursor_shape : u8
```

マウスのカーソルの形(window::set_cursor())

- `arrow` — 矢印
- `hand` — 手(押せるもの)
- `text` — I ビーム(文字の入力)
- `move` — 移動(十字の矢印)
- `resize_horizontal` — 左右の大きさを変える
- `resize_vertical` — 上下の大きさを変える
- `resize_diagonal` — 斜めの両矢印: 左上と右下(ウィンドウの右下の角)
- `resize_antidiagonal` — 斜めの両矢印: 右上と左下
- `not_allowed` — できない(禁止のマーク)
- `hidden` — カーソルを隠す

### `ne::platform::pointer_event`(構造体)

```cpp
struct pointer_event
```

ボタンを押した・離したイベント(起きた順。位置はそのときのカーソル)。速いクリックでも、押した位置と離した位置を取り違えないように並べて渡す

- `mouse_button button = mouse_button::left` — ボタン
- `bool down = false` — 押した(false なら離した)
- `glm::vec2 position = glm::vec2( 0.0f )` — そのときのカーソルの位置(物理ピクセル)

### `ne::platform::text_event`(構造体)

```cpp
struct text_event
```

文字の入力のイベント(起きた順)

#### `kind`(列挙)

```cpp
enum class kind : u8
```

イベントの種類(文字かキー)

- `text` — 入力した文字(UTF-8。制御文字は含まない。IME で確定した文字列はまとめて1つ)
- `key` — キーを押した(押し続けたときの繰り返しも 1 回ずつ)

- `kind type = kind::text` — イベントの種類(文字かキー)
- `key pressed_key = key::backspace` — key のとき(仮想キーコード。key に名前の無いものもある)
- `bool shift = false` — Shift を押していた
- `bool control = false` — Ctrl を押していた
- `bool alt = false` — Alt を押していた(メニューバーのアクセスキーに使う)
- `std::string text` — 入力した文字(UTF-8)

### `ne::platform::file_drop`(構造体)

```cpp
struct file_drop
```

エクスプローラーから落としたファイルとフォルダ(1 回のドロップ)

- `std::vector<std::filesystem::path> paths` — 落としたファイルとフォルダのパス
- `glm::vec2 position = glm::vec2( 0.0f )` — 落とした所(ウィンドウの内側の物理ピクセル)

### `ne::platform::ime_composition`(構造体)

```cpp
struct ime_composition
```

IME で変換中の文字列(UTF-8)。位置はバイト

- `std::string text` — 変換中の文字列
- `u32 caret = 0` — 変換中の文字列の中のキャレットの位置(バイト)
- `u32 target_begin = 0` — 変換の対象の文節の始まり(バイト。太い下線を引く範囲)
- `u32 target_end = 0` — 変換の対象の終わり(バイト)
- `bool active() const noexcept` — 変換中

### `ne::platform::input_state`(構造体)

```cpp
struct input_state
```

1 フレーム分の入力(キー・マウス・文字・IME・ドロップの写し)

- `std::bitset<key_count> keys_down` — 押しているキー
- `std::bitset<key_count> keys_pressed` — 前回の read() から押されたキー
- `std::bitset<mouse_button_count> buttons_down` — 押しているマウスのボタン
- `std::bitset<mouse_button_count> buttons_pressed` — このフレームに押したマウスのボタン
- `glm::vec2 mouse_delta = glm::vec2( 0.0f )` — マウスの移動量(Raw Input のカウント。右・下が正)
- `float wheel = 0.0f` — 縦のホイールの回転(ノッチ。奥へ回すと正)
- `float wheel_horizontal = 0.0f` — 横のホイールの回転(ノッチ。右が正)
- `glm::vec2 cursor = glm::vec2( -1.0f )` — カーソルの位置(ウィンドウの内側の物理ピクセル。左上が原点)
- `bool cursor_inside = false` — カーソルがウィンドウの内側にあるか(押している間は外でも true)
- `std::vector<pointer_event> pointer_events` — 前回の read() からのマウスのボタンのイベント(起きた順)
- `std::vector<text_event> text_events` — 前回の read() からの文字の入力(起きた順)
- `std::vector<file_drop> file_drops` — 前回の read() からのファイルのドロップ
- `ime_composition composition` — 今の IME の変換中の文字列(変換していなければ空)
- `float double_click_time = 0.5f` — ダブルクリック: 2 回目を押すまでの時間と、1 回目との位置の差(縦横それぞれ。物理ピクセル)の上限。ウィンドウが OS の設定(GetDoubleClickTime、SM_CXDOUBLECLK の半分)を入れる。既定は Windows の既定と同じ
- `float double_click_distance = 2.0f` — ダブルクリックとみなす距離(論理ピクセル)
- `bool down( key k ) const noexcept` — キーを押している
- `bool pressed( key k ) const noexcept` — このフレームにキーを押した
- `bool down( mouse_button b ) const noexcept` — マウスのボタンを押している
- `bool pressed( mouse_button b ) const noexcept` — このフレームにマウスのボタンを押した

### `ne::platform::input_accumulator`(クラス)

```cpp
class input_accumulator final : non_copyable
```

入力を積み上げる。書き込み(メインスレッド)と read()(ほかのスレッド)を同時に呼んでよい

- `void key_changed( u8 virtual_key, bool is_down )` — キーが押された・離された(メインスレッド)
- `void button_changed( mouse_button button, bool is_down )` — マウスのボタンが押された・離された(位置は今のカーソル)
- `void button_changed( mouse_button button, bool is_down, glm::vec2 position )` — マウスのボタンが押された・離された
- `void mouse_moved( glm::vec2 delta )` — マウスが動いた(生の移動量)
- `void wheel_rotated( float notches )` — ホイールを回した(ノッチ)
- `void wheel_rotated_horizontal( float notches )` — 横のホイールを回した(ノッチ)
- `void cursor_moved( glm::vec2 position )` — カーソルが動いた(クライアント座標)
- `void cursor_left()` — カーソルがウィンドウの外へ出た(ボタンを押していないとき)
- `void text_typed( std::string_view utf8 )` — 文字の入力 入力した文字・確定した文字列
- `void key_typed( u8 virtual_key, bool shift, bool control, bool alt = false )` — キーを押した(押し続けたときの繰り返しも)
- `void composition_changed( const ime_composition& composition )` — IME の変換中の文字列が変わった(空なら変換が終わった)
- `void set_double_click( float seconds, float distance )` — ダブルクリックとみなす時間と位置の差を設定する(OS の設定)
- `void files_dropped( file_drop drop )` — エクスプローラーからファイルを落とした
- `void release_all()` — フォーカスを失ったとき: 押しているキーとボタンを離したことにする(離した通知が来ないため)
- `void release_buttons()` — マウスのキャプチャを失ったとき: ボタンだけを離したことにする
- `input_state read()` — 前回からの入力を取り出す
- `void wake()` — 入力の無いイベント(大きさの変化・閉じる要求など)で、wait() している所を起こす
- `bool wait( std::chrono::milliseconds timeout )` — 前の read() の後に入力か wake() があるまで(最大 timeout)待つ。あれば true(待たずに返ることもある)
- `void forward_wake( input_accumulator* other ) noexcept` — 入力か wake() があったら other も起こす(ツールウィンドウの入力で、メインのウィンドウを wait() しているゲームスレッドを起こす)。other はこちらより長く生きること

### `ne::platform::gamepad_button`(列挙)

```cpp
enum class gamepad_button : u16
```

ボタン(値は XInput と同じビット)

- `dpad_up` — 十字キーの上 ボタン
- `dpad_down` — 十字キーの下 ボタン
- `dpad_left` — 十字キーの左 ボタン
- `dpad_right` — 十字キーの右 ボタン
- `start` — START ボタン
- `back` — BACK ボタン
- `left_thumb` — 左スティックの押し込み ボタン
- `right_thumb` — 右スティックの押し込み ボタン
- `left_shoulder` — LB ボタン
- `right_shoulder` — RB ボタン
- `a` — A ボタン
- `b` — B ボタン
- `x` — X ボタン
- `y` — Y ボタン

### `ne::platform::gamepad_reading`(構造体)

```cpp
struct gamepad_reading
```

ある時点の状態(遊びを除いて 0〜1 にそろえた値)。スティックは右・上が正

- `bool connected = false` — つながっている
- `u16 buttons = 0` — 押しているボタンのビット
- `glm::vec2 left_stick = glm::vec2( 0.0f )` — 左スティック(-1〜1)
- `glm::vec2 right_stick = glm::vec2( 0.0f )` — 右スティック(-1〜1)
- `float left_trigger = 0.0f` — 左トリガー(0〜1)
- `float right_trigger = 0.0f` — 右トリガー(0〜1)

### `ne::platform::gamepad_state`(構造体)

```cpp
struct gamepad_state : gamepad_reading
```

ゲームスレッドで読むゲームパッドの状態(押した・離したボタンを含む)

- `u16 pressed_buttons = 0` — 前回の read() から押されたボタンのビット
- `u16 released_buttons = 0` — 前回の read() から離されたボタンのビット
- `bool down( gamepad_button b ) const noexcept` — ボタンを押している
- `bool pressed( gamepad_button b ) const noexcept` — このフレームにボタンを押した
- `bool released( gamepad_button b ) const noexcept` — このフレームにボタンを離した

### `ne::platform::gamepad_accumulator`(クラス)

```cpp
class gamepad_accumulator final : non_copyable
```

ゲームパッドの状態を積み上げる。書き込み(読み取り用のスレッド)と read()(ゲームスレッド)を同時に呼んでよい

- `void set( u32 index, const gamepad_reading& reading )` — index のゲームパッドの今の状態を書く
- `gamepad_states read()` — 積み上げた状態を読み、押した・離したを空にする

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 key_count = 256` — キーの数
- `inline constexpr u32 mouse_button_count = 3` — マウスのボタンの数
- `inline constexpr u32 max_gamepads = 4` — ゲームパッドの数の上限
- `using gamepad_states = std::array<gamepad_state, max_gamepads>` — すべてのゲームパッドの状態
- `glm::vec2 apply_stick_deadzone( glm::vec2 raw, float deadzone ) noexcept` — スティックの遊び: 長さが deadzone 以下なら 0、それより外は 0〜1 に引き伸ばす(向きは保つ)
- `float apply_trigger_threshold( float raw, float threshold ) noexcept` — トリガーの遊び: threshold 以下なら 0、それより上は 0〜1 に引き伸ばす

<a id="ne-platform-input_map-h"></a>

## `ne/platform/input_map.h`

入力の割り当て(アクション)。「menu」「move」のような名前に、キー・マウス・ゲームパッドを割り当て、ゲームは名前で聞く。

```cpp
platform::input_actions actions;
actions.set_bindings( platform::parse_input_map( text, "game.ninput" ).bindings );   // ファイル(.ninput)から
actions.bind( "jump", "pad.a" );                                                     // コードから(1 行と同じ書き方)
actions.update( input, gamepads );    // 毎フレーム
if( actions.pressed( "jump" ) ) …     // 押した・離した・押している
glm::vec2 move = actions.axis2( "move" );
```

ファイル(.ninput)は 1 行に 1 つの割り当て: <アクション> <入力> [<修飾> ...]。# から行の終わりはコメント。

```cpp
入力: key.<名前>(a〜z、digit_0〜9、f1〜f12、space、enter、escape、tab、shift、control、alt、backspace、left・right・up・down、
      page_up・page_down・home・end、delete)、mouse.left・right・middle(ボタン)、mouse.delta(移動量。右・下が正)、
      mouse.wheel(奥が正)、pad.<ボタン>(a・b・x・y・start・back・left_shoulder・right_shoulder・left_thumb・right_thumb・
      dpad_up・dpad_down・dpad_left・dpad_right)、pad.left_stick・pad.right_stick(右・上が正)、pad.left_trigger・pad.right_trigger(0〜1)
修飾: +x・-x・+y・-y(2 軸のどこに足すか。2 つの値の入力ならその成分を使う)、+・-(向き)、scale=<数>(掛ける)
```

決まり:

- 押している: どれかのボタンが押されているか、軸の入力の大きさが 0.5 以上。pressed() / released() は前のフレームと比べる(ボタンをこのフレームの中で押して離しても pressed() は true)
- axis() / axis2(): 割り当てを足す。キー・ボタン・スティック・トリガーの分は -1〜1(2 軸は長さ 1 まで。斜めが速くならない)に収め、マウス(移動量・ホイール)の分はそのまま足す(収めると速く動かせない)
- 1 つの値の入力(キー・トリガー・ホイール)を axis2() で使うなら +x などを書く(書かなければ x に足す)。2 つの値の入力(スティック・マウスの移動量)を axis() で使うなら +x・+y で成分を選ぶ(書かなければ x)
- ゲームパッドは既定で全部を合わせる。set_gamepad( 番号 ) で 1 台だけにできる
- 知らないアクションを聞いたら、押していない・0

### `ne::platform::input_kind`(列挙)

```cpp
enum class input_kind : u8
```

アクションに割り当てる入力の種類

- `key` — キー
- `mouse_button` — マウスのボタン
- `mouse_delta` — マウスの移動量
- `mouse_wheel` — マウスのホイール
- `pad_button` — ゲームパッドのボタン
- `pad_left_stick` — 左スティック
- `pad_right_stick` — 右スティック
- `pad_left_trigger` — 左トリガー
- `pad_right_trigger` — 右トリガー

### `ne::platform::input_binding`(構造体)

```cpp
struct input_binding
```

アクションへの入力の割り当て 1 つ(.ninput の 1 行)

- `std::string action` — アクションの名前
- `input_kind kind = input_kind::key` — 入力の種類
- `u16 code = 0` — key・mouse_button・gamepad_button の値
- `int component = -1` — 2 軸の値のどちらを使うか(0 は x、1 は y、-1 は書いていない)
- `float sign = 1.0f` — 軸に足す向き(1 か -1)
- `float scale = 1.0f` — 軸に掛ける倍率
- `u32 line = 0` — ファイルの行の番号

### `ne::platform::input_map_parse_result`(構造体)

```cpp
struct input_map_parse_result
```

parse_input_map() の結果

- `std::vector<input_binding> bindings` — 読めた割り当て
- `u32 errors = 0` — 読めなかった行の数(ログに出す)
- `std::vector<std::string> messages` — 読めなかった行の「ファイル名:行: 理由」(ログにも出す)

### `ne::platform::input_actions`(クラス)

```cpp
class input_actions
```

名前の付いたアクションの状態(毎フレーム update() し、名前で聞く)

- `void set_bindings( std::vector<input_binding> list )` — 割り当てを置き換える(前のフレームの押している状態は、アクションの名前で引き継ぐ)
- `bool bind( std::string_view action, std::string_view source )` — 1 行と同じ書き方で足す("key.w +y" など)。読めなければ false(ログに出す)
- `std::span<const input_binding> bindings() const noexcept` — 今の割り当て
- `void set_gamepad( std::optional<u32> index ) noexcept` — 使うゲームパッド(nullopt ならどれでも)
- `void update( const input_state& input, std::span<const gamepad_state> gamepads )` — このフレームの入力からアクションの状態を求める
- `bool down( std::string_view action ) const noexcept` — アクションの入力を押している
- `bool pressed( std::string_view action ) const noexcept` — このフレームにアクションの入力を押した
- `bool released( std::string_view action ) const noexcept` — このフレームにアクションの入力を離した
- `float axis( std::string_view action ) const noexcept` — アクションの軸の値(-1〜1)
- `glm::vec2 axis2( std::string_view action ) const noexcept` — アクションの 2 軸の値(スティックなど)

### 関数・定数・型の別名・マクロ

- `input_map_parse_result parse_input_map( std::string_view text, std::string_view file_name = "<input>" )` — 入力の割り当てのファイル(.ninput)を読む
- `std::string input_source_name( input_kind kind, u16 code = 0 )` — 入力の名前("key.w"・"pad.left_stick" など。修飾は含まない)。知らないものは空
- `std::string format_input_binding( const input_binding& binding )` — 1 行の入力と修飾の書き方("key.w +y scale=2")。読み直すと同じ割り当てになる
- `std::optional<input_binding> first_pressed_input( const input_state& input, std::span<const gamepad_state> gamepads )` — このフレームに押した(倒した・引いた)入力の 1 つ(エディタの「押して割り当てる」)。キー → マウスのボタン → ゲームパッドの順。スティックとトリガーは 0.5 以上で。無ければ nullopt

<a id="ne-platform-platform-h"></a>

## `ne/platform/platform.h`

プロセス全体の初期化と、ウィンドウメッセージの処理(Win32)。メインスレッドから呼ぶ。

### 関数・定数・型の別名・マクロ

- `result<void> initialize()` — プロセス全体の初期化。最初に一度だけ呼ぶ(Per-Monitor V2 の DPI 対応を有効にする)
- `bool pump_messages( bool wait )` — ウィンドウメッセージを処理する。wait が true なら、メッセージが来るまでスレッドを眠らせてから処理する。WM_QUIT を受け取ったら false を返す。
- `int wait_for_messages_or( std::span<void* const> handles )` — メッセージが来るか、handles(Win32 の HANDLE。スレッドなど)のどれかがシグナル状態になるまで眠る。シグナル状態になったハンドルの番号を返す。メッセージが来たときは -1(pump_messages( false ) で処理する)
- `void request_quit( int exit_code = 0 )` — プロセスを終える(WM_QUIT を送る。メッセージの処理が終わる)
- `std::filesystem::path executable_directory()` — 実行ファイルがあるフォルダ
- `result<std::vector<std::byte>> read_file( const std::filesystem::path& path )` — ファイルの中身をすべて読み込む
- `std::filesystem::path user_data_directory()` — ユーザーごとの ne のデータのフォルダ(Windows では %LOCALAPPDATA%\ne。無ければ作らない。分からなければ空)
- `std::string ui_language()` — OS の UI の言語(BCP 47。"ja-JP" など)。分からなければ "en"
- `void show_error( std::string_view title, std::string_view body )` — 続けられない誤りを人に見せる(Windows ではメッセージボックス。閉じるまで呼んだスレッドを止める)。コンソールの無い実行ファイルでも分かるように、app::run() が起動に失敗したときと、実行中の誤りで止まったときに使う

<a id="ne-platform-title_bar-h"></a>

## `ne/platform/title_bar.h`

自分で描くタイトルバー(window_desc::custom_title_bar)の当たり判定。

UI が並べた結果(帯の高さ、最小化・最大化・閉じるのボタン、帯の中で UI として押せる所)を title_bar_layout にして window::set_title_bar_layout() に渡すと、メインスレッドが WM_NCHITTEST でこれを読み、帯の空いた所は Windows のタイトルバー(ドラッグ、ダブルクリックで最大化、右クリックのメニュー)として扱う。分け方は classify_title_bar_point()(Win32 を使わないのでテストできる)。

### `ne::platform::pixel_rect`(構造体)

```cpp
struct pixel_rect
```

クライアント領域の物理ピクセルの四角([left, right) × [top, bottom))

- `i32 left = 0` — 左端(含む)
- `i32 top = 0` — 上端(含む)
- `i32 right = 0` — 右端(含まない)
- `i32 bottom = 0` — 下端(含まない)
- `bool empty() const noexcept` — 幅か高さが 0
- `bool contains( i32 x, i32 y ) const noexcept` — 点 (x, y) を含む

### `ne::platform::title_bar_layout`(構造体)

```cpp
struct title_bar_layout
```

自分で描くタイトルバーの当たり判定の配置(ボタン・つまむ所)

- `i32 height = 0` — タイトルバーの帯の高さ(クライアント領域の上端から。物理ピクセル)
- `pixel_rect minimize` — 最小化のボタンの場所(空ならボタンが無い)
- `pixel_rect maximize` — 最大化・元に戻すのボタンの場所(空ならボタンが無い。Windows 11 のスナップレイアウトが出る)
- `pixel_rect close` — 閉じるボタン
- `std::vector<pixel_rect> interactive` — 帯の中で UI として扱う所(タブ、メニューなど。ドラッグでウィンドウを動かさない)

### `ne::platform::title_bar_hit`(列挙)

```cpp
enum class title_bar_hit : u8
```

タイトルバーの当たり判定の結果

- `client` — UI(帯の外、帯の中の UI、最小化・閉じるのボタンも UI として押す)
- `caption` — 帯の空いた所(Windows のタイトルバーとして扱う。ドラッグで動かす)
- `minimize` — 最小化のボタン
- `maximize` — 最大化のボタン
- `close` — 閉じるボタン
- `top` — 上の縁(ドラッグで大きさを変える)
- `top_left` — 左上の角(大きさを変える)
- `top_right` — 右上の角(大きさを変える)

### 関数・定数・型の別名・マクロ

- `constexpr title_bar_hit classify_title_bar_point( const title_bar_layout& layout, i32 x, i32 y, i32 width, i32 resize_border ) noexcept` — クライアント領域の点を分ける。width はクライアント領域の幅、resize_border は上の縁の太さ(最大化しているときは 0。左右と下の縁はクライアント領域の外にあり、Windows が判定する)

<a id="ne-platform-window-h"></a>

## `ne/platform/window.h`

Win32 のウィンドウ(platform::window): 作成、大きさ・最小化・閉じる要求、入力、タイトルバー。

### `ne::platform::window_desc`(構造体)

```cpp
struct window_desc
```

ウィンドウを作る設定

- `std::string_view title = "ne"` — タイトル
- `u32 width = 1280` — クライアント領域の幅(DPI によらない論理ピクセル)
- `u32 height = 720` — クライアント領域の高さ(DPI によらない論理ピクセル)
- `bool resizable = true` — 大きさを変えられる
- `bool custom_title_bar = false` — タイトルバーを自分で描く(標準のタイトルバーと上の枠を消し、クライアント領域を上端まで広げる。左右と下の縁、影、角の丸みは Windows のまま)。帯の当たり判定は set_title_bar_layout() で渡す
- `bool fullscreen = false` — 全画面で作る(set_fullscreen()。width と height は、全画面をやめたときの大きさ)
- `void* owner = nullptr` — 所有者のウィンドウ(HWND。native_handle())。あれば持ち物になる: 所有者より手前に出て、所有者を最小化すると一緒に隠れ、タスクバーには出ない(ツールウィンドウ。app::sub_windows)
- `bool visible = true` — false なら作っても出さない(show() で出す)。最初の絵を Present してから出すと、作った直後の白い画面が見えない
- `bool accept_files = false` — エクスプローラーからファイルを落とせる(input_state::file_drops。エディタ)

### `ne::platform::text_input_area`(構造体)

```cpp
struct text_input_area
```

Win32 ウィンドウ。メインスレッドで作成・破棄し、メッセージもメインスレッドで処理する。GWLP_USERDATA に自身のポインタを保持するので、コピーもムーブもできない。

状態の取得(サイズ、最小化、閉じる要求、リサイズ・再描画の通知)、read_input() と set_title() は、どのスレッドからでもよい(ゲームスレッドや描画スレッドがメインスレッドを待たずに読めるようにする)。文字の入力の位置(クライアント領域の物理ピクセル。キャレットの四角)

- `i32 x = 0` — 左上の x(クライアント座標)
- `i32 y = 0` — 左上の y
- `i32 width = 0` — 幅
- `i32 height = 0` — 高さ

### `ne::platform::window`(クラス)

```cpp
class window final : non_copyable
```

Win32 のウィンドウ

- `static result<std::unique_ptr<window>> create( const window_desc& desc )` — ウィンドウを作る(メインスレッド)
- `void* native_handle() const noexcept` — Win32 のウィンドウのハンドル(HWND)

#### `size`(構造体)

```cpp
struct size
```

クライアント領域のサイズ(物理ピクセル)。幅と高さは同じ時点の値の組で読める

- `u32 width = 0` — 幅(物理ピクセル)
- `u32 height = 0` — 高さ(物理ピクセル)

- `size client_size() const noexcept` — クライアント領域の大きさ(幅と高さの組)
- `u32 width() const noexcept` — クライアント領域の幅(物理ピクセル)
- `u32 height() const noexcept` — クライアント領域の高さ(物理ピクセル)
- `float dpi_scale() const noexcept` — DPI の倍率(96 dpi で 1)
- `bool minimized() const noexcept` — 最小化している
- `bool visible() const noexcept` — 表示している(show() したか、作ったときに出した)
- `bool maximized() const noexcept` — 最大化している
- `bool active() const noexcept` — アクティブ(前面で、入力を受け取っている)
- `bool close_requested() const noexcept` — 閉じる要求があった
- `bool consume_resize() noexcept` — 前回の呼び出し以降にサイズが変わったら true を返し、状態をクリアする
- `bool consume_redraw() noexcept` — 再描画が必要なら true を返し、状態をクリアする
- `input_state read_input()` — 前回の呼び出しからのキーボードとマウスの入力(ne/platform/input.h)。マウスの移動量は Raw Input の値、カーソルの位置はクライアント領域の物理ピクセル。ボタンを押している間はマウスをキャプチャするので、ドラッグがウィンドウの外へ出ても続く
- `bool wait_for_events( std::chrono::milliseconds timeout )` — 前の read_input() の後に入力か、大きさの変化・閉じる要求・再描画の要求があるまで(最大 timeout)待つ。あれば true。描かないフレームが続く間(app::run())、ゲームスレッドを眠らせる
- `void set_cursor( cursor_shape shape )` — カーソルの形(クライアント領域の上にあるとき)。どのスレッドからでもよい(メインスレッドへ送って反映する)
- `cursor_shape cursor() const noexcept` — 今のカーソルの形
- `void set_text_input( bool enabled, const text_input_area& area = {} )` — 文字の入力(IME)。enabled の間だけ IME を使えるようにし(既定は無効。ゲームの操作で IME のウィンドウが出ないように)、変換の候補ウィンドウを area(キャレット)の近くに出す。変換中の文字列は自分で描く(input_state::composition)。どのスレッドからでもよい(変わったときだけメインスレッドへ送る)
- `void cancel_composition()` — IME の変換中の文字列を捨てる。変換中のままフォーカスがほかの入力フィールドへ移ったときに呼ぶ(text_field::committed_composition()。元のフィールドに確定済みなので、IME に残ったものを次のフィールドに入れない)。次の read_input() からは変換中の文字列が無い。どのスレッドからでもよい
- `void wake()` — 再描画を求め、メッセージを待って眠っているメインスレッドを起こす(どのスレッドからでもよい。ゲームパッドの状態が変わったときなど、ウィンドウのメッセージ以外のイベントで使う)
- `void forward_wake_to( window& other ) noexcept` — このウィンドウの入力で other の wait_for_events() も起こす(ツールウィンドウ。other はこちらより長く生きること)
- `void set_title( std::string_view title )` — UTF-8。メインスレッド以外から呼んだ場合は、メインスレッドへ送って非同期に反映する(SetWindowText はウィンドウのスレッドの応答を待つため、描画スレッドから直接呼ぶとデッドロックしうる)
- `void set_fullscreen( bool enabled )` — 全画面: 枠を消して、今いるモニターいっぱいに広げる(枠の無いウィンドウ。モニターの解像度は変えず、ほかのウィンドウへすぐ移れる)。やめると、前の位置と大きさ(最大化していたならその状態)に戻る。どのスレッドからでもよい。クライアント領域の大きさは少し後に変わる(consume_resize())
- `bool fullscreen() const noexcept` — 全画面にしているか(最後に求めた状態)
- `void set_custom_title_bar( bool enabled )` — --- タイトルバーを自分で描く(platform/title_bar.h) ---実行中に切り替えてよい(クライアント領域の大きさが変わる)。どのスレッドからでもよい
- `bool custom_title_bar() const noexcept` — 自分で描くタイトルバーを使う
- `void set_title_bar_layout( const title_bar_layout& layout )` — 帯の当たり判定(UI を並べた後に毎フレーム渡してよい。変わったときだけコピーする)。メインスレッドは WM_NCHITTEST でコピーしたものを読む(ほかのスレッドを待たない)。まだ渡していなければ、上端の標準のタイトルバーの高さを帯とみなす
- `void minimize()` — 最小化する(この下のボタンの操作は、どのスレッドから呼んでもよい)
- `void toggle_maximize()` — 最大化と、元の大きさに戻すを切り替える
- `void bring_to_front()` — 最小化していれば戻し、前面に出す
- `void show()` — window_desc::visible が false で作ったものを出す(出ていれば何もしない)
- `void request_close()` — close_requested() を true にする(×と同じ)
- `void clear_close_request()` — close_requested() を false に戻す(app::run() が、アプリが閉じないと答えたとき)
- `std::intptr_t handle_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )` — ウィンドウプロシージャから呼ばれる(内部用)
