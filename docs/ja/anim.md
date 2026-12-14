# anim — アニメーション

スケルトンのアニメーション。クリップ(`.nanim`)をスケルトン(`.nskel`)に当ててポーズを作り、スキンの行列とブレンドシェイプの重みを描画に渡す。

- `animation_world` はシーンごとに 1 つあり、animation のステージでポーズを作る(アプリでは `app::animation_module` が持つ)。
- エンティティには `components.h` のコンポーネント(アニメーター・レイヤー・再生の状態)を付ける。レイヤーの重みとフェードで、クリップを混ぜる。
- 揺れもの(`spring_bones.h`)とジョイントアタッチメント(`joint_attachments.h`)は、物理の後の secondary_animation のステージで動かす。
- 変形の結果は `deformations.h` が描画の差分に加え、GPU でスキニングする。

## ヘッダー

- [`ne/anim/animation_world.h`](#ne-anim-animation_world-h) — シーンのアニメーションを毎フレーム進める(レイヤーの混ぜ合わせ・イベント)
- [`ne/anim/clip.h`](#ne-anim-clip-h) — アニメーションのクリップ(.nanim)とサンプル
- [`ne/anim/components.h`](#ne-anim-components-h) — アニメーションのコンポーネント(animator・pose など)
- [`ne/anim/deformations.h`](#ne-anim-deformations-h) — スキンとブレンドシェイプの結果を描画へ渡す
- [`ne/anim/joint_attachments.h`](#ne-anim-joint_attachments-h) — エンティティをジョイントに付けて動かす
- [`ne/anim/skeleton.h`](#ne-anim-skeleton-h) — スケルトン(.nskel)
- [`ne/anim/spring_bones.h`](#ne-anim-spring_bones-h) — 揺れもの(VRM 1.0 の SpringBone と同じ計算)

<a id="ne-anim-animation_world-h"></a>

## `ne/anim/animation_world.h`

シーンのアニメーション。シーンごとに1つ持ち、ゲームスレッドで描画のフレームごとに update() する。

animator を持つエンティティごとに(ジョブシステムで並列に):

1. レイヤーの時間とフェードを進める
2. レイヤーごとにクリップをサンプルし、重みで混ぜる(移動と拡大は重み付きの平均、回転は向きをそろえた和を正規化)
3. 親から子へ行列を掛けてモデル空間の行列にし、スキンの行列を作る(anim::pose)

pose の付け外しはゲームスレッドで update() の最初に行う(並列の部分はコンポーネントの中身だけを書く)。揺れもの(spring_bone_world)とジョイントアタッチメント(place_joint_attachments())は、この後の secondary_animation のステージで動く。

### `ne::anim::animation_statistics`(構造体)

```cpp
struct animation_statistics
```

アニメーションの更新の計測値(このフレームの時間・数)

- `u32 animated = 0` — 直前の update() でポーズを作ったエンティティの数
- `double update_ms = 0.0` — 直前の update() にかかった時間(ミリ秒)

### `ne::anim::animation_world`(クラス)

```cpp
class animation_world final : non_copyable
```

シーンのアニメーション。アニメーターを持つエンティティのポーズとブレンドシェイプの重みを毎フレーム作る

- `animation_world( scene::scene& world, job::scheduler& jobs )` — シーンと、ポーズを並列に作るジョブシステムを受け取って作る
- `void update( float delta_time )` — レイヤーの時間を進めてポーズとブレンドシェイプの重みを作る。結果を書く先として、スケルトンが読み終わった animator に pose を、ブレンドシェイプのクリップを鳴らす animator に scene::morph_weights を付ける
- `const animation_statistics& statistics() const noexcept` — 直前の update() の計測値

### 関数・定数・型の別名・マクロ

- `void register_systems( scene::frame_schedule& schedule, animation_world& world, spring_bone_world* springs = nullptr )` — animation のステージに world.update()、secondary_animation のステージに springs->update()(あれば)→ place_joint_attachments() をこの順に登録する(world と springs は schedule.clear() まで生かしておく)

<a id="ne-anim-clip-h"></a>

## `ne/anim/clip.h`

アニメーションのクリップ(.nanim を読み込んだもの)。等間隔のフレームを持ち、sample() は前後2つのフレームを線形補間(回転は nlerp)する(キーフレームを探さない。形式は asset/animation_format.h)。

### `ne::anim::clip`(構造体)

```cpp
struct clip
```

アニメーションのクリップ(.nanim を読み込んだもの)

- `guid id` — アセットの GUID
- `guid skeleton_id` — このクリップが動かすスケルトン
- `float duration = 0.0f` — クリップの長さ(秒)
- `u32 frame_count = 0` — 等間隔に置いたフレームの数(2 以上。長さ 0 のクリップも同じフレームを 2 つ置く)
- `u32 frame_stride = 0` — 1 フレームが持つ float の数(frames の中で、あるフレームから次のフレームまでの間隔)
- `std::vector<asset::animation_format::track> tracks` — トラック(ジョイントとチャンネルごとの、frames か constants の範囲)
- `std::vector<float> frames` — 等間隔のフレームの値(全トラックを続けて並べたもの)
- `std::vector<float> constants` — 値の変わらないトラックの値(frames には入れず、トラックごとに 1 つだけ持つ)
- `u32 morph_count = 0` — ブレンドシェイプの重みのトラックが動かすターゲットの数(指すターゲットの番号の最大 + 1。無ければ 0)
- `void sample( float time, std::span<joint_transform> pose, std::span<std::optional<float>> morph_weights = {} ) const noexcept` — time(0〜duration に切り詰める)のポーズを、トラックのある成分だけ pose に書く(他はそのまま)。pose はスケルトンのジョイントの数(範囲外のジョイントのトラックは無視する)。ブレンドシェイプの重みのトラックは morph_weights に書く(ターゲットの番号の順。トラックのあるターゲットだけに値が入る。範囲外は無視する)
- `static constexpr std::string_view asset_type = "animation"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "アニメーション"` — ログに出すアセットの種類の名前
- `static result<clip> load( std::vector<std::byte> file, const guid& asset_id )` — 変換済みのファイルを検証してクリップにする

### 関数・定数・型の別名・マクロ

- `using clip_asset = asset::asset<clip>` — クリップのアセット参照
- `using clip_assets = asset::file_assets<clip>` — クリップのアセットのストレージ

<a id="ne-anim-components-h"></a>

## `ne/anim/components.h`

アニメーションのコンポーネント(anim::animation_world が毎フレーム読み書きする)。

```cpp
auto& a = registry.emplace<anim::animator>( fox, anim::animator{ .skeleton = skeletons.load( id ) } );
a.play( clips.load( walk ) );                       // 前のクリップから 0.25 秒でクロスフェードする
a.play( clips.load( run ), { .fade = 0.5f } );
...
const anim::pose& p = registry.get<anim::pose>( fox );   // animation_world が作って書く
```

animator は再生の状態をすべて持つ(保存して読み直せば同じポーズになる)。クリップは等間隔のフレームなので、キーフレームの位置などの実行時のキャッシュは要らない。

### `ne::anim::animation_layer`(構造体)

```cpp
struct animation_layer
```

アニメーターのレイヤー 1 つ(再生中のクリップ・時間・重み)

- `clip_asset clip` — 再生するクリップ(読み込み中はポーズに加わらず、時間も進まない)
- `float time = 0.0f` — 再生している位置(クリップの先頭からの秒)
- `float speed = 1.0f` — 再生の速さ(1 で等倍、負で逆再生)
- `float weight = 1.0f` — このレイヤーの重み(全レイヤーの重みの比で混ぜる)
- `bool loop = true` — 最後まで再生したら先頭に戻る(false なら最後のフレームで止まる)
- `float target_weight = 1.0f` — フェードで近づける重み(0〜1)
- `float fade_speed = 0.0f` — weight を target_weight へ近づける速さ(1 秒あたりの変化量。0 なら動かさない)。target_weight が 0 のレイヤーは、weight が 0 に着いたら消える

### `ne::anim::play_desc`(構造体)

```cpp
struct play_desc
```

play() の設定

- `float fade = 0.25f` — 今のレイヤーから切り替える時間(秒)。0 なら他のレイヤーをすぐに消す
- `float speed = 1.0f` — 再生の速さ(1 で等倍)
- `bool loop = true` — 最後まで再生したら最初に戻る
- `float start_time = 0.0f` — 再生を始める時間(秒)

### `ne::anim::animator`(構造体)

```cpp
struct animator
```

アニメーターのコンポーネント。レイヤーを重ねてポーズを作る

- `skeleton_asset skeleton` — 動かすスケルトン。読み込み中は何もしない(pose も作らない)。空ならスケルトンなし(ブレンドシェイプの重みだけを動かす)
- `std::vector<animation_layer> layers` — レイヤー(後のものほど上に重なる)
- `void play( const clip_asset& clip, const play_desc& desc = {} )` — clip を鳴らし始め、他のレイヤーを fade 秒で消す(同じクリップのレイヤーが既にあれば、それを fade 秒で戻して使う)
- `void stop( float fade = 0.25f )` — すべてのレイヤーを fade 秒で消す(消えると初期のポーズ)

### `ne::anim::pose`(クラス)

```cpp
class pose final : pinned_component
```

ポーズ(エンジンが持つコンポーネント。読むだけ。決まりは ne/core/engine_component.h)。animation_world がスケルトンの読み終わった animator に付けて書き、揺れものが書き直す。ブレンドシェイプの重みのトラックがあるクリップを鳴らすと、scene::morph_weights も付けて書く。外しても次の animation_world::update() で付け直す

- `explicit pose( engine_component_key<detail::pose_access> ) noexcept` — エンジンの中だけが作る(鍵の型を使う)
- `std::span<const joint_transform> local() const noexcept` — ジョイントごとの、親から見た変換(移動・回転・拡大)
- `std::span<const glm::mat4> model() const noexcept` — ジョイントごとの、モデル空間の行列
- `std::span<const glm::mat4> skin() const noexcept` — スキンの行列(モデル空間の行列 × バインドポーズの逆行列。skin_joints の順。GPU スキニングにそのまま渡す)

### 関数・定数・型の別名・マクロ

- `void register_components( scene::component_registry& components )` — シーンのファイルに保存するコンポーネント(animator、spring_bones、joint_attachment。レイヤーの時間と重みも保存するので、読み直せば同じポーズになる)。クリップとスケルトンを読む関数は、それらの置き場を持つ側が登録する(app::animation_module。components.types().asset_loader<clip>() など)。pose は保存しない

<a id="ne-anim-deformations-h"></a>

## `ne/anim/deformations.h`

アニメーションの結果(スキンの行列とブレンドシェイプの重み)を、描画スレッドへ渡す差分に加える。gpu_scene が変形(スキニングとブレンドシェイプ)に使う。

### 関数・定数・型の別名・マクロ

- `void extract_deformations( const entt::registry& registry, scene::scene_delta& delta )` — pose と mesh_renderer を持つエンティティのスキンの行列と、scene::morph_weights と mesh_renderer を持つエンティティのブレンドシェイプの重みを delta に加える(ゲームスレッドで、animation_world::update() と scene::extract_changes() の後に呼ぶ)

<a id="ne-anim-joint_attachments-h"></a>

## `ne/anim/joint_attachments.h`

ジョイントアタッチメント: エンティティを、親のスケルトンのジョイントに付けて動かす(手に剣を持たせる、頭に帽子を載せるなど)。

```cpp
const entt::entity hat = registry.create();
registry.emplace<scene::transform>( hat );
scene::set_parent( registry, hat, fox, false );   // 親は animator(と pose)を持つエンティティ
registry.emplace<anim::joint_attachment>( hat, anim::joint_attachment{ .joint = "b_Head_05",
                                                                       .offset = { .position = { 0.1f, 0.05f, 0.0f } } } );
```

place_joint_attachments() が、子の transform(親から見たトランスフォーム)を「ジョイントのモデル空間の行列 × offset」に合わせる(値が変わったときだけ patch するので、物理・音・描画の差分にも伝わる)。フレームの secondary_animation のステージで、揺れものの後に動く(揺れたジョイントにも付く)。transform を毎フレーム書くので、付けた物の位置は offset で直す(ギズモで transform を動かしても戻る)。ジョイントは名前で指す。スケルトンに無い名前は警告を 1 回出して transform に触らない。transform は位置・回転・スケールだけなので、ジョイントに不均一なスケールがあり offset が回っていると、せん断は落ちる。

### `ne::anim::joint_attachment`(構造体)

```cpp
struct joint_attachment
```

ジョイントアタッチメントのコンポーネント。親のスケルトンのジョイントに付けて動かす

- `std::string joint` — 親のスケルトンのジョイントの名前
- `scene::transform offset` — ジョイントから見た位置・回転・拡大(付けたものをジョイントからずらす量)

### 関数・定数・型の別名・マクロ

- `void place_joint_attachments( entt::registry& registry )` — ジョイントアタッチメントの transform を、親の anim::pose のジョイントに合わせる。ゲームスレッドで、揺れものの後に呼ぶ(anim::register_systems() が secondary_animation のステージにその順で登録する)

<a id="ne-anim-skeleton-h"></a>

## `ne/anim/skeleton.h`

スケルトン(.nskel を読み込んだもの)。ジョイントの親子関係、初期のポーズ、スキンのジョイントとバインドポーズの逆行列。

ジョイントは親が必ず子より前に並ぶ(先頭から順に 親の行列 × 自分の行列 を求めればモデル空間になる)。スキンのジョイント(skin_joints)は、メッシュの頂点が指す番号からジョイントの番号への対応。

### `ne::anim::joint_transform`(構造体)

```cpp
struct joint_transform
```

ジョイントの、親から見た変換(移動・回転・拡大)

- `glm::vec3 translation = glm::vec3( 0.0f )` — 親から見た位置
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — 親から見た回転
- `glm::vec3 scale = glm::vec3( 1.0f )` — 拡大(軸ごとの倍率)
- `glm::mat4 matrix() const noexcept` — 移動・回転・拡大をまとめた行列(移動 × 回転 × 拡大の順に掛ける)

### `ne::anim::skeleton`(構造体)

```cpp
struct skeleton
```

スケルトン(.nskel を読み込んだもの)

- `guid id` — アセットの GUID
- `std::vector<i32> parents` — ジョイントごとの親の番号(no_parent か、自分より前の番号)
- `std::vector<joint_transform> rest` — 初期のポーズ(アニメーションが動かさないジョイントはこのまま)
- `std::vector<std::string> names` — ジョイントの名前(ジョイントの番号の順)
- `std::vector<u32> skin_joints` — スキンのジョイントの番号 → ジョイントの番号の表(メッシュの頂点が指すのはスキンのジョイントの番号)
- `std::vector<glm::mat4> inverse_bind` — スキンのジョイントごとのバインドポーズの逆行列
- `u32 joint_count() const noexcept` — ジョイントの数
- `u32 skin_joint_count() const noexcept` — スキンのジョイントの数
- `i32 find_joint( std::string_view name ) const noexcept` — 名前が name のジョイントの番号(無ければ -1)
- `static constexpr std::string_view asset_type = "skeleton"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "スケルトン"` — ログに出すアセットの種類の名前
- `static result<skeleton> load( std::vector<std::byte> file, const guid& asset_id )` — 変換済みのファイルを検証してスケルトンにする

### 関数・定数・型の別名・マクロ

- `inline constexpr i32 no_parent = -1` — ルートのジョイントの親の番号
- `using skeleton_asset = asset::asset<skeleton>` — スケルトンのアセット参照
- `using skeleton_assets = asset::file_assets<skeleton>` — スケルトンのアセットのストレージ
- `void local_to_model( const skeleton& skel, std::span<const joint_transform> local, std::span<glm::mat4> model ) noexcept` — ジョイントごとの変換(親から見た)から、モデル空間の行列を求める(ルート × … × 親 × 自分)
- `void skin_matrices( const skeleton& skel, std::span<const glm::mat4> model, std::span<glm::mat4> skin ) noexcept` — スキンの行列(モデル空間の行列 × バインドポーズの逆行列。skin_joints の順)。GPU スキニングにそのまま渡す

<a id="ne-anim-spring_bones-h"></a>

## `ne/anim/spring_bones.h`

揺れもの(spring bone)。髪・しっぽ・布の端などのジョイントの鎖を、体の動きに遅れて揺らす二次的な動き。計算は VRM 1.0 の SpringBone(VRMC_springBone)と同じ。パラメータの意味も同じなので、VRM の値をそのまま使える。

```cpp
registry.emplace<anim::spring_bones>( fox, anim::spring_bones{
    .chains = { { .joints = { "b_Tail01_012" }, .stiffness = 2.0f, .drag = 0.3f, .gravity_power = 0.3f } },
    .colliders = { { .joint = "b_Hip_01", .shape = anim::spring_sphere{ .offset = { 0.1f, 0, 0 }, .radius = 0.08f } } } } );
```

ジョイントごとに、ボーンの先端(次のジョイント、末端なら仮の先端)のワールドの位置と、前のステップの位置を持つ。固定ステップ(120 Hz)ごとに、先端の位置を次の順に動かす:

1. 慣性: 前のステップからの動き × ( 1 − drag )
2. 戻る力: アニメーションのポーズのボーンの向きへ stiffness × 刻み
3. 重力: gravity_dir × gravity_power × 刻み
4. 長さ: 付けルートからボーンの長さに戻す
5. 当たり: collider の球・カプセル(+ hit_radius)の外へ押し出し、長さに戻す

動かした後、ジョイントの回転を「アニメーションのボーンの向き → 求めた先の向き」の最小の回転で直す(子へ伝わる)。結果は anim::pose(model と skin)を書き直す。animation_world がポーズを作った後、フレームの secondary_animation のステージで動く。

ジョイントは名前で指す(シーンのファイルに保存でき、インスペクターで直せる)。スケルトンが読み終わったら番号に直す。強さなどの値は毎ステップ spring_bones から読むので、patch しても揺れは続く。計算は、初めて動くとき、ジョイントの並びか collider を変えたとき、スケルトンが変わったとき、エンティティが 1 フレームに reset_distance より大きく動いたとき(瞬間移動)に、アニメーションのポーズからやり直す。

### `ne::anim::spring_chain`(構造体)

```cpp
struct spring_chain
```

ジョイントの鎖と揺れ方

- `std::vector<std::string> joints` — ルートから末端へのジョイントの名前(並びは親から子)。1 つだけなら、そのジョイントから最初の子をたどって末端まで。最後のジョイントには、自分の初期のポーズの移動(親から自分へのボーン)と同じ向き・長さの仮の先端を付ける
- `float stiffness = 1.0f` — アニメーションのポーズの向きへ戻る強さ(1 秒あたりに動かす長さ、m)
- `float drag = 0.4f` — 動きを抑える強さ(0〜1。大きいほど動きが早く止まる)
- `float gravity_power = 0.0f` — 重力の強さ(1 秒あたりに動かす長さ、m)
- `glm::vec3 gravity_dir = glm::vec3( 0.0f, -1.0f, 0.0f )` — 重力の向き(ワールドの向き)
- `float hit_radius = 0.02f` — ボーンの先端の当たりの半径(m)
- `std::vector<u32> colliders` — 当たる spring_bones::colliders の番号(空なら全部)

### `ne::anim::spring_sphere`(構造体)

```cpp
struct spring_sphere
```

ジョイントに付ける当たりの形(ジョイントから見た位置。大きさはエンティティの拡大に影響されない m)

- `glm::vec3 offset = glm::vec3( 0.0f )` — ジョイントから見た中心の位置(m)
- `float radius = 0.05f` — 半径(m)

### `ne::anim::spring_capsule`(構造体)

```cpp
struct spring_capsule
```

ジョイントに付ける当たりのカプセル(ジョイントから見た 2 点を結ぶ)

- `glm::vec3 offset = glm::vec3( 0.0f )` — カプセルの一方の端(ジョイントから見た位置、m)
- `glm::vec3 tail = glm::vec3( 0.0f )` — カプセルのもう一方の端(ジョイントから見た位置、m)
- `float radius = 0.05f` — 半径(m)

### `ne::anim::spring_collider`(構造体)

```cpp
struct spring_collider
```

揺れものの当たり 1 つ(付けるジョイントと形)

- `std::string joint` — 付けるジョイントの名前
- `spring_shape shape = spring_sphere{}` — 当たりの形

### `ne::anim::spring_bones`(構造体)

```cpp
struct spring_bones
```

揺れもののコンポーネント。animator(と pose)を持つエンティティに付ける

- `std::vector<spring_chain> chains` — 揺らすジョイントの鎖
- `std::vector<spring_collider> colliders` — 鎖が避ける当たり
- `float reset_distance = 1.0f` — 1 フレームにこれより大きく動いたら計算をやり直す(m)

### `ne::anim::spring_bone_statistics`(構造体)

```cpp
struct spring_bone_statistics
```

揺れものの更新の計測値

- `u32 entities = 0` — 直前の update() で揺らしたエンティティの数
- `u32 joints = 0` — 直前の update() で揺らしたジョイントの数
- `u32 steps = 0` — 進めた固定ステップの合計(全エンティティ。ステップはジョイントの数によらず 1 つと数える)
- `double update_ms = 0.0` — 直前の update() にかかった時間(ミリ秒)

### `ne::anim::spring_bone_world`(クラス)

```cpp
class spring_bone_world final : non_copyable
```

シーンの揺れもの。シーンごとに1つ持ち、ゲームスレッドで secondary_animation のステージに update() する(anim::register_systems( schedule, animation, &springs ) が登録する)。spring_bones と animator と pose を持つエンティティを、ジョブシステムで並列に揺らす

- `static constexpr float step = 1.0f / 120.0f` — 揺れものの計算を進める固定ステップの長さ(秒)
- `static constexpr u32 max_steps = 4` — 1 回の update() で進める固定ステップの数の上限(超えた分の時間は捨てる)
- `spring_bone_world( scene::scene& world, job::scheduler& jobs )` — シーンと、鎖を並列に揺らすジョブシステムを受け取って作る
- `void update( float delta_time )` — delta_time が 0(一時停止)なら進めず、前の先端の位置でポーズだけを直す(アニメーションがポーズを作り直すので)
- `const spring_bone_statistics& statistics() const noexcept` — 直前の update() の計測値

### 関数・定数・型の別名・マクロ

- `using spring_shape = std::variant<spring_sphere, spring_capsule>` — 当たりの形(球かカプセル)
