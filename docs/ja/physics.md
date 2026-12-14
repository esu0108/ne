# physics — 物理(Jolt Physics)

物理(Jolt Physics)。Jolt のヘッダーは外に出さず、`engine/src/physics` だけが読む。

- `physics::context` はプロセスに 1 つあり、Jolt の初期化と計算のスレッドを持つ(`context.h`)。
- `physics_world` はシーンごとに 1 つあり、simulation のステージで固定ステップで進めて、結果を transform に書き戻す(アプリでは `app::physics_module` が持つ)。
- 剛体・形・キャラクター・センサーはコンポーネントで書く(`components.h`)。レイキャストなどの問い合わせと接触のイベントは `collision.h`。
- 当たり判定の線は `debug_draw.h` で描ける(`physics_world` が無くてもよい)。

## ヘッダー

- [`ne/physics/collision.h`](#ne-physics-collision-h) — 衝突のレイヤー、問い合わせの結果、接触のイベント
- [`ne/physics/components.h`](#ne-physics-components-h) — 物理のコンポーネント
- [`ne/physics/context.h`](#ne-physics-context-h) — 物理の全体の状態(プロセスに 1 つ)
- [`ne/physics/debug_draw.h`](#ne-physics-debug_draw-h) — 当たり判定のデバッグ描画
- [`ne/physics/physics_world.h`](#ne-physics-physics_world-h) — 物理の世界(Jolt Physics。シーンごとに 1 つ)

<a id="ne-physics-collision-h"></a>

## `ne/physics/collision.h`

衝突のレイヤー、問い合わせ(レイキャストなど)の結果、接触のイベント。

### `ne::physics::layer_table`(クラス)

```cpp
class layer_table
```

レイヤーどうしの当たり方の表(対称)。既定はすべてのレイヤーどうしが当たる。動かない物体(static)どうしは、表に関係なく判定しない

- `constexpr layer_table()` — すべてのレイヤーどうしが当たる表を作る
- `constexpr void set_collides( layer a, layer b, bool on )` — レイヤー a と b が当たるかを決める(対称)
- `constexpr bool collides( layer a, layer b ) const noexcept` — レイヤー a と b が当たる
- `constexpr u16 mask( layer a ) const noexcept` — レイヤー a と当たるレイヤーのビット

### `ne::physics::query_filter`(構造体)

```cpp
struct query_filter
```

問い合わせの対象の絞り込み

- `u32 layers = all_layers` — 対象のレイヤー(layer_bit() の論理和)
- `entt::entity ignore = entt::null` — 除くエンティティ(自分自身など)

### `ne::physics::ray_hit`(構造体)

```cpp
struct ray_hit
```

レイキャストの結果

- `entt::entity entity = entt::null` — 当たったエンティティ
- `glm::vec3 position = glm::vec3( 0.0f )` — 当たった点(ワールド空間)
- `glm::vec3 normal = glm::vec3( 0.0f )` — 当たった面の法線(外向き、正規化済み)
- `float distance = 0.0f` — 始点からの距離(メートル)

### `ne::physics::shape_hit`(構造体)

```cpp
struct shape_hit
```

形を動かしたときの結果(physics_world::cast)

- `entt::entity entity = entt::null` — 当たったエンティティ
- `glm::vec3 position = glm::vec3( 0.0f )` — 当たった相手の表面の点(ワールド空間)
- `glm::vec3 normal = glm::vec3( 0.0f )` — 相手の面の法線(動かした形の側を向く)
- `float fraction = 0.0f` — 移動量のうち、当たるまでに進んだ割合(0〜1。0 は初めから重なっている)

### `ne::physics::contact_event_type`(列挙)

```cpp
enum class contact_event_type : u8
```

接触のイベント。collider::report_contacts が立っている物体を含む組だけを報告する。サブ形状(メッシュの三角形など)がいくつ触れていても、物体の組ごとに begin と end を1回ずつ出す。end のときは、エンティティがもう破棄されていることがある(registry.valid() で確認する)

- `begin` — 触れ始めた
- `end` — 離れた(どちらかの物体が消えたときも)

### `ne::physics::sensor_event_type`(列挙)

```cpp
enum class sensor_event_type : u8
```

センサー(collider::sensor)のイベント。ステップごとに形の中を調べ、入ったものと出たものを出す。中にあった物が消えたら、すぐ中から外し、exit を次の update() のイベントに入れる(other はもう破棄されている。registry.valid() で確認する)。センサー自身が消えたときは出さない

- `enter` — 中に入った
- `exit` — 中から出た(collider が外れた・消えたときも)

### `ne::physics::sensor_event`(構造体)

```cpp
struct sensor_event
```

センサーに入った・出たという知らせ

- `sensor_event_type type = sensor_event_type::enter` — 入ったか出たか
- `entt::entity sensor = entt::null` — センサーのエンティティ
- `entt::entity other = entt::null` — 入った・出たエンティティ

### `ne::physics::contact_event`(構造体)

```cpp
struct contact_event
```

物体どうしの接触の知らせ

- `contact_event_type type = contact_event_type::begin` — 接触の始まりか終わりか
- `entt::entity a = entt::null` — 接触した一方のエンティティ
- `entt::entity b = entt::null` — 接触したもう一方のエンティティ
- `glm::vec3 position = glm::vec3( 0.0f )` — begin のとき: 接触点(ワールド空間)
- `glm::vec3 normal = glm::vec3( 0.0f )` — begin のとき: 接触の法線(a から b の向き)
- `float approach_speed = 0.0f` — begin のとき: 近づく速さ(m/s。音の大きさなどに使う)

### 関数・定数・型の別名・マクロ

- `using layer = u8` — 衝突のレイヤー(collider::layer)。0〜max_layers-1。どのレイヤーどうしが当たるかは layer_table で決める。意味はゲームが決める(例: 0 = 既定、1 = プレイヤー、2 = 弾、3 = 当たり判定だけのもの)
- `inline constexpr u32 max_layers = 16` — レイヤーの数の上限
- `inline constexpr u32 all_layers = ( 1u << max_layers ) - 1u` — すべてのレイヤーのビット
- `inline constexpr u32 layer_bit( layer l )` — レイヤーのビット(1 << l)

<a id="ne-physics-components-h"></a>

## `ne/physics/components.h`

物理のコンポーネント。POD に近い形にし、処理は physics::physics_world に置く。

```cpp
collider だけ          : 動かない物体(static。地面や壁)
collider + rigid_body  : rigid_body::motion で kinematic(transform で動かす)か dynamic(物理で動く)
character_controller   : 歩くキャラクター(下の説明。collider は付けない)
```

物体(Jolt の body)は、physics_world::update() の初めに、collider を持つエンティティごとに作られる。位置・向きは transform から取り、形には transform のスケールを掛ける(ボックスは軸ごと、球は xyz の最大値、カプセルは scaled_capsule(): 半径に x・z の最大値、高さに y)。collider / rigid_body を書き換えたときは patch() か replace() を使う(物体を作り直す)。transform の扱い:

```cpp
static    : patch() すると、その位置へ移す(瞬間移動)
kinematic : patch() した位置を目標にし、次のステップで速度を付けて動かす(ぶつかった dynamic を押す)
dynamic   : 物理の結果を physics_world が書き戻す。patch() すると瞬間移動(速度はそのまま)
```

親を持つ(scene::set_parent())とき、トランスフォームはワールドのトランスフォーム(親をたどる)で扱う:

```cpp
static / kinematic : 親が動いてワールドのトランスフォームが変われば、物体も動かす(static は移す、kinematic は目標にする)
dynamic / キャラクター : 物理がワールドのトランスフォームを決め、親から見たローカルに直して書き戻す(親が動いても引きずられない)。
                      親のスケールが軸ごとに違うと、ローカルに直すときに誤差が出る(警告を1回出す)
```

### `ne::physics::box_shape`(構造体)

```cpp
struct box_shape
```

直方体(中心が原点)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — 大きさの半分(メートル。軸ごと)

### `ne::physics::sphere_shape`(構造体)

```cpp
struct sphere_shape
```

球(中心が原点)

- `float radius = 0.5f` — 半径(m)

### `ne::physics::capsule_shape`(構造体)

```cpp
struct capsule_shape
```

カプセル(ローカルの Y 軸に沿う。中心が原点)

- `float half_height = 0.5f` — 円柱の部分の高さの半分(メートル。両端の半球を含まない)
- `float radius = 0.25f` — 半径(m)

### `ne::physics::mesh_shape`(構造体)

```cpp
struct mesh_shape
```

三角形のメッシュ(変換済みの .nmesh。描画と同じアセットの GUID)。動かない物体と kinematic だけに使える(dynamic には使えない)。形は physics::context が GUID ごとに1回だけ非同期に作り、できるまで物体は作られない。問い合わせ(overlap / cast)の形には使えない

- `guid mesh` — メッシュのアセットの GUID

### `ne::physics::collider`(構造体)

```cpp
struct collider
```

当たり判定の形と表面の性質

- `physics::shape shape = box_shape{}` — 形
- `float friction = 0.5f` — 摩擦係数
- `float restitution = 0.0f` — 跳ね返りの係数(0: 跳ねない 〜 1: 完全に跳ねる)
- `physics::layer layer = 0` — 衝突のレイヤー(world_desc::layers で当たる組を決める)
- `bool report_contacts = false` — 接触のイベントを出す(physics_world::contact_events())
- `bool sensor = false` — 当たり判定だけの形(センサー・トリガー)。物体を押し返さず、レイキャストなどの問い合わせにも当たらない。形の中に入った・出た dynamic と kinematic の物体とキャラクター(static は数えない)を、physics_world::sensor_events() と sensor_overlaps() で知らせる。数えるのは、layer と当たるレイヤー(world_desc::layers)の物だけ。rigid_body は付けない(付けても使わない。動かすには transform を書く)。形はボックス・球・カプセル(メッシュは使えない)

### `ne::physics::motion_type`(列挙)

```cpp
enum class motion_type : u8
```

物体の動き方(動かない・kinematic・dynamic)

- `kinematic` — transform で動かす(力では動かない。当たった dynamic の物体は押す)
- `dynamic` — 重力と衝突で動く(物理が transform を決める)

### `ne::physics::rigid_body`(構造体)

```cpp
struct rigid_body
```

動く物体の性質(collider と一緒に付ける)

- `motion_type motion = motion_type::dynamic` — 動き方
- `float mass = 0.0f` — kg。0 なら形の体積と密度(1000 kg/m^3)から求める
- `float linear_damping = 0.05f` — 移動の減衰(空気抵抗)
- `float angular_damping = 0.05f` — 回転の減衰
- `float gravity_factor = 1.0f` — 重力に掛ける倍率(0 で重力を受けない)
- `bool continuous = false` — 速い物体のすり抜けを防ぐ(連続的な衝突判定。少し重い)
- `bool allow_sleeping = true` — 止まったら眠らせて計算を省く

### `ne::physics::character_controller`(構造体)

```cpp
struct character_controller
```

歩くキャラクター(Jolt の CharacterVirtual)。重力で落ち、段差を上り、急な坂では滑る。transform の位置が足元(カプセルの底)。向き(回転)は読まず書かない(ゲームが決める)。物理は位置だけを補間して書き戻す。transform を patch すると瞬間移動。形は立ったカプセルで、dynamic の物体を押せる。問い合わせ(レイキャストなど)にも当たる(同じ形の内側の物体を持つ)。この設定を patch するとキャラクターを作り直す(速度は失われる)。毎フレームの操作は character_input に書く

- `float height = 1.8f` — 背の高さ(足元から頭まで、メートル)
- `float radius = 0.3f` — カプセルの半径(m)
- `float max_slope = glm::radians( 50.0f )` — これより急な坂は登れずに滑る(ラジアン)
- `float step_height = 0.35f` — 自動で上る段差の高さ(メートル)
- `float mass = 70.0f` — 質量(kg。押した物体への力の計算に使う)
- `float max_push_force = 300.0f` — 物体を押す力の上限(N)
- `physics::layer layer = 0` — 当たり判定のレイヤー

### `ne::physics::character_input`(構造体)

```cpp
struct character_input
```

キャラクターへの操作。ゲームが毎フレーム直接書く(patch しなくてよい。シグナルを使わない)

- `glm::vec3 move_velocity = glm::vec3( 0.0f )` — 望む水平の速度(m/s。上下の成分は無視する)
- `bool jump = false` — 次のステップで、地面にいれば跳ぶ(使ったら物理が false に戻す)
- `float jump_speed = 5.0f` — 跳ぶときの上向きの速さ(m/s)

### `ne::physics::ground_state`(列挙)

```cpp
enum class ground_state : u8
```

キャラクターの足元の状態

- `on_ground` — 歩ける地面の上
- `on_steep_ground` — 急な坂の上(滑る)
- `not_supported` — 何かに触れているが、支えにならない
- `in_air` — 空中

### 関数・定数・型の別名・マクロ

- `inline capsule_shape scaled_capsule( const capsule_shape& capsule, const glm::vec3& scale ) noexcept` — スケールを掛けたカプセル(物体・デバッグ描画・NavMesh の入力が同じ規則を使う): 半径に |x|・|z| の最大値、高さに |y|
- `using shape = std::variant<box_shape, sphere_shape, capsule_shape, mesh_shape>` — 当たり判定の形(ボックス・球・カプセル・メッシュ)
- `void register_components( scene::component_registry& components )` — シーンのファイルに保存するコンポーネント(collider、rigid_body、character_controller)。character_input は毎フレームの操作なので保存しない

<a id="ne-physics-context-h"></a>

## `ne/physics/context.h`

物理の全体の状態(Jolt の初期化と、計算に使うスレッド)。プロセスに1つだけ作り、すべての physics_world が共有する。

```cpp
auto physics = physics::context::create().value();
auto world = physics::physics_world::create( *physics, scene ).value();
```

スレッドは Jolt 付属のスレッドプール(JPH::JobSystemThreadPool)。計算していない間は眠っている。ne::job(enkiTS)の上で動かすと、2000 個の物体が動き続けるシーンで 1 ステップの計算が 25〜35% 遅く、コードも複雑になるため、物理だけは専用のスレッドを使う。

メッシュコライダー(physics::mesh_shape)の形も、ここで GUID ごとに1回だけ作って共有する。変換済みの .nmesh(描画と同じアセット)から、頂点の位置とインデックスを読んで Jolt の MeshShape を作る。読み込みと形の作成はスレッドプールで非同期に行い、終わるまで物体は作られない(physics_world が待つ)。作った形は context を破棄するまで残る。

すべての physics_world より後に破棄する。

### `ne::physics::context_desc`(構造体)

```cpp
struct context_desc
```

物理の全体の状態を作る設定

- `u32 worker_threads = 0` — 計算に使うスレッドの数。0 なら論理コア数 - 2(ゲームスレッドと描画スレッドの分を空ける。最低 1)
- `const asset::asset_database* assets = nullptr` — メッシュコライダー: GUID からファイルを探す一覧と、読み込みに使うジョブシステム(どちらかが無ければメッシュコライダーは使えない)。どちらも context より長く生かす
- `job::scheduler* jobs = nullptr` — 計算に使うジョブシステム(nullptr なら物理のスレッドを自分で作る)

### `ne::physics::context`(クラス)

```cpp
class context final : non_copyable
```

物理の全体の状態(Jolt の初期化と計算のスレッド)。プロセスに 1 つ

- `static result<std::unique_ptr<context>> create( const context_desc& desc = {} )` — 物理の全体の状態を作る
- `u32 worker_threads() const` — 計算に使うスレッドの数

#### `impl`(構造体)

```cpp
struct impl
```

中身は engine/src/physics だけが知る(physics_world の実装がメッシュの形を問い合わせる)

<a id="ne-physics-debug_draw-h"></a>

## `ne/physics/debug_draw.h`

物理の当たり判定をデバッグ描画で見る(scene::debug_draw)。コンポーネントから描くので、physics_world が無くてもよい

### `ne::physics::collider_colors`(構造体)

```cpp
struct collider_colors
```

当たり判定の線の色(動き方ごと)

- `glm::vec4 static_body = scene::debug_color::gray` — 動かない物体の色
- `glm::vec4 kinematic = scene::debug_color::blue` — kinematic の物体の色
- `glm::vec4 dynamic = scene::debug_color::green` — dynamic の物体の色
- `glm::vec4 character = scene::debug_color::yellow` — キャラクターの色
- `glm::vec4 sensor = scene::debug_color::cyan` — センサーの色

### 関数・定数・型の別名・マクロ

- `void draw_colliders( const entt::registry& registry, scene::debug_draw& debug, const collider_colors& colors = {}, bool depth_test = true )` — collider(ボックス・球・カプセル。メッシュの形は描かない)と character_controller のカプセルを、transform のワールドのトランスフォームで描く(形に掛けるスケールは physics_world と同じ: ボックスは軸ごと、球は xyz の最大値、カプセルは scaled_capsule())

<a id="ne-physics-physics_world-h"></a>

## `ne/physics/physics_world.h`

物理の世界(Jolt Physics)。シーンごとに1つ持つ。Jolt のヘッダーはここに出さない(engine/src/physics だけが読む)。

```cpp
auto world = physics::physics_world::create( physics_context, scene ).value();   // physics::context は全体で1つ
physics::register_systems( runtime.schedule(), *world );   // simulation のステージで world->update( frame.simulation ) を呼ぶ
```

コンポーネントの変化の受け取り方: 変化はその場では物体に反映せず、記録だけする(シグナルの中で Jolt に触らない)。反映は apply_changes()(update() の初めにも呼ぶ)だけが行う。

| 変化                                   | 記録                     | 反映(apply_changes() の中の順)              |
| --- | --- | --- |
| transform の patch(親の付け替えも)    | 動いたもの               | 1. 瞬間移動(static / dynamic)、kinematic の目標、キャラクター。スケールが変われば作り直しへ |
| collider / rigid_body / character_controller の追加・変更・削除 | 作り直すもの | 2. 消してから作り直す(まとめて作り、まとめて消す) |
| エンティティや物体の削除               | (その場で後片付け)     | 3. 消す物体をまとめて消す                     |

patch した直後の body_pose() や問い合わせは、apply_changes() を呼ぶまで前のトランスフォームを見る。同じフレームの何回の patch も1回の反映にまとまる。

update() がすること:

1. apply_changes()(上の表)と、static / kinematic の子が親を追うこと
2. kinematic の目標(transform)へ向けて動かし、キャラクターを character_input で動かしながら、frame.steps 回だけ固定ステップで進める(Jolt の計算は physics::context のスレッドで並列に動く)
3. 動いている dynamic とキャラクターの transform に、前のステップと最後のステップの間を frame.alpha で補間した値を書く(patch)。止まった(眠った)物体は書かないので、シーンの差分にも出ない

ゲームスレッドだけが使う(シーンと同じ)。シーンより先に、physics::context より先に破棄する。

### `ne::physics::world_desc`(構造体)

```cpp
struct world_desc
```

物理の世界を作る設定

- `glm::vec3 gravity = glm::vec3( 0.0f, -9.81f, 0.0f )` — 重力(m/s²)
- `u32 max_bodies = 65536` — 物体の数の上限
- `u32 max_body_pairs = 65536` — 広域判定で重なっている物体の組の数の上限
- `u32 max_contact_constraints = 32768` — 接触の数の上限(超えた接触は無視し、警告をログに出す)
- `u32 collision_steps = 1` — 1 ステップの中で衝突判定を行う回数(速い物体が多いときに増やす)
- `u32 temp_allocator_bytes = 32u << 20` — ステップ中の一時メモリ(足りない分は malloc で確保する)
- `layer_table layers` — 衝突のレイヤーどうしの当たり方(既定はすべて当たる)

### `ne::physics::physics_statistics`(構造体)

```cpp
struct physics_statistics
```

update() の時間の内訳(reset_statistics() からの合計。ミリ秒)

- `u32 updates = 0` — update() を呼んだ回数
- `u32 steps = 0` — 進めた固定ステップの数
- `double apply_ms = 0.0` — コンポーネントの変化を物体に反映した時間(ミリ秒。物体の作成と削除)
- `double simulate_ms = 0.0` — ステップ: kinematic の移動、Jolt の計算、接触のイベント
- `double read_ms = 0.0` — ステップのうち、動いている物体のトランスフォームを読んだ時間(ミリ秒)
- `double write_ms = 0.0` — フレームごと: 補間したトランスフォームを transform に書き戻す
- `u64 written = 0` — 書き戻した transform の数(値が変わったもの)

### `ne::physics::physics_world`(クラス)

```cpp
class physics_world final : non_copyable
```

物理の世界。シーンの物理のコンポーネントから物体を作り、固定ステップで進めて transform に書き戻す

- `static result<std::unique_ptr<physics_world>> create( context& physics_context, scene::scene& target_scene, const world_desc& desc = {} )` — 物理の世界を作る(シーンの物理のコンポーネントを監視する)
- `~physics_world()` — 物体をすべて消す(シーンのエンティティとコンポーネントはそのまま)
- `void update( const scene::simulation_frame& frame )` — frame.steps 回だけ進め、動いた dynamic の transform を書き戻す(上の説明)。steps が 0 でも、コンポーネントの変化の反映と補間は行う
- `void apply_changes()` — 記録したコンポーネントの変化(上の表)を、すぐに物体に反映する(update() の初めにも行う)。作ったばかりのエンティティに速度を付けるとき、動かした直後に問い合わせるときなどに使う
- `void set_linear_velocity( entt::entity entity, const glm::vec3& velocity )` — --- 速度と力(dynamic の物体。無ければ何もしない / 0 を返す) ---
- `glm::vec3 linear_velocity( entt::entity entity ) const` — 物体の速度(m/s。物体が無ければ 0)
- `void add_impulse( entt::entity entity, const glm::vec3& impulse )` — 重心に力積を加える(N・s。dynamic の物体だけ)
- `std::optional<ray_hit> raycast( const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter = {} ) const` — origin から direction(正規化済み)へ max_distance まで、最初に当たる物体
- `void overlap( const shape& s, const scene::transform& pose, std::vector<entt::entity>& out, const query_filter& filter = {} ) const` — 形 s を pose に置いたとき重なる物体を out に入れる(out は先に空にする。同じ物体は1回だけ)
- `std::optional<shape_hit> cast( const shape& s, const scene::transform& start, const glm::vec3& displacement, const query_filter& filter = {} ) const` — 形 s を start から displacement だけ動かしたとき、最初に当たる物体
- `const std::vector<contact_event>& contact_events() const` — 直前の update() の間(全ステップ)に起きた接触のイベント。ステップの順、その中ではエンティティの番号の順
- `const std::vector<sensor_event>& sensor_events() const` — --- センサー(collider::sensor) ---直前の update() の間(全ステップ)のセンサーのイベント。ステップの順、その中ではセンサー → 相手のエンティティの番号の順
- `std::span<const entt::entity> sensor_overlaps( entt::entity sensor ) const` — センサーの中に今ある物(最後のステップの状態。エンティティの番号の順。センサーでなければ空)
- `ground_state character_ground( entt::entity entity ) const` — --- キャラクター(character_controller) ---足元の状態(キャラクターが無ければ in_air)。速度は linear_velocity() で読める
- `std::optional<scene::transform> body_pose( entt::entity entity ) const` — 物理の側の、最後のステップの位置と向き(物体が無ければ nullopt)。transform は補間した値なので、少し遅れる
- `const physics_statistics& statistics() const` — 計測値(物体の数・ステップの時間など)
- `void reset_statistics()` — 計測値を 0 に戻す
- `u32 body_count() const` — 今ある物体の数
- `u32 active_body_count() const` — 眠っていない(動いている)物体の数

### 関数・定数・型の別名・マクロ

- `void register_systems( scene::frame_schedule& schedule, physics_world& world )` — simulation のステージに world.update( frame.simulation ) を登録する(world は schedule.clear() まで生かしておく)
