# ui — UI(保持型の document・nui・nss)

保持型の UI。ゲームの画面の UI と、エディタの UI の両方を、これで作る。描くのは描画の機能 `ne.ui`。

- **document**: 要素の木。レイアウト(CSS の Flexbox と Grid の一部)を求め、`draw_list` に描き、当たり判定をする(`document.h`)。変わった部分木だけを並べ直し、描き直す。
- **スタイル**: 見た目は `.nss`(CSS の一部。クラスと状態)に書き、構造は `.nui`(`markup.h`)に書く。CSS で書けても nss で対応していないものは、読むときに知らせる(`style_sheet.h`)。
- **入力**: `interaction` が document への入力(ポインタ・キーボード・ゲームパッド)をイベントにする。ウィンドウに UI がいくつもあるときは、`ui_root` がポインタとキーボードをどの UI に渡すかを決め、ポップアップのレイヤーを持つ。
- **ウィジェット**: 入力フィールド(`text_field.h`)、チェックボックス・数のフィールド・ドロップダウン・スライダー・進み具合の棒(`widgets.h`)、ツールチップ(`tooltip.h`)、メニュー(`context_menu.h`・`menu_bar.h`)、ドッキング(`dock.h`)、長い一覧の仮想化(`virtual_list.h`・`virtual_grid.h`)。ウィジェットは作るときに document と interaction を受け取り、毎フレーム `process()` を呼ぶ。
- **文字**: シェーピング・フォールバック・折り返しは `text.h`。フォントの系統と言語は `font_library.h`、翻訳は `string_table.h` と `localization.h`(`.nui` に `@キー`)。
- **3D の中の UI**: `world_panel.h` と `world_ui.h`。
- **デバッグ用**: 即時型の UI(`immediate.h`)。

スレッド: ゲームスレッドで使い、描画スレッドへは `paint()` した `draw_list` を渡す。

## ヘッダー

