# editor — Editor (public parts used by games)

The public part of the editor used from game projects. The editor itself (panels, workspaces, documents) lives in `engine/src/editor` and is not covered here.

- `editor_app` takes the game's definition (`app::runtime_desc`) and how to build and play its scene, and opens the same game in an editing screen (`editor_app.h`). The game executable and the editor executable are built from the same definition.
- Editor text is `text_catalog` (looked up by key; Japanese and English); per-user settings are `user_settings`.
- Selection, the gizmo, click selection, asset placement, prefab override marks and the light probe tools are editor tools.

## Headers

- [`ne/editor/asset_placement.h`](#ne-editor-asset_placement-h) — Places assets in a scene
- [`ne/editor/editor_app.h`](#ne-editor-editor_app-h) — The editor, which opens a game in an editing view
- [`ne/editor/editor_fonts.h`](#ne-editor-editor_fonts-h) — Editor UI fonts
- [`ne/editor/editor_texts.h`](#ne-editor-editor_texts-h) — Editor text table (Japanese and English)
- [`ne/editor/gizmo.h`](#ne-editor-gizmo-h) — Gizmo (move, rotate, scale)
- [`ne/editor/light_probes.h`](#ne-editor-light_probes-h) — Editor tools for light probes
- [`ne/editor/prefab_marks.h`](#ne-editor-prefab_marks-h) — Prefab override marks
- [`ne/editor/selection.h`](#ne-editor-selection-h) — Selection handling
- [`ne/editor/selection_picker.h`](#ne-editor-selection_picker-h) — Picks entities by clicking in the 3D view
- [`ne/editor/text_catalog.h`](#ne-editor-text_catalog-h) — Translations of tool text
- [`ne/editor/user_settings.h`](#ne-editor-user_settings-h) — Per-user tool settings

<a id="ne-editor-asset_placement-h"></a>

## `ne/editor/asset_placement.h`

Places assets in the scene (shared by the assets panel, hierarchy and inspector).

```cpp
if( editor::is_placeable( entry ) ) { auto placed = editor::place_asset( registry, components, *entry ); }
```

- What can be placed (in placeable_types order): prefabs (scene) and meshes (mesh = model)
- Prefabs become instance roots (scene::place_prefab); meshes become entities with name, transform and mesh_renderer (material fields empty: the mesh's default materials). Both are named after the file (without extension)
- Cannot be placed without a loader (type_registry::asset_loader<scene_document>() / <gpu_mesh>())

### Functions, constants, type aliases and macros

- `inline constexpr std::array<std::string_view, 2> placeable_types = { scene::scene_document::asset_type, asset::mesh_format::asset_type }` — Asset types that can be placed in a scene (scenes and meshes)
- `bool is_placeable( const asset::asset_entry* entry ) noexcept` — An asset that can be placed in the scene (null cannot be placed)
- `std::vector<const asset::asset_entry*> placeable_assets( const asset::asset_database& database )` — Placeable items in database (placeable_types order, index order within)
- `std::optional<entt::entity> place_asset( entt::registry& registry, const scene::component_registry& components, const asset::asset_entry& entry )` — The placed root. None for unplaceable types or without a loader

<a id="ne-editor-editor_app-h"></a>

## `ne/editor/editor_app.h`

Editor: takes the game's definition (app::runtime_desc) and how to build and play its scene, and opens the same game in an editing screen. Game executables do not link ne_editor, so editor code is not included.

```cpp
// game: build the scene (build_scene) and start playing in the current scene (start; finds entities in the scene rather than creating them; scene::find_by_name())
ne::result<void> build_scene( ne::app::runtime& rt );
ne::result<std::unique_ptr<ne::app::application>> start( ne::app::runtime& rt );
// src/main.cpp (game): calls build_scene → start in order
int main() { return ne::app::run( desc(), []( ne::app::runtime& rt ) -> ... { build_scene( rt ); return start( rt ); } ); }
// editor/main.cpp (editor)
int main() { return ne::editor::run_editor( desc(), { .build_scene = build_scene, .start = start } ); }
```

- On opening, build_scene() builds the scene for editing. While editing, scene time does not advance (frame_context::advance_scene; the animation and physics stages)
- Play (▶ in the title bar): saves the scene as text, start() builds what plays, and update() / late_update() are called every frame. The game panel draws with the camera and parameters the game wrote into frame_packet (view_pipelines 1 = the game's definition; frame_context::viewport is the panel size). Clicking the game panel gives the game input; clicking elsewhere or Shift+F1 releases it. Pause stops calling update() and stops time. Stop (■, ▶ again, or the game's update() returning false) destroys what plays and restores the scene to before play (changes during play are not kept). frame_packet::pipeline_parameters are not used during play. While editing, the game panel shows the view from the scene's first camera
- Scene file (editor_game::scene_file): saved under the source asset folder (written to editor_project.txt next to the editor by CMake's ne_deploy_editor( <target> SOURCE_ASSETS assets )) (File menu and Ctrl+S; written to a temporary file, then replaced). On opening, the file is read if it exists; otherwise build_scene(). If changed since saving, ● appears in the status bar and title. "Revert to saved" (on the selected tab) rereads from the file. Neither saving nor reverting is possible during play. The game reads the same file with app::load_scene()
- Tools: hierarchy (parent-child tree; create, place assets (prefabs, meshes), rename, delete, drag to reparent), inspector (editor::inspector_panel; values of the selection), click selection (editor::selection_picker), gizmo (editor::gizmo), selection outline (ne.outline). The selection is shared via editor::selection
- The viewpoint is the editor camera (not a scene entity, so it appears neither in the inspector nor in saves). Starts at the scene's first camera. Right drag to look, W A S D / E Q to move, Shift for speed, wheel to change speed
- Screen: a custom title bar (menus, play buttons, gizmo toggle), docking panels (scene, game, hierarchy, inspector, console, assets; ui::dock_space; layout kept in %LOCALAPPDATA%\ne\editor_layout.txt), and a status bar. The scene panel shows 3D drawn into a texture of its size (app::view_target) as an image (gizmo, click selection and viewpoint only over it; coordinates and aspect ratio are the panel's). 3D is not drawn while the panel is not visible
- Controls: Tab cycles the gizmo move → rotate → scale; X toggles world / entity axes (also via title bar buttons). Closing the window exits
- Audio: one sound device is created at startup (a silent device if there is no output device), shared between previews in the sound tab and the played scene's app::audio_module (runtime_desc::audio_output). Stopping stops only the game's voices
- Text uses the Noto Sans family (editor::editor_fonts in editor_fonts.h; loaded on a worker; until loaded or if absent, the tool shows no glyphs)
- UI language (CJK glyph forms) and size come from user settings (user_settings.h; changed in the launcher's "Settings"). Read on opening

### `ne::editor::editor_game`(struct)

```cpp
struct editor_game
```

How the game builds its scene and plays (function names can be passed directly)

- `std::function<result<void>( app::runtime& )> build_scene` — Function that creates the initial scene
- `std::function<result<std::unique_ptr<app::application>>( app::runtime& )> start` — Function that starts play in the current scene (creates and returns the application)
- `std::string_view scene_file` — Scene file (path from the source asset folder, e.g. "scenes/main.nscene"; not saved if empty; the string must live during run_editor())
- `std::string_view ui_file` — UI file (likewise, e.g. "ui/main.nui"). Opened when entering the UI workspace if no UI is open (along with <stylesheet src> .nss). Not opened if empty
- `std::span<const std::string_view> languages` — Languages the game supports (BCP 47; the first is the fallback). Used for the UI preview language choices and to read assets/strings/<language>.ntxt

### Functions, constants, type aliases and macros

- `result<app::runtime_desc> editor_runtime_desc( const app::runtime_desc& game )` — Editor definition: the swap chain draws only UI (app::ui_pipeline); texture view 0 (scene panel) uses editor_pipeline(), 1 (game panel) the game's definition as is, 2 and 3 material and mesh preview (view_pipelines in editor_pipeline.h). Feature registration adds, after the game's, those of ui_pipeline, material and mesh preview, ne.pick, ne.environment_capture, ne.outline and ne.debug_draw. Everything else stays as the game's (window title too)
- `result<std::string> editor_pipeline( std::string_view game_pipeline )` — Adds to the game's render pipeline definition if missing: ne.pick (end of after_opaque), ne.environment_capture (end of transparent), ne.outline (before ne.debug_draw in output), ne.debug_draw (before ne.output in output). Ids of added ones start with editor_
- `int run_editor( const app::runtime_desc& game, const editor_game& entry )` — Runs the editor. Return value as for app::run() (1 for startup failure)

<a id="ne-editor-editor_fonts-h"></a>

## `ne/editor/editor_fonts.h`

Editor UI fonts: uses only the Noto Sans family (separate from game fonts; independent of OS fonts). CMake's ne_deploy_editor() places the files in editor/fonts/ next to the editor executable (all fonts in the language and font table ne/core/language_catalog.h; not narrowed, since the editor shows its own text and user-written names in any language). The editor reads what is present, adds it to one ui::font_library family, and chooses the UI language (a setting; the OS language by default). Order follows font_library's rules (UI-language CJK font → Noto Sans → other CJK; CJK characters differ in glyph forms per language, so the language's comes first). Languages and fonts are added in the table in cmake/ne_languages.cmake

### `ne::editor::editor_fonts`(class)

```cpp
class editor_fonts final : non_copyable
```

Tool (editor, launcher) UI fonts: loads what is in editor/fonts/ on a worker and adds it to the family family of library(). The language is the OS UI language. Pass library() to UI from the start (re-laid out when fonts are added). Without fonts, the UI shows no glyphs (logged)

```cpp
editor::editor_fonts fonts( rt.jobs() );
gui.set_fonts( fonts.library() );
// every frame (game thread)
fonts.update();
```

- `explicit editor_fonts( job::scheduler& jobs, std::string_view family = "ne.editor", std::string_view language = {} )` — language: UI language (BCP 47; chooses CJK glyph forms). The OS UI language if empty
- `~editor_fonts()` — Waits for loading in progress, then destroys
- `const ui::font_library& library() const noexcept` — Font families (usable as fonts finish loading)
- `void update()` — Adds loaded fonts to families
- `void set_language( std::string_view language )` — Changes the UI language (the OS language if empty; UI using library() is re-laid out)

### Functions, constants, type aliases and macros

- `std::filesystem::path editor_font_directory()` — Folder of the editor fonts (<executable folder>/editor/fonts)

<a id="ne-editor-editor_texts-h"></a>

## `ne/editor/editor_texts.h`

Editor text table (Japanese and English; ne/editor/text_catalog.h). Keys per tool: app. / menu. / panel. / toolbar. / status. / inspector. / prefab.. Log and error text (read by developers) is not in the table.

```cpp
text_catalog texts;
add_editor_texts( texts );
texts.set_language( effective_language( settings, platform::ui_language() ) );
```

### Functions, constants, type aliases and macros

- `void add_editor_texts( text_catalog& texts )` — Adds editor text to the table (Japanese and English)

<a id="ne-editor-gizmo-h"></a>

## `ne/editor/gizmo.h`

editor::gizmo: moves, rotates and scales selected entities by dragging on-screen handles.

```cpp
editor::gizmo gizmo;
// game thread every frame; after foreground UI, before the camera
gizmo.update( registry, selected, frame.input, camera, frame.focus.pointer_free() );
frame.focus.add( gizmo );                                  // uses the pointer over handles and while dragging
gizmo.draw( registry, selected, camera, rt.debug_draw() ); // drawn with lines visible behind objects
```

- Move: arrows on the three axes (moves only along that axis)
- Rotate: rings on the three axes (rotates around that axis by the angle swept around the entity on screen)
- Scale: boxes at the tips of the three axes (that axis only) and a center box (uniform scale; horizontal mouse movement)
- Axis orientation: world or entity (local). Scale always uses entity axes (scale is per entity axis)
- On-screen size is gizmo_options::size (physical pixels) regardless of distance from the camera
- Grab a handle with the left button and move until release. Esc while grabbing restores (the keyboard is also used). Not grabbed while the right button is held (while rotating the camera)
- Writes transform (the value relative to the parent). For entities with a parent, values moved in world space are converted to parent-relative values. A patch signal is emitted on every write (physics and audio see it as is)
- With multiple selections: handles appear on entity (primary), and others at grab time move along. The change in the primary's world transform (since the grab) is applied to each world transform (translations offset, rotations around the primary's position, scaling along the primary's axes from its position). Do not include descendants of entity in others (they would move twice with the parent). Esc restores all
- Can be passed as a layer of app::input_focus (app::input_layer)

### `ne::editor::gizmo_mode`(enum)

```cpp
enum class gizmo_mode : u8
```

Gizmo operation (move, rotate, scale)

- `translate` — Translation
- `rotate` — Rotation
- `scale` — Scale

### `ne::editor::gizmo_space`(enum)

```cpp
enum class gizmo_space : u8
```

Gizmo axis orientation (world or local)

- `world` — World X Y Z
- `local` — Entity orientation (world rotation including parents)

### `ne::editor::gizmo_options`(struct)

```cpp
struct gizmo_options
```

Gizmo appearance and operation settings (size, snapping, ...)

- `float size = 110.0f` — Axis length (physical pixels)
- `float pick_distance = 8.0f` — Distance within which handles can be grabbed (physical pixels)
- `float line_width = 3.0f` — Line width (physical pixels)

### `ne::editor::gizmo`(class)

```cpp
class gizmo final
```

Moves, rotates and scales the selected entity with on-screen handles

- `explicit gizmo( gizmo_options options = {} )` — Creates it with settings
- `void set_mode( gizmo_mode new_mode ) noexcept` — Changes the operation (not while grabbing)
- `gizmo_mode mode() const noexcept` — Current operation
- `void set_space( gizmo_space new_space ) noexcept` — Changes the axis orientation
- `gizmo_space space() const noexcept` — Current axis orientation
- `void update( entt::registry& registry, entt::entity entity, const platform::input_state& input, const ui::world_camera& camera, bool pointer_allowed, std::span<const entt::entity> others = {} )` — Processes input. Does nothing if entity is invalid or has no transform (releases if grabbing). If pointer_allowed is false, no new grab starts (over foreground UI; an ongoing grab continues)
- `void draw( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera, scene::debug_draw& debug ) const` — Draws handles (hovered or grabbed ones in yellow)
- `bool dragging() const noexcept` — Dragging
- `bool wants_pointer() const noexcept` — Uses the pointer (over a handle or dragging; an app::input_layer function)
- `bool wants_keyboard() const noexcept` — Uses the keyboard (while dragging; Esc reverts; keys are not passed to the camera)
- `platform::cursor_shape cursor() const noexcept` — Cursor shape for the handle under the pointer
- `std::optional<ui::rect> text_input_area() const noexcept` — Input area while typing a number (IME position; nullopt if none)
- `bool committed_composition() const noexcept` — IME composition was committed this frame

<a id="ne-editor-light_probes-h"></a>

## `ne/editor/light_probes.h`

Light probe editor tools:

- light_probe_bake_session: bakes a whole volume (including bricks far from the camera) and collects values of all bricks (render::light_probe_bake; write with save_light_probes() when done).
- save_light_probes(): writes volume values (render::light_probe_volume_values; read back by ne.light_probes) into the source .nprobes. Only bricks placed on the GPU are read back, so if the previous file has the same shape (placement, size, counts), other bricks keep their previous values. Once ne_cook converts the written file, it becomes the initial value at next startup (used without baking if the volume's placement, size and counts match).
- draw_light_probe_bounds(): only the volume bounds frame (the editor's scene panel).
- draw_light_probe_volume(): draws the volume bounds (frame and the inner frame of the edge fading back to ambient), the brick (4³ probes) boundary grid, and crosses at probe positions with debug drawing lines (used for the volume selected in the inspector; spacing uses the same settings as ne.light_probes, decided from all volumes in the scene). Large volumes with more than max_marks crosses or max_grid_lines grid lines draw only within mark_distance of the camera (omitted if no camera is passed).

```cpp
// game thread: request a readback and write render::light_probe_snapshots from render_result::outputs a few frames later
frame.packet.parameters.set( render::light_probe_readback{ ++request } );
if( const auto* probes = rendered.outputs.find<render::light_probe_snapshots>() )
    for( const render::light_probe_snapshot& s : probes->snapshots ) { if( s.values ) { editor::save_light_probes( *s.values, path ); } }
```

### `ne::editor::light_probe_bake_session`(class)

```cpp
class light_probe_bake_session
```

Full bake of a volume. Request with start() (puts render::light_probe_bake in frame_packet::parameters), and pass finished results (render::light_probe_bake_results in render_result::outputs) to receive() every frame

```cpp
if( key_pressed ) { session.start( frame.packet, volume ); }
if( auto done = session.receive( frame.rendered ) ) { if( *done ) { editor::save_light_probes( **done, path ); } }
```

- `void start( app::frame_packet& packet, entt::entity volume )` — Starts a full bake of volume volume (an entity with scene::light_probe_volume) (the previous one is discarded)
- `std::optional<result<render::light_probe_volume_values>> receive( std::span<const app::render_result> rendered )` — Accumulates arrived results. Returns the volume values (all bricks) when complete, an error on failure, nullopt otherwise
- `bool active() const noexcept` — Baking
- `u32 done() const noexcept` — Number of finished bricks
- `u32 total() const noexcept` — Number of bricks to bake

### `ne::editor::light_probe_draw_options`(struct)

```cpp
struct light_probe_draw_options
```

How light probe lines are shown (frame, probes, colors)

- `render::light_probe_settings settings` — ne.light_probes settings (max_probes, min_spacing and stream_distance decide the spacing)
- `std::optional<glm::vec3> camera` — Camera position (to draw only near the camera in a large volume)
- `float mark_distance = 16.0f` — Range drawn in a large volume (distance from the camera, meters)
- `u32 max_marks = 8192` — Maximum crosses (larger volumes draw only nearby; one cross is 6 vertices)
- `u32 max_grid_lines = 4096` — Maximum brick grid lines (larger volumes draw only nearby)

### Functions, constants, type aliases and macros

- `std::vector<std::byte> light_probe_source_file( const render::light_probe_volume_values& values, std::span<const std::byte> previous = {} )` — Turns volume values into a source file (.nprobes holding brick contents). If previous is a source file with the same shape (placement, size, counts), bricks absent from values keep its values. The file GUID is empty (ne_cook fixes it to the meta file's GUID)
- `result<void> save_light_probes( const render::light_probe_volume_values& values, const std::filesystem::path& path )` — Writes light_probe_source_file() to path (using the previous file as previous if it exists). Writes to a temporary file, then replaces (if interrupted, the previous file remains)
- `inline constexpr glm::vec4 light_probe_volume_color = { 0.3f, 0.9f, 1.0f, 1.0f }` — Frame color of an enabled volume
- `inline constexpr glm::vec4 light_probe_volume_off_color = { 0.6f, 0.6f, 0.6f, 1.0f }` — Frame color of disabled volumes
- `bool draw_light_probe_bounds( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, float width = 1.5f )` — Only the volume bounds frame (visible behind objects; does not use spacing, so ne.light_probes settings are not needed). true if drawn
- `bool draw_light_probe_volume( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, const light_probe_draw_options& options = {} )` — Draws if entity has scene::light_probe_volume and transform. true if drawn

<a id="ne-editor-prefab_marks-h"></a>

## `ne/editor/prefab_marks.h`

Prefab override marks (used by the inspector): whether the selected entity is a prefab instance root or part, and the overrides of the outermost root. Computed only on refresh() (it builds the prefab in a separate registry to compare, so not every frame). Comparison bases are reused and discarded with reset_baseline() (when using a reloaded prefab).

```cpp
marks.refresh( registry, components, selected );
if( marks.find( "point_light", "range", scene::prefab_change::set_field ) ) { … mark … }
```

### `ne::editor::prefab_marks`(class)

```cpp
class prefab_marks final : non_copyable
```

Prefab override marks (where in the prefab the selected entity is)

- `prefab_marks()` — Creates an empty owner
- `void refresh( const entt::registry& registry, const scene::component_registry& components, entt::entity e )` — Re-examines e's location and recomputes the outermost root's overrides (empty if e is null or unrelated to prefabs)
- `void clear() noexcept` — Clears marks
- `void reset_baseline()` — Makes current overrides the comparison baseline
- `const std::optional<scene::prefab_location>& location() const noexcept` — Location of the selected entity within the prefab (if it is a part)
- `bool instance_root() const noexcept` — The selected entity is an instance root
- `entt::entity instance() const noexcept` — The outermost instance root (null if none)
- `std::span<const scene::prefab_override> overrides() const noexcept` — Overrides of the outermost root
- `const scene::prefab_override* find( std::string_view component, std::string_view field, scene::prefab_change change ) const` — Override of the selected part (any field if field is empty; none if not a part)
- `std::vector<std::string_view> removed_components() const` — Components removed from the selected part

<a id="ne-editor-selection-h"></a>

## `ne/editor/selection.h`

Selection handling (editor tool).

### `ne::editor::selection`(class)

```cpp
class selection
```

Selected entities (shared among editor tools: hierarchy, inspector, gizmo, click selection, outline). Multiple can be selected. entity() is the primary (last selected; the gizmo center, what the inspector shows). revision() increments whenever the selection changes (the hierarchy expands parents and scrolls into view when it changes from outside)

- `entt::entity entity() const noexcept` — Last selected entity (entt::null if none)
- `std::span<const entt::entity> entities() const noexcept` — Selected entities (in selection order; the last is primary)
- `bool empty() const noexcept` — Nothing selected
- `std::size_t size() const noexcept` — Number selected
- `bool contains( entt::entity e ) const noexcept` — e is selected
- `void select( entt::entity e )` — Selects only e (entt::null clears the selection)
- `void toggle( entt::entity e )` — Removes it if present (if primary, the last remaining becomes primary), otherwise adds it as primary (Ctrl+click)
- `void add( entt::entity e )` — Adds and makes primary (only makes primary if already selected)
- `void set( std::span<const entt::entity> chosen_entities, entt::entity chosen_primary = entt::null )` — Selects chosen_entities (in order; duplicates and null excluded). chosen_primary becomes primary if included, otherwise the last
- `void clear()` — Clears the selection
- `void validate( const entt::registry& registry )` — Removes destroyed entities from the selection (call every frame before running tools)
- `std::vector<entt::entity> roots( const entt::registry& registry ) const` — Things to move, delete or duplicate: selected entities whose ancestors are not selected (in selection order)
- `u64 revision() const noexcept` — Number of selection changes (to detect changes)

### Functions, constants, type aliases and macros

- `std::vector<entt::entity> outline_targets( const entt::registry& registry, entt::entity selected )` — Entities highlighted by the selection outline (render feature ne.outline, render::selection_outline): selected and those of its descendants with meshes (selecting a prefab root or parent group lights everything inside). Empty if selected is absent
- `std::vector<entt::entity> outline_targets_of( const entt::registry& registry, const selection& selected )` — Entities to outline (outline_targets() applied to every selected entity; overlaps counted once)

<a id="ne-editor-selection_picker-h"></a>

## `ne/editor/selection_picker.h`

Selecting entities by clicking in the 3D view (editor tool).

```cpp
// game thread every frame. input has foreground UI and gizmo shares removed (focus.game_input())
picker.update( registry, components, frame.focus.game_input(), camera, frame.packet.parameters );
for( const app::render_result& r : frame.rendered )
    if( auto chosen = picker.receive( registry, r.outputs, inspector.selected() ) ) inspector.select( *chosen );
// highlight the selection (ne/editor/selection.h, render feature ne.outline)
frame.packet.parameters.set( render::selection_outline{ editor::outline_targets( registry, inspector.selected() ) } );
```

- Pressing the left button and releasing with little movement is a click (drags do not select). Nothing is selected while the right button is held (camera) either
- Meshes are hit per pixel on the GPU (render feature ne.pick; results arrive in receive() a few frames later). Location-only things without meshes (those with a component_traits::marker component: lights, cameras, sounds, ...) are candidates within icon_radius of their screen position, and whichever of them and the mesh is nearer the camera is chosen
- Prefabs: the first click selects the outermost instance root. If something in the same instance (root or part) is already selected, the clicked widget is selected. With Alt held, the clicked thing is always selected
- Ctrl+click is additive() (the editor adds to or removes from the selection)
- Clicking empty space clears the selection (returns entt::null). A new click discards an earlier click whose result has not arrived

### `ne::editor::picker_options`(struct)

```cpp
struct picker_options
```

Click selection settings

- `float click_distance = 4.0f` — Movement beyond this between press and release counts as a drag (physical pixels)
- `float icon_radius = 10.0f` — Hit radius for lights and cameras (logical pixels; multiplied by camera.scale)

### `ne::editor::selection_picker`(class)

```cpp
class selection_picker final : non_copyable
```

Selects entities clicked in the 3D view (requests GPU picking and applies results to selection)

- `explicit selection_picker( picker_options options = {} )` — Creates it with settings
- `void update( const entt::registry& registry, const scene::component_registry& components, const platform::input_state& input, const ui::world_camera& camera, render::view_parameters& parameters, entt::entity skip = entt::null )` — On click, adds a request to render::picking in parameters (frame_packet::parameters). skip is the app's camera (not a candidate)
- `std::optional<entt::entity> receive( const entt::registry& registry, const render::view_outputs& outputs, entt::entity current )` — Receives render results (render::pick_hits in render_result::outputs). If it is the result of the awaited click, returns what to select (entt::null if nothing). current is the current selection
- `bool waiting() const noexcept` — Waiting for the result of the GPU pick
- `bool additive() const noexcept` — Ctrl was held for the click last returned by receive() (add to / remove from selection)

### Functions, constants, type aliases and macros

- `entt::entity prefab_aware_selection( const entt::registry& registry, entt::entity hit, entt::entity current, bool exact = false )` — Decides what to select from the clicked hit (from prefab root to part; same rules as selection_picker)

<a id="ne-editor-text_catalog-h"></a>

## `ne/editor/text_catalog.h`

Translation of tool (launcher and editor) text. Text is looked up by key, and tables are added per language.

```cpp
text_catalog texts;
texts.add( "ja", japanese );   // a table of text_entry (keep it static; strings must outlive catalog)
texts.add( "en", english );
texts.set_language( "ja-JP" );   // the best match among table languages (most specific tag first). English if none
texts( "nav.projects" );                     // current language → English → the key itself
texts.format( "status.building", name );     // uses text as a std::format string (fills {})
```

For document (ui::document) text, ui::document_localizer( doc, texts ) remembers text elements written as "@key" in .nui and rewrites them when the language changes (the same mechanism as the game UI's ui::string_table; text_catalog is a ui::text_lookup).

### `ne::editor::text_entry`(struct)

```cpp
struct text_entry
```

One text (key and text)

- `std::string_view key` — Key
- `std::string_view text` — Text

### `ne::editor::text_catalog`(class)

```cpp
class text_catalog final : public ui::text_lookup, non_copyable
```

Text table per language (looked up by key)

- `static constexpr std::string_view fallback_language = "en"` — Language used when the table lacks a key
- `void add( std::string_view language_name, std::span<const text_entry> entries )` — Adds to the table for language (BCP 47) (later wins for the same key)
- `void set_language( std::string_view language_name )` — Language to use (BCP 47). The best match among table languages (most specific tag in language_fallbacks()). English if none. Changing it increments version()
- `const std::string& language() const noexcept` — The current language (empty if there is no table)
- `std::vector<std::string_view> languages() const` — Languages with tables (in order added)
- `std::string_view text( std::string_view key ) const noexcept` — Text for a key (looked up in the current language → English → the key itself)
- `std::string_view operator()( std::string_view key ) const noexcept` — Text in the current language (fallback_language if absent, then the key)
- `std::span<const std::string_view> keys( std::string_view tag ) const noexcept` — Keys in that language's table (in order added)
- `template <class... Args> std::string format( std::string_view key, const Args&... args ) const` — Fills arguments into text (std::format style)
- `std::optional<std::string_view> find( std::string_view key ) const override` — ui::text_lookup: current language → English → none
- `u64 version() const noexcept override` — Number of times tables or the language changed

<a id="ne-editor-user_settings-h"></a>

## `ne/editor/user_settings.h`

Per-user settings for the tools (launcher and editor). Stored in %LOCALAPPDATA%\ne\settings.txt (platform::user_data_directory()) and changed in the launcher's "Settings". The editor reads it at startup.

The file is "key = value" lines (lines starting with # and blank lines are skipped). Unreadable values are logged and use defaults; unknown keys are written back as is (so older tool versions do not erase settings added by newer ones).

```cpp
language = ja                 UI language (BCP 47). The OS language if absent or empty
ui_scale = 1.25               UI size (one of ui_scales; multiplied by DPI)
project_folder = C:/games     default location for new projects (parent of recent projects if absent or empty)
assets_view = tree            display mode of the editor's assets panel (tree / icons)
code_editor = visual_studio   IDE used by the launcher's "Open in …" (visual_studio / vscode)
project_order = recent        sort order of the launcher's project list (recent: recently used / name: by name)
preview_volume = 0.8          preview volume in the editor's sound tab (0–1)
preview_muted = false         mutes previews
```

### `ne::editor::code_editor`(enum)

```cpp
enum class code_editor : u8
```

Editor used to open code

- `visual_studio` — Visual Studio
- `vscode` — Visual Studio Code

### `ne::editor::project_order`(enum)

```cpp
enum class project_order : u8
```

Project list sort order

- `recent` — Most recently opened first
- `name` — By name

### `ne::editor::user_settings`(struct)

```cpp
struct user_settings
```

Per-user settings

- `std::string language` — Display language (if empty, the OS language)
- `float ui_scale = 1.0f` — UI scale
- `std::filesystem::path project_folder` — Folder for creating new projects (if empty, the parent of the most recent project)
- `bool assets_icons = false` — Show the assets panel as icon cells (false shows a list)
- `code_editor ide = code_editor::visual_studio` — Editor used to open code
- `project_order order = project_order::recent` — Project list sort order
- `float preview_volume = 1.0f` — Volume of asset previews (0–1)
- `bool preview_muted = false` — Mutes preview sound
- `std::vector<std::pair<std::string, std::string>> unknown` — Unknown keys and values (written back as they are)

### Functions, constants, type aliases and macros

- `inline constexpr std::array<float, 5> ui_scales = { 0.9f, 1.0f, 1.1f, 1.25f, 1.5f }` — Selectable UI scales
- `std::filesystem::path user_settings_path()` — <platform::user_data_directory()>/settings.txt (empty if there is no location)
- `user_settings load_user_settings( const std::filesystem::path& file )` — Reads the per-user settings (default settings if the file does not exist)
- `result<void> save_user_settings( const std::filesystem::path& file, const user_settings& settings )` — Writes per-user settings
- `void update_user_settings( const std::function<void( user_settings& )>& change )` — Rereads the settings file, changes it with change, and writes it (so as not to erase what the launcher or other tools wrote; logs if it cannot write)
- `std::string effective_language( const user_settings& settings, std::string_view os_language )` — UI language to use: settings.language, or os_language (platform::ui_language()) if empty
