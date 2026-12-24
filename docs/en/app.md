# app — Application framework (runtime, modules, frames)

The application framework. Holds `runtime`, which creates and destroys engine components in a fixed order, and `app::run()`, which drives the three-stage frame pipeline. Games are built on top of this.

**Flow**

1. Describe the window, the modules to use and the render pipeline (`standard_pipeline.h`) in `runtime_desc`, and create a `runtime` (`runtime.h`).
2. Write a game that derives from `application` and pass it to `app::run()` (`application.h`).
3. `app::run()` processes frame N on the game thread, frame N-1 on the render thread and frame N-2 on the GPU in parallel (`frame_pipeline.h`).

**Modules**: ambient lighting, DDGI, lightmaps, irradiance volumes, animation, audio, physics, navigation and particles derive from `runtime_module`. Add only the ones you use to `runtime_desc::modules`. Code of modules you do not add stays out of the executable (`runtime_module.h`).

```cpp
desc.modules = { &ne::app::environment_module::type, &ne::app::animation_module::type };
auto& sky = rt.module<ne::app::environment_module>().assets().load( id );
```

**Game screen UI**: `ui_screen` (shows one `.nui`), `ui_fonts` / `ui_font_faces` (fonts), `ui_images` (images), `ui_strings` (text tables). Input routing is `input_focus`; game input bindings are `game_input` (`.ninput`).

