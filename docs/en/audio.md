# audio — Audio

Audio. The device (XAudio2, a fake for tests, a silent null device) is hidden behind `audio_device`.

- `audio_device::create_or_null()` works even without a device (it proceeds without making sound).
- There is one `audio_world` per scene, which applies source and listener components to voices in the audio stage (held by `app::audio_module` in applications). Positional panning is computed in `spatial.h`.
- BGM uses `music_player` (crossfades, fades, pause).
- Sound assets are `.nsound` (`sound.h`). Streamed sounds decode Ogg Vorbis bit by bit (`sound_stream.h`).

## Headers

- [`ne/audio/audio_device.h`](#ne-audio-audio_device-h) — Interface of the device that plays sounds
- [`ne/audio/audio_world.h`](#ne-audio-audio_world-h) — Advances the scene's audio every frame
- [`ne/audio/components.h`](#ne-audio-components-h) — Audio components
- [`ne/audio/music_player.h`](#ne-audio-music_player-h) — Plays music (crossfades, fades)
- [`ne/audio/sound.h`](#ne-audio-sound-h) — Sound assets (.nsound)
- [`ne/audio/sound_stream.h`](#ne-audio-sound_stream-h) — Decodes sounds into PCM a little at a time
- [`ne/audio/spatial.h`](#ne-audio-spatial-h) — Positional audio math (attenuation and panning)

<a id="ne-audio-audio_device-h"></a>

## `ne/audio/audio_device.h`

Interface of the device that plays sounds (voice = one playing sound). Three implementations:

- create(): audio output device. XAudio2 on Windows (engine/src/audio/xaudio2_device.cpp), a fake in tests (tests/support/fake_audio.cpp). As with rhi, the definition of create() is chosen at link time
- create_null(): a device that plays nothing (engine/src/audio/null_audio_device.cpp). Accepts operations and creates no voices (statistics are 0)
- create_or_null(): create(), and if that fails (PCs without an output device) logs a warning and uses create_null(). Used by app::audio_module and the editor (preview and the played scene share one)

All operations are from the game thread. Changes (start, stop, volume, pitch) are applied together in update() (XAudio2 operation sets; voices started in the same frame start together). Mixing runs on XAudio2's thread.

There are no voice limits or priorities (audio::audio_world decides those).

- Streamed sounds (sound::streamed()) rotate a few buffers per voice, decoding the next while the device thread plays (audio/sound_stream.h). Number of times decoding fell behind: stream_underruns()
- Voices output to a bus (audio_bus). Volume can be changed per bus ("BGM", "SFX" in settings screens, ...). master is the destination of everything
- Looping sounds play from the start to loop_end, then return to loop_start (sound.h)

### `ne::audio::voice_id`(struct)

```cpp
struct voice_id
```

Voice id (24-bit index + 8-bit generation; stopped voice indices are reused, so operations on old ids are ignored)

- `u32 value = 0xFFFFFFFFu` — Index and generation (0xFFFFFFFF if invalid)
- `explicit operator bool() const noexcept` — A valid id

### `ne::audio::audio_bus`(enum)

```cpp
enum class audio_bus : u8
```

A group of audio destinations. Volume is bus volume × master volume

- `master` — Everything (not used as a voice destination; set_bus_volume() sets the overall volume)
- `music` — The music bus
- `sfx` — Bus for sound effects and ambient sounds
- `voice` — Bus for dialogue

### `ne::audio::voice_params`(struct)

```cpp
struct voice_params
```

Settings for playing a voice (volume, pitch, loop, bus)

- `float volume = 1.0f` — Volume (1 is the original level)
- `float pitch = 1.0f` — Playback speed (1 is the original pitch; 2 is one octave up). 0.25–4
- `bool loop = false` — Returns to the start after playing to the end
- `std::optional<float> pan` — Equal-power pan from -1 (left) to 1 (right). If absent, original channels (mono is equal on both sides)
- `u64 start_frame = 0` — Start position (frames; loops return to loop_start after loop_end)
- `audio_bus bus = audio_bus::sfx` — Output bus (specifying master outputs to sfx)

### `ne::audio::device_desc`(struct)

```cpp
struct device_desc
```

Settings for creating an audio device (output channels, voice count, ...)

- `bool debug = false` — XAudio2 debug output (errors and warnings to the debugger)

### `ne::audio::audio_device`(class)

```cpp
class audio_device : non_copyable
```

Interface of the device that plays sounds (implementations: XAudio2, null, test)

- `static result<std::unique_ptr<audio_device>> create( const device_desc& desc = {} )` — Creates an XAudio2 device (fails without an output device)
- `static std::unique_ptr<audio_device> create_null()` — Creates a device that outputs nothing
- `static std::unique_ptr<audio_device> create_or_null( const device_desc& desc = {} )` — create(), and if that fails, logs a warning and uses create_null()
- `virtual voice_id play( const sound_asset& sound, const voice_params& params ) = 0` — Creates a voice playing sound (must be ready). Starts in the next update(). An invalid id on failure
- `virtual void stop( voice_id voice ) = 0` — Stops a voice
- `virtual void set_volume( voice_id voice, float volume ) = 0` — Changes a voice's volume
- `virtual void set_pitch( voice_id voice, float pitch ) = 0` — Changes a voice's pitch (1 is normal)
- `virtual void set_pan( voice_id voice, float pan ) = 0` — Changes the voice's left-right position (-1 left to 1 right; voices with their original channels also switch to panned output)
- `virtual void set_paused( voice_id voice, bool paused ) = 0` — Pauses or resumes from where it stopped (streamed sounds too)
- `virtual std::optional<u64> position( voice_id voice ) const = 0` — Playback position (sound frames; for loops, the position after returning to loop_start). None if not playing
- `virtual void set_bus_volume( audio_bus bus, float volume ) = 0` — Bus volume (1 is the original volume). Applied immediately
- `virtual float bus_volume( audio_bus bus ) const = 0` — Bus volume
- `virtual bool playing( voice_id voice ) const = 0` — Playing (or starts in the next update()). false for stopped voices and voices that played to the end
- `virtual void update() = 0` — Applies changes together and cleans up finished voices (once per frame; when sharing a device, each user may call it)
- `virtual void release_stopped() = 0` — Releases sound references held by stopped voices immediately (without waiting for update()). When sharing a device and destroying the sound storage before the device, call after stopping your voices (app::audio_module, editor preview). Playing voices are unaffected
- `virtual u32 active_voices() const = 0` — Number of playing voices
- `virtual u32 stream_underruns() const = 0` — Number of times streamed sound decoding fell behind and dropped out (since creation)
- `virtual u32 output_sample_rate() const = 0` — Sampling rate of the output device (Hz)
- `virtual u32 output_channels() const = 0` — Number of output channels

### Functions, constants, type aliases and macros

- `inline constexpr u32 audio_bus_count = 4` — Number of buses

<a id="ne-audio-audio_world-h"></a>

## `ne/audio/audio_world.h`

Scene audio. One per scene, used on the game thread (in applications app::audio_module holds it and registers it to stages).

```cpp
audio::audio_world audio( device, scene );
registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sounds.load( hum ) } );   // a looping sound that keeps playing
registry.emplace<audio::audio_listener>( camera );
audio.play_one_shot( sounds.load( hit ), { .volume = 0.5f, .position = point } );               // a sound played once
audio.music().play( sounds.load( bgm ), { .crossfade = 2.0f } );                                 // BGM (a music_source can also be placed)
...
audio::register_systems( runtime.schedule(), audio );   // calls audio.update( frame.delta_time ) in the audio stage
(elapsed time of the rendered frame; speed is derived from the motion of interpolated transforms)
```

- Sources (entities with audio_source) have distance from the listener, panning and Doppler effect computed every frame and applied to voices (computation in audio/spatial.h). Sources too far to hear hold no voice and only advance their playback position
- When voices reach the limit (64 by default), the quietest are stopped. Stopped sources resume mid-sound when a slot frees up (or when they get loud enough). One-shot sounds stopped by the limit end there
- Loading sounds: sources start after loading. One-shot sounds are not played (playing late would feel unnatural, so they are dropped)
- BGM: music()'s music_player (not counted toward the voice limit). If the scene has a music_source, its track plays (a changed track swaps over crossfade seconds; removing music_source fades out over crossfade seconds; while there is no music_source, music() can be used directly)

How component changes are received: changes are not applied to voices immediately, only recorded (the audio device is not touched inside signals).

| Change                       | Record / cleanup                   | Applied                                |
| --- | --- | --- |
| audio_source patched         | to restart                         | first step of update() (stop the voice and restart from the beginning) |
| audio_source removed         | (cleaned up immediately) voice state removed | ―                             |
| voice state removed          | (cleaned up immediately) voice stopped | ―                                  |

Positions (transform) and the listener are read by update() every frame, so they are not recorded.

The scene must outlive audio_world. audio_world puts internal components (voice state) in the scene.

### `ne::audio::world_desc`(struct)

```cpp
struct world_desc
```

Settings for creating scene audio

- `u32 max_voices = 64` — Maximum simultaneous voices

### `ne::audio::play_desc`(struct)

```cpp
struct play_desc
```

Settings for play()

- `float volume = 1.0f` — Volume
- `float pitch = 1.0f` — Pitch (1 is normal)
- `std::optional<glm::vec3> position` — Position the sound comes from (if set, the sound is positional; attenuation and left-right only, no Doppler effect)
- `spatial_desc spatial` — Positional audio settings
- `audio_bus bus = audio_bus::sfx` — Destination bus

### `ne::audio::audio_statistics`(struct)

```cpp
struct audio_statistics
```

Counted by update() / play_one_shot() (totals since creation)

- `u32 started = 0` — Number of times played (including sources restarting partway)
- `u32 stolen = 0` — Number of voices stopped because of the voice limit
- `u32 dropped = 0` — One-shot sounds not played due to the limit, loading, or distance

### `ne::audio::audio_world`(class)

```cpp
class audio_world final : non_copyable
```

Scene audio. Applies entities with audio_source and the listener to voices

- `audio_world( audio_device& device, scene::scene& world, const world_desc& desc = {} )` — Creates it with a device and a scene
- `~audio_world()` — Stops all playing voices and destroys
- `bool play_one_shot( const sound_asset& sound, const play_desc& play = {} )` — Plays once. true if played. Position is computed from the listener of the last update()
- `void update( float delta_time )` — Reads sources and the listener, applies them to voices, and sends changes to the device (once per frame)
- `void stop_all()` — Stops one-shot sounds and BGM, and marks sources as finished (patch restarts them)
- `music_player& music() noexcept` — BGM player
- `u32 playing_count() const noexcept` — Number of sounds playing with a voice
- `u32 virtual_count() const noexcept` — Audible sources holding no voice (as of the last update())
- `const listener_pose& listener() const noexcept` — Current listener
- `const audio_statistics& statistics() const noexcept` — Statistics (playing voices, ...)

### Functions, constants, type aliases and macros

- `void register_systems( scene::frame_schedule& schedule, audio_world& world )` — Registers world.update( frame.delta_time ) to the audio stage (keep world alive until schedule.clear()). Not called while time is stopped (delta_time 0: editing or paused in the editor) (sources do not start; playing voices are unaffected)

<a id="ne-audio-components-h"></a>

## `ne/audio/components.h`

Audio components (read every frame by audio::audio_world).

```cpp
registry.emplace<audio::audio_source>( e, audio::audio_source{ .sound = sounds.load( id ) } );   // starts playing when attached
registry.remove<audio::audio_source>( e );                                                       // stops when removed
registry.emplace<audio::audio_listener>( camera );                                               // listening position (only one)
registry.emplace<audio::music_source>( e, audio::music_source{ .music = sounds.load( bgm ) } );   // scene BGM (only one)
```

- Position is read from scene::transform (the world position if there is a parent; the listener's position if absent). Speed is derived from transform changes (Doppler effect)
- To change content and restart, use registry.patch<audio_source>() (plays from the beginning; also used to replay a non-looping sound)
- When voices run short or the source is too far, it holds no voice and only advances its playback position (resumes mid-sound when audible)
- music_source is played by audio_world's music_player (a changed track swaps over crossfade seconds; removing it fades out over crossfade seconds)

### `ne::audio::audio_source`(struct)

```cpp
struct audio_source
```

Sound source component (plays when attached, stops when removed)

- `sound_asset sound` — The sound to play (if loading, it starts after loading finishes)
- `float volume = 1.0f` — Volume
- `float pitch = 1.0f` — Pitch (1 is normal)
- `bool loop = true` — Returns to the start after playing to the end
- `bool positional = true` — false: not positional (no attenuation, panning or Doppler effect)
- `spatial_desc spatial` — Positional audio settings
- `audio_bus bus = audio_bus::sfx` — Destination bus

### `ne::audio::music_source`(struct)

```cpp
struct music_source
```

Scene BGM. One per scene (the first if several). Voices output to the music bus

- `sound_asset music` — The track to play (if loading, it starts after loading finishes)
- `float volume = 1.0f` — Volume
- `bool loop = true` — Returns to the start after playing to the end
- `float fade_in = 0.0f` — Fade-in time of the first track (seconds)
- `float crossfade = 1.0f` — Crossfade time when the track changes or is removed (seconds)

### `ne::audio::audio_listener`(struct)

```cpp
struct audio_listener
```

Listener. One per scene (the first if several; if absent, at the origin facing -Z)

- `float volume = 1.0f` — Overall volume (1 is the original level)

### Functions, constants, type aliases and macros

- `void register_components( scene::component_registry& components )` — Components saved in scene files (audio_source, audio_listener, music_source). The sound loader is registered by whoever owns sounds (components.types().asset_loader<sound>())

<a id="ne-audio-music_player-h"></a>

## `ne/audio/music_player.h`

Plays music (BGM). Handles crossfades between tracks, fade in/out, pause, and volume changes. Used on the game thread.

```cpp
audio::music_player music( device );
music.play( sounds.load( title ), { .fade_in = 1.0f } );
music.play( sounds.load( battle ), { .crossfade = 2.0f } );   // fades out the current track over 2 seconds while playing the next
music.update( delta_time );                                    // once per frame (audio_world calls it for the one it holds)
```

- Voices output to the music bus. Set stream=true in cook's meta file for long tracks (decoded while playing)
- With a loop range (loop_start / loop_end), the range repeats after the intro
- Tracks still loading start after loading (fades start from there)
- play() with the same track that is playing does not restart it (only changes volume). Use restart to play from the beginning

### `ne::audio::music_play`(struct)

```cpp
struct music_play
```

Settings for play() (fade seconds, volume, loop)

- `float volume = 1.0f` — Volume
- `bool loop = true` — Returns to the start after playing to the end
- `float fade_in = 0.0f` — Fade-in time (seconds; 0 goes straight to volume)
- `float crossfade = 0.0f` — Time to fade out the current track (seconds; 0 stops it immediately)
- `u64 start_frame = 0` — Start position (frames)
- `bool restart = false` — Restarts from the beginning (start_frame) even if the same track is playing

### `ne::audio::music_player`(class)

```cpp
class music_player final : non_copyable
```

Plays BGM (track switching, fades, pause)

- `explicit music_player( audio_device& device )` — Creates it with a device
- `~music_player()` — Stops the playing track immediately and destroys
- `void play( const sound_asset& music, const music_play& request = {} )` — Plays a track (crossfades if one is playing)
- `void stop( float fade_seconds = 0.0f )` — Stops (fades out over fade_seconds)
- `void set_paused( bool on )` — Pauses or resumes (fades stop too)
- `void set_volume( float volume, float time = 0.0f )` — Changes the current track's volume over time seconds
- `void update( float delta_time )` — Advances fades, starts tracks that finished loading, and applies volume to voices
- `const sound_asset& current() const noexcept` — Current track (empty if stopped or finished)
- `bool paused() const noexcept` — Paused
- `bool fading_out() const noexcept` — A track is fading out
- `std::optional<u64> position() const` — Playback position of the current track (frames; none if loading or not playing)
- `std::optional<double> position_seconds() const` — Playback position of the current track (seconds; nullopt if not playing)

<a id="ne-audio-sound-h"></a>

## `ne/audio/sound.h`

Sound assets (loaded .nsound) and their storage.

- PCM sounds (sound effects, ...): samples stay in memory during playback (XAudio2 reads them directly)
- Streamed sounds (BGM, ...; stream=true in cook's meta file): kept in memory as Ogg Vorbis and decoded bit by bit while playing (audio/sound_stream.h). About 3 MB for 3 minutes of stereo

Playing voices hold a reference to the sound_asset, so data is not freed while playing. Looping sounds play from the start to loop_end, then return to loop_start (allowing an intro followed by a repeating section).

### `ne::audio::sound`(struct)

```cpp
struct sound
```

samples and encoded point into file, so only move it (copying leaves them pointing into the original file)

- `sound() = default` — Creates an empty owner
- `guid id` — Asset GUID
- `asset::sound_format::codec format = asset::sound_format::codec::pcm_s16` — Content format (PCM or Ogg Vorbis)
- `u32 sample_rate = 0` — Sample rate (Hz)
- `u32 channels = 0` — Number of channels (1 or 2)
- `u64 frame_count = 0` — Number of frames
- `u64 loop_start = 0` — Loop start (frames)
- `u64 loop_end = 0` — Frames (loop_start < loop_end <= frame_count)
- `std::vector<std::byte> file` — File content (samples and encoded point into it)
- `std::span<const i16> samples` — For PCM: the samples (16-bit, channels interleaved)
- `std::span<const std::byte> encoded` — For streaming: the Ogg Vorbis data
- `bool streamed() const noexcept` — A sound played by streaming (Ogg Vorbis)
- `double duration() const noexcept` — Length (seconds)
- `static constexpr std::string_view asset_type = "sound"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "音"` — Name of the asset type shown in logs
- `static result<sound> load( std::vector<std::byte> file_bytes, const guid& asset_id )` — Validates a converted file and turns it into a sound

### Functions, constants, type aliases and macros

- `using sound_asset = asset::asset<sound>` — Sound asset reference
- `using sound_assets = asset::file_assets<sound>` — Sound asset storage (asynchronous loading; asset/file_assets.h). Playing voices hold references, so destroy it after audio_device
- `sound make_pcm_sound( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start = 0, u64 loop_end = 0 )` — Creates a sound from PCM in memory (interleaved 16-bit channels) (editor preview; loop_end 0 means to the end; ranges are clamped). Use asset::memory_assets<sound> to make it an asset
- `u64 advance_position( const sound& s, u64 start, u64 advanced, bool loop ) noexcept` — Playback position: advanced frames from start (loops return to loop_start at loop_end; non-looping stops at frame_count)

<a id="ne-audio-sound_stream-h"></a>

## `ne/audio/sound_stream.h`

Turns sound into PCM bit by bit (streamed sounds decode Ogg Vorbis; PCM sounds are copied as is). Used by audio devices to prepare the next buffer while playing. Used from one thread (the device's decode thread, etc.).

```cpp
auto stream = audio::sound_stream::open( sound );
const u32 frames = ( *stream )->read( buffer, true );   // loop: continue from loop_start on reaching loop_end
```

### `ne::audio::sound_stream`(class)

```cpp
class sound_stream final : non_copyable
```

Turns sound into PCM bit by bit (streamed sounds are decoded; PCM sounds are copied as is)

- `static result<std::unique_ptr<sound_stream>> open( const sound_asset& sound, u64 start_frame = 0 )` — sound must be ready. A reference is held, so data is not freed while the stream exists
- `u32 read( std::span<i16> out, bool loop )` — Writes as many frames as fit into out (interleaved channels) and returns the number written (0 means done). With loop, returns to loop_start at loop_end and continues (seamlessly). Without looping, ends at frame_count
- `result<void> seek( u64 frame )` — Changes the next frame to read (beyond frame_count means done)
- `u64 position() const noexcept` — Position of the next frame to read
- `const sound& source() const noexcept` — Source sound

<a id="ne-audio-spatial-h"></a>

## `ne/audio/spatial.h`

Positional audio computation (stereo panning). Holds only computation independent of OS and device (used by audio_world).

- Distance attenuation: 1 up to min_distance, 0 at max_distance (rolloff curve)
- Panning: equal-power pan from the component toward the listener's right (1/√2 on both sides at center). Front and back are not distinguished
- Doppler effect: playback speed multiplier from the speeds of source and listener along the line connecting them (speed of sound 343 m/s)

### `ne::audio::rolloff`(enum)

```cpp
enum class rolloff : u8
```

Distance attenuation curve

- `inverse` — Drops quickly up close and slowly far away (a 1/distance shape adjusted to reach 0 at max_distance)
- `linear` — Linear from min_distance to max_distance
- `none` — Does not attenuate (audible even beyond max_distance)

### `ne::audio::spatial_desc`(struct)

```cpp
struct spatial_desc
```

Positional audio settings (distance attenuation, Doppler)

- `float min_distance = 1.0f` — Distance where attenuation starts (m; closer than this there is no attenuation, and left-right is pulled to the center)
- `float max_distance = 40.0f` — Inaudible beyond this (except rolloff::none)
- `rolloff curve = rolloff::inverse` — Distance attenuation curve
- `float doppler = 1.0f` — Doppler effect strength (0 disables)

### `ne::audio::listener_pose`(struct)

```cpp
struct listener_pose
```

Listener (camera, ...). -Z is forward, +X is right (same as cameras)

- `glm::vec3 position = glm::vec3( 0.0f )` — Position
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — Orientation
- `glm::vec3 velocity = glm::vec3( 0.0f )` — Velocity (used for Doppler; m/s)

### `ne::audio::stereo_gains`(struct)

```cpp
struct stereo_gains
```

Left and right speaker volumes

- `float left = 0.0f` — Left volume
- `float right = 0.0f` — Right volume

### `ne::audio::spatial_result`(struct)

```cpp
struct spatial_result
```

Result of positional audio computation (left/right volume, pitch multiplier)

- `float gain = 0.0f` — Attenuation by distance (0–1; multiplied with the volume)
- `float pan = 0.0f` — Left-right position (-1 left to 1 right)
- `float pitch = 1.0f` — Playback speed multiplier from the Doppler effect

### Functions, constants, type aliases and macros

- `inline constexpr float speed_of_sound = 343.0f` — Speed of sound (m/s)
- `float attenuation( float distance, const spatial_desc& desc ) noexcept` — Distance attenuation (0–1)
- `stereo_gains pan_gains( float pan ) noexcept` — Equal-power pan (left² + right² = 1)
- `float doppler_ratio( const glm::vec3& to_source, const glm::vec3& source_velocity, const glm::vec3& listener_velocity, float factor ) noexcept` — to_source: unit vector from the listener to the source. Speeds are clamped to half the speed of sound
- `spatial_result spatialize( const listener_pose& listener, const glm::vec3& source_position, const glm::vec3& source_velocity, const spatial_desc& desc ) noexcept` — Computes left/right volumes and Doppler pitch from the listener and source positions and velocities
