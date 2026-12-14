# audio — 音

音。デバイス(XAudio2・テスト用の偽物・音を出さない null)は `audio_device` の後ろに隠す。

- `audio_device::create_or_null()` は、デバイスが無くても動く(音を出さずに進める)。
- `audio_world` はシーンごとに 1 つあり、audio のステージで、音源とリスナーのコンポーネントをボイスに反映する(アプリでは `app::audio_module` が持つ)。位置による定位の計算は `spatial.h`。
- BGM は `music_player`(クロスフェード・フェード・一時停止)。
- 音のアセットは `.nsound`(`sound.h`)。ストリーミングの音は Ogg Vorbis を少しずつデコードする(`sound_stream.h`)。

## ヘッダー

- [`ne/audio/audio_device.h`](#ne-audio-audio_device-h) — 音を鳴らすデバイスのインターフェース
- [`ne/audio/audio_world.h`](#ne-audio-audio_world-h) — シーンの音を毎フレーム進める
- [`ne/audio/components.h`](#ne-audio-components-h) — 音のコンポーネント
- [`ne/audio/music_player.h`](#ne-audio-music_player-h) — 音楽(BGM)を鳴らす(クロスフェード・フェード)
- [`ne/audio/sound.h`](#ne-audio-sound-h) — 音のアセット(.nsound)
- [`ne/audio/sound_stream.h`](#ne-audio-sound_stream-h) — 音を少しずつ PCM にする
- [`ne/audio/spatial.h`](#ne-audio-spatial-h) — 位置を持つ音の計算(減衰と定位)

<a id="ne-audio-audio_device-h"></a>

## `ne/audio/audio_device.h`

音を鳴らすデバイス(ボイス = 再生中の音の1つ)のインターフェース。実装は 3 つ:

- create(): 音の出力のデバイス。Windows では XAudio2(engine/src/audio/xaudio2_device.cpp)、テストでは偽物(tests/support/fake_audio.cpp)。rhi と同じく、create() の定義はリンクで選ぶ
- create_null(): 何も鳴らさないデバイス(engine/src/audio/null_audio_device.cpp)。操作は受け付け、ボイスは作らない(統計は 0)
- create_or_null(): create() し、作れなければ(出力のデバイスの無い PC)警告をログに出して create_null()。app::audio_module とエディタ(試聴とプレイするシーンで 1 つを分け合う)が使う

操作はすべてゲームスレッドから。変更(開始、止める、音量、ピッチ)は update() でまとめて反映する(XAudio2 の operation set。同じフレームに始めたボイスは同時に鳴り始める)。音を混ぜる処理は XAudio2 のスレッドで動く。

ボイスの数の上限や優先度は持たない(audio::audio_world が決める)。

- ストリーミングの音(sound::streamed())は、ボイスごとに数個のバッファを回し、デバイスのスレッドで鳴らしながら次をデコードする(audio/sound_stream.h)。間に合わなかった回数は stream_underruns()
- ボイスはバス(audio_bus)に出す。バスごとに音量を変えられる(設定画面の「BGM」「効果音」など)。master はすべての出力先
- ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る(sound.h)

### `ne::audio::voice_id`(構造体)

```cpp
struct voice_id
```

ボイスの番号(番号 24 bit + 世代 8 bit。止まったボイスの番号は使い回すので、古い番号の操作は無視される)

- `u32 value = 0xFFFFFFFFu` — 番号と世代(無効なら 0xFFFFFFFF)
- `explicit operator bool() const noexcept` — 有効な番号

### `ne::audio::audio_bus`(列挙)

```cpp
enum class audio_bus : u8
```

音の出力先のまとまり。音量はバスの音量 × master の音量が掛かる

- `master` — 全体(ボイスの出力先にはしない。set_bus_volume() で全体の音量)
- `music` — BGM のバス
- `sfx` — 効果音・環境音のバス
- `voice` — 台詞のバス

### `ne::audio::voice_params`(構造体)

```cpp
struct voice_params
```

ボイスを鳴らすときの設定(音量・ピッチ・ループ・バス)

- `float volume = 1.0f` — 音量(1 で元の大きさ)
- `float pitch = 1.0f` — 再生の速さ(1 で元の高さ。2 で 1 オクターブ上)。0.25〜4
- `bool loop = false` — 最後まで鳴らしたら最初に戻る
- `std::optional<float> pan` — -1(左)〜 1(右)の等パワーのパン。無ければ元のチャンネルのまま(モノラルは左右に同じ大きさ)
- `u64 start_frame = 0` — 鳴らし始める位置(フレーム。ループでは loop_end の後 loop_start に戻る)
- `audio_bus bus = audio_bus::sfx` — 出力先のバス(master を指定すると sfx に出す)

### `ne::audio::device_desc`(構造体)

```cpp
struct device_desc
```

オーディオデバイスを作る設定(出力のチャンネル数・ボイスの数など)

- `bool debug = false` — XAudio2 のデバッグの出力(エラーと警告をデバッガーに出す)

### `ne::audio::audio_device`(クラス)

```cpp
class audio_device : non_copyable
```

音を鳴らすデバイスのインターフェース(実装は XAudio2・null・テスト用)

- `static result<std::unique_ptr<audio_device>> create( const device_desc& desc = {} )` — XAudio2 のデバイスを作る(出力のデバイスが無ければ失敗)
- `static std::unique_ptr<audio_device> create_null()` — 音を出さないデバイスを作る
- `static std::unique_ptr<audio_device> create_or_null( const device_desc& desc = {} )` — create() し、作れなければ警告をログに出して create_null()
- `virtual voice_id play( const sound_asset& sound, const voice_params& params ) = 0` — sound(ready のもの)を鳴らすボイスを作る。次の update() で鳴り始める。作れなければ無効な番号
- `virtual void stop( voice_id voice ) = 0` — ボイスを止める
- `virtual void set_volume( voice_id voice, float volume ) = 0` — ボイスの音量を変える
- `virtual void set_pitch( voice_id voice, float pitch ) = 0` — ボイスのピッチを変える(1 で等倍)
- `virtual void set_pan( voice_id voice, float pan ) = 0` — ボイスの左右の位置を変える(-1 左〜1 右。元のチャンネルのままのボイスも、パンした出力に変わる)
- `virtual void set_paused( voice_id voice, bool paused ) = 0` — 一時停止する・止めた所から続ける(ストリーミングの音も)
- `virtual std::optional<u64> position( voice_id voice ) const = 0` — 再生の位置(音のフレーム。ループは loop_start に戻った後の位置)。鳴っていなければ無し
- `virtual void set_bus_volume( audio_bus bus, float volume ) = 0` — バスの音量(1 で元の大きさ)。すぐに反映する
- `virtual float bus_volume( audio_bus bus ) const = 0` — バスの音量
- `virtual bool playing( voice_id voice ) const = 0` — 鳴っている(か、次の update() で鳴り始める)。止めたボイスと、最後まで鳴ったボイスは false
- `virtual void update() = 0` — 変更をまとめて反映し、鳴り終わったボイスを片付ける(1 フレームに 1 回。デバイスを分け合うなら、使う側がそれぞれ呼んでよい)
- `virtual void release_stopped() = 0` — 止めたボイスが持つ音の参照を、その場で手放す(update() を待たない)。デバイスを分け合っていて、デバイスより先に音の置き場を壊すときに、自分のボイスを止めた後で呼ぶ(app::audio_module・エディタの試聴)。鳴っているボイスはそのまま
- `virtual u32 active_voices() const = 0` — 鳴っているボイスの数
- `virtual u32 stream_underruns() const = 0` — ストリーミングの音のデコードが間に合わず、途切れた回数(作ってから)
- `virtual u32 output_sample_rate() const = 0` — 出力のデバイスのサンプリングレート(Hz)
- `virtual u32 output_channels() const = 0` — 出力のチャンネルの数

### 関数・定数・型の別名・マクロ

- `inline constexpr u32 audio_bus_count = 4` — バスの数

<a id="ne-audio-audio_world-h"></a>

## `ne/audio/audio_world.h`

シーンの音。シーンごとに1つ持ち、ゲームスレッドで使う(アプリでは app::audio_module が持ち、ステージに登録する)。

```cpp
audio::audio_world audio( device, scene );
registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sounds.load( hum ) } );   // ループして鳴り続ける音
registry.emplace<audio::audio_listener>( camera );
audio.play_one_shot( sounds.load( hit ), { .volume = 0.5f, .position = point } );               // 一回だけ鳴らす音
audio.music().play( sounds.load( bgm ), { .crossfade = 2.0f } );                                 // BGM(music_source を置いてもよい)
...
audio::register_systems( runtime.schedule(), audio );   // audio のステージで audio.update( frame.delta_time ) を呼ぶ
(描画のフレームの経過時間。補間した transform の動きから速さを求める)
```

- 音源(audio_source のエンティティ)はリスナーからの距離・左右・ドップラー効果を毎フレーム計算してボイスに反映する(計算は audio/spatial.h)。聞こえないほど遠い音源はボイスを持たず、再生の位置だけを進める
- ボイスの数が上限(既定 64)に達したら、小さい音から止める。止められた音源は空きが出たら(か、十分に大きくなったら)途中から鳴る。一回だけ鳴らす音は、上限で止められたらそこで終わる
- 読み込み中の音: 音源は読み終わってから鳴り始める。一回だけ鳴らす音は鳴らさない(遅れて鳴ると不自然なので捨てる)
- BGM: music() の music_player(ボイスの数の上限に数えない)。シーンに music_source があれば、その曲を鳴らす(曲が変われば crossfade 秒で入れ替え、music_source を外すと crossfade 秒で消える。music_source が無い間は music() を直接使える)

コンポーネントの変化の受け取り方: 変化はその場ではボイスに反映せず、記録だけする(シグナルの中で音のデバイスに触らない)。

| 変化                         | 記録 / 後片付け                    | 反映                                   |
| --- | --- | --- |
| audio_source の patch        | 鳴らし直すもの                     | update() の最初の段(ボイスを止め、最初から鳴らし直す) |
| audio_source の削除          | (その場で後片付け)ボイスの状態を外す | ―                                      |
| ボイスの状態の削除               | (その場で後片付け)ボイスを止める     | ―                                      |

位置(transform)とリスナーは毎フレーム update() が読むので、記録しない。

シーンは audio_world より長く生きている必要がある。audio_world は内部のコンポーネント(ボイスの状態)をシーンに置く。

### `ne::audio::world_desc`(構造体)

```cpp
struct world_desc
```

シーンの音を作る設定

- `u32 max_voices = 64` — 同時に鳴らすボイスの数の上限

### `ne::audio::play_desc`(構造体)

```cpp
struct play_desc
```

play() の設定

- `float volume = 1.0f` — 音量
- `float pitch = 1.0f` — ピッチ(1 で等倍)
- `std::optional<glm::vec3> position` — 音を出す位置(有れば位置を持つ音にする。減衰と左右だけで、ドップラー効果は無し)
- `spatial_desc spatial` — 位置を持つ音の設定
- `audio_bus bus = audio_bus::sfx` — 出力先のバス

### `ne::audio::audio_statistics`(構造体)

```cpp
struct audio_statistics
```

update() / play_one_shot() で数えたもの(作ってからの合計)

- `u32 started = 0` — 鳴らした回数(音源が途中から鳴り直したものを含む)
- `u32 stolen = 0` — ボイスの数の上限のために止めた回数
- `u32 dropped = 0` — 一回だけ鳴らす音のうち、上限・読み込み中・遠すぎて鳴らさなかった

### `ne::audio::audio_world`(クラス)

```cpp
class audio_world final : non_copyable
```

シーンの音。audio_source を持つエンティティとリスナーを、ボイスに反映する

- `audio_world( audio_device& device, scene::scene& world, const world_desc& desc = {} )` — デバイスとシーンを受け取って作る
- `~audio_world()` — 鳴っているボイスをすべて止めて壊す
- `bool play_one_shot( const sound_asset& sound, const play_desc& play = {} )` — 一回だけ鳴らす。鳴らせたら true。位置は直前の update() のリスナーから計算する
- `void update( float delta_time )` — 音源とリスナーを読んでボイスに反映し、デバイスに変更を送る(1 フレームに 1 回)
- `void stop_all()` — 一回だけ鳴らす音と BGM を止め、音源を鳴り終わったことにする(patch で鳴らし直せる)
- `music_player& music() noexcept` — BGM を鳴らすもの
- `u32 playing_count() const noexcept` — ボイスを持って鳴っている音の数
- `u32 virtual_count() const noexcept` — 聞こえる所にあるのにボイスを持たない音源(直前の update())
- `const listener_pose& listener() const noexcept` — 今のリスナー
- `const audio_statistics& statistics() const noexcept` — 計測値(鳴っているボイスの数など)

### 関数・定数・型の別名・マクロ

- `void register_systems( scene::frame_schedule& schedule, audio_world& world )` — audio のステージに world.update( frame.delta_time ) を登録する(world は schedule.clear() まで生かしておく)。時間が止まっている間(delta_time が 0。エディタの編集中・一時停止)は呼ばない(音源は鳴り始めず、鳴っているボイスはそのまま)

<a id="ne-audio-components-h"></a>

## `ne/audio/components.h`

音のコンポーネント(audio::audio_world が毎フレーム読む)。

```cpp
registry.emplace<audio::audio_source>( e, audio::audio_source{ .sound = sounds.load( id ) } );   // 付けると鳴り始める
registry.remove<audio::audio_source>( e );                                                       // 外すと止まる
registry.emplace<audio::audio_listener>( camera );                                               // 聞く位置(1 つだけ)
registry.emplace<audio::music_source>( e, audio::music_source{ .music = sounds.load( bgm ) } );   // シーンの BGM(1 つだけ)
```

- 位置は scene::transform から読む(親があればワールドの位置。無ければリスナーの位置)。速さは transform の変化から求める(ドップラー効果)
- 中身を変えて鳴らし直すときは registry.patch<audio_source>()(最初から鳴らす。ループしない音を再び鳴らすのにも使う)
- ボイスの数が足りないときや遠すぎるときは、ボイスを持たずに再生の位置だけを進める(聞こえる所へ来たら途中から鳴る)
- music_source は audio_world の music_player が鳴らす(曲が変われば crossfade 秒で入れ替え、外すと crossfade 秒で消える)

### `ne::audio::audio_source`(構造体)

```cpp
struct audio_source
```

音源のコンポーネント(付けると鳴らし、外すと止める)

- `sound_asset sound` — 鳴らす音(読み込み中なら、読み終わってから鳴り始める)
- `float volume = 1.0f` — 音量
- `float pitch = 1.0f` — ピッチ(1 で等倍)
- `bool loop = true` — 最後まで鳴らしたら最初に戻る
- `bool positional = true` — false: 位置を持たない(減衰・左右・ドップラー効果が無い)
- `spatial_desc spatial` — 位置を持つ音の設定
- `audio_bus bus = audio_bus::sfx` — 出力先のバス

### `ne::audio::music_source`(構造体)

```cpp
struct music_source
```

シーンの BGM。シーンに1つ(複数あれば最初のもの)。ボイスは music のバスに出す

- `sound_asset music` — 鳴らす曲(読み込み中なら、読み終わってから鳴り始める)
- `float volume = 1.0f` — 音量
- `bool loop = true` — 最後まで鳴らしたら最初に戻る
- `float fade_in = 0.0f` — 最初の曲のフェードインの時間(秒)
- `float crossfade = 1.0f` — 曲を変えたとき・外したときのクロスフェードの時間(秒)

### `ne::audio::audio_listener`(構造体)

```cpp
struct audio_listener
```

リスナー。シーンに1つ(複数あれば最初のもの。無ければ原点で -Z を向く)

- `float volume = 1.0f` — 全体の音量(1 で元の大きさ)

### 関数・定数・型の別名・マクロ

- `void register_components( scene::component_registry& components )` — シーンのファイルに保存するコンポーネント(audio_source、audio_listener、music_source)。音を読む関数は、音を持つ側が登録する(components.types().asset_loader<sound>())

<a id="ne-audio-music_player-h"></a>

## `ne/audio/music_player.h`

音楽(BGM)を鳴らす。曲の切り替えのクロスフェード、フェードイン・アウト、一時停止、音量の変化を受け持つ。ゲームスレッドで使う。

```cpp
audio::music_player music( device );
music.play( sounds.load( title ), { .fade_in = 1.0f } );
music.play( sounds.load( battle ), { .crossfade = 2.0f } );   // 今の曲を 2 秒で消しながら次を鳴らす
music.update( delta_time );                                    // 1 フレームに 1 回(audio_world が持つものは audio_world が呼ぶ)
```

- ボイスは music のバスに出す。長い曲は cook のメタファイルで stream=true にする(鳴らしながらデコードする)
- ループの範囲(loop_start / loop_end)があれば、イントロの後はその範囲を繰り返す
- 読み込み中の曲は、読み終わってから鳴らし始める(フェードもそこから)
- 鳴っている曲と同じ曲を play() しても最初には戻らない(音量だけ変える)。最初から鳴らすなら restart

### `ne::audio::music_play`(構造体)

```cpp
struct music_play
```

play() の設定(フェードの秒数・音量・ループ)

- `float volume = 1.0f` — 音量
- `bool loop = true` — 最後まで鳴らしたら最初に戻る
- `float fade_in = 0.0f` — フェードインの時間(秒。0 ならすぐ volume にする)
- `float crossfade = 0.0f` — 今の曲をフェードアウトする時間(秒。0 ならすぐ止める)
- `u64 start_frame = 0` — 鳴らし始める位置(フレーム)
- `bool restart = false` — 同じ曲が鳴っていても最初から(start_frame から)鳴らし直す

### `ne::audio::music_player`(クラス)

```cpp
class music_player final : non_copyable
```

BGM を鳴らす(曲の切り替え・フェード・一時停止)

- `explicit music_player( audio_device& device )` — デバイスを受け取って作る
- `~music_player()` — 鳴っている曲をすぐに止めて壊す
- `void play( const sound_asset& music, const music_play& request = {} )` — 曲を鳴らす(鳴っている曲があればクロスフェードする)
- `void stop( float fade_seconds = 0.0f )` — 止める(fade_seconds でフェードアウト)
- `void set_paused( bool on )` — 一時停止する・続ける(フェードも止まる)
- `void set_volume( float volume, float time = 0.0f )` — 今の曲の音量を time 秒かけて変える
- `void update( float delta_time )` — フェードを進め、読み終わった曲を鳴らし始め、音量をボイスに反映する
- `const sound_asset& current() const noexcept` — 今の曲(止めた・鳴り終わったら空)
- `bool paused() const noexcept` — 一時停止している
- `bool fading_out() const noexcept` — フェードアウトしている曲がある
- `std::optional<u64> position() const` — 今の曲の再生の位置(フレーム。読み込み中・鳴っていなければ無し)
- `std::optional<double> position_seconds() const` — 今の曲の再生位置(秒。鳴っていなければ nullopt)

<a id="ne-audio-sound-h"></a>

## `ne/audio/sound.h`

音のアセット(.nsound を読み込んだもの)と、そのストレージ。

- PCM の音(効果音など): サンプルをメモリに置いたまま再生する(XAudio2 がそのまま読む)
- ストリーミングの音(BGM など。cook のメタファイルの stream=true): Ogg Vorbis のままメモリに置き、鳴らしながら少しずつデコードする(audio/sound_stream.h)。3 分のステレオで約 3 MB

再生中のボイスは sound_asset の参照を持つので、鳴っている間はデータが解放されない。ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る(イントロを付けて途中から繰り返せる)。

### `ne::audio::sound`(構造体)

```cpp
struct sound
```

samples と encoded は file の中を指すので、移すだけ(コピーすると元の file を指したままになる)

- `sound() = default` — 空で作る
- `guid id` — アセットの GUID
- `asset::sound_format::codec format = asset::sound_format::codec::pcm_s16` — 中身の形式(PCM か Ogg Vorbis)
- `u32 sample_rate = 0` — サンプリング周波数(Hz)
- `u32 channels = 0` — チャンネルの数(1 か 2)
- `u64 frame_count = 0` — フレームの数
- `u64 loop_start = 0` — ループの始まり(フレーム)
- `u64 loop_end = 0` — フレーム(loop_start < loop_end <= frame_count)
- `std::vector<std::byte> file` — ファイルの中身(samples と encoded はこの中を指す)
- `std::span<const i16> samples` — PCM のとき: サンプル(チャンネルを交互に並べた 16bit)
- `std::span<const std::byte> encoded` — ストリーミングのとき: Ogg Vorbis のデータ
- `bool streamed() const noexcept` — ストリーミングで鳴らす音(Ogg Vorbis)
- `double duration() const noexcept` — 長さ(秒)
- `static constexpr std::string_view asset_type = "sound"` — 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
- `static constexpr std::string_view label = "音"` — ログに出すアセットの種類の名前
- `static result<sound> load( std::vector<std::byte> file_bytes, const guid& asset_id )` — 変換済みのファイルを検証して音にする

### 関数・定数・型の別名・マクロ

- `using sound_asset = asset::asset<sound>` — 音のアセット参照
- `using sound_assets = asset::file_assets<sound>` — 音のアセットのストレージ(非同期の読み込み。asset/file_assets.h)。再生中のボイスが参照を持つので、audio_device より後に破棄する
- `sound make_pcm_sound( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start = 0, u64 loop_end = 0 )` — メモリの PCM(チャンネルを交互に並べた 16bit)から音を作る(エディタの試聴。loop_end が 0 なら最後まで。範囲は収める)。アセットにするには asset::memory_assets<sound>
- `u64 advance_position( const sound& s, u64 start, u64 advanced, bool loop ) noexcept` — 再生の位置: start から advanced フレーム進んだ所(loop なら loop_end で loop_start に戻る。ループしなければ frame_count で止まる)

<a id="ne-audio-sound_stream-h"></a>

## `ne/audio/sound_stream.h`

音を少しずつ PCM にする(ストリーミングの音は Ogg Vorbis をデコードし、PCM の音はそのままコピーする)。音のデバイスが、鳴らしながら次のバッファを作るのに使う。1 つのスレッドから使う(デバイスのデコードのスレッドなど)。

```cpp
auto stream = audio::sound_stream::open( sound );
const u32 frames = ( *stream )->read( buffer, true );   // ループ: loop_end まで来たら loop_start から続ける
```

### `ne::audio::sound_stream`(クラス)

```cpp
class sound_stream final : non_copyable
```

音を少しずつ PCM にする(ストリーミングの音はデコードし、PCM の音はそのままコピーする)

- `static result<std::unique_ptr<sound_stream>> open( const sound_asset& sound, u64 start_frame = 0 )` — sound は ready のもの。参照を持つので、ストリームがある間はデータが解放されない
- `u32 read( std::span<i16> out, bool loop )` — out(チャンネルを交互に並べる)に、入るだけのフレームを書いて、書いたフレームの数を返す(0 なら終わり)。loop なら loop_end で loop_start に戻って続ける(つなぎ目は途切れない)。ループしなければ frame_count で終わる
- `result<void> seek( u64 frame )` — 次に読むフレームを変える(frame_count より後なら終わり)
- `u64 position() const noexcept` — 次に読むフレームの位置
- `const sound& source() const noexcept` — 元の音

<a id="ne-audio-spatial-h"></a>

## `ne/audio/spatial.h`

位置を持つ音の計算(ステレオの定位)。OS とデバイスに依存しない計算だけを置く(audio_world が使う)。

- 距離による減衰: min_distance までは 1、max_distance で 0(rolloff の曲線)
- 左右: リスナーの右方向への成分から等パワーのパン(中央で左右とも 1/√2)。前後は区別しない
- ドップラー効果: 音源とリスナーの、互いを結ぶ向きの速さから再生の速さの倍率を求める(音速 343 m/s)

### `ne::audio::rolloff`(列挙)

```cpp
enum class rolloff : u8
```

距離による減衰の曲線

- `inverse` — 近くで急に、遠くでゆっくり小さくなる(1/距離 の形を max_distance で 0 になるように直したもの)
- `linear` — min_distance から max_distance まで直線で
- `none` — 小さくならない(max_distance より遠くでも鳴る)

### `ne::audio::spatial_desc`(構造体)

```cpp
struct spatial_desc
```

位置を持つ音の設定(距離による減衰・ドップラー)

- `float min_distance = 1.0f` — 減衰の始まる距離(m。これより近いと減衰せず、左右も中央へ寄せる)
- `float max_distance = 40.0f` — これより遠いと聞こえない(rolloff::none を除く)
- `rolloff curve = rolloff::inverse` — 距離による減衰の曲線
- `float doppler = 1.0f` — ドップラー効果の強さ(0 で無し)

### `ne::audio::listener_pose`(構造体)

```cpp
struct listener_pose
```

リスナー(カメラなど)。向きは -Z が前、+X が右(カメラと同じ)

- `glm::vec3 position = glm::vec3( 0.0f )` — 位置
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — 向き
- `glm::vec3 velocity = glm::vec3( 0.0f )` — 速度(ドップラーに使う。m/s)

### `ne::audio::stereo_gains`(構造体)

```cpp
struct stereo_gains
```

左右のスピーカーの音量

- `float left = 0.0f` — 左の音量
- `float right = 0.0f` — 右の音量

### `ne::audio::spatial_result`(構造体)

```cpp
struct spatial_result
```

位置を持つ音の計算の結果(左右の音量・ピッチの倍率)

- `float gain = 0.0f` — 距離による減衰(0〜1。音量に掛ける)
- `float pan = 0.0f` — 左右の位置(-1 左〜1 右)
- `float pitch = 1.0f` — ドップラー効果による再生の速さの倍率

### 関数・定数・型の別名・マクロ

- `inline constexpr float speed_of_sound = 343.0f` — 音の速さ(m/s)
- `float attenuation( float distance, const spatial_desc& desc ) noexcept` — 距離による減衰(0〜1)
- `stereo_gains pan_gains( float pan ) noexcept` — 等パワーのパン(left² + right² = 1)
- `float doppler_ratio( const glm::vec3& to_source, const glm::vec3& source_velocity, const glm::vec3& listener_velocity, float factor ) noexcept` — to_source: リスナーから音源への単位ベクトル。速さは音速の半分で切り詰める
- `spatial_result spatialize( const listener_pose& listener, const glm::vec3& source_position, const glm::vec3& source_velocity, const spatial_desc& desc ) noexcept` — リスナーと音源の位置・速度から、左右の音量とドップラーのピッチを求める
