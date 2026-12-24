# scene — シーン(ECS)

シーン(EnTT の `entt::registry`)と、標準のコンポーネント、1 フレームのステージ、シーンのファイル。ゲームスレッドで使う。

- **シーン**: `scene::scene` が registry を持ち、ワールドのトランスフォームと、描画に関わる変化(`scene_delta`)を記録する(`scene.h`)。コンポーネントは POD に近い形にし、処理はシステムに置く(`components.h`)。
- **親子**: 親子関係とワールドのトランスフォームは `hierarchy.h` の関数で変える。エンジンが値を決めるコンポーネント(`world_transform` など)は、ユーザーは読むだけ(`core/engine_component.h`)。
- **ステージ**: 1 フレームのステージの順(game → animation → simulation → secondary_animation → late_game → audio)はエンジンが決め、各ステージに関数を登録する(`frame_schedule.h`)。
- **保存**: シーンのファイル(`.nscene`。JSON)は、登録したコンポーネント(`component_registry`)と親子のつながりを保存する(`scene_file.h`)。プレハブは、元のシーンとのつながりを保ったまま置き、置いたものごとの上書きを持つ(`prefab.h`)。
- **時間**: 固定タイムステップの時計は `simulation.h`。
- **デバッグ描画**: 当たり判定・光の範囲などの線は `debug_draw.h`。

## ヘッダー

