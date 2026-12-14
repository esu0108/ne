# nav — ナビゲーション(Recast / Detour)

ナビゲーション(Recast / Detour)。Recast と Detour の型は外に出さない。

- **作る**: `nav_builder` が三角形から NavMesh を作る(`nav_builder.h`)。エディタの「NavMesh を焼く」は、`scene_input.h` でシーンから三角形を集める。ファイルは `.nnav`(`nav_format.h`)。
- **使う**: `nav_mesh` はタイルに分けた NavMesh で、`nav_query` で経路や最寄りの点を問い合わせる。
- **動かす**: `crowd` が、`nav_agent` を持つエンティティを目的地へ動かし、互いに避けさせる。
- `nav_world` は、これらをシーンごとにまとめて毎フレーム進める(アプリでは `app::nav_module` が持つ)。

## ヘッダー

- [`ne/nav/components.h`](#ne-nav-components-h) — NavMesh のコンポーネント
- [`ne/nav/crowd.h`](#ne-nav-crowd-h) — 群衆(エージェントを動かし、お互いを避けさせる)
- [`ne/nav/debug_draw.h`](#ne-nav-debug_draw-h) — NavMesh・経路・エージェントのデバッグ描画
- [`ne/nav/nav_builder.h`](#ne-nav-nav_builder-h) — 三角形から NavMesh を作る(Recast)
- [`ne/nav/nav_format.h`](#ne-nav-nav_format-h) — NavMesh(.nnav)の形式
- [`ne/nav/nav_mesh.h`](#ne-nav-nav_mesh-h) — タイルに分けた NavMesh(Detour)
- [`ne/nav/nav_query.h`](#ne-nav-nav_query-h) — NavMesh への問い合わせ(経路・レイ)
- [`ne/nav/nav_types.h`](#ne-nav-nav_types-h) — NavMesh の共通の型
- [`ne/nav/nav_world.h`](#ne-nav-nav_world-h) — シーンのナビゲーションを毎フレーム進める
- [`ne/nav/scene_input.h`](#ne-nav-scene_input-h) — シーンから NavMesh の入力を集める

<a id="ne-nav-components-h"></a>

## `ne/nav/components.h`

NavMesh のコンポーネント(シーンのファイルに保存する)。

- nav_mesh_settings: シーンに 1 つ。エージェント・作り方と、焼いた NavMesh(.nnav)。エディタの「NavMesh を焼く」がシーンの物から作って baked に入れる。ゲームは baked を読んで nav_query で使う(app::nav_module が読む関数を登録する)
- nav_modifier: ボックスの中のエリアを替える(transform のトランスフォーム。既定は通れなくする)。焼くときに使う
- nav_agent: NavMesh の上を動くもの(nav::crowd が動かす。目的地は nav::set_destination()。crowd.h)
- nav_link: off-mesh link(transform の位置から、終点のエンティティか end_offset へ。焼くときに NavMesh に入る)
- nav_obstacle: 動く障害物(nav::nav_world。止まっていれば NavMesh に穴を開け、動いていればエージェントが避ける)

### `ne::nav::nav_mesh_settings`(構造体)

```cpp
struct nav_mesh_settings
```

NavMesh の設定のコンポーネント(シーンに 1 つ。エージェントの大きさ・作り方・焼いた結果)

- `agent_type agent` — エージェントの大きさと動ける範囲
- `build_settings build` — 作り方の設定
- `asset::asset<nav_mesh> baked` — 焼いた NavMesh

### `ne::nav::nav_modifier`(構造体)

```cpp
struct nav_modifier
```

範囲のエリアを変えるコンポーネント(歩けない・水など)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — ボックスの半分の大きさ(m。ローカル)
- `area_id area = not_walkable` — 範囲に付けるエリア

### `ne::nav::nav_link`(構造体)

```cpp
struct nav_link
```

離れた 2 点をつなぐリンクのコンポーネント(飛び降り・ジャンプ・はしごなど)

- `entt::entity end = entt::null` — 終点のエンティティ(無ければ end_offset。動かして置ける)
- `glm::vec3 end_offset = glm::vec3( 0.0f, 0.0f, 2.0f )` — リンクの終点(このエンティティのローカル。end のエンティティが無いときに使う)
- `float radius = 0.5f` — リンクの端を、この半径の中の NavMesh につなぐ(m)
- `bool bidirectional = true` — 両方向に渡れる
- `area_id area = ground` — リンクのエリア
- `link_kind kind = link_kind::jump` — リンクの種類

### `ne::nav::nav_agent`(構造体)

```cpp
struct nav_agent
```

NavMesh の上を動くエージェントのコンポーネント(nav::crowd が動かす)

- `float speed = 3.5f` — 最高の速さ(m/s)
- `float acceleration = 8.0f` — 加速度(m/s²)
- `float stopping_distance = 0.2f` — 目的地からこの距離に入ったら止まる(m)
- `float priority = 1.0f` — 回避の優先度(大きいほど譲らない。0 より大きく)
- `bool face_movement = true` — 進む向きへ回す(ローカルの +Z を前とする)

### `ne::nav::obstacle_box_shape`(構造体)

```cpp
struct obstacle_box_shape
```

障害物の形(ローカル。transform の拡大を掛ける)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — ボックスの半分の大きさ(m。transform の位置が中心)

### `ne::nav::obstacle_cylinder_shape`(構造体)

```cpp
struct obstacle_cylinder_shape
```

円柱の障害物の形

- `float radius = 0.5f` — 円柱の半径(m。transform の位置が底)
- `float height = 1.0f` — 高さ(m)

### `ne::nav::nav_obstacle`(構造体)

```cpp
struct nav_obstacle
```

動く障害物のコンポーネント(NavMesh に穴を開けるか、群衆が避ける)

- `std::variant<obstacle_box_shape, obstacle_cylinder_shape> shape = obstacle_box_shape{}` — 障害物の形(ボックスか円柱)
- `bool carve = true` — 止まっていれば穴を開ける(焼いた NavMesh が dynamic_obstacles のとき)
- `float carve_delay = 0.5f` — 止まってから穴を開けるまでの時間(秒)

### 関数・定数・型の別名・マクロ

- `void register_components( scene::component_registry& components )` — nav_mesh_settings・nav_modifier・nav_link・nav_agent・nav_obstacle(と agent_type・build_settings・形と link の種類の型)。NavMesh を読む関数は所有者が登録する(components.types().asset_loader<nav_mesh>())
- `obstacle_shape world_obstacle_shape( const nav_obstacle& obstacle, const scene::transform& pose )` — 障害物のワールドの形(pose は world_pose。拡大を掛ける。ボックスは Y 軸の回りの向きだけを使う)
- `const nav_mesh* baked_nav_mesh( const entt::registry& registry )` — シーンの nav_mesh_settings の焼いた NavMesh(読み終わっていなければ、無ければ nullptr)

<a id="ne-nav-crowd-h"></a>

## `ne/nav/crowd.h`

群衆: nav_agent を持つエンティティを NavMesh の上で目的地へ動かし、お互いを避けさせる。

```cpp
registry.emplace<nav::nav_agent>( e );                     // components.h(シーンに保存する)
nav::set_destination( registry, e, target );
crowd.update( registry, mesh, frame.delta_time, &jobs );   // 毎フレーム(app::nav_module が game のステージで呼ぶ)
if( nav::status_of( registry, e ) == nav::agent_status::arrived ) { … }
```

1 回の update():

1. 経路: 目的地が変わったものに find_path(1 回に探す数は path_searches_per_update まで。溢れたものは待つ順に次へ)。進んでいる間も replan_interval ごとに探し直す。NavMesh が替わったら(焼き直し・読み込み)全員を探し直す
2. 進みたい速度: 次の角へ。目的地の手前は止まれる速さに落とす
3. 回避(ORCA。XZ の平面): 近くのエージェント(格子で引く。neighbor_radius の中で近い順に max_neighbors まで)と time_horizon 秒ぶつからない速度。譲る割合は優先度の比。エージェントごとに独立なのでジョブで並列に
4. 動かす: 加速度の範囲で速度を変え、NavMesh の上を滑らせて(壁で止まる)、高さは多角形から。transform に書く。physics::character_controller を持つものは transform を動かさず、physics::character_input の速度にする(坂・段差・ぶつかるのは物理。物理のステージは game のステージの後)
- エージェントの半径と高さは NavMesh のエージェント(焼いたときの agent_type)。親を持たないエンティティであること
- 着いたものも避ける相手になり、押されて離れたら目的地へ戻る
- obstacles: 穴を開けていない動く障害物(円)。避ける相手で、譲らない
- tiles_changed(): NavMesh のタイルを作り直した(障害物)。そのタイルにいる・そのタイルを通る経路を持つものを探し直す
- off-mesh link: 経路が link の始点に着いたら on_link になり、終点へ渡る(跳ぶものは放物線、梯子は速さの半分。物理のキャラクターも位置を直接動かす)。渡っている間は避けず、探し直さない(目的地を変えても渡り終えてから)
- 状態(nav_agent_state)は保存しない

### `ne::nav::agent_status`(列挙)

```cpp
enum class agent_status : u8
```

エージェントの状態

- `idle` — 目的地が無い
- `waiting` — 経路を探す順番を待っている
- `moving` — 目的地へ動いている
- `arrived` — 着いた(目的地から stopping_distance の中)
- `unreachable` — 目的地に届く経路が無い(届く中で一番近い所で止まった)
- `on_link` — off-mesh link を渡っている(nav_agent_state::link が種類)

### `ne::nav::path_corner`(構造体)

```cpp
struct path_corner
```

経路の角。link があれば、前の角からその種類の off-mesh link を渡って着く

- `glm::vec3 position = glm::vec3( 0.0f )` — 角の位置
- `std::optional<link_kind> link` — 前の角からここまで渡るリンクの種類(無ければ普通に歩く)

### `ne::nav::nav_agent_state`(構造体)

```cpp
struct nav_agent_state
```

エージェントの今の状態(crowd が書く。読むだけ)

- `agent_status status = agent_status::idle` — 状態
- `glm::vec3 destination = glm::vec3( 0.0f )` — 目的地
- `glm::vec3 velocity = glm::vec3( 0.0f )` — 今の速度(m/s)
- `std::vector<path_corner> path` — 残りの経路の角(最後が目的地。届かなければ一番近い所)
- `std::optional<link_kind> link` — 渡っている off-mesh link の種類(on_link の間)

### `ne::nav::crowd_desc`(構造体)

```cpp
struct crowd_desc
```

群衆の設定

- `query_filter filter` — 通るエリアとコスト(全員で同じ)
- `u32 path_searches_per_update = 32` — 1 回の update() で探す経路の数の上限
- `float replan_interval = 2.0f` — 動いている間に経路を探し直す間隔(秒)
- `float neighbor_radius = 5.0f` — 避ける相手を探す半径(メートル)
- `u32 max_neighbors = 10` — 避けるときに見る近くのエージェントの数の上限
- `float time_horizon = 1.5f` — 何秒先までぶつからないように避けるか(秒)

### `ne::nav::obstacle_disc`(構造体)

```cpp
struct obstacle_disc
```

避ける円(穴を開けていない動く障害物)

- `glm::vec3 position = glm::vec3( 0.0f )` — 位置
- `glm::vec3 velocity = glm::vec3( 0.0f )` — 速度(m/s)
- `float radius = 0.5f` — 半径(m)

### `ne::nav::crowd_statistics`(構造体)

```cpp
struct crowd_statistics
```

群衆の更新の計測値

- `u32 agents = 0` — 動かしているエージェントの数
- `u32 path_searches = 0` — 前の update() で経路を探した数
- `u32 waiting = 0` — 前の update() の後で、経路を探す順番を待っている数
- `float milliseconds = 0.0f` — 直前の update() にかかった時間(ミリ秒)

### `ne::nav::crowd`(クラス)

```cpp
class crowd final
```

群衆: nav_agent を持つエンティティを目的地へ動かし、互いに避けさせる

- `explicit crowd( const crowd_desc& desc = {} )` — 設定を受け取って作る
- `void update( entt::registry& registry, const nav_mesh* mesh, float delta_time, job::scheduler* jobs = nullptr, std::span<const obstacle_disc> obstacles = {} )` — mesh が無ければ何もしない(読み込みを待つ)。delta_time が 0 なら経路だけ探す(止まっている)
- `void tiles_changed( entt::registry& registry, std::span<const tile_coord> tiles )` — タイルが変わったことを知らせる(経路を探し直す)
- `void mesh_replaced() noexcept` — 渡していた NavMesh が作り直された(同じアドレスでも中身は別)。次の update() で経路と探索を作り直す
- `const crowd_statistics& statistics() const noexcept` — 直前の update() の計測値

### 関数・定数・型の別名・マクロ

- `void set_destination( entt::registry& registry, entt::entity agent, const glm::vec3& destination )` — エージェントの目的地を決める
- `void stop( entt::registry& registry, entt::entity agent )` — エージェントの目的地を消して、その場で止まる
- `agent_status status_of( const entt::registry& registry, entt::entity agent ) noexcept` — エージェントの状態

<a id="ne-nav-debug_draw-h"></a>

## `ne/nav/debug_draw.h`

NavMesh と経路とエージェントをデバッグ描画の線で描く(scene::debug_draw)。多角形の輪郭をエリアの色で、少し浮かせて描く(地面に埋もれないように)。エージェント: 半径の輪(状態の色: 動いている緑、着いた水色、待っている・止まっている灰、届かない橙)、残りの経路、速度の矢印。障害物: ボックス・円柱の輪郭

### `ne::nav::nav_draw_options`(構造体)

```cpp
struct nav_draw_options
```

NavMesh の線の見せ方

- `float lift = 0.05f` — 線を NavMesh から浮かせる高さ(メートル。地面に埋もれないように)
- `bool depth_test = true` — 物の陰では線を隠す
- `float width = 1.5f` — 線の太さ(ピクセル)

### 関数・定数・型の別名・マクロ

- `glm::vec4 area_color( area_id area ) noexcept` — エリアの線の色(ground は水色、ほかは番号から決めた色)
- `void draw_nav_mesh( const nav_mesh& mesh, scene::debug_draw& debug, const nav_draw_options& options = {} )` — NavMesh の多角形を線で描く
- `void draw_nav_path( const nav_path& path, scene::debug_draw& debug, const glm::vec4& color = scene::debug_color::yellow, float lift = 0.1f )` — 経路を線で描く(lift だけ浮かせる)
- `void draw_nav_agents( const entt::registry& registry, float radius, scene::debug_draw& debug )` — エージェントを円で描く
- `void draw_nav_obstacles( const entt::registry& registry, scene::debug_draw& debug )` — nav_obstacle の形を線で描く(橙)
- `void draw_nav_links( std::span<const off_mesh_link> links, scene::debug_draw& debug, const glm::vec4& color = glm::vec4( 0.9f, 0.4f, 1.0f, 1.0f ) )` — off-mesh link(跳ぶものは弧、ほかは線。端に半径の輪、向きの矢印。片方向なら終点だけ)

<a id="ne-nav-nav_builder-h"></a>

## `ne/nav/nav_builder.h`

三角形から NavMesh を作る(Recast。ボクセルにして歩ける所を求め、領域に分け、多角形にする)。

```cpp
nav::build_input input;                            // ワールドの三角形(nav::collect_build_input() がシーンから集める)
input.vertices = …; input.indices = …;
auto mesh = nav::build_nav_mesh( input, agent, settings, &jobs );
```

- タイルごとに作る(jobs があれば並列。無ければこのスレッドで順に)。範囲は入力の三角形を囲むボックス
- 三角形のエリア(areas。空ならすべて ground)のうち、坂が max_slope より急なものは通れない。0 は通れない
- area_volume: ボックスの中のエリアを替える(0 なら通れなくする)。ボックスは XZ に映した凸包と、Y の範囲で効く
- links: off-mesh link(nav_mesh::links() にも残す)
- build_tile(): 1 枚だけ作る(作り直し用)。歩ける所が無ければ空

### `ne::nav::area_volume`(構造体)

```cpp
struct area_volume
```

エリアを変える範囲(ボックス)

- `glm::mat4 world = glm::mat4( 1.0f )` — ボックスのトランスフォーム(中心が原点)
- `glm::vec3 half_extents = glm::vec3( 0.5f )` — ボックスの半分の大きさ(m)
- `area_id area = not_walkable` — 範囲に付けるエリア

### `ne::nav::build_input`(構造体)

```cpp
struct build_input
```

NavMesh を作る入力(三角形とエリアの範囲)

- `std::vector<glm::vec3> vertices` — 頂点(ワールド空間)
- `std::vector<u32> indices` — 三角形の頂点の番号(三角形ごとに 3 つ)
- `std::vector<area_id> areas` — 三角形ごとのエリア(空ならすべて ground)
- `std::vector<area_volume> volumes` — エリアを変える範囲
- `std::vector<off_mesh_link> links` — 始点のあるタイルに入る(端は radius の中の NavMesh につながる)

### `ne::nav::build_stats`(構造体)

```cpp
struct build_stats
```

作った結果の数

- `u32 tiles = 0` — 歩ける所のあるタイルの数
- `u32 polygons = 0` — 多角形の数
- `float milliseconds = 0.0f` — かかった時間(ミリ秒)

### 関数・定数・型の別名・マクロ

- `result<nav_mesh> build_nav_mesh( const build_input& input, const agent_type& agent, const build_settings& settings, job::scheduler* jobs = nullptr, build_stats* stats = nullptr )` — 三角形から NavMesh を作る(jobs があればタイルを並列に作る)
- `result<std::vector<u8>> build_tile( const build_input& input, const nav_mesh& mesh, tile_coord at )` — mesh の原点・エージェント・作り方で 1 枚作る(mesh.baked()->add() に渡す)

<a id="ne-nav-nav_format-h"></a>

## `ne/nav/nav_format.h`

NavMesh のファイル(.nnav)の形式。asset::chunk_file のストレージ(ヘッダー・目次・チャンク)に、次のチャンクを置く:

```cpp
INFO  nav_info × 1              エージェント・作り方・原点・タイルの上限
NAME  char                       エージェントの名前(UTF-8、終端なし)
LINK  link_record × link の数    off-mesh link(無ければ空)
TILE  tile_record × 数           焼いたタイル(layer は 0)か、動く障害物を使う NavMesh の中間データのレイヤー
DATA  byte                       タイルのデータをつなげたもの(tile_record の offset・size)
```

ヘッダーの asset_guid は NavMesh の GUID(焼いたばかりのものは無し)。リトルエンディアン。

### `ne::nav::nav_format::nav_info`(構造体)

```cpp
struct nav_info
```

INFO チャンクの中身(エージェントと作り方の設定)

- `float radius` — エージェントの半径(m)。この下の max_slope までは agent_type の値
- `float height` — エージェントの高さ(m)
- `float max_climb` — 上れる段差の高さ(m)
- `float max_slope` — 歩ける坂の角度(度)
- `float cell_size` — ボクセルの XZ の大きさ(m)。この下の max_obstacles までは build_settings の値
- `float cell_height` — ボクセルの高さ(m)
- `u32 tile_size` — タイルの大きさ(セル)
- `float max_edge_length` — 辺の長さの上限(m)
- `float max_simplification` — 輪郭を簡単にする誤差の上限(セル)
- `u32 min_region_cells` — 領域の最小のセルの数
- `u32 merge_region_cells` — これより小さい領域は隣とまとめる
- `float detail_sample_distance` — 詳細メッシュのサンプルの間隔(セル)
- `float detail_max_error` — 詳細メッシュの誤差の上限(セル)
- `u32 dynamic_obstacles` — 動く障害物を使う(0 / 1)
- `u32 max_obstacles` — 動く障害物の数の上限
- `float origin[ 3 ]` — タイル (0, 0) の XZ の角。この下の max_tiles までは nav_mesh_desc の値
- `u32 max_tiles` — タイルの数の上限

### `ne::nav::nav_format::link_record`(構造体)

```cpp
struct link_record
```

LINK チャンクのリンク 1 つ

- `float start[ 3 ]` — 始点
- `float end[ 3 ]` — 終点
- `float radius` — 半径(m)
- `u32 bidirectional` — 両方向に渡れる(0 / 1)
- `u32 area` — リンクのエリア(area_id)
- `u32 kind` — リンクの種類(link_kind)

### `ne::nav::nav_format::tile_record`(構造体)

```cpp
struct tile_record
```

TILE チャンクのタイル 1 つ

- `i32 x` — タイルの x
- `i32 z` — タイルの z
- `u32 layer` — タイルのレイヤー
- `u32 size` — タイルのデータのバイト数
- `u64 offset` — DATA チャンクの中の、タイルのデータの位置(バイト)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'N', 'V' )` — ファイルの先頭のマーク
- `inline constexpr u32 version = 1` — 形式のバージョン(変えたら上げる。違うバージョンは読まない。焼き直す)
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — INFO チャンクの id(中身は nav_info が 1 つ)
- `inline constexpr u32 chunk_name = make_fourcc( 'N', 'A', 'M', 'E' )` — NAME チャンクの id(中身はエージェントの名前)
- `inline constexpr u32 chunk_links = make_fourcc( 'L', 'I', 'N', 'K' )` — LINK チャンクの id(中身はリンク。link_record の並び)
- `inline constexpr u32 chunk_tiles = make_fourcc( 'T', 'I', 'L', 'E' )` — TILE チャンクの id(中身はタイルの目次。tile_record の並び)
- `inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' )` — DATA チャンクの id(中身はタイルのデータ)

<a id="ne-nav-nav_mesh-h"></a>

## `ne/nav/nav_mesh.h`

タイルに分けた NavMesh(Detour の dtNavMesh を包む。Recast と Detour の型は外に出さない)。

```cpp
nav::nav_mesh mesh = nav::build_nav_mesh( input, agent, settings ).value();   // 作る(nav_builder.h)
nav::nav_query query( mesh );                                                   // 問い合わせる(nav_query.h)
std::vector<std::byte> file = mesh.write();                                     // .nnav に書く
```

- タイルは XZ の格子(1 辺 settings.cell_size × settings.tile_size メートル、原点 origin())。タイルを変えている間に、同じ NavMesh で問い合わせてはいけない(同じスレッドで順に)
- タイルの持ち方は作り方(settings().dynamic_obstacles)で決まり、どちらか一方だけを持つ:- baked(): 焼いたタイル(Detour のデータ)をそのまま持つ。足す・外す・置き換える(作り直し・読み込み・捨てるの土台)- obstacles(): タイルの中間データ(DetourTileCache の layer。1 タイルに高さの違うレイヤーが幾つか)を持ち、タイルはそこから作る。動く障害物(ボックス・円柱)の中を通れなくし、触れたタイルを作り直す
- 多角形の番号は 32 bit(タイルの bit + 多角形の bit = 22)。1 タイルの多角形の上限は 2^(22 − タイルの bit)
- .nnav: エージェント・作り方・原点・タイルの上限、off-mesh link、タイル(Detour のデータ)か中間データ(形式は ne/nav/nav_format.h)。asset::file_assets<nav_mesh> で読める(asset_type "navmesh")
- clone(): 同じタイル・中間データ・link を持つコピー(穴を開ける前の、焼いたままの形)

### `ne::nav::nav_mesh_desc`(構造体)

```cpp
struct nav_mesh_desc
```

空の NavMesh を作る設定

- `agent_type agent` — エージェントの大きさと動ける範囲
- `build_settings settings` — 作り方の設定
- `glm::vec3 origin = glm::vec3( 0.0f )` — タイル (0, 0) の XZ の角(Y は使わない)
- `u32 max_tiles = 256` — タイルの数の上限(2 の累乗に切り上げる。最大 2^14)

### `ne::nav::tile_layer`(構造体)

```cpp
struct tile_layer
```

動く障害物の NavMesh のタイルの中間データ 1 レイヤー(nav_builder が作る)

- `tile_coord at` — タイルの位置
- `u32 layer = 0` — タイルの中のレイヤー(0 から)
- `std::span<const u8> data` — 中間データ

### `ne::nav::nav_mesh`(クラス)

```cpp
class nav_mesh final
```

タイルに分けた NavMesh(Detour の dtNavMesh を包む)

- `static constexpr std::string_view asset_type = "navmesh"` — アセットの種類の名前
- `static constexpr std::string_view label = "NavMesh"` — ログに出す種類の名前
- `static result<nav_mesh> create( const nav_mesh_desc& desc )` — 空の NavMesh を作る
- `static result<nav_mesh> from_layers( const nav_mesh_desc& desc, std::span<const tile_layer> layers, std::span<const off_mesh_link> link_list )` — 中間データから作る(desc.settings.dynamic_obstacles であること)。links はタイルを作るときに足す
- `static result<nav_mesh> read( std::span<const std::byte> file )` — ファイル(.nnav)を読む
- `static result<nav_mesh> load( std::vector<std::byte> file, const guid& asset_id )` — 変換済みのファイルを読む(asset::file_assets が使う)
- `std::vector<std::byte> write() const` — ファイル(.nnav)に書く
- `result<nav_mesh> clone() const` — 同じタイル・中間データ・リンクを持つ複製を作る(メモリが足りなければ失敗)
- `baked_tiles* baked() noexcept` — タイルの持ち方(どちらか一方だけが nullptr でない)
- `const baked_tiles* baked() const noexcept` — 焼いたタイル(無ければ nullptr)
- `obstacle_tiles* obstacles() noexcept` — 動く障害物のタイル(無ければ nullptr)
- `const obstacle_tiles* obstacles() const noexcept` — 動く障害物のタイル(無ければ nullptr)
- `bool has_tile( tile_coord at ) const` — at のタイルがある
- `std::vector<tile_coord> tiles() const` — あるタイルの位置を並べて返す
- `u32 polygon_count() const` — 多角形の数
- `void set_links( std::span<const off_mesh_link> all )` — off-mesh link(焼いたときのもの)。焼いたタイルはタイルのデータにも入っている。中間データから作るタイルは、作るときにこれを足す(obstacle_tiles::build() より前に)
- `std::span<const off_mesh_link> links() const noexcept` — リンク
- `tile_coord tile_of( const glm::vec3& position ) const noexcept` — 位置を含むタイル
- `float tile_width() const noexcept` — タイルの一辺(メートル)
- `const agent_type& agent() const noexcept` — エージェントの大きさと動ける範囲
- `const build_settings& settings() const noexcept` — 作り方の設定
- `glm::vec3 origin() const noexcept` — タイルの格子の原点
- `const guid& id() const noexcept` — アセットの GUID(アセットとして読んだときだけ)
- `std::optional<glm::vec3> intersect( const glm::vec3& origin_point, const glm::vec3& direction, float max_distance = 1000.0f ) const` — 光線が最初に当たる NavMesh の上の点(クリックで行き先を決める・エディタのツール)。タイルのボックスで絞り、多角形を順に調べる
- `void for_each_polygon( const std::function<void( std::span<const glm::vec3> points, area_id area )>& visit ) const` — 多角形の輪郭(デバッグ描画・テスト)。points は多角形の頂点(凸、ワールド)

#### `impl`(構造体)

```cpp
struct impl
```

中身は engine/src/nav だけが知る(nav_query が Detour の NavMesh を使う)

- `impl& internals() noexcept` — Detour の実体(engine/src/nav の中だけで使う)
- `const impl& internals() const noexcept` — Detour の実体(engine/src/nav の中だけで使う)

### `ne::nav::baked_tiles`(クラス)

```cpp
class baked_tiles final
```

焼いたタイル(Detour のデータ。nav_builder の build_tile() が作る)

- `result<void> add( tile_coord at, std::span<const u8> data )` — タイルを置く(同じ所は置き換える。データが空なら remove() と同じ)
- `void remove( tile_coord at )` — タイルを外す

### `ne::nav::box_obstacle`(構造体)

```cpp
struct box_obstacle
```

穴を開ける障害物の形(ワールド)。エージェントの半径の分だけ広げて穴を開ける

- `glm::vec3 center = glm::vec3( 0.0f )` — 中心(m)
- `glm::vec3 half_extents = glm::vec3( 0.5f )` — 半分の大きさ(m)
- `float yaw = 0.0f` — Y 軸の回りの回転(ラジアン)

### `ne::nav::cylinder_obstacle`(構造体)

```cpp
struct cylinder_obstacle
```

円柱の障害物(ワールド)

- `glm::vec3 bottom = glm::vec3( 0.0f )` — 円柱の底の中心(m)
- `float radius = 0.5f` — 半径(m)
- `float height = 2.0f` — 高さ(m)

### `ne::nav::obstacle_tiles`(クラス)

```cpp
class obstacle_tiles final
```

中間データから作るタイルと、動く障害物

- `result<obstacle_id> add( const obstacle_shape& shape )` — 上限(settings().max_obstacles)を超えればエラー
- `void remove( obstacle_id id )` — 障害物を外す
- `bool update( u32 max_tiles, std::vector<tile_coord>* changed = nullptr )` — 障害物の変化をタイルに反映する(1 回に max_tiles 枚まで作り直す)。すべて反映したら true にし、作り直したタイルを changed に足す

#### `parts`(構造体)

```cpp
struct parts
```

DetourTileCache(engine/src/nav/tile_cache.h)

### 関数・定数・型の別名・マクロ

- `using nav_mesh_assets = asset::file_assets<nav_mesh>` — NavMesh のアセットのストレージ
- `using obstacle_shape = std::variant<box_obstacle, cylinder_obstacle>` — 障害物の形(ボックスか円柱)
- `using obstacle_id = u32` — 障害物の番号(0 は無し)

<a id="ne-nav-nav_query-h"></a>

## `ne/nav/nav_query.h`

NavMesh への問い合わせ(Detour の dtNavMeshQuery を包む)。

```cpp
nav::nav_query query( mesh );
nav::nav_path path = query.find_path( from, to );          // 角を結んだ点の並び(届かなければ近くまで)
auto hit = query.raycast( from, to );                      // NavMesh の上をまっすぐ進んで壁に当たるか
auto p = query.nearest_point( position );                  // NavMesh の上の一番近い点
```

- 位置は NavMesh の多角形へ寄せてから使う(search_extent のボックスの中で一番近い多角形。無ければ失敗)
- query_filter: エリアごとのコスト(距離に掛ける。既定 1)と、通らないエリア
- 問い合わせは探索の途中の状態を持つので、スレッドごとに 1 つ作る。mesh より先に壊す。mesh のタイルを変えている間は使わない

### `ne::nav::query_filter`(クラス)

```cpp
class query_filter
```

経路を探すときのエリアの扱い(通らないエリアとコスト)

- `query_filter() noexcept` — どのエリアも通れる・コスト 1 で作る
- `void set_cost( area_id area, float area_cost ) noexcept` — エリアのコストを決める(距離に掛ける。1 未満は使わない。探索が最短を保てない)
- `void exclude( area_id area, bool on = true ) noexcept` — エリアを通らないようにする
- `float cost( area_id area ) const noexcept` — エリアのコスト
- `bool excluded( area_id area ) const noexcept` — エリアを通らない

### `ne::nav::path_link`(構造体)

```cpp
struct path_link
```

経路の中の off-mesh link(points[ corner ] から points[ corner + 1 ] へ渡る)

- `u32 corner = 0` — リンクの手前の角の番号
- `link_kind kind = link_kind::jump` — リンクの種類

### `ne::nav::nav_path`(構造体)

```cpp
struct nav_path
```

見つけた経路(角の並びとリンク)

- `std::vector<glm::vec3> points` — 始点(寄せた所)から終点(寄せた所)まで。見つからなければ空
- `std::vector<path_link> links` — 経路で渡る off-mesh link(points の順)
- `bool complete = false` — 終点まで届く(false なら、届く中で一番近い所まで)
- `bool found() const noexcept` — 経路が見つかった

### `ne::nav::raycast_hit`(構造体)

```cpp
struct raycast_hit
```

NavMesh の上のレイキャストの結果

- `bool hit = false` — 壁(NavMesh の端)に当たった
- `glm::vec3 position = glm::vec3( 0.0f )` — 当たった所(当たらなければ終点の真上の NavMesh の点)
- `glm::vec3 normal = glm::vec3( 0.0f )` — 当たった壁の向き(XZ)
- `float fraction = 1.0f` — 始点から終点のどこで当たったか(0〜1)

### `ne::nav::query_options`(構造体)

```cpp
struct query_options
```

問い合わせの設定

- `glm::vec3 search_extent = glm::vec3( 2.0f, 4.0f, 2.0f )` — 位置を NavMesh に寄せるときに探すボックスの半分の大きさ(m)
- `u32 max_nodes = 2048` — 探索で開く多角形の数の上限
- `u32 max_path_polygons = 512` — 経路の多角形の数の上限

### `ne::nav::nav_query`(クラス)

```cpp
class nav_query final
```

NavMesh への問い合わせ(Detour の dtNavMeshQuery を包む)

- `explicit nav_query( const nav_mesh& mesh, const query_options& options = {} )` — NavMesh と設定を受け取って作る
- `std::optional<glm::vec3> nearest_point( const glm::vec3& position, const query_filter& filter = {} )` — 一番近い NavMesh の上の点(無ければ nullopt)
- `nav_path find_path( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} )` — from から to への経路を探す
- `std::optional<raycast_hit> raycast( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} )` — NavMesh の上で始点から終点へまっすぐ進み、壁に当たるかを調べる(始点が NavMesh に無ければ無し)

<a id="ne-nav-nav_types-h"></a>

## `ne/nav/nav_types.h`

NavMesh の共通の型(ne::nav)。

- 座標はワールド(メートル、+Y が上)。タイルは XZ の平面を正方形に分けたもの(高さの方向には分けない)
- エリア: 三角形・多角形ごとの通り方の種類(0〜62)。0 は「通れない」。既定は ground(1)。名前は付けず番号で持つ(ゲームが意味を決める。query_filter でコストを付ける)
- エージェントの種類ごとに別の NavMesh を作る(半径・高さ・段差・坂が違うと、通れる所が違う)

### `ne::nav::agent_type`(構造体)

```cpp
struct agent_type
```

歩くエージェントの大きさと動ける範囲

- `std::string name = "default"` — エージェントの種類の名前
- `float radius = 0.4f` — エージェントの半径(メートル。壁からこれだけ離れて歩く)
- `float height = 1.8f` — エージェントの高さ(メートル。頭の上に要る空き)
- `float max_climb = 0.4f` — 上り下りできる段差の高さ(メートル)
- `float max_slope = 45.0f` — 歩ける坂の角度(度)

### `ne::nav::build_settings`(構造体)

```cpp
struct build_settings
```

作り方(細かさと速さの釣り合い)

- `float cell_size = 0.2f` — XZ のボクセルの大きさ(メートル。半径の半分くらい)
- `float cell_height = 0.1f` — Y のボクセルの大きさ(メートル)
- `u32 tile_size = 64` — タイルの 1 辺のセルの数(1 辺 = cell_size × tile_size メートル)
- `float max_edge_length = 12.0f` — 多角形の辺の長さの上限(メートル。0 で無し)
- `float max_simplification = 1.3f` — 輪郭を簡単にするときに外れてよい距離(セル)
- `u32 min_region_cells = 64` — これより小さい孤立した島は捨てる(セルの数)
- `u32 merge_region_cells = 400` — これより小さい領域は隣と合わせる(セルの数)
- `float detail_sample_distance = 6.0f` — 高さの詳細の見本の間隔(セル。0 で詳細を作らない)
- `float detail_max_error = 1.0f` — 高さの詳細が外れてよい距離(cell_height の倍)
- `bool dynamic_obstacles = false` — 動く障害物(nav_obstacle)で穴を開けられるようにする。タイルの中間データ(DetourTileCache の layer)も .nnav に持ち、読み込むときにそこからタイルを作る(高さの詳細は無い。.nnav は大きくなる)。tile_size + 外側の分は 255 セルまで
- `u32 max_obstacles = 256` — 同時に穴を開けられる障害物の数の上限

### `ne::nav::link_kind`(列挙)

```cpp
enum class link_kind : u8
```

off-mesh link(NavMesh の離れた所をつなぐ。跳ぶ・飛び降りる・梯子)の渡り方。ゲームがアニメーションを選ぶ

- `walk` — まっすぐ歩いて渡る
- `jump` — 放物線で跳んで渡る
- `climb` — まっすぐ渡る(はしご。歩く速さの半分)

### `ne::nav::off_mesh_link`(構造体)

```cpp
struct off_mesh_link
```

離れた 2 点をつなぐリンク

- `glm::vec3 start = glm::vec3( 0.0f )` — 始点(ワールド)
- `glm::vec3 end = glm::vec3( 0.0f )` — 終点
- `float radius = 0.5f` — リンクの端を、この半径の中の NavMesh につなぐ(m)
- `bool bidirectional = true` — 逆向きにも渡れる
- `area_id area = ground` — リンクのエリア(コストと除外は query_filter が決める)
- `link_kind kind = link_kind::jump` — リンクの種類

### `ne::nav::tile_coord`(構造体)

```cpp
struct tile_coord
```

タイルの位置

- `i32 x = 0` — タイルの x
- `i32 z = 0` — タイルの z

### 関数・定数・型の別名・マクロ

- `using area_id = u8` — エリアの番号
- `inline constexpr area_id not_walkable = 0` — 歩けないエリア
- `inline constexpr area_id ground = 1` — 地面のエリア
- `inline constexpr u32 area_count = 63` — エリアの番号の数(0〜62)
- `inline glm::vec3 link_point( const glm::vec3& from, const glm::vec3& to, link_kind kind, float t ) noexcept` — link を渡る途中の位置(t: 0 〜 1)。跳ぶときは放物線(高さは水平の距離の 1/4、0.3 m 以上 + 上る分)。crowd が動かし、デバッグ描画が描く

<a id="ne-nav-nav_world-h"></a>

## `ne/nav/nav_world.h`

シーンのナビゲーションをまとめて毎フレーム進める(app::nav_module が持ち、game のステージで update() を呼ぶ):

```cpp
nav::nav_world world;
world.update( registry, frame.delta_time, &jobs );   // 焼いた NavMesh(nav_mesh_settings::baked)で
nav::nav_query query( *world.mesh() );               // 障害物の穴を含む今の NavMesh
```

1. NavMesh: 焼いたもの(読み終わったもの)を使う。dynamic_obstacles ならコピーを作り(穴を開けるので)、それを使う。焼いたものが替われば作り直す(穴は開け直す)
2. 障害物(nav_obstacle): 置いた所から動かない(位置 obstacle_move_tolerance・向き 3° の中)まま carve_delay 秒たてば穴を開け、動けば穴を戻す。外したもの・消したものの穴も戻す。触れたタイルは 1 回に obstacle_tiles_per_update 枚ずつ作り直し、終われば群衆に知らせる(crowd::tiles_changed())。穴を開けていないもの(動いている・carve が false・NavMesh が dynamic でない)は、群衆が避ける円(obstacle_disc。ボックスは XZ の外接円)
3. 群衆(crowd)を進める

シーンを空にしたら clear() で状態を消す(焼いた NavMesh の参照・コピーと穴・障害物の記録・群衆の経路と探索。app::nav_module の clear_scene())。消さないと、捨てた NavMesh のアドレスに次のシーンの NavMesh が来たとき、前のコピーを使い続ける

### `ne::nav::nav_world_desc`(構造体)

```cpp
struct nav_world_desc
```

ナビゲーションのまとめの設定

- `crowd_desc crowd` — 群衆の設定
- `u32 obstacle_tiles_per_update = 4` — 1 回の update() で作り直す障害物のタイルの数の上限
- `float obstacle_move_tolerance = 0.05f` — 障害物が止まっているとみなす、位置のずれの上限(メートル)

### `ne::nav::nav_world`(クラス)

```cpp
class nav_world final
```

シーンのナビゲーションのまとめ(障害物の穴・群衆)

- `explicit nav_world( const nav_world_desc& desc = {} )` — 設定を受け取って作る
- `void update( entt::registry& registry, float delta_time, job::scheduler* jobs = nullptr )` — baked_nav_mesh( registry ) で見つけた焼いた NavMesh を使って進める
- `void update( entt::registry& registry, const nav_mesh* baked, float delta_time, job::scheduler* jobs = nullptr )` — 障害物の穴を開け直し、群衆を進める
- `void clear()` — 状態を全部消し、作ったときと同じにする(crowd() の参照はそのまま使える)。設定(nav_world_desc)は残す
- `const nav_mesh* mesh() const noexcept` — 今使っている NavMesh(障害物の穴を含む。無ければ nullptr)
- `nav::crowd& crowd() noexcept` — 群衆
- `u32 carved_obstacles() const noexcept` — 穴を開けている障害物の数
- `bool obstacles_up_to_date() const noexcept` — 穴の変化をすべてタイルに反映した

<a id="ne-nav-scene_input-h"></a>

## `ne/nav/scene_input.h`

シーンから NavMesh の入力を集める(エディタの「NavMesh を焼く」が使う)。

- 歩く面: 動かない物(physics::collider だけで rigid_body が無い。センサーは除く)の形。ボックス・球・カプセルは三角形にし、メッシュ(physics::mesh_shape)は変換済みの .nmesh を assets から読む(assets が無いか、読めなければ warnings に足して飛ばす)。トランスフォームはワールド(親をたどる)。形のスケールは物理と同じ(ボックスは軸ごと、球とカプセルは xyz の最大)
- 描画だけの物(当たり判定の無いメッシュ)は使わない(歩けない飾りを含めない)
- nav_modifier のボックスは volumes に、nav_link は links に(collect_links())

### 関数・定数・型の別名・マクロ

- `build_input collect_build_input( const entt::registry& registry, const asset::asset_database* assets = nullptr, std::vector<std::string>* warnings = nullptr )` — シーンから NavMesh の入力(三角形とエリアの範囲)を集める
- `std::vector<off_mesh_link> collect_links( const entt::registry& registry )` — シーンの nav_link(ワールド。終点のエンティティが無い・消えていれば end_offset)