- [`ne/ui/bezier.h`](#ne-ui-bezier-h) — ベジェ曲線の計算
- [`ne/ui/context_menu.h`](#ne-ui-context_menu-h) — 右クリックのメニュー
- [`ne/ui/dock.h`](#ne-ui-dock-h) — ドッキング(パネルの分割とタブ)
- [`ne/ui/document.h`](#ne-ui-document-h) — UI の要素の木(保持型)
- [`ne/ui/draw_list.h`](#ne-ui-draw_list-h) — UI の描画命令の一覧
- [`ne/ui/font.h`](#ne-ui-font-h) — フォントのアセット(.nfont)
- [`ne/ui/font_library.h`](#ne-ui-font_library-h) — フォントの系統と言語
- [`ne/ui/icons.h`](#ne-ui-icons-h) — 線で描くアイコン(組み込みのものと、アプリが足すもの)
- [`ne/ui/immediate.h`](#ne-ui-immediate-h) — 即時型の UI(デバッグ用)
- [`ne/ui/interaction.h`](#ne-ui-interaction-h) — document への入力とイベント
- [`ne/ui/localization.h`](#ne-ui-localization-h) — .nui の文字の翻訳
- [`ne/ui/markup.h`](#ne-ui-markup-h) — 要素の木のファイル(.nui)を読む
- [`ne/ui/markup_widgets.h`](#ne-ui-markup_widgets-h) — .nui に書いた入力のウィジェットを、変数とつなぐ
- [`ne/ui/menu_bar.h`](#ne-ui-menu_bar-h) — メニューバー
- [`ne/ui/plot.h`](#ne-ui-plot-h) — 点の多い波形の最小・最大を段に分けて求める(グラフの描画用)
- [`ne/ui/render_feature.h`](#ne-ui-render_feature-h) — UI を描く描画の機能(ne.ui)
- [`ne/ui/repeat_timer.h`](#ne-ui-repeat_timer-h) — 押し続けたときの繰り返しの時計
- [`ne/ui/rich_text.h`](#ne-ui-rich_text-h) — リッチテキスト(タグからスタイルへ)
- [`ne/ui/split_view.h`](#ne-ui-split_view-h) — 区画の間の線をドラッグして大きさを変えるウィジェット
- [`ne/ui/string_table.h`](#ne-ui-string_table-h) — ゲームの UI の文字の表(.ntxt)
- [`ne/ui/style.h`](#ne-ui-style-h) — UI の要素のスタイル
- [`ne/ui/style_sheet.h`](#ne-ui-style_sheet-h) — スタイルシート(クラスと状態の規則)
- [`ne/ui/text.h`](#ne-ui-text-h) — 文字列を並べる(シェーピング・折り返し)
- [`ne/ui/text_field.h`](#ne-ui-text_field-h) — 文字の入力フィールド
- [`ne/ui/title_bar.h`](#ne-ui-title_bar-h) — 自分で描くタイトルバーの UI
- [`ne/ui/confirm_dialog.h`](#ne-ui-confirm_dialog-h) — 答えるまでほかを操作させない、確かめる窓
- [`ne/ui/tooltip.h`](#ne-ui-tooltip-h) — 要素の説明を近くに出すツールチップ
- [`ne/ui/ui_root.h`](#ne-ui-ui_root-h) — 1 つのウィンドウの UI をまとめる調停役
- [`ne/ui/virtual_grid.h`](#ne-ui-virtual_grid-h) — 同じ大きさのセルの長い一覧の仮想化
- [`ne/ui/virtual_list.h`](#ne-ui-virtual_list-h) — 高さの違う項目の長い一覧の仮想化
- [`ne/ui/virtual_slots.h`](#ne-ui-virtual_slots-h) — 仮想化した一覧の要素の表
- [`ne/ui/widgets.h`](#ne-ui-widgets-h) — 小さな入力のウィジェット
- [`ne/ui/world_panel.h`](#ne-ui-world_panel-h) — 3D 空間に置く UI の板
- [`ne/ui/world_ui.h`](#ne-ui-world_ui-h) — 3D 空間の UI の板の system

<a id="ne-ui-bezier-h"></a>

## `ne/ui/bezier.h`

ベジェ曲線の計算(CPU)。draw_list::add_bezier() / add_quadratic() が描くのと同じ曲線。

- 点・向き・曲線を囲む四角・長さ、点から一番近い所(エディタで乗っている線を選ぶ)、折れ線にする。
- to_quadratics(): 3次曲線を、誤差 tolerance 以下の2次曲線のつながりに分ける(draw_list が描くときに使う。2次曲線までの距離はピクセルシェーダーで閉じた式で求められる)。

### `ne::ui::quadratic_bezier`(構造体)

```cpp
struct quadratic_bezier
```

2次のベジェ曲線(p0 → p2。p1 は制御点)

- `glm::vec2 p0 = glm::vec2( 0.0f )` — 始点
- `glm::vec2 p1 = glm::vec2( 0.0f )` — 制御点
- `glm::vec2 p2 = glm::vec2( 0.0f )` — 終点
- `glm::vec2 point( float t ) const noexcept` — t(0〜1)の点
- `glm::vec2 derivative( float t ) const noexcept` — t の点の接線(微分)
- `float length() const noexcept` — 長さ(ガウス・ルジャンドルの 5 点で求める)

### `ne::ui::cubic_bezier`(構造体)

```cpp
struct cubic_bezier
```

3次のベジェ曲線(p0 → p3。p1・p2 は制御点)

- `glm::vec2 p0 = glm::vec2( 0.0f )` — 始点
- `glm::vec2 p1 = glm::vec2( 0.0f )` — 1 つ目の制御点
- `glm::vec2 p2 = glm::vec2( 0.0f )` — 2 つ目の制御点
- `glm::vec2 p3 = glm::vec2( 0.0f )` — 終点
- `glm::vec2 point( float t ) const noexcept` — t(0〜1)の点
- `glm::vec2 derivative( float t ) const noexcept` — t の点の接線(微分)
- `glm::vec2 tangent( float t ) const noexcept` — t の点での長さ 1 の向き(制御点が重なっていても、次の点への向きを返す)
- `rect bounds() const noexcept` — 曲線を囲む一番小さい四角(制御点ではなく、曲線そのものを囲む)
- `float length() const noexcept` — 長さ(近似)
- `cubic_bezier part( float t0, float t1 ) const noexcept` — [t0, t1] の部分の曲線

### `ne::ui::bezier_hit`(構造体)

```cpp
struct bezier_hit
```

点から曲線までの一番近い所

- `float distance = 0.0f` — 点から曲線までの距離
- `float t = 0.0f` — 曲線の上の位置(0〜1)
- `glm::vec2 point = glm::vec2( 0.0f )` — 一番近い点

### 関数・定数・型の別名・マクロ

- `bezier_hit closest_point( const cubic_bezier& curve, glm::vec2 p ) noexcept` — 点に一番近い所(曲線を 32 に分けて近い所を探し、ニュートン法で詰める)
- `bezier_hit closest_point( const quadratic_bezier& curve, glm::vec2 p ) noexcept` — 点から 2 次のベジェ曲線までの一番近い所
- `u32 quadratic_count( const cubic_bezier& curve, float tolerance, u32 max_count = 32 ) noexcept` — 誤差 tolerance 以下の2次曲線のつながり(t を等しく分ける。最大 max_count 本)。返すのは本数
- `void to_quadratics( const cubic_bezier& curve, u32 count, std::span<quadratic_bezier> out ) noexcept` — 3 次のベジェ曲線を count 本の 2 次の曲線で近似する
- `void flatten( const cubic_bezier& curve, float tolerance, std::vector<glm::vec2>& out )` — 誤差 tolerance 以下の折れ線(始点と終点を含む)を out の後ろに足す
- `cubic_bezier horizontal_wire( glm::vec2 from, glm::vec2 to, float min_reach = 40.0f ) noexcept` — ノードエディタの線: from(出力)から to(入力)へ、両端で横向きの接線(強さは横の距離の半分。近ければ min_reach)

<a id="ne-ui-context_menu-h"></a>

## `ne/ui/context_menu.h`

ui::context_menu: 右クリックのメニュー(エンジンの UI で描く)。ui::ui_root のポップアップのレイヤー(一番手前の document)に出す。開いている間のポインタ・キーボードは ui_root がポップアップのレイヤーに渡し、外を押したら ui_root が閉じる。

```cpp
ui::context_menu menu( root );
if( const auto request = ui.context_requested( card ) )                  // 右クリック・Shift+F10・アプリケーションキー
{
    menu.open( { menu_item::action( use, "使う" ), menu_item::divider(), menu_item::action( drop, "捨てる", "Del" ) }, *request );
}
menu.process();   // root.begin_frame() の後
if( const auto id = menu.selected() ) { ... }
// 並べる・置き直すのは root.end_frame()
```

- 項目: 文字、ショートカットの表示(右に薄く。表示だけ)、使えない、チェック(左にマーク)、区切り線、子のメニュー(入れ子)。
- 置き方: 開いた位置の右下。画面からはみ出す向きは反対側(左・上)へ。それでも入らなければ高さを縮めてスクロールする。子のメニューは所有者の行の右(入らなければ左)に、行の上端に揃えて出す。
- マウス: 乗ると強調し、離すと選ぶ(左・右のどちらのボタンでも。Windows と同じ)。子のメニューは submenu_delay 秒乗ると開き(押せばすぐ)、別の行へ動かすと強調はすぐ移り、子のメニューは submenu_close_delay 秒たってから閉じる。開いた子のメニューへ斜めに動かしている間(前のフレームのカーソルと子のメニューの近い辺の2つの角の三角形の中を進んでいる間)は、途中の行に触れても切り替えない(安全な三角形)。三角形の中で止まったら、そこから submenu_close_delay 秒で切り替える。
- キーボード(一番奥のメニュー): ↑↓ は区切り線と使えない項目を飛ばして回る、Home / End、→ で子のメニューを開いて先頭へ、← で子のメニューを閉じる、Enter / Space で決める(子のメニューなら開く)、Esc で1段戻る(一番外なら閉じる)。ゲームパッド: 十字キー・左スティック(押し続けると繰り返す)、A で決める、B で戻る。キーボードで開いた(source が keyboard / gamepad)なら先頭の項目を選んだ状態で出す。
- 閉じる: 選ぶ、外を押す(どの UI の上でも)、Esc。外を押した操作は、そのまま下の UI にも届く(ボタンを押す・別の所で右クリックして開き直す。context_menu_style::block_outside なら閉じるだけ)。メニューを出した UI のフォーカスは元の要素のまま。
- アクセスキー: 文字の "&F" の F(Windows と同じ。"&&" は & そのもの)。開いている間に文字キーを押すと、その字の項目を決める(同じ字が2つ以上なら順に選ぶだけ)。アクセスキーの無い項目は、先頭の字が同じ項目を順に選ぶ(英数字だけ)。下線はキーボード・ゲームパッドで開いたとき(か set_show_access_keys)だけ出す。
- 見た目: 組み込みのスタイルシート(builtin_style()。ポップアップのレイヤーのウィジェットのレイヤーに足す)。アプリは ui_root::add_style_sheet() で同じクラスの規則を足して変える(同じ詳しさならアプリが勝つ)。クラス menu(パネル)、menu-item(行。子のメニューを持てば submenu。状態 :selected(強調)・:disabled・:checked)、menu-separator、menu-mark(チェックのマーク。文字の色で描く)、menu-label、menu-shortcut、menu-arrow(子のメニューのマーク。文字の色)。直接書くのは位置・開く演出・スクロールバーだけ。開くときは open_time 秒で薄い・少し小さい状態から広がる。

### `ne::ui::access_label`(構造体)

```cpp
struct access_label
```

項目の文字のアクセスキー("ファイル(&F)" → 文字 "ファイル(F)"、下線付きのスタイル "ファイル(<u>F</u>)"、キー 'F')

- `std::string text` — & を除いた文字列
- `std::string markup` — アクセスキーの字に下線を付けたリッチテキスト(ne/ui/rich_text.h。無ければ text をスタイルの形にしたもの)
- `u32 key = 0` — アクセスキー(大文字の英字か数字。無ければ 0)

### `ne::ui::menu_item`(構造体)

```cpp
struct menu_item
```

メニューの項目 1 つ(動作・チェック・子のメニュー・区切り)

- `u32 id = 0` — 選んだときに context_menu::selected() が返す
- `std::string label` — 表示する文字
- `std::string shortcut` — 右に薄く出すショートカットの文字(表示だけ。キーは呼ぶ側が扱う)
- `bool enabled = true` — 選べる
- `bool checked = false` — チェックしている(左にマークを出す)
- `bool separator = false` — 区切り線にする(ほかの値は使わない)
- `std::vector<menu_item> children` — 子のメニューの項目(あれば子のメニューを開く。id は使わない)
- `static menu_item action( u32 item_id, std::string item_label, std::string item_shortcut = {}, bool is_enabled = true )` — 動作の項目を作る
- `static menu_item check( u32 item_id, std::string item_label, bool is_checked, bool is_enabled = true )` — チェックの項目を作る
- `static menu_item submenu( std::string item_label, std::vector<menu_item> child_items, bool is_enabled = true )` — 子のメニューを開く項目を作る
- `static menu_item divider()` — 区切りを作る
- `bool has_submenu() const noexcept` — 子のメニューがある
- `bool selectable() const noexcept` — 選べる(有効で区切りでない)

### `ne::ui::context_menu_style`(構造体)

```cpp
struct context_menu_style
```

動き(見た目は組み込みのスタイルシート context_menu::builtin_style() と、アプリのスタイルシートの規則)

- `float edge_margin = 6.0f` — 画面の端から空ける幅(論理ピクセル)
- `float submenu_delay = 0.3f` — 子のメニューを開くまでの時間(秒)
- `float submenu_close_delay = 0.15f` — 別の行へ動かしてから子のメニューを閉じるまで(秒。Windows と同じく少し残す)
- `float open_time = 0.12f` — 開くときのアニメーションの時間(秒。0 ならすぐ)
- `float repeat_delay = 0.35f` — ゲームパッドの十字キー・左スティックを押し続けたとき、繰り返し始めるまでの時間(秒)
- `float repeat_interval = 0.1f` — キーを押し続けたときに次の項目へ進む間隔(秒)
- `bool block_outside = false` — 外を押したら閉じるだけで、下の要素には届けない

### `ne::ui::context_menu`(クラス)

```cpp
class context_menu final : public ui_popup, public document_component, non_copyable
```

右クリックのメニュー(ui_root のポップアップのレイヤーに出す)

- `explicit context_menu( ui_root& root, const context_menu_style& style = {} )` — ui_root を受け取って作る
- `void open( std::vector<menu_item> items, glm::vec2 position, input_source source = input_source::pointer, const rect& avoid = {} )` — position は物理ピクセル(画面の左上が原点)。開いていれば閉じてから開く avoid を渡すと、その四角(メニューバーの項目など)に重ならないよう、入らなければその上に出す
- `void open( std::vector<menu_item> items, const event& request )` — メニューを開く(request は右クリックなどのイベント。位置を決める)
- `void set_active_item( u32 item_id )` — 開いているメニューの、id の項目を選んだ状態にする(キーで開いたドロップダウンを、今の値から始める)。無いか使えない項目なら何もしない
- `void set_items( std::vector<menu_item> items )` — 開いている間に中身を替える(同じなら何もしない。違えば作り直し、子のメニューは閉じる)
- `void close()` — 閉じる
- `bool is_open() const noexcept` — 開いている
- `void process()` — 1 フレーム: ui_root::begin_frame() の後に呼ぶ(選んだ・キー。入力はポップアップのレイヤーのもの)
- `std::optional<u32> selected() const noexcept` — このフレームに選んだ項目の id(無ければ無し)
- `int horizontal_request() const noexcept` — このフレームに、一番外のメニューで ← を押した(-1)か、子のメニューの無い項目で → を押した(+1)。メニューバーが隣へ移る
- `void set_show_access_keys( bool show ) noexcept` — アクセスキーの下線を出す(次に開くときから。キーボード・ゲームパッドで開けば出す)
- `bool dismissed() const noexcept` — このフレームに、選ばずに閉じた(外を押した・Esc)
- `bool dismissed_outside() const noexcept` — 外を押して閉じた(ui_root が閉じた)
- `bool animating() const noexcept` — 開閉のアニメーション中
- `bool contains( glm::vec2 point ) const noexcept` — 点(物理ピクセル)がメニューのパネルの上(直前のレイアウト)
- `const document& doc() const noexcept` — メニューを描く document
- `bool popup_open() const noexcept override` — 開いている(ui_popup の実装)
- `void popup_dismiss() override` — 外を押したなどで閉じる(ui_root が呼ぶ)
- `bool popup_blocks_outside() const noexcept override` — 開いている間、後ろの UI を押させない
- `bool popup_animating() const noexcept override` — アニメーション中
- `static const style_sheet& builtin_style()` — 組み込みの見た目(初めて使うときに1回だけ読む。読んだ後は書き換えない)
- `node panel( std::size_t level ) const noexcept` — level 段目の子のメニューのパネル
- `node row( std::size_t level, std::size_t index ) const noexcept` — level 段目の index 番目の行
- `int active( std::size_t level ) const noexcept` — level 段目の選んでいる行(無ければ -1)
- `node layer() const noexcept` — メニューを置くレイヤーの要素

### 関数・定数・型の別名・マクロ

- `access_label parse_access_label( std::string_view label )` — ラベルの「&文字」から、アクセスキーとそれを外した文字を取り出す

<a id="ne-ui-dock-h"></a>

## `ne/ui/dock.h`

ドッキング: パネルを左右・上下に分けて並べ、同じ場所のパネルはタブにまとめる。

- ui::dock_layout: 配置の木(データだけ。描かない、入力も読まない)。節は「分割」(左右か上下、1 つ目の割合、子 2 つ)か「タブの集まり」(パネルの名前の並びと、選んでいるタブ)。パネルは名前(英小文字・数字・_ . -)で呼ぶ。文字列に保存して読める。
- ui::dock_space: 配置を ui::document に描き、タブを押して選ぶ・ドラッグで動かす・境界線で大きさを変える・× で閉じる。パネルの中身はアプリが add_panel() の返す要素に作る(配置が変わっても中身の要素は消さずに動かす)。3D の画面のように要素でない中身は content_bounds() の四角に描く。

```cpp
ui::dock_space dock( doc, input, parent );
const ui::node inspector = dock.add_panel( "inspector", "インスペクタ" );   // 中身を inspector の子に作る
ui::dock_layout layout;
layout.dock( "scene", ui::dock_layout::none, ui::dock_side::center );
layout.dock( "inspector", ui::dock_layout::none, ui::dock_side::right, 0.25f );
dock.set_layout( std::move( layout ) );
// 毎フレーム: input.process() の後(入力は作るときに渡した interaction から読む)
dock.process();
if( dock.changed() ) { save( dock.saved_layout().save() ); }
```

開いたファイルのように後から足して消すパネルは add_panel( id, title, { .confirm_close = true, .saved = false } ) で足し、show_beside()で出す。× は close_requests() に出るので、確認してから remove_panel() する。

ドラッグして落とす先: パネルの中身の上下左右の端(edge_zone の割合)はその側に分けて入れる、真ん中はタブとして足す、タブの列はその位置にタブとして入れる、全体の端(root_edge)は全体を分けて入れる。落とすと入る所を半透明の四角で見せる。Esc でやめる。見た目は組み込みのスタイルシート(builtin_style()。背景はパネルの中身とタブの列だけに塗る: 中身を透明にすると後ろが見える)。クラス: dock-space、dock-split(.horizontal / .vertical)、dock-splitter、dock-group、dock-tabs、dock-tab(.active。乗ると :hover)、dock-tab-title、dock-tab-close、dock-body、dock-panel、dock-preview。

スレッド: ゲームスレッドで使う。

### `ne::ui::dock_side`(列挙)

```cpp
enum class dock_side : u8
```

パネルを置く向き

- `left` — 左
- `right` — 右
- `top` — 上
- `bottom` — 下
- `center` — タブとして足す(真ん中)

### `ne::ui::dock_layout`(クラス)

```cpp
class dock_layout
```

ドッキングの配置(分割の木とタブの集まり。文字に保存できる)

- `using node_id = u32` — ノードの番号
- `static constexpr node_id none = ~0u` — 無いノードを表す番号

#### `node_kind`(列挙)

```cpp
enum class node_kind : u8
```

ノードの種類

- `split` — 分割
- `tabs` — タブの集まり

#### `dock_node`(構造体)

```cpp
struct dock_node
```

木のノード 1 つ

- `node_kind kind = node_kind::tabs` — 種類
- `node_id parent = none` — 親のノード
- `bool vertical = false` — 分割 false: 左右に並べる、true: 上下に並べる
- `float ratio = 0.5f` — 1 つ目(左・上)の大きさの割合
- `node_id first = none` — 1 つ目の子のノード(分割のとき)
- `node_id second = none` — 2 つ目の子のノード(分割のとき)
- `std::vector<std::string> panels` — タブの集まりのとき: パネルの名前(タブの順)
- `u32 active = 0` — 選んでいるタブ

#### `placement`(構造体)

```cpp
struct placement
```

閉じたパネルを戻す所(remove() が返す): neighbor のある集まりから depth 段上の節(隣にあった部分木)の side に share の割合で(center ならその集まりにタブとして)。beside() で節を引く

- `std::string neighbor` — 隣にあったパネル
- `dock_side side = dock_side::center` — 置く向き
- `float share = 0.5f` — 分ける割合
- `u32 depth = 0` — 何段上のノードか

- `static constexpr float min_ratio = 0.05f` — 分ける割合の下限
- `static constexpr float max_ratio = 0.95f` — 分ける割合の上限
- `bool empty() const noexcept` — パネルが無い
- `node_id root() const noexcept` — ルートのノード
- `const dock_node& at( node_id id ) const noexcept` — id のノード
- `bool alive( node_id id ) const noexcept` — ノードが生きている
- `node_id group_of( std::string_view panel ) const noexcept` — パネルがいるタブの集まり(無ければ none)
- `bool contains( std::string_view panel ) const noexcept` — パネルがある
- `std::vector<std::string> panels() const` — パネルの名前を木の順に返す(左・上から)
- `std::vector<node_id> groups() const` — タブの集まりのノードを木の順に返す
- `std::string_view active_panel( node_id group ) const noexcept` — タブの集まりの選んでいるパネル
- `bool is_active( std::string_view panel ) const noexcept` — パネルが、自分の集まりで選ばれている(見えている)
- `node_id beside( const placement& where ) const noexcept` — placement の節(neighbor が無ければ none)
- `bool dock( std::string_view panel, node_id target, dock_side side, float share = 0.5f )` — panel を target(節。none なら全体。center のときはタブの集まり)の side に入れる。share は新しい側の割合。center ならタブとして最後に足して選ぶ。panel が既にあれば動かす(自分 1 つだけの集まりの端には動かせない: 何もしない)。名前が使えなければ何もせず false
- `bool insert_tab( std::string_view panel, node_id group, std::size_t index )` — タブとして group の index の前に入れて選ぶ(同じ集まりの中なら並べ替え)
- `std::optional<placement> remove( std::string_view panel )` — 外す(集まりが空になれば分割を畳む)。戻す所を返す(最後の 1 つなら無し)
- `void activate( std::string_view panel )` — パネルを選ぶ
- `void set_ratio( node_id split, float ratio )` — 分割の割合を変える(min_ratio〜max_ratio に収める)
- `std::string save() const` — 保存: "(split h 0.2 (tabs 0 hierarchy) (tabs 1 scene game))"。空なら ""
- `static result<dock_layout> load( std::string_view text )` — 文字から配置を読む
- `static bool valid_name( std::string_view panel ) noexcept` — パネルの名前として使える

### `ne::ui::dock_panel_options`(構造体)

```cpp
struct dock_panel_options
```

パネルごとの扱い(add_panel())

- `bool closable = true` — タブに × を出す
- `bool confirm_close = false` — × ですぐ閉じず、close_requests() に出す(アプリが確認して remove_panel() / hide())
- `bool saved = true` — saved_layout() に入れる(開いたファイルのように、次に起動したときに無いものは false)

### `ne::ui::dock_space_options`(構造体)

```cpp
struct dock_space_options
```

ドッキングの設定(タブの高さ・線の太さなど)

- `float tab_height = 28.0f` — タブの列の高さ(論理ピクセル)
- `float splitter = 5.0f` — 境界線の当たり判定の太さ(論理ピクセル。線は 1px で描く)
- `float min_size = 80.0f` — 境界線のドラッグで縮められる最小の大きさ(論理ピクセル)
- `float edge_zone = 0.25f` — ドラッグでパネルの端とみなす範囲(パネルの大きさに対する割合)
- `float root_edge = 24.0f` — ドラッグで全体の端とみなす幅(論理ピクセル)
- `float root_share = 0.25f` — 全体の端に落としたときに分ける割合

### `ne::ui::dock_space`(クラス)

```cpp
class dock_space final : non_copyable
```

ドッキングのウィジェット: パネルを分けて並べ、タブにまとめる。タブをドラッグして動かす

- `dock_space( document& doc, interaction& input, node parent, const dock_space_options& options = {} )` — document・入力・親の要素を受け取って作る
- `node add_panel( std::string_view id, std::string_view title, const dock_panel_options& options = {} )` — パネルを登録して中身の要素を返す(縦に並べるコンテナ。配置に入るまでは見えない)。同じ名前は 2 度登録しない
- `void remove_panel( std::string_view id )` — 登録を消す(配置から外し、中身の要素も消す。戻す所も忘れる)
- `void set_title( std::string_view id, std::string_view title )` — パネルのタブの題を変える
- `node content( std::string_view id ) const noexcept` — パネルの中身を置く要素
- `void set_layout( dock_layout next )` — 配置を替える(登録していないパネルは外す)
- `const dock_layout& layout() const noexcept` — 今の配置
- `void show( std::string_view id )` — 閉じたパネルを前の場所(無ければ右)に出して選ぶ。出ていれば選ぶだけ
- `void hide( std::string_view id )` — パネルを閉じる(戻す所を覚える)
- `void show_beside( std::string_view id, std::string_view neighbor )` — neighbor のいるタブの集まりにタブとして出して選ぶ(neighbor が出ていなければ show() と同じ)
- `bool shown( std::string_view id ) const noexcept` — パネルを見せている(選んだタブ)
- `bool visible( std::string_view id ) const noexcept` — パネルが出ていて、自分の集まりで選ばれている
- `rect content_bounds( std::string_view id ) const noexcept` — 中身の四角(物理ピクセル。直前のレイアウト。見えなければ空)
- `std::string_view panel_at( glm::vec2 point ) const noexcept` — 点(物理ピクセル)の下の、見えているパネルの中身(無ければ空)
- `void process()` — interaction::process() の後に呼ぶ(タブ・× の押下、境界線とタブのドラッグ)
- `bool changed() const noexcept` — このフレームに、使う人が配置を変えた(保存するとよい)
- `std::span<const std::string> close_requests() const noexcept` — このフレームに × を押した、confirm_close のパネル
- `dock_layout saved_layout() const` — 保存する配置(saved でないパネルを外したもの)
- `bool dragging_tab() const noexcept` — タブをドラッグ中
- `bool animating() const noexcept` — アニメーション中
- `node root() const noexcept` — ルートの要素
- `node splitter( dock_layout::node_id split ) const noexcept` — 分割の線の要素
- `node preview() const noexcept` — タブを落とす所のマークの要素
- `static const style_sheet& builtin_style()` — 組み込みのスタイルシート

<a id="ne-ui-document-h"></a>

## `ne/ui/document.h`

ui::document: UI の要素の木(保持型)。レイアウト(CSS の Flexbox と Grid の一部)を求め、draw_list に描き、当たり判定をする。

- 要素(node)は番号と世代の組のハンドル。作る・消す・動かす・スタイルを変えると、その要素と先祖に「変わった」マークが付く。
- update() はマークの付いた部分木だけを並べ直す。マークが無く、親から渡された大きさの条件も前回と同じ要素は、前の結果をそのまま使う。
- 文字の要素は ui::text_system で並べ、幅が変わったときだけ並べ直す(中身の大きさを求めるときと、最後の幅の2つを覚える)。シェーピングは要素ごとに覚え(ui::shaped_text)、幅だけ変わったときは折り返しだけやり直す。
- 状態・クラスが変わると、スタイルシートの規則がそれに依る範囲(自分・子・子孫。style_dependencies)だけスタイルを計算し直す。
- paint() は木を順にたどって draw_list に図形を足す(要素の順 = 描く順。z-index で兄弟の中の順を変えられる。overflow が hidden / scroll なら切り抜く)。前の paint() の命令を覚えておき、描く中身も置かれ方も変わらない部分木はその命令をコピーする(何も変わらなければすべてコピーする)。切り抜き・変形の中の draw_list へは使い回さずに描く。

スレッド: ゲームスレッドで使う。描画スレッドへは paint() した draw_list を渡す。レイアウトは CSS の Flexbox(逆向き・折り返し・align-content を含む)と Grid(grid_template_columns / rows のトラック)。対象外: order、文字の向き。

### `ne::ui::node`(構造体)

```cpp
struct node
```

要素のハンドル(空なら無効)

- `u32 index = ~0u` — 番号
- `u32 generation = 0` — 世代
- `constexpr bool valid() const noexcept` — 有効なハンドル(無効な値でない)
- `constexpr explicit operator bool() const noexcept` — 有効なハンドル(無効な値でない)

### `ne::ui::scrollbar_state`(列挙)

```cpp
enum class scrollbar_state : u8
```

スクロールバーの描き方(ui::interaction が決める)

- `normal` — 普通
- `hovered` — 乗っている
- `dragging` — ドラッグ中

### `ne::ui::scrollbar_parts`(構造体)

```cpp
struct scrollbar_parts
```

スクロールバーの溝とつまみ(物理ピクセル)

- `rect track` — 溝
- `rect thumb` — つまみ

### `ne::ui::scrollbar_hit`(構造体)

```cpp
struct scrollbar_hit
```

点の下のスクロールバー(target が空なら無い)

- `node target` — スクロールバーを持つ要素
- `int axis = 1` — スクロールバーの向き(0: 横、1: 縦)
- `bool thumb = false` — つまみの上(false なら溝)

### `ne::ui::canvas_context`(構造体)

```cpp
struct canvas_context
```

canvas の要素に描くときに渡すもの

- `rect content` — 内側(padding と枠線の内側。物理ピクセル、画面の左上が原点。スクロールを含む)
- `float scale = 1.0f` — 論理ピクセルに掛ける倍率(DPI)
- `float opacity = 1.0f` — 先祖の opacity を掛けたもの(描く色に掛ける。color::with_alpha)
- `color text_color = color::white()` — 要素か先祖の文字の色(.nss の color。無ければ白。マークなどをこの色で描く)

### `ne::ui::layout_statistics`(構造体)

```cpp
struct layout_statistics
```

レイアウトの計測値(並べ直した要素の数など)

- `u32 nodes = 0` — 生きている要素の数
- `u32 laid_out = 0` — 直前の update() で並べ直した要素の数
- `u32 measured = 0` — 大きさを求めた回数(前の結果を使わなかったもの)
- `u32 text_layouts = 0` — 文字を並べ直した回数
- `u32 restyled = 0` — 直前の update() でスタイルを計算し直した要素の数

### `ne::ui::document_component`(クラス)

```cpp
class document_component
```

ウィジェット(text_field、checkbox、number_field、dropdown、split_view、dock_space など)の決まり:

- 作る: ( document&, interaction& input, [ui_root&,] node parent, const <ウィジェット>_options& = {}, const layout_style& = {} )。要素は parent の最後の子に作り、ルートの要素は box() で返す。document と interaction は参照で持つのでウィジェットより長く生かす(ui_root も。作り直すときはウィジェットを先に消す)。コピー・貼り付けをするウィジェット(text_field、number_field)は options の board でクリップボードを受け取る。
- 消す: デストラクタで作った要素を消し、document_component なら remove_component() で外す(呼ぶ側は要素を消さなくてよい)。
- 毎フレーム: interaction::process() の後、document::update() の前に process()(引数なし)。入力は持っている interaction から読む(イベント・問い合わせと、直前の入力のコピー frame_input()・経過時間 frame_delta())。戻り値は void で、結果は changed() などで読む。
- 例外(理由): menu_bar・context_menu: ui_root のレイヤーに自分で載るので、interaction でなく ui_root(とレイヤー)を受け取り、そのレイヤーの interaction から読む(どの interaction かは ui_root が決める。process() に引数が無いのは同じ)。title_bar: 自分の document と interaction を持つコンテナなので、入力そのものを begin_frame() に渡す(中のウィジェットは input() で作る)。tooltip: document に 1 つで、ルートに出すので parent を受け取らない。progress_bar: 見せるだけなので interaction も process() も無い。virtual_list・virtual_grid: 入力を読まず並べるだけなので interaction を持たない。update( focus ) にフォーカスの要素だけを渡す。

document の更新に加わるウィジェット(text_field、virtual_list、context_menu など)。document::add_component() で登録し、ウィジェットを消す前に remove_component() で外す(document はウィジェットより長く生かす)

- `virtual bool after_layout()` — document::update() で並べた後に呼ぶ。並べた結果を読んで要素を置き直したら true(同じ update() の中で並べ直す。4 回まで。時間は進めない)
- `virtual void paint_overlay( draw_list& list ) const` — document::paint() で木を描いた後に、登録した順に呼ぶ(入力フィールドのキャレット・選択など、要素の上に重ねるもの)
- `virtual std::optional<rect> text_input_area() const` — 文字の入力を受けているなら、IME の候補ウィンドウを出す位置(物理ピクセル。text_field はフォーカスがある間のキャレット)
- `virtual bool committed_composition() const` — このフレームに、変換中の文字列を確定した(フォーカスが外れた。呼ぶ側は window::cancel_composition() で IME から消す)

### `ne::ui::document`(クラス)

```cpp
class document final : non_copyable
```

UI の要素の木(保持型)。レイアウトを求め、draw_list に描き、当たり判定をする

- `explicit document( text_system& typesetter )` — 文字を並べる text_system を受け取って作る
- `void set_fonts( const font_library& library )` — 文字の要素に使うフォントの系統と言語(font_library.h。document より長く生かす)。変えるか、fonts の言語や系統が変わると(font_library::version())、文字の要素をすべて並べ直す
- `const font_library* fonts() const noexcept` — フォントの系統(無ければ nullptr)
- `text_system& text_engine() const noexcept` — 作るときに渡したもの(同じ字で別の document を作る)
- `node root() const noexcept` — 画面全体(update() の viewport の大きさ)
- `bool alive( node n ) const noexcept` — 要素が生きている
- `bool matches( const selector& s, node n, state_flags extra = 0 ) const noexcept` — セレクターが要素に合うか(エディタのインスペクタが「合う規則」を並べる)。extra の状態も持つとみなす(:hover などを強制して見る)
- `node create( node parent_node, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — 要素を作る(parent の最後の子にする)。消すと子孫もすべて消える
- `node create( node parent_node, std::string_view classes, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — 要素を作る(classes は空白で区切ったクラス。例: "card big")
- `node create_text( node parent_node, std::string_view utf8, const text_content& content = {}, const layout_style& box_style = {} )` — 文字の要素を作る
- `node create_rich_text( node parent_node, std::string_view markup, const text_content& content = {}, const layout_style& box_style = {} )` — リッチテキスト(ne/ui/rich_text.h の書き方)の文字の要素
- `node create_image( node parent_node, const image_content& content, const layout_style& box_style = {} )` — 画像の要素を作る
- `node create_canvas( node parent_node, canvas_painter painter, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — 中身を painter で直接描く要素(グラフなど)。中身の大きさは 0 なので、大きさは layout で決める
- `node create_icon( node parent_node, std::string_view name, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — 線のアイコン(ne/ui/icons.h)を描く canvas の要素。色は文字の色(先祖から)。大きさは layout(かスタイルシート)で決める。当たり判定は無い(囲む要素が選ばれる)
- `void destroy( node n )` — 要素と子孫を消す
- `void move( node n, node parent_node, node before = {} )` — parent の子にする。before があればその前、無ければ最後
- `node parent( node n ) const noexcept` — 親
- `node first_child( node n ) const noexcept` — 最初の子
- `node next_sibling( node n ) const noexcept` — 次の兄弟
- `bool within( node n, node ancestor ) const noexcept` — n が ancestor か、その子孫(押した要素がウィジェットの中か、など。どちらかが空なら false)
- `const layout_style& layout( node n ) const noexcept` — スタイル。layout() / visual() はスタイルシートを重ねたもの(直前の update() の時点)。edit_*() / set_*() は C++ で書くスタイル。規則の下の始まりの値(CSS のブラウザーの既定に当たる): 規則が書いた項目は規則の値になる(骨組みは C++、見た目はクラス)。文字のスタイルの受け継ぐ項目は、既定と違えば親から受け継がずこの値を使う。動かす値(マークの位置・塗りの幅など)も C++ で書き、その項目はクラスの規則で書かない(書くと規則の値になる。set_report_style_conflicts() で見つけられる)。update() で計算し直し、レイアウトに効く項目が変わったときだけ並べ直す(色だけなら並べ直さない)
- `layout_style& edit_layout( node n )` — レイアウトのスタイルを書き換える(変わったマークを付ける)
- `void set_layout( node n, const layout_style& style )` — レイアウトのスタイルを置き換える
- `const visual_style& visual( node n ) const noexcept` — 見た目のスタイル
- `visual_style& edit_visual( node n )` — 見た目のスタイルを書き換える
- `void set_visual( node n, const visual_style& style )` — 見た目のスタイルを置き換える
- `color shown_text_color( node n ) const noexcept` — 要素に効く文字の色(自分か一番近い先祖のもの。アニメーションの値を重ねた、描くときの色)。どこにも無ければ、文字の要素なら text_content の色、ほかは白
- `std::optional<color> shown_caret_color( node n ) const noexcept` — 要素に効くキャレットの色。どこにも無いか auto なら std::nullopt
- `std::optional<color> shown_selection_color( node n ) const noexcept` — 要素に効く選択範囲の色。どこにも無いか auto なら std::nullopt
- `void set_inline_style( node n, const style_patch& patch )` — 直接書く宣言(markup の style=""。CSS のインラインの style と同じく、規則より強く、!important の規則より弱い。patch の !important の宣言は !important の規則よりも強い)。空の patch で消す
- `void add_style_sheet( const style_sheet& sheet, style_layer layer = style_layer::application )` — スタイルシート(ui/style_sheet.h)。所有者は呼ぶ側(document より長く生かすか、外してから破棄する)。何枚も重ねられる。合う規則は「レイヤー(component が先)→ 詳しさ → シートの順 → 規則の順」で重ね、後のものが勝つ(CSS の @layer と同じくレイヤーは詳しさより強い。!important の宣言はレイヤーを逆に重ねる)。C++ のスタイル(edit_*() など)の上に重ね、その後に set_inline_style()、!important の規則の順に重ねる。キーフレームは後のレイヤー・後のシートの同じ名前が勝つ。同じシートを2回足しても1つ(レイヤーを替えたら後のレイヤーへ移す)
- `void remove_style_sheet( const style_sheet& sheet )` — スタイルシートを外す
- `void set_style_sheet( const style_sheet* sheet )` — アプリのレイヤーを sheet だけにする(nullptr なら空に)。ウィジェットのレイヤーはそのまま
- `std::size_t style_sheet_count() const noexcept` — スタイルシートの数
- `void set_classes( node n, std::string_view classes )` — クラス(空白で区切った名前)
- `void add_class( node n, std::string_view name )` — クラスを足す
- `void remove_class( node n, std::string_view name )` — クラスを外す
- `void toggle_class( node n, std::string_view name, bool on )` — クラスを足すか外す
- `bool has_class( node n, std::string_view name ) const` — クラスがある
- `void set_state( node n, state_flags flags, bool on )` — 状態(ui::state_bit)。hover / pressed / focus / focus_visible / focus_within は ui::interaction が付ける
- `bool enabled( node n ) const noexcept` — 使えるか(state_bit::disabled = .nss の :disabled が付いていない)
- `void set_enabled( node n, bool on )` — 使えるかを変える(state_bit::disabled を付ける・外す)
- `void skip_transitions( node n )` — 次のスタイルの計算ではトランジションせず、すぐに行き先の値にする(途中のものも止める)。要素を別の物として使い回すとき(ui::virtual_grid のセルなど)、前の物の色から動き出さないように
- `void restart_animations( node n )` — キーフレームのアニメーションを最初からやり直す(遅れも数え直す)
- `bool animation_finished( node n ) const noexcept` — 回数の決まったアニメーションがすべて終わった(動いているものが無い。update() の後に見る)。消えるときの演出: クラスを付けて update() し、これが true になったら destroy する
- `state_flags state( node n ) const noexcept` — 状態(hover・focus・disabled など)
- `void set_text( node n, std::string_view content )` — 文字・画像の中身 スタイルなし(リッチテキストならスタイルを消す)
- `void set_rich_text( node n, std::string_view markup )` — リッチテキスト(ne/ui/rich_text.h)。範囲のスタイルは、要素のスタイルに、<span class> の規則(span を文字の要素の子とみなして合わせる。状態は文字の要素のもの)、タグのスタイルの順に重ねる。読めないタグはログに出してそのまま文字にする
- `void set_markup_text( node n, std::string_view raw, bool rich )` — .nui のタグの間に書いたままの文字(空白・改行と &lt; などを含む)にする。空白と改行の扱いは white-space が決める(markup が使う)
- `const std::string& text( node n ) const noexcept` — 要素の文字列(タグを除いたもの)
- `void set_inline_image( std::string_view name, u32 texture, glm::vec2 size = glm::vec2( 0.0f ) )` — 名前で使う画像を登録する: 文の中の画像(<img=名前>)、.nui の <image>、.nss の url( 名前 )(背景の画像・枠の画像)。size は論理ピクセル(文の中では、0 なら字の大きさの正方形)。登録の無い名前は、文の中では場所だけ空け、背景・枠では描かない

#### `inline_image`(構造体)

```cpp
struct inline_image
```

名前で登録した画像 1 つ

- `image_name name` — 名前
- `u32 texture = shader::invalid_index` — テクスチャのバインドレス番号
- `glm::vec2 size = glm::vec2( 0.0f )` — 大きさ(論理ピクセル)

- `const inline_image* find_inline_image( image_name name ) const noexcept` — 名前の画像(登録が無ければ nullptr)
- `const inline_image* find_inline_image( std::string_view name ) const noexcept` — 名前の画像(登録が無ければ nullptr)
- `void set_text_content( node n, const text_content& content )` — 文字の要素の中身を変える
- `const text_content* text_settings( node n ) const noexcept` — 文字の要素のスタイル(スタイルシートを重ねた後。直前の update() の結果)。文字の要素でなければ nullptr
- `void set_image( node n, const image_content& content )` — 画像の要素の中身を変える
- `void set_canvas( node n, canvas_painter painter )` — canvas の要素の描く関数を替える
- `void set_language( node n, std::string_view tag )` — 要素の言語(BCP 47。HTML の lang、.nui の lang 属性)。子孫の文字の要素は一番近い先祖(自分を含む)の言語でフォントを選ぶ(font_library::fonts( family, language )。漢字の字形を言語で選び分ける)。空なら先祖のもの、どれにも無ければ font_library の今の言語。変えると子孫の文字の要素を並べ直す
- `const std::string& language( node n ) const noexcept` — 要素に付けた言語(先祖のものは含まない)
- `std::string_view effective_language( node n ) const noexcept` — 文字を並べるときに使うもの(先祖から受け継いだものを含む)
- `void set_tooltip( node n, std::string_view text )` — 要素の説明(.nui の tooltip 属性)。出すのは ui::tooltip(ne/ui/tooltip.h)で、document は文字を持つだけ。空なら無し。当たり判定の無い要素には出ない(文字の要素は visual_style::hit_testable を true にする)
- `const std::string& tooltip( node n ) const noexcept` — 要素に付けたもの(先祖のものは含まない)
- `void set_scroll( node n, glm::vec2 offset )` — overflow::scroll の要素の中身をずらす量(論理ピクセル。0 〜 中身の大きさ - 内側の大きさ に収める)
- `glm::vec2 scroll( node n ) const noexcept` — スクロールの量
- `glm::vec2 scroll_range( node n ) const noexcept` — ずらせる最大の量(update() の後)
- `void update( glm::vec2 viewport, float factor = 1.0f, float delta_time = 0.0f )` — レイアウトを求める(変わった部分木だけ)。viewport は物理ピクセル、scale は論理ピクセルに掛ける倍率(DPI)。delta_time(秒)だけトランジションを進める
- `bool animating() const noexcept` — トランジションかキーフレームのアニメーションの途中(描き続ける)
- `rect bounds( node n ) const noexcept` — update() の結果(物理ピクセル、画面の左上が原点。スクロールを含む)
- `rect content_bounds( node n ) const noexcept` — 中身の四角(padding と枠線の内側)
- `const text_layout* text_layout_of( node n ) const noexcept` — 文字の並び(文字の要素でなければ nullptr)
- `bool displayed( node n ) const noexcept` — 要素と先祖がどれも display: none でない(生きている)
- `bool visible( node n ) const noexcept` — displayed() で、visibility が見える(自分か一番近い先祖の visual_style::visible)
- `transform_2d screen_transform( node n ) const noexcept` — 要素とその先祖の変形(transform。アニメーションの値を含む)を合わせたもの。bounds() などに掛けると画面の位置になる
- `void paint( draw_list& list ) const` — 描く(要素の順に。登録したウィジェットの paint_overlay() はその後。update() の後に呼ぶ)
- `void add_component( document_component& component )` — 更新に加わるウィジェット(document_component)。同じものを2回足しても1つ
- `void remove_component( document_component& component ) noexcept` — ウィジェットを外す
- `std::optional<rect> text_input_area() const` — 登録したウィジェットのうち、文字の入力を受けているものの IME の位置(最初の 1 つ)と、変換中の文字列を確定したものがあるか
- `bool committed_composition() const` — このフレームに IME の変換が確定した
- `node hit_test( glm::vec2 point ) const noexcept` — 点を含む一番手前の要素(切り抜きの外は選ばない。hit_testable が false の要素は飛ばす)
- `std::optional<scrollbar_parts> scrollbar( node n, int axis ) const noexcept` — スクロールバー(axis 0: 横、1: 縦)。ずらせない向き、または visual_style::scrollbar.visible が false なら空。太さは当たり判定の太さ(hover_width)
- `scrollbar_hit hit_test_scrollbar( glm::vec2 point ) const noexcept` — 点の下の一番手前のスクロールバー
- `void set_scrollbar_state( node n, int axis, scrollbar_state bar_state ) noexcept` — スクロールバーの描き方だけを変える(並べ直さない)
- `scrollbar_state scrollbar_state_of( node n, int axis ) const noexcept` — スクロールバーの描き方(axis は 0 が横、1 が縦)
- `const layout_statistics& statistics() const noexcept` — 計測値
- `float scale() const noexcept` — 直前の update() の倍率(DPI)

#### `style_conflict`(構造体)

```cpp
struct style_conflict
```

同じ要素の同じ項目を、C++ のスタイル(既定と違う値)と規則が別の値で書いていると、規則の値になる(C++ の値は使われない)。知らせる(on)と、そうなった規則と項目の組を初めて見たときにログに出し、style_conflicts() に残す(2 か所で決めている所を見つける開発の助け。同じ値なら知らせない。重ねるたびに調べるので遅くなる。エディタはデバッグのビルドで使う)

- `std::string selector` — 食い違った規則のセレクター
- `std::string origin` — 規則を書いた所(ファイル名:行。C++ で足した規則は空)
- `style_property property` — 食い違ったフィールド

- `void set_report_style_conflicts( bool on ) noexcept` — C++ と規則のスタイルの食い違いを記録する
- `std::span<const style_conflict> style_conflicts() const noexcept` — 記録した食い違い

### 関数・定数・型の別名・マクロ

- `using canvas_painter = std::function<void( draw_list&, const canvas_context& )>` — canvas の要素の中身を描く関数(document::paint() の中で、背景の後・子の前に呼ぶ。overflow が hidden / scroll なら切り抜きの中)

<a id="ne-ui-draw_list-h"></a>

## `ne/ui/draw_list.h`

ui::draw_list: UI の描画命令の一覧(1 フレーム分)。ne.ui(ne/ui/render_feature.h)がインスタンス描画1回で描く(後ろをぼかす図形があれば、その前で区切る)。

- ゲームスレッドで作り、フレームパケットに入れて描画スレッドへ渡す(描画中は書き換えない)。clear() は確保した領域を残すので、パケットごとに1つ持って毎フレーム使い回す。
- 座標はピクセル(左上が原点、右・下が正)。後に追加したものほど手前に描く。
- 命令は追加した時点で GPU の形(shader::ui_primitive)に詰める。切り抜きの外に出る図形はここで省く。
- 切り抜きは入れ子にできる。外側の切り抜きは矩形として重ね、角の丸みは一番内側のものだけが効く。
- 変形(push_transform。transform_2d)は以後の命令に掛ける。拡大・縮小と移動だけなら座標に掛け、太さ・半径・ぼかしなどの長さには縦横の倍率の相乗平均を掛ける(縦横で違う倍率なら近似)。回っていれば変形の表の番号を付けてシェーダーが移す。

### `ne::ui::color`(構造体)

```cpp
struct color
```

色(sRGB の 8bit、不透明度を掛けていない値)。CSS の #rrggbbaa と同じ

- `u8 r = 0` — 赤
- `u8 g = 0` — 緑
- `u8 b = 0` — 青
- `u8 a = 255` — 不透明度
- `static constexpr color rgb( u32 hex ) noexcept` — 16 進の 0xRRGGBB から色を作る(不透明)
- `static constexpr color rgba( u32 hex ) noexcept` — 16 進の 0xRRGGBBAA から色を作る
- `static constexpr color white() noexcept` — 白
- `static constexpr color transparent() noexcept` — 透明
- `constexpr color with_alpha( float alpha ) const noexcept` — 不透明度を掛ける(0〜1)
- `constexpr u32 packed() const noexcept` — shader::ui_primitive の形(r が最下位バイト)
- `constexpr bool visible() const noexcept` — 見える(不透明度が 0 でない)

### `ne::ui::rect`(構造体)

```cpp
struct rect
```

四角(min〜max)

- `glm::vec2 min = glm::vec2( 0.0f )` — 左上
- `glm::vec2 max = glm::vec2( 0.0f )` — 右下
- `static rect from_size( const glm::vec2& position, const glm::vec2& extent ) noexcept` — 位置と大きさから作る
- `float width() const noexcept` — 幅
- `float height() const noexcept` — 高さ
- `glm::vec2 size() const noexcept` — 大きさ
- `bool empty() const noexcept` — 幅か高さが 0 以下
- `rect expanded( float amount ) const noexcept` — 各辺を amount だけ外へ広げる(負なら内へ縮める)
- `rect translated( const glm::vec2& offset ) const noexcept` — ずらした四角
- `bool overlaps( const rect& other ) const noexcept` — 重なる
- `bool contains( const glm::vec2& point ) const noexcept` — 点が中にある(min を含み、max を含まない)
- `bool contains( const rect& other ) const noexcept` — other を含む
- `rect intersection( const rect& other ) const noexcept` — 重なる部分

### `ne::ui::corner_radii`(構造体)

```cpp
struct corner_radii
```

角の半径(ピクセル)。辺に収まらないときは、CSS と同じく全体を同じ割合で縮める

- `float top_left = 0.0f` — 左上
- `float top_right = 0.0f` — 右上
- `float bottom_right = 0.0f` — 右下
- `float bottom_left = 0.0f` — 左下
- `static constexpr corner_radii all( float radius ) noexcept` — 全部の角を同じ半径にする
- `constexpr corner_radii scaled( float k ) const noexcept` — k 倍にする
- `constexpr bool any() const noexcept` — どれかの角が丸い

### `ne::ui::border_side`(構造体)

```cpp
struct border_side
```

枠線の 1 つの辺(太さはピクセル。0 なら描かない)

- `float width = 0.0f` — 太さ
- `color fill = color::transparent()` — 色
- `constexpr bool visible() const noexcept` — 見える

### `ne::ui::border_style`(構造体)

```cpp
struct border_style
```

枠線(辺ごとの太さと色。CSS の border-top など)。四角の内側に描く

- `border_side top` — 上の辺
- `border_side right` — 右の辺
- `border_side bottom` — 下の辺
- `border_side left` — 左の辺
- `static constexpr border_style all( float width, color c ) noexcept` — 全部の辺を同じにする
- `constexpr bool uniform() const noexcept` — 4 辺が同じ
- `constexpr bool visible() const noexcept` — どれかの辺が見える
- `constexpr bool same_widths( const border_style& o ) const noexcept` — 太さが同じ(色は比べない。太さはレイアウトに効く)
- `constexpr border_style scaled( float k ) const noexcept` — k 倍にする
- `constexpr border_style with_alpha( float alpha ) const noexcept` — 4 辺の色に不透明度を掛ける(color::with_alpha())

### `ne::ui::offset_length`(構造体)

```cpp
struct offset_length
```

ピクセルと割合の和(位置のずらし・グラデーションの色の位置など)。割合の基準は使う所が決める。和で持つので、px から割合へ動かす途中の値も表せる(CSS の calc() の補間と同じ)

- `float pixels = 0.0f` — ピクセルの分(論理ピクセル)
- `float ratio = 0.0f` — 割合の分(0〜100)
- `constexpr offset_length( float px, float percent = 0.0f ) noexcept` — ピクセルと割合から作る(数だけなら px)
- `static constexpr offset_length percent( float v ) noexcept` — 割合だけの長さ
- `constexpr float resolve( float reference, float scale ) const noexcept` — 物理ピクセルの値(reference は割合の基準の物理ピクセル、scale は論理ピクセルの倍率)

### `ne::ui::offset_2d`(構造体)

```cpp
struct offset_2d
```

横と縦の offset_length(translate・object-position・グラデーションの中心)

- `offset_length x` — 横
- `offset_length y` — 縦
- `constexpr offset_2d( glm::vec2 px ) noexcept` — ピクセルから作る
- `glm::vec2 resolve( glm::vec2 reference, float scale ) const noexcept` — 物理ピクセルの値(割合の基準は reference の横と縦)

### `ne::ui::gradient_stop`(構造体)

```cpp
struct gradient_stop
```

グラデーションの色 1 つ。position は並びの中の位置(割合 0〜100 とピクセルの和)。無ければ、最初は 0%、最後は 100%、間は前後の位置の間を等しく分ける(CSS と同じ)。前の色より手前の位置を書いたら、前の色と同じ位置になる

- `color fill` — 色
- `std::optional<offset_length> position` — 位置

### `ne::ui::gradient_style`(構造体)

```cpp
struct gradient_style
```

グラデーション(CSS の linear-gradient・radial-gradient・conic-gradient と、repeating- の付いたもの)

- `enum class shape : u8 { linear, radial, conic }` — 直線に沿って / 中心から外へ / 中心の周りを時計回りに 1 周
- `enum class extent : u8 { farthest_corner, closest_corner, farthest_side, closest_side, lengths }` — radial の 100% になる所(遠い角 / 近い角 / 遠い辺 / 近い辺 / radius の長さ)
- `shape kind = shape::linear` — 形
- `std::vector<gradient_stop> stops` — 色(2 つ以上。1 つなら単色)
- `float angle = 180.0f` — 度。linear: 0 = 下から上、90 = 左から右、180 = 上から下。conic: 始まりの向き(0 = 上)
- `glm::vec2 corner = glm::vec2( 0.0f )` — linear を角へ向ける(CSS の to top right など。右・下が 1)。真ん中を通る線が隣の 2 つの角を通るように、四角の縦横の比から向きを決める。0 なら angle を使う
- `offset_2d center` — radial・conic の中心(既定は真ん中)
- `bool circle = false` — radial を円にする(false なら四角の比の楕円)
- `extent size = extent::farthest_corner` — radial の大きさ
- `offset_2d radius` — size が lengths のときの横と縦の半径(割合は四角の幅と高さに対するもの。circle は x だけ)
- `bool repeating = false` — 最初の色から最後の色までを繰り返す
- `static gradient_style linear( color from, color to, float angle = 180.0f )` — 2 色の直線のグラデーション
- `static gradient_style radial( color from, color to )` — 2 色の円形のグラデーション
- `bool visible() const noexcept` — 見える色がある
- `gradient_style scaled( float k ) const` — ピクセルの値を k 倍する
- `gradient_style with_alpha( float alpha ) const` — 色に不透明度を掛ける

### `ne::ui::box_style`(構造体)

```cpp
struct box_style
```

角丸の四角。枠線は内側に描く(CSS の box-sizing: border-box)。gradient があれば fill の代わりに使う

- `color fill = color::transparent()` — 塗りの色
- `std::optional<gradient_style> gradient` — グラデーション(あれば fill の代わり)
- `corner_radii radius` — 角の半径
- `border_style border` — 枠線
- `box_style scaled( float k ) const` — ピクセルの値を k 倍する

### `ne::ui::image_style`(構造体)

```cpp
struct image_style
```

画像(バインドレス番号の Texture2D。sRGB の形式を想定する)。tint を掛ける

- `color tint = color::white()` — 掛ける色
- `corner_radii radius` — 角の半径
- `border_style border` — 枠線
- `rect uv = { glm::vec2( 0.0f ), glm::vec2( 1.0f ) }` — 使うテクスチャの範囲(UV)
- `bool repeat_x = false` — uv が横に 0〜1 の外へ出たら画像を繰り返す(false なら端の色を伸ばす)
- `bool repeat_y = false` — uv が縦に 0〜1 の外へ出たら画像を繰り返す
- `image_style scaled( float k ) const noexcept` — ピクセルの値を k 倍する

### `ne::ui::nine_slice_style`(構造体)

```cpp
struct nine_slice_style
```

画像の枠(CSS の border-image)。画像を縦横 3 つずつに分け、角はそのまま、辺と真ん中は伸ばすか並べて描く(図形 1 つ)

- `color tint = color::white()` — 掛ける色
- `glm::vec4 widths = glm::vec4( 0.0f )` — 枠の太さ(左・上・右・下。ピクセル。収まらなければ同じ割合で縮める)
- `glm::vec4 source = glm::vec4( 0.0f )` — それに当たる画像の幅(左・上・右・下。画像の大きさを 1 とする)
- `glm::vec2 tiles = glm::vec2( 0.0f )` — 間に並べる枚数(横・縦。0 なら 1 枚を伸ばす。整数でなければ真ん中を中心に並べる)
- `bool fill = false` — 真ん中も描く
- `nine_slice_style scaled( const glm::vec2& k ) const noexcept` — 横と縦の倍率を掛ける

### `ne::ui::backdrop_style`(構造体)

```cpp
struct backdrop_style
```

後ろに見えるものを変える(CSS の backdrop-filter の blur()・brightness()・saturate())。半透明の窓の後ろをぼかす、など

- `float blur = 0.0f` — ぼかしの σ(ピクセル。CSS の blur() と同じ。box-shadow のぼかしの幅の半分に当たる)
- `float brightness = 1.0f` — 明るさの倍率
- `float saturation = 1.0f` — 彩度の倍率(0 で白黒)
- `constexpr bool visible() const noexcept` — 何か変える
- `constexpr backdrop_style scaled( float k ) const noexcept` — ぼかしの幅だけ k 倍する

### `ne::ui::shadow_style`(構造体)

```cpp
struct shadow_style
```

影。CSS の box-shadow と同じ意味: offset だけずらし、spread だけ広げ、blur の幅でぼかす(σ = blur / 2)

- `color shadow = color::rgba( 0x00000066 )` — 影の色
- `glm::vec2 offset = glm::vec2( 0.0f )` — ずらす量
- `float blur = 0.0f` — ぼかしの量
- `float spread = 0.0f` — 広げる量
- `corner_radii radius` — 影を落とす四角の角の半径
- `bool inset = false` — 四角の内側の影にする(縁から内へ。spread は影を内へ広げる)
- `shadow_style scaled( float k ) const noexcept` — ピクセルの値を k 倍する

### `ne::ui::line_cap`(列挙)

```cpp
enum class line_cap : u8
```

線の端の形

- `butt` — 端で切る
- `round` — 端を半円にする
- `square` — 太さの半分だけ延ばして切る

### `ne::ui::line_style`(構造体)

```cpp
struct line_style
```

線。太さが 1 ピクセルより細ければ、1 ピクセルの太さで不透明度を太さの割合だけ下げる。gap が 0 より大きければ点線: dash の長さの線と gap の長さの隙間を繰り返す(端の形は cap。round で dash 0 なら丸い点。線の長さには端の形の分は含まない)。dash_offset は始点での模様の位置(動かすと流れる)

- `color stroke = color::white()` — 色
- `float width = 1.0f` — 太さ
- `line_cap cap = line_cap::butt` — 端の形
- `float dash = 0.0f` — 点線の線の長さ(0 なら実線)
- `float gap = 0.0f` — 点線の間の長さ
- `float dash_offset = 0.0f` — 点線の始まりのずれ
- `line_style scaled( float k ) const noexcept` — ピクセルの値を k 倍する

### `ne::ui::bezier_style`(構造体)

```cpp
struct bezier_style
```

ベジェ曲線(ne/ui/bezier.h)。太さ・端の形・点線は line_style と同じ。stroke_end があれば始点の stroke から終点の stroke_end へ曲線のパラメータで色を変える(ノードエディタの線の、出力と入力の型の色など)。3次曲線は誤差 tolerance(ピクセル)以下の2次曲線のつながりにして描く(2次曲線1本が図形1つ)。点線の模様は2次曲線ごとの長さで続ける(1 本の中はパラメータで進めるので、線の長さが少し不揃いになる)

- `color stroke = color::white()` — 色
- `std::optional<color> stroke_end` — 終わりの色(あれば線に沿って変える)
- `float width = 1.0f` — 太さ
- `line_cap cap = line_cap::butt` — 端の形
- `float dash = 0.0f` — 点線の線の長さ(0 なら実線)
- `float gap = 0.0f` — 点線の間の長さ
- `float dash_offset = 0.0f` — 点線の始まりのずれ
- `float tolerance = 0.1f` — 曲線を分けるときの誤差の上限(ピクセル)
- `bezier_style scaled( float k ) const noexcept` — ピクセルの値を k 倍する

### `ne::ui::plot_mode`(列挙)

```cpp
enum class plot_mode : u8
```

グラフの描き方(折れ線・最小と最大の帯・自動)

- `automatic` — 点が列(ピクセル)の 1/4 より少なく、塗りが無ければ lines、それ以外は columns
- `columns` — 列ごとの最小・最大の表で図形1つ(点がいくつでも図形は1つ)
- `lines` — 点の間を線分でつなぐ(線分1つが図形1つ。塗りは描かない)

### `ne::ui::plot_style`(構造体)

```cpp
struct plot_style
```

グラフ(折れ線・波形)。サンプル i の位置: x は first が左端、first + count - 1 が右端、y は min_value が下端、max_value が上端

- `color line = color::white()` — 線の色
- `float line_width = 1.0f` — 0 なら線を描かない(columns の太さは 2 × shader::ui_plot_max_reach まで)
- `color fill = color::transparent()` — baseline と線の間を塗る色(columns のときだけ)
- `float baseline = 0.0f` — 塗りの基準の値
- `float min_value = -1.0f` — 下端の値
- `float max_value = 1.0f` — 上端の値
- `double first = 0.0` — 左端に置くサンプルの番号(小数なら途中から)
- `double count = 0.0` — 左端から右端までに並べるサンプルの数(0 ならすべて)
- `plot_mode mode = plot_mode::automatic` — 描き方
- `plot_style scaled( float k ) const noexcept` — 線の太さだけ k 倍する

### `ne::ui::transform_2d`(構造体)

```cpp
struct transform_2d
```

変形(アフィン変換): p' = x_axis × p.x + y_axis × p.y + offset。軸に沿った変形(拡大・縮小と移動)なら draw_list は座標に掛けて足す。回っていれば図形は自分の座標のまま足し、変形の表の番号を付ける(頂点シェーダーが移し、ピクセルシェーダーは自分の座標で形を求める)

- `glm::vec2 x_axis = glm::vec2( 1.0f, 0.0f )` — ( 1, 0 ) の行き先(x 軸)
- `glm::vec2 y_axis = glm::vec2( 0.0f, 1.0f )` — ( 0, 1 ) の行き先(y 軸)
- `glm::vec2 offset = glm::vec2( 0.0f )` — ずれ
- `static transform_2d scaling( const glm::vec2& factor, const glm::vec2& translation = glm::vec2( 0.0f ) ) noexcept` — 拡大・縮小と移動
- `static transform_2d around( const glm::vec2& center, const glm::vec2& factor, const glm::vec2& translate, float degrees = 0.0f ) noexcept` — center を中心に scale 倍して degrees 度回し(時計回り。y は下が正)、translate だけ動かす
- `glm::vec2 linear( const glm::vec2& v ) const noexcept` — 向き・長さだけを変形する(移動は含めない)
- `glm::vec2 apply( const glm::vec2& p ) const noexcept` — 点を変形する
- `rect apply( const rect& r ) const noexcept` — 4 つの角を移して囲む四角(軸に沿っていればそのまま)
- `float determinant() const noexcept` — 行列式
- `float length_scale() const noexcept` — 長さに掛ける倍率(面積の比の平方根)
- `glm::vec2 scale() const noexcept` — 軸に沿っているときの縦横の倍率
- `bool axis_aligned() const noexcept` — 回っていない(拡大・縮小と移動だけ)
- `bool identity() const noexcept` — 変形しない
- `transform_2d then( const transform_2d& inner ) const noexcept` — this の後に inner を掛ける(inner を先に当てる)
- `transform_2d inverse() const noexcept` — 逆変換

### `ne::ui::draw_table`(列挙)

```cpp
enum class draw_table : u8
```

draw_list の表。数は draw_table_count

- `primitives` — 図形
- `clips` — 切り抜き(0 番は「切り抜きなし」)
- `transforms` — 回った変形(0 番は「変形なし」)
- `borders` — 辺ごとに違う枠線(0 番は使わない)
- `gradient_stops` — グラデーションの色
- `plot_columns` — グラフの列

### `ne::ui::draw_list`(クラス)

```cpp
class draw_list
```

UI の描画命令の一覧(1 フレーム分)

- `draw_list()` — 空で作る
- `void clear() noexcept` — 命令を空にする(確保した領域は残す)
- `void reserve( std::size_t primitive_count )` — 命令の数を予約する
- `void add_box( const rect& bounds, const box_style& style )` — 四角を足す
- `void add_image( const rect& bounds, u32 texture, const image_style& style = {} )` — 画像を足す
- `void add_nine_slice( const rect& bounds, u32 texture, const nine_slice_style& style )` — 画像の枠を足す
- `void add_backdrop( const rect& bounds, const backdrop_style& style, const corner_radii& radius = {}, float opacity = 1.0f )` — これより前に描いたもの(ゲームの画面と、それまでの UI)のうち bounds の中を、ぼかした色などに替える。上に半透明の背景を重ねて使う。bounds の外の色は混ざらない(端で折り返す。CSS と同じ)。画面の UI だけで、3D 空間の板では何も描かない
- `void add_shadow( const rect& box, const shadow_style& style )` — box: 影を落とす四角。外側の影は box の外だけに描く(box が半透明でも透けて見えない)。box の下になるので先に、内側の影(inset)は背景の後に追加する(box は枠線の内側)
- `void add_text( const glm::vec2& position, const text_layout& text, const text_style& style )` — 並べた文字(ne/ui/text.h)を position(text_layout の左上)に描く。字1つが図形1つ。1 つの draw_list に入れる文字は、同じ glyph_atlas(同じ text_system)のものにする
- `void add_text( const glm::vec2& position, const text_layout& text, std::span<const text_style> styles )` — 範囲ごとのスタイル(text_span::style)で描く。字のスタイルは styles[ text_glyph::style ](範囲の外なら styles[ 0 ])。下線・取り消し線は text_layout::runs() から描く
- `void add_line( const glm::vec2& from, const glm::vec2& to, const line_style& style )` — 線分(図形1つ。形はピクセルシェーダーで線分までの距離から求める)
- `void add_polyline( std::span<const glm::vec2> points, const line_style& style )` — 折れ線(線分1つが図形1つ。つなぎ目は半円で埋める。style.cap は両端だけに使う。点線の模様はつなぎ目で続く)。半透明だと、つなぎ目の重なった所が少し濃くなる
- `void add_bezier( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, const bezier_style& style )` — 3次・2次のベジェ曲線(p0 → p3 / p0 → p2)。形はピクセルシェーダーで2次曲線までの距離から求める(太くしても拡大しても滑らか)。分けた2次曲線のつなぎ目は、端の向きの平面でピクセルを分け合うので、半透明でも重ならず暗くもならない
- `void add_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const bezier_style& style )` — 2 次のベジェ曲線を足す
- `void add_plot( const rect& bounds, std::span<const float> samples, const plot_style& style )` — グラフ(bounds の中に、サンプルを並べた折れ線と、その下の塗り)。columns では、見えている列ごとに「その列の中の折れ線の最小と最大、列の両端での値」を表にして図形1つで描く(切り抜きの外の列は作らない)。線は形までの距離で滑らかにする(点が少なければ線分そのもの、点が多ければ列ごとの縦の範囲と、隣の列とを結ぶ包絡線)
- `void add_plot( const rect& bounds, const waveform_summary& samples, const plot_style& style )` — グラフを足す
- `void push_clip( const rect& bounds, const corner_radii& radius = {} )` — 切り抜き(pop_clip() まで、以後の命令はこの角丸の四角の内側だけに描く)
- `void pop_clip()` — 切り抜きを 1 つ戻す
- `void push_transform( const transform_2d& t )` — 変形(pop_transform() まで、以後の命令に掛ける。入れ子なら外側と合わせる)
- `void pop_transform()` — 変形を 1 つ戻す
- `const transform_2d& current_transform() const noexcept` — 今の変形
- `std::span<const shader::ui_primitive> primitives() const noexcept` — 命令(GPU に送る形)
- `std::span<const shader::ui_clip> clips() const noexcept` — 切り抜き(0 番は「切り抜きなし」)
- `std::span<const shader::ui_transform> transforms() const noexcept` — 回った変形(0 番は「変形なし」)
- `std::span<const glm::vec4> plot_columns() const noexcept` — グラフの列(上端・下端・左端・右端の y)
- `std::span<const shader::ui_border> borders() const noexcept` — 辺ごとに違う枠線(0 番は使わない)
- `rect bounds_of( const shader::ui_primitive& primitive ) const noexcept` — 図形が描く範囲(変形と切り抜きの後。境界を滑らかにする 1 ピクセルは除く)
- `std::span<const shader::ui_gradient_stop> gradient_stops() const noexcept` — グラデーションの色
- `std::array<std::span<const std::byte>, draw_table_count> tables() const noexcept` — すべての表のバイト(draw_table の順。GPU へ書く)
- `bool empty() const noexcept` — 命令が無い
- `u64 content_hash() const noexcept` — 描く中身(命令・切り抜き・変形・グラフの列)のハッシュ。前のフレームと同じなら画面を描き直さなくてよい(エディタ・ランチャー)
- `u32 culled_count() const noexcept` — 切り抜きの外だったので省いた命令の数
- `u32 clip_depth() const noexcept` — 切り抜きの深さ
- `const glyph_atlas* atlas() const noexcept` — 文字の輪郭のデータ(文字が無ければ nullptr)

#### `marker`(構造体)

```cpp
struct marker
```

命令のコピー(ui::document が、変わらない部分木の前のフレームの命令を使い回す)。mark() で区間の初めと終わりを覚え、replay() でその区間に足した命令を別の draw_list の後に足す。コピーできるのは、区間を足したときと切り抜きの状態(replay_state)が同じで、どちらも変形の中でないときだけ

- `std::array<u32, draw_table_count> sizes` — 表ごとの大きさ(図形・切り抜きなど)
- `u32 culled = 0` — 省いた命令の数
- `u32 entry_clip = 0` — 覚えたときの切り抜きの番号(切り抜きの中でなければ 0)
- `u32 operator[]( draw_table t ) const noexcept` — 表 t の大きさ

#### `replay_state`(構造体)

```cpp
struct replay_state
```

今の切り抜き(外側と重ねた範囲と、切り抜かなくてよい内側)。区間の命令の省き方と切り抜きの番号はこれで決まる

- `bool clipped = false` — 切り抜いている
- `rect bounds` — 切り抜きの範囲
- `rect inner` — 切り抜かなくてよい内側

- `marker mark() const noexcept` — 今の位置を覚える
- `replay_state current_replay_state() const noexcept` — 今の切り抜きの状態
- `bool can_replay() const noexcept` — 命令を写せる(変形の中でない)
- `void replay( const draw_list& source, const marker& from, const marker& to )` — source の [from, to) の命令(とその間に足した切り抜き・変形・枠線・グラフの列)を後に足す。番号は付け直す

### 関数・定数・型の別名・マクロ

- `inline color mix( color a, color b, float t ) noexcept` — 2 色を t(0〜1)で混ぜる。不透明度を掛けた値で混ぜる(透明から色へ変えても、途中が黒ずまない。不透明度が同じなら普通の混ぜ方と同じ)
- `corner_radii fit_radii( const corner_radii& radius, const glm::vec2& size ) noexcept` — 辺の長さに収まるように縮めた角の半径(CSS と同じく、はみ出す辺の割合で全体を縮める)

<a id="ne-ui-font-h"></a>

## `ne/ui/font.h`

フォントのアセット(.nfont を読み込んだもの)と、そのストレージ。

中身は元のフォントのファイルと、それを開いた HarfBuzz のフォント(src/ui/harfbuzz.h)。読み込み(load)はワーカーで行い、読み終わったフォントはどのスレッドから読んでもよい(書き換えない)。字の並べ方と輪郭のデータ作りは ui::text_system(ne/ui/text.h)が行う。

### `ne::ui::font_metrics`(構造体)

```cpp
struct font_metrics
```

字の高さの情報(フォントの単位。1 em = units_per_em)。y は上が正

- `u32 units_per_em = 1000` — 1 em のフォントの単位
- `float ascender = 0.0f` — ベースラインから上端まで(正。フォントの単位)
- `float descender = 0.0f` — ベースラインから下端まで(負。フォントの単位)
- `float line_gap = 0.0f` — 行の間に足す量(フォントの単位)
- `float underline_offset = 0.0f` — ベースラインから下線の上端まで(下が負。フォントに無ければ -0.1em)
- `float underline_thickness = 0.0f` — 下線の太さ(フォントの単位。フォントに無ければ 0.05em)
- `float strikeout_offset = 0.0f` — ベースラインから取り消し線の上端まで(フォントに無ければ 0.3em)
- `float strikeout_thickness = 0.0f` — 取り消し線の太さ(フォントの単位。フォントに無ければ下線と同じ)

### `ne::ui::font_weight_range`(構造体)

```cpp
struct font_weight_range
```

太さの範囲(wght 軸。100〜900 の値)。軸の無いフォントは min = base = max(太くするときは合成の太字)

- `float min = 400.0f` — 最も細い太さ
- `float base = 400.0f` — 読み込んだときの太さ(.nfont / font_file_options の weight。0 なら 400、軸の範囲に無ければ軸の既定)
- `float max = 400.0f` — 最も太い太さ
- `bool variable = false` — 可変フォント(wght 軸がある)

### `ne::ui::font_file_options`(構造体)

```cpp
struct font_file_options
```

font::from_font_file() の設定

- `u32 face_index = 0` — TTC(複数のフォントをまとめたファイル)のうち使うものの番号
- `float weight = 0.0f` — 可変フォントの太さ(wght 軸)。0 なら 400(CSS の normal。軸の範囲に無ければ軸の既定)
- `guid id` — 空なら新しく作る(字のキャッシュはフォントの id で引くので、別のフォントに同じ id を付けない)

### `ne::ui::font`(クラス)

```cpp
class font
```

フォント(.nfont を読み込んだもの)

- `static constexpr std::string_view asset_type = "font"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "フォント"` — ログに出すアセットの種類の名前
- `static result<font> load( std::vector<std::byte> file, const guid& font_id )` — 変換済みのファイル(.nfont)を検証して読む
- `static result<font> from_font_file( std::vector<std::byte> font_file, const font_file_options& options = {} )` — 元のフォントのファイル(TTF / OTF / TTC)から直接作る(テストとツール用)
- `const guid& id() const noexcept` — アセットの GUID
- `const font_metrics& metrics() const noexcept` — 字の高さの情報
- `const font_weight_range& weight_range() const noexcept` — 太さの範囲
- `u32 glyph_count() const noexcept` — 字の形の数
- `bool has_glyph( char32_t codepoint ) const noexcept` — その文字の字形を持つ(フォールバックの判定)

#### `impl`(構造体)

```cpp
struct impl
```

実装(engine/src/ui の中だけ)

- `const impl& internal() const noexcept` — 実装(engine/src/ui の中だけ)

### 関数・定数・型の別名・マクロ

- `using font_asset = asset::asset<font>` — フォントのアセット参照
- `using font_assets = asset::file_assets<font>` — フォントのアセットのストレージ(非同期の読み込み。asset/file_assets.h)

<a id="ne-ui-font_library-h"></a>

## `ne/ui/font_library.h`

フォントの系統(family)と言語。UI の文字の要素が、どのフォントを使うかを決める。

```cpp
ui::font_library fonts;
fonts.add( "body", noto_jp, { "ja" } );                             // 言語を付けると、その言語のときに先に使う
fonts.add( "body", noto_sc, { "zh-Hans", "zh-CN", "zh-SG", "zh" } );
fonts.add( "body", noto );                                          // 言語を付けないもの(どの言語でも)
fonts.add( "title", my_title_font );                                // 自分で選んだフォントの系統
fonts.set_language( "ja-JP" );                                      // 変えると、使っている UI が文字を並べ直す
doc.set_fonts( fonts );   // document / immediate / ui_root / title_bar。fonts はそれより長く生かす
```

- 系統の並び(先頭から字を探す。text_system::layout() のフォールバック): 今の言語に合うフォント(詳しいタグで合うものから。ne/core/language.h の language_fallbacks())→ 言語を付けないフォント → 残りのフォント。同じ組の中は足した順。漢字は同じ文字でも言語で字形が違う(日本語と中国語など)ので、言語のフォントを先に置いて選び分ける。既定の系統でない系統は、その後に既定の系統のフォントを続ける(題字のフォントに無い字は本文のフォントで出す)
- 文字の要素は text_content::family(スタイルシートの font-family、リッチテキストの <font=…>、immediate の push_font())で系統を選ぶ。空か、知らない系統なら既定の系統(最初に足した系統)
- 要素ごとの言語(document::set_language()、.nui の lang 属性。HTML の lang と同じ)があれば、今の言語の代わりにその言語で並べる(fonts( family, language ))。言語の名前を並べる所(「简体中文」「한국어」)を、それぞれの言語の字形で出すため
- フォントは足した側が持つ(font_library より長く生かす)。ゲームスレッドで使う

### `ne::ui::font_library`(クラス)

```cpp
class font_library final : non_copyable
```

フォントの系統と言語の表(文字の要素が使うフォントを決める)

- `font_library() = default` — 空で作る
- `void add( std::string_view family, const font& f, std::initializer_list<std::string_view> languages = {} )` — family の最後に font を足す。languages(BCP 47)を付けると、その言語のときに言語を付けないものより先に使う
- `void add( std::string_view family, const font& f, std::span<const std::string_view> languages )` — 系統にフォントを足す(対応する言語も)
- `void add_from( const font_library& other )` — other の系統・フォント・言語をコピーして足す(other のフォントは other に足した側が持つ)。clear() で空にする
- `void clear()` — 空にする
- `void set_language( std::string_view tag )` — 今の言語(BCP 47)。変えると系統の並びを作り直し、version() が増える
- `const std::string& language() const noexcept` — 今の言語
- `std::span<const font* const> fonts( std::string_view family = {} ) const noexcept` — family の並び。空か、知らない系統なら既定の系統(最初に足した系統。何も無ければ空)
- `std::span<const font* const> fonts( std::string_view family, std::string_view tag ) const` — language(BCP 47)を今の言語とみなした並び(空なら fonts( family ) と同じ)。言語ごとに覚えておく(add() で作り直す)
- `bool contains( std::string_view family ) const noexcept` — 系統がある
- `const std::string& default_family() const noexcept` — 既定の系統
- `u64 version() const noexcept` — 並びが変わるたびに増える(add()・set_language())。使う側はこれで並べ直しを知る

<a id="ne-ui-icons-h"></a>

## `ne/ui/icons.h`

ui::icons: 線で描くアイコン(組み込みのものと、アプリが add_icons() で足したもの)。24×24 の格子に、太さ 2 の線(端とつなぎ目は丸い)で描く細い線のアイコン。画像もフォントも使わず draw_list の線と円で描くので、どの大きさ・倍率でもにじまない。

```cpp
.nui:  <box class="button"><icon name="play" class="icon"/><text class="button-label">@card.run</text></box>
C++:   doc.create_icon( parent, "play" );
.nss:  .icon { width: 16px; height: 16px; }   大きさは要素の大きさ(内側の正方形に合わせる)。色は文字の色(color。先祖から受け継ぐ)
```

形は小さな経路の書き方で書く: M x y(始点)、L x y(直線)、Q cx cy x y(2次曲線)、Z(始点へ閉じる)、O cx cy r(円)。

### `ne::ui::icon_shape`(構造体)

```cpp
struct icon_shape
```

読んだ形(格子の座標)

#### `segment`(構造体)

```cpp
struct segment
```

形の線分 1 つ

##### `kind`(列挙)

```cpp
enum class kind : u8
```

線分の種類(直線・曲線・円弧)

- `line` — 直線(points[ 0 ] → points[ 1 ])
- `quadratic` — points[ 0 ] → points[ 2 ](制御点 points[ 1 ])
- `circle` — 中心 points[ 0 ]、半径 points[ 1 ].x

- `kind type = kind::line` — 種類
- `glm::vec2 points[ 3 ] = {}` — 点

- `std::vector<segment> segments` — 線分

### `ne::ui::icon_source`(構造体)

```cpp
struct icon_source
```

足すアイコンの名前と形

- `std::string_view name` — 名前
- `std::string_view path` — 形(経路の書き方)

### 関数・定数・型の別名・マクロ

- `inline constexpr float icon_grid = 24.0f` — アイコンの格子の大きさ(24 × 24)
- `inline constexpr float icon_stroke_width = 2.0f` — 格子での線の太さ
- `void add_icons( std::span<const icon_source> icons )` — アプリのアイコンを足す(名前と形はコピーする)。<icon name> と create_icon() で、組み込みのものと同じように使える。使う画面を作る前に呼ぶ。エディタの UI のプレビューにも出すなら、ゲームとエディタの両方が起動のときに通る所で呼ぶ(app::runtime_desc を作る関数など)。足した名前をもう一度渡すと形を替え、組み込みのものと同じ名前はログに出して足さない
- `std::span<const std::string_view> icon_names() noexcept` — アイコンの名前の一覧(add_icons() を呼ぶまで有効)
- `const icon_shape* find_icon( std::string_view name ) noexcept` — 名前のアイコンを探す(無ければ nullptr)
- `icon_shape parse_icon_path( std::string_view path )` — 経路の書き方を読む(書き間違いは、読めた所まで)
- `void paint_icon( draw_list& list, const icon_shape& icon, const rect& box, color stroke )` — box(物理ピクセル)の内側の正方形(中央)に描く
- `canvas_painter icon_painter( std::string_view name )` — canvas の要素の描く関数(document::create_icon() が使う)。知らない名前はログに出し、何も描かない

<a id="ne-ui-immediate-h"></a>

## `ne/ui/immediate.h`

ui::immediate: 即時型の UI(デバッグ用。Dear ImGui の代わり)。

```cpp
gui.begin_frame( input, dt );
if( gui.begin_window( "統計" ) )
{
    gui.text( std::format( "FPS {:.0f}", fps ) );
    if( gui.button( "リセット" ) ) { ... }
    gui.checkbox( "影", shadows );
    gui.slider( "露出", exposure, -4.0f, 4.0f );
}
gui.end_window();                     // begin_window() が false でも呼ぶ
gui.end_frame( viewport, dpi_scale );   // 呼ばれなかったウィジェットを消し、レイアウトを求める
gui.paint( draw_list );
```

- 中身は保持型の ui::document。呼び出しを ID で要素に対応させ、前のフレームと同じ要素を使い回す(作り直さない)。文字は変わったときだけ並べ直す。そのフレームに呼ばれなかったウィジェットの要素は end_frame() で消す。呼ぶ順が変わったら要素の順も並べ替える。
- ID: ラベルの文字列と ID の積み重ね(ウィンドウ、push_id)から作る。"保存##2" の ## より後は表示しない区別用。ラベルの無いウィジェット(text、begin_row など)は、コンテナの中の順番で決める。同じ ID を1フレームに2回使うとログに出す。
- 見た目は組み込みのスタイルシート(style() で規則を足せる)。クラス: window、window-title、window-content、button、checkbox、check-box、slider、slider-track、slider-fill、slider-input、separator、header、field、t(文字)、muted。
- 入力の判定は前のフレームのレイアウトで行う(ui::interaction と同じ)。ゲームは wants_pointer() / wants_keyboard() が true の間、その入力を使わない。キーボード・ゲームパッドでのフォーカスの移動は既定で使わない(ゲームの操作とぶつかるため)。
- ウィンドウ: 題名の帯をドラッグして動かす、▾ で折りたたむ、右下をドラッグして大きさを変える、押すと手前に出る。位置・大きさ・折りたたみは、ウィンドウが消えてもプロセスの間は覚えておく。
- スライダー: 押した位置・ドラッグで値を変える。Ctrl を押しながらクリックすると数値を入力できる(Enter で決め、Esc でやめる)。
- グラフ(plot_lines / plot_histogram)、進み具合(progress_bar)、文字の入力フィールド(input_text。IME は text_input_area() を window::set_text_input() に渡す)、選択肢(combo。押すと一覧を ui_root のポップアップのレイヤーに出す。外を押す・コンボボックスをもう一度押す・Esc で閉じる)、表(begin_table / table_row。列の幅は比で決める)、色の見本(color_swatch)。
- 右クリックのメニュー(ui::context_menu):

```cpp
    gui.plot_lines( "フレーム", values );
    if( gui.begin_context_menu() )            // 直前のウィジェットを右クリック(Shift+F10)したら開く。開いている間 true
    {
        if( gui.menu_item( "リセット" ) ) { ... }
        gui.menu_item( "一時停止", paused );   // チェック(選ぶと反転)
        if( gui.begin_menu( "表示" ) ) { gui.menu_item( "線" ); gui.end_menu(); }
        gui.menu_separator();
        gui.end_context_menu();
    }
メニューは ui_root のポップアップのレイヤーに出し、開いている間のポインタ・キーは ui_root がそこへ渡す(ほかのウィジェットには来ない)。
開いている間は wants_pointer() / wants_keyboard() も true。選んだフレームに、その項目の
menu_item() が true を返す(項目の ID はメニューの ID とラベル・子のメニューのラベルの積み重ね)。
```

スレッド: ゲームスレッドで使う。描画スレッドへは paint() した draw_list を渡す。

### `ne::ui::tree_node_options`(構造体)

```cpp
struct tree_node_options
```

木の項目(immediate::begin_tree_node())

- `bool leaf = false` — 子が無い(開くマークを出さない)
- `bool selected = false` — 選んでいる見た目にする
- `bool default_open = false` — 初めて出すとき開いておく

### `ne::ui::tree_node_result`(構造体)

```cpp
struct tree_node_result
```

tree_node() の結果(開いている・押した)

- `bool open = false` — 開いている(子を書いて end_tree_node() を呼ぶ)
- `bool clicked = false` — 名前をクリックした(開くマークのクリックは開閉だけ)

### `ne::ui::window_options`(構造体)

```cpp
struct window_options
```

window の設定(位置・大きさなど)

- `glm::vec2 position = glm::vec2( 20.0f )` — 初めて出すときの位置(論理ピクセル)
- `glm::vec2 size = glm::vec2( 300.0f, 0.0f )` — 幅・高さ(論理ピクセル。高さ 0 なら中身に合わせる)
- `bool collapsed = false` — 初めは折りたたんでおく
- `bool resizable = true` — 大きさを変えられる
- `bool docked = false` — 決まった場所に置く(ドッキングのパネルの中など): position と size を毎フレームそのまま使い、題名の帯と大きさのつまみを出さず、動かせない・折りたためない。高さ 0 は使えない(size の高さで切る)。クラス docked

### `ne::ui::plot_options`(構造体)

```cpp
struct plot_options
```

グラフ(plot_lines / plot_histogram)

- `float min = 0.0f` — 縦の範囲の下端の値(min と max が同じなら値から決める)
- `float max = 0.0f` — 上端の値(0 なら自動)
- `float height = 60.0f` — グラフの高さ(論理ピクセル)
- `color line = color::rgb( 0x7CF2B0 )` — 線の色
- `color fill = color::rgba( 0x7CF2B030 )` — plot_lines の線の下の塗り(histogram は棒の色に line を使う)
- `std::span<const float> guides` — 目盛りの値(横の点線で描く。呼んだ時点でコピーする)

### `ne::ui::input_text_options`(構造体)

```cpp
struct input_text_options
```

input_text の設定

- `u32 max_length = 0` — 文字の数の上限(0 なら無し)
- `std::string_view placeholder` — 空のときに薄く出す文字

### `ne::ui::immediate_settings`(構造体)

```cpp
struct immediate_settings
```

immediate の設定

- `interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false }` — 入力の設定
- `ui::clipboard* text_clipboard = nullptr` — 数値の入力でコピー・貼り付けに使う(nullptr なら使わない)
- `ui_root* root = nullptr` — ほかの UI と一緒に使う ui_root(ポインタ・キーボードの振り分けとポップアップのレイヤー)。nullptr なら自分で持つ(この UI だけのとき。begin_frame( input, dt ) に生の入力を渡し、paint() がポップアップのレイヤーも描く)
- `int order = 100` — ui_root に登録するときの重なりの順(大きいほど手前)

### `ne::ui::immediate`(クラス)

```cpp
class immediate final : non_copyable
```

即時型の UI(デバッグ用。毎フレーム関数を呼んで作る)

- `explicit immediate( text_system& text_engine, const immediate_settings& settings = {} )` — text_system を受け取って作る
- `void set_fonts( const font_library& fonts )` — 系統と言語(font_library.h。immediate より長く生かす)
- `style_sheet& style() noexcept` — アプリのレイヤーのスタイルシート(組み込みの見た目の後に重なる。同じ詳しさならこちらが勝つ)。規則を足したら style_changed() を呼ぶ
- `void style_changed() noexcept` — スタイルを変えたことを知らせる
- `void begin_frame( const platform::input_state& frame_input, float delta_time )` — --- 1 フレーム ---自分の ui_root のとき: 生の入力を渡す(end_frame() まで生かしておく)
- `void begin_frame( float delta_time )` — 共有の ui_root のとき: root.begin_frame() の後に呼ぶ(入力は root.input( layer() ))
- `void end_frame( glm::vec2 viewport, float scale )` — viewport は物理ピクセル、scale は DPI の倍率
- `void paint( draw_list& list ) const` — 描く
- `bool wants_pointer() const noexcept` — begin_frame() の直後から使える(ゲームの UI に入力を渡すか決めるため) ポインタがウィンドウの上にある、か押している(capturing)
- `bool capturing() const noexcept` — 押したまま(要素かスクロールバー。interaction::capturing)
- `bool wants_keyboard() const noexcept` — 文字・数値を入力している(フォーカスが入力フィールドにある)か、右クリックのメニューを出している
- `bool took_press() const noexcept` — このフレームにウィンドウの上を押した。ゲームの UI はフォーカスを外す(両方の入力フィールドに文字が入らないように)
- `std::optional<rect> text_input_area() const noexcept` — IME の候補ウィンドウの位置(キャレット。物理ピクセル)。入力していなければ無し。end_frame() の後に使う
- `bool wants_text_input() const noexcept` — IME を使うか(window::set_text_input)
- `bool committed_composition() const noexcept` — 入力フィールドが変換中のままフォーカスを失い、変換中の文字列をそのフィールドに確定した(window::cancel_composition() を呼ぶ)
- `platform::cursor_shape cursor() const noexcept` — 乗っているウィジェットに合うカーソルの形
- `bool animating() const noexcept` — アニメーション中
- `void push_id( std::string_view id )` — ID の積み重ねに文字列を足す(同じラベルのウィジェットを区別する)
- `void push_id( i64 id )` — ID の積み重ねに足す
- `void pop_id()` — ID の積み重ねから戻す
- `void push_font( std::string_view family )` — --- フォントの系統 ---後に置くウィジェットの字を、set_fonts() で渡した font_library の系統 family にする(pop_font() まで。入れ子にできる)。ウィジェットごとに覚えていて、系統が変わったときだけ並べ直す
- `void pop_font()` — フォントを戻す
- `bool begin_window( std::string_view title, const window_options& options = {}, bool* open = nullptr )` — --- ウィンドウと並べ方 ---中身を描くなら true(折りたたんでいれば false)。どちらでも end_window() を呼ぶ。open を渡すと × を出し、押すと *open を false にする
- `void end_window()` — ウィンドウを終える
- `void begin_row()` — ウィジェットを横に並べ始める(end_row() まで)
- `void end_row()` — 行を終える
- `void separator()` — 区切りの線
- `bool collapsing_header( std::string_view label, bool default_open = false )` — 折りたためる見出し。開いていれば true(中身は続けて呼ぶ。入れ子にはしない)
- `tree_node_result begin_tree_node( std::string_view label, const tree_node_options& options = {} )` — 木の項目。open なら子(ウィジェットやさらに木の項目)を続けて書き、end_tree_node() を呼ぶ。子は字下げして並ぶ
- `void end_tree_node()` — 木の節を終える
- `void text( std::string_view content )` — 文字を出す
- `template <class... Args> void text( std::format_string<Args...> format, Args&&... args )` — 文字を出す(std::format の形)
- `void text_muted( std::string_view content )` — 文字を薄い色で出す
- `void label_value( std::string_view label, std::string_view value )` — 左に名前、右に値を出す
- `bool button( std::string_view label )` — ボタン(押したら true)
- `bool checkbox( std::string_view label, bool& value )` — チェックボックス(変えたら true)
- `bool slider( std::string_view label, float& value, float min, float max, int decimals = 3 )` — 値を変えたら true。decimals は値を表示する小数点以下の桁数
- `bool slider( std::string_view label, int& value, int min, int max )` — 整数のスライダー(変えたら true)
- `bool drag_float( std::string_view label, float& value, float speed = 0.01f, int decimals = 3 )` — 範囲の無い数: 左右にドラッグすると 1 ピクセルあたり speed だけ増減する。Ctrl+クリックで数値を入力する。変えたら true
- `bool drag_int( std::string_view label, int& value, float speed = 0.1f )` — ドラッグで変える整数(変えたら true)
- `void plot_lines( std::string_view label, std::span<const float> values, const plot_options& options = {} )` — 折れ線のグラフ(values は呼んだ時点でコピーする)。samples のバージョンは first / count で一部を出す(paint() まで生かしておく)
- `void plot_lines( std::string_view label, const waveform_summary& samples, double first, double count, const plot_options& options = {} )` — 折れ線のグラフ
- `void plot_histogram( std::string_view label, std::span<const float> values, const plot_options& options = {} )` — 棒グラフ
- `void progress_bar( float fraction, std::string_view overlay = {} )` — 進み具合のバー(fraction は 0〜1)
- `bool input_text( std::string_view label, std::string& value, const input_text_options& options = {} )` — 文字の入力フィールド(変えたら true)
- `bool combo( std::string_view label, int& index, std::span<const std::string_view> items )` — コンボボックス(選んだら true)
- `void begin_table( std::string_view id, std::span<const float> weights = {} )` — 表: begin_table() の後に table_row() を行の数だけ呼ぶ。列の幅は weights の比(空なら等しく)
- `void table_row( std::span<const std::string_view> cells, bool header = false )` — 表の行
- `void end_table()` — 表を終える
- `void color_swatch( std::string_view label, color value )` — 色の見本
- `bool begin_context_menu( std::string_view id = {} )` — --- 右クリックのメニュー ---直前のウィジェット(last_node())が右クリック・Shift+F10・アプリケーションキーで求められたら開き、開いている間 true。true なら中身を書いて end_context_menu() を呼ぶ。id は同じウィジェットに2つ付けるときの区別
- `void end_context_menu()` — 右クリックのメニューを終える
- `bool menu_item( std::string_view label, std::string_view shortcut = {}, bool enabled = true )` — メニューの項目(選んだら true)
- `bool menu_item( std::string_view label, bool& checked, bool enabled = true )` — チェックのあるメニューの項目(選んだら checked を反転して true)
- `bool begin_menu( std::string_view label, bool enabled = true )` — 子のメニュー: 開いているかによらず中身を書く(乗ったときにすぐ出せるように)。true なら end_menu() を呼ぶ
- `void end_menu()` — メニューを終える
- `void menu_separator()` — メニューの区切り
- `bool context_menu_open() const noexcept` — 右クリックのメニューが開いている
- `const document& doc() const noexcept` — 要素の木
- `interaction& input() noexcept` — 入力
- `ui::context_menu& menu() noexcept` — 右クリックのメニュー
- `node combo_list() const noexcept` — 開いている選択肢の一覧(ポップアップのレイヤーの要素。無ければ無効)と行
- `node combo_row( std::size_t index ) const noexcept` — コンボボックスのリストの行
- `ui_layer layer() const noexcept` — ui_root に登録したレイヤー
- `ui_root& root() noexcept` — ポップアップのレイヤーをまとめる ui_root
- `node last_node() const noexcept` — 直前に呼んだウィジェットの一番外の要素
- `u32 id_conflicts() const noexcept` — 同じ ID を同じフレームに 2 回使った回数
- `u32 created_count() const noexcept` — 作った要素の数(ウィジェットの一番外の要素。通算)
- `std::size_t widget_count() const noexcept` — ウィジェットの数
- `node place( widget_id id, const std::function<node( node parent )>& make )` — 今のコンテナの中に、ID で使い回す要素を置く(無ければ make で作る)。ウィジェットを足すときに使う
- `widget_id make_id( std::string_view label ) const noexcept` — ラベルから ID を作る

### 関数・定数・型の別名・マクロ

- `using widget_id = u64` — ウィジェットの ID

<a id="ne-ui-interaction-h"></a>

## `ne/ui/interaction.h`

ui::interaction: ui::document への入力(ポインタ、キーボード、ゲームパッド)。

- process() に1フレーム分の入力を渡すと、そのフレームのイベント(ui::event)の一覧を作る。ゲーム側は一覧を読むか、clicked( node ) / hovered( node ) / pressed( node ) などで問い合わせる(コールバックは登録しない。ECS の system や即時型の API から扱いやすくするため)。
- 問い合わせは、子孫で起きたものも先祖で受け取れる(バブリング。CSS の :hover と同じく、乗っている要素の先祖も hovered)。
- 当たり判定には、直前の document::update() のレイアウト(画面に見えているもの)を使う。1 フレームの順: input を読む → process() → ゲームがスタイルを変える → document::update() → paint()。

ポインタ: 乗った・離れた、押す・離す、クリック(押した要素の中で離した)、

```cpp
ドラッグ(visual_style::draggable の要素か子孫を押して、一定の距離を動かした。ドラッグになるとクリックにはならない)、
キャプチャ(押している間は、外へ出ても押した要素が受け取る)、ホイール(一番近いスクロールできる要素をずらす)。
スクロールバー: つまみをドラッグしてずらし、溝を押すと1画面分ずらす(押し続けると、つまみがカーソルに届くまで繰り返す)。乗っている・ドラッグしている間は太く描く
(スクロールバーを押しても、下の要素には press / click は届かない)。
```

状態: 乗っている要素と先祖に state_bit::hover、押している要素と先祖に state_bit::pressed、フォーカスの要素に state_bit::focus

```cpp
(キーボード・ゲームパッドで移したなら state_bit::focus_visible も)、フォーカスの要素と先祖に state_bit::focus_within を付ける(スタイルシートの :hover などに使う)。
```

フォーカス: visual_style::focusable の要素。Tab / Shift+Tab で要素の順に、矢印キー・十字キー・左スティックで

```cpp
指した方向の一番近い要素に移る(押し続けると繰り返す)。Enter / Space / A で決定(クリックとして届く)、
Esc / B で戻る(cancelled())。移った先がスクロールの中なら見える位置までずらす。
```

スクロール: 右スティックと PageUp / PageDown で、フォーカスの要素を囲むスクロールする要素をずらす(無ければ、画面で一番大きいもの。選ぶ物の無い長い文章も読める)。端まで来たら、その外側のスクロールする要素をずらす。

右クリックのメニュー: 右ボタンで押した要素の上で離すか、Shift+F10・アプリケーションキー(フォーカスのある要素)で

```cpp
event_type::context_menu が届く(context_requested())。メニューは ui::context_menu(ui::ui_root のポップアップのレイヤーに出す)。
```

いくつもの UI の間の振り分け(どの UI にポインタ・キーボードを渡すか、ポップアップ)は ui::ui_root。

### `ne::ui::input_source`(列挙)

```cpp
enum class input_source : u8
```

入力の元

- `pointer` — ポインタ
- `keyboard` — キーボード
- `gamepad` — ゲームパッド

### `ne::ui::event_type`(列挙)

```cpp
enum class event_type : u8
```

イベントの種類

- `pointer_enter` — ポインタが乗った(target は乗った要素。先祖には届けない)
- `pointer_leave` — ポインタが外れた
- `press` — ボタンを押した(左・右・中)
- `release` — 離した
- `click` — 左ボタンで押して離した、または決定のボタン。target は押した要素(押した位置から遊びの距離より動いたなら、押した要素と離した要素の共通の先祖)
- `double_click` — 同じ要素を続けて2回押した(2 回目を押したとき。Windows と同じ。press の後に届く。3 回目は新しい1回目)。間隔と位置の差は input_state::double_click_time / double_click_distance(OS の設定)
- `drag_start` — ドラッグが始まった(押した位置から遊びの距離より動いた)
- `drag` — ドラッグ中(delta は前のフレームからの移動量。物理ピクセル)
- `drag_end` — ドラッグが終わった
- `focus` — フォーカスが来た
- `blur` — フォーカスが外れた
- `cancel` — 戻る操作(Esc・B ボタン。target はフォーカスのある要素。無ければ空)
- `adjust` — 値を変える操作(visual_style::adjustable の要素にフォーカスがあるときの左右の方向。押し続けると繰り返す。delta.x が右なら 1、左なら -1)
- `context_menu` — 右クリックのメニューを出す(右ボタンで押して、ほとんど動かさずに離した要素、または押した要素と離した要素の共通の先祖。Shift+F10・アプリケーションキーならフォーカスのある要素で、source が keyboard、position はその左下)

### `ne::ui::event`(構造体)

```cpp
struct event
```

要素へのイベント 1 つ

- `event_type type = event_type::click` — 種類
- `node target` — イベントの要素
- `input_source source = input_source::pointer` — 入力の元
- `platform::mouse_button button = platform::mouse_button::left` — マウスのボタン
- `glm::vec2 position = glm::vec2( 0.0f )` — ポインタの位置(物理ピクセル)
- `glm::vec2 delta = glm::vec2( 0.0f )` — 動いた量(ドラッグ・ホイール)
- `u32 index = 0` — このフレームのイベントの一覧の中の番号(interaction::handle() に渡すと処理済みにできる)

### `ne::ui::interaction_settings`(構造体)

```cpp
struct interaction_settings
```

入力の設定

- `float drag_threshold = 4.0f` — ドラッグとみなす移動量(論理ピクセル)。これ以内で離せば、要素の外でも押した要素のクリック
- `float wheel_step = 48.0f` — ホイール 1 ノッチでずらす量(論理ピクセル)
- `float smooth_scroll_time = 0.08f` — ホイールとフォーカスの移動によるスクロールを滑らかにする時定数(秒。0 ならすぐにずらす)
- `float repeat_delay = 0.35f` — 方向やスクロールバーの溝を押し続けたときに繰り返し始めるまで(秒)
- `float repeat_interval = 0.1f` — キーを押し続けたときの繰り返しの間隔(秒)
- `float stick_threshold = 0.5f` — 左スティックを方向の入力とみなす倒し具合(0〜1)
- `float stick_scroll_speed = 1000.0f` — 右スティックを倒し切ったときにずらす速さ(論理ピクセル/秒)
- `bool keyboard_navigation = true` — 矢印キー・Tab・Enter・Space・Esc・PageUp・PageDown を使う(ゲームが使うなら false)
- `bool gamepad_navigation = true` — ゲームパッドでフォーカスを動かし、スクロールする
- `bool context_menu_keys = true` — Shift+F10・アプリケーションキーで右クリックのメニューを出す

### `ne::ui::interaction`(クラス)

```cpp
class interaction final : non_copyable
```

入力を扱うクラス。中身は役割ごとの実装(ポインタ・フォーカス・スクロール・スクロールバー。engine/src/ui/interaction_parts.h)

- `explicit interaction( document& doc, const interaction_settings& options = {} )` — document と設定を受け取って作る
- `void set_navigation( bool keyboard, bool gamepad ) noexcept` — キーボード・ゲームパッドでフォーカスを動かすか(interaction_settings の keyboard_navigation・gamepad_navigation。ゲームの画面の UI は、メニューを開いている間だけ有効にする、など)
- `const interaction_settings& settings() const noexcept` — 設定
- `void process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time )` — 1 フレーム分の入力を処理する(前のフレームのイベントは消える)
- `const platform::input_state& frame_input() const noexcept` — 直前の process() に渡した入力(コピー)と経過時間(秒)。この interaction を持つウィジェット(text_field など)が、文字の入力・キャレットの点滅に読む
- `float frame_delta() const noexcept` — 前のフレームからの時間(秒)
- `std::span<const event> events() const noexcept` — このフレームのイベント
- `void handle( const event& e ) noexcept` — イベントを処理済みにする(コピーでもよい)。問い合わせ(clicked・double_clicked・context_requested)は処理済みのイベントを見ない。入れ子のウィジェットのうち先に処理した方が取る(右クリックのメニューの求めなど)。次の process() で消える
- `bool handled( const event& e ) const noexcept` — イベントを処理済みにした
- `bool hovered( node n ) const noexcept` — 問い合わせ(n か、その子孫で起きたものを含む) ポインタが乗っている
- `bool pressed( node n ) const noexcept` — 押している最中(ポインタの左ボタン、またはフォーカスで決定のボタン)
- `bool clicked( node n ) const noexcept` — このフレームでクリック(決定)された
- `bool double_clicked( node n ) const noexcept` — このフレームでダブルクリックされた
- `bool dragging( node n ) const noexcept` — n(か子孫)を押してドラッグしている(draggable の要素だけ)
- `std::optional<event> context_requested( node n ) const noexcept` — このフレームに n(か子孫)で右クリックのメニューを求められた(そのイベント。position にメニューを出す)
- `glm::vec2 drag_delta() const noexcept` — このフレームのドラッグの移動量(物理ピクセル)
- `bool cancelled() const noexcept` — このフレームに戻る操作をした(Esc・B ボタン。event_type::cancel を handle() したら false)
- `node hover_target() const noexcept` — ポインタの下の要素
- `node press_target() const noexcept` — 押している要素
- `bool capturing() const noexcept` — ポインタを押したまま、要素かスクロールバーのつまみ・溝をつかんでいる(キャプチャ)。離すまでは、カーソルがほかの UI の上へ行ってもこの interaction にポインタを渡し続ける(ほかの UI には渡さない)
- `node focus() const noexcept` — フォーカスのある要素
- `bool focused( node n ) const noexcept` — 要素にフォーカスがある
- `bool focus_within( node n ) const noexcept` — n か子孫にフォーカスがある
- `bool focus_visible() const noexcept` — フォーカスをキーボード・ゲームパッドで移した(枠を見せる)
- `void set_focus( node n, input_source source = input_source::pointer )` — フォーカスを移す
- `void set_focus_scope( node n ) noexcept` — フォーカスを n とその子孫の中だけで動かす(閉じるまでほかを操作させない窓。ui::confirm_dialog が使う)。空なら制限を外す。制限している間は、キーボードとゲームパッドの操作を設定(interaction_settings・set_navigation())に依らず有効にし、n の外や何も無い所を押してもフォーカスを外さない。n が消えたら制限も消える。ポインタは止めない(n を画面全体に広げて受け止める)
- `node focus_scope() const noexcept` — フォーカスを動かす範囲(無ければ空)
- `void blur() noexcept` — 次の process() でフォーカスを外す(blur のイベントを出す)。ほかの UI か何も無い所を押したときに ui_root が呼ぶ
- `bool blur_pending() const noexcept` — フォーカスを外す途中
- `bool animating() const noexcept` — 滑らかなスクロールの途中か(メッセージを待つツールは、true の間は描き続ける)
- `void shift_scroll( node n, glm::vec2 delta )` — スクロールの量を delta(論理ピクセル)だけずらす。滑らかなスクロールの途中なら行き先も同じだけずらして続ける(document::set_scroll() だとゲームが動かしたとみなして止まる)。中身の上の方の高さが変わったときに、見ている所を画面の同じ位置に残すのに使う(ui::virtual_list)
- `platform::cursor_shape cursor() const noexcept` — 乗っている要素(か先祖)の visual_style::cursor。window::set_cursor() に渡す
- `bool wants_pointer() const noexcept`

  app::input_focus に渡すレイヤーの形(app::input_layer)。画面の UI は frame.focus.add( interaction ) で渡す:

  ```cpp
  wants_pointer(): ポインタがルートでない要素かスクロールバーの上にあるか、押したまま(capturing)。ルート(画面全体)は「何も無い所」
  wants_keyboard(): フォーカスが文字の入力を受ける要素(visual_style::text_input。text_field)にあるか、フォーカスの範囲を決めている(set_focus_scope)
  text_input_area() / committed_composition(): document に登録したウィジェット(text_field)が答える
  ```

- `bool wants_keyboard() const noexcept` — キーボードを使う(文字の入力フィールドにフォーカスがあるか、フォーカスの範囲を決めている)
- `std::optional<rect> text_input_area() const` — 文字の入力の範囲(IME の位置。無ければ nullopt)
- `bool committed_composition() const` — このフレームに IME の変換が確定した

<a id="ne-ui-localization-h"></a>

## `ne/ui/localization.h`

UI の文字の翻訳: .nui に "@キー" と書いた文字の要素とツールチップ(tooltip 属性)を、表(text_lookup)の今の言語の文字にする。

```cpp
ui::string_table strings;   // または editor::text_catalog(ツールのテキスト)
ui::document_localizer localizer( doc, strings );
localizer.apply( instance.root() );   // 作った要素のうち "@" で始まる文字とツールチップを覚えて訳す
localizer.refresh();                  // 毎フレーム: 表の version() が変わったら書き直す
```

- "@@" で始まる文字は、先頭の "@" を 1 つ外してそのまま出す("@" そのものを出す)
- 表に無いキーは書いたまま("@キー")出し、missing() で分かる(エディタがマークを付ける)
- 訳はスタイルの無い文字として入れる(リッチテキスト <rich> の中の一部は訳さない)

### `ne::ui::text_lookup`(クラス)

```cpp
class text_lookup
```

キーから今の言語の文字を引く表

- `virtual std::optional<std::string_view> find( std::string_view key ) const = 0` — キーの文を引く(無ければ無し)
- `virtual u64 version() const noexcept = 0` — 言語や中身が変わるたびに増える番号

### `ne::ui::document_localizer`(クラス)

```cpp
class document_localizer final : non_copyable
```

document の "@キー" の文字の要素を、今の言語の文字にする

- `document_localizer( document& doc, const text_lookup& texts )` — document とテキストの表を受け取って作る
- `void apply( node root )` — root と子孫の文字の要素とツールチップのうち、"@" で始まるもの(.nui に書いたまま)を覚え、訳す。消えた要素は忘れる
- `void refresh()` — 表が変わっていれば(text_lookup::version())、覚えた要素を書き直す。毎フレーム呼んでよい
- `void clear() noexcept` — 覚えている要素を空にする
- `std::size_t size() const noexcept` — 覚えている要素の数
- `std::vector<std::pair<node, std::string>> missing() const` — 表に無いキー(要素とキー。apply() / refresh() の時点)
- `std::optional<std::string_view> key_of( node n ) const noexcept` — 覚えた文字の要素のキー(無ければ無し。ツールチップのキーは含まない)

### 関数・定数・型の別名・マクロ

- `std::optional<std::string_view> localized_key( std::string_view text ) noexcept` — 文字の要素の文字が訳すもの("@キー"。空白・改行を含まず、"@@" で始まらない)ならキー。エディタがプロジェクトのキーを集めるときも
- `std::string localized_text( const text_lookup& texts, std::string_view written )` — 書いた文字("@キー"・"@@…"・ふつうの文字)を、見せる文字にする(表に無いキーは書いたまま)

<a id="ne-ui-markup-h"></a>

## `ne/ui/markup.h`

ui::markup: 要素の木を書いたファイル(.nui)を読み、document に要素を作る。見た目は .nss(クラス)に書き、.nui には構造と名前を書く。

```cpp
<!-- コメント -->
<panel id="inventory" class="inventory">          知らない名前のタグは box と同じ(名前を先頭のクラスにする)
  <box class="header">
    <text class="title">インベントリ</text>         文字(空白と改行は1つの空白にまとめる。white-space: pre-line などなら残す。&lt; &gt; &amp; &quot; &#10;(改行))
    <box id="close" class="control close">×</box>  box の中に直接書いた文字は、クラスの無い text の要素になる
  </box>
  <slot id="search" class="search-slot"/>          アプリが C++ のウィジェット(virtual_grid、canvas など)を置くコンテナ
  <rich id="description"><b>説明</b></rich>       リッチテキスト(ne/ui/rich_text.h。中身をそのまま渡す。&#10; は改行)
  <image id="coin" image="coin"/>                   画像(document::set_inline_image で登録した名前)
  <image src="textures/coin.png"/>                  画像(assets/ からのパス。app::ui_images が読み込む)
  <icon name="play" class="icon"/>                  線のアイコン(ne/ui/icons.h。大きさは .nss で、色は文字の色)
  <box style="padding: 8px; gap: 4px"/>           その要素だけのスタイル(.nss の宣言と同じ書き方。CSS のインラインの style と同じく
                                                    規則より強い: document::set_inline_style。transition・animation は書けない)
  <box lang="zh-Hans"><text>简体中文</text></box>   言語(document::set_language。子孫の文字はその言語の字形のフォントで)
  <box id="new" tooltip="@hud.new_hint"/>          ツールチップ(document::set_tooltip。乗ると出す: ui::tooltip。文字の要素に書くと
                                                    当たり判定も付く。"@キー" は document_localizer が訳す)
</panel>

<!-- 入力のウィジェット(ne/ui/widgets.h と同じもの。作って値をつなぐのは ui::markup_widgets。ゲームの画面の UI なら app::ui_screen::edit()) -->
<checkbox id="shadow" value="true">影を落とす</checkbox>
<slider id="volume" min="0" max="100" step="5"/>              key-step も書ける(意味は slider_options。number-field にも同じ 4 つを書ける)
<number-field id="speed" min="0" decimals="1" label="速さ"/>  integer(整数だけにする)も書ける
<text-field id="name" placeholder="名前" max-length="16"/>    multiline(複数行)も書ける
<progress-bar id="loading" value="0.5"/>
<dropdown id="mode"><option value="window">ウィンドウ</option><option value="full">全画面</option></dropdown>
<radio-group id="quality"><option>低い</option><option>高い</option></radio-group>
<tabs id="pages"><page label="画面">…</page><page label="音">…</page></tabs>

<stylesheet src="inventory.nss"/>                  使うスタイルシート(一番外にだけ。この .nui からの相対パス。markup::stylesheets()。
                                                    読んで document に足すのは呼ぶ側。エディタのプレビューも同じものを当てる)
<template name="card">                             テンプレート(一番外にだけ書ける。instantiate_template で何個でも作る)
  <image id="icon"/><text id="name" class="card-name"/>
</template>
```

ウィジェットの決まり:

- value は最初の値(エディタのプレビューにも出る)。option・page の value は選んだときの値で、省くと並びの番号("0" から)
- class・style などはウィジェットの一番外の要素(.ne-slider など)に付く。option・page にも書ける(dropdown の option には効かない)
- text-field の枠の見た目は組み込みに無いので、クラスか style に書く(ほかは組み込みの見た目がある)
- option は dropdown・radio-group の中、page は tabs の中だけ(ほかの所では、知らない名前のタグ)

属性は id、class、style、lang、tooltip、image・src(image だけ)、name(template と icon だけ)、src(stylesheet も)と、上のウィジェットの属性。値は "…"、'…'、または空白までの文字。書き間違いは「ファイル名:行: 理由」をログに出し、その要素(属性ならその属性)だけを飛ばす。id は作った単位(instantiate / instantiate_template の1回)の中で引く(同じ単位で同じ id を2回書くと書き間違い)。

### `ne::ui::markup_kind`(列挙)

```cpp
enum class markup_kind : u8
```

要素の種類(box・text・image など)

- `box` — ふつうの要素(知らない名前のタグも)
- `text` — 文字の要素
- `rich` — リッチテキストの要素
- `image` — 画像の要素
- `slot` — アプリがウィジェットを置くコンテナ(要素は box と同じ)
- `icon` — 線のアイコン(document::create_icon)
- `widget` — 入力のウィジェット(markup_element::widget)
- `option` — dropdown・radio-group の選択肢
- `page` — tabs のページ

### `ne::ui::widget_type`(列挙)

```cpp
enum class widget_type : u8
```

ウィジェットの種類

- `checkbox`・`slider`・`number_field`・`text_field`・`progress_bar`・`dropdown`・`radio_group`・`tabs`

### `ne::ui::markup_widget`(構造体)

```cpp
struct markup_widget
```

ウィジェットの設定(書いていない項目は、それぞれの options の既定のまま)

- `widget_type type = widget_type::checkbox` — 種類
- `std::optional<double> min` — 最小
- `std::optional<double> max` — 最大
- `std::optional<double> step` — 刻み
- `std::optional<double> key_step` — キー・ゲームパッドで 1 回に動く量
- `std::optional<int> decimals` — 見せる小数の桁の数
- `bool integer = false` — 整数だけにする
- `bool multiline = false` — 複数行
- `u32 max_length = 0` — 文字の数の上限(0 なら無し)
- `std::string placeholder` — 空のときに薄く出す文字

### `ne::ui::markup_content`(列挙)

```cpp
enum class markup_content : u8
```

タグの中に書けるもの(同じ名前でも、親で変わる: option は dropdown・radio-group の中でだけ文字)

- `elements` — どんな要素でも
- `text` — 閉じタグまでが文字
- `parts` — 決まったタグだけ(dropdown の option など)
- `none` — 書けない

- `markup_content markup_content_of( std::string_view tag, std::string_view parent_tag ) noexcept` — parent_tag の中に書いた tag の、中に書けるもの(一番外なら parent_tag は空)

### `ne::ui::markup_element`(構造体)

```cpp
struct markup_element
```

.nui の要素 1 つ

- `markup_kind kind = markup_kind::box` — 種類
- `std::string tag` — 書いたタグの名前
- `std::string id` — id
- `std::string classes` — 空白で区切ったクラス(知らない名前のタグなら、その名前が先頭)
- `style_patch style` — style 属性(document::set_inline_style で付ける)
- `std::string text` — text / rich / checkbox / option のときの中身(空白と改行の続きは 1 つの空白にしたもの)
- `std::string raw_text` — text / rich のときの、書いたままの中身(white-space が空白や改行を残すときに使う)
- `std::string image` — image の名前(document::set_inline_image で登録した名前)
- `std::string source` — image の src(assets/ からのパス。読み込んだ側が同じ名前で set_inline_image する)
- `const std::string& image_name() const noexcept` — 画像の名前
- `std::string icon` — アイコンの名前(icon 属性)
- `std::string language` — 言語(lang 属性。BCP 47)
- `std::string tooltip` — ツールチップの文字(tooltip 属性)
- `markup_widget widget` — kind が widget のときの設定
- `std::string label` — number-field・page の見出し(label 属性)
- `std::optional<std::string> value` — ウィジェットの最初の値、option・page の値(value 属性)
- `u32 line = 0` — ファイルの中の行
- `std::vector<u32> children` — 子の要素(markup::elements() の番号)

### `ne::ui::markup_instance`(クラス)

```cpp
class markup_instance
```

作った要素(instantiate の1回分)。要素は document が持ち、ここは id から引く表だけを持つ

- `node find( std::string_view id ) const noexcept` — id の要素(無ければ無効なハンドル)
- `node node_of( u32 element ) const noexcept` — 要素の番号(markup::elements())から作った要素、作った要素から番号(エディタの要素の木とプレビューを結ぶ)。dropdown の選択肢の番号からは、dropdown の要素を返す
- `std::optional<u32> element_of( node n ) const noexcept` — 要素の番号(作った要素でなければ nullopt)
- `std::span<const node> roots() const noexcept` — ルートの要素
- `node root() const noexcept` — 最初のルートの要素
- `bool empty() const noexcept` — 空
- `void destroy( document& doc )` — 作った要素(一番外の要素とその子孫)を消す

### `ne::ui::markup`(クラス)

```cpp
class markup
```

.nui を読んだもの(要素の木の定義)

- `markup_instance instantiate( document& doc, node parent, markup_widgets* widgets = nullptr ) const` — 一番外の要素(テンプレートを除く)を parent の子として作る。ウィジェットは widgets に作る(無ければログに出し、空の要素にする)
- `markup_instance instantiate_template( std::string_view name, document& doc, node parent, markup_widgets* widgets = nullptr ) const` — テンプレートの中身を parent の子として作る(無い名前ならログに出して空)
- `bool has_template( std::string_view name ) const noexcept` — テンプレートがある
- `std::span<const markup_element> elements() const noexcept` — 要素
- `std::span<const u32> roots() const noexcept` — ルートの要素の番号
- `std::span<const std::string> stylesheets() const noexcept` — <stylesheet src> に書いたスタイルシートの並び
- `bool empty() const noexcept` — 空

### `ne::ui::markup_stylesheet_link`(構造体)

```cpp
struct markup_stylesheet_link
```

<stylesheet src> の書いてある所(元の文字の中の位置と長さ。引用符の中。エディタが書き換える)

- `std::string src` — src に書いた値(&amp; などを戻したもの)
- `std::size_t offset = 0` — 位置(バイト)
- `std::size_t length = 0` — 長さ(バイト)

### `ne::ui::markup_parse_result`(構造体)

```cpp
struct markup_parse_result
```

parse_markup() の結果

- `ui::markup markup` — 読んだもの
- `std::vector<markup_stylesheet_link> stylesheet_links` — スタイルシートの参照(markup.stylesheets() と同じ並び)
- `u32 elements = 0` — 要素の数
- `u32 errors = 0` — 書き間違いの数
- `std::vector<std::string> messages` — 書き間違いのメッセージ(ログに出したものと同じ)

### `ne::ui::markup_log`(列挙)

```cpp
enum class markup_log : u8
```

書き間違いをログにも出すか(messages にはいつも入れる。エディタがプロジェクトを調べるだけのときは出さない)

- `warnings` — ログにも出す
- `quiet` — ログに出さない

### 関数・定数・型の別名・マクロ

- `markup_parse_result parse_markup( std::string_view text, std::string_view file_name = "<markup>", markup_log log = markup_log::warnings )` — .nui の文字を読む
- `std::string resolve_stylesheet( std::string_view markup_name, std::string_view src )` — <stylesheet src> が指すファイルの名前: .nui の名前(アセットの元のファイルの名前など。区切りは '/')からの相対を解いたもの。"ui/main.nui" と "main.nss" なら "ui/main.nss"、"../style/a.nss" なら "style/a.nss"

<a id="ne-ui-markup_widgets-h"></a>

## `ne/ui/markup_widgets.h`

ui::markup_widgets: .nui に書いた入力のウィジェット(<slider> など。書き方は ne/ui/markup.h)を作って持ち、アプリの変数とつなぐ。

```cpp
ui::markup_widgets widgets( doc, input, popups, { .board = &clipboard, .texts = &strings } );
ui::markup_instance view = file.instantiate( doc, parent, &widgets );
// 毎フレーム(ゲームの画面の UI では app::ui_screen がする)
input.process( … );
widgets.process();
if( widgets.edit( view.find( "volume" ), settings.volume ) ) { … }   // 人が変えていれば変数に書いて true、そうでなければ変数の値を見せる
doc.update( … );
```

- edit() は毎フレーム呼ぶ。人が変えた値は edit() が読むまで残る(変えたフレームに呼ばなくても失わない)
- 変数の型: checkbox は bool、slider・number-field・progress-bar は数(progress-bar は見せるだけ。0〜1)、text-field は std::string、dropdown・radio-group・tabs は option・page の value(std::string か、value が数なら数・列挙型。value を省けば並びの番号)。変数の値が選択肢に無ければ、どれも選んでいない見た目になる(tabs は前のまま)
- 整数の変数につなぐ slider は step に整数を、number-field は integer を書く(小数の途中の値が、変数で丸められて進まなくなる)
- 要素が無い・ウィジェットと変数の型が合わないときは、ログに 1 回だけ出して false
- 要素を消せば(markup_instance::destroy() など)、ウィジェットも次の process() で消える
- texts があれば、選択肢の "@キー" を訳し、表が変われば process() で書き直す(文字の要素の "@キー" は document_localizer が訳す)

### `ne::ui::widget_option`(構造体)

```cpp
struct widget_option
```

dropdown の選択肢

- `std::string value` — 選んだときの値
- `std::string label` — 見せる文字("@キー" でもよい)

### `ne::ui::markup_widgets_options`(構造体)

```cpp
struct markup_widgets_options
```

markup_widgets の設定

- `clipboard* board = nullptr` — 入力フィールドのコピー・貼り付け(nullptr ならしない)
- `const text_lookup* texts = nullptr` — 選択肢の "@キー" を訳す表(nullptr なら書いたまま)

### `ne::ui::markup_widgets`(クラス)

```cpp
class markup_widgets final : non_copyable
```

.nui に書いたウィジェットをまとめて持つ

- `markup_widgets( document& doc, interaction& input, ui_root& popups, const markup_widgets_options& options = {} )` — 渡したものは、どれもこれより長く生かす
- `void process()` — 入力を読む(interaction::process() の後)
- `void clear()` — 全部消す(作った要素も消える)
- `template <widget_variable T> bool edit( node n, T& variable, std::string_view name = {} )` — ウィジェットと変数をつなぐ(name はログに出す名前)
- `template <class Widget> Widget* find( node n ) const noexcept` — 要素のウィジェット(ui::slider など。無いか、種類が違えば nullptr)
- `void set_enabled( node n, bool on )` — 使えるか(:disabled)
- `void set_options( node n, std::vector<widget_option> options )` — dropdown の選択肢を替える(画面の解像度の一覧など、実行するまで決まらないもの)。.nui を読み直すと、書いてある選択肢に戻る

<a id="ne-ui-menu_bar-h"></a>

## `ne/ui/menu_bar.h`

ui::menu_bar: メニューバー(「ファイル」「表示」…を横に並べ、押すとその下に ui::context_menu を出す)。エンジンの UI で描く。

```cpp
ui::menu_bar bar( root, layer, parent );   // layer(ui_root に登録した UI)の document の parent の子に横の並びを作る
                                           // (自分で描くタイトルバーなら title_bar::content())。メニューは root のポップアップのレイヤーに出す
bar.set_items( { { "ファイル(&F)", { menu_item::action( quit, "終了", "Alt+F4" ) } }, ... } );
// 毎フレーム: root.begin_frame() → 帯の UI の interaction::process( root.input( layer ) ) → bar.process()
if( const auto id = bar.selected() ) { ... }
```

- マウス: 項目を押すと開き、もう一度押すと閉じる。開いている間は、ほかの項目に乗るだけでそのメニューに替わる。
- キーボード: Alt を押して離す・F10 でメニューバーを選んだ状態(アクセスキーに下線)。← → で項目を移り、↓ ↑ Enter Space で開く、Esc で抜ける、文字キーでその項目を開く。Alt+文字でいつでもその項目を開く。開いたメニューの一番外で ← →(子のメニューの無い項目で →)なら隣のメニューへ。メニューを Esc で閉じるとメニューバーを選んだ状態に戻る。選んだ状態の間は ui_root::capture_keyboard()(ほかの UI にキーを渡さない。ほかの UI を押すと抜けて、押した操作はその UI に届く)。Alt・F10・Alt+文字は、どの UI がキーボードを持っていても読む(ui_root::raw_input())。ほかのポップアップが開いている間は読まない。
- 項目の文字は "&F" でアクセスキー(context_menu と同じ)。開いている間・選んだ状態の間は wants_keyboard()。
- 見た目: 組み込みのスタイルシート(builtin_style()。帯を置いた document のウィジェットのレイヤーに足す)。クラス menu-bar、menu-bar-item(状態 :selected(乗った・キーで選んだ)・:disabled、開いている間はクラス open)、menu-bar-label。アプリは同じクラスの規則を自分のスタイルシートに書いて変える。メニューの見た目は context_menu と同じ。

スレッド: ゲームスレッドで使う。

### `ne::ui::menu_bar_item`(構造体)

```cpp
struct menu_bar_item
```

メニューバーの項目 1 つ(題と中身)

- `std::string label` — 題(& の次の字がアクセスキー。例: "ファイル(&F)")
- `std::vector<menu_item> items` — 開くメニューの中身
- `bool enabled = true` — 選べる

### `ne::ui::menu_bar_style`(構造体)

```cpp
struct menu_bar_style
```

動き(見た目は組み込みのスタイルシート menu_bar::builtin_style() と、アプリのスタイルシートの規則)

- `context_menu_style menu` — メニューの動き

### `ne::ui::menu_bar`(クラス)

```cpp
class menu_bar final : non_copyable
```

メニューバー(項目を横に並べ、押すと下にメニューを出す)

- `menu_bar( ui_root& host, ui_layer layer, node parent, const menu_bar_style& style = {} )` — ui_root・レイヤー・親の要素を受け取って作る
- `void set_items( std::vector<menu_bar_item> entries )` — 項目を替える(同じなら作り直さない)
- `const std::vector<menu_bar_item>& items() const noexcept` — 項目
- `void process()` — 帯の UI の interaction::process() の後に呼ぶ(メニューを並べるのは ui_root::end_frame())
- `std::optional<u32> selected() const noexcept` — このフレームに選んだ項目の id(無ければ無し)
- `bool is_open() const noexcept` — メニューが開いている
- `bool active() const noexcept` — メニューが開いているか、キー(Alt)で選んでいる状態
- `bool wants_keyboard() const noexcept` — キーボードを使っている(キーで選んでいる)
- `bool animating() const noexcept` — アニメーション中
- `bool contains( glm::vec2 point ) const noexcept` — 点(物理ピクセル)がメニューバーか開いているメニューの上にある
- `void close()` — メニューを閉じ、選んでいる状態からも抜ける
- `node item( std::size_t index ) const noexcept` — index の項目の要素
- `int open_index() const noexcept` — 開いている項目の番号(無ければ -1)
- `int hot() const noexcept` — 強調している項目の番号(無ければ -1)
- `bool showing_access_keys() const noexcept` — アクセスキーの下線を出している
- `context_menu& menu() noexcept` — メニュー
- `static const style_sheet& builtin_style()` — 組み込みのスタイルシート(初めて使うときに 1 回だけ読む)

<a id="ne-ui-plot-h"></a>

## `ne/ui/plot.h`

ui::waveform_summary: 点の多い波形(音声など変わらないデータ)の最小・最大を、前もって段に分けて求めたもの。

- k 段目は 2^k 個ごとのサンプルの最小と最大(0 段目はサンプルそのもの)。範囲の最小・最大は、範囲に収まる一番大きな区切りを左から順に使って求める(O(log n))。draw_list::add_plot() に渡すと、列ごとの計算が列の数 × 段の数で済む。
- append() で後ろに足せる(録音中の波形など)。足した分の段だけ求める。
- メモリ: サンプル 4 バイト + 段の合計 8 バイト(サンプル1つあたり 12 バイト)。

### `ne::ui::value_range`(構造体)

```cpp
struct value_range
```

値の範囲

- `float min = 0.0f` — 最小
- `float max = 0.0f` — 最大

### `ne::ui::waveform_summary`(クラス)

```cpp
class waveform_summary
```

点の多い波形の最小・最大を、前もって段に分けて求めたもの

- `waveform_summary() = default` — 空で作る
- `explicit waveform_summary( std::span<const float> values )` — 値から作る
- `void assign( std::span<const float> values )` — 値を置き換える
- `void append( std::span<const float> values )` — 値を後ろに足す
- `void clear() noexcept` — 空にする
- `std::size_t size() const noexcept` — サンプルの数
- `bool empty() const noexcept` — 空
- `float operator[]( std::size_t i ) const noexcept` — i 番目のサンプル
- `std::span<const float> samples() const noexcept` — サンプル
- `std::size_t level_count() const noexcept` — 段の数(1 段目から数える)
- `value_range range( std::size_t begin, std::size_t end ) const noexcept` — [begin, end) の最小と最大(begin < end <= size())

<a id="ne-ui-render_feature-h"></a>

## `ne/ui/render_feature.h`

UI を描く描画機能(ne.ui)と、そのパラメータ。render は UI を知らない: UI の側が描画機能を作り、登録する。

```cpp
registry.add( ui::feature );                                    // "ne.ui" を登録する(app::register_standard_features() も登録する)
view.parameters.set( ui::ui_overlay{ &list } );                 // 画面に重ねる UI
view.parameters.set( ui::world_ui_panels{ frame.panels() } );   // 3D 空間に置く UI の板(ne/ui/world_ui.h)
```

ne.ui は after_output のフェーズに置く(描き方は engine/src/ui/ui_feature.cpp の先頭)。HDR10 のときはスロット ui_overlay(render/slots.h)に描き、compose のフェーズの ne.compose がシーンと合わせる。

### `ne::ui::ui_overlay`(構造体)

```cpp
struct ui_overlay
```

画面に重ねる UI(描き終わるまで書き換えない)。render_view::parameters に入れる

- `const draw_list* list = nullptr` — 描画の命令

### `ne::ui::world_ui_depth`(列挙)

```cpp
enum class world_ui_depth : u8
```

3D 空間に置く UI の板の、物の陰の扱い

- `test` — 物の陰は描かない
- `fade` — 物の陰は occluded_opacity を掛けて薄く描く(名札など)
- `always` — 深度を比べない(いつも手前)

### `ne::ui::world_ui_panel`(構造体)

```cpp
struct world_ui_panel
```

3D 空間に置く UI の板1枚(ne.ui が、画面の UI より前に、遠い板から順に描く)。list の座標(ピクセル。左上が原点、右・下が正)を world でワールドへ移した平面に描く。色は画面の UI と同じくトーンマッピングの後の sRGB の値のまま重ねる(露出・ブルームで変わらない)。深度は書かない

- `const draw_list* list = nullptr` — 描画の命令(描き終わるまで書き換えない)
- `glm::mat4 world = glm::mat4( 1.0f )` — list の座標からワールドへの変換(z = 0 の平面に置く)
- `glm::vec2 size = glm::vec2( 0.0f )` — list の座標での板の大きさ(視錐台の外の判定、並べる順、滑らかにする幅に使う)
- `world_ui_depth depth = world_ui_depth::test` — 深度の扱い
- `float occluded_opacity = 0.3f` — fade のときの、物の陰の不透明度

### `ne::ui::world_ui_panels`(構造体)

```cpp
struct world_ui_panels
```

3D 空間に置く UI の板(描き終わるまで書き換えない)。render_view::parameters に入れる

- `std::span<const world_ui_panel> panels` — 板

### 関数・定数・型の別名・マクロ

- `extern const render::feature_type feature` — UI の描画機能の種類("ne.ui")。feature_registry::add() で登録する

<a id="ne-ui-repeat_timer-h"></a>

## `ne/ui/repeat_timer.h`

押し続けたときの繰り返しの時計(キー・十字キー・スクロールバーの溝など)。押した瞬間の 1 回は呼ぶ側が行い、start() で最初の待ちを始める。押している間は毎フレーム advance() を呼び、返った回数だけ繰り返す(最初の待ち delay の後、interval ごと)。

```cpp
if( pressed ) { act(); m_repeat.start( settings.repeat_delay ); }
else if( held ) { for( u32 i = m_repeat.advance( delta_time, settings.repeat_interval ); i > 0; --i ) act(); }
```

使う所: ui::interaction のフォーカスの移動とスクロールバーの溝、ui::context_menu の十字キー

### `ne::ui::repeat_timer`(クラス)

```cpp
class repeat_timer
```

押し続けたときの繰り返しの時計

- `static constexpr float min_interval = 0.01f` — 最短の間隔(秒)。interval が 0 以下でも 1 フレームに回り続けないように
- `constexpr void start( float delay ) noexcept` — 押し始めた(最初の繰り返しまで delay 秒待つ)
- `constexpr u32 advance( float delta_time, float interval ) noexcept` — 押し続けている: delta_time 秒進め、このフレームに繰り返す回数を返す

<a id="ne-ui-rich_text-h"></a>

## `ne/ui/rich_text.h`

リッチテキスト: タグを埋め込んだ文字列を、文字列と範囲ごとのスタイルに分ける(document::set_rich_text が使う)。

```cpp
<b>太字</b>           太さ 700(<w=600> で値を指定。1〜1000)
<i>斜体</i>           斜体(フォントに斜体が無ければ字を傾ける)
<color=#f80>色</color> 字の色(.nss と同じ書き方)
<size=1.5>大</size>    字の大きさに掛ける(入れ子なら掛け合わせる)
<font=title>…</font>   フォントの系統(font_library の名前。知らない系統なら要素の系統)
<u>下線</u> <s>取り消し線</s>
<span class=fire>…</span>   .nss の規則でスタイルを決める(class="a b" で複数)
<img=coin>             文の中の画像(document::set_inline_image で登録した名前。閉じない。<img=coin/> とも書ける)
```

閉じタグは一番近い同じ名前のタグを閉じる(間の閉じていないタグも閉じる)。最後まで閉じなければ文字列の終わりで閉じる。< を文字として書くには <<。読めないタグはログに出し、そのまま文字として残す。

### `ne::ui::rich_text_format`(構造体)

```cpp
struct rich_text_format
```

範囲のスタイル(書いたものだけ値を持つ)

- `float scale = 1.0f` — <size> で決めた字の大きさの倍率(入れ子は掛け合わせる)
- `std::optional<float> weight` — <b> / <w> で決めた太さ
- `std::optional<bool> italic` — <i> で決めた斜体
- `std::optional<color> fill` — <color> で決めた色
- `std::optional<bool> underline` — <u> で決めた下線
- `std::optional<bool> strikeout` — <s> で決めた取り消し線
- `std::vector<u32> classes` — <span class> で決めたクラス(class_id)
- `std::string image` — <img> の画像の名前(範囲は U+FFFC の 1 字)
- `std::string family` — <font> で決めたフォントの系統
- `bool empty() const noexcept` — スタイルを何も書いていない

### `ne::ui::rich_text_span`(構造体)

```cpp
struct rich_text_span
```

範囲 1 つ

- `u32 first = 0` — text のバイトの範囲(範囲どうしは重ならず、順に並ぶ)
- `u32 end = 0` — 範囲の終わり(バイト)
- `rich_text_format format` — スタイル

### `ne::ui::rich_text`(構造体)

```cpp
struct rich_text
```

タグを外した文字列と、範囲ごとのスタイル

- `std::string text` — タグを除いた文字列
- `std::vector<rich_text_span> spans` — 範囲ごとのスタイル(スタイルの無い所は範囲を持たない)
- `u32 errors = 0` — 読めなかったタグの数(ログに出したもの)

### 関数・定数・型の別名・マクロ

- `rich_text parse_rich_text( std::string_view markup, std::string_view name = "<rich text>" )` — リッチテキストのタグを読む(name はログに出す名前)
- `inline constexpr std::string_view object_replacement_character = "\xEF\xBF\xBC"` — 文の中の画像の字(U+FFFC)

<a id="ne-ui-split_view-h"></a>

## `ne/ui/split_view.h`

区画を横か縦に並べ、間の線をドラッグして大きさを変えるウィジェット(エディタのタブの中の列など。ドッキングの中の線とは別の、どこでも使えるウィジェット)。

```cpp
ui::split_view view( doc, input, parent, { .panes = { { .size = 220.0f, .min = 140.0f }, { .grow = true }, { .size = 280.0f } } } );
doc.create( view.pane( 0 ), … );   // 区画の中身
// 毎フレーム(interaction::process() の後。線のドラッグは作るときに渡した interaction から読む)
view.process();   if( view.changed() ) …
```

- 大きさは論理ピクセル(document の scale を掛けて並ぶ)。grow の区画は残りを分ける(大きさは持たない)
- 線をドラッグすると隣り合う 2 つの区画の間で大きさを移す(どちらも min より小さくしない)。grow の区画は残りに合わせて変わる
- 外の大きさが変わったら grow の区画が伸び縮みし、足りなければ大きさのある区画も min まで縮む
- 線の見た目はクラス ne-split-bar(:hover / :pressed)
- set_direction() で並ぶ向きを替えられる(狭くなったら縦に積む、など)。区画の大きさの値はそのまま新しい向きに使う

### `ne::ui::split_pane`(構造体)

```cpp
struct split_pane
```

区画 1 つの設定(大きさ・伸びるか・最小)

- `float size = 200.0f` — 初めの大きさ(論理ピクセル。grow なら使わない)
- `float min = 60.0f` — 最小の大きさ(論理ピクセル)
- `bool grow = false` — 残りの大きさを分けてもらう

### `ne::ui::split_view_options`(構造体)

```cpp
struct split_view_options
```

split_view の設定

- `flex_direction direction = flex_direction::row` — 並べる向き(row なら横に並べ、線は縦)
- `std::vector<split_pane> panes` — 区画
- `float bar = 4.0f` — 区画の間の線の太さ(論理ピクセル)

### `ne::ui::split_view`(クラス)

```cpp
class split_view final : non_copyable
```

区画を並べ、間の線をドラッグして大きさを変えるウィジェット

- `split_view( document& doc, interaction& input, node parent, split_view_options options, const layout_style& layout = {} )` — document・入力・親の要素・設定を受け取って作る
- `node box() const noexcept` — 全体の要素
- `std::size_t count() const noexcept` — 区画の数
- `node pane( std::size_t index ) const noexcept` — 区画の中身を置く要素
- `node bar( std::size_t index ) const noexcept` — index と index + 1 の区画の間の線の要素
- `float size( std::size_t index ) const noexcept` — 区画の大きさ(論理ピクセル)
- `void set_size( std::size_t index, float logical )` — 区画の大きさを変える
- `bool row() const noexcept` — 横に並べる
- `void set_direction( flex_direction direction )` — 並べる向きを変える(row か column。_reverse は同じ向きとして扱う)
- `void process()` — 線のドラッグを処理する
- `bool changed() const noexcept` — このフレームに、線のドラッグで大きさを変えた

<a id="ne-ui-string_table-h"></a>

## `ne/ui/string_table.h`

ui::string_table: ゲームの UI の文字の表(.ntxt を言語ごとに)。ui::document_localizer が "@キー" を引く。

```cpp
ui::string_table strings;
strings.load( "ja", text, "strings/ja.ntxt" );   // .ntxt の文字(同じ言語は置き換え)
strings.set_fallback( "en" );                    // 今の言語に無いキーはこの言語から
strings.set_language( "ja-JP" );                 // 表の言語のうち一番合うもの(詳しいタグから。ne/core/language.h)
strings.find( "menu.start" );                    // 今の言語 → 頼りの言語 → 無し
```

.ntxt の書き方(UTF-8):

```cpp
# コメント(行の頭の #)
menu.start = はじめる          キー = 文字(前後の空白は外す。キーは英数字と . _ -)
dialog.hello = こんにちは、{name} さん\n次の行   \n は改行、\\ は \、{name} はゲームが埋める(format_string())
```

書き間違いの行(= が無い・キーが空・同じキー)は「ファイル名:行: 理由」を返して飛ばす(同じキーは後が勝つ)

### `ne::ui::string_table`(クラス)

```cpp
class string_table final : public text_lookup
```

ゲームの UI のテキストの表(言語ごとの .ntxt)

- `std::vector<std::string> load( std::string_view language_name, std::string_view text, std::string_view file_name = "<strings>" )` — 言語の .ntxt を読む(書き間違いを返す)
- `void remove( std::string_view tag )` — 言語を外す
- `void clear()` — 空にする
- `void set_fallback( std::string_view tag )` — 今の言語の表に無いキーを引く言語(フォールバック)
- `void set_language( std::string_view tag )` — 言語を変える
- `const std::string& language() const noexcept` — 今の言語(無ければフォールバックの言語、それも無ければ空)
- `std::vector<std::string> languages() const` — 表のある言語(読んだ順。読んだときの綴り)
- `std::optional<std::string_view> find( std::string_view key ) const override` — キーの文(無ければ nullopt)
- `std::optional<std::string_view> find_in( std::string_view tag, std::string_view key ) const` — その言語の表だけからキーの文を引く
- `u64 version() const noexcept override` — 表か言語を変えた回数

### `ne::ui::string_arg`(構造体)

```cpp
struct string_arg
```

プレースホルダー: 文の {name} を値に替える。{{ と }} は { と } そのもの。値の無い {name}・閉じていない { はそのまま(出し忘れが画面で分かる)。名前はキーと同じ字(英数字と . _ -)

- `std::string_view name` — 名前
- `std::string value` — 値

### `ne::ui::placeholder_error`(構造体)

```cpp
struct placeholder_error
```

プレースホルダーの書き間違い 1 つ

#### `kind`(列挙)

```cpp
enum class kind : u8
```

書き間違いの種類

- `unclosed` — { が閉じていない
- `empty` — 名前が空({})
- `bad_name` — 名前に使えない字がある({a b} など。name に中身)
- `stray_close` — 対になる { の無い }

- `kind what = kind::unclosed` — 種類
- `std::string name` — プレースホルダーの名前

### `ne::ui::placeholder_scan`(構造体)

```cpp
struct placeholder_scan
```

placeholders_of() の結果

- `std::vector<std::string> names` — 出てくる名前(並べて、重ねない)
- `std::vector<placeholder_error> errors` — 書き間違い

### 関数・定数・型の別名・マクロ

- `std::vector<std::pair<std::string, std::string>> parse_strings( std::string_view text, std::string_view file_name, std::vector<std::string>& messages )` — .ntxt を読む(キーと文字の並び。書き間違いは messages に足す)
- `std::string format_string( std::string_view text, std::span<const string_arg> args )` — 文の {name} を値に替える
- `std::string describe( const placeholder_error& e )` — ログ用の説明(ne_cook)。エディタは種類から自分の言葉で書く
- `placeholder_scan placeholders_of( std::string_view text )` — 文のプレースホルダーを調べる
- `bool is_string_key( std::string_view key ) noexcept` — .ntxt の書き方のウィジェット(エディタが書き戻すときにも使う) 空でなく、英数字と . _ - だけ
- `std::string escape_string( std::string_view text )` — .ntxt に書けるように逃がす(改行を \n に、\ を \\ にする。\r は捨てる)
- `std::string unescape_string( std::string_view text )` — escape_string() の逆(ほかの \ はそのまま)

<a id="ne-ui-style-h"></a>

## `ne/ui/style.h`

UI の要素(ui::document の節)のスタイル: レイアウト(CSS の Flexbox と Grid の一部)と見た目。

長さの単位は論理ピクセル。document::update() の scale(DPI の倍率)を掛けた値で並べて描く。名前と意味は CSS に合わせる(width / min_width / flex_grow / justify_content / align_items / gap / padding ...)。

### `ne::ui::length`(構造体)

```cpp
struct length
```

長さ: auto / ピクセル / 親の内側(content box)の大きさに対する割合 / 中身の大きさ(width・height だけ)。割合には、足すピクセルと、下限・上限のピクセルを付けられる(CSS の calc( 100% - 20px )、min( 100%, 320px )、clamp( … ))

#### `unit`(列挙)

```cpp
enum class unit : u8
```

長さの単位

- `automatic` — 自動
- `pixels` — ピクセル
- `percent` — 割合
- `fit_content` — 中身の大きさ(使える大きさまで)。auto と違い、引き伸ばさない
- `min_content` — 中身の一番小さい大きさ(文字なら折り返せる所ですべて折り返した幅)
- `max_content` — 中身を折り返さないときの大きさ

- `static constexpr float no_limit` — 下限・上限が無いことを表す値(無限大)
- `float value = 0.0f` — 値
- `unit kind = unit::automatic` — 単位
- `float offset = 0.0f` — percent のとき、割合に足すピクセル
- `float low = -no_limit` — percent のときの下限(ピクセル。上限より大きければ下限を使う)
- `float high = no_limit` — percent のときの上限(ピクセル)
- `static constexpr length automatic() noexcept` — 自動
- `static constexpr length px( float v ) noexcept` — ピクセルの長さ
- `static constexpr length percent( float v, float px = 0.0f ) noexcept` — 割合の長さ(0〜100)と、足すピクセル
- `static constexpr length fit_content() noexcept` / `min_content()` / `max_content()` — 中身の大きさ
- `constexpr length limited( float lo, float hi ) const noexcept` — 割合の長さを lo〜hi(ピクセル)に収めたもの
- `constexpr bool is_auto() const noexcept` — 自動
- `constexpr bool sized_by_content() const noexcept` — fit_content・min_content・max_content のどれか
- `constexpr float resolve( float reference, float scale ) const noexcept` — pixels・percent の物理ピクセルの値(reference は割合の基準の物理ピクセル、scale は論理ピクセルの倍率)

### `ne::ui::offset_edges`(構造体)

```cpp
struct offset_edges
```

上下左右の offset_length(CSS の left / top / right / bottom)

- `offset_length left` — 左の辺からの距離
- `offset_length top` — 上の辺からの距離
- `offset_length right` — 右の辺からの距離
- `offset_length bottom` — 下の辺からの距離

### `ne::ui::edges`(構造体)

```cpp
struct edges
```

上下左右の幅(ピクセル)

- `float left = 0.0f` — 左
- `float top = 0.0f` — 上
- `float right = 0.0f` — 右
- `float bottom = 0.0f` — 下
- `static constexpr edges all( float v ) noexcept` — 全部を同じ幅にする
- `static constexpr edges symmetric( float x, float y ) noexcept` — 左右と上下で幅を分ける
- `constexpr float horizontal() const noexcept` — 左右の合計
- `constexpr float vertical() const noexcept` — 上下の合計

### `ne::ui::edge_flags`(構造体)

```cpp
struct edge_flags
```

上下左右ごとのマーク(margin の auto など)

- `bool left = false` — 左
- `bool top = false` — 上
- `bool right = false` — 右
- `bool bottom = false` — 下
- `static constexpr edge_flags all( bool v = true ) noexcept` — 全部を同じにする
- `static constexpr edge_flags horizontal( bool v = true ) noexcept` — 左右だけ
- `static constexpr edge_flags vertical( bool v = true ) noexcept` — 上下だけ
- `constexpr bool any() const noexcept` — どれかが立っている

### `ne::ui::display`(列挙)

```cpp
enum class display : u8
```

並べ方(flex・grid・none)

- `flex` — Flexbox
- `none` — 並べず、描かない(子も)
- `grid` — 子を列と行のトラック(grid_template_columns / rows)のセルに置く

### `ne::ui::position`(列挙)

```cpp
enum class position : u8
```

置き方(CSS の position。fixed・sticky は無い)

- `normal` — 親の並べ方のまま置く(CSS の static。static は C++ の予約語)。inset は使わない
- `relative` — 並べた位置から inset だけずらす(並びは変えない。CSS と同じ)
- `absolute` — 親の内側(padding box)に inset で置く。並びに加わらない(CSS と違い、基準はいつも直接の親)

### `ne::ui::flex_direction`(列挙)

```cpp
enum class flex_direction : u8
```

主軸の向き

- `row` — 主軸が横(左から右)
- `column` — 主軸が縦(上から下)
- `row_reverse` — 右から左(木の順は変えない。描く順・Tab の順・当たり判定はそのまま)
- `column_reverse` — 主軸が縦(下から上)

### `ne::ui::flex_wrap`(列挙)

```cpp
enum class flex_wrap : u8
```

折り返し

- `no_wrap` — 折り返さない
- `wrap` — 主軸の幅に収まらなければ次の行へ
- `wrap_reverse` — 行を交差軸の終わりの側から積む

### `ne::ui::justify`(列挙)

```cpp
enum class justify : u8
```

余りの配り方: justify_content(Flexbox の主軸、Grid の列のトラック)と align_content(Flexbox の折り返した行、Grid の行のトラック)

- `normal` — justify_content の Flexbox は start、それ以外は stretch
- `start` — 始まりに寄せる
- `center` — 中央に寄せる
- `end` — 終わりに寄せる
- `space_between` — 間に均等に配る
- `space_around` — 周りに均等に配る
- `space_evenly` — 両端と間に均等に配る
- `stretch` — 行(Flexbox)・auto のトラック(Grid)を引き伸ばして余りを埋める。Flexbox の主軸では start

### `ne::ui::align`(列挙)

```cpp
enum class align : u8
```

交差軸の方向の寄せ方(align_items、align_self)

- `automatic` — align_self だけ: 親の align_items に従う
- `start` — 始まりに寄せる
- `center` — 中央に寄せる
- `end` — 終わりに寄せる
- `stretch` — 交差軸の大きさが auto なら、行の高さ(幅)いっぱいに広げる
- `baseline` — 横に並べた子の、最初の行の文字の下(ベースライン)を揃える。文字の無い子は下端で揃える。Flexbox の横の並びだけ(縦の並びと Grid では start と同じ)

### `ne::ui::grid_size`(構造体)

```cpp
struct grid_size
```

グリッドのトラックの大きさ(minmax の片側)

#### `unit`(列挙)

```cpp
enum class unit : u8
```

トラックの大きさの単位

- `automatic` — 中身に合わせる(最小は min-content、最大は max-content。余りがあれば引き伸ばす)
- `pixels` — ピクセル
- `percent` — グリッドの内側の大きさに対する割合(決まっていなければ auto)
- `fraction` — fr: 残りを比で分ける(最大の側だけ。最小は auto)
- `min_content` — 中身の一番小さい大きさ(文字なら折り返せる所ですべて折り返した幅)
- `max_content` — 中身を折り返さないときの大きさ

- `float value = 0.0f` — 値
- `unit kind = unit::automatic` — 単位
- `static constexpr grid_size automatic() noexcept` — 自動
- `static constexpr grid_size px( float v ) noexcept` — ピクセル
- `static constexpr grid_size percent( float v ) noexcept` — 割合
- `static constexpr grid_size fr( float v ) noexcept` — fr(余りの分け前)
- `static constexpr grid_size min_content() noexcept` — 中身の一番小さい大きさ
- `static constexpr grid_size max_content() noexcept` — 中身の一番大きい大きさ

### `ne::ui::grid_track`(構造体)

```cpp
struct grid_track
```

トラック1本(CSS の minmax( min, max ))

- `grid_size min` — 最小
- `grid_size max` — 最大
- `static constexpr grid_track of( grid_size size ) noexcept` — 1 つの大きさ(fr なら minmax( auto, fr ))
- `static constexpr grid_track minmax( grid_size low, grid_size high ) noexcept` — minmax( low, high ) のトラック

### `ne::ui::grid_repeat`(列挙)

```cpp
enum class grid_repeat : u8
```

自動で数を決める繰り返し(CSS の repeat( auto-fill / auto-fit, … ))

- `none` — 繰り返さない
- `fill` — 収まるだけ繰り返す
- `fit` — fill と同じだが、要素の無い繰り返しのトラックは 0 にする(残りの要素が広がる)

### `ne::ui::grid_template`(クラス)

```cpp
class grid_template
```

トラックの並び(grid_template_columns / rows と grid_auto_columns / rows)。tracks の [repeat_first, repeat_first + repeat_count) が自動で繰り返す組(repeat が none なら無し)。中身は共有して持ち、比べるときは中身を比べる(スタイルをコピーしても並びをコピーしない)

- `grid_template() = default` — 空で作る
- `grid_template( std::vector<grid_track> track_list )` — 繰り返しの無いトラックから作る
- `grid_template( std::vector<grid_track> before, grid_repeat repeat_mode, std::vector<grid_track> repeated, std::vector<grid_track> after )` — 前・繰り返し・後のトラックから作る
- `std::span<const grid_track> tracks() const noexcept` — トラック
- `grid_repeat repeat() const noexcept` — 繰り返しの種類
- `std::size_t repeat_first() const noexcept` — 繰り返しの最初のトラックの番号
- `std::size_t repeat_count() const noexcept` — 繰り返すトラックの数
- `bool empty() const noexcept` — トラックが無い

### `ne::ui::grid_flow`(列挙)

```cpp
enum class grid_flow : u8
```

自動で置く順(CSS の grid-auto-flow。dense は無い)

- `row` — 行の順に置く(左から右、上から下)
- `column` — 列の順に置く(上から下、左から右)

### `ne::ui::grid_placement`(構造体)

```cpp
struct grid_placement
```

要素を置く線(CSS の grid-column / grid-row)。線の番号は 1 から、負なら終わりから(-1 が最後の線)。0 は auto。start も end も auto なら自動で置く(span の数のトラックにまたがる)

- `i16 start = 0` — 始まりの線
- `i16 end = 0` — 終わりの線
- `u16 span = 1` — またぐトラックの数
- `static constexpr grid_placement automatic( u16 count = 1 ) noexcept` — 自動で置く(count 本またぐ)
- `static constexpr grid_placement at( i16 line, u16 count = 1 ) noexcept` — 線 line から count 本またぐ
- `static constexpr grid_placement between( i16 first, i16 last ) noexcept` — 線 first から last まで

### `ne::ui::overflow`(列挙)

```cpp
enum class overflow : u8
```

内側からはみ出したものの扱い

- `visible` — はみ出して見せる
- `hidden` — はみ出したものを、要素の角丸の四角で切り抜く
- `scroll` — 切り抜き、document::set_scroll() の分だけ中身をずらす

### `ne::ui::overflow_axes`(構造体)

```cpp
struct overflow_axes
```

横と縦の overflow(CSS の overflow-x・overflow-y)。片方だけが visible なら、CSS と同じくその向きは scroll とみなす(切り抜きは両方の向きに掛かるので、見せたままにはできない)

- `overflow x = overflow::visible` — 横
- `overflow y = overflow::visible` — 縦
- `constexpr overflow_axes( overflow both ) noexcept` — 両方を同じにする(overflow::hidden などをそのまま代入できる)
- `constexpr overflow_axes( overflow horizontal, overflow vertical ) noexcept` — 横と縦
- `constexpr bool clips() const noexcept` — はみ出したものを切り抜く
- `constexpr bool scrolls( int axis ) const noexcept` — axis(0: 横、1: 縦)の向きにずらせるか
- `constexpr bool scrolls() const noexcept` — どちらかの向きにずらせるか

### `ne::ui::layout_style`(構造体)

```cpp
struct layout_style
```

レイアウトのスタイル(CSS の Flexbox と Grid の一部)

- `ui::display display = ui::display::flex` — 並べ方
- `ui::position position = ui::position::normal` — 位置の決め方(普通か absolute)
- `flex_direction direction = flex_direction::row` — 主軸の向き
- `flex_wrap wrap = flex_wrap::no_wrap` — 折り返し
- `justify justify_content = justify::normal` — 主軸の余りの配り方
- `justify align_content = justify::normal` — 折り返した行(Flexbox)・行のトラック(Grid)への交差軸の余りの配り方
- `align align_items = align::stretch` — 交差軸の子の寄せ方(Grid ではセルの中の縦の揃え)
- `align align_self = align::automatic` — 交差軸の自分の寄せ方
- `align justify_items = align::stretch` — Grid のセルの中の横の揃え
- `align justify_self = align::automatic` — グリッドの行の中の自分の寄せ方
- `overflow_axes overflow` — はみ出した中身の扱い(横と縦。overflow::hidden などを代入すると両方)
- `bool scrollbar_gutter = false` — overflow::scroll のとき、縦のスクロールバーの分(visual_style::scrollbar の hover_width + margin × 2)を中身の右に空けておく(CSS の scrollbar-gutter: stable。ずらせないときも空ける)。選んだ行の背景がスクロールバーと重ならない
- `float flex_grow = 0.0f` — 余りを分けてもらう割合
- `float flex_shrink = 1.0f` — 足りないときに縮む割合
- `length flex_basis` — auto なら width / height、それも auto なら中身の大きさ
- `length width` — 幅
- `length height` — 高さ
- `length min_width` — 幅の最小
- `length min_height` — 高さの最小
- `length max_width` — 幅の最大(auto なら上限なし)
- `length max_height` — 高さの最大
- `float aspect_ratio = 0.0f` — 幅 ÷ 高さ(CSS の aspect-ratio。0 なら auto)。幅か高さの片方が決まり、もう片方が auto のとき、比からもう片方を決める(枠線と余白を含む大きさの比)。画像はこれが 0 でも元の比を保つ。中身が入りきらなければ、切り抜かない要素は中身まで広がる。CSS と同じく、Flexbox の stretch で両方の大きさが決まると比は使わない(保つには align-self を start などにする)。Grid では、幅はセルいっぱいに、高さは比で決める
- `edges padding` — 内側の余白
- `edges margin` — 外側の余白
- `edge_flags margin_auto` — auto の辺(CSS の margin: auto。余りを分けて、寄せたり真ん中に置いたりする)
- `glm::vec2 gap = glm::vec2( 0.0f )` — 子の間隔(x: 列の間、y: 行の間)
- `offset_edges inset` — CSS の left / top / right / bottom(inset_specified は auto でない辺)。割合の基準は、absolute なら親の枠線の内側、relative なら親の中身の大きさ(Grid ではセル)

  CSS の left / top / right / bottom。inset_specified は auto でない辺。absolute: 親の内側からの距離。左右(上下)の片方だけならその辺を基準に置き、両方で width(height)が auto なら

  ```cpp
  間いっぱいに伸ばす(大きさが決まっていれば left / top が勝つ)。どちらも無ければ left / top の値(既定 0)。
  ```

  relative: 並べた位置からのずれ(left は右へ、right は左へ。両方なら left / top が勝つ)。normal では使わない

- `edge_flags inset_specified` — 位置を書いた辺(absolute のとき)
- `grid_template grid_columns` — Grid(display::grid のとき。gap は列の間・行の間) 明示のトラック(無ければ置いた要素の数だけ grid_auto_columns)
- `grid_template grid_rows` — グリッドの行のトラック
- `grid_template grid_auto_columns` — 明示の外に増やすトラックの大きさ(順に繰り返す。無ければ auto)
- `grid_template grid_auto_rows` — グリッドの自動の行のトラック
- `grid_flow grid_auto_flow = grid_flow::row` — グリッドの自動で置く向き
- `grid_placement grid_column` — グリッドの列の位置
- `grid_placement grid_row` — グリッドの行の位置

### `ne::ui::scrollbar_style`(構造体)

```cpp
struct scrollbar_style
```

スクロールバー(overflow::scroll の要素の、ずらせる向き)。中身に重ねて描き、レイアウトの場所は取らない(layout_style::scrollbar_gutter なら縦のスクロールバーの分を空ける)。縦は右の端、横は下の端。乗っている・ドラッグしているときは太くし、溝も描く(ui::interaction が状態を決める)

- `bool visible = true` — 見せる
- `float width = 6.0f` — つまみの太さ(論理ピクセル)
- `float hover_width = 10.0f` — 乗っている・ドラッグしているときの太さ(当たり判定もこの太さ)
- `float margin = 3.0f` — 枠の内側からの隙間(論理ピクセル)
- `float min_length = 24.0f` — つまみの最小の長さ(論理ピクセル)
- `color track = color::rgba( 0xFFFFFF14 )` — 溝の色
- `color thumb = color::rgba( 0xFFFFFF4D )` — つまみの色
- `color thumb_hover = color::rgba( 0xFFFFFF80 )` — 乗ったときのつまみの色
- `color thumb_active = color::rgba( 0xFFFFFFB3 )` — ドラッグ中のつまみの色

### `ne::ui::transform_style`(構造体)

```cpp
struct transform_style
```

見た目。背景の枠線の太さは、色が透明でもレイアウトの内側の余白に足す(CSS の border と同じ)変形(CSS の transform の translate と scale)。描くときと当たり判定だけに使い、並べ直さない。子孫にも掛かる。要素の四角の origin(transform_origin。0〜1 の割合)を中心に scale 倍し、translate(論理ピクセル)だけ動かす

- `offset_2d translate` — ずらす量(論理ピクセルと、要素自身の大きさに対する割合)
- `glm::vec2 scale = glm::vec2( 1.0f )` — 拡大
- `float rotate = 0.0f` — 度(時計回り。トランジション・キーフレームは角度のまま補間するので 0 → 360 で1周する)
- `bool identity() const noexcept` — 変形しない
- `transform_style combined( const transform_style& other ) const noexcept` — 2 つを合わせる(移動は足し、倍率は掛け、角度は足す。transform の並びの合わせ方と同じ)

### `ne::ui::image_name`(構造体)

```cpp
struct image_name
```

画像の名前(document::set_inline_image で登録する名前。.nss の url( … ) なら assets/ からのパス)を番号にしたもの。スタイルが文字列を持たないようにする(プロセスで共通。同じ名前は同じ番号。どのスレッドからでもよい)

- `u32 id = 0` — 番号(0 は無し)
- `explicit image_name( std::string_view name )` — 名前から作る(空なら無し)
- `std::string text() const` — 名前の文字列
- `explicit operator bool() const noexcept` — 画像がある

### `ne::ui::background_size`(構造体)

```cpp
struct background_size
```

背景の画像の大きさ(CSS の background-size)

- `mode kind = mode::lengths` — 決め方: lengths(width と height)、contain(比を保ち、全体が見える一番大きい大きさ)、cover(比を保ち、要素を埋める一番小さい大きさ)
- `length width` — 幅(割合は枠線の内側の大きさに対するもの。どちらも auto なら元の大きさ、片方だけ auto なら元の比)
- `length height` — 高さ

### `ne::ui::background_repeat`(構造体)

```cpp
struct background_repeat
```

背景の画像を繰り返す向き(CSS の background-repeat)

- `bool x = true` — 横に繰り返す
- `bool y = true` — 縦に繰り返す

### `ne::ui::background_image_style`(構造体)

```cpp
struct background_image_style
```

背景の画像(CSS の background-image など)。background の色の上、枠線の下に描く。枠線の内側を基準に置き、繰り返しは枠線の下まで続く

- `image_name image` — 画像
- `background_size size` — 大きさ
- `offset_2d position` — 位置(割合は余り(枠線の内側 - 画像)に対するもの。既定は左上)
- `background_repeat repeat` — 繰り返し

### `ne::ui::slice_repeat`(列挙)

```cpp
enum class slice_repeat : u8
```

枠の画像の、辺と真ん中の埋め方(CSS の border-image-repeat)

- `stretch` — 伸ばす
- `repeat` — 真ん中を中心に並べる(両端は途中で切れる)
- `round` — ちょうど収まる枚数になるように、少し伸び縮みさせて並べる

### `ne::ui::border_image_repeat`(構造体)

```cpp
struct border_image_repeat
```

枠の画像の、横と縦の埋め方

- `slice_repeat x = slice_repeat::stretch` — 横
- `slice_repeat y = slice_repeat::stretch` — 縦

### `ne::ui::border_image_style`(構造体)

```cpp
struct border_image_style
```

枠の画像(9 分割。CSS の border-image)。画像が登録されていれば、枠線の色の代わりに描く。大きさは変えない(場所は border-width で空ける)

- `static constexpr offset_edges whole() noexcept` — 4 辺とも 100%(slice と width の既定)
- `image_name image` — 画像
- `offset_edges slice = whole()` — 画像を切る位置(端からの画像のピクセルと、画像の大きさに対する割合)
- `bool fill = false` — 真ん中も描く
- `offset_edges width = whole()` — 描く太さ(割合は border-width に対するもの。100% なら枠線の太さ)
- `border_image_repeat repeat` — 辺と真ん中の埋め方

### `ne::ui::object_fit`(列挙)

```cpp
enum class object_fit : u8
```

画像を枠に収める方法(CSS の object-fit)。枠と画像の縦横の比が違うときの扱い

- `fill` — 枠いっぱいに引き伸ばす(比は変わる)
- `contain` — 比を保ち、全体が見える一番大きい大きさ(余りは空く)
- `cover` — 比を保ち、枠を埋める一番小さい大きさ(はみ出す分は描かない)
- `none` — 元の大きさのまま
- `scale_down` — none と contain の小さい方

### `ne::ui::auto_color`(構造体)

```cpp
struct auto_color
```

色か auto(caret-color・selection-color の値)

- `std::optional<color> fixed` — 決まった色(無ければ auto)

### `ne::ui::visual_style`(構造体)

```cpp
struct visual_style
```

見た目のスタイル(背景・影・変形・不透明度・カーソルなど)

- `box_style background` — 背景と枠線
- `background_image_style background_image` — 背景の画像
- `border_image_style border_image` — 枠の画像(9 分割)
- `std::vector<shadow_style> shadows` — 影(前のものほど手前)。外側の影は背景の下、内側の影(inset)は背景と背景の画像の上に描く
- `backdrop_style backdrop` — 後ろに見えるものをぼかす・明るさや彩度を変える(CSS の backdrop-filter。背景を半透明にして使う)
- `int z_index = 0` — 描く順(CSS の z-index。大きいほど手前。同じなら要素の順)。比べるのは同じ親の子どうしだけで、当たり判定も同じ順になる。CSS と違い、どの要素も重ね合わせの単位(stacking context)で、position を書かなくても効く: 子は親の兄弟を越えない
- `float opacity = 1.0f` — 子にも掛かる(要素ごとに色の不透明度に掛ける。重なりはまとめて合成しない)。0 でも当たり判定には入る(CSS と同じ。外すなら visible か hit_testable)
- `std::optional<color> text_color` — 文字の色。子孫の文字の要素に受け継ぐ(一番近い先祖のもの。無ければ text_content の色)
- `std::optional<auto_color> caret_color` — 文字の入力フィールド(text_field)のキャレットの色(CSS の caret-color)。無ければ一番近い先祖のもの。どこにも無いか auto なら文字の色
- `std::optional<auto_color> selection_color` — 文字の入力フィールドの選択範囲の色。無ければ一番近い先祖のもの。どこにも無いか auto なら text_field の既定の色
- `bool hit_testable = true` — 当たり判定で選ばれる(false でも子は選ばれる)
- `bool focusable = false` — キーボード・ゲームパッドで選べる(ui::interaction。押すとフォーカスが移る)
- `bool text_input = false` — 文字の入力フィールド(フォーカスがあるとき、矢印キー・Enter・Space をフォーカスの移動や決定に使わない)
- `bool adjustable = false` — 左右の方向で値を変える(スライダー。フォーカスがあるとき、左右はフォーカスを動かさず event_type::adjust になる)
- `bool draggable = false` — 押して動かすとドラッグになる(ui::interaction。false なら少し動いてもクリックになる)
- `std::optional<platform::cursor_shape> cursor` — 乗ったときのカーソルの形(無ければ先祖のもの、どれにも無ければ矢印)
- `scrollbar_style scrollbar` — スクロールバーの見た目(overflow::scroll のときに使う)
- `transform_style transform` — 変形
- `transform_style individual_transform` — CSS の個別の translate / scale / rotate(transform と合わせて描く: shown_transform())
- `glm::vec2 transform_origin = glm::vec2( 0.5f )` — 変形の中心(要素の四角の中の割合。0,0 が左上)
- `std::optional<bool> visible` — 見えるか(CSS の visibility。無ければ先祖のもの、どれにも無ければ見える)。見えない要素は場所を取るが、描かず、当たり判定・フォーカスで選ばれない。子は自分の visibility で見える(CSS と同じ)
- `ui::object_fit object_fit = ui::object_fit::fill` — 画像の要素の、枠の中での大きさ
- `offset_2d object_position` — 画像の要素の、枠の中での位置(既定は真ん中)。割合は余り(枠 - 画像)に対するもの(100% で右・下に揃う)
- `transform_style shown_transform() const noexcept` — 描くときの変形(transform と個別の translate / scale / rotate を合わせたもの)

### `ne::ui::white_space_collapse`(列挙)

```cpp
enum class white_space_collapse : u8
```

.nui に書いた文字の空白と改行の扱い(CSS の white-space のうち、折り返し以外の部分)。C++ の set_text() などで渡した文字は、どれでも書いたとおりに出す

- `collapse` — 空白と改行の続きを 1 つの空白にする(normal・nowrap)
- `preserve_breaks` — 改行は残し、行の中の空白の続きを 1 つにする(pre-line)
- `preserve` — どちらも残す(pre・pre-wrap)。タブは 8 字ごとの位置まで空ける

### `ne::ui::text_content`(構造体)

```cpp
struct text_content
```

文字のスタイル(文字の要素の中身)。文字でない要素も計算済みのスタイルを持ち、受け継ぐ項目(字の大きさ・行の高さ・揃え・折り返し・空白の扱い・太さ・斜体・字の間・系統・縁取り・光彩)を子孫へ受け継ぐ(CSS と同じ。ui/style_sheet.h の is_inherited)

- `float size = 16.0f` — 字の大きさ(論理ピクセル)
- `float line_height = 1.3f` — 行の高さ(字の大きさの倍率)
- `text_align align = text_align::start` — 揃え
- `bool wrap = true` — 親の幅で折り返す
- `bool ellipsis = false` — 折り返さない行が入りきらなければ、終わりを「…」にする(CSS の text-overflow: ellipsis)。文字の要素に書き、CSS と同じく overflow が visible でなく、折り返さないときだけ効く。受け継がない
- `u32 line_clamp = 0` — 0 でなければこの行数まで出し、続きがあれば最後の行の終わりを「…」にする(CSS の line-clamp)。受け継がない
- `white_space_collapse collapse = white_space_collapse::collapse` — .nui に書いた文字の空白と改行の扱い
- `bool italic = false` — 斜体(text_options::italic)
- `float letter_spacing = 0.0f` — 字の間に足す幅(論理ピクセル。text_options::letter_spacing)
- `float weight = 0.0f` — 太さ(100〜900。0 ならフォントの太さ。text_options::weight)
- `std::string family` — フォントの系統(font_library。空か知らない系統なら既定の系統)
- `text_style style` — 色と飾り

### `ne::ui::image_content`(構造体)

```cpp
struct image_content
```

画像の要素の中身

- `u32 texture = shader::invalid_index` — テクスチャのバインドレス番号
- `glm::vec2 size = glm::vec2( 0.0f )` — 本来の大きさ(論理ピクセル。width / height が auto のときに使う)
- `image_style style` — 見た目

<a id="ne-ui-style_sheet-h"></a>

## `ne/ui/style_sheet.h`

ui::style_sheet: 名前の付いたスタイルの規則(CSS のクラスと状態の一部)。

- 要素にはクラスの名前を付け(document::add_class() など)、状態(乗っている・押している・フォーカス・選んでいる…)を持つ。hover / pressed / focus / focus-visible / focus-within は ui::interaction が付け、selected / disabled / checked などはゲームが付ける。
- 規則は「セレクター」と「スタイルの差分」(style_patch。書いた項目だけを上書きする)。セレクターは`.card`、`.card.big:hover`、`.panel:focus-visible`、`:disabled`、`.button:hover .label`(先祖の条件。空白で区切る)、`.list > .row`(直接の親の条件。> で区切る)、`.row:not( .selected )`・`:not( :hover, .a )`(.クラス か :状態 を 1 つずつ)、`:enabled`(= :not( :disabled ))、親の子の中の順番(`:first-child`・`:last-child`・`:only-child`・`:nth-child( 2n + 1 )`・`:nth-last-child( odd )`。CSS と同じく、隠した要素も数える)。型・#id・属性・兄弟(+ ~)・擬似要素などは対応していない(知らせる)。
- 要素のスタイル(CSS の重ねる順と同じ): C++ で書いたスタイル(document::create / edit_layout / edit_visual / set_text_content。ブラウザーの既定に当たる)から始め、受け継ぐ文字の項目は親の値(C++ で既定と違う値を書いた項目は除く)。合う規則を「レイヤー(style_layer。ウィジェット < アプリ)→ 詳しさ(クラスと状態の数の合計)→ シートの順 → 規則の順」に重ね(後が勝つ)、インラインの style(markup の style="" = document::set_inline_style)を重ね、!important の宣言をレイヤーを逆にして重ねる(インラインの !important が最後)。
- 受け継ぐのは文字の項目(font-size・line-height・text-align・white-space・font-weight・font-style・letter-spacing・font-family・text-outline・text-glow)と文字の色・キャレットと選択範囲の色・カーソル・visibility。文字の項目は文字でない要素にも書け、子孫の文字の要素へ受け継ぐ。text-decoration は受け継がない。

ファイル(.nss。parse_style_sheet())。CSS で書ける書き方は、できるだけ CSS と同じ意味で読む。CSS では書けるが nss では対応していない物は、書き間違いと分けて「CSS では書けるが nss では対応していない: …」と知らせる(unsupported_prefix)。

```cpp
/* コメント */ と // コメント(nss だけ)。$名前: 値; で変数(後の値の $名前 を置き換える。nss だけ)。
.card, .chip:hover { background: #ffffff10; border-radius: 10px; transition: background 0.12s ease-out; }
セレクターの並びの 1 つでも読めなければ規則ごと捨てる(CSS と同じ)。項目の名前と言葉は大文字小文字を区別しない。
値はどの項目も initial(既定の値)・inherit(親の値)・unset(受け継ぐ項目は inherit、ほかは initial)を書ける。最後の !important も書ける。
長さ: px(単位の無い数も px。nss だけ)、em(font-size では親の字の大きさ、ほかの項目では自分の字の大きさの倍)、
rem(ルートの要素の字の大きさの倍。無ければ rem_pixels)、vw / vh / vmin / vmax(画面の大きさの 1/100。論理ピクセル)、
割合(大きさの項目と font-size・line-height)。数・長さを書く所には式 calc() / min() / max() / clamp() も書ける(+ と - の前後は空ける。
割合を含められるのは width・height とその最小・最大、flex-basis、left など、translate。割合を含むものどうしの min・max と、
left など・translate の割合の min・max は読めない)。
項目:
レイアウト: display(flex / grid / none)、position(static / relative / absolute)、flex-direction、flex-wrap、flex-flow、flex
(none / auto / 伸び [縮み] [基準]。数 1 つなら基準は 0)、flex-grow、flex-shrink、flex-basis、justify-content、align-items、
align-self(この 2 つは baseline も。横に並べた子の文字の下を揃える)、align-content、justify-items、justify-self、place-items / place-content / place-self(縦 [横])、overflow・overflow-x・overflow-y
(visible / hidden / scroll / auto。auto は scroll と同じ: スクロールバーは溢れたときだけ描く。overflow は 1〜2 個: 横 縦)、scrollbar-gutter(auto / stable)、
width、height(auto / 12px / 50% / fit-content / min-content / max-content)、min-width、min-height(auto / 12px / 50%)、max-width、max-height(none / auto / 長さ)、
aspect-ratio(auto / 16 / 9 / 1.5。幅 ÷ 高さ。使われ方は style.h の layout_style::aspect_ratio)、
box-sizing(border-box だけ。大きさはいつも枠線と余白を含む)、padding、margin、inset(1〜4 個。CSS と同じ順。margin・inset は auto も)、
padding-left など・margin-left など(1 個)、left / top / right / bottom(auto・割合も。inset も同じ。absolute なら親の内側からの距離で、左右の両方を書き
大きさが auto なら伸ばす。relative なら並べた位置からずらす。static では使わない。style.h の layout_style::inset)、
gap(1〜2 個: 行 列)、row-gap、column-gap、grid-*(grid-template-columns など)。
見た目: background(none / 色 / グラデーション / [url( パス )] [位置 [/ 大きさ]] [繰り返し] [色])、
background-color、background-image(none / url( パス ) / グラデーション)、background-size(auto / cover / contain / 長さか割合 1〜2 個)、
グラデーションは linear-gradient( [角度 か to 辺 [辺],] 色 [位置 [位置]], 色, … )、radial-gradient( [circle / ellipse] [半径 1〜2 個 / closest-side など] [at 位置], … )、
conic-gradient( [from 角度] [at 位置], … )と、repeating- を付けて最初から最後の色までを繰り返すもの(位置は長さか割合。conic は角度か割合)、
background-position(object-position と同じ書き方。既定は左上)、background-repeat(repeat / repeat-x / repeat-y / no-repeat。1〜2 個)、
border-image(url( パス ) 切る位置 [fill] [/ 太さ] [埋め方])、border-image-source、border-image-slice(画像のピクセルの数か割合 1〜4 個と fill)、
border-image-width(長さか、border-width の何倍かの数。1〜4 個)、border-image-repeat(stretch / repeat / round。1〜2 個)、
url( パス ) は assets/ からのパス(読むのは呼ぶ側: app::ui_images。C++ で登録した名前も書ける)、border-radius(1〜4 個。画像の要素では画像の角も丸める)、
border・border-top など(太さ・線の種類・色を順不同で。どれも省ける。太さは長さか thin / medium / thick。線の種類は solid、
none / hidden は太さ 0、dashed などは solid で描く。線の種類を省いて太さを書いたら solid(nss だけ。CSS は描かない)、
色を省いたら色は変えない)、border-width・border-color・border-style(1〜4 個)、border-top-width など(辺ごと)、
box-shadow(none / [inset] x y [ぼかし [広げる]] 色。色は前でも後でもよい。, で並べる。前のものほど手前。inset は枠線の内側の影)、
backdrop-filter(none / blur( 長さ ) brightness( 倍率 ) saturate( 倍率 ) grayscale( 0〜1 ) を空白で並べる。後ろに見えるものを変える。画面の UI だけ。style.h の visual_style::backdrop)、
opacity(数か割合)、z-index(auto / 整数。兄弟の中の描く順。style.h の visual_style::z_index)、visibility(visible / hidden / collapse)、color、
caret-color(auto / 色。入力フィールドのキャレット。auto は文字の色)、selection-color(auto / 色。入力フィールドの選択範囲。nss だけ)、cursor(default / auto / pointer / text / move / *-resize /
not-allowed / none)、pointer-events(auto / none)、focusable、draggable(true / false。nss だけ)、
object-fit(fill / contain / cover / none / scale-down)、object-position(長さか割合か left / center / right と top / center / bottom。
1〜2 個)、transform(none / translate( x[, y] ) translateX( x ) translateY( y ) scale( s[, sy] ) scaleX( s ) scaleY( s ) rotate( 角度 ) を空白で並べる。
順は問わず、移動は足し、倍率は掛け、角度は足す。移動の割合は要素自身の大きさが基準)、translate / scale / rotate(CSS の個別の性質。transform と同じ合わせ方で合わせる)、
transform-origin(割合 か left / center / right と top / center / bottom。1〜2 個)。
文字(子孫の文字の要素へ受け継ぐ): font([斜体] [太さ] 大きさ[/行の高さ] 系統)、font-size、font-weight(1〜1000 / normal / bold)、
font-style(normal / italic / oblique)、letter-spacing(normal / 長さ。行の終わりには足さない)、
font-family(font_library の系統の名前。並びは最初の 1 つ)、line-height(倍率 / normal / 割合 / em / 長さ。どれも倍率にして受け継ぐ)、
text-align(start / center / end / left / right)、
white-space(normal / nowrap / pre / pre-wrap / pre-line。空白と改行の扱いは .nui に書いた文字だけ: C++ で渡した文字は書いたとおりに出す)、line-clamp(none / 行数。受け継がない。続きがあれば最後の行の終わりを「…」にし、高さもその行数にする)、
text-overflow(clip / ellipsis。受け継がない。文字の要素に white-space: nowrap; overflow: hidden と一緒に書く)、text-outline / text-glow(none / 太さ・半径 色。縁取り・光彩。nss だけ)、
text-decoration(none / underline / line-through / 両方)、text-decoration-color。
transition(none / [項目] [時間] [曲線] [遅れ], …。順は問わず、時間は 1 つ目が長さ・2 つ目が遅れ。項目を省くと all。
項目は all・background・border-color・border-width・color・opacity・border-radius・box-shadow・backdrop-filter・transform・translate・scale・rotate と
辺ごとの枠線、width・height(auto や中身の大きさとの間も)、min-width など・padding・margin・inset・left など・gap・flex・flex-grow・flex-basis
(数どうしの間だけ)。動かせない・知らない項目の組はその組だけ捨てる。曲線は linear / ease / ease-in / ease-out / ease-in-out / cubic-bezier())、
animation(none / 名前 時間 [曲線] [遅れ] [回数 / infinite] [normal / alternate] [none / forwards / backwards / both], …)。
@keyframes 名前 { from { … } 50% { … } to { … } }(0%〜100%。「0%, 100% { … }」のように並べてもよい。同じ名前を
また書くと前のものを置き換える。項目は動かせるものだけ。!important の宣言は使わない)。
@font-face { font-family: 系統; src: "fonts/Title.ttf"; }(src は url( … ) でもよい。並びは最初の 1 つ。src は assets/ からのパス。
読むのは呼ぶ側: app::ui_font_faces。style_sheet::font_faces())。
色: #rgb、#rgba、#rrggbb、#rrggbbaa、rgb() / rgba()(カンマか空白区切り、/ 不透明度、割合も)、hsl() / hsla()、transparent、名前の色(148 個)。
```

- トランジション: 規則に transition( 項目, 秒, 曲線 ) を書くと、その項目が変わったときに時間をかけて変える(document::update() の delta_time で進む)。変えられるのは色(背景・枠線・文字)、不透明度、角の半径、枠線の太さ、影、後ろのぼかし、変形、大きさ・余白・位置(動いている間は毎フレーム並べ直す)。いちばん詳しい規則の transition が使われる(CSS と同じく、まとめて上書き)。途中で戻ると今の値から戻る。要素を作って初めてのスタイルでは動かさない。
- キーフレームのアニメーション: 規則に animation を書くと、その名前が付いたとき(要素を作ったときも)に始まり、名前が外れたら止まって元のスタイルに戻る。動かせるのはトランジションと同じ項目(枠線の太さ・大きさ・余白・位置は除く)。動いている値はスタイルとトランジションの上に重ね、描くとき・当たり判定に使う(document::visual() は重ねる前のスタイル。並べ直さない)。

### `ne::ui::easing`(構造体)

```cpp
struct easing
```

トランジションの速さの曲線(CSS の cubic-bezier)

- `float x1 = 0.25f` — 1 つ目の制御点の x
- `float y1 = 0.1f` — 1 つ目の制御点の y
- `float x2 = 0.25f` — 2 つ目の制御点の x
- `float y2 = 1.0f` — 2 つ目の制御点の y
- `static constexpr easing linear() noexcept` — 直線
- `static constexpr easing ease() noexcept` — ease
- `static constexpr easing ease_in() noexcept` — ease-in
- `static constexpr easing ease_out() noexcept` — ease-out
- `static constexpr easing ease_in_out() noexcept` — ease-in-out
- `static constexpr easing cubic_bezier( float p1x, float p1y, float p2x, float p2y ) noexcept` — cubic-bezier( p1x, p1y, p2x, p2y )
- `float operator()( float t ) const noexcept` — 進み具合 t(0〜1)の値

### `ne::ui::style_property`(列挙)

```cpp
enum class style_property : u8
```

スタイルの項目(規則が書ける項目)

- `display` — display
- `position` — position
- `direction` — flex-direction
- `wrap` — flex-wrap
- `justify_content` — justify-content
- `align_items` — align-items
- `align_self` — align-self
- `overflow_x` — overflow-x
- `overflow_y` — overflow-y
- `scrollbar_gutter` — scrollbar-gutter
- `flex_grow` — flex-grow
- `flex_shrink` — flex-shrink
- `flex_basis` — flex-basis
- `width` — width
- `height` — height
- `min_width` — min-width
- `min_height` — min-height
- `max_width` — max-width
- `max_height` — max-height
- `aspect_ratio` — aspect-ratio
- `padding_left` — padding-left
- `padding_top` — padding-top
- `padding_right` — padding-right
- `padding_bottom` — padding-bottom
- `margin_left` — margin-left
- `margin_top` — margin-top
- `margin_right` — margin-right
- `margin_bottom` — margin-bottom
- `margin_left_auto` — margin-left: auto
- `margin_top_auto` — margin-top: auto
- `margin_right_auto` — margin-right: auto
- `margin_bottom_auto` — margin-bottom: auto
- `column_gap` — column-gap
- `row_gap` — row-gap
- `left` — left
- `top` — top
- `right` — right
- `bottom` — bottom
- `left_specified` — left を書いた(位置を書いた辺のマーク。スタイルの合成に使う)
- `top_specified` — top を書いた(位置を書いた辺のマーク。スタイルの合成に使う)
- `right_specified` — right を書いた(位置を書いた辺のマーク。スタイルの合成に使う)
- `bottom_specified` — bottom を書いた(位置を書いた辺のマーク。スタイルの合成に使う)
- `align_content` — align-content
- `justify_items` — justify-items
- `justify_self` — justify-self
- `grid_template_columns` — grid-template-columns
- `grid_template_rows` — grid-template-rows
- `grid_auto_columns` — grid-auto-columns
- `grid_auto_rows` — grid-auto-rows
- `grid_auto_flow` — grid-auto-flow
- `grid_column` — grid-column
- `grid_row` — grid-row
- `background` — background
- `gradient` — グラデーション(background の linear-gradient() など)
- `radius` — border-radius
- `background_image` — background-image
- `background_size` — background-size
- `background_position` — background-position
- `background_repeat` — background-repeat
- `border_image_source` — border-image-source
- `border_image_slice` — border-image-slice
- `border_image_fill` — border-image-slice の fill
- `border_image_width` — border-image-width
- `border_image_repeat` — border-image-repeat
- `border_top_width` — border-top-width
- `border_right_width` — border-right-width
- `border_bottom_width` — border-bottom-width
- `border_left_width` — border-left-width
- `border_top_color` — border-top-color
- `border_right_color` — border-right-color
- `border_bottom_color` — border-bottom-color
- `border_left_color` — border-left-color
- `shadow` — box-shadow
- `backdrop_filter` — backdrop-filter
- `opacity` — opacity
- `z_index` — z-index
- `text_color` — color
- `caret_color` — caret-color
- `selection_color` — selection-color
- `hit_testable` — 当たり判定をする(hit-testable)
- `focusable` — フォーカスできる(focusable)
- `draggable` — ドラッグできる(draggable)
- `cursor` — cursor
- `scrollbar` — スクロールバーの見た目(scrollbar-*)
- `transform` — transform
- `translate` — translate
- `scale` — scale
- `rotate` — rotate
- `transform_origin` — transform-origin
- `visible` — visibility
- `object_fit` — object-fit
- `object_position` — object-position
- `font_size` — font-size
- `line_height` — line-height
- `text_align` — text-align
- `text_wrap` — text-wrap
- `text_overflow` — text-overflow
- `white_space_collapse` — white-space の空白と改行の扱い
- `line_clamp` — line-clamp
- `font_style` — font-style
- `letter_spacing` — letter-spacing
- `font_weight` — font-weight
- `font_family` — font-family
- `text_outline` — text-outline の色
- `text_outline_width` — text-outline の太さ
- `text_glow` — text-glow の色
- `text_glow_radius` — text-glow の半径
- `text_underline` — 下線(text-decoration: underline)
- `text_strikeout` — 取り消し線(text-decoration: line-through)
- `text_decoration_color` — 下線・取り消し線の色(text-decoration-color)
- `count` — 項目の数(番兵。項目としては使わない)

### `ne::ui::style_property_set`(クラス)

```cpp
class style_property_set
```

style_property の集合(スタイルの差分が書いた項目)。for_each() は入っている項目だけを番号の順に回る

- `void insert( style_property p ) noexcept` — 項目を足す
- `bool contains( style_property p ) const noexcept` — 項目がある
- `bool empty() const noexcept` — 空
- `style_property_set& operator|=( const style_property_set& other ) noexcept` — 和をとる
- `style_property_set& operator&=( const style_property_set& other ) noexcept` — 共通部分をとる
- `style_property_set& operator-=( const style_property_set& other ) noexcept` — other の項目を除く
- `template <class F> void for_each( F&& f ) const` — 入っている項目ごとに f を呼ぶ

### `ne::ui::animation_fill`(列挙)

```cpp
enum class animation_fill : u8
```

キーフレームのアニメーションの終わった後・始まる前に値を残すか(CSS の animation-fill-mode)

- `none` — 値を残さない
- `forwards` — 終わった後も最後のキーフレームの値を残す
- `backwards` — 始まるまでの遅れの間も、最初のキーフレームの値にする
- `both` — 前後とも値を残す

### `ne::ui::animation_spec`(構造体)

```cpp
struct animation_spec
```

キーフレームのアニメーション(CSS の animation)。name は style_sheet::keyframes の名前

- `std::string name` — キーフレームの名前
- `float duration = 0.0f` — 1 回の長さ(秒)
- `float delay = 0.0f` — 始めるまでの時間(秒)
- `ui::easing curve = ui::easing::ease()` — 速さの曲線(キーフレームの間ごとに掛ける。CSS と同じ)
- `float iterations = 1.0f` — 回数(小数も。std::numeric_limits<float>::infinity() なら続ける)
- `bool alternate = false` — 往復する(偶数回目は逆向きに進む)
- `animation_fill fill = animation_fill::none` — 前後に値を残すか

### `ne::ui::transition_spec`(構造体)

```cpp
struct transition_spec
```

トランジション 1 つ(項目・時間・曲線)

- `style_property property = style_property::count` — 時間をかけて変える項目(count なら変えられる項目すべて)
- `float duration = 0.0f` — 長さ(秒)
- `float delay = 0.0f` — 始めるまでの時間(秒)
- `ui::easing curve = ui::easing::ease()` — 速さの曲線

### `ne::ui::style_context`(構造体)

```cpp
struct style_context
```

規則を重ねるときの親のスタイルと字の大きさ(inherit と em・rem の基準。document がスタイルの計算で渡す)

- `const layout_style* parent_layout = nullptr` — 親の計算済みのスタイル(ルートなら無く、inherit は既定の値)
- `const visual_style* parent_visual = nullptr` — 親の見た目のスタイル
- `const text_content* parent_text = nullptr` — 親の文字のスタイル
- `float parent_font_size = rem_pixels` — font-size の em と % の基準(親の字の大きさ)
- `float font_size = rem_pixels` — em の基準(自分の字の大きさ。ピクセル)
- `float root_font_size = rem_pixels` — rem の基準(ルートの要素の字の大きさ。ピクセル)
- `glm::vec2 viewport` — vw・vh の基準(画面の大きさ。論理ピクセル)

### `ne::ui::style_patch`(クラス)

```cpp
class style_patch
```

スタイルの差分(書いた項目だけを上書きする)。sheet.rule( ".card:hover" ).background( c ).radius( r ) のように続けて書く

- `NE_UI_LAYOUT_PROPERTIES( NE_UI_LAYOUT_SETTER )` — レイアウトの項目を書く関数(項目ごとにマクロで作る)
- `NE_UI_VISUAL_PROPERTIES( NE_UI_VISUAL_SETTER )` — 見た目の項目を書く関数(項目ごとにマクロで作る)
- `NE_UI_TEXT_PROPERTIES( NE_UI_TEXT_SETTER )` — 文字の項目を書く関数(項目ごとにマクロで作る)
- `style_patch& padding( const edges& e )` — 余白・位置の 4 辺まとめて(CSS の padding)
- `style_patch& margin( const edges& e )` — 4 辺の margin(CSS の margin)
- `style_patch& margin_auto( const edge_flags& e )` — margin: auto の辺のマーク
- `style_patch& inset( const offset_edges& e )` — 4 辺の位置(CSS の inset)
- `style_patch& inset_specified( const edge_flags& e )` — 位置を書いた辺のマーク
- `style_patch& border_width( float w )` — 枠線の 4 辺まとめて(CSS の border-width / border-color / border)
- `style_patch& overflow( overflow_axes o )` — 横と縦をまとめて(CSS の overflow)
- `style_patch& gap( glm::vec2 g )` — 子の間隔(x: 列の間、y: 行の間。CSS の column-gap と row-gap)
- `style_patch& border_color( const color& c )` — 枠線の色を全部の辺に書く
- `style_patch& border( float w, const color& c )` — 枠線の太さと色を全部の辺に書く
- `style_patch& transition( style_property property, float duration, easing curve = easing::ease(), float delay = 0.0f )` — トランジション(続けて書くと足す)。transition_all は変えられる項目すべて。no_transition は消す(動かさない)
- `style_patch& transition_all( float duration, easing curve = easing::ease(), float delay = 0.0f )` — すべての動かせる項目にトランジションを付ける
- `style_patch& no_transition()` — トランジションを消す(transition: none)
- `bool has_transitions() const noexcept` — トランジションがある
- `std::span<const transition_spec> transitions() const noexcept` — トランジション
- `style_patch& animation( animation_spec spec )` — キーフレームのアニメーション(続けて書くと足す。同じ項目なら後のものが勝つ)。no_animation は消す(止める)。トランジションと同じく、いちばん詳しい規則のものをまとめて使う
- `style_patch& no_animation()` — アニメーションを消す(animation: none)
- `bool has_animations() const noexcept` — アニメーションがある
- `std::span<const animation_spec> animations() const noexcept` — アニメーション
- `bool has( style_property p ) const noexcept` — 項目を書いた
- `const style_property_set& properties() const noexcept` — 書いた項目の集合
- `bool empty() const noexcept` — 何も書いていない
- `style_patch& reset( const style_property_set& which )` — which の項目を既定の値(layout_style・visual_style・text_content を作ったときの値)にする(CSS の initial)
- `style_patch& inherit( const style_property_set& which )` — which の項目を親の計算済みの値にする(CSS の inherit。重ねるときに style_context の親からコピーする。親が無ければ既定の値)。文字の色・キャレットと選択範囲の色・カーソル・visibility は「無し」にする(先祖のものを使う)
- `const style_property_set& inherited_properties() const noexcept` — inherit と書いた項目
- `bool inherits_from_parent() const noexcept` — 受け継がない項目を inherit で書いた(親のスタイルが変わったら計算し直す)
- `void append_images( std::vector<image_name>& out ) const` — 書いた画像の名前(background-image と border-image-source)を out の後ろに足す
- `void add_context_relative( std::string_view name, std::string_view value, bool viewport )` — 字の大きさか画面の大きさに依る宣言(em・rem・font-size の %・line-height の長さ・vw・vh。.nss を読むときに足される)。重ねるとき(style_context があるとき)に、そのときの大きさで読み直して上書きする。viewport は vw・vh を使ったか
- `bool has_context_relative() const noexcept` — em・rem・vw・vh などの値がある
- `bool uses_viewport() const noexcept` — vw・vh を使った宣言がある(画面の大きさが変わったら計算し直す)
- `style_patch& make_important()` — !important(CSS): 今書いてある項目・トランジション・アニメーションを、重ねるときの後の段(important)に回す。merge() では important の項目を important でない項目で上書きしない(同じ規則の中でも CSS と同じく勝つ)
- `const style_property_set& important_properties() const noexcept` — !important の項目
- `bool has_important() const noexcept` — !important の項目がある
- `bool transitions_important() const noexcept` — トランジションが !important
- `bool animations_important() const noexcept` — アニメーションが !important
- `void apply( layout_style& layout, visual_style& visual, text_content* text, const style_context* context = nullptr ) const` — 書いた項目をスタイルに上書きする(nullptr の text には文字の項目を書かない)。context が無ければ inherit は既定の値、字の大きさに依る値は rem_pixels を基準にしたもの、vw・vh は 0
- `void apply( layout_style& layout, visual_style& visual, text_content* text, bool important, const style_context* context = nullptr ) const` — 重ねる段の片方だけを上書きする(important なら !important の項目だけ、そうでなければほかの項目だけ)
- `void merge( const style_patch& other )` — other の書いた項目で上書きする

### `ne::ui::keyframes`(クラス)

```cpp
class keyframes
```

名前の付いたキーフレームの並び(CSS の @keyframes)。各キーフレームは動かせる項目(is_keyframe_animatable)の差分で、ほかの項目は使わない。0 と 1 のキーフレームが無ければ、そこは要素のスタイルの値

#### `frame`(構造体)

```cpp
struct frame
```

キーフレーム 1 つ(位置とスタイル)

- `float offset = 0.0f` — キーフレームの位置(0〜1)
- `style_patch patch` — スタイルの差分

- `explicit keyframes( std::string keyframes_name )` — 名前を受け取って作る
- `style_patch& at( float offset )` — offset(0〜1)のキーフレーム(同じ位置なら同じもの。参照は keyframes が生きている間使える)
- `void clear()` — 空にする
- `const std::string& name() const noexcept` — 名前
- `std::size_t size() const noexcept` — キーフレームの数
- `const frame& operator[]( std::size_t i ) const noexcept` — i 番目のキーフレーム(offset の順)

### `ne::ui::child_order`(構造体)

```cpp
struct child_order
```

親の子の中の順番の条件(:first-child・:nth-child() など): step × n + offset 番目(n は 0 以上。番号は 1 から)

#### `origin`(列挙)

```cpp
enum class origin : u8
```

どこから数えるか

- `first` — 最初の子から数える
- `last` — 最後の子から数える
- `only` — 子が 1 つだけ(step と offset は使わない)

- `origin from = origin::first` — 数え始める端
- `int step = 0` — 何番おきか
- `int offset = 1` — 何番目からか
- `bool matches( u32 number, u32 count ) const noexcept` — 順番に合うか。number は最初の子を 1 とした番号、count は子の数

### `ne::ui::selector`(構造体)

```cpp
struct selector
```

セレクター: 左が先祖の条件、右が対象の要素の条件

#### `part`(構造体)

```cpp
struct part
```

セレクターの 1 つの部分(クラスと状態)

- `std::vector<u32> classes` — クラスの番号
- `state_flags states = 0` — 状態
- `std::vector<u32> excluded_classes` — :not( .a ) で書いたクラス(どれも付いていないこと)
- `state_flags excluded_states = 0` — :not( :hover ) と :enabled の状態(どれも無いこと)
- `std::vector<child_order> orders` — 順番の条件(すべてに合うこと)
- `std::vector<child_order> excluded_orders` — :not( :first-child ) などの順番の条件(どれにも合わないこと)
- `bool ordered() const noexcept` — 順番の条件がある
- `bool direct = false` — 右の部分の要素の親そのもの(> で区切った)。false なら先祖のどれか

- `std::vector<part> parts` — 部分(左が先祖)
- `u32 specificity = 0` — クラスと状態と順番の条件(:not() は中の 1 つ、:enabled は 1)の数の合計

### `ne::ui::style_dependencies`(構造体)

```cpp
struct style_dependencies
```

規則のセレクターが要素のどの状態・クラスに依るか。状態・クラスが変わったとき、スタイルを計算し直す範囲を document が決める(変わった要素だけ・子まで・子孫すべて)。style_sheet が規則を足すたびに書き足す

- `state_flags target_states = 0` — 対象の要素の条件にある状態(変わった要素のスタイルが変わる)
- `state_flags parent_states = 0` — 対象のすぐ左の > の条件にある状態(子のスタイルが変わる)
- `state_flags ancestor_states = 0` — それより左の先祖の条件にある状態(子孫のスタイルが変わる)
- `std::vector<u32> ancestor_classes` — 先祖の条件にあるクラス(番号の順。変わったら子孫のスタイルが変わる)
- `bool ancestor_conditions = false` — 先祖の条件のある規則がある(親が変わると合い方が変わる)
- `bool target_orders = false` — 対象の条件に順番がある(子の並びが変わったら、その親の子のスタイルが変わる)
- `bool ancestor_orders = false` — 先祖の条件に順番がある(子の並びが変わったら、その親の子孫のスタイルが変わる)
- `void add( const selector& s )` — セレクターを足す
- `bool has_ancestor_class( u32 id ) const noexcept` — 先祖の条件にクラスがある

### `ne::ui::style_parse_result`(構造体)

```cpp
struct style_parse_result
```

スタイルシートの文字列(CSS の一部。ne/ui/style_sheet.h の下の説明)を読んで sheet に規則を足す。書き間違いは「ファイル名:行: 理由」をログに出し、その宣言(セレクターが読めなければその規則)だけを飛ばす

- `u32 rules = 0` — 読めた規則の数
- `u32 errors = 0` — 知らせの数(messages の数。unsupported も含む)
- `u32 unsupported = 0` — そのうち「CSS では書けるが nss では対応していない」もの
- `std::vector<std::string> messages` — 書き間違いのメッセージ(ログに出したものと同じ)

### `ne::ui::style_value_kind`(列挙)

```cpp
enum class style_value_kind : u8
```

書ける項目と、その値の種類(エディタの入力の助け: 選択肢・ドラッグで増減・色の見本)

- `keyword` — 決まった言葉の 1 つ(keywords。true / false も)
- `length` — 長さ(12px・50%。いくつか並ぶもの・auto も。増減するのは最初の数)
- `number` — 単位の無い数(flex-grow・opacity など)
- `color` — 色
- `other` — まとめて書くもの(border・transition など)

### `ne::ui::style_property_info`(構造体)

```cpp
struct style_property_info
```

スタイルの項目の情報(名前と値の種類)

- `std::string_view name` — CSS の名前
- `style_value_kind kind = style_value_kind::other` — 値の種類
- `std::span<const std::string_view> keywords` — kind が keyword のとき(同じ意味の別名も入る)

### `ne::ui::style_layer`(列挙)

```cpp
enum class style_layer : u8
```

document に重ねるスタイルシートのレイヤー(ウィジェットの既定 → アプリ)。詳しさより先に比べ、後のレイヤーが勝つ(CSS の @layer と同じ。!important の宣言は逆に前のレイヤーが勝つ)

- `component` — ウィジェット(context_menu、menu_bar、title_bar、immediate)の組み込みの見た目
- `application` — アプリの規則(.nss のファイルなど)

### `ne::ui::font_face`(構造体)

```cpp
struct font_face
```

@font-face(フォントの系統と、そのフォントのファイル)

- `std::string family` — フォントの系統
- `std::string source` — フォントのファイルのパス(assets/ から)
- `u32 line = 0` — 行の番号

### `ne::ui::style_sheet`(クラス)

```cpp
class style_sheet final : non_copyable
```

名前の付いたスタイルの規則の集まり(.nss を読んだもの)

#### `rule_entry`(構造体)

```cpp
struct rule_entry
```

規則 1 つ

- `ui::selector selector` — セレクター
- `style_patch patch` — スタイルの差分
- `u32 order = 0` — 足した順(詳しさが同じなら後が勝つ)
- `std::string text` — セレクターの文字列(知らせに使う)
- `std::string origin` — 規則を書いた所(「ファイル名:行」。C++ で足した規則は空)

- `style_patch& rule( std::string_view selector, std::string_view origin = {} )` — 規則を足して、スタイルの差分を返す(参照は style_sheet が生きている間ずっと使える)。セレクターが読めなければログに出し、どの要素にも合わない規則を返す。origin は書いた所(知らせに使う)
- `void clear()` — 規則・キーフレーム・@font-face をすべて消す
- `ui::keyframes& keyframes( std::string_view name )` — 名前のキーフレームの並び(無ければ作る。参照は style_sheet が生きている間ずっと使える)
- `const ui::keyframes* find_keyframes( std::string_view name ) const noexcept` — 名前のキーフレーム(無ければ nullptr)
- `void add_font_face( font_face face )` — @font-face を足す
- `std::span<const font_face> font_faces() const noexcept` — @font-face
- `u64 version() const noexcept` — 変わるたびに増える(document がスタイルを計算し直す。返した style_patch を後から書き換えたら touch() を呼ぶ)
- `void touch() noexcept` — 変えたことを知らせる(バージョンを上げる)
- `std::span<const u32> rules_with_class( u32 class_id ) const noexcept` — document が使う: 対象の要素の条件の最初のクラスごとの規則、クラスの無い規則
- `std::span<const u32> rules_without_class() const noexcept` — クラスの条件の無い規則
- `const rule_entry& at( u32 index ) const noexcept` — 規則
- `u32 size() const noexcept` — 規則の数
- `const style_dependencies& dependencies() const noexcept` — 規則が依る状態とクラス

### `ne::ui::builtin_style_sheet`(構造体)

```cpp
struct builtin_style_sheet
```

文字列から読んだスタイルシート(ウィジェットの組み込みの見た目を関数の static に持つ。読んだ後は書き換えない)

- `style_sheet sheet` — スタイルシート
- `builtin_style_sheet( std::string_view text, std::string_view file_name )` — 文字を読んで作る

### 関数・定数・型の別名・マクロ

- `using state_flags = u32` — 状態(ビット)
- `inline constexpr state_flags hover = 1u << 0` — ポインタが乗っている(子孫に乗っていても立つ)
- `inline constexpr state_flags pressed = 1u << 1` — 押している(子孫を押していても立つ。CSS の :active)
- `inline constexpr state_flags focus = 1u << 2` — フォーカスがある
- `inline constexpr state_flags focus_visible = 1u << 3` — キーボード・ゲームパッドで移したフォーカス(枠を見せる)
- `inline constexpr state_flags selected = 1u << 4` — 選んでいる
- `inline constexpr state_flags checked = 1u << 5` — チェックしている
- `inline constexpr state_flags disabled = 1u << 6` — 止めている
- `inline constexpr state_flags invalid = 1u << 7` — 値が正しくない
- `constexpr state_flags custom( u32 index ) noexcept` — ゲームが自由に使う状態(セレクターでは :state0 〜 :state7)
- `inline constexpr state_flags focus_within = 1u << 16` — 自分か子孫にフォーカスがある
- `std::optional<state_flags> state_from_name( std::string_view name ) noexcept` — セレクターの状態の名前(hover、pressed / active、focus、focus-visible、focus-within、selected、checked、disabled、invalid、state0〜7)
- `u32 class_id( std::string_view name )` — クラスの名前を番号にする(プロセスで共通。同じ名前は同じ番号。どのスレッドからでもよい)
- `std::string class_name( u32 id )` — クラスの番号から名前を引く
- `inline constexpr std::size_t style_property_count = static_cast<std::size_t>( style_property::count )` — 項目の数
- `std::string_view style_property_name( style_property p ) noexcept` — C++ の項目の名前(flex_shrink など。知らせに使う)
- `constexpr bool is_border_width( style_property p ) noexcept` — 枠線の太さの項目
- `constexpr bool is_border_color( style_property p ) noexcept` — 枠線の色の項目
- `constexpr bool is_transform( style_property p ) noexcept` — 変形の項目(transform と個別の translate / scale / rotate)
- `constexpr bool is_animatable_layout( style_property p ) noexcept` — トランジションで動かせる、レイアウトの項目(動いている間は毎フレーム並べ直す)
- `constexpr bool is_animatable( style_property p ) noexcept` — トランジションで時間をかけて変えられる項目か。width・height は auto や中身の大きさ・割合との間も動く: 始めるときに行き先の並びを 1 度求め、そのときの大きさ(px)まで動かし、着いたら書いた値にする(途中で中身や画面の大きさが変わった分は、着いたときに合う)。ほかの大きさ・余白・位置は、数どうし(px と割合)だけ動く(auto・none・min() などとの間はすぐに変わる)
- `constexpr bool is_keyframe_animatable( style_property p ) noexcept` — キーフレームのアニメーションで動かせる項目(トランジションと同じ。枠線の太さや大きさなど、レイアウトに効くものは除く)
- `constexpr bool is_inherited( style_property p ) noexcept` — CSS で受け継ぐ項目(書かなければ親の値)。文字の項目はスタイルの計算で親の text_content からコピーする。文字の色・キャレットと選択範囲の色・カーソル・visibility は「無し」(std::nullopt)が先祖のものを使う(描くとき・当たり判定で先祖をたどる)
- `inline constexpr float rem_pixels = 16.0f` — 長さの rem の 1 つ分の既定(論理ピクセル)。ルートの要素に font-size が無いときの CSS のルートの字の大きさ(text_content::size の既定)
- `void inherit_text( const text_content& parent, text_content& text ) noexcept` — 受け継ぐ文字の項目(is_inherited)を parent から text へコピーする(要素のスタイルの計算の始まり)
- `bool same_inherited_text( const text_content& a, const text_content& b ) noexcept` — 受け継ぐ文字の項目がどれも同じか(違えば子のスタイルを計算し直す)
- `style_property_set differing_properties( const layout_style& layout_a, const visual_style& visual_a, const text_content* text_a, const layout_style& layout_b, const visual_style& visual_b, const text_content* text_b )` — 2 つのスタイルで値の違う項目(text のどちらかが nullptr なら文字の項目は比べない)
- `const style_property_set& inherited_text_properties() noexcept` — 受け継ぐ文字の項目(is_inherited)
- `style_property_set written_text_properties( const text_content& base_text )` — C++ で書いた文字のスタイルのうち、既定と違う受け継ぐ項目(親から受け継がず、この値を使う。CSS のブラウザーの既定が受け継ぎより強いのと同じ)
- `void apply_text_properties( const style_property_set& properties, const text_content& base_text, text_content& text )` — properties の文字の項目を base_text から text へコピーする
- `std::optional<selector> parse_selector( std::string_view text, std::string* error = nullptr )` — セレクターの文字列を読む(読めなければ空。error に理由を書く)
- `inline constexpr std::string_view unsupported_prefix = "CSS では書けるが nss では対応していない: "` — CSS では正しいが nss が対応していない書き方の知らせのマーク(書き間違いの知らせと分ける。知らせの文の中にある)
- `inline bool is_unsupported_message( std::string_view message ) noexcept` — 「CSS では書けるが nss では対応していない」の知らせ
- `style_parse_result parse_style_sheet( std::string_view text, style_sheet& sheet, std::string_view file_name = "<style>" )` — スタイルシートの文字を読んで sheet に規則を足す
- `std::vector<std::string> parse_style_declarations( std::string_view text, style_patch& patch )` — 「項目: 値; …」(.nss の { } の中と同じ書き方。変数は使えない)を patch に書く。transition と animation は書けない。読めなかった宣言の理由を返す(読めた宣言は書く)
- `std::optional<color> parse_style_color( std::string_view text ) noexcept` — 色の書き方(.nss と同じ。#rgb、#rrggbbaa、rgb()、rgba()、transparent、white、black)を読む
- `std::span<const style_property_info> style_properties() noexcept` — スタイルの項目の情報の一覧(読み方の表の順)
- `const style_property_info* find_style_property( std::string_view name ) noexcept` — CSS の名前の項目の情報(無ければ nullptr)
- `NE_UI_LAYOUT_PROPERTIES( X )` — レイアウトの項目の一覧(マクロ)
- `NE_UI_VISUAL_PROPERTIES( X )` — 見た目の項目の一覧(マクロ)
- `NE_UI_TEXT_PROPERTIES( X )` — 文字の項目の一覧(マクロ)
- `NE_UI_PROPERTY_ENUM( name, path )` — 項目の列挙子を作るマクロ
- `NE_UI_PATCH_SETTER( group, type, name, path )` — 差分の設定関数を作るマクロ
- `NE_UI_LAYOUT_SETTER( name, path )` — レイアウトの項目の設定関数を作るマクロ
- `NE_UI_VISUAL_SETTER( name, path )` — 見た目の項目の設定関数を作るマクロ
- `NE_UI_TEXT_SETTER( name, path )` — 文字の項目の設定関数を作るマクロ

<a id="ne-ui-text-h"></a>

## `ne/ui/text.h`

文字列を並べる(シェーピング、フォールバック、折り返し)と、字の輪郭の GPU 用のデータ。

- ui::text_system::layout() が UTF-8 の文字列を字の並び(ui::text_layout)にする。字の選び方と位置は HarfBuzz が求め、使うフォントは文字ごとに、渡した順で最初にその字を持つものにする(フォールバック)。
- 字の形は「輪郭の GPU 用のデータ」(HarfBuzz の harfbuzz-gpu。Slug の方法)で描く。初めて使う字だけを layout() の中で作り、ui::glyph_atlas に足していく。焼いた画像は作らないので、どの大きさでも輪郭のまま鮮明に描け、初めて出る字も待たない。
- text_layout を draw_list::add_text() に渡すと、字1つが図形1つ(ui_kind_glyph)になる。

スレッド: text_system はゲームスレッドで使う(layout() は同時に呼ばない)。glyph_atlas の読み取り(ne.ui)は描画スレッドから同時に行ってよい。

範囲ごとのスタイル(text_options::spans): 大きさ・太さを変え(並べ直す)、描くときのスタイル(色、下線など)の番号を付け、文の中に物(画像など)の場所を空ける。行の高さは行ごとに、その行で一番大きいものに合わせる。

対象外: 右から左へ書く文字の並べ替え(双方向)、縦書き。

### `ne::ui::glyph_atlas`(クラス)

```cpp
class glyph_atlas final : non_copyable
```

字の輪郭のデータを並べた領域(追記だけ)。GPU では ne.ui が同じ並びのバッファにコピーして読む。書き込み(text_system)は1つのスレッドから、読み取りはどのスレッドからでもよい(書いた範囲は変わらない)

- `static constexpr u32 texel_size = 8` — 字のデータの単位のバイト数(16bit 整数 × 4)
- `glyph_atlas()` — 空で作る
- `u64 size() const noexcept` — 書き込み済みの大きさ(バイト)。これより前は読んでよい
- `void copy( u64 offset, std::span<std::byte> out ) const noexcept` — [offset, offset + out.size()) をコピーする(size() より前だけ)
- `u64 instance_id() const noexcept` — 別の glyph_atlas と区別する番号(ne.ui が GPU のコピーを作り直すかを決める)
- `static constexpr u32 full = 0xFFFFFFFFu` — 書き込み(text_system だけが使う)。追記した位置を、データの単位(texel)の番号で返す。上限を超えたら full
- `u32 append( std::span<const std::byte> data )` — データを足し、位置を返す

### `ne::ui::text_align`(列挙)

```cpp
enum class text_align : u8
```

行の揃え

- `start` — 左揃え(右から左の文では右)
- `center` — 中央
- `end` — 右揃え(右から左の文では左)

### `ne::ui::text_span`(構造体)

```cpp
struct text_span
```

範囲ごとのスタイル(text_options::spans)。範囲は元の文字列のバイトの位置。重なれば後のものを使う(重ねない使い方を想定する)

- `u32 first = 0` — 範囲の始まり(バイト)
- `u32 end = 0` — 範囲の終わり(バイト)
- `float scale = 1.0f` — 字の大きさに掛ける(text_options::size × scale)
- `float weight = 0.0f` — 太さ(text_options::weight と同じ)。0 なら text_options::weight
- `std::optional<bool> italic` — 斜体(無ければ text_options::italic)
- `std::optional<float> letter_spacing` — 字の間に足す幅(ピクセル。無ければ text_options::letter_spacing)
- `u32 style = 0` — 描くときのスタイルの番号(draw_list::add_text の styles。0 は全体のスタイル)。並べ方には効かない
- `std::span<const font* const> fonts` — 空でなければ、範囲の文字はこのフォントの並びから字を探す(別の系統。layout() の間だけ読む)。行の高さとベースラインは layout() に渡したフォントのまま
- `glm::vec2 object = glm::vec2( 0.0f )` — 0 でなければ、範囲の文字を描かず、この大きさ(ピクセル)の場所を空ける(文の中の画像など。text_layout::objects())。縦は字の真ん中に合わせ、両側で折り返せる

### `ne::ui::text_options`(構造体)

```cpp
struct text_options
```

並べ方の設定(幅・折り返し・揃え・範囲ごとのスタイル)

- `float size = 16.0f` — 文字の大きさ(ピクセル。1 em の大きさ)
- `float line_height = 1.3f` — 行の高さ(size に掛ける倍率)
- `float max_width = 0.0f` — 折り返す幅(ピクセル)。0 なら折り返さない(改行だけで行を変える)
- `text_align align = text_align::start` — max_width の中での揃え
- `bool wrap = true` — false なら max_width を揃え(と ellipsis)にだけ使い、折り返さない
- `bool ellipsis = false` — wrap が false のとき、max_width に入りきらない行の終わりを「…」にする
- `float weight = 0.0f` — 太さ(wght。100〜900)。0 ならフォントの太さ(font_weight_range::base)。可変フォントは軸の範囲に収め、軸の無いフォントは太くするときだけ合成の太字にする。太さ(整数に丸めた値)ごとに字のデータを作るので、少しずつ動かす使い方は避ける
- `bool italic = false` — 斜体。フォントに斜体の軸(ital・slnt)があればそれを使い、無ければ輪郭を 14 度傾ける(字の送りは変わらない)
- `float letter_spacing = 0.0f` — 字の塊の間に足す幅(ピクセル。負なら詰める)。行の終わりには足さない。0 でなければ合字(fi など)を使わない
- `u32 max_lines = 0` — 0 でなければこの行数まで並べ、続きがあれば最後の行の終わりを「…」にする
- `bool distance_field = false` — 字ごとに輪郭からの距離の表を作る(縁取り・光彩を描くとき。初めての字だけ作る)
- `std::span<const text_span> spans` — 範囲ごとのスタイル(layout() の間だけ読む)

### `ne::ui::text_glyph`(構造体)

```cpp
struct text_glyph
```

並べた字1つ

- `rect bounds` — 字の輪郭を囲む四角(ピクセル。text_layout の左上が原点)
- `glm::vec4 em` — bounds の左上と右下に当たる、フォントの単位の座標(x0, y_top, x1, y_bottom。y は上が正)
- `u32 data = 0` — 輪郭のデータの位置(glyph_atlas の texel の番号)
- `u32 cluster = 0` — 元の文字列の中の位置(バイト)
- `u32 font = 0` — 使ったフォントの番号: layout() に渡した並びの番号。範囲のフォント(text_span::fonts)はその後ろに続く
- `u32 style = 0` — 描くときのスタイルの番号(text_span::style)
- `rect field_bounds` — 輪郭からの距離の表(text_options::distance_field のときだけ。縁取り・光彩に使う) 表の範囲(ピクセル。bounds より distance_field_spread だけ広い)
- `u32 field = shader::invalid_index` — 表の位置(glyph_atlas の texel の番号。1 点 1 バイト、行の順)
- `u32 field_size = 0` — 距離の表の大きさ(幅 | 高さ << 16。点の数)

### `ne::ui::text_line`(構造体)

```cpp
struct text_line
```

並べた行 1 つ

- `u32 first_glyph = 0` — 最初の字の番号
- `u32 glyph_count = 0` — 字の数
- `float baseline = 0.0f` — ベースラインの y(ピクセル)
- `float top = 0.0f` — 行の上端の y(ピクセル。キャレットと選択の範囲に使う)
- `float height = 0.0f` — 行の高さ
- `float width = 0.0f` — 行の幅(行末の空白を除く。ピクセル)
- `u32 first_byte = 0` — 元の文字列の範囲(折り返した行の end_byte は次の行の first_byte。'\n' は含まない)
- `u32 end_byte = 0` — 行の終わり(バイト)
- `u32 first_stop = 0` — キャレットを置ける位置(text_layout::stops())
- `u32 stop_count = 0` — キャレットを置ける所の数

### `ne::ui::text_object`(構造体)

```cpp
struct text_object
```

文の中の物(text_span::object)。場所を空けるだけで、描くのは呼ぶ側

- `rect bounds` — 埋め込んだ物の四角(ピクセル。text_layout の左上が原点)
- `u32 span = 0` — 範囲の番号(text_options::spans の番号)
- `u32 cluster = 0` — 元の文字列の中の位置(バイト。範囲の初め)

### `ne::ui::text_run`(構造体)

```cpp
struct text_run
```

行の中の、スタイルの番号と大きさが同じ字の続き(下線・取り消し線を描くのに使う。物は含まない)

- `float x0 = 0.0f` — 左端(ピクセル。字の送りの位置。行末の空白は含まない)
- `float x1 = 0.0f` — 右端
- `u32 style = 0` — スタイルの番号
- `float underline = 0.0f` — 下線の中心の y(ピクセル。先頭のフォントの値)
- `float underline_thickness = 0.0f` — 下線の太さ
- `float strikeout = 0.0f` — 取り消し線の中心の y(ピクセル)
- `float strikeout_thickness = 0.0f` — 取り消し線の太さ

### `ne::ui::text_caret_stop`(構造体)

```cpp
struct text_caret_stop
```

キャレットを置ける位置(字の塊の境目。行の終わりも含む)

- `u32 byte = 0` — 元の文字列の中の位置(バイト)
- `float x = 0.0f` — その位置の x(ピクセル。字の送りの位置)

### `ne::ui::text_layout`(クラス)

```cpp
class text_layout
```

並べた結果。draw_list::add_text() で描く。glyph_atlas を指すので、それより先に破棄する

- `std::span<const text_glyph> glyphs() const noexcept` — 字
- `std::span<const text_line> lines() const noexcept` — 行
- `std::span<const text_caret_stop> stops() const noexcept` — キャレットを置ける所
- `std::span<const text_object> objects() const noexcept` — 埋め込んだ物(画像など)
- `std::span<const text_run> runs() const noexcept` — 同じスタイルの字の続き
- `u32 line_of( u32 byte ) const noexcept` — 文字列の位置を含む行(折り返しの境目は次の行。行が無ければ 0)
- `float caret_x( u32 byte, u32 line ) const noexcept` — 文字列の位置のキャレットの x(その行の、byte 以前で一番近い境目)
- `u32 position_at( glm::vec2 point ) const noexcept` — 点(text_layout の左上が原点)に一番近い境目の文字列の位置
- `u32 position_in_line( u32 line, float x ) const noexcept` — 行の中で x に一番近い境目
- `glm::vec2 size() const noexcept` — 大きさ(幅は一番長い行、高さは行の高さ × 行数)
- `float min_content_width() const noexcept` — 折り返せる所の間の一番長い幅(CSS の min-content。この幅で折り返すと、語を途中で切らない)
- `const glyph_atlas* atlas() const noexcept` — 字の輪郭のデータの領域
- `void clear() noexcept` — 空にする

### `ne::ui::shaped_text`(クラス)

```cpp
class shaped_text final
```

シェーピングの結果(text_system::layout() の途中の段: 文字の分類・フォールバック・HarfBuzz の字の並び。折り返す前)。layout() に渡すと、文字列・フォント・大きさ・太さ・範囲のスタイルが前と同じならシェーピングを使い回し、折り返しと字の配置だけをやり直す(幅だけが変わったとき)。条件は自分で覚えて比べるので、何を渡しても古い結果は使わない。ui::document の文字の要素が 1 つずつ持つ

- `shaped_text()` — 空で作る
- `void clear() noexcept` — 次の layout() でシェーピングし直す(同じフォントの中身が替わったときなど)

### `ne::ui::text_statistics`(構造体)

```cpp
struct text_statistics
```

文字の計測値

- `u32 cached_glyphs = 0` — 輪郭のデータを作った字の数
- `u64 atlas_bytes = 0` — glyph_atlas の大きさ(バイト)
- `u32 distance_fields = 0` — 距離の表を作った字の数
- `u64 distance_field_bytes = 0` — 距離の表のバイト数
- `u64 shapings = 0` — シェーピングした回数(shaped_text を使い回した layout() は数えない)

### `ne::ui::text_system`(クラス)

```cpp
class text_system final : non_copyable
```

文字を並べる(シェーピング・フォールバック・折り返し)

- `text_system()` — 空で作る
- `void layout( text_layout& out, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — 文字列を並べて out に書く(out の領域は使い回す)。fonts は先頭から順に字を探す(フォールバック)。字の無い文字は先頭のフォントの「字なし」の字で描く。'\n' で改行する
- `text_layout layout( std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — 文字列を並べる
- `void layout( text_layout& out, shaped_text& shaping, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — shaping の条件が同じならシェーピングを使い回す(shaped_text)。結果は上の layout() と同じ
- `void layout( text_layout& out, std::string_view utf8, std::span<const font_asset> fonts, const text_options& options )` — 読み終わったアセットだけを使う(読み込み中のフォントは飛ばす)
- `const glyph_atlas& atlas() const noexcept` — 字の輪郭のデータの領域
- `text_statistics statistics() const noexcept` — 計測値

### `ne::ui::text_style`(構造体)

```cpp
struct text_style
```

文字のスタイル(draw_list::add_text)

- `color fill = color::white()` — 色
- `color shadow = color::transparent()` — 影の色(ずらして重ねる。透明なら描かない)
- `glm::vec2 shadow_offset = glm::vec2( 0.0f, 1.0f )` — 影のずれ
- `color outline = color::transparent()` — 縁取りと光彩(text_options::distance_field で並べたときだけ描く。太さ・半径はピクセル。合わせて字の大きさの 0.25 倍まで。字の本体の下に、縁取り、その外に光彩)
- `float outline_width = 0.0f` — 縁取りの太さ
- `color glow = color::transparent()` — 光彩の色
- `float glow_radius = 0.0f` — 光彩の半径
- `bool underline = false` — 下線と取り消し線(字の塗りの色。decoration が透明でなければその色)
- `bool strikeout = false` — 取り消し線
- `color decoration = color::transparent()` — 飾りの線の色(透明なら文字の色)
- `bool has_effects() const noexcept` — 影・縁取り・光彩がある

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 distance_field_resolution = 48` — 輪郭からの距離の表の作り方(縁取り・光彩)。1em あたりの点の数と、外へ持つ距離(点の数)。縁取りの太さ + 光彩の半径は、字の大きさ × distance_field_spread / distance_field_resolution まで(0.25em)
- `inline constexpr u32 distance_field_spread = shader::ui_distance_field_spread` — 距離の表の広がり(ピクセル)
- `std::vector<u8> build_distance_field( std::span<const glm::vec4> segments, glm::vec2 origin, float step, u32 width, u32 height )` — 輪郭(線分。フォントの単位、y は上が正)からの符号付き距離の表を作る(内側が負。テスト・ツール用。text_system が使う)。origin は表の左上、step は 1 点の大きさ。1 点 1 バイト: 128 が輪郭、0 / 255 が内側 / 外側へ distance_field_spread 点

<a id="ne-ui-text_field-h"></a>

## `ne/ui/text_field.h`

ui::text_field: 文字の入力フィールド(ui::document の要素の上に作るウィジェット)。

- 枠の要素(フォーカスでき、乗るとカーソルが I の形)と、その中に文字の要素と、空のときに薄く出すプレースホルダーの要素を作る。はみ出したら枠の中をスクロールする(1 行なら横、複数行なら縦。キャレットが見える位置へずらす)。
- キャレット、選択、変換中の文字列の下線は、document::paint() が木を描いた後に重ねて描く(document_component。選択は文字の上に半透明で重なる)。キャレットが見えるようにずらすのも document::update() が並べた後に行う。
- 入力: 文字(IME で確定した文字列を含む)、← → ↑ ↓ Home End(Shift で選択、Ctrl で単語・全体)、Backspace / Delete(Ctrl で単語)、Enter(複数行なら改行、1 行なら submitted())、Ctrl+A / C / X / V / Z / Y(Ctrl+Shift+Z もやり直し)。ポインタ: 押した位置へキャレット、ドラッグで選択、Shift を押しながらで選択を広げる、ダブルクリックで単語を選ぶ。
- IME: 変換中の文字列はキャレットの位置に下線付きで仮に表示し、確定したら本文に入れる。候補ウィンドウの位置は caret_rect() を window::set_text_input() に渡す。
- 見た目: 枠は .ne-text-field(空の間は .empty も付く)、文字は .ne-text-field-text、プレースホルダーは .ne-text-field-placeholder。文字の色・大きさは枠か先祖に書けば受け継ぐ。キャレットは caret-color(無ければ文字の色)、選択範囲は selection-color で変える。text_field_options の *_color・caret などに書いた色は、スタイルより強い。

```css
.form { color: #202020; selection-color: #4c8dff66; }
.form .ne-text-field-placeholder { color: #00000060; }
```

1 フレームの順: interaction::process() → process() → document::update() → document::paint()。document と interaction は text_field より長く生かす(作ると document に自分を登録し、消すと外す。入力は interaction から読む)位置はすべて UTF-8 のバイト(文字の境目)。

### `ne::ui::clipboard`(クラス)

```cpp
class clipboard
```

クリップボード(テストでは偽物を渡す。ゲームは OS のもの: app::system_clipboard)

- `virtual std::string text() = 0` — クリップボードの文字
- `virtual void set_text( std::string_view utf8 ) = 0` — クリップボードに文字を書く

### `ne::ui::text_field_options`(構造体)

```cpp
struct text_field_options
```

入力フィールドの設定

- `bool multiline = false` — 複数行
- `u32 max_length = 0` — 文字の数の上限(0 なら無し)
- `std::string placeholder` — 空のときに薄く出す文字
- `text_content text` — 大きさ・行の高さなど(wrap は multiline のときだけ使う)。既定のままの項目は先祖から受け継ぐ。色は text_color に書く(text.style.fill は、スタイルにも先祖にも色が無いときだけ使う)
- `std::optional<color> text_color` — 文字の色(無ければスタイルの color)
- `std::optional<color> placeholder_color` — プレースホルダーの色(無ければスタイルの .ne-text-field-placeholder)
- `std::optional<color> caret` — キャレットの色(無ければスタイルの caret-color、それも無ければ文字の色)
- `std::optional<color> selection` — 選択範囲の色(無ければスタイルの selection-color、それも無ければ半透明の紫)
- `std::optional<color> composition` — 変換中の文字列の下線の色(無ければ文字の色を少し薄くしたもの)
- `float caret_width = 1.5f` — キャレットの太さ(論理ピクセル)
- `float blink_interval = 0.53f` — キャレットの点滅の間隔(秒。0 なら点滅しない)
- `clipboard* board = nullptr` — コピー・貼り付け(nullptr ならしない。text_field より長く生かす)

### `ne::ui::text_field`(クラス)

```cpp
class text_field final : public document_component, non_copyable
```

文字の入力フィールド(document の要素の上に作るウィジェット)

- `text_field( document& doc, interaction& input, node parent, const text_field_options& options = {}, const layout_style& box_style = {}, const visual_style& look = {} )` — box / look は枠の要素のスタイル(大きさ・余白・背景など)。focusable などは text_field が足す
- `node box() const noexcept` — 全体の要素
- `node text_node() const noexcept` — 文字の要素
- `const std::string& text() const noexcept` — 入力した文字
- `bool enabled() const noexcept` — 止めていない
- `void set_enabled( bool on )` — 使えるかを変える(止めている間は打てない。変換中の文字列は本文に確定する)
- `void set_text( std::string_view content )` — 文字を替える(キャレットは終わりへ。元に戻す履歴は消す)
- `void set_placeholder( std::string_view placeholder )` — 空のときに薄く出す文字を替える(UI の言語を変えたとき)
- `u32 caret() const noexcept` — キャレットの位置(バイト)
- `u32 anchor() const noexcept` — 選択の、キャレットと反対の端(バイト)
- `bool has_selection() const noexcept` — 選択している
- `std::string_view selected_text() const noexcept` — 選択している文字
- `void select( u32 anchor_index, u32 caret_index )` — 選択を決める
- `void select_all()` — 全部を選ぶ
- `bool focused() const noexcept` — フォーカスがある
- `bool composing() const noexcept` — IME で変換中
- `bool committed_composition() const noexcept override` — このフレームに、変換中のままフォーカスが外れたので、変換中の文字列を本文に確定した。IME にはまだ変換中の文字列が残っているので、呼ぶ側は window::cancel_composition() で消す(消さないと、次にフォーカスを得たフィールドに同じ文字列が入る。document_component として document にも答える)
- `bool changed() const noexcept` — このフレームで文字が変わった
- `bool submitted() const noexcept` — このフレームで Enter を押した(1 行のとき)
- `void process()` — 入力を処理する(interaction::process() の後、document::update() の前。入力と経過時間は interaction から読む)
- `rect caret_rect() const noexcept` — キャレットの四角(物理ピクセル。document::update() の後)。IME の候補ウィンドウの位置に使う
- `std::optional<rect> text_input_area() const noexcept override` — document_component: フォーカスがある間はキャレットの四角(IME の候補ウィンドウの位置)

<a id="ne-ui-title_bar-h"></a>

## `ne/ui/title_bar.h`

ui::title_bar: 自分で描くタイトルバー(platform::window_desc::custom_title_bar)の UI。

```cpp
bar.begin_frame( input, dt );
switch( bar.action() ) { case title_bar_action::minimize: window.minimize(); break; ... }
bar.end_frame( viewport, scale, { .maximized = window.maximized(), .active = window.active() } );
window.set_title_bar_layout( bar.layout() );
bar.paint( draw_list );   // ほかの UI の後(一番手前)に描く
```

- 帯は画面の上端に、題名、アプリがウィジェットを置ける場所(content()。タブやメニュー)、最小化・最大化(最大化中は元に戻す)・閉じるのボタンを横に並べる。content() の直接の子はそれぞれ「UI として押せる所」として layout() に入る。それ以外の空いた所は Windows のタイトルバー(ドラッグ、ダブルクリックで最大化、右クリックのメニュー)になる。
- 中身は自分用の ui::document と ui::interaction(ゲームの UI とは別の木)。見た目は組み込みのスタイルシート(style() で規則を足せる)。クラス: title-bar(.inactive / .maximized)、title-bar-text、title-bar-content、title-bar-button、title-bar-minimize、title-bar-maximize、title-bar-close。ボタンのマークは帯の文字の色(color)で描く。
- platform::window を直接は持たない(つなぐのはアプリ。Linux でもテストできるように)。

スレッド: ゲームスレッドで使う。

### `ne::ui::title_bar_options`(構造体)

```cpp
struct title_bar_options
```

タイトルバーの設定

- `float height = 32.0f` — 帯の高さ(論理ピクセル)
- `std::string_view title` — 題
- `interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false }` — 入力の設定

### `ne::ui::title_bar_action`(列挙)

```cpp
enum class title_bar_action : u8
```

このフレームに押されたボタン

- `none` — なし
- `minimize` — 最小化
- `toggle_maximize` — 最大化と元に戻すの切り替え
- `close` — 閉じる

### `ne::ui::title_bar_state`(構造体)

```cpp
struct title_bar_state
```

ウィンドウの状態(最大化・アクティブ)

- `bool maximized = false` — 最大化している(最大化のボタンを「元に戻す」のマークにする)
- `bool active = true` — ウィンドウがアクティブ(false なら .inactive にして薄くする)

### `ne::ui::title_bar`(クラス)

```cpp
class title_bar final : non_copyable
```

自分で描くタイトルバーの UI

- `explicit title_bar( text_system& text, const title_bar_options& options = {} )` — text_system と設定を受け取って作る
- `void set_fonts( const font_library& fonts )` — 題の文字に使うフォントの系統(font_library)を決める
- `style_sheet& style() noexcept` — アプリのレイヤーのスタイルシート(組み込みの見た目の後に重なる。同じ詳しさならこちらが勝つ)。規則を足したら style_changed() を呼ぶ
- `void style_changed() noexcept` — スタイルを変えたことを知らせる
- `void set_title( std::string_view title )` — 題を変える
- `document& doc() noexcept` — アプリがウィジェットを置く場所(題名の右からボタンの左まで)。直接の子の四角を「UI として押せる所」にする
- `const ui::interaction& input() const noexcept` — 入力
- `ui::interaction& input() noexcept` — content() に置くウィジェット(ui::menu_bar など)に渡す
- `node content() const noexcept` — 題の横に足す中身の要素
- `node bar() const noexcept` — バーの要素
- `void begin_frame( const platform::input_state& pointer, float delta_time )` — 1 フレームを始める(入力を読む)
- `title_bar_action action() const noexcept` — このフレームに押されたボタン(begin_frame() の後に読む)
- `void end_frame( glm::vec2 viewport, float scale, const title_bar_state& state )` — 並べる
- `void paint( draw_list& list ) const` — 描く
- `const platform::title_bar_layout& layout() const noexcept` — 当たり判定の領域(end_frame() の後。window::set_title_bar_layout() に渡す)
- `float height() const noexcept` — 帯の高さ(物理ピクセル。end_frame() の後)。ほかの UI はこの下に置く
- `bool wants_pointer() const noexcept` — ポインタを使っている
- `bool capturing() const noexcept` — ドラッグなどでポインタを取っている
- `platform::cursor_shape cursor() const noexcept` — 乗っている所に合うカーソルの形
- `bool animating() const noexcept` — アニメーション中

<a id="ne-ui-confirm_dialog-h"></a>

## `ne/ui/confirm_dialog.h`

確かめる窓: 題・文・ボタンを画面の真ん中に出し、どれかを押すまでほかの UI を操作させない(モーダル)。

```cpp
ui::confirm_dialog confirm( doc, input );   // app::ui_screen なら screen->doc()、screen->input()
confirm.open( { .title = "設定を既定に戻しますか?", .message = "変えた設定は消えます。", .buttons = { "戻す", "やめる" }, .accept = 0, .cancel = 1 } );
confirm.process();                          // 毎フレーム、interaction::process() の後、document::update() の前に
if( confirm.chosen() == 0u ) { … }          // 押したボタンの番号(押したフレームだけ。押すと閉じる)
```

- 開くと accept のボタンを選んだ状態にする(focus で変えられる。取り返しのつかない操作なら、やめる側を選んでおくとよい)。← → と Tab・十字キーで移り、Enter・Space・A で押す。Esc・B は cancel のボタンを押したことになる
- 開いている間は、後ろを暗い幕が覆ってポインタを受け止め、フォーカスは窓の中だけを動く(interaction::set_focus_scope())。閉じると、開く前に選んでいた要素に戻る
- 重なり: ルートの子の中でツールチップの次に手前(z-index)。開いている窓の上に、別の confirm_dialog を開ける
- 見た目は組み込みのスタイルシート(.ne-dialog-back.open > .ne-dialog > .ne-dialog-title、.ne-dialog-message、.ne-dialog-error.shown、.ne-dialog-buttons > .ne-dialog-button(accept は .primary)> .ne-dialog-button-label)。アプリのスタイルシートで上書きできる
- document と interaction はこれより長く生きること

### `ne::ui::confirm_dialog_desc`(構造体)

```cpp
struct confirm_dialog_desc
```

窓の中身

- `std::string title` — 題(空なら出さない)
- `std::string message` — 文(改行できる。空なら出さない)
- `std::vector<std::string> buttons` — ボタン(書いた順に左から並べる)
- `u32 accept = 0` — 目立たせるボタン
- `u32 cancel = 0` — Esc・B で押すボタン
- `std::optional<u32> focus` — 開いたときに選んでおくボタン(無ければ accept)

### `ne::ui::confirm_dialog`(クラス)

```cpp
class confirm_dialog final : non_copyable
```

確かめる窓 1 つ

- `confirm_dialog( document& doc, interaction& input )` — document・入力を受け取って作る(閉じている)
- `void open( const confirm_dialog_desc& desc )` — 開く(開いていれば中身を替える)
- `void close()` — 何も選ばずに閉じる
- `bool is_open() const noexcept` — 開いている
- `void set_error( std::string_view message )` — 文の下に赤く出す(空なら消す)。押された後に開き直して、できなかった理由を出すときなど
- `void process()` — 入力を読む(毎フレーム)
- `std::optional<u32> chosen() const noexcept` — 押したボタンの番号(そのフレームだけ)
- `node box() const noexcept` — 後ろを覆う幕(窓はその子)
- `node button( u32 index ) const noexcept` — ボタンの要素

<a id="ne-ui-tooltip-h"></a>

## `ne/ui/tooltip.h`

ツールチップ: 要素の説明の文字を、ポインタを乗せてしばらくすると近くに出す。

```cpp
doc.set_tooltip( button, "新しい地形を作る" );   // .nui なら <box id="new" tooltip="@hud.new_terrain_hint"/>
ui::tooltip tip( doc, input );                    // document に 1 つ(app::ui_screen は自分で持つ)
tip.process();                                    // 毎フレーム、interaction::process() の後、document::update() の前に
```

- 出すのは、乗っている要素から見て一番近い先祖(自分を含む)のもの。キーボード・ゲームパッドで選んだ要素のものも出す(最後に動かした方)。止めた要素(:disabled)のものも出す(押せない理由を書ける)
- 出している間に隣の要素へ移ったら待たずに替える。ボタンを押すか決定したら隠し、ほかの要素へ移るまで出さない
- 場所: ポインタの下(選んだ要素ならその下)。画面の下に入らなければ上に出し、左右は画面の中に収める
- 重なり: ルートの子の中で一番手前(z-index)
- 見た目は組み込みのスタイルシート(.ne-tooltip > .ne-tooltip-text。幅は max-width で折り返す)。アプリのスタイルシートで上書きできる
- document と interaction はこれより長く生きること

### `ne::ui::tooltip_options`(構造体)

```cpp
struct tooltip_options
```

ツールチップの設定

- `float delay = 0.5f` — 乗ってから出すまで(秒)
- `float linger = 0.2f` — 隠れてからこの間に次の要素へ移ったら、待たずに出す(秒。ボタンの間の隙間を通るとき)

### `ne::ui::tooltip`(クラス)

```cpp
class tooltip final : public document_component, non_copyable
```

document の要素のツールチップを出す

- `tooltip( document& doc, interaction& input, const tooltip_options& options = {} )` — document・入力を受け取って作る
- `void process()` — 出す・隠すを決める(毎フレーム)
- `bool shown() const noexcept` — 出している
- `node box() const noexcept` — 出しているツールチップの要素(出していなければ空)
- `node target() const noexcept` — 説明している(待っている)要素
- `bool after_layout() override` — 並べた大きさから場所を決める(document が呼ぶ)

<a id="ne-ui-ui_root-h"></a>

## `ne/ui/ui_root.h`

ui::ui_root: 1 つのウィンドウの画面の UI をまとめる調停役。ポインタ・キーボードをどの UI に渡すか、ポップアップ(右クリックのメニュー、メニューバーのメニュー)を出す一番手前のレイヤー、カーソルの形、IME の位置を一か所で決める。

```cpp
ui::ui_root root( text );
const ui::ui_layer game = root.add_layer( inventory_doc, inventory_ui, { .order = 0, .default_focus = true } );
const ui::ui_layer debug = root.add_layer( gui.doc(), gui.input(), { .order = 10 } );
// 毎フレーム
root.begin_frame( raw_input, gamepads, dt );           // 振り分けを決め、ポップアップの外を押したら閉じる
inventory_ui.process( root.input( game ), root.gamepads( game ), dt );
...
if( root.keyboard_free() ) { ゲームの操作のキー }
root.end_frame( viewport, scale );                     // ポップアップのレイヤーを並べる
... 各 UI の paint() の後に root.paint( list );       // ポップアップは一番手前
```

振り分けの規則:

- ポインタ: 押したままの UI(interaction::capturing())があれば離すまでその UI。ポップアップが開いていればポップアップのレイヤー(後ろの UI には乗らない・ホイールも効かない)。それ以外はカーソルの下に要素がある一番手前の UI(直前のレイアウトで当たり判定。document のルートは「何も無い」とみなす。独自の判定は ui_layer_options::hit)。どれでもなければどの UI にも渡さない。
- ポップアップの外を押したら、閉じて、その押した操作はその下の UI に普通に届く(ui_popup::popup_blocks_outside() なら閉じるだけ)。
- キーボード・ゲームパッド: ポップアップが開いていればポップアップのレイヤー、capture_keyboard() した UI があればその UI、それ以外は最後に押した UI(何も無い所を押したら default_focus の UI)。ほかの UI にはキーを渡さない。ほかの UI を押すと capture_keyboard() は外れる。
- キーボード・ゲームパッドの入力の無い UI にも、キーの状態(keys_down)は渡さない。

スレッド: ゲームスレッドで使う。

### `ne::ui::ui_layer_options`(構造体)

```cpp
struct ui_layer_options
```

レイヤーの設定(重なりの順・既定のフォーカス・独自の当たり判定)

- `int order = 0` — 重なりの順(大きいほど手前。同じなら後に登録した方が手前)
- `std::function<bool( glm::vec2 )> hit` — 独自の当たり判定(物理ピクセル。直前のレイアウト)。無ければ document の当たり判定(ルートでない要素かスクロールバー)
- `bool takes_focus = true` — 押したらキーボードの所有者になる(false: タイトルバーのように押してもフォーカスを奪わない)
- `bool default_focus = false` — まだ何も押していない・何も無い所を押したときのキーボードの所有者

### `ne::ui::popup_axis`(構造体)

```cpp
struct popup_axis
```

ポップアップを 1 つの軸で置く(物理ピクセル): wanted に置き、[view_min, view_max] から margin の内側に入らず、反対向きの flipped なら入るならそちら(flipped = true)。それでも出るなら中へずらす(context_menu・エディタのポップアップが使う)

- `float position = 0.0f` — 置く位置
- `bool flipped = false` — 反対側に置いた

### `ne::ui::ui_popup`(クラス)

```cpp
class ui_popup
```

ポップアップのレイヤーに出すウィジェット(context_menu など)が実装する。ui_root::add_popup() で登録する(並べた結果で置き直すなら、ポップアップのレイヤーの document に document_component として登録する)

- `virtual bool popup_open() const noexcept = 0` — ポップアップが開いている
- `virtual void popup_dismiss() = 0` — 外を押されたので閉じる
- `virtual bool popup_blocks_outside() const noexcept` — 外を押した操作を、下のレイヤーに届けない
- `virtual bool popup_animating() const noexcept` — アニメーション中

### `ne::ui::ui_root`(クラス)

```cpp
class ui_root final : non_copyable
```

1 つのウィンドウの画面の UI をまとめる(入力の振り分け・ポップアップのレイヤー・カーソル・IME)

- `explicit ui_root( text_system& text )` — text_system を受け取って作る
- `void set_fonts( const font_library& fonts )` — ポップアップのレイヤーの字(font_library.h)
- `ui_layer add_layer( document& doc, interaction& interactor, ui_layer_options options = {} )` — UI を登録する(document と interaction は呼ぶ側が持つ。外すまで生かしておく)
- `void remove_layer( ui_layer layer )` — レイヤーを外す
- `document& document_of( ui_layer layer ) noexcept` — レイヤーの document
- `interaction& interaction_of( ui_layer layer ) noexcept` — レイヤーの入力
- `void begin_frame( const platform::input_state& raw, std::span<const platform::gamepad_state> pads, float dt )` — 1 フレームを始める(入力をレイヤーに振り分ける)
- `const platform::input_state& input( ui_layer layer ) const noexcept` — その UI に渡す入力(ポインタ・キーボードを持たなければ外したもの)。begin_frame() から次の begin_frame() まで有効
- `std::span<const platform::gamepad_state> gamepads( ui_layer layer ) const noexcept` — レイヤーに渡すゲームパッドの状態
- `const platform::input_state& raw_input() const noexcept` — 振り分ける前の入力(Alt などの全体のキーを見るとき)
- `float delta_time() const noexcept` — 前のフレームからの時間(秒)
- `void handle_key( std::size_t index ) noexcept` — キー(raw_input().text_events の番号。キーボードの所有者の input() でも同じ番号)を処理済みにする。振り分ける前の入力を読むウィジェット(メニューバーの Alt+文字など)は処理済みのキーを読まない。次の begin_frame() で消える
- `bool key_handled( std::size_t index ) const noexcept` — キーを処理済みにした
- `void end_frame( glm::vec2 viewport, float scale )` — ポップアップのレイヤーを並べる
- `void paint( draw_list& list ) const` — ポップアップのレイヤーを描く(一番手前)
- `ui_layer pointer_owner() const noexcept` — ポインタを渡したレイヤー(振り分けの結果)
- `ui_layer keyboard_owner() const noexcept` — キーボードを持つレイヤー
- `bool has_keyboard( ui_layer layer ) const noexcept` — レイヤーがキーボードを持つ
- `bool pointer_free() const noexcept` — どの UI もポインタを使っていない(ゲームが使ってよい)
- `bool keyboard_free() const noexcept` — どの UI もキーを使っていない(ゲームの操作のキーを使ってよい): ポップアップが開いていない、キーボードを取った UI が無い、キーボードの所有者の UI が文字の入力フィールドにフォーカスを持っていない
- `platform::cursor_shape cursor() const noexcept` — ポインタを渡した UI のカーソルの形
- `bool animating() const noexcept` — アニメーション中
- `void capture_keyboard( ui_layer layer ) noexcept` — キーボードを取る(メニューバーをキーで選んだ状態など)。ほかの UI を押すと外れる
- `void release_keyboard( ui_layer layer ) noexcept` — レイヤーのキーボードを放す
- `bool keyboard_captured( ui_layer layer ) const noexcept` — レイヤーがキーボードを取っている
- `void report_text_input( ui_layer layer, const rect& caret )` — IME: 文字の入力フィールドにフォーカスがある UI が、このフレームのキャレットの四角(物理ピクセル)を知らせる。text_input() はキーボードの所有者のもの(無ければ空。window::set_text_input() に渡す)
- `std::optional<rect> text_input() const noexcept` — 文字の入力の範囲(IME の位置。無ければ nullopt)
- `void add_style_sheet( const style_sheet& sheet )` — --- ポップアップのレイヤー(一番手前の document。ルートは当たり判定なし) ---アプリのスタイルシートをポップアップのレイヤーにも重ねる(メニューの見た目をアプリのテーマに合わせる。ウィジェットの既定の後)
- `void remove_style_sheet( const style_sheet& sheet )` — ポップアップのレイヤーからスタイルシートを外す
- `document& popup_document() noexcept` — ポップアップのレイヤーの document
- `interaction& popup_interaction() noexcept` — ポップアップのレイヤーの入力
- `ui_layer popup_layer() const noexcept` — ポップアップのレイヤーの番号
- `void add_popup( ui_popup& popup )` — ポップアップを登録する
- `void remove_popup( ui_popup& popup ) noexcept` — ポップアップを外す
- `bool popup_open() const noexcept` — どれかのポップアップが開いている
- `void close_popups()` — 開いているポップアップをすべて閉じる(外を押したのと同じ)

### 関数・定数・型の別名・マクロ

- `using ui_layer = u32` — UI のレイヤーの番号
- `inline constexpr ui_layer no_layer = ~0u` — レイヤーが無いことを表す番号
- `popup_axis fit_popup_axis( float wanted, float flipped, float length, float view_min, float view_max, float margin ) noexcept` — ポップアップを 1 つの軸で画面に収まるように置く

<a id="ne-ui-virtual_grid-h"></a>

## `ne/ui/virtual_grid.h`

ui::virtual_grid: 長い一覧の仮想化。スクロールする要素(overflow::scroll)の中に同じ大きさのセルを並べ、見えている行(と前後の数行)のセルの要素だけを作る。スクロールして範囲の外へ出たセルは消さずに、新しく見えた番号へ使い回す。

```cpp
ui::virtual_grid grid( doc, scroll, { .item_size = { 70, 88 }, .gap = { 8, 8 }, .padding = edges::all( 8 ) },
                       []( document& d, node slot ) { /* セルの中身を作る(初めて作るとき) */ },
                       [ & ]( document& d, node slot, u32 index ) { /* 中身を index 番の項目にする */ } );
grid.set_count( items.size() );
// 毎フレーム: interaction::process() → grid.update( ui.focus() ) → document::update()
```

- 列の数はコンテナの幅(直前の document::update() の結果)から決める。1 列にすれば普通の一覧。
- 全体の高さは中身の要素(content())の高さにするので、スクロールの範囲とスクロールバーはふつうの要素と同じ。
- セルは content() の子で、position::absolute で行と列の位置に置く(大きさは item_size で固定)。
- bind はセルの番号が変わったときと、refresh() / refresh_all() で頼まれたときだけ呼ぶ。項目のデータの所有者はアプリ。並べ替え・絞り込みでデータが変わったら refresh_all() を呼ぶ。
- フォーカスのあるセル(update() に渡した要素か、その先祖)は、範囲の外へ出ても使い回さない(キーボード・ゲームパッドで選んでいる項目が、別の項目に替わらないように)。
- 見える範囲は直前のレイアウトとスクロールの量で決める(ほかの当たり判定と同じく1フレーム前の結果)。

- 要素の使い回しは ui::virtual_slots(virtual_list と同じ)。ここは列の数とセルの位置だけ。

対象外: 項目ごとに大きさの違う一覧。

### `ne::ui::virtual_grid_options`(構造体)

```cpp
struct virtual_grid_options
```

virtual_grid の設定(升目の大きさ・間隔)

- `glm::vec2 item_size = glm::vec2( 64.0f )` — セルの大きさ(論理ピクセル)
- `glm::vec2 gap = glm::vec2( 0.0f )` — セルの間隔(x: 列の間、y: 行の間。論理ピクセル)
- `edges padding` — 中身の要素の内側の余白
- `u32 overscan_rows = 2` — 見えている行の前後に余分に作る行の数
- `std::string_view item_classes` — セルの要素に付けるクラス
- `bool focusable_items = true` — セルをフォーカスできる要素にする

### `ne::ui::virtual_grid_statistics`(構造体)

```cpp
struct virtual_grid_statistics
```

virtual_grid の計測値

- `u32 slots = 0` — 作ったセルの要素の数(使っていないものも含む)
- `u32 visible = 0` — 項目を割り当てたセルの数
- `u32 binds = 0` — 直前の update() で bind を呼んだ回数
- `u32 first = 0` — 割り当てた項目の範囲の始まり(番号)
- `u32 end = 0` — 作っている項目の終わり

### `ne::ui::virtual_grid`(クラス)

```cpp
class virtual_grid final : non_copyable
```

同じ大きさの升目を並べる長い一覧の仮想化(見えている分だけ要素を作る)

- `using create_function = virtual_slots::create_function` — セルの要素を作る関数(引数は document とセル)
- `using bind_function = virtual_slots::bind_function` — セルの要素に中身を入れる関数(引数は document・セル・項目の番号)
- `virtual_grid( document& doc, node scroll, const virtual_grid_options& options, create_function create, bind_function bind )` — scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素を作る
- `void set_count( u32 item_count )` — 項目の数を変える
- `u32 count() const noexcept` — 項目の数
- `void refresh( u32 index )` — その番号のセルがあれば、次の update() で bind し直す
- `void refresh_all()` — 割り当てたすべてのセルを bind し直す(並べ替え・絞り込みのあと)
- `void update( node focus = {} )` — 見える範囲を決めてセルを割り当て、置き直す(document::update() の前)。focus はフォーカスのある要素
- `u32 index_of( node n ) const noexcept` — 要素(セルか、その中の要素)の項目の番号。セルでなければ no_item
- `node node_of( u32 index ) const noexcept` — 番号の項目のセル(割り当てていなければ空)
- `void scroll_to( u32 index )` — 番号の項目が見えるようにスクロールする(行が上か下にはみ出していれば、その端に合わせる)
- `u32 columns() const noexcept` — 列の数
- `node content() const noexcept` — 中身の要素
- `const virtual_grid_statistics& statistics() const noexcept` — 計測値

<a id="ne-ui-virtual_list-h"></a>

## `ne/ui/virtual_list.h`

ui::virtual_list: 項目ごとに高さの違う長い一覧(チャット・ログ)の仮想化。スクロールする要素(overflow::scroll)の中に 1 列に並べ、見えている範囲(と上下の overscan)の項目の要素だけを作る。範囲の外へ出た要素は、新しく見えた項目に使い回す。

```cpp
ui::virtual_list list( doc, scroll, { .estimated_height = 40, .gap = 6, .stick_to_bottom = true },
                       create, bind, &ui );
list.append( 1 );
// 毎フレーム: interaction::process() → list.update( ui.focus() ) → document::update()
//   (document::update() が並べた後に高さを測り、置き直したら同じ update() の中でもう一度並べる。document_component)
```

- 高さ: まだ並べていない項目は estimated_height、一度並べた項目は測った高さ(after_layout() で読む)。高さの和と「何ピクセル目が何番か」は Fenwick 木(double)で求める(どちらも O(log n))。
- 測る: document::update() が並べた後に見えている項目の高さを読み、変わった分だけ後ろの項目を置き直す。置き直したら最後に渡された focus で update() をやり直し、document が同じ update() の中で並べ直す(並べ直すのは置き直した項目だけ)。見込みと違った項目が重なったり隙間ができたりしたまま描かれない。document は virtual_list より長く生かす。
- 見ている所を保つ: 見えている一番上の項目より前の高さが変わったら(見込みが測った高さに替わった、remove_front など)、その分だけスクロールの量をずらす。ずらすのは次の update()(中身の高さを並べた後。スクロールの範囲が新しくなってから)。interaction を渡せば interaction::shift_scroll() でずらす(ホイールの滑らかなスクロールを止めない)。
- stick_to_bottom: 一番下を見ている間に項目が増えたり高さが変わったりしたら、一番下へスクロールする。
- 幅が変わったら(折り返しが変わる)、測った高さを見込みとして扱い、見えている項目から測り直す。
- bind は項目の番号が変わったときと、refresh() / refresh_all() で頼まれたときだけ。中身が変わって高さが変わっても、次の after_layout() で測り直す。
- フォーカスのある項目(update() に渡した要素か、その先祖)は、範囲の外へ出ても使い回さない。
- 要素の使い回しは ui::virtual_slots(virtual_grid と同じ)。ここは高さの和・測る・見ている所を保つ所。

### `ne::ui::virtual_list_options`(構造体)

```cpp
struct virtual_list_options
```

virtual_list の設定(見積もりの高さ・作る関数など)

- `float estimated_height = 32.0f` — 並べる前の項目の高さの見込み(論理ピクセル)
- `float gap = 0.0f` — 項目の間隔(論理ピクセル)
- `edges padding` — 中身の要素の内側の余白
- `float overscan = 160.0f` — 見えている範囲の上下に余分に作る長さ(論理ピクセル)
- `std::string_view item_classes` — 項目の要素に付けるクラス
- `bool focusable_items = false` — 項目にフォーカスできる
- `bool stick_to_bottom = false` — 一番下を見ている間に項目が増えたら、一番下へスクロールする

### `ne::ui::virtual_list_statistics`(構造体)

```cpp
struct virtual_list_statistics
```

virtual_list の計測値

- `u32 slots = 0` — 作った項目の要素の数(使っていないものも含む)
- `u32 visible = 0` — 項目を割り当てた要素の数
- `u32 binds = 0` — このフレーム(update() から)に bind を呼んだ回数
- `u32 measured = 0` — このフレーム(update() から)に高さが変わった項目の数
- `u32 first = 0` — 割り当てた項目の範囲の始まり(番号)
- `u32 end = 0` — 作っている項目の終わり
- `double height = 0.0` — 中身の高さ(論理ピクセル)

### `ne::ui::virtual_list`(クラス)

```cpp
class virtual_list final : public document_component, non_copyable
```

項目ごとに高さの違う長い一覧の仮想化(見えている分だけ要素を作る)

- `using create_function = virtual_slots::create_function` — 項目の要素を作る関数
- `using bind_function = virtual_slots::bind_function` — 項目の要素に中身を入れる関数
- `virtual_list( document& doc, node scroll, const virtual_list_options& options, create_function create, bind_function bind, interaction* input = nullptr )` — scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素を作る。ui はスクロールをずらすのに使う(無くてもよい)
- `void set_count( u32 item_count )` — 数を合わせる(増えた分は後ろに足す、減った分は後ろから捨てる)
- `void append( u32 item_count = 1 )` — 項目を後ろに足す
- `void remove_front( u32 item_count )` — 前から count 個を捨てる(番号が count だけ前へずれる。上限のあるログ。見ている所は保つ)
- `u32 count() const noexcept` — 項目の数
- `void refresh( u32 index )` — その番号の要素があれば、次の update() で bind し直す(高さは after_layout() で測り直す)
- `void refresh_all()` — すべての項目の中身を入れ直す
- `void update( node focus = {} )` — 見える範囲を決めて要素を割り当て、置き直す(document::update() の前)。focus はフォーカスのある要素(覚えておき、並べ直すときにも使う)
- `u32 index_of( node n ) const noexcept` — 要素(項目か、その中の要素)の番号。無ければ no_item
- `node node_of( u32 index ) const noexcept` — 項目の要素(作っていなければ無効)

#### `scroll_align`(列挙)

```cpp
enum class scroll_align : u8
```

スクロールで項目を置く所(上・中央・下・近い方)

- `nearest` — はみ出していれば、近い方の端に合わせる
- `start` — 上端に合わせる
- `end` — 下端に合わせる

- `void scroll_to( u32 index, scroll_align where = scroll_align::nearest )` — 番号の項目が見えるようにスクロールする(見込みの高さの項目なら、測った後にずれることがある)
- `void scroll_to_bottom()` — 一番下までスクロールする
- `bool at_bottom() const noexcept` — 一番下を見ている(直前のレイアウトで)
- `double offset_of( u32 index ) const noexcept` — 項目の上端(中身の要素の内側の上端から。論理ピクセル)
- `double height_of( u32 index ) const noexcept` — 項目の高さ(見込みか、測ったもの。論理ピクセル)
- `node content() const noexcept` — 中身の要素
- `const virtual_list_statistics& statistics() const noexcept` — 計測値

<a id="ne-ui-virtual_slots-h"></a>

## `ne/ui/virtual_slots.h`

ui::virtual_slots: 仮想化した一覧の要素の表(ui::virtual_list と ui::virtual_grid が持つ)。スクロールする要素の最後の子に「中身の要素」を作り、その子として項目の要素を作って使い回す。

- assign( first, end, focus ): 範囲 [first, end) の外の要素を手放し(display: none にして取っておく。フォーカスのある要素は残す)、範囲の中で要素の無い番号に、手放した要素か新しく作った要素を割り当てる。
- bind( place ): 割り当てた要素を place( slot& ) で置き、番号が変わったか refresh() で頼まれた要素だけ bind を呼ぶ。
- 並べ方(1 次元の高さの違う行か、2 次元の同じ大きさのセルか)は所有者が決める。ここは見える範囲の上端と使い回しだけ。

### `ne::ui::virtual_slots`(クラス)

```cpp
class virtual_slots final : non_copyable
```

仮想化した一覧の要素の表(virtual_list と virtual_grid が持つ)

- `using create_function = std::function<void( document&, node item )>` — 項目の要素を作る関数
- `using bind_function = std::function<void( document&, node item, u32 index )>` — 項目の要素に中身を入れる関数

#### `slot`(構造体)

```cpp
struct slot
```

要素 1 つの割り当て

- `node n` — 要素
- `u32 index = no_item` — 割り当てた項目の番号
- `bool dirty = false` — 中身が古い(次の bind() で bind を呼ぶ)
- `bool reassigned = false` — 別の項目に割り当てた(トランジションしない)
- `glm::dvec2 position = glm::dvec2( -1.0 )` — 置いた位置(論理ピクセル。所有者が変わったときだけ書き換える)

#### `view_span`(構造体)

```cpp
struct view_span
```

見えている範囲(中身の要素の内側の上端から。論理ピクセル。直前のレイアウトとスクロールの量から)

- `float top = 0.0f` — 上端の位置
- `float height = 0.0f` — 高さ

- `virtual_slots( document& doc, node scroll, edges padding, std::string_view item_classes, bool focusable_items, create_function create, bind_function binder )` — scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素(幅いっぱい)を作る
- `~virtual_slots()` — 中身の要素を消して壊す(項目の要素も消える)
- `node content() const noexcept` — 中身の要素
- `view_span view( float scale ) const noexcept` — 見えている範囲
- `void set_content_height( float height )` — 中身の要素の高さ(論理ピクセル。padding は足す。変わったときだけ書き換える)
- `void assign( u32 first, u32 end, node focus, const layout_style& item_layout )` — 範囲 [first, end) に要素を割り当てる(focus を含む要素は範囲の外でも残す)。新しく作る要素のスタイルは item_layout

#### `bind_counts`(構造体)

```cpp
struct bind_counts
```

割り当てた要素を place( slot& ) で置き、dirty なら bind を呼ぶ

- `u32 visible = 0` — 項目を割り当てた要素の数
- `u32 binds = 0` — bind を呼んだ回数

- `template <class Place> bind_counts bind( Place&& place )` — 見えている範囲に要素を割り当てる
- `void release( slot& s )` — 要素を手放す(display: none にして取っておく)
- `void release_from( u32 count )` — 番号が count 以上の要素を手放す
- `void refresh( u32 index )` — その番号の要素があれば、次の bind() で bind し直す
- `void refresh_all()` — すべての要素の中身を入れ直す
- `void invalidate_positions()` — 次の bind() ですべての要素を置き直す(並べ方が変わったとき)
- `u32 index_of( node n ) const noexcept` — 要素(項目か、その中の要素)の番号。無ければ no_item
- `node node_of( u32 index ) const noexcept` — 項目の要素(割り当てていなければ無効)
- `std::span<slot> slots() noexcept` — 要素の割り当て
- `std::span<const slot> slots() const noexcept` — 要素の割り当て

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 no_item = std::numeric_limits<u32>::max()` — 項目が無いことを表す番号
- `template <class Place> virtual_slots::bind_counts virtual_slots::bind( Place&& place )` — 見えている範囲に要素を割り当てる(定義)

<a id="ne-ui-widgets-h"></a>

## `ne/ui/widgets.h`

小さな入力のウィジェット(ドキュメント UI。エディタのインスペクタ・ゲームの設定画面)。

```cpp
ui::checkbox flag( doc, input, parent, "影を落とす" );
ui::number_field speed( doc, input, parent, { .min = 0, .max = 100, .step = 0.1, .decimals = 2, .board = &clipboard } );
ui::dropdown mode( doc, input, root, parent, { "オフ", "オン" } );
ui::radio_group quality( doc, input, parent, { "低い", "ふつう", "高い" } );
ui::tabs pages( doc, input, parent, { "画面", "音" } );   // 中身は pages.page( 0 ) の子に作る
ui::slider volume( doc, input, parent, { .min = 0, .max = 100, .step = 5 } );
ui::progress_bar loading( doc, parent );   // 見せるだけ(process() は無い): loading.set_value( 0.4f );
// 毎フレーム、interaction::process() の後、document::update() の前に(入力は作るときに渡した interaction から読む)
flag.process();    if( flag.changed() ) …flag.checked()…
speed.process();   if( speed.changed() ) …speed.value()…
mode.process();    if( mode.changed() ) …mode.selected()…
quality.process(); if( quality.changed() ) …quality.selected()…
pages.process();   if( pages.changed() ) …pages.selected()…   // ページの出し入れは tabs がする
volume.process();  if( volume.changed() ) …volume.value()…
```

- 見た目は組み込みのスタイルシート(ウィジェットのレイヤー)。アプリのスタイルシートで上書きできる(クラスは各ウィジェットの説明)
- changed() は人が変えたフレームだけ。set_…() で書いても changed() にならない(値をコピー直すのに使う)
- set_enabled( false ) で止める(:disabled。薄く描き、カーソルを変えず、入力を受けない。process() は呼んだままでよい)
- 確かめる窓は ne/ui/confirm_dialog.h、要素の説明は ne/ui/tooltip.h
- document と interaction はこれより長く生きること(ウィジェットを消すと作った要素も消える)。dropdown のメニューは ui_root のポップアップのレイヤーに出す

### `ne::ui::checkbox`(クラス)

```cpp
class checkbox final : non_copyable
```

チェックボックス(.ne-checkbox > .ne-checkbox-box > .ne-checkbox-mark、.ne-checkbox-label。チェックすると .checked)。押すか、フォーカスで決定のボタンで切り替える

- `checkbox( document& doc, interaction& input, node parent, std::string_view label = {}, const layout_style& layout = {} )` — document・入力・親の要素を受け取って作る
- `node box() const noexcept` — 全体の要素
- `bool checked() const noexcept` — チェックしている
- `void set_checked( bool on )` — チェックを書く(changed() にはならない)
- `bool enabled() const noexcept` — 止めていない
- `void set_enabled( bool on )` — 止める・戻す
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた

### `ne::ui::radio_group`(クラス)

```cpp
class radio_group final : non_copyable
```

ラジオボタンの組: 並んだ選択肢から 1 つだけ選ぶ(.ne-radio-group > .ne-radio > .ne-radio-circle > .ne-radio-dot、.ne-radio-label。選んでいるものは .checked)。押すか、フォーカスで決定のボタンで選ぶ。横に並べるなら .ne-radio-group に flex-direction: row を書く

- `radio_group( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — document・入力・親の要素を受け取って作る
- `radio_group( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — 同じ({ "a", "b" } と書ける)
- `node box() const noexcept` — 全体の要素
- `node item( u32 index ) const noexcept` — 選択肢の要素
- `u32 item_count() const noexcept` — 選択肢の数
- `u32 selected() const noexcept` — 選んでいる番号
- `void set_selected( u32 index )` — 選ぶ(changed() にはならない)。範囲の外なら、どれも選んでいない見た目になる
- `bool enabled() const noexcept` — 全体を止めていない
- `void set_enabled( bool on )` — 全体を止める・戻す
- `void set_item_enabled( u32 index, bool on )` — 選択肢ごとに止める・戻す(選んでいるものを止めても、選んだまま)
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた

### `ne::ui::tabs`(クラス)

```cpp
class tabs final : non_copyable
```

タブ: 見出しを押すと、そのページだけを出す(.ne-tabs > .ne-tab-bar > .ne-tab > .ne-tab-label と、.ne-tab-page。選んでいる見出しとページは .selected)。中身は page( 番号 ) の子に作る(隠している間も要素は残る)。見出しは決定のボタンでも選べる。ゲームパッドの LB・RB などで順に替えるには step() を呼ぶ

- `tabs( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — document・入力・親の要素を受け取って作る
- `tabs( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — 同じ({ "a", "b" } と書ける)
- `node box() const noexcept` — 全体の要素
- `node tab( u32 index ) const noexcept` — 見出しの要素
- `node page( u32 index ) const noexcept` — ページの要素(中身の親)
- `u32 page_count() const noexcept` — ページの数
- `u32 selected() const noexcept` — 出しているページの番号
- `void set_selected( u32 index )` — 出すページを替える(changed() にはならない。範囲の外なら何もしない)
- `void set_label( u32 index, std::string_view label )` — 見出しの文字を替える
- `bool enabled() const noexcept` — 全体を止めていない
- `void set_enabled( bool on )` — 見出し全体を使えるか(ページの中身はそのまま使える)
- `bool tab_enabled( u32 index ) const noexcept` — 見出しを止めていない
- `void set_tab_enabled( u32 index, bool on )` — 見出しを止める・戻す(止めた見出しは押せず、step() も飛ばす)
- `void step( int direction )` — 正なら次、負なら前のページへ(端で反対の端に回る)。process() の後に呼ぶ。人の操作とみなし、changed() になる
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた

### `ne::ui::number_field_options`(構造体)

```cpp
struct number_field_options
```

数のフィールドの設定

- `double min = -std::numeric_limits<double>::infinity()` — 最小
- `double max = std::numeric_limits<double>::infinity()` — 最大
- `double step = 0.01` — 左右にドラッグした 1 論理ピクセルあたりの量(Shift で 10 倍、Ctrl で 1/10)
- `int decimals = 3` — 見せる小数の桁の数(打ち込んだ値は丸めない)
- `double key_step = 0.0` — キー・ゲームパッドの左右で 1 回に動く量(0 なら step と、見せる桁の 1 つ分の大きい方。Shift で 10 倍)
- `bool integer = false` — 整数だけにする(丸める)
- `std::string label` — 左に添える短い文字(X・Y・Z など。.ne-number-label)
- `clipboard* board = nullptr` — 打ち込みのフィールドのコピー・貼り付け(nullptr ならしない。number_field より長く生かす)

### `ne::ui::number_field`(クラス)

```cpp
class number_field final : non_copyable
```

数のフィールド(.ne-number、.ne-number-label、.ne-number-value。打ち込んでいる間は .editing)。左右にドラッグして変え(カーソルは左右の矢印)、クリックで打ち込む(Enter か外を押すと決める。Esc でやめる)。フォーカスがあれば左右のキー・十字キー・スティックで変え、Enter・Space で打ち込む(終えるとフォーカスは戻る。ゲームパッドの決定では打ち込みに入らない)。値は min〜max に収める。文字の色と大きさは .ne-number に書く(打ち込んでいる間の文字にも効く)

- `number_field( document& doc, interaction& input, node parent, const number_field_options& options = {}, const layout_style& layout = {} )` — document・入力・親の要素を受け取って作る
- `node box() const noexcept` — 全体の要素
- `double value() const noexcept` — 値
- `void set_value( double number )` — 値を書く(打ち込んでいる間は見せる文字を替えない)
- `bool enabled() const noexcept` — 止めていない
- `void set_enabled( bool on )` — 使えるかを変える(止めると打ち込みとドラッグもやめる)
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた
- `bool editing() const noexcept` — 文字を打ち込んでいる
- `bool dragging() const noexcept` — ドラッグで値を変えている
- `std::string format( double number ) const` — 数を表示する文字にする

### `ne::ui::dropdown`(クラス)

```cpp
class dropdown final : non_copyable
```

ドロップダウン(.ne-dropdown > .ne-dropdown-label、.ne-dropdown-arrow)。押すと選択肢をメニュー(context_menu)で出す。キー・ゲームパッドで開くと、今の値を選んだ状態から始まる。root は、ゲームの画面の UI なら app::ui_screen::popups()

- `dropdown( document& doc, interaction& input, ui_root& root, node parent, std::vector<std::string> entries, const layout_style& layout = {} )` — document・入力・ui_root・親の要素・選択肢を受け取って作る
- `node box() const noexcept` — 全体の要素
- `u32 selected() const noexcept` — 選んでいる番号
- `void set_selected( u32 index )` — 選んでいる番号を書く(changed() にはならない)
- `void set_items( std::vector<std::string> entries )` — 選択肢を変える
- `const std::vector<std::string>& items() const noexcept` — 選択肢
- `bool enabled() const noexcept` — 止めていない
- `void set_enabled( bool on )` — 使えるかを変える(止めると開いているメニューも閉じる)
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた

### `ne::ui::slider_options`(構造体)

```cpp
struct slider_options
```

スライダーの設定

- `double min = 0.0` — 最小
- `double max = 1.0` — 最大
- `double step = 0.0` — 値の刻み(min から数える。0 なら刻まない)
- `double key_step = 0.0` — キー・ゲームパッドの左右で 1 回に動く量(0 なら step、それも 0 なら範囲の 1/20)

### `ne::ui::slider`(クラス)

```cpp
class slider final : non_copyable
```

スライダー(.ne-slider > .ne-slider-track > .ne-slider-fill、.ne-slider-thumb。つかんでいる間は .dragging)。押した所の値になり、押したまま動かして変える。フォーカスがあれば左右のキー・十字キー・スティックで変える。値は min〜max に収める

- `slider( document& doc, interaction& input, node parent, const slider_options& options = {}, const layout_style& layout = {} )` — document・入力・親の要素を受け取って作る
- `node box() const noexcept` — 全体の要素
- `double value() const noexcept` — 値
- `void set_value( double number )` — 値を書く(つかんでいる間は人の値を優先して無視する)
- `void set_range( double min, double max )` — 範囲を替える(値は収め直す。changed() にはならない)
- `bool enabled() const noexcept` — 止めていない
- `void set_enabled( bool on )` — 使えるかを変える(止めるとつかむのもやめる)
- `void process()` — 入力を読む(毎フレーム)
- `bool changed() const noexcept` — このフレームに人が変えた
- `bool dragging() const noexcept` — つかんで値を変えている

### `ne::ui::progress_bar`(クラス)

```cpp
class progress_bar final : non_copyable
```

進み具合の棒(.ne-progress > .ne-progress-fill)

- `progress_bar( document& doc, node parent, const layout_style& layout = {} )` — document・親の要素を受け取って作る(見せるだけなので入力は要らない)
- `node box() const noexcept` — 全体の要素
- `node fill() const noexcept` — 進んだ分(幅が %)
- `float value() const noexcept` — 進み具合(0〜1)
- `void set_value( float fraction )` — 0〜1(外なら収める)

### 関数・定数・型の別名・マクロ

- `const style_sheet& widgets_style()` — ウィジェットの組み込みの見た目(初めて使うときに 1 回だけ読む)

<a id="ne-ui-world_panel-h"></a>

## `ne/ui/world_panel.h`

3D 空間に置く UI の板(ECS のコンポーネント)と、板を置く・光線で当てる計算。

- 板は ui::document 1 つを、エンティティの scene::transform の位置(親があればワールドの位置)に、平面として置く。描くのは ne.ui(world_ui_panel。画面の UI と同じ図形を、板の平面へ移して描く。テクスチャには描かない)。
- 板の座標は document の物理ピクセル(論理ピクセル × 倍率。左上が原点、右・下が正)。
- 置き方: facing  fixed: transform の向き(板の表は +Z、右が +X、上が +Y) / billboard: カメラの向き(画面と平行) sizing  world: 1 論理ピクセルを pixel_size メートルにする / screen: 画面の 1 論理ピクセルと同じ大きさ(名札など。

```cpp
          遠くても大きさが変わらない)
transform の位置に板の pivot(割合。既定は真ん中)が来る。transform の大きさ(scale)は使わない。
```

- document と interaction の所有者はアプリ(コンポーネントは指すだけ)。ui::world_ui(ne/ui/world_ui.h)が毎フレーム光線の入力を渡し、並べて draw_list に描く。

### `ne::ui::panel_facing`(列挙)

```cpp
enum class panel_facing : u8
```

板の向き(固定かカメラに向ける)

- `fixed` — transform の向きのまま
- `billboard` — カメラに向ける(画面と平行。上はカメラの上)

### `ne::ui::panel_sizing`(列挙)

```cpp
enum class panel_sizing : u8
```

板の大きさの決め方(ワールドの大きさか画面の大きさ)

- `world` — ワールドの大きさ(1 論理ピクセル = pixel_size メートル)
- `screen` — 画面の大きさ(画面の 1 論理ピクセルと同じ。距離によらない)

### `ne::ui::ray`(構造体)

```cpp
struct ray
```

光線(direction は長さ 1)

- `glm::vec3 origin = glm::vec3( 0.0f )` — 始点
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )` — 向き(長さ 1)

### `ne::ui::world_camera`(構造体)

```cpp
struct world_camera
```

板を置く・光線を作るためのカメラ(ジッターの無い行列。射影は reversed-Z・遠方無限を前提にする)

- `glm::mat4 view = glm::mat4( 1.0f )` — ビュー行列
- `glm::mat4 projection = glm::mat4( 1.0f )` — 射影行列
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — ビュー × 射影
- `glm::mat4 inverse_view_projection = glm::mat4( 1.0f )` — ビュー × 射影の逆
- `glm::vec3 position = glm::vec3( 0.0f )` — カメラの位置
- `glm::vec3 right = glm::vec3( 1.0f, 0.0f, 0.0f )` — カメラの右
- `glm::vec3 up = glm::vec3( 0.0f, 1.0f, 0.0f )` — カメラの上
- `glm::vec3 forward = glm::vec3( 0.0f, 0.0f, -1.0f )` — 視線の向き(カメラの前)
- `glm::vec2 viewport = glm::vec2( 1.0f )` — 画面の大きさ(物理ピクセル)
- `float scale = 1.0f` — DPI の倍率(画面の UI と同じ)
- `static world_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix, glm::vec2 viewport_size, float pixel_scale = 1.0f )` — 行列と画面の大きさから作る
- `ray ray_at( glm::vec2 pixel ) const noexcept` — 画面の点(物理ピクセル。左上が原点)を通る光線
- `float pixel_size_at( float depth ) const noexcept` — 視線の向きの距離 depth にある 1 物理ピクセルの大きさ(メートル)
- `std::optional<glm::vec2> to_screen( glm::vec3 point ) const noexcept` — ワールドの点 → 画面の点(物理ピクセル)。カメラの後ろ(近平面より手前)なら無し

### `ne::ui::world_panel`(構造体)

```cpp
struct world_panel
```

コンポーネント: 3D 空間に置く UI の板

- `document* doc = nullptr` — 描く document(所有者はアプリ)
- `interaction* input = nullptr` — 光線の入力を渡す interaction(無ければ入力を渡さない)
- `std::vector<text_field*> text_fields` — doc の中の文字の入力フィールド(所有者はアプリ。input で作る)。world_ui が板の入力の後に process() を呼ぶ(並べた後の処理と描くのは document)
- `glm::vec2 size = glm::vec2( 400.0f, 300.0f )` — 板の大きさ(論理ピクセル。document の viewport になる)
- `glm::vec2 pivot = glm::vec2( 0.5f )` — transform の位置に来る板の点(板の大きさに対する割合。0,0 が左上)
- `float pixel_size = 0.002f` — sizing が world のとき、1 論理ピクセルのメートル
- `float resolution = 1.0f` — sizing が world のときの document の倍率(screen はカメラの倍率)
- `panel_facing facing = panel_facing::fixed` — 板の向き
- `panel_sizing sizing = panel_sizing::world` — 大きさの決め方
- `world_ui_depth depth = world_ui_depth::test` — 深度の扱い
- `float occluded_opacity = 0.3f` — depth が fade のとき、物の陰に掛ける不透明度
- `float max_distance = 0.0f` — カメラからこれより遠ければ描かず、入力も渡さない(0 なら制限なし)
- `bool visible = true` — 見せる

### `ne::ui::panel_placement`(構造体)

```cpp
struct panel_placement
```

板の置き方を決めた結果(ui::world_ui が毎フレーム求める)

- `glm::mat4 world = glm::mat4( 1.0f )` — 板の座標(document の物理ピクセル)からワールドへの変換
- `glm::vec2 size = glm::vec2( 0.0f )` — 板の大きさ(document の物理ピクセル)
- `float scale = 1.0f` — document の倍率(DPI)
- `float distance = 0.0f` — カメラから transform の位置までの距離(メートル)

### `ne::ui::panel_hit`(構造体)

```cpp
struct panel_hit
```

光線と板の平面の交わり

- `glm::vec2 point = glm::vec2( 0.0f )` — 交わった点の板の座標(document の物理ピクセル)
- `float distance = 0.0f` — 光線の始点からの距離(メートル)
- `bool inside = false` — 交わった点が板の四角の中にある

### 関数・定数・型の別名・マクロ

- `panel_placement place_panel( const world_panel& panel, const scene::transform& transform, const world_camera& camera )` — 板の置き方(四隅・大きさ)を求める
- `bool panel_in_view( const panel_placement& placement, const world_camera& camera ) noexcept` — 板が視錐台と重なりうるか(4 つの角がすべて同じ面の外なら false)
- `std::optional<panel_hit> intersect_panel( const panel_placement& placement, const ray& r ) noexcept` — 光線の前にある交わり(平面と平行・後ろなら nullopt)

<a id="ne-ui-world_ui-h"></a>

## `ne/ui/world_ui.h`

ui::world_ui: 3D 空間に置く UI の板(ui::world_panel を持つエンティティ)の system。

1 フレームの順(ゲームスレッド):

```cpp
world.process( registry, camera, { .input = input, .gamepads = gamepads, .delta_time = dt } );   // 光線の入力を板の interaction に渡す
(ゲームが interaction のイベントを読み、document のスタイル・文字を変える)
world.update( registry, camera, dt, packet.world_ui );   // 板を置き、document を並べて draw_list に描く
view.parameters.set( ui::world_ui_panels{ packet.world_ui.panels() } );   // 描画スレッドで render_view に渡す(ne.ui が描く)
```

入力:

- カーソルの光線が一番近くで当たった板(四角の中、max_distance の中、blocking_distance より手前)にポインタを渡す。板の interaction には、当たった点を板の座標(document の物理ピクセル)にしたポインタの入力が届く。ほかの板には「外にいる」入力を渡す(乗っている状態が外れる)。
- 押したまま(interaction::capturing())の板には、離すまで、光線と板の平面の交わりを渡し続ける(外へ出ても)。
- キーボード・文字・ゲームパッドの入力は、最後に押した板(focused())だけに渡す。何も無い所を押すとどの板にも渡さない。
- 文字の入力フィールド(world_panel::text_fields。板の interaction で作る): 板の interaction の後に text_field::process() を呼び、update() で document::update() → document::paint()(入力フィールドのキャレット・選択は document_component として重なる)。IME の候補ウィンドウは text_input_area()(キャレットを画面に投影した四角)を window::set_text_input() に渡す。変換中のままフォーカスが外れたフィールドはそのフィールドに確定するので、committed_composition() なら window::cancel_composition() を呼ぶ。
- 画面の UI がポインタを使っている間(pointer_available = false)は、どの板にもポインタを渡さない。物に隠れた板に当てないときは、アプリが光線の当たる物までの距離(物理の raycast など)を blocking_distance に渡す。

### `ne::ui::world_ui_frame`(クラス)

```cpp
class world_ui_frame final : non_copyable
```

1 フレーム分の板の描画(フレームパケットに1つずつ持ち、使い回す。描画スレッドが読み終わるまで書き換えない)

- `void clear()` — 空にする
- `std::span<const world_ui_panel> panels() const noexcept` — 板
- `draw_list& add( const world_ui_panel& panel )` — 板を1枚足し、描く draw_list を返す(確保した draw_list は使い回す)

### `ne::ui::world_ui_input`(構造体)

```cpp
struct world_ui_input
```

world_ui::process() に渡す1フレーム分の入力

- `const platform::input_state& input` — 入力
- `std::span<const platform::gamepad_state> gamepads = {}` — ゲームパッドの状態(キーボードを渡す板へ渡す)
- `float delta_time = 0.0f` — 前のフレームからの時間(秒)
- `bool pointer_available = true` — ポインタを使える(false: 画面の UI がポインタを使っている)
- `float blocking_distance = std::numeric_limits<float>::infinity()` — 光線の当たる物までの距離(メートル。これより遠い板には当てない)

### `ne::ui::world_ui`(クラス)

```cpp
class world_ui final : non_copyable
```

3D 空間に置く UI の板の system(板の UI を作り、光線で入力を渡し、描くものを集める)

- `void process( entt::registry& registry, const world_camera& camera, const world_ui_input& in )` — 板を並べ、入力を渡す(ゲームスレッド。毎フレーム)
- `void update( entt::registry& registry, const world_camera& camera, float delta_time, world_ui_frame& frame )` — 板を置き、見える板の document を並べ(update)、frame に描く。frame は初めに空にする
- `bool wants_text_input() const noexcept` — キーボードを渡す板の入力フィールドにフォーカスがある(IME を有効にする)
- `std::optional<rect> text_input_area() const noexcept` — その入力フィールドのキャレットを画面に投影して囲んだ四角(物理ピクセル。update() の後)。IME の候補ウィンドウの位置に使う
- `bool committed_composition() const noexcept` — このフレームの process() で、変換中のままフォーカスが外れて確定した入力フィールドがあった
- `entt::entity hovered() const noexcept` — ポインタを渡している板(押したままの板も)
- `entt::entity focused() const noexcept` — キーボードの入力を渡す板
- `bool wants_pointer() const noexcept` — 板がポインタを使っている(ゲームはその間ポインタを使わない)
- `bool wants_keyboard() const noexcept` — キーボードを渡す板の、入力フィールドにフォーカスがある
- `platform::cursor_shape cursor() const noexcept` — ポインタを渡している板のカーソルの形
- `void clear_focus( entt::registry& registry )` — キーボードの入力をどの板にも渡さない(板の中のフォーカスも外す)