**Threads**: which components may be touched from which thread is listed in the table at the top of [`runtime.h`](#ne-app-runtime-h). To request GPU work (compute) from outside the render thread, use `gpu_work` (`runtime::gpu_work()`; `gpu_work.h`).

## Headers

- [`ne/app/animation_module.h`](#ne-app-animation_module-h) — Animation module
- [`ne/app/application.h`](#ne-app-application-h) — The application's per-frame flow (app::run())
- [`ne/app/asset_reloader.h`](#ne-app-asset_reloader-h) — Asset hot reloading (only when playing from the editor)
- [`ne/app/audio_module.h`](#ne-app-audio_module-h) — Audio module
- [`ne/app/camera_input.h`](#ne-app-camera_input-h) — Builds camera control amounts from input
- [`ne/app/ddgi_module.h`](#ne-app-ddgi_module-h) — DDGI module
- [`ne/app/environment_module.h`](#ne-app-environment_module-h) — Environment lighting (IBL) and background module
- [`ne/app/foliage_module.h`](#ne-app-foliage_module-h) — The foliage module
- [`ne/app/frame_pipeline.h`](#ne-app-frame_pipeline-h) — Three-stage frame pipeline (game, render, GPU)
- [`ne/app/game_input.h`](#ne-app-game_input-h) — Builds actions from the game's input bindings (.ninput)
- [`ne/app/gpu_work.h`](#ne-app-gpu_work-h) — Requests GPU work from outside the render thread
- [`ne/app/input_focus.h`](#ne-app-input_focus-h) — Splits each frame's input between UI and the game
- [`ne/app/irradiance_volume_module.h`](#ne-app-irradiance_volume_module-h) — Irradiance volume module
- [`ne/app/lighting.h`](#ne-app-lighting-h) — Builds render lights from the scene's light components
- [`ne/app/lightmap_module.h`](#ne-app-lightmap_module-h) — Lightmap module
- [`ne/app/nav_module.h`](#ne-app-nav_module-h) — Navigation module
- [`ne/app/particle_module.h`](#ne-app-particle_module-h) — GPU particle module
- [`ne/app/physics_module.h`](#ne-app-physics_module-h) — Physics module
- [`ne/app/pipeline_file.h`](#ne-app-pipeline_file-h) — Reads render pipeline files (.nrp)
- [`ne/app/runtime.h`](#ne-app-runtime-h) — Creates and destroys the engine's subsystems in a fixed order
- [`ne/app/runtime_module.h`](#ne-app-runtime_module-h) — The module mechanism added to the runtime
- [`ne/app/runtime_settings.h`](#ne-app-runtime_settings-h) — Reads runtime settings (game startup)
- [`ne/app/scene_loading.h`](#ne-app-scene_loading-h) — Loads scene files (.nscene)
- [`ne/app/standard_pipeline.h`](#ne-app-standard_pipeline-h) — The standard render pipeline and the features and modules it uses
- [`ne/app/sub_windows.h`](#ne-app-sub_windows-h) — Tool windows (sub-windows that draw only UI)
- [`ne/app/system_clipboard.h`](#ne-app-system_clipboard-h) — The OS clipboard in the form input fields take
- [`ne/app/terrain_module.h`](#ne-app-terrain_module-h) — The terrain module
- [`ne/app/ui_font_faces.h`](#ne-app-ui_font_faces-h) — Loads fonts from @font-face in .nss
- [`ne/app/ui_fonts.h`](#ne-app-ui_fonts-h) — Screen UI fonts (from ne's language and font catalog)
- [`ne/app/ui_images.h`](#ne-app-ui_images-h) — Loads textures for images in .nui
- [`ne/app/ui_screen.h`](#ne-app-ui_screen-h) — Shows a UI file (.nui) over the screen
- [`ne/app/ui_strings.h`](#ne-app-ui_strings-h) — The game's UI string tables (.ntxt)
- [`ne/app/view_target.h`](#ne-app-view_target-h) — Render targets for views drawn to textures

<a id="ne-app-animation_module-h"></a>

## `ne/app/animation_module.h`

Animation module (runtime_module.h). Lives in ne_app and links ne_anim PRIVATE (anim runs only on top of scene and does not know the application; games using anim headers link ne_anim).

```cpp
desc.modules.push_back( &ne::app::animation_module::type );
app::animation_module& motion = rt.module<app::animation_module>();
registry.emplace<anim::animator>( hero, anim::animator{ .skeleton = motion.skeletons().load( rig ) } );
const anim::animation_statistics& s = motion.world().statistics();
```

- Registers anim components (animator, spring bones, joint attachments, ...) and loaders for skeletons (.nskel) and clips (.nanim) with runtime::components() (loads skeletons and clips referenced by animators in scene files). Owns the storage (anim::skeleton_assets, anim::clip_assets) and finishes loaded items in the render thread's update_assets()
- Holds the scene's anim::animation_world and anim::spring_bone_world and registers them to stages with anim::register_systems() (poses built in the animation stage; spring bones swung and joint attachments aligned to joints in the secondary_animation stage)
- Adds skin matrices and blend shape weights (anim::pose, scene::morph_weights) to the delta passed to rendering (anim::extract_deformations()). This module is needed to draw skinned meshes and deformed blend shapes.
- Destroys the worlds before the scene (release_scene(); the spring bone world is connected to scene signals)

### `ne::app::animation_module`(class)

```cpp
class animation_module final : public runtime_module
```

Animation module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit animation_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `asset::file_assets<anim::skeleton>& skeletons() noexcept` — Skeleton assets (same as anim::skeleton_assets)
- `asset::file_assets<anim::clip>& clips() noexcept` — Animation clip assets (same as anim::clip_assets)
- `anim::animation_world& world() noexcept` — Scene animation
- `anim::spring_bone_world& springs() noexcept` — Scene spring bones
- `void extract( const module_extract_context& context ) override` — Game thread. Collects what is passed to rendering into the packet
- `void update_assets() override` — Render thread. Finishes loaded assets
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced
- `void release_scene() override` — When destroying the runtime, releases what is connected to the scene before the scene

<a id="ne-app-application-h"></a>

## `ne/app/application.h`

The application's per-frame flow (app::run()). On top of the three-stage frame pipeline (frame_pipeline.h), the engine handles the following.

```cpp
Game thread: reads input, measures time, advances the fixed-step clock (runtime::simulation()), clears the packet, and
                runs the frame stages (scene/frame_schedule.h) in order:
                  game       : application::update() → registered functions
                  animation / simulation / secondary_animation : registered functions (register_systems() of anim / physics)
                  late_game  : application::late_update() → registered functions
                  audio      : registered functions (audio::register_systems() of app::audio_module)
                Then puts the scene delta (scene::extract_changes()) and lighting (lighting_from()) into the packet, and calls modules' extract()
                (runtime_module.h; skin deformation, ambient lighting, DDGI probes, ...).
Render thread:   receives loaded meshes and textures (and module assets) and applies the delta to the GPU scene.
                Handles resizing, waiting while minimized, HDR switching and display information, builds a render_view from the packet, and draws.
                After drawing, returns a render_result to the game thread (frame_context::rendered in the next update()).
Main thread: only processes messages. Stops on a window close request.
```

It stops when update() returns false, on a window close request, when resizing the swap chain or getting display information fails, or when the GPU device is lost (rhi::device::lost(); it does not recover). Rendering failures are logged and the next frame is drawn. Shutdown: stop the pipeline → wait for the GPU → destroy scene entities → remove functions registered to stages → destroy the application → destroy the runtime. (Components referencing asset storage owned by the application are destroyed before that storage)

### `ne::app::pipeline_parameter`(struct)

```cpp
struct pipeline_parameter
```

A change to a render pipeline feature parameter (same strings as render_pipeline::set_parameter(); e.g. { "tonemap", "mode", "neutral" })

- `std::string id` — Feature id
- `std::string name` — Parameter name
- `std::string value` — Value (text)
- `u32 pipeline = swap_chain_pipeline` — Target pipeline (swap_chain_pipeline, or the index of a view drawn to a texture)

### `ne::app::pipeline_rebuild`(struct)

```cpp
struct pipeline_rebuild
```

Rebuilds a pipeline from a definition (adding, removing, reordering features; runtime::rebuild_pipeline(); before the render thread draws; failures are logged and the previous one kept)

- `u32 pipeline = swap_chain_pipeline` — Target pipeline
- `std::string desc` — Pipeline definition (render_pipeline_desc text)

### `ne::app::pipeline_request`(struct)

```cpp
struct pipeline_request
```

A pipeline report request (frame_packet::pipeline_query; for the editor)

- measure false: returns the current state without drawing (after drawing if this frame is drawn)
- measure true: measures GPU time. Keeps drawing the texture views using that pipeline (the swap chain for the swap chain pipeline), discards the first runtime_desc::measurement.warmup frames, collects samples frames, and returns the timings of the frame whose total time (from the start of the first pass to the end of the last) is the median (measured is true; suppresses variance)

- `u32 pipeline = swap_chain_pipeline` — Target pipeline
- `u64 tag = 0` — Number linking a request to its report (returned as is in the report)
- `bool measure = false` — Also measures GPU time per pass

### `ne::app::pipeline_report`(struct)

```cpp
struct pipeline_report
```

Current report of a pipeline (received through frame_context::pipeline_reports)

- `u32 pipeline = swap_chain_pipeline` — Target pipeline
- `u64 tag = 0` — The request number (pipeline_request::tag)
- `bool measured = false` — Measured (timings are from a frame drawn with this definition)
- `std::vector<render::feature_info> features` — The features in the definition and their parameters
- `std::vector<render::feature_type_info> types` — Registered feature types and the phases where they can be placed (what can be added)
- `render::rg_description graph` — Passes and resources of the last drawn frame
- `std::vector<render::rg_pass_timing> timings` — GPU time per pass (the last read back; may be old if not measured)

### `ne::app::offscreen_view`(struct)

```cpp
struct offscreen_view
```

What the game thread passes to the render thread. Reset to empty (default values) before every update(). Data pointed to from parameters (UI draw lists, ...) must not be modified until drawing finishes. If the app holds one per frame_context::packet_index, rendering has finished reading by the time the same-numbered packet is handed over again. A view drawn to a texture (frame_packet::offscreen_views), such as the editor's scene panel

- `u32 pipeline = 0` — Index into runtime_desc::view_pipelines
- `render::render_target target` — Render target (app::view_target::target())
- `u64 view_key = 0` — Number identifying the view (app::view_target::id(); LOD state etc. is held per view). If 0, identified by the target texture (resizing makes it a different view)
- `glm::mat4 view = glm::mat4( 1.0f )` — View matrix
- `scene::camera lens` — Camera lens (the aspect ratio comes from the size of target)
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — Clear color (linear)
- `render::view_parameters parameters` — Input to render features (same as frame_packet::parameters; the engine adds debug drawing lines, GPU scene, lighting, and module data). If scene::debug_lines is set, runtime::debug_draw() lines are appended after it (lines for this view only)
- `bool changed = true` — Whether the appearance changed since the previous frame. Even if false, it is drawn if there are scene deltas, asset loading progress, or runtime::debug_draw() lines, or if fewer than runtime_desc::pacing.settle_frames have passed since a change. If not drawn, the texture keeps the previous image (result outputs empty)
- `bool uses_scene = true` — Whether the view draws the scene. If false, it is not redrawn due to scene deltas, asset loading progress or runtime::debug_draw() lines, and runtime::debug_draw() lines are not added (preview views that draw no scene; whether it changed is decided only by changed)

### `ne::app::frame_packet`(struct)

```cpp
struct frame_packet
```

One frame of values passed from the game thread to the render thread (scene delta, camera, lighting, ...)

- `glm::mat4 view = glm::mat4( 1.0f )` — View matrix
- `scene::camera lens` — Camera lens (the render thread sets the aspect ratio from the swap chain)
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — Clear color (linear)
- `render::view_parameters parameters` — Input to render features (looked up by type; becomes the drawn view's parameters). ui::ui_overlay, ui::world_ui_panels, render::lod_settings, render::output_settings, render::picking (ne.pick), render::ddgi_readback / ddgi_bake / ddgi_invalidations (ne.ddgi), ... Results come in render_result::outputs
- `bool hdr = false` — Want HDR10 output (becomes HDR10 only when the monitor's HDR is enabled)
- `std::vector<pipeline_parameter> pipeline_parameters` — Changes feature parameters at run time. Before the render thread draws this frame, runtime::pipeline().set_parameter() is applied in insertion order (failures logged; changed values persist into later frames). Add or remove features through runtime::pipeline() while creating the application
- `std::vector<pipeline_rebuild> pipeline_rebuilds` — Before parameter changes, in insertion order (rebuilt views are redrawn)
- `std::vector<window_frame> windows` — UI drawn in tool windows (app::sub_windows). Only windows put here, when changed
- `std::optional<pipeline_request> pipeline_query` — Requests pipeline reports (results in frame_context::pipeline_reports; pipeline_request)
- `std::vector<offscreen_view> offscreen_views` — Views drawn to textures. Drawn in this order before the swap chain (results at the same index in render_result::offscreen_outputs)
- `bool changed = true` — Whether the swap chain (screen) needs redrawing. Even if false, drawn if texture views were drawn, the window size changed, or a repaint was requested. Frames that draw nothing start no GPU frame and produce no render_result (game frames still run)
- `void look_through( const entt::registry& registry, entt::entity camera )` — Views from a camera entity (with transform and scene::camera) (with the current world transform if it has a parent)

### `ne::app::render_result`(struct)

```cpp
struct render_result
```

The result of one frame that the render thread finished drawing

- `u64 frame = 0` — Frame number (counted the same as frame_context::number)
- `double frame_ms = 0.0` — Time since the previous frame finished drawing (milliseconds)
- `double gpu_ms = 0.0` — GPU time of one frame (device::gpu_frame_time_ms(); from a few frames ago)
- `std::vector<render::rg_pass_timing> passes` — GPU time per pass (renderer::pass_timings())
- `render::rg_statistics graph` — Render graph statistics
- `u32 instances = 0` — Number of GPU scene instances
- `u32 deformed_instances = 0` — Number of deformed instances
- `u32 loading = 0` — Number of assets loading (meshes, textures and module assets)
- `u32 width = 0` — Width drawn (pixels; the size of the swap chain)
- `u32 height = 0` — Drawn height (pixels)
- `bool hdr = false` — Output HDR10
- `rhi::display_info display` — Monitor information
- `render::view_outputs outputs` — Render feature results (looked up by type; view_outputs of renderer::render()). render::pick_hits (ne.pick), render::ddgi_snapshots / ddgi_bake_results (ne.ddgi), ... They appear a few frames after the requesting frame
- `std::vector<render::view_outputs> offscreen_outputs` — In frame_packet::offscreen_views order (empty for views not drawn)
- `render::view_outputs frame_outputs` — View-independent results (render_feature::publish_frame(); from features of all pipelines; render::lightmap_bake_results, environment_capture_results, ... work that finishes in a frame after the requesting view)

### `ne::app::frame_context`(struct)

```cpp
struct frame_context
```

One frame of input and results passed to application::update()

- `u64 number = 0` — Frame number (from 0)
- `u32 packet_index = 0` — Packet index (0 to frame_packet_count - 1)
- `float time = 0.0f` — Time since startup (seconds)
- `float delta_time = 0.0f` — Time since the previous update() (seconds)
- `scene::simulation_frame simulation` — Fixed steps advanced this frame (the world advances them in the simulation stage)
- `const platform::input_state& input` — Raw window input (passed to UI)
- `std::span<const platform::gamepad_state> gamepads` — Raw gamepads (passed to UI; game controls use focus.game_gamepads())
- `input_focus& focus` — Which UI uses input. Game controls read focus.game_input() (app/input_focus.h)
- `frame_packet& packet` — Packet written this frame
- `std::span<const render_result> rendered` — Frames finished since the previous update() (oldest first; may be empty)
- `std::span<const pipeline_report> pipeline_reports` — Pipeline reports arrived since the previous update() (in arrival order; they arrive even in frames not drawn; measurement requests arrive a few frames later)
- `glm::vec2 viewport = glm::vec2( 1.0f )` — Render target size (physical pixels; the window for app::run(), the game panel in the editor). Lays out screen UI
- `bool advance_scene = true` — If false, the stages after update() (animation, simulation, ...) run without advancing time (delta_time 0, fixed steps 0). Used by the editor while not playing and while paused

### `ne::app::application`(class)

```cpp
class application
```

Base of the game. Write update() and late_update()

- `virtual bool update( frame_context& frame ) = 0` — Game thread. The game stage (input and game logic). Ends on false
- `virtual void late_update( frame_context& frame )` — Game thread. The late_game stage: uses results of the animation, simulation and secondary_animation stages (written-back transforms, contacts, swung poses)
- `virtual bool close_requested()` — Game thread. Called before update() on a window close request (×, Alt+F4, window::request_close()). If false, it continues without closing (showing a save confirmation, ...; once decided, issue window::request_close() again)

### Functions, constants, type aliases and macros

- `using application_factory = function_ref<result<std::unique_ptr<application>>( runtime& )>` — Function that creates the application
- `int run( const runtime_desc& desc, application_factory create )` — Creates the runtime, creates the application with create, and runs until the window closes. Returns the exit code (1 for startup failure)

<a id="ne-app-asset_reloader-h"></a>

## `ne/app/asset_reloader.h`

Interface for asset reloading (hot reload). Present only when playing from the editor.

```cpp
if( app::asset_reloader* r = rt.reloader() )   // always nullptr in executables
{
    m_watch = app::asset_watch( *r, entry, [ this ] { m_dirty = true; } );
}
read( app::asset_file( rt.reloader(), entry ) );   // the file to read
```

- The implementation (which knows source file locations and watches modification times) lives in the editor (ne_editor), which injects it into the runtime. Game executables do not link ne_editor, so reloading is not included (the only injection point is the editor hook runtime::set_reloader())
- File to read: with an asset_reloader, the source file (edited in the editor, unconverted); without one, the converted file (asset_entry::path)
- changed is called on the game thread (at the start of the editor frame, before the game's update())

### `ne::app::asset_reloader`(class)

```cpp
class asset_reloader
```

Asset reloading interface (present only when playing from the editor)

- `using changed_function = std::function<void()>` — Function called on change
- `virtual std::filesystem::path file_of( const asset::asset_entry& entry ) const = 0` — The file to read now (the source file if watching the source)
- `virtual u64 watch( const asset::asset_entry& entry, changed_function changed ) = 0` — Calls changed when the source file changes. Keeps watching until the returned (nonzero) id is passed to unwatch()
- `virtual void unwatch( u64 id ) noexcept = 0` — Stops watching

### `ne::app::asset_watch`(class)

```cpp
class asset_watch
```

Holds one watch (removed when destroyed; movable)

- `asset_watch() = default` — Creates an empty owner
- `asset_watch( asset_reloader& reloader, const asset::asset_entry& entry, asset_reloader::changed_function changed )` — Watches an asset
- `bool active() const noexcept` — Watching
- `void reset() noexcept` — Stops watching

### Functions, constants, type aliases and macros

- `inline std::filesystem::path asset_file( const asset_reloader* reloader, const asset::asset_entry& entry )` — File to read (the converted file if there is no reloader)

<a id="ne-app-audio_module-h"></a>

## `ne/app/audio_module.h`

Audio module (runtime_module.h). Lives in ne_app and links ne_audio PRIVATE (audio runs only on top of scene and does not know the application; games using audio headers link ne_audio).

```cpp
desc.modules.push_back( &ne::app::audio_module::type );
app::audio_module& sound = rt.module<app::audio_module>();
registry.emplace<audio::audio_source>( fan, audio::audio_source{ .sound = sound.sounds().load( hum ) } );
sound.world().play_one_shot( sound.sounds().load( hit ), { .position = point } );
```

- Registers audio components (audio_source, audio_listener, music_source) and the sound (.nsound) loader with runtime::components() (shown in editor menus, saved to and loaded from scene files)
- Uses runtime_desc::audio_output as the sound device (audio::audio_device) if given (the editor shares it with previews; only its own voices are stopped), otherwise creates one. Without an audio output device, logs a warning and runs with a device that plays nothing (audio_device::create_or_null())
- Holds the sound asset storage (audio::sound_assets) and the scene's audio::audio_world, advanced in the audio stage. Not advanced while time is stopped (frame_context::advance_scene false: editing or paused in the editor) (sources do not start; playing voices are unaffected)
- When the scene is emptied (runtime::clear_scene(): closing, switching, stopping play in the editor), one-shot sounds and BGM are stopped too (clear_scene())
- Destroys audio_world before the scene (release_scene(); voice state lives in the scene)

### `ne::app::audio_module`(class)

```cpp
class audio_module final : public runtime_module
```

Audio module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit audio_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `audio::audio_device& device() noexcept` — Audio device
- `asset::file_assets<audio::sound>& sounds() noexcept` — Sound assets (same as audio::sound_assets)
- `audio::audio_world& world() noexcept` — Scene audio
- `void update_assets() override` — Render thread. Finishes loaded assets
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced
- `void clear_scene() override` — After all scene entities are destroyed, clears state connected to the scene
- `void release_scene() override` — When destroying the runtime, releases what is connected to the scene before the scene

<a id="ne-app-camera_input-h"></a>

## `ne/app/camera_input.h`

Builds camera control amounts (scene's *_camera_input) from input. There is one *_camera_input_from() per kind of camera.

```cpp
scene::update_third_person_cameras( registry, app::third_person_camera_input_from( input.actions() ), frame.delta_time,
                                    rt.module<app::physics_module>().camera_obstruction() );
```

- The free-flying camera (for the editor and debugging) is built from the keyboard and mouse state (its bindings are fixed in fly_camera_input_from())
- Game cameras are built from the game's input bindings (actions in .ninput). Action names are the same for every camera, and each camera reads only the ones it uses (each *_camera_input_from() lists them):

```
camera_look    2 axes   rotate by the mouse movement                            e.g. camera_look mouse.delta
camera_turn    2 axes   rotate with a stick                                     e.g. camera_turn pad.right_stick
camera_zoom    1 axis   zoom in and out (positive zooms in)                     e.g. camera_zoom mouse.wheel
camera_pan     2 axes   move the look-at point (right and forward are positive) e.g. camera_pan pad.left_stick
camera_rotate  1 axis   rotate with keys (positive turns right)                 e.g. camera_rotate key.e / camera_rotate key.q -
camera_orbit   button   rotate with camera_look only while held                 e.g. camera_orbit mouse.right
camera_drag    button   while held, grab the ground with camera_look and move   e.g. camera_drag mouse.middle
```

### Functions, constants, type aliases and macros

- `scene::fly_camera_input fly_camera_input_from( const platform::input_state& input ) noexcept` — Free-flying camera (scene::fly_camera). The bindings are fixed here (close to the Unreal Engine viewport): right-drag to rotate, W A S D to move, E Q to go up and down (world up), Shift to go faster, and the wheel changes the movement speed. While the UI uses the keys, pass an input_state with the keys cleared (the mouse and wheel still work)
- `scene::third_person_camera_input third_person_camera_input_from( const platform::input_actions& actions ) noexcept` — The third-person camera (scene::third_person_camera). Reads camera_look, camera_turn and camera_zoom
- `scene::strategy_camera_input strategy_camera_input_from( const platform::input_actions& actions, float viewport_height ) noexcept` — The camera that looks down at the ground (scene::strategy_camera). Reads camera_pan, camera_rotate, camera_turn (x rotates) and camera_zoom, and camera_look while camera_orbit or camera_drag is held. viewport_height is the screen height (physical pixels; used for the amount of ground dragging)

<a id="ne-app-ddgi_module-h"></a>

## `ne/app/ddgi_module.h`

DDGI module (runtime_module.h; used with the render feature ne.ddgi).

```cpp
desc.modules.push_back( &ne::app::ddgi_module::type );
registry.emplace<scene::ddgi_volume>( e, scene::ddgi_volume{ .size = …, .probes = rt.module<app::ddgi_module>().assets().load( id ) } );
```

- Holds storage for indices (.nddgi) and bricks (.nddgibrick) and finishes loading on the render thread.
- Registers the component scene::ddgi_volume and the index loader with runtime::components().
- Passes the scene's enabled volumes as render::ddgi_volumes. Readbacks, full bakes and reported changes are put by the app in frame_packet::parameters (render::ddgi_readback / ddgi_bake / ddgi_invalidations). Results are render::ddgi_snapshots / ddgi_bake_results in render_result::outputs.

### `ne::app::ddgi_module`(class)

```cpp
class ddgi_module final : public runtime_module
```

DDGI module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit ddgi_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `render::ddgi_assets& assets() noexcept` — Index storage (load() from any thread). Bricks are loaded by ne.ddgi on the render thread
- `void extract( const module_extract_context& context ) override` — Game thread. Collects what is passed to rendering into the packet
- `void update_assets() override` — Render thread. Finishes loaded assets
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — Render thread. Puts packet values into the view
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced

### Functions, constants, type aliases and macros

- `void ddgi_volumes_from( const entt::registry& registry, std::vector<render::ddgi_volume>& out )` — The scene's enabled volumes (those with transform; in entity order). Rebuilds out (storage reused)
- `std::vector<render::ddgi_volume> ddgi_volumes_from( const entt::registry& registry )` — Collects the scene's DDGI volumes

<a id="ne-app-environment_module-h"></a>

## `ne/app/environment_module.h`

Module for environment map ambient lighting (IBL) and background (runtime_module.h).

```cpp
desc.modules.push_back( &ne::app::environment_module::type );
registry.emplace<scene::environment_light>( e, scene::environment_light{ .environment = rt.module<app::environment_module>().assets().load( id ) } );
```

- Holds environment (.nibl) storage and finishes loading on the render thread.
- Registers the components scene::environment_light and scene::environment_capture (the capture point; the editor captures) and the environment loader with runtime::components().
- Passes the scene's first environment_light to the render feature (ne.lighting) as render::environment_lighting.

### `ne::app::environment_module`(class)

```cpp
class environment_module final : public runtime_module
```

Ambient lighting module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit environment_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `render::environment_assets& assets() noexcept` — Storage for environment light assets (load() can be called from any thread)
- `void extract( const module_extract_context& context ) override` — Game thread. Collects what is passed to rendering into the packet
- `void update_assets() override` — Render thread. Finishes loaded assets
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — Render thread. Puts packet values into the view
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced

### Functions, constants, type aliases and macros

- `void register_environment_components( scene::component_registry& components )` — Registers scene::environment_light and scene::environment_capture (used by environment_module; the environment loader is registered separately)
- `std::optional<render::environment_lighting> environment_from( const entt::registry& registry )` — The scene's first environment_light (no value if none)

<a id="ne-app-foliage_module-h"></a>

## `ne/app/foliage_module.h`

The module for trees and other plants (runtime_module.h). Lives in ne_app and links ne_terrain PRIVATE (games that use the foliage header ne/terrain/foliage.h link ne_terrain and register the render features with terrain::register_features()).

```cpp
desc.modules.push_back( &ne::app::foliage_module::type );
auto& foliage = rt.module<ne::app::foliage_module>();
foliage.set_kinds( { { .lods = { { .mesh = rt.meshes().load( cedar ) } }, .max_distance = 3000.0f } } );
foliage.set().assign( std::move( instances ), std::move( chunk_starts ) );
foliage.set().modify_chunk( chunk, []( std::span<ne::terrain::foliage_instance> trees ) { trees[ 0 ].scale = 0.0f; } );
```

- Modify set() on the game thread. extract() collects the changed chunks and passes them to the render thread (nothing is lost on frames that are not rendered)
- Render thread (prepare_view): applies changes to terrain::gpu_foliage. Once all LOD meshes of a kind have loaded, LODs without a material load the mesh's default material. Puts terrain::foliage_view in the view's parameters (kinds_revision advances when the kinds or their loading state change)
- Clearing the scene (runtime::clear_scene()) also removes the foliage. Foliage is not saved in scene files (the game creates it)

### `ne::app::foliage_module`(class)

```cpp
class foliage_module final : public runtime_module
```

- `static const module_type type`
- `explicit foliage_module( runtime& rt )`
- `terrain::foliage_set& set() noexcept` — All plants (game thread)
- `terrain::foliage_look& look() noexcept` — Overall look (game thread; from the next frame)
- `void set_kinds( std::vector<terrain::foliage_kind> kinds )` — Kinds (in the order of foliage_instance::kind; game thread; from the next frame)
- `void extract( const module_extract_context& context ) override`
- `void prepare_view( u32 packet_index, render::render_view& view ) override`
- `u32 loading_count() const override`
- `u64 asset_revision() const override`
- `void clear_scene() override`
- `void release_scene() override`

<a id="ne-app-frame_pipeline-h"></a>

## `ne/app/frame_pipeline.h`

Three-stage frame pipeline: the game processes frame N, rendering frame N-1, and the GPU frame N-2 in parallel.

```cpp
Main thread  : only handles Win32 messages (other stages keep running while the window is dragged or resized)
Game thread  : game( frame, packet ) updates systems and writes what rendering needs (deltas, camera, ...) into the packet-th
                 frame packet
Render thread: render( frame, packet ) receives the packet, records rhi commands and submits them
                 (only this thread uses rhi; the GPU follows up to 2 frames behind via rhi frame fences)
```

frame_packet_count (2) frame packets are used in turn. While the game writes the packet-th packet, rendering does not read it, and the game does not write the next one until rendering finishes reading (locks only at packet handoff).

The game and render threads are registered as external threads of the job system, so both can call parallel_for() (create the job system with external_threads of at least 2).

### `ne::app::frame_pipeline_callbacks`(struct)

```cpp
struct frame_pipeline_callbacks
```

Functions called at each stage of the frame pipeline

- `function_ref<bool( u64 frame, u32 packet )> game` — Game thread. Returning false stops without passing that frame's packet to rendering
- `function_ref<void( u64 frame, u32 packet )> render` — Render thread. Processes packets the game finished writing, one at a time in frame order
- `function_ref<bool()> main` — Main thread. Called each time messages are processed. Returning false requests a stop (window closed, ...)

### Functions, constants, type aliases and macros

- `inline constexpr u32 frame_packet_count = 2` — Number of frame packets
- `void run_frame_pipeline( job::scheduler& jobs, const frame_pipeline_callbacks& callbacks )` — Runs the pipeline and does not return until it stops (the calling thread becomes the main thread). After a stop request, the render thread finishes the written packets before ending. On return both threads have ended, and things created there can be safely destroyed from the main thread

<a id="ne-app-game_input-h"></a>

## `ne/app/game_input.h`

app::game_input: reads the game's input bindings (.ninput) and builds actions every frame from the input remaining after UI takes its share.

```cpp
auto input = app::game_input::create( rt );   // the .ninput of input in runtime settings (runtime.nrs)
… every frame (inside the game's update(), after screen UI's process()) …
m_input->update( frame );                  // from frame.focus.game_input() and game_gamepads()
if( m_input->pressed( "menu" ) ) { … }
glm::vec2 move = m_input->axis2( "move" );
```

- Notation and rules are in ne/platform/input_map.h (platform::input_actions). Bindings can also be added from code via actions() (reloading the file leaves only the file's bindings)
- While playing from the editor, saving the source file reloads it immediately (app::asset_reloader; executables do not reload). Lines with errors are logged and skipped

Used on the game thread.

### `ne::app::game_input_desc`(struct)

```cpp
struct game_input_desc
```

Settings for creating game_input

- `const asset::asset_database& assets` — Asset list
- `std::string source` — Source file name of the .ninput
- `asset_reloader* reloader = nullptr` — The asset_reloader used for watching (runtime::reloader(); no reloading if none)

### `ne::app::game_input`(class)

```cpp
class game_input final : non_copyable
```

Reads the game's input bindings (.ninput) and builds actions from input remaining after UI takes its share

- `static result<std::unique_ptr<game_input>> create( game_input_desc desc )` — Creates game_input (reads the bindings file)
- `static result<std::unique_ptr<game_input>> create( runtime& rt, std::string_view source )` — Reads bindings by source file name and creates it
- `static result<std::unique_ptr<game_input>> create( runtime& rt )` — From input in runtime settings. Error if settings or bindings are missing
- `void update( frame_context& frame )` — Reloads (if changed) → builds actions from input remaining after UI takes its share
- `platform::input_actions& actions() noexcept` — Actions
- `const platform::input_actions& actions() const noexcept`
- `bool down( std::string_view action ) const noexcept` — The action's input is held
- `bool pressed( std::string_view action ) const noexcept` — The action's input was pressed this frame
- `bool released( std::string_view action ) const noexcept` — The action's input was released this frame
- `float axis( std::string_view action ) const noexcept` — Axis value of the action (-1..1)
- `glm::vec2 axis2( std::string_view action ) const noexcept` — 2-axis value of an action
- `const std::vector<std::string>& messages() const noexcept` — Mistakes in the bindings file

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view input_asset_type = "input"` — Input bindings asset type
- `result<std::string> runtime_input_source( const asset::asset_database& database )` — Source file name of the .ninput referenced by input in runtime settings (read_runtime_settings) (error if settings or bindings are missing)

<a id="ne-app-gpu_work-h"></a>

## `ne/app/gpu_work.h`

Interface for requesting GPU work from outside the render thread (such as the editor's cooking thread). The rhi frame and command lists are used only by the render thread, so other threads hand over a recording function, and the render thread records it into the compute queue within a frame.

```cpp
const bool done = rt.gpu_work().run( [ & ]( rhi::command_context& commands ) { ... } );   // waits until the GPU finishes
```

- The render thread calls the recording function after begin_frame(). It receives the compute queue's command list (draws, render passes, and transitions to states the compute queue cannot use are not allowed). Keep the resources the function uses alive until run() returns
- A request finishes when the GPU has finished the frame it was recorded in (at begin_frame() frames_in_flight frames later). While there are requests, the render thread keeps running frames even if there is nothing to draw. The editor's frame waits for the compute queue to finish, so heavy work delays the frame by that much
- Requests made before app::run() are recorded once frames start. When app::run() ends, remaining requests fail (run() returns false), and run() returns false immediately until the next app::run()

### `ne::app::gpu_work`(class)

```cpp
class gpu_work final : non_copyable
```

- `using record_function = std::function<void( rhi::command_context& )>`
- `bool run( record_function record )` — From any thread (except the render thread; calling it from the render thread asserts). true when the GPU finishes; false if the request was not accepted or was stopped before finishing

<a id="ne-app-input_focus-h"></a>

## `ne/app/input_focus.h`

app::input_focus: decides each frame which UI uses the pointer and keyboard, and passes the rest of the input to the game.

app::run() passes it in frame_context::focus. Cleared before update() and applied to the window after late_update(). The app add()s UIs that receive input, from top (front) down:

```cpp
m_gui.begin_frame( frame.input, dt );
frame.focus.add( m_gui );                                   // screen UI
m_world.process( ..., frame.focus.pointer_free() );         // no pointer over screen UI
frame.focus.add( m_world );                                 // UI in 3D space
if( frame.focus.keyboard_free() && frame.input.pressed( key::f1 ) ) { ... }   // hotkey
update_fly_cameras( registry, fly_camera_input_from( frame.focus.game_input() ), dt );
```

- Pointer and keyboard (and gamepad, if a layer has wants_gamepad()) are taken by the first layer that wanted them when add()ed (later layers cannot take them). Game controls read game_input() and game_gamepads().
- Applying (apply): the cursor takes the shape of the layer holding the pointer (arrow if none), and the IME goes near the caret of the layer holding the keyboard (no IME if none). If any layer committed a composition, the composition is discarded. Sent to the window only when changed. apply() reads layer values at that point, so finish end_frame() / update() of layers first. Apps that never add() are left alone (they may decide cursor and IME themselves).
- A layer is a type satisfying input_layer (ui::immediate, ui::world_ui, the screen UI's ui::interaction, editor::gizmo). It must live until apply() (do not pass temporaries; add() remembers the layer's address and apply() reads it).

### `ne::app::input_focus`(class)

```cpp
class input_focus
```

Decides each frame which UI uses the pointer, keyboard and gamepad

- `void begin_frame( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads = {} )` — Called by app::run() before update() (gamepads is that frame's gamepads)
- `template <input_layer T> void add( const T& layer )` — If the layer has wants_gamepad(), it also takes the gamepad when true (while choosing UI items with the D-pad, ...)
- `bool pointer_free() const noexcept` — No UI is using the pointer
- `bool keyboard_free() const noexcept` — No UI is using the keyboard
- `bool gamepad_free() const noexcept` — No UI is using the gamepad
- `platform::input_state game_input() const` — Input with the UI's share removed. If the pointer was taken, buttons, movement, wheel and button events are removed; if the keyboard was taken, keys and text input are removed (cursor position kept)
- `platform::gamepad_states game_gamepads() const` — Gamepads with the UI's share removed (if taken, only connection status remains; buttons, sticks and triggers become 0)
- `void apply( platform::window& window )` — Called by app::run() after late_update()

<a id="ne-app-irradiance_volume_module-h"></a>

## `ne/app/irradiance_volume_module.h`

Irradiance volume module (runtime_module.h).

```cpp
desc.modules.push_back( &ne::app::irradiance_volume_module::type );
registry.emplace<scene::irradiance_volume>( e, scene::irradiance_volume{ .size = …,
                                            .data = rt.module<app::irradiance_volume_module>().assets().load( id ) } );
```

- Holds the storage for baked data (.nirvol).
- Registers the component scene::irradiance_volume and the functions that read its values with runtime::components().
- Passes the data of the scene's enabled volumes as render::irradiance_volumes (ne.irradiance_volume draws them at the placement they were baked at).
- irradiance_volume_shape_of() makes the shape from the component (the editor uses it for baking and for comparing with the bake).

### `ne::app::irradiance_volume_module`(class)

```cpp
class irradiance_volume_module final : public runtime_module
```

Irradiance volume module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit irradiance_volume_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `render::irradiance_volume_assets& assets() noexcept` — Storage for the data (load() from any thread)
- `void extract( const module_extract_context& context ) override` — Game thread. Collects the current placement and data of enabled volumes into the packet
- `void update_assets() override` — Render thread. Finishes loaded assets
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — Render thread. Puts the packet's volumes in the view as render::irradiance_volumes
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced

### Functions, constants, type aliases and macros

- `render::irradiance_volume_shape irradiance_volume_shape_of( const scene::irradiance_volume& volume, const glm::mat4& world ) noexcept` — Makes the volume shape from the component volume and its entity's world matrix world

<a id="ne-app-lighting-h"></a>

## `ne/app/lighting.h`

Builds render lights (render::directional_light, an array of render::local_light) from the scene's light components (scene::directional_light, scene::ambient_light, scene::point_light, scene::spot_light). Environment maps and DDGI are passed by modules (app::environment_module, app::ddgi_module). scene does not know rendering, so the conversion lives here. Called by app::run() every frame after update().

Current rendering uses one directional light. If there are two or more, the first (in entity order) is used. Without light entities, the defaults of render::directional_light.

### `ne::app::scene_lighting`(struct)

```cpp
struct scene_lighting
```

Scene lighting (directional, ambient, point, spot)

- `render::directional_light light` — Directional light
- `std::size_t directional_lights = 0` — Number of directional lights in the scene (if two or more, some are unused)
- `std::vector<render::local_light> local_lights` — Point and spot lights (in entity order)

### Functions, constants, type aliases and macros

- `scene_lighting lighting_from( const entt::registry& registry )` — Builds scene_lighting from the scene's light components
- `void lighting_from( const entt::registry& registry, scene_lighting& out )` — Rebuilds out (reuses local_lights storage)

<a id="ne-app-lightmap_module-h"></a>

## `ne/app/lightmap_module.h`

Lightmap module (runtime_module.h).

- Registers the components scene::lightmaps (settings and results) and scene::lightmap_instance (allocation) with runtime::components().
- Holds lightmap (.nlmap) storage and passes the data of the scene's first enabled scene::lightmaps as render::lightmap_view (read by ne.gbuffer).
- plan_lightmaps() allocates atlas regions to static objects (used by the editor before baking).

### `ne::app::lightmap_module`(class)

```cpp
class lightmap_module final : public runtime_module
```

Lightmap module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit lightmap_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `render::lightmap_assets& assets() noexcept` — Storage for lightmap assets (load() can be called from any thread)
- `void extract( const module_extract_context& context ) override` — Game thread. Collects what is passed to rendering into the packet
- `void update_assets() override` — Render thread. Finishes loaded assets
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — Render thread. Puts packet values into the view
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced

### `ne::app::lightmap_target`(struct)

```cpp
struct lightmap_target
```

One object to lightmap

- `entt::entity entity` — Entity
- `render::lightmap_placement placement` — Placement in the atlas

### `ne::app::lightmap_layout`(struct)

```cpp
struct lightmap_layout
```

Lightmap atlas placement

- `u32 page_count = 0` — Number of pages
- `std::vector<lightmap_target> targets` — Objects to bake (in entity order)
- `u32 loading = 0` — Number of static objects not included because their mesh is loading

### Functions, constants, type aliases and macros

- `void register_lightmap_components( scene::component_registry& components )` — Registers scene::lightmaps and scene::lightmap_instance (used by lightmap_module; the lightmap loader is registered separately)
- `render::lightmap_asset scene_lightmap( const entt::registry& registry )` — Result of the scene's first enabled scene::lightmaps (empty if none)
- `bool uses_lightmap( const entt::registry& registry, entt::entity entity )` — Static objects using lightmaps: static_object with lightmap_scale > 0, with world_transform, and lightmap UVs on the mesh
- `lightmap_layout plan_lightmaps( const entt::registry& registry, const scene::lightmaps& settings )` — Allocates atlas regions to static objects. Surface area is the mesh's surface area scaled by world scale (approximate if scale differs per axis)

<a id="ne-app-nav_module-h"></a>

## `ne/app/nav_module.h`

Navigation module (runtime_module.h). Lives in ne_app and links ne_nav PRIVATE (nav runs only on top of scene and does not know the application; games using nav headers link ne_nav).

```cpp
desc.modules.push_back( &ne::app::nav_module::type );
if( const nav::nav_mesh* mesh = nav::baked_nav_mesh( registry ) ) { nav::nav_query query( *mesh ); … }
```

- Registers nav components (nav_mesh_settings, nav_modifier) and the NavMesh (.nnav) loader with runtime::components(). Loading a scene loads the NavMesh in nav_mesh_settings::baked (baked_nav_mesh() is nullptr until loaded)
- Holds nav::nav_world and, in the game stage (after the game's update(), before physics), carves and restores obstacle (nav_obstacle) holes and moves nav_agents on the scene's NavMesh (destination via nav::set_destination(); nothing moves while stopped). The current NavMesh including obstacle holes is world().mesh() (the baked one is nav::baked_nav_mesh())
- Games create queries (nav_query) per thread
- When the scene is emptied (runtime::clear_scene(): closing, switching, stopping play in the editor), nav_world state is cleared (clear_scene()). The number of NavMeshes loading comes from the asset storage (independent of the scene)

### `ne::app::nav_module`(class)

```cpp
class nav_module final : public runtime_module
```

Navigation module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit nav_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `nav::nav_world& world() noexcept` — Scene navigation
- `void update_assets() override` — Render thread. Finishes loaded assets
- `u32 loading_count() const override` — Number of assets loading
- `u64 asset_revision() const override` — Number of times loaded assets were replaced
- `void clear_scene() override` — After all scene entities are destroyed, clears state connected to the scene

<a id="ne-app-particle_module-h"></a>

## `ne/app/particle_module.h`

GPU particle module (runtime_module.h; ne/render/particles.h).

```cpp
desc.modules.push_back( &ne::app::particle_module::type );   // included in app::standard_modules()
```

- Registers the component scene::particle_emitter and the texture loader with runtime::components().
- Game thread (extract): decides how many to emit this frame per emitter (per-second count × scene elapsed time; fractions carry over; burst once the first time it is seen with the clock running). Nothing is emitted while the scene clock is stopped (not playing or paused in the editor).
- Render thread (prepare_view): puts render::particle_frame into the view. Particle state (render::particle_system) is held here, one instance.
- clear_scene(): when the scene changes (play stopped in the editor), all particles are cleared.

### `ne::app::particle_emitter_state`(struct)

```cpp
struct particle_emitter_state
```

What the module remembers per emitter (entity)

- `float carry = 0.0f` — Fraction of a particle not yet emitted (0–1; carried over to the next frame)
- `bool started = false` — burst was emitted
- `bool warned_keys = false` — Reported that there are too many keys (reported only once)

### `ne::app::particle_module`(class)

```cpp
class particle_module final : public runtime_module
```

Particle module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `explicit particle_module( runtime& rt )` — Creates it with a runtime (created by the runtime)
- `void extract( const module_extract_context& context ) override` — Game thread. Collects what is passed to rendering into the packet
- `void prepare_view( u32 packet_index, render::render_view& view ) override` — Render thread. Puts packet values into the view
- `void clear_scene() override` — After all scene entities are destroyed, clears state connected to the scene
- `const render::particle_statistics& statistics() const noexcept` — Statistics (read on the render thread)

### Functions, constants, type aliases and macros

- `u32 particles_to_spawn( const scene::particle_emitter& emitter, particle_emitter_state& state, float delta_time )` — Count to emit over delta_time (0 if 0 or less; advances state)
- `render::particle_settings particle_settings_from( const scene::particle_emitter& emitter )` — Render settings (keys sorted by time, first 4 taken, brightness multiplied into colors)
- `void register_particle_components( scene::component_registry& components )` — Registers scene::particle_emitter (and its enums)

<a id="ne-app-physics_module-h"></a>

## `ne/app/physics_module.h`

Physics module (runtime_module.h). Lives in ne_app and links ne_physics PRIVATE (physics runs only on top of scene and does not know the application; games using physics headers link ne_physics).

```cpp
desc.modules.push_back( &ne::app::physics_module::type );
rt.module<app::physics_module>().world().raycast( … );   // queries (physics/physics_world.h)
scene::update_third_person_cameras( registry, input, dt, rt.module<app::physics_module>().camera_obstruction() );
```

- Registers physics components (collider, rigid_body, character_controller) with runtime::components() (shown in editor menus, saved in scene files)
- Holds physics::context (mesh colliders are loaded with the runtime's assets and jobs) and the runtime scene's physics_world, advanced in the simulation stage (only while playing in the editor)
- Destroys physics_world before the scene (release_scene())

### `ne::app::physics_module`(class)

```cpp
class physics_module final : public runtime_module
```

Physics module

- `static const module_type type` — Module type (put in runtime_desc::modules)
- `physics::context& context() noexcept` — Global physics state
- `physics::physics_world& world() noexcept` — Scene physics world
- `void release_scene() override` — When destroying the runtime, releases what is connected to the scene before the scene
- `scene::camera_obstruction camera_obstruction()` — Physics sphere cast for the third-person camera to move closer (scene::camera_obstruction; does not hit the followed body; 1 without a scene)

<a id="ne-app-pipeline_file-h"></a>

## `ne/app/pipeline_file.h`

Render pipeline files (.nrp; the render_pipeline_desc definition written as is; ne_cook copies the text as is as type render_pipeline). Games read the one runtime settings point to and put it in runtime_desc::pipeline (ne/app/runtime_settings.h); the editor reads and writes the source file.

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view pipeline_asset_type = "render_pipeline"` — Render pipeline asset type
- `result<std::string> read_pipeline_file( const std::filesystem::path& file )` — Reads a source file, checks its syntax and returns the text
- `result<void> write_pipeline_file( const std::filesystem::path& file, std::string_view text )` — Writes (writes under another name first, then replaces; creates the folder if missing)

<a id="ne-app-runtime-h"></a>

## `ne/app/runtime.h`

Creates the engine's features together and destroys them in a fixed order (keeps the application's startup and shutdown order in one place).

Creation order: platform → jobs → device → asset list → window → swap chain → textures → meshes → materials → prefabs →

```cpp
GPU scene → indirect rendering → render pipeline → renderer → scene → modules (in runtime_desc::modules order).
Destruction is in reverse (waiting for the GPU first; the scene is destroyed before modules, releasing references to module assets).
```

Threads: during app::run(), each feature has fixed threads that may touch it.

```cpp
Game thread: scene(), simulation(), schedule(), asset load(), window() operations other than input (title, IME, cursor)
Render thread:   swap_chain(), gpu_scene(), indirect(), pipeline(), renderer(), update() of textures() / meshes() / materials()
Any thread: jobs(), device() creation and destruction, assets(), load() of textures() / meshes() / materials(), gpu_work().run() (except the render thread)
Module features are documented in each module's header
```

Before run() (while creating the app) and after, anything may be touched.

### `ne::app::frame_pacing`(struct)

```cpp
struct frame_pacing
```

How apps that draw only when needed (set frame_packet::changed / offscreen_view::changed to false; editor, launcher) draw

- `u32 settle_frames = 24` — Views drawn to textures keep drawing this many frames after a change (until TAA and auto-exposure settle; at least 1)
- `u32 idle_wait_ms = 50` — While frames that draw nothing continue, the game thread sleeps until input or this time (0 does not sleep)

### `ne::app::gpu_timing`(struct)

```cpp
struct gpu_timing
```

GPU time measurement request (pipeline_request::measure): discards the first warmup frames, measures samples frames, and returns the frame whose total time (from the start of the first pass to the end of the last) is the median

- `u32 samples = 8` — Number of frames to measure (1 or more; averaged)
- `u32 warmup = 2` — Number of frames discarded
- `bool without_vsync = true` — Disables swap chain vsync while measuring (Present does not wait, so measuring finishes sooner and waits do not enter timings; tearing may be visible meanwhile). Restored after measuring

### `ne::app::runtime_desc`(struct)

```cpp
struct runtime_desc
```

Settings for creating the runtime

- `platform::window_desc window` — Window settings
- `platform::gamepad_desc gamepad` — Gamepads (XInput). If enabled, the runtime reads them and passes them in frame_context::gamepads
- `bool vsync = true` — Wait for vertical sync
- `std::string pipeline` — Render pipeline definition (render_pipeline_desc::parse()). Draws to the swap chain
- `std::vector<std::string> view_pipelines` — Pipeline definitions of views drawn to textures (frame_packet::offscreen_views; the editor's scene panels, ...). The index is offscreen_view::pipeline. Each has its own pipeline and renderer (history)
- `std::function<void( render::feature_registry& )> features` — Registers features used by the definitions. The engine registers nothing (unregistered features stay out of the executable). All built-ins via app::register_builtin_features, only the standard definition's features via app::register_standard_features, one at a time via ne/render/builtin_features.h, UI via ui::feature
- `std::vector<const module_type*> modules` — Modules to add (runtime_module.h; created and called in the order added). app::standard_modules() for the standard definition
- `audio::audio_device* audio_output = nullptr` — External sound device (used by app::audio_module instead of creating its own; must outlive the runtime). The editor shares it with previews. If nullptr, app::audio_module creates one
- `rhi::device_desc device` — GPU device settings
- `u32 worker_threads = 0` — Number of worker threads (0 means logical core count - 1)
- `std::filesystem::path asset_directory` — Asset folder (if empty, <executable folder>/assets)
- `bool assets = true` — If false, the asset folder is not read (tools that use no assets; the list is empty)
- `std::filesystem::path shader_directory` — Shader folder (if empty, <executable folder>/shaders)
- `scene::simulation_desc simulation` — Settings of the fixed-step clock (60 Hz by default)
- `frame_pacing pacing` — How frame pacing is decided
- `gpu_timing measurement` — How GPU time is measured

### `ne::app::runtime`(class)

```cpp
class runtime final : non_copyable
```

Creates the engine's features together and destroys them in a fixed order

- `static result<std::unique_ptr<runtime>> create( const runtime_desc& desc )` — Creates the runtime
- `job::scheduler& jobs() noexcept` — Job system
- `rhi::device& device() noexcept` — GPU device
- `platform::window& window() noexcept` — Main window
- `platform::gamepad_service* gamepads() noexcept` — Gamepads (nullptr if unavailable; vibration goes through here)
- `sub_windows& windows() noexcept` — Tool windows (sub windows; ne/app/sub_windows.h)
- `app::gpu_work& gpu_work() noexcept` — Interface for requesting GPU work from outside the render thread (ne/app/gpu_work.h)
- `rhi::swap_chain& swap_chain() noexcept` — Swap chain of the main window
- `const asset::asset_database& assets() const noexcept` — Asset list
- `render::texture_assets& textures() noexcept` — Texture assets
- `render::mesh_assets& meshes() noexcept` — Mesh assets
- `render::material_assets& materials() noexcept` — .nmat(mesh_renderer::materials)
- `render::gpu_scene& gpu_scene() noexcept` — GPU scene
- `render::indirect_renderer& indirect() noexcept` — GPU-driven rendering
- `render::render_pipeline& pipeline() noexcept` — Render pipeline of the main view
- `render::renderer& renderer() noexcept` — renderer of the main view
- `u32 view_pipeline_count() const noexcept` — Pipelines and renderers of views drawn to textures (indices into runtime_desc::view_pipelines; render thread)
- `render::render_pipeline& view_pipeline( u32 index ) noexcept` — Render pipeline of texture view index
- `render::renderer& view_renderer( u32 index ) noexcept` — renderer of texture view index
- `result<void> rebuild_pipeline( u32 index, std::string_view text )` — Rebuilds a pipeline from a definition and swaps it in (render thread; waits for the GPU to finish using it; the renderer's history is discarded). index is a view_pipelines index or swap_chain_pipeline (swap chain). On failure the previous one stays
- `const render::feature_registry& features() const noexcept` — Registered feature types
- `scene::scene& scene() noexcept` — Scene
- `void clear_scene()` — Destroys all scene entities and clears modules' scene state (runtime_module::clear_scene()). Use this instead of registry().clear() when closing or switching scenes or stopping play in the editor (game thread)
- `scene::simulation& simulation() noexcept` — Fixed-step clock (advanced every frame by app::run(); pausing happens here too)
- `const frame_pacing& pacing() const noexcept` — runtime_desc::pacing (settle_frames at least 1)
- `const gpu_timing& measurement() const noexcept` — runtime_desc::measurement (samples at least 1)
- `scene::frame_schedule& schedule() noexcept` — Frame stages (scene/frame_schedule.h). Register world updates here
- `scene::component_registry& components() noexcept` — Components saved in scene files (scene/component_registry.h). scene components and mesh/prefab loaders are already registered. Modules register their own (ambient lighting, DDGI, animation, audio, physics, navigation) and their asset loaders (skeletons and clips by app::animation_module, sounds by app::audio_module). The app adds game components
- `scene::debug_draw& debug_draw() noexcept` — Debug drawing lines (scene/debug_draw.h; added on the game thread). app::run() takes them at the end of the frame and passes them to rendering. To draw them, put ne.debug_draw between ne.tonemap and ne.output in the pipeline's output phase
- `scene::scene_assets& prefabs() noexcept` — Prefabs (scene files; scene/prefab.h). app::run() applies finished loads and builds prefab instance parts every frame before update(). The loader is already registered in components()
- `const std::filesystem::path& shader_directory() const noexcept` — Folder of compiled shaders
- `audio::audio_device* audio_output() const noexcept` — runtime_desc::audio_output (nullptr if none)
- `template <class T> T* find_module() noexcept` — Added modules. If not added, find_module() returns nullptr and module() asserts
- `template <class T> T& module() noexcept` — Module of T (stops if not added)
- `runtime_module* find_module( const module_type& type ) noexcept` — Finds a module by type (nullptr if absent)
- `void for_each_module( function_ref<void( runtime_module& )> fn )` — Calls fn for each module in the order added (called by app::run())
- `result<const asset::asset_entry*> find_asset( std::string_view source ) const` — Finds an asset by its pre-conversion file name (relative to SOURCE_ROOT). Error if absent
- `asset_reloader* reloader() const noexcept` — Asset reloading interface (ne/app/asset_reloader.h). Present only when playing from the editor; always nullptr in executables
- `void set_reloader( asset_reloader* next ) noexcept` — Editor hook (called only by ne_editor, never by game code): injects or removes (nullptr) the reloading interface. The editor's source_reloader injects it while it holds one
- `asset::asset_database& editable_assets() noexcept` — Editor hook (called only by ne_editor, never by game code): adds or replaces an asset cooked on the spot in the list (asset_database::add_or_replace(); the editor's asset_cooker)

### Functions, constants, type aliases and macros

- `inline constexpr u32 swap_chain_pipeline = ~0u` — Pipeline index: a runtime_desc::view_pipelines index, or the swap chain (runtime_desc::pipeline)

<a id="ne-app-runtime_module-h"></a>

## `ne/app/runtime_module.h`

Modules added to runtime. Things that take part in the frame flow (ambient light, DDGI, animation, audio, physics, navigation) are modules, and only the ones you use are added through runtime_desc::modules. Code for modules you do not add is not referenced anywhere, so it is not linked into the executable.

```cpp
desc.modules = { &ne::app::environment_module::type, &ne::app::animation_module::type };
auto& sky = rt.module<ne::app::environment_module>().assets().load( id );
```

A module registers its components and asset loaders with runtime::components() when created (needed before the editor reads a scene, so components saved in scenes are registered by modules: physics by app::physics_module, navigation by app::nav_module, audio by app::audio_module, animation by app::animation_module). Scene worlds (physics, nav, audio, animation) are also held by modules, which register them to runtime::schedule() stages when created (apps and the editor do not create worlds).

When they are called (app::run(); all do nothing by default):

```cpp
Game thread: extract()       after update() and the stages, after the scene delta is extracted. Collects what goes to rendering into per-packet storage
Render thread:   update_assets() before drawing. Finishes loaded assets
                prepare_view()  puts it into the view drawing that packet
                loading_count() number loading (added to render_result::loading)
                asset_revision() number of times loaded asset values were set or replaced (sum of asset_loader::revision()).
                                 If it changes, all views are redrawn
Game thread: clear_scene()    after runtime::clear_scene() destroys all scene entities (closing or switching scenes,
                                 stopping play in the editor). Clears state connected to the scene (playing voices, obstacle holes, crowds, ...)
Before destruction:       release_scene()  when destroying the runtime, before the scene (releases what is connected to the scene)
```

extract() and prepare_view() for the same packet do not overlap (packets alternate between the game and render threads).

### `ne::app::module_extract_context`(struct)

```cpp
struct module_extract_context
```

Input when collecting what goes to rendering on the game thread

- `const entt::registry& registry` — Scene registry
- `const frame_packet& packet` — Packet the app wrote this frame
- `u32 packet_index = 0` — Packet index (0 to frame_packet_count - 1)
- `scene::scene_delta& delta` — The extracted scene delta (modules may add to it)
- `u64 frame = 0` — Frame number
- `float delta_time = 0.0f` — Seconds the scene clock advanced (0 when not playing or paused in the editor)

### `ne::app::runtime_module`(class)

```cpp
class runtime_module
```

Base class for modules added to runtime. Called at fixed points in the frame flow

- `virtual void extract( const module_extract_context& context )` — Game thread. Collects what is passed to rendering into the packet
- `virtual void update_assets()` — Render thread. Finishes loaded assets
- `virtual void prepare_view( u32 packet_index, render::render_view& view )` — Render thread. Puts packet values into the view
- `virtual u32 loading_count() const` — Number of assets loading
- `virtual u64 asset_revision() const` — Number of times loaded assets were replaced
- `virtual void clear_scene()` — After all scene entities are destroyed, clears state connected to the scene
- `virtual void release_scene()` — When destroying the runtime, releases what is connected to the scene before the scene

### `ne::app::module_type`(struct)

```cpp
struct module_type
```

Module type: a name and a factory. Module classes have static const module_type type (looked up by runtime::module<T>())

- `using create_function = result<std::unique_ptr<runtime_module>> ( * )( runtime& rt )` — Function that creates a module
- `std::string_view name` — Name
- `create_function create = nullptr` — Factory function

<a id="ne-app-runtime_settings-h"></a>

## `ne/app/runtime_settings.h`

Reads converted runtime settings (ne/asset/runtime_settings_file.h). Used when the game starts.

```cpp
auto pipeline = ne::app::load_runtime_pipeline();   // converted assets (<executable folder>/assets)
desc.pipeline = pipeline ? std::move( pipeline ).value() : std::string( ne::app::standard_pipeline );
```

Once running, read from the runtime's asset list (read_runtime_settings( rt.assets() ); used by app::game_input::create( rt ))

### Functions, constants, type aliases and macros

- `result<asset::runtime_settings> load_runtime_settings( const std::filesystem::path& assets_directory = {} )` — <executable folder>/assets if assets_directory is empty
- `result<asset::runtime_settings> read_runtime_settings( const asset::asset_database& database )` — From the loaded asset list (runtime::assets()). Error if the settings asset is missing or unreadable
- `result<std::string> load_runtime_pipeline( const std::filesystem::path& assets_directory = {} )` — Definition of pipeline in runtime settings (converted .nrp). Error if settings or pipeline are missing or unreadable

<a id="ne-app-scene_loading-h"></a>

## `ne/app/scene_loading.h`

Reads a scene file (.nscene; cook copies the text as is) and instantiates it into the current scene. Used at game start.

```cpp
auto loaded = ne::app::load_scene( rt, "scenes/main.nscene" );   // path from the source assets/
if( !loaded ) return loaded.error();                                 // broken
if( loaded.value() == ne::app::scene_load::missing ) build_scene( rt );   // build in code if absent
```

- Reading is synchronous (scene text is small). Assets such as meshes are drawn after loading, as usual
- Skipped items such as unknown components are logged (warning)

### `ne::app::scene_load`(enum)

```cpp
enum class scene_load : u8
```

Result of load_scene() (read, or no scene)

- `loaded` — Read and instantiated
- `missing` — The asset does not exist (not in the asset list)

### Functions, constants, type aliases and macros

- `result<scene_load> load_scene( runtime& rt, std::string_view source )` — Reads a scene file and instantiates it into the current scene

<a id="ne-app-standard_pipeline-h"></a>

## `ne/app/standard_pipeline.h`

The standard render pipeline (a definition put directly into app::runtime_desc::pipeline), and the features and modules it uses:

```cpp
desc.pipeline = std::string( ne::app::standard_pipeline );
desc.features = ne::app::register_builtin_features;   // all built-in features (enough even if the definition changes later; selectable in the editor)
desc.features = ne::app::register_standard_features;  // only features standard_pipeline uses (smaller executable)
desc.modules = ne::app::standard_modules();
```

Deferred lighting (GBuffer → lighting) with shadows, AO, point lights, DDGI probes, ray traced reflections, background (environment, sky and atmosphere), TAA, bloom, auto-exposure, tone mapping, debug drawing lines and UI. Notation and the feature list are in render/render_pipeline.h; add or remove with runtime::pipeline().

Unused features do nothing if there is nothing to draw (scenes without point lights, DDGI volumes, static acceleration structures (and the ray traced reflections using them), sky and atmosphere, UI, or debug drawing lines).

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view standard_pipeline = R"( prepare scene_upload ne.scene_upload prepare raytracing ne.scene_raytracing opaque opaque ne.gbuffer after_opaque gtao ne.gtao after_opaque shadows ne.directional_shadows after_opaque light_clusters ne.light_clusters after_opaque local_shadows ne.local_shadows after_opaque ddgi ne.ddgi after_opaque lightmaps ne.lightmaps after_opaque irradiance ne.irradiance_volume after_opaque reflections ne.reflections lighting lighting ne.lighting after_lighting background ne.environment_background after_lighting atmosphere ne.atmosphere after_lighting taa ne.taa transparent particles ne.particles post_process bloom ne.bloom post_process exposure ne.exposure output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output after_output ui ne.ui compose compose ne.compose )"`
- `void register_standard_features( render::feature_registry& registry )` — Registers the features listed in standard_pipeline (and only those). Register others additionally (ne/render/builtin_features.h)
- `void register_builtin_features( render::feature_registry& registry )` — Registers all built-in features (render::register_builtin_features() and ne.ui). Built-ins are enough even if the definition (.nrp) is changed in the editor or later. Features are created only when written in the definition, so registration alone does not slow rendering (the executable just gets bigger)
- `inline constexpr std::string_view forward_pipeline = R"( prepare scene_upload ne.scene_upload after_opaque shadows ne.directional_shadows lighting forward ne.forward after_lighting background ne.environment_background output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output after_output ui ne.ui compose compose ne.compose )"` — Simple forward definition: draws and lights in one pass (ne.forward), draws the environment background, tone maps and outputs. Uses only directional light shadows (remove the shadows line if not needed either). Register features with register_builtin_features()
- `inline constexpr std::string_view ui_pipeline = R"( opaque background ne.background output output ne.output after_output ui ne.ui compose compose ne.compose )"` — UI-only definition (tools that draw no scene; the launcher, ...): fills with the background color, converts output, and overlays UI
- `void register_ui_features( render::feature_registry& registry )` — Registers the features listed in ui_pipeline (and only those)
- `inline constexpr std::string_view material_preview_pipeline = R"( lighting preview ne.material_preview after_lighting background ne.environment_background output tonemap ne.tonemap output output ne.output )"` — Material preview (the editor's material tab): draws a sphere (ne.material_preview; render/material_preview.h), draws the environment background, tone maps and outputs. Does not draw the GPU scene
- `void register_material_preview_features( render::feature_registry& registry )` — Registers the features listed in material_preview_pipeline (and only those)
- `inline constexpr std::string_view mesh_preview_pipeline = R"( lighting preview ne.mesh_preview after_lighting background ne.environment_background output tonemap ne.tonemap output debug_draw ne.debug_draw output output ne.output )"` — Mesh preview (the editor's mesh tab): draws the mesh (ne.mesh_preview; render/mesh_preview.h), draws the environment background, tone maps, overlays lines (wireframe, bounds, bones; scene::debug_lines) and outputs. Does not draw the GPU scene
- `void register_mesh_preview_features( render::feature_registry& registry )` — Registers the features listed in mesh_preview_pipeline (and only those)
- `std::vector<const module_type*> standard_modules()` — Modules that feed light to the standard_pipeline features: ambient lighting (app::environment_module), DDGI (app::ddgi_module), lightmaps (app::lightmap_module) and irradiance volumes (app::irradiance_volume_module). Sky and atmosphere are parameters of ne.atmosphere (no scene component needed). To draw skins and blend shapes, also add app::animation_module

<a id="ne-app-sub_windows-h"></a>

## `ne/app/sub_windows.h`

Tool windows (sub windows; OS windows). Opened separately from the main window and draw only UI (the editor's "render pass details", ...).

```cpp
app::sub_windows& windows = rt.windows();
const app::window_id id = windows.open( { .title = "Render pass details", .width = 1400, .height = 600 } );   // game thread
// every frame (game thread)
if( platform::window* w = windows.find( id ) )
{
    const platform::input_state input = w->read_input();   // input, size, DPI and close requests are read from the window
    ...
    frame.packet.windows.push_back( { .id = id, .ui = &list, .changed = dirty } );
}
windows.close( id );
```

- Threads: open() / close() / find() / is_open() from the game thread (they take a lock, so any thread works). The main thread creates and destroys windows between message processing in app::run(). Swap chains and drawing tools are held by the render thread
- Creation: after open(), created when the main thread next wakes (found by find() a few frames later). Owned by the main window (hidden when the main window is minimized, kept in front of it). If creation fails, it is logged and treated as closed
- Drawing: of frames put in frame_packet::windows, drawn only when changed or on a size change or repaint request. SDR, no vsync (so it does not stack with the main swap chain's wait). Filled with the background color with UI overlaid (app::ui_pipeline; register ne.background, ne.output, ne.ui and ne.compose)
- Closing: after close(), the render thread waits for the GPU and discards the swap chain, and the main thread destroys the window. The OS close button only sets platform::window::close_requested() (the app decides and calls close())
- The window returned by find() is used only during that frame (not returned after close())

### `ne::app::window_frame`(struct)

```cpp
struct window_frame
```

One frame of a sub window passed from the game thread to the render thread (frame_packet::windows)

- `window_id id = no_window` — Sub window id
- `const ui::draw_list* ui = nullptr` — Physical pixels. Not modified until drawing finishes (same rule as frame_packet)
- `std::array<float, 4> background = { 0.11f, 0.12f, 0.14f, 1.0f }` — Clear color (linear)
- `bool changed = true` — If false, not drawn unless there is a size change or repaint request

### `ne::app::sub_windows`(class)

```cpp
class sub_windows final : non_copyable
```

Manages sub windows (OS windows that draw only UI)

- `sub_windows()` — Creates an empty owner
- `window_id open( const platform::window_desc& desc )` — Requests a sub window to be opened (called from the game thread; the main thread creates it a few frames later)
- `void close( window_id id )` — Closes a sub window
- `platform::window* find( window_id id ) noexcept` — The sub window (nullptr if not yet created or closed; use it only during that frame)
- `bool is_open( window_id id ) const noexcept` — open()ed and not close()d (even if not created yet)
- `bool update_main( platform::window& main )` — --- Called by app::run() --- Main thread: creates requested windows (owned by main; input also wakes main's wait) and destroys cleaned-up ones. true if anything was created or destroyed
- `bool prepare( rhi::device& device, const render::feature_registry& registry, const std::filesystem::path& shaders, std::span<const window_frame> frames )` — Render thread (outside the frame): waits for the GPU and cleans up windows being closed; prepares windows to draw (swap chain, size). true if there is anything to draw
- `void draw( rhi::command_context& commands )` — Render thread (between the device's begin_frame() and end_frame()): draws what prepare() decided
- `void release_rendering()` — Render thread (at shutdown; the GPU has been waited for): discards swap chains and drawing tools
- `void set_waker( std::function<void()> wake )` — Wakes the main thread (to destroy cleaned-up windows). Set by app::run()

### Functions, constants, type aliases and macros

- `using window_id = u32` — Sub window id
- `inline constexpr window_id no_window = 0` — Id meaning no sub window

<a id="ne-app-system_clipboard-h"></a>

## `ne/app/system_clipboard.h`

app::system_clipboard: the OS clipboard in the form input fields take (ui::text_field_options::board and so on).

### `ne::app::system_clipboard`(class)

```cpp
class system_clipboard final : public ui::clipboard
```

The OS clipboard

- `std::string text() override` — Clipboard text
- `void set_text( std::string_view utf8 ) override` — Puts text on the clipboard

<a id="ne-app-terrain_module-h"></a>

## `ne/app/terrain_module.h`

The terrain module (runtime_module.h). Lives in ne_app and links ne_terrain PRIVATE (games that use the terrain headers link ne_terrain and register the render features with terrain::register_features()).

```cpp
desc.modules.push_back( &ne::app::terrain_module::type );
ne::terrain::height_field& field = rt.module<ne::app::terrain_module>().field();
field = ne::terrain::height_field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );
field.modify( field.bounds(), []( ne::u32 x, ne::u32 z, float& h ) { h = ...; } );
auto hit = ne::terrain::raycast( field, module.tree(), origin, direction );
```

- Modify field() on the game thread. extract() collects the changed tiles and passes them to the render thread (nothing is lost on frames that are not rendered; all views are redrawn)
- Render thread (prepare_view): applies the received changes to terrain::gpu_terrain and puts terrain::terrain_view in the view's parameters
- The water simulation (set_water_simulation()) is owned by the render thread (GPU)
- Clearing the scene (runtime::clear_scene(), for example when the editor stops playing) also removes the terrain. The terrain is not saved in scene files (the game creates it; saving comes later)

### `ne::app::terrain_module`(class)

```cpp
class terrain_module final : public runtime_module
```

- `static const module_type type`
- `explicit terrain_module( runtime& rt )`
- `terrain::height_field& field() noexcept` — Terrain heights (game thread). May be replaced (if the size changes, everything is resent)
- `const terrain::lod_tree& tree()` — Minimum and maximum height of field() (game thread; pass to the raycast terrain::raycast()). If field() was modified since the last call, only the changed tiles are applied before returning
- `terrain::lod_settings& lod() noexcept` — LOD selection and the placeholder look (game thread; used from the next frame)
- `terrain::terrain_look& look() noexcept`
- `terrain::water_look& water() noexcept` — Water look (ne.terrain_water)
- `terrain::grass_look& grass() noexcept` — Grass look and growth (ne.terrain_grass; grows when enabled)
- `terrain::terrain_overlay& overlay() noexcept` — Grid and area highlights drawn over the terrain (ne.terrain)
- `terrain::cell_paint& cells() noexcept` — Per-cell paint layers (roads and so on; game thread; may be replaced; changed rows are sent to the renderer)
- `terrain::cell_paint& cover( u32 index ) noexcept` — Per-cell cover (index up to terrain::max_covers; 0–255 = 0–1; forest floor, moss and so on; blends terrain_material::covers[ index ] by this weight; cover 0 also reduces grass). Use the same grid as cells() (otherwise it is not drawn). Modification as in cells()
- `terrain::cell_paint& canopy() noexcept` — Height of the canopy top above the ground per cell (in terrain::canopy_unit; 0 means no canopy). ne.terrain_canopy combines it with the forest density cover and reduces sky light deeper inside the canopy (constant height if absent). Grid and modification as in cover()
- `scene::strategy_camera_ground camera_ground()` — Ground height used by the top-down camera (scene::strategy_camera) (the higher of ground and water surface; call on the game thread)
- `void set_material( terrain::terrain_material material )` — Texture layers (terrain/material.h; used from the next frame; the game loads the textures with rt.textures())
- `terrain::waterfall_look& falls() noexcept` — Look of waterfalls (ne.terrain_waterfalls; found by the water simulation)
- `void set_far_layers( std::vector<terrain::far_layer_source> layers )` — Far layers (the outside of the main terrain on coarse grids; from the inside, up to terrain::max_far_layers; game thread; an empty list removes them; clear_scene() also removes them; terrain/far_layer.h). A layer's hole is the extent of the next inner layer (field() for the first layer). Heights and the drawn water surface are height_field's heights() and surface(); cover 0 (forest and so on), if present, is blended into the ground. ne.terrain draws the ground and ne.terrain_water the water surface (no shadows, grass, cell paint, covers 1 and 2, or water simulation; terrain::terrain_far_layer)
- `void set_water_simulation( terrain::water_simulation_setup setup )` — Runs the shallow water simulation (GPU; ne.terrain_water_simulation advances it each frame by the scene clock and writes the water surface to draw). Starts after the terrain has been sent (call again after replacing field(); a setup with no springs, sea or water stops it; clear_scene() also stops it). Water in field() stays the generated water (the simulated water is in water_snapshot())
- `void set_water_inflow_scale( float scale ) noexcept` — Spring rate multiplier (heavy rain, drought; 1 is normal; from the next frame)
- `float water_inflow_scale() const noexcept`
- `float water_warm_up_remaining() const noexcept` — Remaining seconds of the warm-up before starting (water_simulation_setup::warm_up) (0 when done; arrives from the render thread slightly late)
- `std::unique_ptr<terrain::water_report> take_water_report()`
- `std::shared_ptr<const terrain::water_snapshot> water_snapshot() const` — Snapshot of the simulated water depth (for game checks; from any thread; nullptr if there is no simulation or it has not been made yet. gpu_shallow_water makes one every snapshot_settings().interval frames, and it arrives from the render thread slightly late)
- `void extract( const module_extract_context& context ) override`
- `void prepare_view( u32 packet_index, render::render_view& view ) override`
- `u64 asset_revision() const override`
- `void clear_scene() override`
- `void release_scene() override`

<a id="ne-app-ui_font_faces-h"></a>

## `ne/app/ui_font_faces.h`

app::ui_font_faces: loads fonts from .nss @font-face { font-family: family; src: "fonts/Title.ttf"; } and adds them to families (used by ui_screen and the editor preview).

```cpp
app::ui_font_faces faces( rt.assets(), rt.jobs(), &m_fonts.library() );   // base: families to copy (nullptr if none)
doc.set_fonts( faces.library() );
faces.request( sheets, "ui/main.nui" );   // each time style sheets are reloaded
faces.update();                           // every frame: adds loaded fonts (recopies if base changed)
```

- library() is a copy of base's families plus the @font-face families (the default family is base's default; missing glyphs come from that font)
- src is a path from assets/ (the source file name of the asset). Logged if not in the assets
- Fonts once loaded are kept even if the @font-face is removed (removed from families)

Used on the game thread. Destruction order: destroy documents using library() first

### `ne::app::ui_font_faces`(class)

```cpp
class ui_font_faces final : non_copyable
```

Loads .nss @font-face fonts and adds them to families

- `ui_font_faces( const asset::asset_database& assets, job::scheduler& jobs, const ui::font_library* base )` — Creates it with the asset list, the job system and base families
- `const ui::font_library& library() const noexcept` — Families with fonts added
- `void request( std::span<const ui::style_sheet* const> sheets, std::string_view owner )` — Uses sheets' @font-face (starts loading new ones; owner is the name used in logs)
- `bool update()` — Updates the font families (true if rebuilt)

<a id="ne-app-ui_fonts-h"></a>

## `ne/app/ui_fonts.h`

app::ui_fonts: screen UI fonts. From ne's language and font table (ne/core/language_catalog.h), loads those present in the asset folder fonts/, and adds them to a family (default "body") as they finish loading.

```cpp
app::ui_fonts fonts( rt );
doc.set_fonts( fonts.library() );   // the document re-lays out when families or language change
fonts.update();                     // every frame (game thread)
```

- Added in table order. Fonts with languages are used first for those languages (font_library::add())
- To use fonts of your own choosing, add them to library() directly
- Destruction order: destroy documents using these fonts first (library() references the fonts)

### `ne::app::ui_fonts`(class)

```cpp
class ui_fonts final : non_copyable
```

Screen UI fonts (loads those in the asset folder fonts/)

- `ui_fonts( const asset::asset_database& assets, job::scheduler& jobs, std::string_view family = "body" )` — Creates it with the asset list and the job system
- `explicit ui_fonts( runtime& rt, std::string_view family = "body" )` — Creates it with a runtime
- `void update()` — Adds loaded fonts to families
- `ui::font_library& library() noexcept` — Font family
- `void set_language( std::string_view tag )` — Changes the language (BCP 47; fonts matching the language are used first)
- `std::size_t count() const noexcept` — Number of fonts to load (those present in the assets)
- `bool ready() const noexcept` — All fonts have been added to the family

<a id="ne-app-ui_images-h"></a>

## `ne/app/ui_images.h`

app::ui_images: loads textures from .nui <image src="textures/coin.png"/> and .nss url( textures/panel.png ) (background and border images) and registers them in ui::document under the same name (used by ui_screen and the editor preview).

```cpp
app::ui_images images( rt.assets(), rt.textures() );
images.request( markup, sheets, "ui/main.nui" );  // each time a .nui or .nss is reloaded (releases ones no longer used)
… every frame …
images.update( doc, markup, instance );           // registers when loaded and replaces images of created elements
```

- src and url() are paths from assets/ (the source file name of the asset). If not in the assets, logged and only the space is reserved
- Reloaded textures (reconverted) are also replaced in update()
- Elements created from templates get images if registered when created (callers recreate those created before registration)

Used on the game thread.

### `ne::app::ui_images`(class)

```cpp
class ui_images final : non_copyable
```

Loads .nui <image> textures and registers them in a document

- `ui_images( const asset::asset_database& assets, render::texture_assets& textures )` — Creates it with the asset list and texture assets
- `void request( const ui::markup& markup, std::span<const ui::style_sheet* const> sheets, std::string_view owner )` — Starts loading markup's <image src> and url() in style, and url() in the rules of sheets (owner is the name used in logs)
- `bool update( ui::document& doc, const ui::markup& markup, const ui::markup_instance& instance )` — Registers loaded (replaced) textures in doc and replaces images of instance's elements. true if anything changed

<a id="ne-app-ui_screen-h"></a>

## `ne/app/ui_screen.h`

app::ui_screen: loads one UI file (.nui) and overlays it on screen (the game's screen UI).

```cpp
app::ui_fonts m_fonts{ rt };
auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library() );   // source file name of the asset
screen->on_rebuild( [ this ] { m_title = m_screen->find( "title" ); } );   // look up again after reloading rebuilds elements
… every frame (inside the game's update()) …
m_fonts.update();
screen->process( frame );                  // 1. reload and input (pointer over UI is taken by UI)
if( screen->clicked( "start" ) ) { … }     // 2. ask what was clicked and change elements
screen->draw( frame, rt.window().dpi_scale() );   // 3. lay out and draw (puts ui::ui_overlay in frame.packet)
```

- Input: holds a ui::interaction. Hovered and pressed elements get :hover and :pressed (change appearance in .nss), and clicked() tells whether something was clicked. Asking by id means no re-lookup is needed after a reload rebuilds elements. The pointer over UI and keys while typing in an input field do not reach the game (input_focus; game controls read frame.focus.game_input()). Empty space (the root) passes through to the game
- Keyboard and gamepad selection (set_navigation( true, "start" ) and so on; off by default): arrow keys, the d-pad and the left stick move between focusable elements (focusable: true in .nss; :focus changes their look), and Enter, Space and A press them (delivered to clicked()). While enabled, the UI takes the keyboard and gamepad (they are not passed to the game). Esc and B are reported by cancelled() (the game decides whether to close). If a mouse click on empty space removes the focus, selection stops (navigation() becomes false, and keys and the gamepad go to the game)
- Write input widgets in the .nui, such as <slider id="volume" max="100" step="5"/> (ne/ui/markup.h), and connect them to variables every frame after process() with if( screen->edit( "volume", settings.volume ) ) { … } (writes the variable and returns true if a person changed it; otherwise shows the variable's value). The connection survives reloads that rebuild the elements. For variable types and replacing choices, see widgets() (ne/ui/markup_widgets.h)
- For a window that blocks everything else until closed, use ui::confirm_dialog( screen->doc(), screen->input() ) (ne/ui/confirm_dialog.h). While open it can be operated with keyboard and gamepad even if navigation is off, and neither reaches the game
- ui::dropdown and ui::context_menu are shown in popups() (ui::dropdown( screen->doc(), screen->input(), screen->popups(), parent element, choices )). While open, the menu uses the pointer, keyboard and gamepad, and none of them reach the game or the screen behind. They use the built-in look, not the .nui's sheets (change it with popups().add_style_sheet())
- Text in the .nui tooltip attribute (document::set_tooltip()) appears shortly after hovering or selecting the element (ui::tooltip; style with .ne-tooltip)
- To overlay other UI on the same screen, draw into the same target via draw()'s extra (one ui::ui_overlay per packet)
- <stylesheet src> is relative to the .nui source file name and looked up in the asset list (found by name even after conversion)
- <image src> and .nss url() are paths from assets/; images appear in process() once textures finish loading (app::ui_images)
- .nss @font-face fonts are added to a copy of fonts' families (app::ui_font_faces; re-laid out in process() once loaded)
- With strings (app::ui_strings::table()), "@key" text is translated. Changing the language rewrites in process(). Use localize() for elements created later
- Reloading (only when playing from the editor; app::asset_reloader): when .nss changes, only appearance changes (elements stay). When .nui changes, elements are rebuilt and on_rebuild is called. A .nui with errors is not read (the previous one stays; logged). Executables do nothing

Used on the game thread.

### `ne::app::ui_screen_desc`(struct)

```cpp
struct ui_screen_desc
```

Settings for creating ui_screen

- `const asset::asset_database& assets` — Asset list
- `std::string source` — Source file name of the .nui ("ui/main.nui")
- `asset_reloader* reloader = nullptr` — The asset_reloader used for watching (runtime::reloader(); no reloading if none)
- `const ui::font_library* fonts = nullptr` — Font families (default if nullptr)
- `render::texture_assets* textures = nullptr` — Loads <image src> (runtime::textures(); src images do not appear without it)
- `job::scheduler* jobs = nullptr` — Loads .nss @font-face (runtime::jobs(); fonts are used as is without it)
- `const ui::text_lookup* strings = nullptr` — Translates "@key" text (app::ui_strings::table(); left as written without it)
- `bool navigation = false` — Keyboard and gamepad selection (set_navigation())

### `ne::app::ui_screen`(class)

```cpp
class ui_screen final : non_copyable
```

Loads one UI file (.nui) and overlays it on screen

- `static result<std::unique_ptr<ui_screen>> create( ui_screen_desc desc )` — Creates a ui_screen
- `static result<std::unique_ptr<ui_screen>> create( runtime& rt, std::string_view source, const ui::font_library* fonts = nullptr, const ui::text_lookup* strings = nullptr )` — Creates a ui_screen from a runtime and a UI file name
- `ui::document& doc() noexcept` — Element tree
- `ui::interaction& input() noexcept` — Input
- `ui::ui_root& popups() noexcept` — Layer where menus are shown (in front of the screen UI)
- `ui::markup_widgets& widgets() noexcept` — Widgets written in the .nui
- `template <ui::widget_variable T> bool edit( std::string_view id, T& variable )` — Connects the widget with id and a variable (ui::markup_widgets::edit())
- `template <ui::widget_variable T> bool edit( ui::node n, T& variable )` — Connects an element's widget and a variable (for elements made from templates, and so on)
- `ui::markup_instance instantiate_template( std::string_view name, ui::node parent )` — Creates a template's contents as children of parent (also creates widgets and translates "@key")
- `ui::node find( std::string_view id ) const noexcept` — Element with id (invalid if absent)
- `bool clicked( std::string_view id ) const noexcept` — The element with id was clicked this frame
- `bool clicked( ui::node n ) const noexcept` — The element was clicked this frame
- `bool hovered( std::string_view id ) const noexcept` — The pointer is over the element with id
- `bool hovered( ui::node n ) const noexcept` — The pointer is over the element
- `const ui::markup& markup() const noexcept` — Parsed .nui
- `const ui::markup_instance& instance() const noexcept` — Table of created elements
- `void on_rebuild( std::function<void()> fn )` — Sets the function called on reload
- `void localize( ui::node root )` — Translates "@key" in elements created later (templates, ...) (when strings is given; rewritten when the language changes)
- `void set_navigation( bool on, std::string_view first = {} )` — Keyboard and gamepad selection. When enabling, focus goes to first's id if given. Disabling drops focus
- `bool navigation() const noexcept` — Operating with keys or gamepad
- `bool cancelled() const noexcept` — A back action happened this frame (Esc, B button)
- `ui::node focus() const noexcept` — Focused element
- `bool focused( std::string_view id ) const noexcept` — The element with id has focus
- `void process( frame_context& frame )` — One frame: process() → (game asks and changes) → draw(). apply_reloads() and input (hit-tested on the previous frame's layout). Added to frame.focus
- `void draw( frame_context& frame, float scale )` — layout() → paint() (→ extra draws more), then puts ui::ui_overlay in frame.packet
- `void draw( frame_context& frame, float scale, function_ref<void( ui::draw_list& )> extra )` — Draws (extra can add lines, ...)
- `bool apply_reloads()` — Per widget (for tests and custom drawing). Reloads changed files. true if elements were rebuilt
- `void layout( glm::vec2 viewport, float scale, float delta_time )` — Lays out
- `ui::draw_list& paint( u32 packet_index )` — Draw target of packet packet_index (not modified until drawing finishes)

<a id="ne-app-ui_strings-h"></a>

## `ne/app/ui_strings.h`

app::ui_strings: the game's UI text table. Reads assets/strings/<language>.ntxt (per language the game supports) into a ui::string_table.

```cpp
app::ui_strings strings( rt, languages, &m_fonts );   // the first of languages is the fallback (untranslated keys use it)
auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library(), &strings.table() );   // translates "@key"
strings.set_language( "ja" );                          // switches text and font language together
strings.text( "hud.stop" );                            // text written in C++ ("@hud.stop" if absent)
strings.format( "hud.score", { { "points", "120" } } ); // fills {points} (ui::format_string())
strings.update();                                      // every frame: rereads edited .ntxt (only when playing from the editor)
```

- Languages without tables are logged (the fallback is used for them). Lines with errors are logged and skipped too

Used on the game thread

### `ne::app::ui_strings`(class)

```cpp
class ui_strings final : non_copyable
```

The game's UI text table (reads .ntxt per language)

- `ui_strings( const asset::asset_database& assets, asset_reloader* reloader, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr )` — With fonts, set_language() also changes the font language
- `ui_strings( runtime& rt, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr )` — Creates it with a runtime and supported languages
- `const ui::string_table& table() const noexcept` — Text table
- `void set_language( std::string_view tag )` — Changes the language
- `const std::string& language() const noexcept` — The current language (what was passed to set_language())
- `std::string text( std::string_view key ) const` — Text for a key (looked up in the current language → the fallback language → "@key")
- `std::string format( std::string_view key, std::initializer_list<ui::string_arg> args ) const` — Fills arguments into text
- `void update()` — Rereads edited tables
- `static std::string source_of( std::string_view tag )` — File name of a language's .ntxt ("strings/<language>.ntxt")

<a id="ne-app-view_target-h"></a>

## `ne/app/view_target.h`

Render target of a view drawn to a texture (frame_packet::offscreen_views). Used to draw 3D inside UI, like the editor's scene panel.

```cpp
app::view_target target( rt.device() );
// game thread, every frame (call even while the panel is hidden; just pass the current size)
target.resize( panel_size, frame );   // physical pixels; recreated if changed
frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target.target(), .view = …, .lens = … } );
doc.set_image( panel_image, { .texture = target.bindless(), .size = … } );   // shown as an image in UI (the swap chain view)
```

- The previous texture is kept until the render thread finishes drawing the packets that used it (known via frame_context::rendered), then destroyed. Destroying it immediately would leave undrawn packets pointing at a destroyed texture
- Format is r8g8b8a8_unorm_srgb (SDR; UI can read it as an image directly). The render thread returns drawn textures to shader_resource state (UI in later views of the same frame can read them)
- Used on the game thread. Creating and destroying via rhi::device when recreating waits for the frame being drawn to finish (device lock)

### `ne::app::view_target`(class)

```cpp
class view_target final : non_copyable
```

Render target of a view drawn to a texture

- `static constexpr rhi::format format = rhi::format::r8g8b8a8_unorm_srgb` — Texture format
- `explicit view_target( rhi::device& device, std::string_view name = "view_target" )` — Creates it with a device
- `void resize( glm::uvec2 extent, const frame_context& frame )` — Matches the size (physical pixels). Discards the texture if either dimension is 0. If creation fails it stays empty (logged). Destroys retired textures after checking finished frames (frame.rendered)
- `bool valid() const noexcept` — Has a texture
- `glm::uvec2 size() const noexcept` — Texture size
- `rhi::texture_handle texture() const noexcept` — Texture
- `u32 bindless() const noexcept` — Passed to UI images (image_content::texture)
- `render::render_target target() const noexcept` — Put in offscreen_view::target (not drawn if empty)
- `u64 id() const noexcept` — Put in offscreen_view::view_key (differs per view; unchanged by resizing)
