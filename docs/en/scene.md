# scene — Scene (ECS)

The scene (EnTT's `entt::registry`), standard components, the stages of a frame, and scene files. Used on the game thread.

- **Scene**: `scene::scene` holds the registry and records world transforms and render-relevant changes (`scene_delta`) (`scene.h`). Components are kept close to POD, and processing lives in systems (`components.h`).
- **Hierarchy**: parent-child relationships and world transforms are changed with the functions in `hierarchy.h`. Components whose values the engine decides (`world_transform`, ...) are read only for users (`core/engine_component.h`).
- **Stages**: the engine decides the order of a frame's stages (game → animation → simulation → secondary_animation → late_game → audio), and functions are registered to each stage (`frame_schedule.h`).
- **Saving**: scene files (`.nscene`; JSON) save registered components (`component_registry`) and parent-child links (`scene_file.h`). Prefabs are placed while keeping their link to the source scene, with per-instance overrides (`prefab.h`).
- **Time**: the fixed-timestep clock is in `simulation.h`.
- **Debug drawing**: lines for colliders, light ranges and so on are in `debug_draw.h`.

## Headers

- [`ne/scene/camera.h`](#ne-scene-camera-h) — Cameras and camera controls (fly camera, third-person camera)
- [`ne/scene/component_changes.h`](#ne-scene-component_changes-h) — Records entities whose components changed
- [`ne/scene/component_key.h`](#ne-scene-component_key-h) — Key for creating components owned by scene
- [`ne/scene/component_registry.h`](#ne-scene-component_registry-h) — Registry of components saved in scene files
- [`ne/scene/components.h`](#ne-scene-components-h) — Standard scene components
- [`ne/scene/ddgi_mode.h`](#ne-scene-ddgi_mode-h) — How DDGI volumes are updated
- [`ne/scene/debug_draw.h`](#ne-scene-debug_draw-h) — Debug drawing (shapes drawn with lines)
- [`ne/scene/entity_set.h`](#ne-scene-entity_set-h) — Ways to use entity sets
- [`ne/scene/entity_state.h`](#ne-scene-entity_state-h) — Copying and restoring one entity's state (undo)
- [`ne/scene/frame_schedule.h`](#ne-scene-frame_schedule-h) — Per-frame stages
- [`ne/scene/hierarchy.h`](#ne-scene-hierarchy-h) — Hierarchy and world transforms
- [`ne/scene/particle_types.h`](#ne-scene-particle_types-h) — Enumerations for GPU particle settings
- [`ne/scene/prefab.h`](#ne-scene-prefab-h) — Prefab instances
- [`ne/scene/scene.h`](#ne-scene-scene-h) — The scene (entt::registry and recording of render changes)
- [`ne/scene/scene_file.h`](#ne-scene-scene_file-h) — Scene files (JSON)
- [`ne/scene/simulation.h`](#ne-scene-simulation-h) — Simulation time (fixed time step)

<a id="ne-scene-camera-h"></a>

## `ne/scene/camera.h`

Camera component, free-flying camera control (fly_camera), and a third-person camera that follows and orbits an object (third_person_camera), and a camera that looks down at a point on the ground (strategy_camera).

A camera is an entity with a transform (position and orientation; scale unused) and camera (lens). It faces -Z with +Y up. For rendering, the game thread extracts the view matrix and lens and passes them in the frame packet (not included in GPU scene deltas).

### `ne::scene::camera`(struct)

```cpp
struct camera
```

Lens. The projection is reversed-Z, infinite far (ne::math::perspective_reversed_z). Blur (depth of field) is treated as a thin lens: the focal length follows from the vertical field of view and sensor height, and blur size is proportional to the square of the focal length and inversely proportional to the F-number (wide angles barely blur). Drawn by the render feature ne.depth_of_field

- `float vertical_fov = glm::radians( 50.0f )` — Vertical field of view (radians)
- `float near_plane = 0.1f` — Distance to the near plane (meters; closer objects are not drawn)
- `float focus_distance = 10.0f` — Focus distance (meters)
- `float f_stop = 0.0f` — F-number. 0 means pinhole (everything in focus, no blur)
- `float sensor_height = 0.024f` — Sensor height (meters; 35mm format is 0.024)
- `glm::mat4 projection( float aspect ) const` — Projection matrix (aspect is width ÷ height)

### `ne::scene::camera_ray`(struct)

```cpp
struct camera_ray
```

Ray (direction has length 1)

- `glm::vec3 origin = glm::vec3( 0.0f )`
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )`

### `ne::scene::fly_camera`(struct)

```cpp
struct fly_camera
```

Free-flying camera, moved by control amounts (fly_camera_input). Key and mouse bindings live outside scene (app::fly_camera_input_from(): right drag to look, W A S D / E Q to move, Shift for speed, wheel to change speed). Orientation is kept as yaw (around the world Y axis) and pitch (around the local X axis); no roll

- `float yaw = 0.0f` — Horizontal angle (yaw, radians; 0 faces -Z)
- `float pitch = 0.0f` — Vertical angle (pitch, radians; positive looks up)
- `float move_speed = 5.0f` — Movement speed (meters / second)
- `float fast_multiplier = 4.0f` — Speed multiplier while Shift is held
- `float look_sensitivity = 0.0025f` — Rotation per unit of mouse movement (radians)
- `float wheel_step = 1.2f` — Speed multiplier per wheel notch
- `static fly_camera looking_at( const glm::vec3& eye, const glm::vec3& target )` — Faces from eye toward target
- `glm::quat rotation() const` — Current orientation (from yaw and pitch)

### `ne::scene::fly_camera_input`(struct)

```cpp
struct fly_camera_input
```

Control amounts that move a fly_camera (one frame's worth)

- `glm::vec2 look = glm::vec2( 0.0f )` — Amount to turn (right and down positive; scaled by look_sensitivity)
- `glm::vec3 move = glm::vec3( 0.0f )` — x: right, y: up (world up/down), z: back (relative to camera orientation; each -1–1; clamped to length 1)
- `float speed_steps = 0.0f` — Steps to change movement speed (1 multiplies by wheel_step)
- `bool fast = false` — Moves fast (speed is multiplied by fast_multiplier)

### `ne::scene::third_person_camera`(struct)

```cpp
struct third_person_camera
```

Third-person camera that follows and orbits an object. Attach it to a camera entity (transform + camera) and move it with update_third_person_cameras(). The look point is target's world position + target_offset. Centered on that point shifted to the shoulder side (shoulder_offset), the camera is placed distance behind in the yaw/pitch direction, facing the center. If something is in between (camera_obstruction), it moves closer, and returns smoothly when clear. Orientation is kept as yaw (around the world Y axis) and pitch (positive looks up, lowering the camera); no roll

- `entt::entity target = entt::null` — What to follow (has a transform; follows the world position even if a child)
- `glm::vec3 target_offset = glm::vec3( 0.0f, 1.5f, 0.0f )` — Offset of the look-at point from the target (world directions; independent of the target's rotation)
- `float shoulder_offset = 0.0f` — Offset of the center to the camera's right (over the shoulder; meters)
- `float distance = 4.0f` — Distance from the center to the camera (meters; changed by zoom)
- `float min_distance = 1.0f` — Minimum distance when closing in (m)
- `float max_distance = 10.0f` — Maximum distance when pulling back (m)
- `float yaw = 0.0f` — Radians. 0 faces -Z (the camera on the center's +Z side)
- `float pitch = glm::radians( -15.0f )` — Vertical angle (pitch, radians; negative looks down)
- `float min_pitch = glm::radians( -60.0f )` — Lower limit of the looking-down angle (radians)
- `float max_pitch = glm::radians( 70.0f )` — Upper limit of the looking-up angle (radians)
- `float look_sensitivity = 0.0025f` — Rotation per unit of mouse movement (radians)
- `float stick_speed = glm::radians( 180.0f )` — Rotation speed with the stick fully tilted (radians / second)
- `float zoom_step = 1.15f` — Factor by which one zoom step divides (in) or multiplies (out) the distance
- `float follow_sharpness = 0.0f` — Speed at which the look point catches up (1 / second; 0 is immediate; larger is faster)
- `float collision_radius = 0.2f` — Radius of the sphere used to check for objects in between (meters)
- `bool avoid_obstacles = true` — Moves closer if something is in between
- `glm::vec3 focus = glm::vec3( 0.0f )` — State while moving (not saved). Current look point
- `float current_distance = 0.0f` — The current distance (after moving in because of objects in between)
- `bool tracking = false` — focus and current_distance are set (set false when the followed object changes)
- `glm::quat rotation() const` — Current orientation (from yaw and pitch)

### `ne::scene::third_person_camera_input`(struct)

```cpp
struct third_person_camera_input
```

Control amounts that move a third_person_camera (one frame's worth)

- `glm::vec2 look = glm::vec2( 0.0f )` — Amount to turn with the mouse (right and down positive; scaled by look_sensitivity)
- `glm::vec2 turn = glm::vec2( 0.0f )` — Amount to turn with the stick (right and up positive; -1–1; multiplied by stick_speed × seconds)
- `float zoom = 0.0f` — Number of zoom steps (positive zooms in; rolling the wheel away is positive)

### `ne::scene::strategy_camera`(struct)

```cpp
struct strategy_camera
```

A camera that looks down at a point on the ground (the look point) from above at an angle. Attach it to a camera entity (transform + camera) and move it with update_strategy_cameras(). It pans the look point horizontally (along the screen's facing), orbits around it and zooms in and out. The look point's height smoothly follows the ground (strategy_camera_ground), and the camera stays at least clearance above the ground. Orientation is kept as yaw (around the world Y axis) and pitch (negative looks down); no roll

- `glm::vec3 focus = glm::vec3( 0.0f )` — Look point (world; y follows the ground)
- `float yaw = 0.0f` — Radians. 0 faces -Z (the camera is on the look point's +Z side)
- `float pitch = glm::radians( -50.0f )` — Up/down angle (radians; negative looks down)
- `float min_pitch = glm::radians( -88.0f )`
- `float max_pitch = glm::radians( -10.0f )`
- `float distance = 600.0f` — Distance from the look point to the camera (meters; changed by zoom)
- `float min_distance = 30.0f`
- `float max_distance = 6000.0f`
- `float zoom_step = 1.2f` — Factor by which one zoom step divides (in) or multiplies (out) the distance
- `float pan_speed = 1.0f` — Panning speed (distance × this meters per second; faster when farther)
- `float drag_scale = 1.0f` — Drag amount (dragging one screen height moves by the visible ground height × this)
- `float rotate_speed = glm::radians( 90.0f )` — Rotation speed with keys (radians per second)
- `float look_sensitivity = 0.004f` — Rotation per unit of mouse movement (radians)
- `float sharpness = 12.0f` — How fast the distance and the look point's height catch up with their targets (1 / second; 0 is immediate)
- `float clearance = 5.0f` — Keeps the camera this far above the ground (meters)
- `glm::vec2 bounds_min = glm::vec2( -1.0e9f )` — Range the look point can move in (world x, z)
- `glm::vec2 bounds_max = glm::vec2( 1.0e9f )`
- `float current_distance = 0.0f` — State while moving (not saved). The distance that is smoothly catching up
- `bool tracking = false` — current_distance and the look point's height are set (set false after repositioning)
- `glm::quat rotation() const`

### `ne::scene::strategy_camera_input`(struct)

```cpp
struct strategy_camera_input
```

Control amounts that move a strategy_camera (one frame's worth)

- `glm::vec2 pan = glm::vec2( 0.0f )` — Direction to move the look point (x: right, y: away; -1–1; multiplied by pan_speed × distance × seconds)
- `glm::vec2 drag = glm::vec2( 0.0f )` — Mouse movement that grabs and drags the ground (physical pixels; right and down positive; the ground follows the mouse)
- `glm::vec2 look = glm::vec2( 0.0f )` — Amount to turn with the mouse (right and down positive; scaled by look_sensitivity)
- `float rotate = 0.0f` — Direction to rotate with keys (positive turns right; multiplied by rotate_speed × seconds)
- `float zoom = 0.0f` — Number of zoom steps (positive zooms in)
- `float viewport_height = 0.0f` — Screen height (physical pixels; used by drag; drag has no effect when 0)

### Functions, constants, type aliases and macros

- `glm::mat4 view_matrix( const transform& t )` — World → view (inverse of the transform's position and rotation; scale ignored)
- `camera_ray screen_ray( const camera& lens, const transform& t, glm::vec2 point, glm::vec2 viewport )` — Ray through the screen point point (physical pixels; origin at top left). viewport is the screen size and t is the camera's world position and orientation (pointing at objects or the ground with the mouse; starts at the camera position)
- `bool move_fly_camera( fly_camera& fly, transform& t, const fly_camera_input& input, float delta_time )` — Moves one camera by control amounts (also usable for non-entity cameras, such as the editor's viewpoint). true if position or orientation changed
- `void update_fly_cameras( entt::registry& registry, const fly_camera_input& input, float delta_time )` — Moves cameras with fly_camera by control amounts (move_fly_camera()) and patches transform only for those that changed
- `using camera_obstruction = std::function<float( const glm::vec3& from, const glm::vec3& to, float radius, entt::entity ignore )>` — When moving a sphere of radius radius from the center (from) to the camera location (to), the fraction it can advance (0–1; 1 if nothing). Does not hit ignore (the followed object). Built from a physics sphere cast (app::physics_module::camera_obstruction()). scene does not know physics, so it is received as a function
- `bool move_third_person_camera( third_person_camera& orbit, transform& t, const glm::vec3& target_position, const third_person_camera_input& input, float delta_time, const camera_obstruction& obstruction = {} )` — Moves one camera (target_position is the world position the look point derives from). Writes the world position and orientation into t. true if changed
- `void update_third_person_cameras( entt::registry& registry, const third_person_camera_input& input, float delta_time, const camera_obstruction& obstruction = {} )` — Moves cameras with third_person_camera (move_third_person_camera()) and patches transform only for those that changed. Cameras with nothing to follow or no transform are not moved. If the camera has a parent, position and orientation are made relative to the parent
- `glm::vec3 camera_relative_move( const third_person_camera& orbit, const glm::vec2& move )` — Converts movement input (x: right, y: forward; -1–1) to a world direction using the camera's horizontal orientation (length up to 1). Multiply by character speed for physics::character_input::move_velocity
- `using strategy_camera_ground = std::function<float( glm::vec2 world_xz )>` — Ground height at world x, z (for the look point's height and keeping the camera above ground). scene does not know the shape of the ground, so the game passes a function. Flat ground at height 0 when empty
- `bool move_strategy_camera( strategy_camera& view, transform& t, const strategy_camera_input& input, float delta_time, float vertical_fov, const strategy_camera_ground& ground = {} )` — Moves one camera. Writes the world position and orientation to t. vertical_fov is the camera's vertical field of view that sets the drag amount. Returns true if it changed
- `void update_strategy_cameras( entt::registry& registry, const strategy_camera_input& input, float delta_time, const strategy_camera_ground& ground = {} )` — Moves cameras with strategy_camera (move_strategy_camera()) and patches transform only for those that changed (only cameras without a parent)

<a id="ne-scene-component_changes-h"></a>

## `ne/scene/component_changes.h`

Records entities changed by adding, removing and patching registered components (component_registry). The editor uses it to decide whether to recompute displayed values (recomputing only on change instead of comparing every frame).

```cpp
scene::component_changes changes( registry, components );
...                                  // game code, gizmos, physics write-back, etc. patch
if( changes.contains( e ) ) { ... }  // e changed (destroyed ones included)
changes.clear();
```

- Values written directly without patch are not recorded (as the engine rule says, notify with patch after writing)
- The registry must outlive this (connections are removed on destruction). Finish registration before creating this

### `ne::scene::component_changes`(class)

```cpp
class component_changes : non_copyable
```

Records entities changed by adding, removing and patching registered components

- `component_changes( entt::registry& registry, const component_registry& components )` — Connects to the registry's signals
- `bool empty() const noexcept` — No changed entities
- `bool contains( entt::entity e ) const noexcept` — e changed
- `const change_set& entities() const noexcept` — Changed entities
- `void clear() noexcept` — Clears the record

<a id="ne-scene-component_key-h"></a>

## `ne/scene/component_key.h`

Key for creating components owned by scene (hierarchy, world_transform, prefab_part, prefab_attachment, file_id). Only entry points inside the scene implementation write them (engine/src/scene/component_access.h; rules in ne/core/engine_component.h)

<a id="ne-scene-component_registry-h"></a>

## `ne/scene/component_registry.h`

List of components saved in scene files. Holds type information (reflect::type_registry) and reading and writing to the registry.

```cpp
scene::component_registry components;
scene::register_components( components );     // scene's standard components
anim::register_components( components );      // other modules register the same way (physics, audio)
components.component<my_health>( "my_health" ).field<&my_health::value>( "value" );   // a game component
components.component<my_sound_zone>( "my_sound_zone", { .marker = true } );            // shapeless ones (the editor selects them by mark)
```

Only registered components are saved. Run-time-only state (world_transform, pose, internal physics or audio state, ...) is not registered. Registration happens on the game thread at startup (app::runtime::components() has already registered scene, anim and audio).

### `ne::scene::component_traits`(struct)

```cpp
struct component_traits
```

Component traits (read by users; the saved form does not change)

- `bool marker = false` — Location-only things with no shape (mesh) (lights, cameras, sounds). Entities with it can be selected in the editor by an on-screen mark

### `ne::scene::component_info`(struct)

```cpp
struct component_info
```

Information about one registered component

- `std::string_view name` — Name written to files
- `const reflect::type_info* type = nullptr` — Type information
- `component_traits traits` — Traits (saved or not, shown in the inspector or not, ...)
- `const void* ( *find )( const entt::registry& registry, entt::entity e ) = nullptr` — The value if e has it, otherwise nullptr
- `void ( *assign )( entt::registry& registry, entt::entity e, function_ref<void( void* value )> fill ) = nullptr` — Attaches to e after fill modifies the default value (replaces if present; signals fire once after attaching)
- `void* ( *get )( entt::registry& registry, entt::entity e ) = nullptr` — Writable value (nullptr if absent). Notify with touch() after writing directly
- `void ( *touch )( entt::registry& registry, entt::entity e ) = nullptr` — Notifies that it was changed (the same signal as registry.patch(); triggers physics rebuilds, etc.)
- `void ( *remove )( entt::registry& registry, entt::entity e ) = nullptr` — Function that removes it from the entity
- `void ( *watch )( entt::registry& registry, change_set& changed, std::vector<entt::scoped_connection>& connections ) = nullptr` — Adds to connections the connections that record entities in changed on add, remove and patch signals (used by component_changes)

### `ne::scene::component_registry`(class)

```cpp
class component_registry : non_copyable
```

List of components saved in scene files

- `component_registry()` — Creates it with the standard components registered
- `reflect::type_registry& types() noexcept` — Table of type information
- `const reflect::type_registry& types() const noexcept` — Table of type information
- `template <class T> reflect::struct_builder<T> component( std::string_view name, component_traits traits = {} )` — Registers T as a struct type and adds it to the component list. Fields are listed on the return value
- `std::span<const component_info> components() const noexcept` — In registration order (also written to files in this order)
- `const component_info* find( std::string_view name ) const noexcept` — Finds a component by name (nullptr if absent)

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view material_slots = "material_slots"` — mesh_renderer::materials: shows one field per mesh material slot (cannot be extended; empty fields use the default material)
- `inline constexpr std::string_view asset_id_prefix = "asset_id:"` — guid fields: a field that selects an asset of that type (asset_entry::type) (list, drag, clear; saved as a GUID). "asset_id:<type>"
- `inline constexpr std::string_view mesh_asset_id = "asset_id:mesh"` — Kind of inspector field: a mesh asset
- `inline constexpr std::string_view color = "color"` — vec3 / vec4 colors (linear 0–1; vec4 with opacity): a color swatch (click for a color picker popup)
- `inline constexpr std::string_view hdr_color = "hdr_color"` — vec3 colors with brightness (may exceed 1; emission, etc.): a swatch and an "intensity" field (value = color × intensity; color normalized so the brightest component is 1)
- `inline constexpr std::string_view range_prefix = "range:"` — float range: a slider and a number field. "range:<min>:<max>"
- `inline constexpr std::string_view unit_range = "range:0:1"` — Kind of inspector field: a 0–1 range
- `void register_components( component_registry& components )` — scene's standard components: name, transform, mesh_renderer, morph_weights, lights (directional / point / spot / ambient), camera, fly_camera. app::runtime registers the function that loads mesh_renderer meshes (types().asset_loader())

<a id="ne-scene-components-h"></a>

## `ne/scene/components.h`

Standard scene components. Kept close to POD; processing lives in systems.

### `ne::scene::entity_name`(struct)

```cpp
struct entity_name
```

Entity name (shown in scene files and value-inspection tools; the engine does not search by name)

- `std::string value` — Name of the entity

### `ne::scene::transform`(struct)

```cpp
struct transform
```

Position, rotation, scale. Transform relative to the parent (world space if no parent; hierarchy in ne/scene/hierarchy.h). Use registry.patch<transform>() or replace() when changing it (needed for delta detection).

- `glm::vec3 position = glm::vec3( 0.0f )` — Position
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — Rotation
- `glm::vec3 scale = glm::vec3( 1.0f )` — Scale (per-axis factor)
- `glm::mat4 matrix() const` — Matrix combining translation, rotation and scale

### `ne::scene::mesh_renderer`(struct)

```cpp
struct mesh_renderer
```

Draws a mesh. materials are the materials per mesh material slot (.nmat; render::material_assets; slot order = gpu_mesh::material_slots). Empty or missing fields use the mesh's default material (material.<slot> in the model's meta file; gpu_mesh::default_materials), and if that is also absent or unreadable, the engine's default material. Holds strong references to the mesh and materials. Not drawn while any of them is loading

- `asset::asset<render::gpu_mesh> mesh` — Mesh
- `std::vector<asset::asset<render::gpu_material>> materials` — Material per material slot (mesh default if empty)
- `bool cast_shadows = true` — Casts shadows (drawn into shadow maps)
- `bool static_object = false` — Does not move (buildings, terrain, ...; used for the GBuffer flag and lightmaps)
- `bool ground = false` — Treated as ground (roads, foundations, ...; the grid and area highlights drawn over the terrain are drawn on it too; terrain::terrain_overlay)
- `float lightmap_scale = 1.0f` — Multiplier on lightmap texel density (0 disables lightmaps). Only for static_object meshes with lightmap UVs

### `ne::scene::morph_weights`(struct)

```cpp
struct morph_weights
```

Blend shape weights (in the mesh's target order; index from a name with render::gpu_mesh::find_morph_target()). Targets without values and out-of-range targets use the mesh's default weights (the default shape without this component). anim::animation_world writes clip weights (they may be overwritten afterwards). anim::extract_deformations() sends them to rendering every frame

- `std::vector<std::optional<float>> weights` — Weight per target (nullopt uses the mesh default)
- `void set( std::size_t target, float amount )` — Writes target's weight
- `void reset( std::size_t target ) noexcept` — Returns to the default weight
- `std::optional<float> weight( std::size_t target ) const noexcept` — target's weight (nullopt if not written)

### `ne::scene::directional_light`(struct)

```cpp
struct directional_light
```

Directional light (sun). Direction is the forward (-Z) of world_transform. Rendering uses the first one (app::lighting_from())

- `glm::vec3 color = glm::vec3( 1.0f )` — Color of the light (linear RGB)
- `float illuminance = 8.0f` — Illuminance (multiplied with color; lux)

### `ne::scene::point_light`(struct)

```cpp
struct point_light
```

Point light. Position from world_transform. Attenuation is inverse square with a window, reaching 0 at range

- `glm::vec3 color = glm::vec3( 1.0f )` — Color of the light (linear RGB)
- `float intensity = 10.0f` — Luminous intensity (multiplied by color; illuminance at distance d = intensity / d²)
- `float range = 10.0f` — Range of the light (meters; light reaches 0 here)
- `bool cast_shadows = false` — Casts shadows (ne.local_shadows; the number of shadowed lights is limited)

### `ne::scene::spot_light`(struct)

```cpp
struct spot_light
```

Spot light. Position and direction (-Z) from world_transform. Angles are half angles (radians). Falls to 0 from inner_angle to outer_angle

- `glm::vec3 color = glm::vec3( 1.0f )` — Color (linear)
- `float intensity = 10.0f` — Intensity (candela)
- `float range = 10.0f` — Reach (m)
- `float inner_angle = 0.35f` — Inner angle (half angle, radians; about 20 degrees; light does not weaken inside this)
- `float outer_angle = 0.5f` — Outer angle (half angle, radians; about 29 degrees; light reaches 0 here)
- `bool cast_shadows = false` — Casts shadows

### `ne::scene::ambient_light`(struct)

```cpp
struct ambient_light
```

Constant ambient (from above and below; rendering uses the first one). environment_light takes precedence if present

- `glm::vec3 sky = glm::vec3( 0.30f, 0.34f, 0.40f )` — Radiance of the ambient light from above (the sky) (linear RGB)
- `glm::vec3 ground = glm::vec3( 0.10f, 0.09f, 0.08f )` — Radiance of the ambient light from below (the ground) (linear RGB)

### `ne::scene::environment_light`(struct)

```cpp
struct environment_light
```

Ambient lighting (IBL) and background from an environment map (rendering uses the first one; ambient_light while loading). Environments are obtained with render::environment_assets::load() (.nibl; ne/render/environment.h). Orientation depends only on rotation, not on the entity's transform (it can be placed anywhere in the scene). The background can use another environment (background; if empty, environment is also drawn as background)

- `asset::asset<render::gpu_environment> environment` — Environment map
- `float intensity = 1.0f` — Multiplied into diffuse and specular (also the background if background is empty)
- `float rotation = 0.0f` — Rotation around the Y axis (radians; counterclockwise seen from above)
- `asset::asset<render::gpu_environment> background` — Environment drawn as the background (where nothing is drawn). environment if empty
- `float background_intensity = 1.0f` — Background brightness multiplier
- `float background_rotation = 0.0f` — Background rotation (radians; around the Y axis)

### `ne::scene::environment_capture`(struct)

```cpp
struct environment_capture
```

Place to capture an environment map (position from transform). The editor's "Lighting → Create environment map" draws 6 faces from here with the scene panel's pipeline (HDR before post-processing), writes .hdr and puts it in environment (if file is empty, <scene>_<entity name>.hdr next to the scene is chosen) (also into environment of an environment_light on the same entity). render/environment_capture.h

- `u32 face_size = 256` — Face edge length (16–2048; the panorama is 4× by 2×)
- `float near_plane = 0.1f` — Distance to the near plane when capturing (meters)
- `std::string file` — Captured file (relative to the source asset folder). Decided on the first capture and rewritten here afterwards
- `asset::asset<render::gpu_environment> environment` — The environment made by the capture (also put into environment_light)

### `ne::scene::lightmaps`(struct)

```cpp
struct lightmaps
```

Lightmaps (indirect lighting of static objects; one per scene; rendering uses the first). Holds bake settings and results. Static objects (mesh_renderer::static_object with lightmap UVs on the mesh) get atlas regions sized from texels_per_meter (ne/render/lightmap_atlas.h). Allocations go into each entity's lightmap_instance; bake results into data (.nlmap; obtained with render::lightmap_assets)

- `float texels_per_meter = 10.0f` — Texels per meter
- `u32 page_resolution = 1024` — Page (texture) edge length (page_size is not used because it clashes with an EnTT name)
- `asset::asset<render::gpu_lightmap> data` — Bake result
- `bool enabled = true` — Use it

### `ne::scene::lightmap_instance`(struct)

```cpp
struct lightmap_instance
```

Lightmap allocation (written by baking). Mesh lightmap UV → page UV is uv * scale_offset.xy + scale_offset.zw

- `u32 page = 0` — Page index
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — Mesh lightmap UV → page UV scale (xy) and offset (zw)

### `ne::scene::ddgi_volume`(struct)

```cpp
struct ddgi_volume
```

DDGI volume (diffuse indirect lighting; ne/render/ddgi.h). The volume is [-size/2, size/2] in the entity's local space. Probe spacing is automatic (one value chosen across all volumes to use the GPU buffer to the full). Rendering uses up to max_ddgi_volumes. probes is the index (.nddgi; obtained with render::ddgi_assets). If empty, or if the volume's placement, size or count differ from the file, it is baked on the GPU at run time (ne.ddgi). After that, only surroundings are redrawn when static objects are added, removed or moved. Large volumes load and use only the bricks (4³ probes) near the camera. mode is in ne/scene/ddgi_mode.h

- `glm::vec3 size = glm::vec3( 8.0f, 4.0f, 8.0f )` — Volume size (m; local)
- `ddgi_mode mode = ddgi_mode::baked` — Update mode
- `asset::asset<render::ddgi_data> probes` — Bake result
- `bool enabled = true` — Use it

### `ne::scene::irradiance_volume`(struct)

```cpp
struct irradiance_volume
```

Irradiance volume (diffuse indirect light; ne/render/irradiance_volume.h). In scenes where the light does not change, it works with lightmaps to light dynamic objects and objects without lightmaps. The volume is the entity's local [-size/2, size/2]. Probes start at coarse_spacing at level 0 and are refined down to fine_spacing within surface_distance of static objects. data is the baked data (.nirvol)

- `glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f )` — Volume size (meters)
- `float coarse_spacing = 8.0f` — Level-0 probe spacing (meters)
- `float fine_spacing = 1.0f` — Finest probe spacing (meters)
- `float surface_distance = 2.0f` — Refine within this distance (meters) of static objects
- `asset::asset<render::irradiance_volume_data> data` — Baked data (.nirvol)
- `bool enabled = true` — Whether to use it

### `ne::scene::particle_color_key`(struct)

```cpp
struct particle_color_key
```

Particle setting enums are in ne/scene/particle_types.h. Color (linear RGBA) at lifetime fraction time (0–1)

- `float time = 0.0f` — Lifetime fraction (0–1)
- `glm::vec4 color = glm::vec4( 1.0f )` — Color (linear; a is opacity)

### `ne::scene::particle_size_key`(struct)

```cpp
struct particle_size_key
```

Size (quad edge, m) at lifetime fraction time (0–1)

- `float time = 0.0f` — Lifetime fraction (0–1)
- `float size = 0.1f` — Size (m)

### `ne::scene::particle_emitter`(struct)

```cpp
struct particle_emitter
```

Emits GPU particles (app::particle_module; ne/render/particles.h). The emission shape's placement and orientation come from world_transform. Emitted particles move in simulation_space (world by default). Emission and simulation happen only while the scene clock advances (stopped when not playing or paused in the editor). burst emits once the first time it is seen with the clock running. Color and size are linearly interpolated between keys over the lifetime (end keys outside the range)

- `u32 max_particles = 1000` — Maximum number of particles alive at once
- `float rate = 50.0f` — Number emitted per second
- `u32 burst = 0` — Count emitted at once at the start
- `float lifetime_min = 1.0f` — Minimum lifetime (seconds)
- `float lifetime_max = 2.0f` — Maximum lifetime (seconds)
- `particle_shape shape = particle_shape::cone` — Emission shape
- `float radius = 0.1f` — Emission shape radius (m)
- `float angle = 0.44f` — Half angle of the cone shape (radians; about 25 degrees)
- `glm::vec3 box_size = glm::vec3( 1.0f )` — Size of the box shape (m)
- `float speed_min = 1.0f` — Minimum initial speed (m/s)
- `float speed_max = 2.0f` — Maximum initial speed (m/s)
- `glm::vec3 acceleration = glm::vec3( 0.0f, -0.981f, 0.0f )` — Acceleration (world, m/s²; initially 1/10 of gravity)
- `float drag = 0.0f` — Air resistance (1/s; larger slows down sooner)
- `float noise_strength = 0.0f` — Curl noise acceleration (m/s²; 0 disables)
- `float noise_frequency = 0.5f` — Noise frequency (1/m)
- `float noise_scroll = 0.3f` — Speed at which the noise flows over time
- `particle_collision collision = particle_collision::none` — How it collides (none, against the depth buffer surface, a plane; the depth is that of the first view drawn)
- `float bounce = 0.3f` — Bounce (multiplied into the speed along the surface normal)
- `float friction = 0.1f` — Fraction by which the speed along the surface is reduced on collision
- `float collision_thickness = 0.5f` — Treated as a hit up to this depth behind the surface (m)
- `particle_space simulation_space = particle_space::world` — Simulation space (world or emitter local)
- `std::vector<particle_color_key> color_over_life = { { 0.0f, glm::vec4( 1.0f ) }, { 1.0f, glm::vec4( 1.0f, 1.0f, 1.0f, 0.0f ) } }` — Color over lifetime
- `std::vector<particle_size_key> size_over_life = { { 0.0f, 0.2f }, { 1.0f, 0.05f } }` — Size over lifetime
- `float intensity = 1.0f` — Brightness factor multiplied with the color
- `float rotation_min = 0.0f` — Minimum angle of the quad when emitted (radians)
- `float rotation_max = 0.0f` — Maximum initial rotation (radians)
- `float spin_min = 0.0f` — Minimum rotation speed of the quad (radians/second)
- `float spin_max = 0.0f` — Maximum rotation speed (radians/second)
- `asset::asset<render::gpu_texture> texture` — Texture applied to the quad (a soft round dot if empty)
- `u32 flipbook_columns = 1` — Number of horizontal texture frames (no flipbook if both rows and columns are 1)
- `u32 flipbook_rows = 1` — Number of flipbook rows
- `particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life` — How flipbook frames advance
- `float flipbook_fps = 10.0f` — Flipbook frame rate (frames/second)
- `bool flipbook_random_start = false` — For fps: randomizes the starting frame per particle
- `particle_blend blend = particle_blend::additive` — Blend mode (additive or alpha)
- `float soft_distance = 0.2f` — Width of the fade near the surface behind (m; 0 means no fade)
- `bool lit = false` — Receives light (sun, shadows, DDGI probes or ambient). The color becomes the scattering fraction
- `float scattering = 0.0f` — When lit: bias of light scattering (−0.9–0.9; positive is brighter against the light)
- `float emission = 0.0f` — When lit: brightness emitted regardless of light (multiplied by color)

### Functions, constants, type aliases and macros

- `transform interpolate( const transform& a, const transform& b, float alpha )` — The transform advanced alpha (0–1) from a to b (position and scale linear, rotation slerp along the shorter path). Used to build the drawn state from the two states around a fixed timestep (scene::simulation)

<a id="ne-scene-ddgi_mode-h"></a>

## `ne/scene/ddgi_mode.h`

How a DDGI volume is updated (ddgi_mode). scene and render share the type.

### `ne::scene::ddgi_mode`(enum)

```cpp
enum class ddgi_mode : u8
```

How a DDGI volume is updated (scene::ddgi_volume::mode; rendering uses the same type as render::ddgi_mode)

- `baked` — For scenes where the sun does not move: bake and save, re-bake only when lighting or static objects change
- `dynamic` — For scenes where the sun moves: while lighting changes, keep re-capturing probes near the camera a little at a time and blending with previous values

<a id="ne-scene-debug_draw-h"></a>

## `ne/scene/debug_draw.h`

Debug drawing: draws shapes with lines (colliders, light ranges, bones, camera frustums, ...). Added per frame on the game thread.

```cpp
scene::debug_draw& debug = rt.debug_draw();
debug.line( a, b, { .color = scene::debug_color::red } );
debug.sphere( center, 0.5f, { .duration = 2.0f } );                 // keep for 2 seconds
debug.box( pose, half_extents, { .depth_test = false } );            // visible behind objects
```

Drawn by the render feature ne.debug_draw (over scene_color after tone mapping; colors are linear display values, exposure is not applied). app::run() take()s them at the end of the frame and passes them to the render thread as scene::debug_lines in view.parameters. Functions that emit shape lines: scene::draw_lights() / draw_cameras() (this header), physics::draw_colliders(), and nav's draw_nav_*() (ne/nav/debug_draw.h).

It lives in scene so modules that do not know rendering, such as anim and physics, can draw (it only collects lines; no GPU).

### `ne::scene::debug_style`(struct)

```cpp
struct debug_style
```

Line appearance (color, width, visible behind objects or not)

- `glm::vec4 color = debug_color::white` — Line color (linear RGBA; a is opacity)
- `float duration = 0.0f` — Seconds to keep the line (0 means only this frame)
- `bool depth_test = true` — Hidden behind objects (false keeps it visible behind objects)
- `float width = 2.0f` — Line width (physical pixels; edges are antialiased)

### `ne::scene::debug_vertex`(struct)

```cpp
struct debug_vertex
```

Line vertex (GPU layout; two make one line; width taken from the first vertex)

- `glm::vec3 position` — Position (world space)
- `u32 color` — Line color (RGBA8; R is the low byte)
- `float width` — Line width (physical pixels)

### `ne::scene::debug_lines`(struct)

```cpp
struct debug_lines
```

Lines drawn in one frame (a type put in view.parameters)

- `std::vector<debug_vertex> depth_tested` — Lines hidden behind objects
- `std::vector<debug_vertex> overlay` — Lines not hidden behind objects
- `bool empty() const noexcept` — No lines

### `ne::scene::debug_draw`(class)

```cpp
class debug_draw
```

Adds debug drawing lines (game thread; re-added every frame)

- `void line( const glm::vec3& a, const glm::vec3& b, const debug_style& style = {} )` — Adds a line segment
- `void arrow( const glm::vec3& from, const glm::vec3& to, const debug_style& style = {} )` — Adds an arrow (with a small arrowhead at the to end)
- `void axes( const glm::mat4& world, float length = 1.0f, const debug_style& style = {} )` — Adds the three axes of world (X red, Y green, Z blue; the style color is not used)
- `void box( const glm::mat4& world, const glm::vec3& half_extents, const debug_style& style = {} )` — Adds a box (the center is the origin of world; half_extents is the half size)
- `void sphere( const glm::vec3& center, float radius, const debug_style& style = {} )` — Adds a sphere (drawn as circles around the three axes)
- `void circle( const glm::vec3& center, const glm::vec3& normal, float radius, const debug_style& style = {} )` — Adds a circle
- `void ellipse( const glm::vec3& center, const glm::vec3& axis_x, const glm::vec3& axis_y, const debug_style& style = {} )` — The ellipse center + cos t × axis_x + sin t × axis_y (a matrix-transformed circle: axes give radius direction and length)
- `void capsule( const glm::mat4& world, float half_height, float radius, const debug_style& style = {} )` — Capsule along the local Y axis (centered at world's origin; half_height is half the height of the cylinder part)
- `void cone( const glm::mat4& world, float length, float angle, const debug_style& style = {} )` — Cone with apex at world's origin opening toward -Z (spot light). angle is the half angle
- `void frustum( const glm::mat4& world, float vertical_fov, float aspect, float near_plane, float far_plane, const debug_style& style = {} )` — Camera frustum (world is the camera transform; faces -Z)
- `void grid( const glm::vec3& center, u32 cells, float spacing, const debug_style& style = {} )` — Grid on the XZ plane (centered at center, edge cells × spacing)
- `debug_lines take( float delta_time )` — Takes the lines to draw. Frame-only lines are removed; timed ones are reduced by delta_time and kept (called by app::run())
- `void clear()` — Clears all lines (including timed ones)
- `bool enabled() const noexcept` — Draw (if disabled, additions are discarded)
- `void set_enabled( bool on ) noexcept` — Turns drawing on or off (lines added while false are discarded)

### Functions, constants, type aliases and macros

- `inline constexpr glm::vec4 white = { 1.0f, 1.0f, 1.0f, 1.0f }` — White
- `inline constexpr glm::vec4 red = { 1.0f, 0.2f, 0.2f, 1.0f }` — Red
- `inline constexpr glm::vec4 green = { 0.3f, 1.0f, 0.3f, 1.0f }` — Green
- `inline constexpr glm::vec4 blue = { 0.3f, 0.5f, 1.0f, 1.0f }` — Blue
- `inline constexpr glm::vec4 yellow = { 1.0f, 0.9f, 0.2f, 1.0f }` — Yellow
- `inline constexpr glm::vec4 cyan = { 0.2f, 0.9f, 1.0f, 1.0f }` — Cyan
- `inline constexpr glm::vec4 magenta = { 1.0f, 0.3f, 1.0f, 1.0f }` — Magenta
- `inline constexpr glm::vec4 gray = { 0.5f, 0.5f, 0.5f, 1.0f }` — Gray
- `void draw_lights( const entt::registry& registry, debug_draw& debug, const debug_style& style = { .color = debug_color::yellow } )` — Draws point light ranges (spheres) and spot light cones
- `void draw_cameras( const entt::registry& registry, debug_draw& debug, float aspect, float far_plane = 10.0f, entt::entity skip = entt::null, const debug_style& style = { .color = debug_color::cyan } )` — Frustums of entities with camera (from near to far; aspect ratio aspect). skip is a camera not to draw (the one currently viewing, etc.)

<a id="ne-scene-entity_set-h"></a>

## `ne/scene/entity_set.h`

Two uses of entity sets (entt::sparse_set):

- change_set: records "changed things" from signals, applied together later and then clear()ed (scene, physics, audio, anim, editor). One entry each. An entity destroyed and recreated with the same index (old generation remaining) is replaced by the new one. Cleanup of the old one happens in the destroy signal (on_destroy). Destroying and reloading a scene (stopping play in the editor) causes this within the same frame
- add_unique(): things tracked until destroyed (moving physics bodies, hierarchy, ...). remove() is called in the destroy signal, so no old generations remain

### `ne::scene::change_set`(class)

```cpp
class change_set
```

Set of changed entities (each entity once)

- `void add( entt::entity e )` — Adds (does nothing if present)
- `void remove( entt::entity e )` — Removes
- `bool contains( entt::entity e ) const` — Contains e
- `void clear()` — Clears
- `bool empty() const noexcept` — Empty
- `std::size_t size() const noexcept` — Number of entities
- `auto begin() const noexcept` — The first element
- `auto end() const noexcept` — End

### Functions, constants, type aliases and macros

- `inline void add_unique( entt::sparse_set& set, entt::entity e )` — Adds if absent

<a id="ne-scene-entity_state-h"></a>

## `ne/scene/entity_state.h`

Copies and restores the saved contents of one entity (registered component values and prefab). Used by the editor's undo.

```cpp
scene::entity_state_codec codec( registry );                  // table of values that refer to entities (built in O(scene size))
const scene::entity_state before = codec.capture( registry, components, e );
...                                                            // change values
codec.restore( before, registry, components, e );              // restore (removes components not present)
```

- Values are the same JSON as scene files (one line). Values referring to entities are written as the entity values themselves and, on restore, refer to existing entities (destroyed and recreated ones cannot be referred to)
- A prefab instance root holds a prefab_instance with part differences recomputed (parts are created on recreation). Hierarchy is not held

### `ne::scene::entity_state`(struct)

```cpp
struct entity_state
```

Saved contents of one entity (per-component JSON strings and prefab)

- `std::vector<std::pair<std::string, std::string>> components` — Component names and values (each value is one line of JSON), in registration order
- `std::optional<prefab_instance> prefab` — Prefab instance root (in a form whose parts are not created yet)
- `const std::string* find( std::string_view component ) const noexcept` — Component contents (nullptr if absent)

### `ne::scene::entity_state_codec`(class)

```cpp
class entity_state_codec
```

Copies and restores entity contents (used for undo)

- `explicit entity_state_codec( const entt::registry& registry )` — Creates it with a registry
- `entity_state capture( const entt::registry& registry, const component_registry& components, entt::entity e ) const` — Copies entity contents
- `result<void> restore( const entity_state& state, entt::registry& registry, const component_registry& components, entt::entity e ) const` — Restore: registered components absent from state are removed. For prefabs, attaches prefab_instance if not yet a root (parts are created by the next build_prefab_instances()), removes it if state is not a root. Unreadable values are errors (left as restored up to that point)
- `bool copy_field( entt::registry& registry, const component_registry& components, std::string_view component, std::optional<std::size_t> field, entt::entity from, entt::entity to ) const` — Copies the top-level field field (index of a struct field; the whole value if none) of component's value from from to to and notifies (touch). When several are selected and edited in the editor, applies only the edited field to the others. false if either lacks it
- `void redirect( entt::entity from, entt::entity to )` — On restore, make values that refer to from refer to to (duplication: remap values that refer among copies to the copies)

<a id="ne-scene-frame_schedule-h"></a>

## `ne/scene/frame_schedule.h`

Stages of one frame (game thread). The engine decides the order, and functions (systems) are registered to each stage.

```cpp
Stage           What it does                                               Main registrations
game            Input and game logic; decides what to pass to the world    (app::application::update() first)
animation       Produces transforms and blend shape weights                anim::register_systems()
simulation      Steps at a fixed rate and writes results back to transform physics::register_systems()
secondary_animation  Swings spring bones to match physically moved bodies and aligns joint attachments to joints   anim::register_systems()
late_game       Uses world results (camera follow, sounds on contact)      (app::application::late_update() first)
audio           Applies sources and listeners to voices                    audio::register_systems()
```

After the last stage, app::run() extracts the scene delta (scene::extract_changes(), ...). Within a stage, functions are called in registration order. Keep what registered functions reference (world, ...) alive until clear(). app::run() calls clear() before destroying the application.

### `ne::scene::frame_stage`(enum)

```cpp
enum class frame_stage : u8
```

Frame stage

- `game` — Input and game logic
- `animation` — Produces poses and blend shape weights
- `simulation` — Steps physics at a fixed rate
- `secondary_animation` — Moves spring bones and joint attachments after physics
- `late_game` — Uses stage results (camera follow, ...)
- `audio` — Applies sources and listeners to voices

### `ne::scene::frame_info`(struct)

```cpp
struct frame_info
```

What is passed to registered functions

- `u64 number = 0` — Frame number (from 0)
- `float time = 0.0f` — Time since startup (seconds)
- `float delta_time = 0.0f` — Time since the previous frame (seconds)
- `simulation_frame simulation` — Fixed steps to advance this frame (result of scene::simulation::advance())

### `ne::scene::frame_schedule`(class)

```cpp
class frame_schedule final : non_copyable
```

Table of functions registered per stage

- `using system = std::function<void( const frame_info& )>` — Function registered to a stage
- `frame_schedule() = default` — Creates an empty owner
- `void add( frame_stage stage, system fn )` — Registers a function to stage (called in registration order)
- `void run( frame_stage stage, const frame_info& frame ) const` — Calls the functions of stage in order
- `void clear() noexcept` — Removes all functions
- `std::size_t size( frame_stage stage ) const noexcept` — Number of functions registered to stage

### Functions, constants, type aliases and macros

- `inline constexpr std::size_t frame_stage_count = 6` — Number of stages

<a id="ne-scene-hierarchy-h"></a>

## `ne/scene/hierarchy.h`

Entity parent-child relationships and world-space transforms.

scene::transform is the transform relative to the parent (local; world if no parent). scene::world_transform is the world-space matrix, recomputed only for changed entities by scene::scene::extract_changes() (or update_world_transforms()).

Hierarchy is represented by scene::hierarchy and attached or detached only through the functions below. hierarchy and world_transform are engine-owned components that users only read (the types do not allow writes; see below). Detaching children when a parent is destroyed is connected to the registry by set_parent() (works correctly even without scene::scene).

Which to use when reading:

```cpp
world_transform     : reading many entities every frame, like rendering (values as of the previous extract_changes())
world_matrix() etc. : values computed from current locals are needed for a few entities (cameras, audio, physics)
```

### `ne::scene::hierarchy`(class)

```cpp
class hierarchy final : pinned_component
```

Parent-child links (children in a doubly linked sibling list). Written by set_parent() / detach() / destroy_recursive(). Once attached it is not removed (a root if there is neither parent nor child; not deciding removal on every hierarchy operation keeps operations immediate)

- `explicit hierarchy( detail::engine_component_key ) noexcept` — Only created inside the engine (uses the key type)
- `entt::entity parent() const noexcept` — Parent (entt::null if none)
- `entt::entity first_child() const noexcept` — First child
- `entt::entity next() const noexcept` — Next sibling
- `entt::entity previous() const noexcept` — Previous sibling

### `ne::scene::world_transform`(class)

```cpp
class world_transform final : pinned_component
```

World-space matrix (parent matrix × local matrix). Written by scene::update_world_transforms()

- `world_transform( detail::engine_component_key, const glm::mat4& world ) noexcept` — Only created inside the engine (uses the key type)
- `const glm::mat4& matrix() const noexcept` — World-space matrix
- `glm::vec3 position() const noexcept` — World-space position
- `glm::vec3 forward() const noexcept` — Forward direction (world-space -Z; the direction the camera looks, the direction a directional light travels)
- `transform decompose() const noexcept` — Splits into world-space position, rotation and scale

### Functions, constants, type aliases and macros

- `transform decompose( const glm::mat4& matrix ) noexcept` — Splits a matrix into position, rotation and scale (shear discarded; axes with negative scale are not handled)
- `bool set_parent( entt::registry& registry, entt::entity child, entt::entity parent, bool keep_world = true, entt::entity before = entt::null )` — Makes parent the parent of child (entt::null makes it a root). The child is inserted before before in the parent's children (or the root list) (last if entt::null). If the parent is unchanged, only the order changes when before is given; otherwise nothing happens (order kept). With keep_world, the local is adjusted so the world transform does not change (otherwise the current local becomes the transform relative to the new parent). false (does nothing) if child has no transform, parent is child itself or a descendant (cycle), or before is not a child of parent
- `void detach( entt::registry& registry, entt::entity child, bool keep_world = true )` — Detaches from the parent (keep_world keeps the world transform)
- `entt::entity parent_of( const entt::registry& registry, entt::entity entity ) noexcept` — Parent (entt::null if none)
- `std::vector<entt::entity> roots( const entt::registry& registry )` — Returns the roots in order (O(entity count × log))
- `double root_order( const entt::registry& registry, entt::entity entity ) noexcept` — Key of the root order (smaller is earlier; ties broken by smaller index)
- `u32 sibling_index( const entt::registry& registry, entt::entity entity )` — Position among siblings (or among roots) (0 is first; for roots, builds scene::roots(), so O(entities × log))
- `entt::entity child_at( const entt::registry& registry, entt::entity parent, u32 index )` — The index-th child of parent (roots if parent is entt::null; entt::null if absent)
- `bool move_to_index( entt::registry& registry, entt::entity entity, u32 index )` — Moves entity to position index in its current list (or the root list) (last if too large). false if no transform
- `void append_roots( entt::registry& registry, std::span<const entt::entity> entities )` — Inserts the roots of entities (those with no parent and a transform) at the end of the root list in this order (loading)
- `entt::entity find_by_name( const entt::registry& registry, std::string_view name )` — The entity whose name (entity_name) is name. If several, the first created; entt::null if none. Games use it to find what they need in a scene edited in the editor (scans the whole scene, so call once at startup, not every frame)
- `template <class F> void for_each_child( const entt::registry& registry, entt::entity entity, F&& fn )` — Passes children to fn( entt::entity ) in order (do not change the hierarchy inside fn)
- `void destroy_recursive( entt::registry& registry, entt::entity entity )` — Destroys entity and all its descendants
- `glm::mat4 world_matrix( const entt::registry& registry, entt::entity entity )` — World matrix and transform computed from current locals (walks parents; no cache)
- `transform world_pose( const entt::registry& registry, entt::entity entity )` — World-space transform (computed by walking parents)
- `glm::mat4 parent_world_matrix( const entt::registry& registry, entt::entity entity )` — Parent's world matrix (identity if no parent)

<a id="ne-scene-particle_types-h"></a>

## `ne/scene/particle_types.h`

GPU particle setting enums (fields of scene::particle_emitter; rendering uses the same types in render::particle_settings)

### `ne::scene::particle_shape`(enum)

```cpp
enum class particle_shape : u8
```

Particle emission shape

- `point` — Emits in all directions from the origin
- `sphere` — Emits outward from inside a sphere of radius radius
- `cone` — From a disc of radius radius (XZ), within half angle angle around +Y
- `box` — Emits toward +Y from inside a box of size box_size

### `ne::scene::particle_blend`(enum)

```cpp
enum class particle_blend : u8
```

Particle blend mode

- `additive` — Additive (flames, sparks and so on)
- `alpha` — Alpha blended (smoke, ...; drawn back to front per view)

### `ne::scene::particle_flipbook_mode`(enum)

```cpp
enum class particle_flipbook_mode : u8
```

How flipbook frames (texture split into a grid) advance

- `over_life` — Goes through all frames once over the lifetime
- `fps` — Loops at flipbook_fps frames per second

### `ne::scene::particle_collision`(enum)

```cpp
enum class particle_collision : u8
```

When a particle hits a depth buffer surface

- `none` — No collision
- `bounce` — Bounces (uses bounce and friction)
- `kill` — Dies

### `ne::scene::particle_space`(enum)

```cpp
enum class particle_space : u8
```

Particle simulation space

- `world` — Moves in world space (does not follow the emitter after being emitted)
- `local` — Follows the emitter (position and velocity in emitter space; scaling also applies)

### Functions, constants, type aliases and macros

- `inline constexpr u32 max_particle_curve_keys = 4` — Maximum number of color and size keys used (from the start, in time order)

<a id="ne-scene-prefab-h"></a>

## `ne/scene/prefab.h`

Prefab instances: placed while keeping the link to the prefab (a scene file), holding per-instance differences (overrides).

```cpp
const entt::entity enemy = scene::place_prefab( registry, prefab );   // root entity (transform decides where it goes)
scene::build_prefab_instances( registry, components );                  // every frame (called by app::run())
```

- Creates the prefab's entities (parts; with prefab_part) as children of the root entity (with prefab_instance). It waits for the prefab to load, so parts appear in build_prefab_instances() after loading
- Parts are identified by "the sequence of part ids from the root" (prefab_path). Ids are those in the prefab file. Parts of a prefab nested in a prefab are [ outer part id, inner part id ] (the inner prefab's root is also one of the outer prefab's parts)
- When saving (save_scene), parts are not written; only "which prefab" and the differences from the prefab are written on the root: "prefab": { "source": "<GUID>", "overrides": [

```cpp
      { "part": 1, "component": "transform", "field": "position", "value": [ 3, 0, 8 ] },   // field value
      { "part": [ 4, 2 ], "component": "point_light", "field": "range", "value": 9 },      // part of a nested prefab
      { "part": 2, "component": "point_light", "value": { ... } },                         // added component
      { "part": 2, "component": "mesh_renderer", "remove": true },                         // removed component
      { "part": 3, "remove": "entity" } ] }                                                // removed part (child parts too)
Differences are computed at save time by comparing each part's current values with the prefab's, field by field (edits are not recorded; prefab values are obtained by building the prefab, including nesting, in a separate registry).
When reading, parts are built from the prefab's current content and the differences applied. Editing the prefab changes fields that are not overridden
the next time it is read
```

- Nesting: outer differences that target parts of an inner prefab are appended after the inner prefab root's differences and applied (they apply after the inner prefab's own differences, so outer overrides win)
- Entities added under a part (not parts themselves) are saved as ordinary entities with their parent written as "instance root and part": { "id": 7, "parent": 3, "parent_part": [ 1 ], "components": { ... } }   // 3 is the instance root's id. Right after loading and during recreation, they hold prefab_attachment and wait for the part, then become its children once it exists
- Parts are distinguished by their id in the prefab file (scene_file remembers loaded ids in file_id and uses them when saving, so they do not change when re-saved)
- Not handled: reparenting parts (not part of differences), and entity fields that refer between entities outside the prefab and parts (saved as null; references between parts of the same instance are kept)

### `ne::scene::prefab_change`(enum)

```cpp
enum class prefab_change : u8
```

Override kind (value, added, removed)

- `set_field` — A field value was changed
- `add_component` — Added a component the prefab does not have
- `remove_component` — Removed a prefab component
- `remove_part` — Removed a part (child parts are removed too)

### `ne::scene::prefab_override`(struct)

```cpp
struct prefab_override
```

One override of a prefab instance

- `prefab_path part` — Which part
- `std::string component` — Component name (component_registry). Empty for remove_part
- `std::string field` — Field name for set_field
- `prefab_change change = prefab_change::set_field` — Override kind
- `std::string value` — JSON (one line). The field value for set_field, the component value for add_component

### `ne::scene::prefab_instance`(struct)

```cpp
struct prefab_instance
```

Component: prefab instance root

- `scene_asset source` — Prefab (a scene file)
- `std::vector<prefab_override> overrides` — Differences applied when creating parts (unused after creation; recomputed when saving)
- `bool built = false` — Created the parts (true even if the prefab could not be loaded)

### `ne::scene::prefab_part`(class)

```cpp
class prefab_part final : pinned_component
```

Component (engine-owned; read only): a part created from a prefab. Attached by build_prefab_instances() and others. Removing it makes the entity no longer a part (when saved, this counts as removing the part and adding an ordinary entity)

- `prefab_part( detail::engine_component_key, entt::entity entity, u64 part_id ) noexcept` — Only created inside the engine (uses the key type)
- `entt::entity instance() const noexcept` — Root that created this part (the inner prefab's root if nested)
- `u64 id() const noexcept` — ID of this part within the prefab file

### `ne::scene::prefab_attachment`(class)

```cpp
class prefab_attachment final : pinned_component
```

Component (engine-owned; read only): the parent an entity added under a part waits for until the part exists (right after loading and during recreation). Removing it stops waiting and leaves it as a root

- `prefab_attachment( detail::engine_component_key, entt::entity entity, prefab_path part_path )` — Only created inside the engine (uses the key type)
- `entt::entity instance() const noexcept` — The outermost root (the instance whose overrides are saved)
- `const prefab_path& part() const noexcept` — Location of the awaited part

### `ne::scene::prefab_location`(struct)

```cpp
struct prefab_location
```

Part location: the outermost root (a non-part instance, where differences are saved) and the path from there

- `entt::entity instance = entt::null` — Outermost root
- `prefab_path part` — Path from root to part

### `ne::scene::prefab_baseline_cache`(class)

```cpp
class prefab_baseline_cache : non_copyable
```

Reuses comparison bases (parts built from the prefab alone without differences) among instances of the same prefab. Owned by the caller (save_scene holds it only for one save). It holds prefab assets, so prefabs reloaded while it is held are not used

- `prefab_baseline_cache()` — Creates an empty owner
- `const detail::prefab_copy* baseline( const scene_asset& source, const component_registry& components )` — Comparison base for source (built the first time; nullptr if not loaded yet). Used by prefab_overrides(). components must stay the same while it is held

### Functions, constants, type aliases and macros

- `using prefab_path = std::vector<u64>` — Part ids traced from the root (outer first for parts of nested prefabs)
- `entt::entity place_prefab( entt::registry& registry, const scene_asset& prefab, entt::entity parent = entt::null )` — Creates a root entity that places prefab (with transform and prefab_instance; can be a child of parent)
- `std::size_t build_prefab_instances( entt::registry& registry, const component_registry& components )` — Creates parts of loaded prefabs, applies differences, and connects entities waiting for parts. Nested prefabs are also built in the same call if loaded. Returns the number of roots built. For prefabs that failed to load, warns once and creates no parts (differences are kept)
- `std::vector<prefab_override> prefab_overrides( const entt::registry& registry, const component_registry& components, entt::entity instance, prefab_baseline_cache* cache = nullptr )` — Differences between the parts' current values and the prefab's (the held differences if parts are not created). With cache, comparison bases are reused
- `std::optional<prefab_location> locate_prefab_part( const entt::registry& registry, entt::entity part )` — Part location (none if not a part)
- `entt::entity find_prefab_part( const entt::registry& registry, entt::entity instance, std::span<const u64> part )` — Part reached from instance through part (null if absent)
- `void rebuild_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )` — Recreates parts (keeps current differences, destroys parts, and the next build_prefab_instances() builds them from the prefab's current content). Entities added under parts are kept and reattached to the recreated parts. instance is the outermost root
- `void revert_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )` — Discards all overrides and recreates (entities added under parts are kept)
- `bool revert_prefab_override( entt::registry& registry, const component_registry& components, entt::entity part, std::string_view component, std::string_view field = {} )` — Reverts one override of a part to the prefab value. If field is empty, the whole component (added ones removed, removed ones reattached). true if reverted
- `bool unpack_prefab_instance( entt::registry& registry, entt::entity instance )` — Breaks the link to the prefab and turns parts into ordinary entities (inner prefabs stay instances of their prefabs). instance is the outermost root whose parts have been built. true on success

<a id="ne-scene-scene-h"></a>

## `ne/scene/scene.h`

Scene (scene::scene): holds an entt::registry and records world transforms and render-relevant changes (scene_delta).

### `ne::scene::render_instance_update`(struct)

```cpp
struct render_instance_update
```

Render-relevant changes (deltas sent to the GPU scene)

- `entt::entity entity = entt::null` — Entity
- `glm::mat4 world = glm::mat4( 1.0f )` — World-space matrix
- `asset::asset<render::gpu_mesh> mesh` — Mesh
- `std::vector<asset::asset<render::gpu_material>> materials` — Per-submesh replacement (mesh_renderer::materials)
- `bool cast_shadows = true` — Casts shadows
- `bool static_object = false` — Static object (included in lightmap and DDGI bakes)
- `std::optional<lightmap_instance> lightmap` — Lightmap allocation (for those with scene::lightmap_instance)

### `ne::scene::skin_update`(struct)

```cpp
struct skin_update
```

This frame's skin matrices of a skinned instance ([ first, first + count ) of skin_matrices)

- `entt::entity entity = entt::null` — Entity
- `u32 first = 0` — First index in skin_matrices
- `u32 count = 0` — Number of matrices

### `ne::scene::morph_update`(struct)

```cpp
struct morph_update
```

This frame's weights of an instance with blend shapes ([ first, first + count ) of morph_weights)

- `entt::entity entity = entt::null` — Entity
- `u32 first = 0` — First index in morph_weights
- `u32 count = 0` — Number of weights

### `ne::scene::scene_delta`(struct)

```cpp
struct scene_delta
```

Render-relevant changes of one frame (deltas sent to the GPU scene)

- `std::vector<render_instance_update> updated` — Added or changed (entities with both world_transform and mesh_renderer)
- `std::vector<entt::entity> removed` — Entities that are no longer drawable or have been destroyed
- `std::vector<skin_update> skins` — Skins (a per-frame snapshot, not a delta; added by anim::extract_deformations()). Instances not listed are drawn in the bind pose even if their mesh is skinned
- `std::vector<glm::mat4> skin_matrices` — Skin matrices (ranges referenced by skin_update)
- `std::vector<morph_update> morphs` — Blend shape weights (snapshot; added by anim::extract_deformations(); values as in scene::morph_weights)
- `std::vector<std::optional<float>> morph_weights` — Blend shape weights (ranges referenced by morph_update)
- `bool empty() const noexcept` — No changes

### `ne::scene::scene`(class)

```cpp
class scene final : non_copyable
```

Scene. Holds one entt::registry and records world transforms and changes to render-relevant components.

Records transform changes and reparenting, and update_world_transforms() recomputes world_transform for changed entities and their descendants. Records changes to world_transform / mesh_renderer / lightmap_instance (world_transform only for those with mesh_renderer), and extract_changes() extracts them as the frame delta (so only deltas are sent to the GPU). Destroying an entity that has children makes the children roots (world transforms kept; use destroy_recursive() to destroy children too).

Inside signals, only recording (record_*) and cleanup before destruction (release_*) happen.

| Change                                 | Recorded as            | Applied by                    |
| --- | --- | --- |
| transform added / patched              | moved                  | update_world_transforms()     |
| world_transform / mesh_renderer change | render delta           | extracted by extract_changes()|
| mesh_renderer / transform removed      | no longer drawable     | extracted by extract_changes()|

The registry stays open (game components and systems write to it directly). However, components whose values the engine decides (hierarchy, world_transform, prefab_part, prefab_attachment, file_id, anim::pose) are read only, and their types do not allow user writes (ne/core/engine_component.h). Change hierarchy with set_parent() / detach() / destroy_recursive(); world_transform is written by update_world_transforms()

- `scene()` — Creates an empty scene
- `entt::registry& registry() noexcept` — Registry of entities and components
- `const entt::registry& registry() const noexcept` — Registry of entities and components
- `u32 update_world_transforms()` — Recomputes world_transform for entities whose transform changed since the last call and their descendants (returns the count). If an ancestor also changed, it is computed together from the ancestor. Does nothing if there are no changes
- `scene_delta extract_changes()` — Recomputes world_transform, then extracts the delta since the last call and clears the record
- `bool has_changes() const noexcept` — Whether there is a render delta to extract with extract_changes() (used to decide "draw only when needed"). world_transform changes are considered only up to what update_world_transforms() computed (false if only non-drawn things such as cameras moved)

<a id="ne-scene-scene_file-h"></a>

## `ne/scene/scene_file.h`

Scene files (JSON). Saves and reloads registered components (scene::component_registry) and parent-child links.

```cpp
const std::string text = scene::save_scene( registry, components );
auto loaded = scene::load_scene( text, registry, components );   // created as new entities
```

Prefabs: can be instantiated any number of times from the same file. cook turns the file into an asset (type "scene"; source file .nscene)

```cpp
scene::scene_assets scenes( rt.assets(), rt.jobs() );            // asset::file_assets<scene_document>
const scene::scene_asset crate = scenes.load( id );               // loaded on a worker; ready after scenes.update()
auto made = scene::instantiate( crate, registry, components, parent );   // creates with the file's roots as children of parent
```

Format:

```cpp
{
  "format": "ne.scene",
  "version": 1,
  "entities": [
    { "id": 0, "components": { "name": { "value": "Floor" }, "transform": { "position": [ 0, 0, 0 ], ... } } },
    { "id": 1, "parent": 0, "components": { ... } }
  ]
}
```

How values are written: bool / numbers / strings as is; vec2–4 as [ x, y, z, w ]; quat as [ x, y, z, w ]; guid and asset as 32-digit hex strings (empty asset is null); enums by enumerator name; optional as null or its content; std::vector as an array; variant as { "alternative type name": content }; entities as their id in the file (null if not pointing anywhere).

What is saved: entities with at least one registered component, and prefab instance roots (scene/prefab.h; parts are not written, differences go in "prefab"). Children of saved parents are written after the parent in child order. When reading:

```cpp
- ids are file-local numbers (remapped to new entities). Fields referring to entities are remapped too.
  Loaded ids are remembered in file_id and written with the same id when saving (if the same id appears twice, the later one gets a new number)
- Unwritten fields keep their defaults. Unknown components and fields are warned about and skipped (readable even with slightly different file versions)
- Mismatched value types, missing ids and broken JSON are errors (partially created entities are destroyed). JSON comments and trailing commas are allowed
- Hierarchy is connected last (child transforms stay relative to the parent)
- JSON shape, ids and parents (missing ids, cycles) are checked by scene_document::parse(); component contents by instantiate()
```

### `ne::scene::file_id`(class)

```cpp
class file_id final : pinned_component
```

Component (engine-owned; read only): the id in the scene file (attached by scene_file when reading and written with the same id when saving, so part ids do not change when a prefab is reloaded and saved). Removing it assigns an unused number at the next save

- `file_id( detail::engine_component_key, u64 raw ) noexcept` — Only created inside the engine (uses the key type)
- `u64 value() const noexcept` — Id in the file

### `ne::scene::loaded_scene`(struct)

```cpp
struct loaded_scene
```

Result of instantiating a scene file into the current scene (root entities, ...)

- `std::vector<entt::entity> entities` — Created entities (file order)
- `std::vector<std::string> warnings` — Skipped items (unknown components and fields, assets without a loader)

### `ne::scene::scene_document`(class)

```cpp
class scene_document
```

A loaded scene file. Its shape is checked; contents (component values) are read by instantiate(). It does not change after loading, so instantiate() may be called from any thread (registry on its owner thread)

- `static constexpr std::string_view asset_type = "scene"` — Asset type name
- `static constexpr std::string_view label = "シーン"` — Type name shown in logs
- `static result<scene_document> parse( std::string_view text )` — Reads JSON and checks its shape
- `static result<scene_document> load( std::vector<std::byte> file, const guid& id )` — Loads a cooked file (used by asset::file_assets)
- `std::size_t entity_count() const noexcept` — Number of entities
- `u64 file_id( std::size_t index ) const noexcept` — File id of the index-th entity

#### `parsed`(struct)

```cpp
struct parsed
```

The loaded contents (defined only inside scene_file_load.cpp)

### Functions, constants, type aliases and macros

- `std::string save_scene( const entt::registry& registry, const component_registry& components, std::vector<entt::entity>* saved = nullptr )` — If saved is given, written entities are put in file order (the same order as loaded_scene::entities of load_scene(); prefab parts are not written)
- `std::string save_entities( const entt::registry& registry, const component_registry& components, std::span<const entt::entity> roots )` — Writes roots with their children in scene file form (editor copy). ids are renumbered from 0. Values referring within roots read back as is; values referring outside become empty. Prefab instances write their link and differences, not parts (things added under parts are written). Parts in roots are written as ordinary entities (with the parts under them). Roots' parents are not written
- `using scene_asset = asset::asset<scene_document>` — Scene file asset reference
- `using scene_assets = asset::file_assets<scene_document>` — Scene file asset storage
- `result<loaded_scene> instantiate( const scene_document& document, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — Creates the entities of document anew. With parent, entities without a parent in the file become children of parent
- `result<loaded_scene> instantiate( const scene_asset& prefab, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — Creates new entities from a prefab (a loaded scene file). An error if the prefab is still loading or failed to load
- `result<loaded_scene> load_scene( std::string_view text, entt::registry& registry, const component_registry& components, entt::entity parent = entt::null )` — Runs parse() and instantiate() in succession

<a id="ne-scene-simulation-h"></a>

## `ne/scene/simulation.h`

Simulation time (fixed timestep).

Physics and game logic advance in fixed-length steps (60 Hz by default), and rendering interpolates between the states of the two surrounding steps (simulation results are the same at any frame rate, and motion stays smooth).

```cpp
const scene::simulation_frame frame = simulation.advance( real_delta );
for( u32 i = 0; i < frame.steps; ++i ) { ... advance frame.step seconds ... }
... draw by interpolating the previous and current step states with frame.alpha ...
```

One per scene (each scene can pause). Used only by the game thread. Time is held as double (float lacks precision over long runs).

### `ne::scene::simulation_desc`(struct)

```cpp
struct simulation_desc
```

Simulation time settings (fixed step length, maximum steps per frame)

- `double step = 1.0 / 60.0` — Length of a fixed step (seconds; initially 60 Hz)
- `u32 max_steps_per_frame = 8` — Maximum steps per frame (prevents lag from growing without bound under load; the excess is discarded)

### `ne::scene::simulation_frame`(struct)

```cpp
struct simulation_frame
```

Result of advance()

- `u32 steps = 0` — Number of fixed steps to advance this frame (may be 0)
- `double step = 0.0` — Fixed step length (seconds)
- `float alpha = 0.0f` — Interpolation factor [0, 1]: how far from the previous step state toward the current step state to draw

### `ne::scene::simulation`(class)

```cpp
class simulation final
```

Simulation time (fixed timestep)

- `explicit simulation( const simulation_desc& desc = {} )` — Creates it with settings
- `simulation_frame advance( double real_delta )` — Advances real time by real_delta seconds and returns the steps to advance this frame and the interpolation factor. The caller must execute the returned steps (step_count() and time() include them)
- `void skip( const simulation_frame& frame ) noexcept` — The steps returned by the last advance() were not executed (the app stopped the stages): undoes that advance() (restores counted steps, accumulated time and interpolation factor). Right after advance(); frame is its return value
- `void set_paused( bool on ) noexcept` — Pause. While paused, real time does not accumulate and the interpolation factor stays (the image freezes)
- `bool paused() const noexcept` — Paused
- `void request_single_step() noexcept` — While paused, advances exactly one step in the next advance() (frame stepping). Does nothing while running
- `void set_time_scale( double scale ) noexcept` — Time scale (1 is real time; 0.5 is slow motion). 0 or more
- `double time_scale() const noexcept` — Time scale multiplier
- `double step() const noexcept` — Fixed step length (seconds)
- `u64 step_count() const noexcept` — Number of steps advanced so far
- `double time() const noexcept` — Time the last step finished (seconds) = step_count() * step()
- `double render_time() const noexcept` — Time to draw (seconds): interpolated between the previous and last step by the interpolation factor (up to one step behind the last step)