- [`ne/scene/camera.h`](#ne-scene-camera-h) — カメラと、カメラの操作(飛べるカメラ・三人称のカメラ)
- [`ne/scene/component_changes.h`](#ne-scene-component_changes-h) — コンポーネントが変わったエンティティを記録する
- [`ne/scene/component_key.h`](#ne-scene-component_key-h) — scene が持つコンポーネントを作る鍵
- [`ne/scene/component_registry.h`](#ne-scene-component_registry-h) — シーンのファイルに保存するコンポーネントの一覧
- [`ne/scene/components.h`](#ne-scene-components-h) — シーンの標準のコンポーネント
- [`ne/scene/ddgi_mode.h`](#ne-scene-ddgi_mode-h) — DDGI のボリュームの更新のしかた
- [`ne/scene/debug_draw.h`](#ne-scene-debug_draw-h) — デバッグ描画(線で形を描く)
- [`ne/scene/entity_set.h`](#ne-scene-entity_set-h) — エンティティの集まりの使い方
- [`ne/scene/entity_state.h`](#ne-scene-entity_state-h) — 1 つのエンティティの中身のコピーと復元(元に戻す)
- [`ne/scene/frame_schedule.h`](#ne-scene-frame_schedule-h) — 1 フレームのステージ
- [`ne/scene/hierarchy.h`](#ne-scene-hierarchy-h) — 親子関係とワールドのトランスフォーム
- [`ne/scene/particle_types.h`](#ne-scene-particle_types-h) — GPU パーティクルの設定の列挙型
- [`ne/scene/prefab.h`](#ne-scene-prefab-h) — プレハブのインスタンス
- [`ne/scene/scene.h`](#ne-scene-scene-h) — シーン(entt::registry と描画の変化の記録)
- [`ne/scene/scene_file.h`](#ne-scene-scene_file-h) — シーンのファイル(JSON)
- [`ne/scene/simulation.h`](#ne-scene-simulation-h) — シミュレーションの時間(固定タイムステップ)

<a id="ne-scene-camera-h"></a>

## `ne/scene/camera.h`

カメラのコンポーネントと、自由に飛べるカメラの操作(fly_camera)、物を追って周りを回る三人称のカメラ(third_person_camera)、地面の上の点を見下ろして動かすカメラ(strategy_camera)。

カメラは transform(位置と向き。スケールは使わない)と camera(レンズ)を持つエンティティ。-Z 方向を向き、+Y が上。描画には、ゲームスレッドでビュー行列とレンズを取り出してフレームパケットで渡す(常駐描画シーンの差分には入らない)。

### `ne::scene::camera`(構造体)

```cpp
struct camera
```

レンズ。射影は reversed-Z・遠方無限(ne::math::perspective_reversed_z)。ぼけ(被写界深度)は薄いレンズとして扱う: 焦点距離は縦の画角とセンサーの高さから決まり、ぼけの大きさは焦点距離の 2 乗に比例し F値に反比例する(広角ではほとんどぼけない)。描くのは描画の機能 ne.depth_of_field

- `float vertical_fov = glm::radians( 50.0f )` — 縦の画角(ラジアン)
- `float near_plane = 0.1f` — 近い面までの距離(メートル。これより近い物は描かない)
- `float focus_distance = 10.0f` — ピントの距離(メートル)
- `float f_stop = 0.0f` — F値。0 ならピンホール(どこにもピントが合い、ぼけない)
- `float sensor_height = 0.024f` — センサーの高さ(メートル。35mm 判は 0.024)
- `glm::mat4 projection( float aspect ) const` — 射影行列(aspect は幅 ÷ 高さ)

### `ne::scene::camera_ray`(構造体)

```cpp
struct camera_ray
```

光線(direction は長さ 1)

- `glm::vec3 origin = glm::vec3( 0.0f )`
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )`

### `ne::scene::fly_camera`(構造体)

```cpp
struct fly_camera
```

自由に飛べるカメラ。操作の量(fly_camera_input)で動かす。キーとマウスの割り当ては scene の外(app::fly_camera_input_from(): 右ドラッグで視点、W A S D / E Q で移動、Shift で速く、ホイールで速さ)。向きは yaw(ワールドの Y 軸まわり)と pitch(ローカルの X 軸まわり)で持ち、ロールは無い

- `float yaw = 0.0f` — 左右の向き(ヨー。ラジアン。0 で -Z を向く)
- `float pitch = 0.0f` — 上下の向き(ピッチ。ラジアン。正で上を向く)
- `float move_speed = 5.0f` — 動く速さ(メートル / 秒)
- `float fast_multiplier = 4.0f` — Shift を押している間に、速さに掛ける倍率
- `float look_sensitivity = 0.0025f` — マウスの移動量 1 あたりの回転(ラジアン)
- `float wheel_step = 1.2f` — ホイール 1 ノッチで速さに掛ける倍率
- `static fly_camera looking_at( const glm::vec3& eye, const glm::vec3& target )` — eye から target を向く向きにする
- `glm::quat rotation() const` — 今の向き(ヨーとピッチから)

### `ne::scene::fly_camera_input`(構造体)

```cpp
struct fly_camera_input
```

fly_camera を動かす操作の量(1 フレーム分)

- `glm::vec2 look = glm::vec2( 0.0f )` — 向きを変える量(右・下が正。look_sensitivity を掛けて回す)
- `glm::vec3 move = glm::vec3( 0.0f )` — x: 右、y: 上(ワールドの上下)、z: 後ろ(カメラの向きで。各 -1〜1。長さが 1 を超えたら 1 にする)
- `float speed_steps = 0.0f` — 移動の速さを変える段数(1 で wheel_step 倍)
- `bool fast = false` — 速く動く(速さに fast_multiplier を掛ける)

### `ne::scene::third_person_camera`(構造体)

```cpp
struct third_person_camera
```

物を追い、その周りを回る三人称のカメラ。カメラのエンティティ(transform + camera)に付け、update_third_person_cameras() で動かす。見る点は target のワールドの位置 + target_offset。そこから肩の横(shoulder_offset)へずらした所を中心に、yaw・pitch の向きで distance だけ後ろに置き、中心の方を向く。間に物があれば(camera_obstruction)手前に寄り、無くなれば滑らかに戻る。向きは yaw(ワールドの Y 軸まわり)と pitch(正で上を向く。カメラは下がる)で持ち、ロールは無い

- `entt::entity target = entt::null` — 追うもの(transform を持つ。子でもワールドの位置を追う)
- `glm::vec3 target_offset = glm::vec3( 0.0f, 1.5f, 0.0f )` — 見る点の、追うものからのずれ(ワールドの向き。追うものの回転に依らない)
- `float shoulder_offset = 0.0f` — 中心をカメラの右へずらす量(肩越し。メートル)
- `float distance = 4.0f` — 中心からカメラまでの距離(メートル。ズームで変わる)
- `float min_distance = 1.0f` — 近づける距離の下限(m)
- `float max_distance = 10.0f` — 離れる距離の上限(m)
- `float yaw = 0.0f` — ラジアン。0 で -Z を向く(カメラは中心の +Z 側)
- `float pitch = glm::radians( -15.0f )` — 上下の向き(ピッチ。ラジアン。負で見下ろす)
- `float min_pitch = glm::radians( -60.0f )` — 見下ろす角度の下限(ラジアン)
- `float max_pitch = glm::radians( 70.0f )` — 見上げる角度の上限(ラジアン)
- `float look_sensitivity = 0.0025f` — マウスの移動量 1 あたりの回転(ラジアン)
- `float stick_speed = glm::radians( 180.0f )` — スティックを倒しきったときの回転の速さ(ラジアン / 秒)
- `float zoom_step = 1.15f` — ズーム 1 段で距離を割る(寄る)・掛ける(引く)倍率
- `float follow_sharpness = 0.0f` — 見る点が追いつく速さ(1 / 秒。0 ならすぐ。大きいほど速い)
- `float collision_radius = 0.2f` — 間の物を調べる球の半径(メートル)
- `bool avoid_obstacles = true` — 間に物があれば手前に寄る
- `glm::vec3 focus = glm::vec3( 0.0f )` — 動かしている間の状態(保存しない) 今の見る点
- `float current_distance = 0.0f` — 今の距離(間の物で寄った後の値)
- `bool tracking = false` — focus と current_distance が決まっている(追うものが変わったら false にする)
- `glm::quat rotation() const` — 今の向き(ヨーとピッチから)

### `ne::scene::third_person_camera_input`(構造体)

```cpp
struct third_person_camera_input
```

third_person_camera を動かす操作の量(1 フレーム分)

- `glm::vec2 look = glm::vec2( 0.0f )` — マウスで回す量(右・下が正。look_sensitivity を掛ける)
- `glm::vec2 turn = glm::vec2( 0.0f )` — スティックで回す量(右・上が正。-1〜1。stick_speed × 秒を掛ける)
- `float zoom = 0.0f` — ズームの段数(正で寄る。ホイールを奥へ回すと正)

### `ne::scene::strategy_camera`(構造体)

```cpp
struct strategy_camera
```

地面の上の点(見る点)を斜め上から見下ろすカメラ。カメラのエンティティ(transform + camera)に付け、update_strategy_cameras() で動かす。見る点を水平に動かし(画面の向きで)、見る点の周りを回し、近づける・離す。見る点の高さは地面(strategy_camera_ground)に滑らかに合わせ、カメラは地面より clearance 以上高くする。向きは yaw(ワールドの Y 軸まわり)と pitch(負で見下ろす)で持ち、ロールは無い

- `glm::vec3 focus = glm::vec3( 0.0f )` — 見る点(ワールド。y は地面に合わせる)
- `float yaw = 0.0f` — ラジアン。0 で -Z を向く(カメラは見る点の +Z 側)
- `float pitch = glm::radians( -50.0f )` — 上下の向き(ラジアン。負で見下ろす)
- `float min_pitch = glm::radians( -88.0f )`
- `float max_pitch = glm::radians( -10.0f )`
- `float distance = 600.0f` — 見る点からカメラまでの距離(メートル。ズームで変わる)
- `float min_distance = 30.0f`
- `float max_distance = 6000.0f`
- `float zoom_step = 1.2f` — ズーム 1 段で距離を割る(寄る)・掛ける(引く)倍率
- `float pan_speed = 1.0f` — 見る点を動かす速さ(距離 × これ メートル / 秒。遠いほど速い)
- `float drag_scale = 1.0f` — ドラッグで動かす量(画面の高さ分のドラッグで、見えている地面の高さ分 × これ)
- `float rotate_speed = glm::radians( 90.0f )` — キーで回す速さ(ラジアン / 秒)
- `float look_sensitivity = 0.004f` — マウスの移動量 1 あたりの回転(ラジアン)
- `float sharpness = 12.0f` — 距離と見る点の高さが目標に追いつく速さ(1 / 秒。0 ならすぐ)
- `float clearance = 5.0f` — カメラを地面からこれだけ上に保つ(メートル)
- `glm::vec2 bounds_min = glm::vec2( -1.0e9f )` — 見る点を動かせる範囲(ワールドの x, z)
- `glm::vec2 bounds_max = glm::vec2( 1.0e9f )`
- `float current_distance = 0.0f` — 動かしている間の状態(保存しない) 滑らかに追いついている距離
- `bool tracking = false` — current_distance と focus の高さが決まっている(置き直したら false にする)
- `glm::quat rotation() const`

### `ne::scene::strategy_camera_input`(構造体)

```cpp
struct strategy_camera_input
```

strategy_camera を動かす操作の量(1 フレーム分)

- `glm::vec2 pan = glm::vec2( 0.0f )` — 見る点を動かす向き(x: 右、y: 奥。-1〜1。pan_speed × 距離 × 秒を掛ける)
- `glm::vec2 drag = glm::vec2( 0.0f )` — 地面をつかんで動かすマウスの移動量(物理ピクセル。右・下が正。地面がマウスについてくる向き)
- `glm::vec2 look = glm::vec2( 0.0f )` — マウスで回す量(右・下が正。look_sensitivity を掛ける)
- `float rotate = 0.0f` — キーで回す向き(正で右回り。rotate_speed × 秒を掛ける)
- `float zoom = 0.0f` — ズームの段数(正で寄る)
- `float viewport_height = 0.0f` — 画面の高さ(物理ピクセル。drag に使う。0 なら drag は効かない)

### 関数・定数・型の別名・マクロ

- `glm::mat4 view_matrix( const transform& t )` — ワールド → ビュー(transform の位置と回転の逆。スケールは無視する)
- `camera_ray screen_ray( const camera& lens, const transform& t, glm::vec2 point, glm::vec2 viewport )` — 画面の点 point(物理ピクセル。左上が原点)を通る光線。viewport は画面の大きさ、t はカメラのワールドの位置と向き(マウスで物や地面を指す。始まりはカメラの位置)
- `bool move_fly_camera( fly_camera& fly, transform& t, const fly_camera_input& input, float delta_time )` — 1 つのカメラを操作の量で動かす(エンティティでないカメラにも使える。エディタの視点など)。位置か向きが変われば true
- `void update_fly_cameras( entt::registry& registry, const fly_camera_input& input, float delta_time )` — fly_camera を持つカメラを操作の量で動かし(move_fly_camera())、変わったものだけ transform を patch する
- `using camera_obstruction = std::function<float( const glm::vec3& from, const glm::vec3& to, float radius, entt::entity ignore )>` — 中心(from)からカメラの場所(to)へ半径 radius の球を動かしたとき、進める割合(0〜1。何も無ければ 1)。ignore(追うもの)には当たらない。物理の球のキャストで作る(app::physics_module::camera_obstruction())。scene は物理を知らないので関数で受け取る
- `bool move_third_person_camera( third_person_camera& orbit, transform& t, const glm::vec3& target_position, const third_person_camera_input& input, float delta_time, const camera_obstruction& obstruction = {} )` — 1 つのカメラを動かす(target_position は見る点の元になるワールドの位置)。t はワールドの位置と向きを書く。変われば true
- `void update_third_person_cameras( entt::registry& registry, const third_person_camera_input& input, float delta_time, const camera_obstruction& obstruction = {} )` — third_person_camera を持つカメラを動かし(move_third_person_camera())、変わったものだけ transform を patch する。追うものがいない・transform を持たないカメラは動かさない。カメラに親があれば、親から見た位置と向きにする
- `glm::vec3 camera_relative_move( const third_person_camera& orbit, const glm::vec2& move )` — 移動の入力(x: 右、y: 前。-1〜1)を、カメラの水平の向きでのワールドの向きにする(長さは 1 まで)。キャラクターの速さを掛けて physics::character_input::move_velocity に使う
- `using strategy_camera_ground = std::function<float( glm::vec2 world_xz )>` — ワールドの x, z の地面の高さ(見る点の高さとカメラが潜らないことに使う)。scene は地面の形を知らないので、ゲームが関数で渡す。空なら高さ 0 の平らな地面
- `bool move_strategy_camera( strategy_camera& view, transform& t, const strategy_camera_input& input, float delta_time, float vertical_fov, const strategy_camera_ground& ground = {} )` — 1 つのカメラを動かす。t はワールドの位置と向きを書く。vertical_fov は drag の量を決めるカメラの縦の画角。変われば true
- `void update_strategy_cameras( entt::registry& registry, const strategy_camera_input& input, float delta_time, const strategy_camera_ground& ground = {} )` — strategy_camera を持つカメラを動かし(move_strategy_camera())、変わったものだけ transform を patch する(親の無いカメラだけ)

<a id="ne-scene-component_changes-h"></a>

## `ne/scene/component_changes.h`

登録したコンポーネント(component_registry)の付け外しと patch で、変わったエンティティを記録する。エディタが「表示している値を求め直すか」を決めるのに使う(毎フレーム比べずに、変わったときだけ求め直す)。

```cpp
scene::component_changes changes( registry, components );
...                                  // ゲームのコード・ギズモ・物理の書き戻しなどが patch する
if( changes.contains( e ) ) { ... }  // e が変わった(消えたものも入る)
changes.clear();
```

- 直接書いて patch しなかった値は記録されない(エンジンの決まりどおり、書いたら patch で知らせる)
- registry はこれより長く生きること(破棄のときに接続を外す)。登録はこれを作る前に済ませる

### `ne::scene::component_changes`(クラス)

```cpp
class component_changes : non_copyable
```

登録したコンポーネントの付け外しと patch で、変わったエンティティを記録する

- `component_changes( entt::registry& registry, const component_registry& components )` — registry のシグナルにつなぐ
- `bool empty() const noexcept` — 変わったエンティティが無い
- `bool contains( entt::entity e ) const noexcept` — e が変わった
- `const change_set& entities() const noexcept` — 変わったエンティティ
- `void clear() noexcept` — 記録を空にする

<a id="ne-scene-component_key-h"></a>

## `ne/scene/component_key.h`

scene が持つコンポーネント(hierarchy、world_transform、prefab_part、prefab_attachment、file_id)を作る鍵。書くのは scene の実装の中のエントリポイントだけ(engine/src/scene/component_access.h。決まりは ne/core/engine_component.h)

<a id="ne-scene-component_registry-h"></a>

## `ne/scene/component_registry.h`

シーンのファイルに保存するコンポーネントの一覧。型の情報(reflect::type_registry)と、registry への読み書きを持つ。

```cpp
scene::component_registry components;
scene::register_components( components );     // scene の標準のコンポーネント
anim::register_components( components );      // ほかのモジュールも同じ形で登録する(physics、audio)
components.component<my_health>( "my_health" ).field<&my_health::value>( "value" );   // ゲームのコンポーネント
components.component<my_sound_zone>( "my_sound_zone", { .marker = true } );            // 形の無いもの(エディタがマークで選ぶ)
```

登録したコンポーネントだけが保存される。実行中にだけある状態(world_transform、pose、物理や音の内部の状態など)は登録しない。登録はゲームスレッドで起動のときに行う(app::runtime::components() が scene・anim・audio の分を登録済み)。

### `ne::scene::component_traits`(構造体)

```cpp
struct component_traits
```

コンポーネントの性質(使う側が読む。保存の形は変えない)

- `bool marker = false` — 形(メッシュ)の無い、場所だけのもの(光、カメラ、音)。これを持つエンティティは、エディタが画面の上のマークで選べる

### `ne::scene::component_info`(構造体)

```cpp
struct component_info
```

登録したコンポーネント 1 つの情報

- `std::string_view name` — ファイルに書く名前
- `const reflect::type_info* type = nullptr` — 型の情報
- `component_traits traits` — 性質(保存するか・インスペクタに出すかなど)
- `const void* ( *find )( const entt::registry& registry, entt::entity e ) = nullptr` — e が持っていればその値、無ければ nullptr
- `void ( *assign )( entt::registry& registry, entt::entity e, function_ref<void( void* value )> fill ) = nullptr` — 既定の値を fill で書き換えてから e に付ける(既にあれば置き換える。シグナルは付けた後に1回だけ)
- `void* ( *get )( entt::registry& registry, entt::entity e ) = nullptr` — 書き換えられる値(無ければ nullptr)。直接書いたら touch() で知らせる
- `void ( *touch )( entt::registry& registry, entt::entity e ) = nullptr` — 書き換えたことを知らせる(registry.patch() と同じシグナル。物理の作り直しなどが走る)
- `void ( *remove )( entt::registry& registry, entt::entity e ) = nullptr` — エンティティから外す関数
- `void ( *watch )( entt::registry& registry, change_set& changed, std::vector<entt::scoped_connection>& connections ) = nullptr` — 付け外しと patch のシグナルで、エンティティを changed に記録する接続を connections に足す(component_changes が使う)

### `ne::scene::component_registry`(クラス)

```cpp
class component_registry : non_copyable
```

シーンのファイルに保存するコンポーネントの一覧

- `component_registry()` — 標準のコンポーネントを登録して作る
- `reflect::type_registry& types() noexcept` — 型の情報の表
- `const reflect::type_registry& types() const noexcept` — 型の情報の表
- `template <class T> reflect::struct_builder<T> component( std::string_view name, component_traits traits = {} )` — T を構造体の型として登録し、コンポーネントの一覧に加える。項目は返り値に並べる
- `std::span<const component_info> components() const noexcept` — 登録した順(ファイルにもこの順で書く)
- `const component_info* find( std::string_view name ) const noexcept` — 名前のコンポーネントを探す(無ければ nullptr)

### 関数・定数・型の別名・マクロ

- `inline constexpr std::string_view material_slots = "material_slots"` — mesh_renderer::materials: メッシュのマテリアルのスロットの数だけフィールドを出す(増やせない。空のフィールドは既定のマテリアル)
- `inline constexpr std::string_view asset_id_prefix = "asset_id:"` — guid の項目: その種類のアセット(asset_entry::type)を選ぶフィールド(一覧・ドラッグ・外す。保存は GUID のまま)。"asset_id:<種類>"
- `inline constexpr std::string_view mesh_asset_id = "asset_id:mesh"` — インスペクタのフィールドの種類: メッシュのアセット
- `inline constexpr std::string_view color = "color"` — vec3・vec4 の色(線形 0〜1。vec4 は不透明度付き): 色見本(押すと色を選ぶポップアップ)
- `inline constexpr std::string_view hdr_color = "hdr_color"` — vec3 の明るさのある色(1 を超えてよい。発光など): 色見本と「強さ」のフィールド(値 = 色 × 強さ。色は一番明るい成分を 1 にしたもの)
- `inline constexpr std::string_view range_prefix = "range:"` — float の範囲: スライダーと数のフィールド。"range:<最小>:<最大>"
- `inline constexpr std::string_view unit_range = "range:0:1"` — インスペクタのフィールドの種類: 0〜1 の範囲
- `void register_components( component_registry& components )` — scene の標準のコンポーネント: name、transform、mesh_renderer、morph_weights、光(directional / point / spot / ambient)、camera、fly_camera。mesh_renderer のメッシュを読む関数は app::runtime が登録する(types().asset_loader())

<a id="ne-scene-components-h"></a>

## `ne/scene/components.h`

シーンの標準コンポーネント。POD に近い形にし、処理は system 側に置く。

### `ne::scene::entity_name`(構造体)

```cpp
struct entity_name
```

エンティティの名前(シーンのファイルと、値を見るツールに出す。エンジンは名前で探さない)

- `std::string value` — エンティティの名前

### `ne::scene::transform`(構造体)

```cpp
struct transform
```

位置・回転・スケール。親から見たトランスフォーム(親が無ければワールド空間。親子は ne/scene/hierarchy.h)。書き換えるときは registry.patch<transform>() か replace() を使う(差分更新の検出に必要)。

- `glm::vec3 position = glm::vec3( 0.0f )` — 位置
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — 回転
- `glm::vec3 scale = glm::vec3( 1.0f )` — 拡大(軸ごとの倍率)
- `glm::mat4 matrix() const` — 位置・回転・拡大をまとめた行列

### `ne::scene::mesh_renderer`(構造体)

```cpp
struct mesh_renderer
```

メッシュを描画する。materials はメッシュのマテリアルのスロットごとのマテリアル(.nmat。render::material_assets。スロットの順 = gpu_mesh::material_slots)。空のフィールド・足りない分はメッシュの既定のマテリアル(モデルのメタファイルの material.<スロット>。gpu_mesh::default_materials)、それも無い・読めなかったものはエンジンの既定のマテリアル。メッシュとマテリアルへの強参照を持つ。どれかが読み込み中なら描かれない

- `asset::asset<render::gpu_mesh> mesh` — メッシュ
- `std::vector<asset::asset<render::gpu_material>> materials` — マテリアルのスロットごとのマテリアル(空ならメッシュの既定)
- `bool cast_shadows = true` — 影を落とす(シャドウマップに描く)
- `bool static_object = false` — 動かないもの(建物・地形など。GBuffer のフラグとライトマップに使う)
- `bool ground = false` — 地面として扱うもの(道・土台など。地形に重ねて描くグリッドと範囲の強調を、この上にも描く。terrain::terrain_overlay)
- `float lightmap_scale = 1.0f` — ライトマップのテクセル密度に掛ける(0 ならライトマップを使わない)。static_object でライトマップの UV のあるメッシュだけ

### `ne::scene::morph_weights`(構造体)

```cpp
struct morph_weights
```

ブレンドシェイプの重み(メッシュのターゲットの順。名前からの番号は render::gpu_mesh::find_morph_target())。値の無いターゲットと範囲の外のターゲットは、メッシュの既定の重み(このコンポーネントが無ければ既定の形)。anim::animation_world がクリップの重みを書く(書いた後に上書きしてよい)。描画へは anim::extract_deformations() が毎フレーム送る

- `std::vector<std::optional<float>> weights` — ターゲットごとの重み(nullopt ならメッシュの既定)
- `void set( std::size_t target, float amount )` — target の重みを書く
- `void reset( std::size_t target ) noexcept` — 既定の重みに戻す
- `std::optional<float> weight( std::size_t target ) const noexcept` — target の重み(書いていなければ nullopt)

### `ne::scene::directional_light`(構造体)

```cpp
struct directional_light
```

平行光源(太陽)。向きは world_transform の前(-Z)。描画が使うのは最初の1つ(app::lighting_from())

- `glm::vec3 color = glm::vec3( 1.0f )` — 光の色(線形 RGB)
- `float illuminance = 8.0f` — 照度(color に掛ける。lux)

### `ne::scene::point_light`(構造体)

```cpp
struct point_light
```

点光源。位置は world_transform。減衰は逆二乗に窓を掛け、range で 0 になる

- `glm::vec3 color = glm::vec3( 1.0f )` — 光の色(線形 RGB)
- `float intensity = 10.0f` — 光度(color に掛ける。距離 d での照度 = intensity / d²)
- `float range = 10.0f` — 光の届く距離(メートル。ここで光が 0 になる)
- `bool cast_shadows = false` — 影を落とす(ne.local_shadows。描く光の数には上限がある)

### `ne::scene::spot_light`(構造体)

```cpp
struct spot_light
```

スポットライト。位置と向き(-Z)は world_transform。角度は半角(ラジアン)。inner_angle から outer_angle で 0 へ落ちる

- `glm::vec3 color = glm::vec3( 1.0f )` — 色(線形)
- `float intensity = 10.0f` — 強さ(カンデラ)
- `float range = 10.0f` — 届く距離(m)
- `float inner_angle = 0.35f` — 内側の角(半角、ラジアン。約 20 度。ここまでは光が弱まらない)
- `float outer_angle = 0.5f` — 外側の角(半角、ラジアン。約 29 度。ここで光が 0 になる)
- `bool cast_shadows = false` — 影を落とす

### `ne::scene::ambient_light`(構造体)

```cpp
struct ambient_light
```

一定の環境光(上と下から。描画が使うのは最初の1つ)。environment_light があればそちらを使う

- `glm::vec3 sky = glm::vec3( 0.30f, 0.34f, 0.40f )` — 上(空)からの環境光の放射輝度(線形 RGB)
- `glm::vec3 ground = glm::vec3( 0.10f, 0.09f, 0.08f )` — 下(地面)からの環境光の放射輝度(線形 RGB)

### `ne::scene::environment_light`(構造体)

```cpp
struct environment_light
```

環境マップによる環境光(IBL)と背景(描画が使うのは最初の1つ。読み込み中は ambient_light)。環境は render::environment_assets::load() で取得する(.nibl。ne/render/environment.h)。向きはエンティティの transform によらず rotation だけ(シーンのどこに置いてもよい)。背景には別の環境を使える(background。空なら environment を背景にも描く)

- `asset::asset<render::gpu_environment> environment` — 環境マップ
- `float intensity = 1.0f` — ディフューズ・スペキュラに掛ける(background が空なら背景にも)
- `float rotation = 0.0f` — Y 軸の周りに回す角度(ラジアン。上から見て反時計回り)
- `asset::asset<render::gpu_environment> background` — 背景(何も描かれていない所)に描く環境。空なら environment
- `float background_intensity = 1.0f` — 背景の明るさの倍率
- `float background_rotation = 0.0f` — 背景の回転(ラジアン。Y 軸の周り)

### `ne::scene::environment_capture`(構造体)

```cpp
struct environment_capture
```

環境マップを撮る所(位置は transform)。エディタの「ライティング → 環境マップを作る」が、ここから 6 面をシーンのパネルのパイプラインで描き(ポストプロセスの手前の HDR)、.hdr にして environment に入れる(file が空ならシーンの隣の<シーン>_<エンティティの名前>.hdr に決める)(同じエンティティに environment_light があれば、その environment にも)。render/environment_capture.h

- `u32 face_size = 256` — 面の一辺(16〜2048。パノラマは 4 倍 × 2 倍)
- `float near_plane = 0.1f` — 撮るときの近い面までの距離(メートル)
- `std::string file` — 撮ったファイル(元のアセットのフォルダからの相対)。初めて撮るときに決め、次からはここへ書き直す
- `asset::asset<render::gpu_environment> environment` — 撮って作った環境(environment_light にも入れる)

### `ne::scene::lightmaps`(構造体)

```cpp
struct lightmaps
```

ライトマップ(静的な物の間接光。シーンに 1 つ。描画が使うのは最初の 1 つ)。ベイクの設定と結果を持つ。静的な物(mesh_renderer::static_object で、メッシュにライトマップの UV があるもの)に、アトラスの領域を texels_per_meter から決めて割り当てる(ne/render/lightmap_atlas.h)。割り当ては各エンティティの lightmap_instance、ベイクした結果は data(.nlmap。render::lightmap_assets で取得する)

- `float texels_per_meter = 10.0f` — 1 m あたりのテクセルの数
- `u32 page_resolution = 1024` — ページ(テクスチャ)の 1 辺(page_size は EnTT の名前と重なるので使わない)
- `asset::asset<render::gpu_lightmap> data` — ベイクの結果
- `bool enabled = true` — 使う

### `ne::scene::lightmap_instance`(構造体)

```cpp
struct lightmap_instance
```

ライトマップの割り当て(ベイクが書く)。メッシュのライトマップの UV → ページの UV は uv * scale_offset.xy + scale_offset.zw

- `u32 page = 0` — ページの番号
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — メッシュのライトマップの UV → ページの UV の倍率(xy)とずれ(zw)

### `ne::scene::ddgi_volume`(構造体)

```cpp
struct ddgi_volume
```

DDGI のボリューム(ディフューズの間接光。ne/render/ddgi.h)。ボリュームはエンティティのローカルの [-size/2, size/2]。プローブの間隔は自動(GPU のバッファを最大まで使うように、すべてのボリュームから 1 つ決める)。描画が使うのは max_ddgi_volumes 個まで。probes はインデックス(.nddgi。render::ddgi_assets で取得する)。空か、ボリュームの配置・大きさ・数がファイルと違えば実行中に GPU でベイクする(ne.ddgi)。その後は静的な物が足された・消された・動いたときだけ近くを描き直す。広いボリュームはカメラの近くのブリック(4³ のプローブ)だけを読み込んで使う。mode は ne/scene/ddgi_mode.h

- `glm::vec3 size = glm::vec3( 8.0f, 4.0f, 8.0f )` — ボリュームの大きさ(m。ローカル)
- `ddgi_mode mode = ddgi_mode::baked` — 更新のしかた
- `asset::asset<render::ddgi_data> probes` — ベイクの結果
- `bool enabled = true` — 使う

### `ne::scene::irradiance_volume`(構造体)

```cpp
struct irradiance_volume
```

照度のボリューム(ディフューズの間接光。ne/render/irradiance_volume.h)。光が変わらない場面で、ライトマップと組んで動的な物とライトマップの無い物を照らす。ボリュームはエンティティのローカルの [-size/2, size/2]。プローブはレベル 0 を coarse_spacing、静的な物から surface_distance 以内を fine_spacing まで細かくする。data はベイクした値(.nirvol)

- `glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f )` — ボリュームの大きさ(メートル)
- `float coarse_spacing = 8.0f` — レベル 0 のプローブの間隔(メートル)
- `float fine_spacing = 1.0f` — 一番細かいプローブの間隔(メートル)
- `float surface_distance = 2.0f` — 静的な物からこの距離(メートル)以内を細かくする
- `asset::asset<render::irradiance_volume_data> data` — ベイクした値(.nirvol)
- `bool enabled = true` — 使うか

### `ne::scene::particle_color_key`(構造体)

```cpp
struct particle_color_key
```

パーティクルの設定の列挙型は ne/scene/particle_types.h 寿命の割合 time(0〜1)での色(線形 RGBA)

- `float time = 0.0f` — 寿命の割合(0〜1)
- `glm::vec4 color = glm::vec4( 1.0f )` — 色(線形。a は不透明度)

### `ne::scene::particle_size_key`(構造体)

```cpp
struct particle_size_key
```

寿命の割合 time(0〜1)での大きさ(板の一辺、m)

- `float time = 0.0f` — 寿命の割合(0〜1)
- `float size = 0.1f` — 大きさ(m)

### `ne::scene::particle_emitter`(構造体)

```cpp
struct particle_emitter
```

GPU パーティクルを出す(app::particle_module。ne/render/particles.h)。出す形の配置と向きは world_transform。出したパーティクルは simulation_space で動く(既定はワールド)。シーンの時計が進む間だけ出し、動かす(エディタで再生していない・一時停止中は止まる)。burst は、時計が進み始めて初めて見たときに 1 回出す。色と大きさは寿命の中のキーの間を線形に補間する(範囲の外は端のキー)

- `u32 max_particles = 1000` — 同時に生きていられるパーティクルの数の上限
- `float rate = 50.0f` — 1 秒に出す数
- `u32 burst = 0` — 出し始めに一度に出す数
- `float lifetime_min = 1.0f` — 寿命の最小(秒)
- `float lifetime_max = 2.0f` — 寿命の最大(秒)
- `particle_shape shape = particle_shape::cone` — 出す形
- `float radius = 0.1f` — 出す形の半径(m)
- `float angle = 0.44f` — cone の形の半角(ラジアン。約 25 度)
- `glm::vec3 box_size = glm::vec3( 1.0f )` — box の形の大きさ(m)
- `float speed_min = 1.0f` — 初速の最小(m/s)
- `float speed_max = 2.0f` — 初速の最大(m/s)
- `glm::vec3 acceleration = glm::vec3( 0.0f, -0.981f, 0.0f )` — 加速度(ワールド、m/s²。初めの値は重力の 1/10)
- `float drag = 0.0f` — 空気の抵抗(1/s。大きいほど早く遅くなる)
- `float noise_strength = 0.0f` — カールノイズの加速度(m/s²。0 なら使わない)
- `float noise_frequency = 0.5f` — ノイズの細かさ(1/m)
- `float noise_scroll = 0.3f` — ノイズを時間で流す速さ
- `particle_collision collision = particle_collision::none` — 当たり方(なし・深度バッファの面に当たる・平面。深度は最初に描くビューのもの)
- `float bounce = 0.3f` — 跳ね返り(面の向きの速さに掛ける)
- `float friction = 0.1f` — 当たったときに面に沿う速さを減らす割合
- `float collision_thickness = 0.5f` — 面の奥のこの幅までを当たったとみなす(m)
- `particle_space simulation_space = particle_space::world` — 動かす空間(ワールドかエミッターのローカル)
- `std::vector<particle_color_key> color_over_life = { { 0.0f, glm::vec4( 1.0f ) }, { 1.0f, glm::vec4( 1.0f, 1.0f, 1.0f, 0.0f ) } }` — 寿命の割合ごとの色
- `std::vector<particle_size_key> size_over_life = { { 0.0f, 0.2f }, { 1.0f, 0.05f } }` — 寿命の割合ごとの大きさ
- `float intensity = 1.0f` — 色に掛ける明るさの倍率
- `float rotation_min = 0.0f` — 出すときの板の角度の最小(ラジアン)
- `float rotation_max = 0.0f` — 初めの回転の最大(ラジアン)
- `float spin_min = 0.0f` — 板の回る速さの最小(ラジアン/秒)
- `float spin_max = 0.0f` — 回転の速さの最大(ラジアン/秒)
- `asset::asset<render::gpu_texture> texture` — 板に貼るテクスチャ(空なら丸い柔らかい点)
- `u32 flipbook_columns = 1` — テクスチャの横のコマの数(縦横とも 1 ならフリップブックなし)
- `u32 flipbook_rows = 1` — フリップブックの行の数
- `particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life` — フリップブックのコマの進め方
- `float flipbook_fps = 10.0f` — フリップブックのコマの速さ(コマ/秒)
- `bool flipbook_random_start = false` — fps のとき: 始めのコマをパーティクルごとにばらす
- `particle_blend blend = particle_blend::additive` — 混ぜ方(加算かアルファ)
- `float soft_distance = 0.2f` — 後ろの面に近い所を薄くする幅(m。0 なら薄くしない)
- `bool lit = false` — 光を受ける(太陽・影・DDGI か環境光)。色は散らす割合になる
- `float scattering = 0.0f` — 光を受けるとき: 光の散らばり方の偏り(−0.9〜0.9。正なら逆光で明るい)
- `float emission = 0.0f` — 光を受けるとき: 光と関係なく出す明るさ(色に掛ける)

### 関数・定数・型の別名・マクロ

- `transform interpolate( const transform& a, const transform& b, float alpha )` — a から b へ alpha(0〜1)だけ進めた transform(位置とスケールは線形、回転は球面線形補間。回転は近い向きを通る)。固定タイムステップの前後2つの状態から、描く状態を作るのに使う(scene::simulation)

<a id="ne-scene-ddgi_mode-h"></a>

## `ne/scene/ddgi_mode.h`

DDGI のボリュームの更新のしかた(ddgi_mode)。scene と render が同じ型を使う。

### `ne::scene::ddgi_mode`(列挙)

```cpp
enum class ddgi_mode : u8
```

DDGI のボリュームの更新のしかた(scene::ddgi_volume::mode。描画は render::ddgi_mode として同じ型を使う)

- `baked` — 太陽が動かないシーン向け: ベイクして保存し、光や静的な物が変わったときだけベイクし直す
- `dynamic` — 太陽が動くシーン向け: 光が変わっている間、カメラに近いプローブから少しずつ撮り直して前の値と混ぜ続ける

<a id="ne-scene-debug_draw-h"></a>

## `ne/scene/debug_draw.h`

デバッグ描画: 線で形を描く(当たり判定、光の範囲、ボーン、カメラの視錐台など)。ゲームスレッドで、フレームごとに足す。

```cpp
scene::debug_draw& debug = rt.debug_draw();
debug.line( a, b, { .color = scene::debug_color::red } );
debug.sphere( center, 0.5f, { .duration = 2.0f } );                 // 2 秒残す
debug.box( pose, half_extents, { .depth_test = false } );            // 物の陰でも見える
```

描くのは描画機能 ne.debug_draw(トーンマッピングの後の scene_color に重ねる。色は表示の線形の値で、露出は掛からない)。app::run() がフレームの終わりに take() で取り出し、view.parameters の scene::debug_lines で描画スレッドへ渡す。形の線を出す関数: scene::draw_lights() / draw_cameras()(このヘッダー)、physics::draw_colliders()、nav の draw_nav_*()(ne/nav/debug_draw.h)。

scene に置くのは、anim・physics など描画を知らないモジュールからも描けるようにするため(線を集めるだけで GPU を使わない)。

### `ne::scene::debug_style`(構造体)

```cpp
struct debug_style
```

線の見た目(色・太さ・物の陰でも見せるか)

- `glm::vec4 color = debug_color::white` — 線の色(線形の RGBA。a は不透明度)
- `float duration = 0.0f` — 線を残す秒数(0 ならこのフレームだけ)
- `bool depth_test = true` — 物の陰では隠す(false なら物の陰でも見える)
- `float width = 2.0f` — 線の太さ(物理ピクセル。端はアンチエイリアスで滑らかにする)

### `ne::scene::debug_vertex`(構造体)

```cpp
struct debug_vertex
```

線の頂点(GPU の並び。2 つで1本。太さは1本目の頂点のもの)

- `glm::vec3 position` — 位置(ワールド空間)
- `u32 color` — 線の色(RGBA8。R が下位のバイト)
- `float width` — 線の太さ(物理ピクセル)

### `ne::scene::debug_lines`(構造体)

```cpp
struct debug_lines
```

1 フレームに描く線(view.parameters に入れる型)

- `std::vector<debug_vertex> depth_tested` — 物の陰で隠れる線
- `std::vector<debug_vertex> overlay` — 物の陰でも隠れない線
- `bool empty() const noexcept` — 線が無い

### `ne::scene::debug_draw`(クラス)

```cpp
class debug_draw
```

デバッグ描画の線を足す(ゲームスレッド。毎フレーム足し直す)

- `void line( const glm::vec3& a, const glm::vec3& b, const debug_style& style = {} )` — 線分を足す
- `void arrow( const glm::vec3& from, const glm::vec3& to, const debug_style& style = {} )` — 矢印を足す(to の側に小さな矢じり)
- `void axes( const glm::mat4& world, float length = 1.0f, const debug_style& style = {} )` — world の 3 つの軸を足す(X 赤、Y 緑、Z 青。style の色は使わない)
- `void box( const glm::mat4& world, const glm::vec3& half_extents, const debug_style& style = {} )` — ボックスを足す(中心が world の原点。half_extents は半分の大きさ)
- `void sphere( const glm::vec3& center, float radius, const debug_style& style = {} )` — 球を足す(3 つの軸の周りの円で描く)
- `void circle( const glm::vec3& center, const glm::vec3& normal, float radius, const debug_style& style = {} )` — 円を足す
- `void ellipse( const glm::vec3& center, const glm::vec3& axis_x, const glm::vec3& axis_y, const debug_style& style = {} )` — center + cos t × axis_x + sin t × axis_y の楕円(行列で変換した円: 軸は半径の向きと長さ)
- `void capsule( const glm::mat4& world, float half_height, float radius, const debug_style& style = {} )` — ローカルの Y 軸に沿うカプセル(中心が world の原点。half_height は円柱の部分の高さの半分)
- `void cone( const glm::mat4& world, float length, float angle, const debug_style& style = {} )` — 頂点が world の原点で -Z へ開く円錐(スポットライト)。angle は半角
- `void frustum( const glm::mat4& world, float vertical_fov, float aspect, float near_plane, float far_plane, const debug_style& style = {} )` — カメラの視錐台(world はカメラのトランスフォーム。-Z を向く)
- `void grid( const glm::vec3& center, u32 cells, float spacing, const debug_style& style = {} )` — XZ 平面の格子(center を中心に、1辺 cells × spacing)
- `debug_lines take( float delta_time )` — 描く線を取り出す。このフレームだけのものは消え、時間の付いたものは delta_time だけ減らして残す(app::run() が呼ぶ)
- `void clear()` — すべての線を消す(時間の付いたものも)
- `bool enabled() const noexcept` — 描く(無効なら足しても捨てる)
- `void set_enabled( bool on ) noexcept` — 描くかを切り替える(false の間は足しても捨てる)

### 関数・定数・型の別名・マクロ

- `inline constexpr glm::vec4 white = { 1.0f, 1.0f, 1.0f, 1.0f }` — 白
- `inline constexpr glm::vec4 red = { 1.0f, 0.2f, 0.2f, 1.0f }` — 赤
- `inline constexpr glm::vec4 green = { 0.3f, 1.0f, 0.3f, 1.0f }` — 緑
- `inline constexpr glm::vec4 blue = { 0.3f, 0.5f, 1.0f, 1.0f }` — 青
- `inline constexpr glm::vec4 yellow = { 1.0f, 0.9f, 0.2f, 1.0f }` — 黄
- `inline constexpr glm::vec4 cyan = { 0.2f, 0.9f, 1.0f, 1.0f }` — シアン
- `inline constexpr glm::vec4 magenta = { 1.0f, 0.3f, 1.0f, 1.0f }` — マゼンタ
- `inline constexpr glm::vec4 gray = { 0.5f, 0.5f, 0.5f, 1.0f }` — 灰色
- `void draw_lights( const entt::registry& registry, debug_draw& debug, const debug_style& style = { .color = debug_color::yellow } )` — 点光源の範囲(球)とスポットライトの円錐を描く
- `void draw_cameras( const entt::registry& registry, debug_draw& debug, float aspect, float far_plane = 10.0f, entt::entity skip = entt::null, const debug_style& style = { .color = debug_color::cyan } )` — camera を持つエンティティの視錐台(near から far まで。縦横比は aspect)。skip は描かないカメラ(今見ているものなど)

<a id="ne-scene-entity_set-h"></a>

## `ne/scene/entity_set.h`

エンティティの集まり(entt::sparse_set)の 2 つの使い方:

- change_set: シグナルで「変わったもの」を記録し、後でまとめて反映して clear() する(scene・physics・audio・anim・エディタ)。1 つにつき 1 回。消して同じ番号で作り直したもの(古い世代が残っている)は新しいほうに入れ替える。古いほうの後片付けは、消すときのシグナル(on_destroy)でする。シーンを消して読み直す(エディタの再生を止める)と、同じフレームでこれが起きる
- add_unique(): 消すまで追っているもの(物理の動いている物体・親子など)。消すときのシグナルで remove() するので、古い世代は残らない

### `ne::scene::change_set`(クラス)

```cpp
class change_set
```

変わったエンティティの集まり(同じエンティティは 1 回)

- `void add( entt::entity e )` — 足す(既にあれば何もしない)
- `void remove( entt::entity e )` — 外す
- `bool contains( entt::entity e ) const` — e がある
- `void clear()` — 空にする
- `bool empty() const noexcept` — 空
- `std::size_t size() const noexcept` — エンティティの数
- `auto begin() const noexcept` — 最初の要素
- `auto end() const noexcept` — 終わり

### 関数・定数・型の別名・マクロ

- `inline void add_unique( entt::sparse_set& set, entt::entity e )` — 無ければ足す

<a id="ne-scene-entity_state-h"></a>

## `ne/scene/entity_state.h`

1 つのエンティティの保存する中身(登録したコンポーネントの値とプレハブ)をコピー、戻す。エディタの元に戻す(Undo)が使う。

```cpp
scene::entity_state_codec codec( registry );                  // エンティティを指す値の表(作るのは O(シーンの数))
const scene::entity_state before = codec.capture( registry, components, e );
...                                                            // 値を変える
codec.restore( before, registry, components, e );              // 戻す(無いコンポーネントは外す)
```

- 値はシーンのファイルと同じ JSON(1 行)。エンティティを指す値はエンティティの値そのもので書き、戻すときに今あるものを指す(消して作り直したものは指せない)
- プレハブのインスタンスのルートは、パーツの差分を求め直した prefab_instance を持つ(作り直すときにパーツも作る)。親子は持たない

### `ne::scene::entity_state`(構造体)

```cpp
struct entity_state
```

1 つのエンティティの保存する中身(コンポーネントごとの JSON の文字列とプレハブ)

- `std::vector<std::pair<std::string, std::string>> components` — コンポーネントの名前と値(値は JSON 1 行)。登録した順
- `std::optional<prefab_instance> prefab` — プレハブのインスタンスのルート(パーツはまだ作っていない形)
- `const std::string* find( std::string_view component ) const noexcept` — コンポーネントの中身(無ければ nullptr)

### `ne::scene::entity_state_codec`(クラス)

```cpp
class entity_state_codec
```

エンティティの中身を写す・戻す(元に戻すに使う)

- `explicit entity_state_codec( const entt::registry& registry )` — registry を受け取って作る
- `entity_state capture( const entt::registry& registry, const component_registry& components, entt::entity e ) const` — エンティティの中身を写す
- `result<void> restore( const entity_state& state, entt::registry& registry, const component_registry& components, entt::entity e ) const` — 戻す: state に無い登録したコンポーネントは外す。プレハブは、まだルートでなければ prefab_instance を付ける(パーツは次の build_prefab_instances() で作る)、state がルートでなければ外す。読めない値はエラー(その時点まで戻した形のまま)
- `bool copy_field( entt::registry& registry, const component_registry& components, std::string_view component, std::optional<std::size_t> field, entt::entity from, entt::entity to ) const` — from の component の値の、一番上の項目 field(構造体の項目の番号。無ければ値の全部)を to にコピーして知らせる(touch)。エディタで何個か選んで直したとき、直した項目だけをほかにも当てる。どちらかが持っていなければ false
- `void redirect( entt::entity from, entt::entity to )` — 戻すとき、from を指す値を to を指すようにする(複製: コピーしたものの中で指し合う値を、コピーした先どうしに付け替える)

<a id="ne-scene-frame_schedule-h"></a>

## `ne/scene/frame_schedule.h`

1 フレームのステージ(ゲームスレッド)。順はエンジンが決め、各ステージに関数(システム)を登録する。

```cpp
ステージ        すること                                                   主な登録
game            入力とゲームのロジック。world に渡すものを決める           (app::application::update() が最初)
animation       トランスフォームとブレンドシェイプの重みを作る                         anim::register_systems()
simulation      固定ステップで進め、結果を transform に書き戻す            physics::register_systems()
secondary_animation  物理で動いた体に合わせて揺れものを揺らし、ジョイントアタッチメントをジョイントに合わせる   anim::register_systems()
late_game       world の結果を使う(カメラを追わせる、接触で音を鳴らす)   (app::application::late_update() が最初)
audio           音源とリスナーをボイスに反映する                                 audio::register_systems()
```

最後のステージの後で、app::run() がシーンの差分を取り出す(scene::extract_changes() など)。同じステージの中は登録した順に呼ぶ。登録した関数が参照するもの(world など)は、clear() するまで生かしておく。app::run() はアプリを壊す前に clear() する。

### `ne::scene::frame_stage`(列挙)

```cpp
enum class frame_stage : u8
```

フレームのステージ

- `game` — 入力とゲームのロジック
- `animation` — ポーズとブレンドシェイプの重みを作る
- `simulation` — 物理を固定ステップで進める
- `secondary_animation` — 物理の後に揺れものとジョイントアタッチメントを動かす
- `late_game` — ステージの結果を使う(カメラを追わせるなど)
- `audio` — 音源とリスナーをボイスに反映する

### `ne::scene::frame_info`(構造体)

```cpp
struct frame_info
```

登録した関数に渡すもの

- `u64 number = 0` — フレームの番号(0 から)
- `float time = 0.0f` — 起動してからの時間(秒)
- `float delta_time = 0.0f` — 前のフレームからの時間(秒)
- `simulation_frame simulation` — このフレームに進める固定ステップ(scene::simulation::advance() の結果)

### `ne::scene::frame_schedule`(クラス)

```cpp
class frame_schedule final : non_copyable
```

ステージごとに登録した関数の表

- `using system = std::function<void( const frame_info& )>` — ステージに登録する関数
- `frame_schedule() = default` — 空で作る
- `void add( frame_stage stage, system fn )` — stage に関数を登録する(登録した順に呼ぶ)
- `void run( frame_stage stage, const frame_info& frame ) const` — stage の関数を順に呼ぶ
- `void clear() noexcept` — すべての関数を外す
- `std::size_t size( frame_stage stage ) const noexcept` — stage に登録した関数の数

### 関数・定数・型の別名・マクロ

- `inline constexpr std::size_t frame_stage_count = 6` — ステージの数

<a id="ne-scene-hierarchy-h"></a>

## `ne/scene/hierarchy.h`

エンティティの親子関係と、ワールド空間のトランスフォーム。

scene::transform は親から見たトランスフォーム(ローカル。親が無ければワールド)。scene::world_transform はワールド空間の行列で、scene::scene::extract_changes()(か update_world_transforms())が変わったものだけ求め直す。

親子は scene::hierarchy で表し、下の関数だけで付け外しする。hierarchy と world_transform はエンジンが持つコンポーネントで、ユーザーは読むだけ(型が書き換えを許さない。下の説明)。親を消したときに子を外す処理は、set_parent() が registry につなぐ(scene::scene が無くても正しく動く)。

読むときの使い分け:

```cpp
world_transform     : 描画のように、多くのエンティティを毎フレーム読む(前の extract_changes() の時点の値)
world_matrix() など : いくつかのエンティティの、今のローカルから求めた値が要る(カメラ、音、物理)
```

### `ne::scene::hierarchy`(クラス)

```cpp
class hierarchy final : pinned_component
```

親子のつながり(子は兄弟の両方向のリスト)。set_parent() / detach() / destroy_recursive() が書く。一度付けたら外さない(親も子も無ければルート。外すかどうかを親子の操作のたびに決めないので、操作がその場で済む)

- `explicit hierarchy( detail::engine_component_key ) noexcept` — エンジンの中だけが作る(鍵の型を使う)
- `entt::entity parent() const noexcept` — 親(無ければ entt::null)
- `entt::entity first_child() const noexcept` — 最初の子
- `entt::entity next() const noexcept` — 次の兄弟
- `entt::entity previous() const noexcept` — 前の兄弟

### `ne::scene::world_transform`(クラス)

```cpp
class world_transform final : pinned_component
```

ワールド空間の行列(親の行列 × ローカルの行列)。scene::update_world_transforms() が書く

- `world_transform( detail::engine_component_key, const glm::mat4& world ) noexcept` — エンジンの中だけが作る(鍵の型を使う)
- `const glm::mat4& matrix() const noexcept` — ワールド空間の行列
- `glm::vec3 position() const noexcept` — ワールド空間の位置
- `glm::vec3 forward() const noexcept` — 前の向き(ワールド空間の -Z。カメラが見る向き、平行光源の進む向き)
- `transform decompose() const noexcept` — ワールド空間の位置・回転・スケールに分ける

### 関数・定数・型の別名・マクロ

- `transform decompose( const glm::mat4& matrix ) noexcept` — 行列を位置・回転・スケールに分ける(せん断は捨てる。スケールが負の軸は扱わない)
- `bool set_parent( entt::registry& registry, entt::entity child, entt::entity parent, bool keep_world = true, entt::entity before = entt::null )` — child の親を parent にする(entt::null ならルートにする)。子は親の子の並び(ルートならルートの並び)の before の前(entt::null なら最後)に入る。親が今と同じなら、before があれば並びだけ変え、無ければ何もしない(並びはそのまま)。keep_world なら、ワールドのトランスフォームが変わらないようにローカルを直す(違えば、今のローカルが新しい親から見たトランスフォームになる)。child が transform を持たない、parent が child 自身かその子孫(循環)、before が parent の子でないなら false(何もしない)
- `void detach( entt::registry& registry, entt::entity child, bool keep_world = true )` — 親から外す(keep_world ならワールドのトランスフォームを保つ)
- `entt::entity parent_of( const entt::registry& registry, entt::entity entity ) noexcept` — 親(無ければ entt::null)
- `std::vector<entt::entity> roots( const entt::registry& registry )` — ルートを並びの順に返す(O(エンティティの数 × log))
- `double root_order( const entt::registry& registry, entt::entity entity ) noexcept` — ルートの並びのキー(小さいほど前。同じなら番号の小さいほうが前)
- `u32 sibling_index( const entt::registry& registry, entt::entity entity )` — 兄弟の並び(ルートならルートの並び)での位置(先頭が 0。ルートは scene::roots() を作るので O(エンティティの数 × log))
- `entt::entity child_at( const entt::registry& registry, entt::entity parent, u32 index )` — parent の index 番目の子(parent が entt::null ならルート。無ければ entt::null)
- `bool move_to_index( entt::registry& registry, entt::entity entity, u32 index )` — entity を今の並び(ルートならルートの並び)の index 番目へ移す(大きすぎれば最後)。transform が無ければ false
- `void append_roots( entt::registry& registry, std::span<const entt::entity> entities )` — entities のルート(親の無い、transform を持つもの)を、この順にルートの並びの最後へ入れる(読み込み)
- `entt::entity find_by_name( const entt::registry& registry, std::string_view name )` — 名前(entity_name)が name のエンティティ。いくつかあれば作った順で最初のもの、無ければ entt::null。ゲームが、エディタで編集したシーンから自分の使うものを探す(シーンの数だけ調べるので、毎フレームではなく始めに 1 回)
- `template <class F> void for_each_child( const entt::registry& registry, entt::entity entity, F&& fn )` — 子を並びの順に fn( entt::entity ) に渡す(fn の中で親子を変えない)
- `void destroy_recursive( entt::registry& registry, entt::entity entity )` — entity と子孫をすべて消す
- `glm::mat4 world_matrix( const entt::registry& registry, entt::entity entity )` — 今のローカルから求めたワールドの行列とトランスフォーム(親をたどる。キャッシュを使わない)
- `transform world_pose( const entt::registry& registry, entt::entity entity )` — ワールド空間のトランスフォーム(親をたどって求める)
- `glm::mat4 parent_world_matrix( const entt::registry& registry, entt::entity entity )` — 親のワールドの行列(親が無ければ単位行列)

<a id="ne-scene-particle_types-h"></a>

## `ne/scene/particle_types.h`

GPU パーティクルの設定の列挙型(scene::particle_emitter のフィールド。描画は render::particle_settings で同じ型を使う)

### `ne::scene::particle_shape`(列挙)

```cpp
enum class particle_shape : u8
```

パーティクルを出す形

- `point` — 原点から全方向に出す
- `sphere` — 半径 radius の球の中から外向きに出す
- `cone` — 半径 radius の円盤(XZ)から、+Y の周り半角 angle の中
- `box` — 大きさ box_size のボックスの中から +Y に出す

### `ne::scene::particle_blend`(列挙)

```cpp
enum class particle_blend : u8
```

パーティクルの混ぜ方

- `additive` — 加算する(炎・火花など)
- `alpha` — アルファで混ぜる(煙など。ビューごとに奥から並べて描く)

### `ne::scene::particle_flipbook_mode`(列挙)

```cpp
enum class particle_flipbook_mode : u8
```

フリップブック(テクスチャを縦横に分けたコマ)の進め方

- `over_life` — 寿命の間に全コマを 1 回通す
- `fps` — 毎秒 flipbook_fps コマで繰り返す

### `ne::scene::particle_collision`(列挙)

```cpp
enum class particle_collision : u8
```

パーティクルが深度バッファの面に当たったとき

- `none` — 当たらない
- `bounce` — 跳ね返る(bounce・friction を使う)
- `kill` — 消える

### `ne::scene::particle_space`(列挙)

```cpp
enum class particle_space : u8
```

パーティクルを動かす空間

- `world` — ワールドで動かす(出した後はエミッターに付いて行かない)
- `local` — エミッターに付いて行く(位置・速度はエミッターの空間。拡大・縮小も掛かる)

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 max_particle_curve_keys = 4` — 色・大きさのキーのうち使う数の上限(time の順に先頭から)

<a id="ne-scene-prefab-h"></a>

## `ne/scene/prefab.h`

プレハブのインスタンス: プレハブ(シーンのファイル)とのつながりを保ったまま置き、置いたものごとの差分(上書き)を持つ。

```cpp
const entt::entity enemy = scene::place_prefab( registry, prefab );   // ルートのエンティティ(transform で置く場所を決める)
scene::build_prefab_instances( registry, components );                  // 毎フレーム(app::run() が呼ぶ)
```

- ルートのエンティティ(prefab_instance を持つ)の子として、プレハブのエンティティ(パーツ。prefab_part を持つ)を作る。プレハブの読み込みを待つので、パーツができるのは読み終わった後の build_prefab_instances()
- パーツは「ルートからたどるパーツの id の並び」(prefab_path)で指す。id はプレハブのファイルの中の id。プレハブの中のプレハブ(入れ子)のパーツは [ 外のパーツの id, 中のパーツの id ](中のプレハブのルートも外のプレハブのパーツの1つ)
- 保存(save_scene)では、パーツは書かずに、ルートに「どのプレハブか」と、プレハブとの差分だけを書く:"prefab": { "source": "<GUID>", "overrides": [

```cpp
      { "part": 1, "component": "transform", "field": "position", "value": [ 3, 0, 8 ] },   // 項目の値
      { "part": [ 4, 2 ], "component": "point_light", "field": "range", "value": 9 },      // 入れ子のプレハブのパーツ
      { "part": 2, "component": "point_light", "value": { ... } },                         // 足したコンポーネント
      { "part": 2, "component": "mesh_renderer", "remove": true },                         // 外したコンポーネント
      { "part": 3, "remove": "entity" } ] }                                                // 消したパーツ(子のパーツも)
差分は保存のときに、パーツの今の値とプレハブの値を項目ごとに比べて求める(直した記録は取らない。プレハブの値は、別の registry に
プレハブを入れ子まで作って求める)。読むときは、プレハブの今の中身から作り、差分を当てる。プレハブを直すと、上書きしていない
項目は次に読んだときに変わる
```

- 入れ子: 外の差分のうち中のプレハブのパーツを指すものは、中のプレハブのルートの差分の後ろに足して当てる(中のプレハブ自身の差分より後に当たるので、外の上書きが勝つ)
- パーツの下に足したエンティティ(パーツでないもの)は、普通のエンティティとして保存し、親を「インスタンスのルートとパーツ」で書く:{ "id": 7, "parent": 3, "parent_part": [ 1 ], "components": { ... } }   // 3 はインスタンスのルートの id 読んだ直後と作り直しの間は prefab_attachment を持ってパーツができるのを待ち、できたらその子にする
- パーツはプレハブのファイルの中の id で区別する(保存し直しても変わらないように、scene_file は読んだ id を file_id に覚えて、保存のときに使う)
- 扱わないもの: パーツの親の付け替え(差分に入らない)、プレハブの外のエンティティとパーツの間で指すエンティティの項目(null で保存する。同じインスタンスのパーツどうしは保つ)

### `ne::scene::prefab_change`(列挙)

```cpp
enum class prefab_change : u8
```

上書きの種類(値・足した・消した)

- `set_field` — フィールドの値を変えた
- `add_component` — プレハブに無いコンポーネントを足した
- `remove_component` — プレハブのコンポーネントを外した
- `remove_part` — パーツを消した(子のパーツも消える)

### `ne::scene::prefab_override`(構造体)

```cpp
struct prefab_override
```

プレハブのインスタンスへの上書き 1 つ

- `prefab_path part` — どのパーツか
- `std::string component` — コンポーネントの名前(component_registry)。remove_part では空
- `std::string field` — set_field のときのフィールドの名前
- `prefab_change change = prefab_change::set_field` — 上書きの種類
- `std::string value` — JSON(1 行)。set_field は項目の値、add_component はコンポーネントの値

### `ne::scene::prefab_instance`(構造体)

```cpp
struct prefab_instance
```

コンポーネント: プレハブのインスタンスのルート

- `scene_asset source` — プレハブ(シーンのファイル)
- `std::vector<prefab_override> overrides` — パーツを作るときに当てる差分(作った後は使わない。保存のときに求め直す)
- `bool built = false` — パーツを作った(プレハブが読めなかったときも true)

### `ne::scene::prefab_part`(クラス)

```cpp
class prefab_part final : pinned_component
```

コンポーネント(エンジンが持つ。読むだけ): プレハブから作ったパーツ。build_prefab_instances() などが付ける。外すとそのエンティティはパーツでなくなる(保存では、パーツを消して普通のエンティティを足したことになる)

- `prefab_part( detail::engine_component_key, entt::entity entity, u64 part_id ) noexcept` — エンジンの中だけが作る(鍵の型を使う)
- `entt::entity instance() const noexcept` — このパーツを作ったルート(入れ子なら中のプレハブのルート)
- `u64 id() const noexcept` — このパーツの、プレハブのファイルの中の id

### `ne::scene::prefab_attachment`(クラス)

```cpp
class prefab_attachment final : pinned_component
```

コンポーネント(エンジンが持つ。読むだけ): パーツの下に足したエンティティが、パーツができるのを待つ間の親(読んだ直後と作り直しの間)。外すと待つのをやめ、ルートのまま残る

- `prefab_attachment( detail::engine_component_key, entt::entity entity, prefab_path part_path )` — エンジンの中だけが作る(鍵の型を使う)
- `entt::entity instance() const noexcept` — 一番外のルート(上書きを保存するインスタンス)
- `const prefab_path& part() const noexcept` — 待っているパーツの場所

### `ne::scene::prefab_location`(構造体)

```cpp
struct prefab_location
```

パーツの場所: 一番外のルート(パーツでないインスタンス。差分を保存する所)と、そこからの並び

- `entt::entity instance = entt::null` — 一番外のルート
- `prefab_path part` — ルートからパーツへの並び

### `ne::scene::prefab_baseline_cache`(クラス)

```cpp
class prefab_baseline_cache : non_copyable
```

比べる元(差分を当てずにプレハブだけから作ったパーツ)を、同じプレハブのインスタンスの間で使い回す。呼ぶ側が持つ(save_scene は1回の保存の間だけ持つ)。中でプレハブのアセットを持つので、持っている間に読み直したプレハブは使われない

- `prefab_baseline_cache()` — 空で作る
- `const detail::prefab_copy* baseline( const scene_asset& source, const component_registry& components )` — source の比べる元(初めてなら作る。読み終わっていなければ nullptr)。使うのは prefab_overrides()。components は持っている間ずっと同じもの

### 関数・定数・型の別名・マクロ

- `using prefab_path = std::vector<u64>` — ルートからたどるパーツの id(入れ子のプレハブのパーツなら外から順に)
- `entt::entity place_prefab( entt::registry& registry, const scene_asset& prefab, entt::entity parent = entt::null )` — prefab を置くルートのエンティティを作る(transform と prefab_instance を持つ。parent の子にもできる)
- `std::size_t build_prefab_instances( entt::registry& registry, const component_registry& components )` — 読み終わったプレハブのパーツを作って差分を当て、パーツを待っているエンティティをつなぐ。入れ子のプレハブも、読み終わっていれば同じ呼び出しの中で作る。作ったルートの数を返す。読めなかったプレハブは警告を1回出して、パーツを作らない(差分は持ったまま)
- `std::vector<prefab_override> prefab_overrides( const entt::registry& registry, const component_registry& components, entt::entity instance, prefab_baseline_cache* cache = nullptr )` — パーツの今の値とプレハブの値の差分(パーツを作っていなければ、持っている差分のまま)。cache があれば比べる元を使い回す
- `std::optional<prefab_location> locate_prefab_part( const entt::registry& registry, entt::entity part )` — パーツの場所(パーツでなければ無し)
- `entt::entity find_prefab_part( const entt::registry& registry, entt::entity instance, std::span<const u64> part )` — instance から part をたどったパーツ(無ければ null)
- `void rebuild_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )` — パーツを作り直す(今の差分を残してパーツを消し、次の build_prefab_instances() でプレハブの今の中身から作る)。パーツの下に足したエンティティは残し、作り直したパーツの子に戻す。instance は一番外のルート
- `void revert_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )` — 上書きを全部捨てて作り直す(パーツの下に足したエンティティは残す)
- `bool revert_prefab_override( entt::registry& registry, const component_registry& components, entt::entity part, std::string_view component, std::string_view field = {} )` — パーツの1つの上書きをプレハブの値に戻す。field が空ならコンポーネントごと(足したものは外し、外したものは付け直す)。戻したら true
- `bool unpack_prefab_instance( entt::registry& registry, entt::entity instance )` — プレハブとのつながりを切って、パーツを普通のエンティティにする(中のプレハブは、それぞれのプレハブのインスタンスのまま)。instance はパーツを作り終えた一番外のルート。できたら true

<a id="ne-scene-scene-h"></a>

## `ne/scene/scene.h`

シーン(scene::scene): entt::registry を持ち、ワールドのトランスフォームと、描画に関係する変化(scene_delta)を記録する。

### `ne::scene::render_instance_update`(構造体)

```cpp
struct render_instance_update
```

描画に関係する変化(常駐描画シーンへ送る差分)

- `entt::entity entity = entt::null` — エンティティ
- `glm::mat4 world = glm::mat4( 1.0f )` — ワールド空間の行列
- `asset::asset<render::gpu_mesh> mesh` — メッシュ
- `std::vector<asset::asset<render::gpu_material>> materials` — サブメッシュごとの差し替え(mesh_renderer::materials)
- `bool cast_shadows = true` — 影を落とす
- `bool static_object = false` — 静的な物(ライトマップ・ DDGI のベイクに入る)
- `std::optional<lightmap_instance> lightmap` — ライトマップの割り当て(scene::lightmap_instance を持つもの)

### `ne::scene::skin_update`(構造体)

```cpp
struct skin_update
```

スキンのあるインスタンスの、このフレームのスキンの行列(skin_matrices の [ first, first + count ))

- `entt::entity entity = entt::null` — エンティティ
- `u32 first = 0` — skin_matrices の最初の番号
- `u32 count = 0` — 行列の数

### `ne::scene::morph_update`(構造体)

```cpp
struct morph_update
```

ブレンドシェイプのあるインスタンスの、このフレームの重み(morph_weights の [ first, first + count ))

- `entt::entity entity = entt::null` — エンティティ
- `u32 first = 0` — morph_weights の最初の番号
- `u32 count = 0` — 重みの数

### `ne::scene::scene_delta`(構造体)

```cpp
struct scene_delta
```

描画に関係する、1 フレームの変化(常駐描画シーンへ送る差分)

- `std::vector<render_instance_update> updated` — 追加または変更(world_transform と mesh_renderer の両方を持つもの)
- `std::vector<entt::entity> removed` — 描く物でなくなった、または破棄されたエンティティ
- `std::vector<skin_update> skins` — スキン(差分ではなく毎フレームのスナップショット。anim::extract_deformations() が加える)。ここに無いインスタンスは、スキンのあるメッシュでもバインドポーズのまま描く
- `std::vector<glm::mat4> skin_matrices` — スキンの行列(skin_update が範囲を指す)
- `std::vector<morph_update> morphs` — ブレンドシェイプの重み(スナップショット。anim::extract_deformations() が加える。値は scene::morph_weights と同じ)
- `std::vector<std::optional<float>> morph_weights` — ブレンドシェイプの重み(morph_update が範囲を指す)
- `bool empty() const noexcept` — 変化が無い

### `ne::scene::scene`(クラス)

```cpp
class scene final : non_copyable
```

シーン。entt::registry を1つ持ち、ワールドのトランスフォームと、描画に関係するコンポーネントの変化を記録する。

transform の変化と親子の付け替えを記録し、update_world_transforms() で変わったものとその子孫の world_transform を求め直す。world_transform / mesh_renderer / lightmap_instance の変化(world_transform は mesh_renderer を持つものだけ)を記録し、extract_changes() でフレームの差分として取り出す(差分だけを GPU に送るため)。親を持つエンティティを消すと、その子はルートになる(ワールドのトランスフォームは保つ。子も消すなら destroy_recursive())。

シグナルの中では記録(record_*)と、消える前の後片付け(release_*)だけを行う。

| 変化                                   | 記録                   | 反映                          |
| --- | --- | --- |
| transform の追加・patch                | 動いたもの             | update_world_transforms()     |
| world_transform / mesh_renderer の変化 | 描画の差分             | extract_changes() で取り出す  |
| mesh_renderer / transform の削除       | 描画対象でなくなった   | extract_changes() で取り出す  |

registry はそのまま開いている(ゲームのコンポーネントとシステムは registry に直接書く)。ただしエンジンが値を決めるコンポーネント(hierarchy、world_transform、prefab_part、prefab_attachment、file_id、anim::pose)は読むだけで、型がユーザーの書き換えを許さない(ne/core/engine_component.h)。親子は set_parent() / detach() / destroy_recursive() で変え、world_transform は update_world_transforms() が書く

- `scene()` — 空のシーンを作る
- `entt::registry& registry() noexcept` — エンティティとコンポーネントの registry
- `const entt::registry& registry() const noexcept` — エンティティとコンポーネントの registry
- `u32 update_world_transforms()` — 前回の呼び出し以降に transform が変わったものと、その子孫の world_transform を求め直す(求めた数を返す)。祖先も変わっていれば祖先の側でまとめて求める。変化が無ければ何もしない
- `scene_delta extract_changes()` — world_transform を求め直してから、前回の呼び出し以降の差分を取り出し、記録をクリアする
- `bool has_changes() const noexcept` — extract_changes() で取り出す描画の差分があるか(「必要なときだけ描画」の判定に使う)。world_transform の変化は、update_world_transforms() で求めた分までを見る(描画されないもの、カメラなどが動いただけなら false)

<a id="ne-scene-scene_file-h"></a>

## `ne/scene/scene_file.h`

シーンのファイル(JSON)。登録したコンポーネント(scene::component_registry)と親子のつながりを保存し、読み直す。

```cpp
const std::string text = scene::save_scene( registry, components );
auto loaded = scene::load_scene( text, registry, components );   // 新しいエンティティとして作る
```

プレハブ: 同じファイルから何回でも作れる。ファイルは cook がアセット(種類 "scene"、元ファイルは .nscene)にする

```cpp
scene::scene_assets scenes( rt.assets(), rt.jobs() );            // asset::file_assets<scene_document>
const scene::scene_asset crate = scenes.load( id );               // 読み込みはワーカー。scenes.update() で ready になる
auto made = scene::instantiate( crate, registry, components, parent );   // ファイルのルートを parent の子にして作る
```

形:

```cpp
{
  "format": "ne.scene",
  "version": 1,
  "entities": [
    { "id": 0, "components": { "name": { "value": "床" }, "transform": { "position": [ 0, 0, 0 ], ... } } },
    { "id": 1, "parent": 0, "components": { ... } }
  ]
}
```

値の書き方: bool / 数 / 文字列はそのまま、vec2〜4 は [ x, y, z, w ]、quat は [ x, y, z, w ]、guid と asset は 32 桁の 16進数の文字列(空の asset は null)、列挙型は列挙子の名前、optional は null か中身、std::vector は配列、variant は { "選択肢の型の名前": 中身 }、エンティティはファイルの中の id(指していなければ null)。

保存するもの: 登録したコンポーネントを1つ以上持つエンティティと、プレハブのインスタンスのルート(scene/prefab.h。パーツは書かずに"prefab" に差分を書く)。親が保存されるものの子は、子の並びの順に親の後に書く。読むとき:

```cpp
- id はファイルの中だけの番号(新しいエンティティに付け替える)。エンティティを指す項目も付け替える。
  読んだ id は file_id に覚え、保存のときに同じ id で書く(同じ id が2つあれば、後のものに新しい番号を付ける)
- 書いていない項目は既定の値のまま。知らないコンポーネントと項目は警告にして飛ばす(ファイルのバージョンが少し違っても読める)
- 型の合わない値、無い id、壊れた JSON はエラー(作りかけのエンティティは消す)。JSON のコメントと末尾のカンマは許す
- 親子は最後につなぐ(子の transform は親から見たトランスフォームのまま)
- JSON の形・id・親(無い id、輪)は scene_document::parse() で、コンポーネントの中身は instantiate() で確認する
```

### `ne::scene::file_id`(クラス)

```cpp
class file_id final : pinned_component
```

コンポーネント(エンジンが持つ。読むだけ): シーンのファイルの中の id(scene_file が読んだときに付け、保存のときに同じ id で書く。プレハブを読み直して保存してもパーツの id が変わらないように)。外すと次の保存で使っていない番号が付く

- `file_id( detail::engine_component_key, u64 raw ) noexcept` — エンジンの中だけが作る(鍵の型を使う)
- `u64 value() const noexcept` — ファイルの中の id

### `ne::scene::loaded_scene`(構造体)

```cpp
struct loaded_scene
```

シーンのファイルを今のシーンに作った結果(ルートのエンティティなど)

- `std::vector<entt::entity> entities` — 作ったエンティティ(ファイルの順)
- `std::vector<std::string> warnings` — 飛ばしたもの(知らないコンポーネントと項目、読む関数の無いアセット)

### `ne::scene::scene_document`(クラス)

```cpp
class scene_document
```

読んだシーンのファイル。形を確認してあり、中身(コンポーネントの値)は instantiate() で読む。読んだ後は変わらないので、どのスレッドから instantiate() してもよい(registry は所有スレッドで)

- `static constexpr std::string_view asset_type = "scene"` — アセットの種類の名前
- `static constexpr std::string_view label = "シーン"` — ログに出す種類の名前
- `static result<scene_document> parse( std::string_view text )` — JSON を読み、形を確認する
- `static result<scene_document> load( std::vector<std::byte> file, const guid& id )` — 変換済みのファイルを読む(asset::file_assets が使う)
- `std::size_t entity_count() const noexcept` — エンティティの数
- `u64 file_id( std::size_t index ) const noexcept` — index 番目のエンティティの、ファイルの中の id

#### `parsed`(構造体)

```cpp
struct parsed
```

読んだ中身(定義は scene_file_load.cpp の中だけ)

### 関数・定数・型の別名・マクロ

- `std::string save_scene( const entt::registry& registry, const component_registry& components, std::vector<entt::entity>* saved = nullptr )` — saved を渡すと、書いたエンティティをファイルの順に入れる(load_scene() の loaded_scene::entities と同じ順。プレハブのパーツは書かない)
- `std::string save_entities( const entt::registry& registry, const component_registry& components, std::span<const entt::entity> roots )` — roots を子ごと、シーンのファイルの形で書く(エディタのコピー)。id は 0 から振り直す。roots の中で指し合う値はそのまま読めて、外を指す値は空になる。プレハブのインスタンスはつながりと差分を書き、パーツは書かない(パーツの下に足したものは書く)。roots にパーツがあれば、普通のエンティティとして(その下のパーツも)書く。roots のルートは親を書かない
- `using scene_asset = asset::asset<scene_document>` — シーンのファイルのアセット参照
- `using scene_assets = asset::file_assets<scene_document>` — シーンのファイルのアセットのストレージ
- `result<loaded_scene> instantiate( const scene_document& document, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — document のエンティティを新しく作る。parent を渡すと、ファイルで親を持たないエンティティを parent の子にする
- `result<loaded_scene> instantiate( const scene_asset& prefab, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — プレハブ(読み終わったシーンのファイル)のエンティティを新しく作る(読み込み中か読めなかったプレハブはエラー)
- `result<loaded_scene> load_scene( std::string_view text, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — parse() と instantiate() を続けて行う

<a id="ne-scene-simulation-h"></a>

## `ne/scene/simulation.h`

シミュレーションの時間(固定タイムステップ)。

物理やゲームロジックは固定の長さのステップ(既定 60 Hz)で進め、描画は前後2つのステップの状態を補間して描く(描画のフレームレートが何であっても、シミュレーションの結果が同じになり、動きも滑らかになる)。

```cpp
const scene::simulation_frame frame = simulation.advance( real_delta );
for( u32 i = 0; i < frame.steps; ++i ) { ... frame.step 秒だけ進める ... }
... 前のステップと現在のステップの状態を frame.alpha で補間して描く ...
```

シーンごとに1つ持つ(シーンごとに一時停止できる)。ゲームスレッドだけが使う。時刻は double で持つ(float では長時間動かすと精度が足りなくなる)。

### `ne::scene::simulation_desc`(構造体)

```cpp
struct simulation_desc
```

シミュレーションの時間の設定(固定ステップの長さ・1 フレームのステップの上限)

- `double step = 1.0 / 60.0` — 固定ステップの長さ(秒。初めの値は 60 Hz)
- `u32 max_steps_per_frame = 8` — 1 フレームに進めるステップ数の上限(処理落ちで遅れが増え続けるのを防ぐ。超えた分は捨てる)

### `ne::scene::simulation_frame`(構造体)

```cpp
struct simulation_frame
```

advance() の結果

- `u32 steps = 0` — このフレームに進める固定ステップの数(0 のこともある)
- `double step = 0.0` — 固定ステップの長さ(秒)
- `float alpha = 0.0f` — 補間係数 [0, 1]: 前のステップの状態から現在のステップの状態へ、どれだけ進んだ位置を描くか

### `ne::scene::simulation`(クラス)

```cpp
class simulation final
```

シミュレーションの時間(固定タイムステップ)

- `explicit simulation( const simulation_desc& desc = {} )` — 設定を受け取って作る
- `simulation_frame advance( double real_delta )` — 実時間を real_delta 秒進め、このフレームに進めるステップの数と補間係数を返す。返したステップは、呼んだ側が必ず実行する(step_count() と time() はそのステップを含む)
- `void skip( const simulation_frame& frame ) noexcept` — 最後の advance() が返したステップを実行しなかった(アプリがステージを止めた): その advance() が無かったことにする(数えたステップ・積んだ時間・補間係数を戻す)。advance() の直後に、frame はその戻り値
- `void set_paused( bool on ) noexcept` — 一時停止。止めている間は実時間を積まず、補間係数もそのまま(画面が止まる)
- `bool paused() const noexcept` — 止めている
- `void request_single_step() noexcept` — 一時停止中に、次の advance() で1ステップだけ進める(コマ送り)。動いているときは何もしない
- `void set_time_scale( double scale ) noexcept` — 時間の速さ(1 で実時間と同じ。0.5 でスロー)。0 以上
- `double time_scale() const noexcept` — 時間の速さの倍率
- `double step() const noexcept` — 固定ステップの長さ(秒)
- `u64 step_count() const noexcept` — これまでに進めたステップの数
- `double time() const noexcept` — 最後のステップを終えた時刻(秒)= step_count() * step()
- `double render_time() const noexcept` — 描く時刻(秒): 前のステップと最後のステップの間を補間係数で補間した時刻(最後のステップより最大1ステップ遅れる)
