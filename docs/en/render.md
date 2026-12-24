# render — Rendering (render graph, render features, GPU scene)

Rendering. Draws one view with a GPU scene that receives scene deltas and a render pipeline of render features (`render_feature`). Used on the render thread.

**Flow (one frame)**

1. The game thread puts the scene delta (`scene_delta`) and the camera into the frame packet (done by `app::run()`).
2. The render thread applies the delta to `gpu_scene` (the instance buffers on the GPU).
3. `renderer` calls `build()` on the pipeline's features in order to assemble the render graph, then `compile()` and `execute()`.
4. Features exchange resources only through blackboard slots (`slots.h`).

**Main types**

| Type | Role |
| --- | --- |
| `render_feature` | The unit of rendering functionality (GBuffer, lighting, SSAO, tone mapping, ...). Built-in and user features are built with the same interface |
| `render_pipeline` / `render_pipeline_desc` | Which features to use, in which phase, in what order, with what settings. Definitions can be saved as text (`.nrp`) |
| `feature_registry` | Feature type name → factory. Register only the features you use (`builtin_features.h`) |
| `render_graph` | From declarations of passes and resources, automatically removes unneeded passes, allocates temporary resources and inserts barriers |
| `renderer` | Draws one view. Holds the view history (previous frame's camera, ...) |
| `gpu_scene` / `indirect_renderer` | The GPU scene and GPU-driven rendering (frustum culling and ExecuteIndirect) |
| `mesh_assets` / `texture_assets` / `material_assets` | Loading assets sent to the GPU |

To add a feature, derive from `render_feature` and write `build()`, register it with `feature_registry::add()`, and add one line to the pipeline definition. An example of using the render graph is in [`render_graph.h`](#ne-render-render_graph-h).

## Headers

- [`ne/render/atmosphere.h`](#ne-render-atmosphere-h) — Sky and atmosphere (ne.atmosphere) settings
- [`ne/render/blackboard.h`](#ne-render-blackboard-h) — Blackboard for passing resources between render features
- [`ne/render/builtin_features.h`](#ne-render-builtin_features-h) — Built-in render feature types
- [`ne/render/ddgi.h`](#ne-render-ddgi-h) — DDGI (probe-based indirect light updated at run time)
- [`ne/render/ddgi_planner.h`](#ne-render-ddgi_planner-h) — Planning DDGI placement and baking
- [`ne/render/depth_of_field.h`](#ne-render-depth_of_field-h) — Depth of field (camera lens and blur size)
- [`ne/render/environment.h`](#ne-render-environment-h) — Environment lighting (IBL)
- [`ne/render/environment_bake.h`](#ne-render-environment_bake-h) — Builds environment lighting on the CPU
- [`ne/render/environment_capture.h`](#ne-render-environment_capture-h) — Environment map capture
- [`ne/render/gpu_mesh.h`](#ne-render-gpu_mesh-h) — Meshes uploaded to the GPU
- [`ne/render/gpu_scene.h`](#ne-render-gpu_scene-h) — The persistent GPU scene (writes only changes to the GPU)
- [`ne/render/gpu_texture.h`](#ne-render-gpu_texture-h) — Textures uploaded to the GPU and their loading
- [`ne/render/indirect_renderer.h`](#ne-render-indirect_renderer-h) — GPU-driven drawing (culling and ExecuteIndirect)
- [`ne/render/irradiance_volume.h`](#ne-render-irradiance_volume-h) — Irradiance volume (baked indirect light for dynamic objects)
- [`ne/render/lightmap_atlas.h`](#ne-render-lightmap_atlas-h) — Lightmap atlas
- [`ne/render/lightmaps.h`](#ne-render-lightmaps-h) — Lightmaps (indirect light for static objects)
- [`ne/render/local_lights.h`](#ne-render-local_lights-h) — Point lights and spot lights
- [`ne/render/local_shadows.h`](#ne-render-local_shadows-h) — Planning shadows for point and spot lights
- [`ne/render/material_assets.h`](#ne-render-material_assets-h) — Material assets (.nmat)
- [`ne/render/material_preview.h`](#ne-render-material_preview-h) — Input for the material preview view
- [`ne/render/mesh_assets.h`](#ne-render-mesh_assets-h) — Mesh asset loading
- [`ne/render/mesh_preview.h`](#ne-render-mesh_preview-h) — Input for the mesh preview view
- [`ne/render/outline.h`](#ne-render-outline-h) — Outlines for selected objects
- [`ne/render/parameter.h`](#ne-render-parameter-h) — Render feature parameters
- [`ne/render/particles.h`](#ne-render-particles-h) — GPU particles
- [`ne/render/picking.h`](#ne-render-picking-h) — Finds what is drawn at a screen point on the GPU
- [`ne/render/render_feature.h`](#ne-render-render_feature-h) — Render feature interface
- [`ne/render/render_graph.h`](#ne-render-render_graph-h) — Render graph
- [`ne/render/render_pipeline.h`](#ne-render-render_pipeline-h) — Render pipeline definitions and instances
- [`ne/render/render_target.h`](#ne-render-render_target-h) — Render targets (swap chain or texture)
- [`ne/render/renderer.h`](#ne-render-renderer-h) — Draws one view with a render pipeline
- [`ne/render/scene_raytracing.h`](#ne-render-scene_raytracing-h) — Ray tracing acceleration structures for the scene
- [`ne/render/shadow_cascades.h`](#ne-render-shadow_cascades-h) — Cascaded shadow map calculations
- [`ne/render/shared_resources.h`](#ne-render-shared_resources-h) — Resources shared between render features
- [`ne/render/slots.h`](#ne-render-slots-h) — Built-in blackboard slots
- [`ne/render/view_constants.h`](#ne-render-view_constants-h) — Per-view common constants

<a id="ne-render-atmosphere-h"></a>

## `ne/render/atmosphere.h`

Values of ne.atmosphere (after_lighting), the feature that draws sky and atmosphere (Hillaire 2020). Formulas and table layouts are in ne/interop/atmosphere.h.

Atmosphere values (atmosphere_settings) are parameters of ne.atmosphere (in the render pipeline definition / render_pipeline::set_parameter()). In prepare_view(), ne.atmosphere builds atmosphere_lighting from those values and the view's directional light (the sun) and puts it in the view (apply_atmosphere()). If the enabled parameter is false it does nothing. ne.atmosphere draws the sky and the sun disc where nothing is drawn (it does not use the background drawn by ne.lighting) and applies aerial perspective to drawn objects. Transmittance and multiple scattering tables are rebuilt only when the atmosphere changes; the sky view and aerial perspective only when the camera height or the sun zenith angle changes (neither depends on the camera direction). With the sky_lighting parameter, when the scene has no ambient environment (environment_light::environment), the sky seen from the ground becomes the ambient lighting (environment_lighting::lighting) (a scene environment takes precedence). The same formulas are integrated on the CPU (atmosphere_tables, atmosphere_sky_panorama()) and turned into a cube map and SH (ne/render/environment_bake.h).

### `ne::render::atmosphere_settings`(struct)

```cpp
struct atmosphere_settings
```

Atmosphere values (Earth by default), in km and 1/km

- `float ground_height = 0.0f` — World height of the ground (planet surface) (m)
- `float planet_radius = 6360.0f` — Planet radius (km)
- `float atmosphere_height = 100.0f` — Atmosphere thickness (km)
- `glm::vec3 rayleigh_scattering = glm::vec3( 0.005802f, 0.013558f, 0.033100f )` — Rayleigh scattering coefficient (1/km; scattering by air molecules, which makes the sky blue)
- `float rayleigh_scale_height = 8.0f` — Rayleigh scattering scale height (km)
- `glm::vec3 mie_scattering = glm::vec3( 0.003996f )` — Mie scattering coefficient (1/km; scattering by aerosols, which produces haze at the horizon and brightness around the sun)
- `glm::vec3 mie_absorption = glm::vec3( 0.000444f )` — Mie absorption coefficient (1/km)
- `float mie_scale_height = 1.2f` — Mie scattering scale height (km)
- `float mie_anisotropy = 0.8f` — Forward bias of Mie scattering (0 is isotropic; closer to 1 scatters more in the direction light travels)
- `glm::vec3 ozone_absorption = glm::vec3( 0.000650f, 0.001881f, 0.000085f )` — Absorption coefficient at the center of the ozone layer (1/km; produces evening sky colors)
- `float ozone_center = 25.0f` — Height of the ozone layer center (km)
- `float ozone_width = 30.0f` — Thickness of the ozone layer (km; a triangular distribution densest at the center)
- `glm::vec3 ground_albedo = glm::vec3( 0.3f )` — Ground albedo (contributes to multiple scattering)
- `float multiple_scattering = 1.0f` — Multiplier for multiple scattering (1 is the physically correct value)
- `float sun_angular_radius = 0.004669f` — Sun disc radius (radians; 0.2675 degrees; 0 means not drawn)
- `bool tint_sun = true` — Makes sunlight the part that reaches through the atmosphere (red and dark in the evening)

### `ne::render::atmosphere_lighting`(struct)

```cpp
struct atmosphere_lighting
```

Light in the atmosphere (sun illuminance and sky ambient; derived from CPU tables)

- `shader::atmosphere::parameters parameters{}` — Atmosphere values (in shader layout; units are km and 1/km)
- `float ground_height = 0.0f` — World height of the ground (planet surface) (m)
- `glm::vec3 sun_direction = glm::vec3( 0.0f, 1.0f, 0.0f )` — Direction to the sun (unit; opposite of the directional light's travel direction)
- `glm::vec3 sun_illuminance = glm::vec3( 0.0f )` — Sun illuminance outside the atmosphere (linear RGB)
- `float sun_angular_radius = 0.0f` — Sun disc radius (radians; 0 means not drawn)

### `ne::render::atmosphere_tables`(class)

```cpp
class atmosphere_tables
```

CPU transmittance and multiple scattering tables (same size, layout and formulas as the GPU tables). Takes tens of ms to build

- `explicit atmosphere_tables( const shader::atmosphere::parameters& values )` — Builds the tables from atmosphere values
- `const shader::atmosphere::parameters& parameters() const noexcept` — Atmosphere values the tables were built from
- `glm::vec3 transmittance( float r, float mu ) const noexcept` — Transmittance from height r to the top of the atmosphere in direction cos μ
- `glm::vec3 multiple_scattering( float r, float sun_zenith_cos ) const noexcept` — Amount of scattering after the second bounce (multiple scattering) from height r and the cosine of the sun's zenith angle

### Functions, constants, type aliases and macros

- `shader::atmosphere::parameters to_gpu( const atmosphere_settings& settings ) noexcept` — Converts atmosphere values to the shader layout
- `void apply_atmosphere( const atmosphere_settings& settings, render_view& view )` — Puts the atmosphere into a view: the sun is the view's directional light (its illuminance treated as the value outside the atmosphere). With tint_sun, the directional light is reduced by the transmittance at the camera
- `glm::vec3 atmosphere_position( const atmosphere_lighting& lighting, const glm::vec3& world_position ) noexcept` — World position (m) → atmosphere coordinates (km; origin at the planet center; axes same as world)
- `glm::vec3 atmosphere_sun_transmittance( const shader::atmosphere::parameters& parameters, const glm::vec3& position, const glm::vec3& sun ) noexcept` — Fraction of light from outside the atmosphere reaching position (atmosphere coordinates) from the sun (sun; unit) (0 in the planet's shadow). Integrated directly on the CPU
- `environment_panorama atmosphere_sky_panorama( const atmosphere_tables& tables, const atmosphere_lighting& lighting, u32 width, u32 height )` — Panorama of sky radiance seen from the ground (atmosphere.ground_height) (layout from ne/render/environment_bake.h). Multiplied by sun illuminance (outside the atmosphere). The sun disc is not included (the directional light handles it). Below the horizon is light reflected by the ground

<a id="ne-render-blackboard-h"></a>

## `ne/render/blackboard.h`

Blackboard: named, typed slots through which render_features pass resources to each other.

The "name, format and meaning" of a slot are a public specification (ne/render/slots.h). When replacing a built-in feature, writing a resource with the same specification to the same slot keeps the features before and after it working.

- set():  writes. An error if the format differs from the specification (which feature is known from the graph scope)
- get():  reads. An error if a required slot was not written. For a texture in an optional slot, it creates a 1x1 texture filled with the default value

```cpp
Creates and returns a texture (so readers do not break even if the writing feature is removed from the configuration)
```

- find(): returns the value if written, otherwise an invalid handle (no default is created; optional slots where a default makes no sense

```cpp
(shadows, exposure, ...) are read with this, and if absent the feature draws without them)
```

Call get() outside the setup of add_pass() (it may add a pass for the default value).

CPU value slots (rg_value_slot<T>): pass values that later features use on the CPU (shadow cascade matrices and so on) instead of GPU resources. The writing feature creates and copies the value, and it stays valid until the end of the frame (reset()). If absent, find() returns nullptr.

### `ne::render::rg_slot`(class template)

```cpp
template <class Handle> struct rg_slot
```

A blackboard slot (name and type; accepted formats)

- `std::string_view name` — Slot name
- `std::array<rhi::format, 2> formats = {}` — Accepted formats (the second is optional). If the first is unknown, anything is accepted
- `bool optional = false` — Optional (get() does not fail)
- `std::array<float, 4> default_value = { 0.0f, 0.0f, 0.0f, 0.0f }` — Value of the texture created when an optional slot's texture was not written
- `bool accepts( rhi::format format ) const noexcept` — Accepts the format

### `ne::render::rg_value_slot`(class template)

```cpp
template <class T> struct rg_value_slot
```

CPU value slot (name and type; the header that defines the slot decides what the value means)

- `std::string_view name`

### `ne::render::rg_blackboard`(class)

```cpp
class rg_blackboard final : non_copyable
```

Blackboard: named, typed slots through which render features pass resources

- `explicit rg_blackboard( render_graph& graph )` — Creates it with a render graph
- `void reset()` — Clears at the start of the frame
- `void set( const rg_slot<rg_texture>& slot, rg_texture texture )` — Writes a texture
- `void set( const rg_slot<rg_buffer>& slot, rg_buffer buffer )` — Writes a buffer
- `void set( const rg_slot<rg_acceleration_structure>& slot, rg_acceleration_structure structure )` — Writes an acceleration structure
- `rg_texture get( const rg_slot<rg_texture>& slot )` — Reads a texture (error if absent)
- `rg_buffer get( const rg_slot<rg_buffer>& slot )` — Reads a buffer (an invalid handle if an optional slot was not written)
- `rg_acceleration_structure get( const rg_slot<rg_acceleration_structure>& slot )` — Reads an acceleration structure (an invalid handle if an optional slot was not written)
- `rg_texture find( const rg_slot<rg_texture>& slot ) const noexcept` — Finds a texture (invalid if absent)
- `rg_buffer find( const rg_slot<rg_buffer>& slot ) const noexcept` — Finds a buffer (invalid if absent)
- `rg_acceleration_structure find( const rg_slot<rg_acceleration_structure>& slot ) const noexcept` — Finds an acceleration structure (invalid if absent)
- `template <class T> void set( const rg_value_slot<T>& slot, T value )` — Write and read CPU values (a value with the same name is replaced; with the same name but a different type, find() returns nullptr)
- `template <class T> const T* find( const rg_value_slot<T>& slot ) const noexcept`
- `template <class Handle> bool contains( const rg_slot<Handle>& slot ) const noexcept` — The slot has a value

#### `entry`(struct)

```cpp
struct entry
```

Which feature wrote which slot (for debug display). The strings live in the graph's frame arena and stay valid until the graph's next reset()

- `std::string_view name` — Slot name
- `std::string_view writer` — ID of the feature that wrote it
- `rg_texture texture` — Texture
- `rg_buffer buffer` — Buffers
- `rg_acceleration_structure acceleration_structure` — Acceleration structure

- `const std::vector<entry>& entries() const noexcept` — Written slots

<a id="ne-render-builtin_features-h"></a>

## `ne/render/builtin_features.h`

Built-in render feature types. Register only the features you use:

```cpp
registry.add( ne::render::builtin::lighting );   // "ne.lighting"
```

Types live in each feature's implementation file, so code for features you do not register does not end up in the executable. app::register_standard_features() registers the features of the standard definition (app::standard_pipeline); app::register_builtin_features() registers all built-ins (including UI). UI (ne.ui) is ui::feature (ne/ui/render_feature.h).

### Functions, constants, type aliases and macros

- `extern const feature_type scene_upload` — prepare ne.scene_upload: GPU scene upload and deformation
- `extern const feature_type scene_raytracing` — ne.scene_raytracing: BLAS / TLAS for static objects (DXR 1.1)
- `extern const feature_type gbuffer` — opaque / after_opaque / lighting ne.gbuffer: draws opaque objects into the GBuffer (indirect light from lightmaps is also added here)
- `extern const feature_type background` — ne.background: only scene_color with the background color (UI tools that draw no scene)
- `extern const feature_type directional_shadows` — ne.directional_shadows: cascaded shadow maps for the directional light
- `extern const feature_type gtao` — ne.gtao: screen-space ambient occlusion (GTAO)
- `extern const feature_type light_clusters` — ne.light_clusters: assigns point lights and spotlights to frustum clusters
- `extern const feature_type local_shadows` — ne.local_shadows: shadows of point lights and spotlights (atlas)
- `extern const feature_type ddgi` — ne.ddgi: baking and placement of DDGI (diffuse indirect light; render/ddgi.h)
- `extern const feature_type lightmaps` — ne.lightmaps: lightmap baking (render/lightmaps.h)
- `extern const feature_type irradiance_volume` — ne.irradiance_volume: puts irradiance volumes on the GPU (render/irradiance_volume.h)
- `extern const feature_type reflections` — ne.reflections: ray traced specular reflections (DXR 1.1)
- `extern const feature_type lighting` — ne.lighting: computes lighting from the GBuffer (directional light, point lights, ambient light, DDGI probes)
- `extern const feature_type forward` — ne.forward: draws and lights in one pass (no GBuffer; directional light and ambient only)
- `extern const feature_type environment_background` — after_lighting / post_process ne.environment_background: environment cube map where nothing is drawn
- `extern const feature_type atmosphere` — ne.atmosphere: sky and atmosphere (Hillaire 2020; render/atmosphere.h)
- `extern const feature_type environment_capture` — ne.environment_capture: readback for environment map capture (render/environment_capture.h)
- `extern const feature_type taa` — ne.taa: temporal anti-aliasing (jitter and accumulation of previous frames)
- `extern const feature_type particles` — transparent ne.particles: GPU particles (render/particles.h)
- `extern const feature_type depth_of_field` — ne.depth_of_field: depth of field (blur; render/depth_of_field.h)
- `extern const feature_type motion_blur` — ne.motion_blur: motion blur
- `extern const feature_type bloom` — ne.bloom: bloom (glow around bright areas)
- `extern const feature_type exposure` — ne.exposure: computes exposure (automatic or manual)
- `extern const feature_type tonemap` — output / compose ne.tonemap: tone mapping (turns HDR scene_color into display values)
- `extern const feature_type debug_draw` — ne.debug_draw: lines from scene::debug_draw (between ne.tonemap and ne.output)
- `extern const feature_type outline` — ne.outline: selection outline
- `extern const feature_type output` — ne.output: converts scene_color to the format of the output (final_output) and writes it
- `extern const feature_type compose` — ne.compose: with HDR10, composites the scene and UI and writes final_output
- `extern const feature_type pick` — Editor tools ne.pick: what is visible at a screen point
- `extern const feature_type material_preview` — ne.material_preview: material preview sphere (render/material_preview.h)
- `extern const feature_type mesh_preview` — ne.mesh_preview: mesh preview (render/mesh_preview.h)
- `extern const feature_type debug_ambient_occlusion` — Debug views ne.debug.ambient_occlusion: shows ambient occlusion in gray
- `extern const feature_type debug_motion_vectors` — ne.debug.motion_vectors: shows the magnitude of screen-space motion (motion vectors) as color
- `extern const feature_type debug_light_clusters` — ne.debug.light_clusters: overlays the number of lights in each pixel's cluster as color
- `extern const feature_type debug_ddgi` — ne.debug.ddgi: shows DDGI probes as spheres
- `extern const feature_type debug_circle_of_confusion` — ne.debug.circle_of_confusion: shows the blur size as color
- `extern const feature_type debug_raytrace` — ne.debug.raytrace: casts rays from the camera into the scene TLAS and shows the surfaces hit
- `extern const feature_type debug_reflections` — ne.debug.reflections: shows intermediate data of ne.reflections
- `void register_builtin_features( feature_registry& registry )` — Registers all built-in features (including the editor tools ne.pick and ne.outline; the UI's ne.ui is added separately with ui::feature; every feature ends up in the executable). Applications use app::register_builtin_features() (which also adds ne.ui)

<a id="ne-render-ddgi-h"></a>

## `ne/render/ddgi.h`

DDGI (diffuse indirect lighting; DDGI). Probes laid out evenly in a volume (scene::ddgi_volume) store irradiance ÷ π and the distance to surrounding surfaces in small octahedral maps (layout in ne/interop/ddgi.h). ne.lighting blends the 8 nearest per pixel with trilinear × back-face down-weighting × visibility from the distance map (Chebyshev), so light from behind walls does not leak; outside and at the edges of volumes it fades smoothly back to ambient.

- Spacing is automatic: one spacing for all volumes that uses the GPU buffer (max_probes) to the full (ddgi_spacing(); counted per volume by the bricks that can fall within stream_distance of the camera; never finer than min_spacing). Adding, moving or resizing a volume changes the spacing and re-bakes everything.
- Probes are split into 4³ bricks, and only bricks within stream_distance of the camera are placed on the GPU (nearest first; far ones that do not fit in the buffer slots are not placed; once away, removed at stream_distance × unload_ratio). File bricks (.nddgibrick) are loaded when placed and sent over several frames after loading. Unloaded bricks use the index's coarse substitute (the brick's average irradiance) and transition to the probes over fade_time once loaded. Removed bricks keep their values in their slots on standby (taken oldest first when slots run out) and are reused without resending when they come back. Bricks whose values differ from the file are read back on removal and kept on the CPU (up to cache_bytes) as initial values when placed again (value priority: standby slot → CPU → file → bake). The coarse substitute is also rebuilt from read-back values.
- Initial values come from the file if the index (.nddgi; ddgi_data) volume has the same shape; otherwise (not baked yet) they are baked on the GPU (bounces times; from the second on, lit by the previous result).
- Static object changes are checked only for entities in gpu_scene::changes() (markers are remembered per entity), and only bricks near a change are re-compared (static objects are looked up in a world grid; one change costs about the number of surrounding bricks). Changes that cannot be detected automatically are reported as areas with ddgi_invalidations (applications put them in frame_packet::parameters).
- At run time, re-baking happens when static objects (instance_flag_static) are added, removed or moved (probes near the object, within influence_distance) and when the sun or ambient lighting changes (all placed bricks, bounces times). max_updates per frame, from bricks nearest the camera. Nothing is baked while the environment map is loading (compared after loading).
- If a volume's mode is dynamic, lighting changes do not trigger re-baking; instead, while the lighting changes and for a while after (until less than 5% of the old value remains), baked probes are re-captured nearest first and blended with the old value (1 − hysteresis of the new value; remaining bakes come first). Static object changes re-bake their surroundings in both modes (replacing). Static objects are identified by bounding sphere (1 mm units) and a content hash (placement, rotation, mesh, material, textures, shadow casting). The file records the static objects at bake time, and "objects in the file but absent now" are not treated as removed until the scene's static objects are complete (no re-baking while the scene loads). After that, they are treated as removed (the origin of a move or change) and their surroundings re-baked.
- Baking (ne.ddgi): looks at static objects in all directions around a probe (emission + sun × shadow + diffuse × current probes/ambient) and builds irradiance and distance maps. Directions where nothing is seen use the environment map (or the hemisphere ambient if none). Two methods (ddgi_bake_settings): rays (DXR 1.1, when scene_tlas_complete exists; sun shadows via shadow rays) and raster (draws the 6 cube faces; sun shadows via a bake-only shadow map: an orthographic projection enclosing the placed bricks expanded by shadow_margin, drawing only static objects, redrawn only when the sun direction, static objects or range change). Neither depends on the main camera. For the initial bake and when static objects change, probes are first moved relocation_passes times out of walls and floors and away from surfaces (relocation; offset up to 0.45 × the shorter cell edge). Probes that still see many back faces are treated as "inside" and not used.
- Volume sizes are clamped to an absolute value of at least 0.01 per axis. Volumes with a broken placement matrix (determinant nearly 0 or not finite) are not used.
- Finding volumes from a pixel is one lookup in a world grid (up to 32 cells per axis, up to 4 volumes per cell). Up to max_ddgi_volumes volumes.

Usage: place scene::ddgi_volume in the scene and put ne.ddgi in the pipeline's after_opaque before ne.lighting (it has its own sun shadows, so it need not come after ne.directional_shadows). Bake results can be read back with ddgi_readback in view.parameters (ddgi_snapshots in view_outputs a few frames later; ne_editor's editor::save_ddgi() writes them to .nddgi; unplaced bricks keep the previous file's values). Which bricks go where and which probes to bake when is in ne/render/ddgi_planner.h (used by ne.ddgi).

### `ne::render::ddgi_data`(struct)

```cpp
struct ddgi_data
```

Volume index (converted .nddgi; read with asset::file_assets; CPU only)

- `guid id` — Asset GUID
- `asset::ddgi_format::volume_info info = {}` — Volume information
- `std::vector<asset::ddgi_format::brick_entry> bricks` — List of bricks that have values (in ascending index order)
- `glm::uvec3 counts() const noexcept` — Number of probes (xyz)
- `glm::vec3 size() const noexcept` — Volume size (m)
- `glm::mat4 world() const noexcept` — World matrix
- `const asset::ddgi_format::brick_entry* find( u32 brick ) const noexcept` — Finds a brick (nullptr if absent)
- `static constexpr std::string_view asset_type = "ddgi"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "DDGI"`
- `static result<ddgi_data> load( std::vector<std::byte> file, const guid& asset_id )` — Validates and reads a converted file

### `ne::render::ddgi_brick`(struct)

```cpp
struct ddgi_brick
```

One brick (.nddgibrick)

- `guid id` — Asset GUID
- `u32 index = 0` — Brick index
- `std::vector<std::byte> probes` — Probe values of the brick (brick_bytes bytes; same layout as the GPU buffer)
- `std::vector<asset::ddgi_format::static_signature> statics` — Static objects that affect this brick
- `std::optional<asset::ddgi_format::lighting_info> lighting` — Sun and environment at bake time
- `static constexpr std::string_view asset_type = "ddgi_brick"` — Asset type name
- `static constexpr std::string_view label = "DDGI のブリック"`
- `static result<ddgi_brick> load( std::vector<std::byte> file, const guid& asset_id )` — Validates and reads a converted file

### `ne::render::ddgi_volume`(struct)

```cpp
struct ddgi_volume
```

One volume (app::ddgi_volumes_from() builds it from scene::ddgi_volume)

- `u64 key = 0` — Value identifying the volume (entity). The same volume has the same value across frames
- `glm::mat4 world = glm::mat4( 1.0f )` — Volume local ([-size/2, size/2]) → world
- `glm::vec3 size = glm::vec3( 1.0f )` — Size (m)
- `ddgi_mode mode = ddgi_mode::baked` — How the volume is updated (baked / dynamic; changing it restarts baking from the beginning)
- `ddgi_asset probes` — Index (bake if empty or failed; the volume is not used while loading)

### `ne::render::ddgi_volumes`(struct)

```cpp
struct ddgi_volumes
```

Type put in view.parameters

- `std::vector<ddgi_volume> volumes` — Volumes (up to max_ddgi_volumes from the start are used)
- `ddgi_brick_assets* bricks = nullptr` — Loads bricks (if absent, file bricks are also baked on the GPU)

### `ne::render::ddgi_readback`(struct)

```cpp
struct ddgi_readback
```

Request to read back baked values (put in view.parameters; none if request is 0)

- `u64 request = 0` — Request number

### `ne::render::ddgi_region`(struct)

```cpp
struct ddgi_region
```

Reports changes that cannot be detected automatically (material values at run time, ...): re-bakes probes near the area (influence_distance) (put in view.parameters; placed bricks near the area, unplaced bricks whole later when placed from the file)

- `glm::vec3 center = glm::vec3( 0.0f )` — Center
- `float radius = 0.0f` — Radius (m)

### `ne::render::ddgi_invalidations`(struct)

```cpp
struct ddgi_invalidations
```

Notification of DDGI areas to redraw (put in view.parameters)

- `std::vector<ddgi_region> regions` — Range to rebake

### `ne::render::ddgi_bake`(struct)

```cpp
struct ddgi_bake
```

Request to bake a whole volume and read it back (put in view.parameters; starts in the frame a new request is put; none if 0). Places and bakes every brick regardless of the camera and returns finished bricks in ddgi_bake_results. If the volume fits in bake_slot_ratio (3/4) of the slots, everything is placed at once (same quality as live); otherwise it is split into groups: the first pass bakes up to the first bounce and reads back (rebuilding the coarse substitute), and the second pass bakes the remaining bounces from those values (unplaced neighbor bricks are lit by the coarse substitute)

- `u64 request = 0` — Request number
- `u64 key = 0` — Identifier of the volume to bake (ddgi_volume::key)

### `ne::render::ddgi_brick_values`(struct)

```cpp
struct ddgi_brick_values
```

Values of one brick (same layout as the GPU), the static objects seen, and the lighting used for baking

- `u32 index = 0` — Brick index
- `std::vector<std::byte> probes` — Probe values of the brick (brick_bytes bytes)
- `std::vector<asset::ddgi_format::static_signature> statics` — Static objects seen
- `std::optional<asset::ddgi_format::lighting_info> lighting` — Lighting used for baking

### `ne::render::ddgi_volume_values`(struct)

```cpp
struct ddgi_volume_values
```

Shape and brick values of one volume (ne_editor's editor::save_ddgi() writes them to .nddgi)

- `asset::ddgi_format::volume_info info = {}` — Shape of the volume (counts, size, world, spacing)
- `std::vector<ddgi_brick_values> bricks` — Brick values (in ascending index order)

### `ne::render::ddgi_snapshot`(struct)

```cpp
struct ddgi_snapshot
```

Result of ddgi_readback: bricks of one volume placed on the GPU that have finished baking

- `u64 request = 0` — Request number
- `u64 key = 0` — Volume identifier
- `std::optional<ddgi_volume_values> values` — Volume values (none if baking of the placed bricks has not finished yet)

### `ne::render::ddgi_snapshots`(struct)

```cpp
struct ddgi_snapshots
```

Type output in view_outputs (per request, one per volume in use)

- `std::vector<ddgi_snapshot> snapshots` — Result per volume

### `ne::render::ddgi_bake_result`(struct)

```cpp
struct ddgi_bake_result
```

Result of a full bake (ddgi_bake): bricks finished this frame and progress

- `u64 request = 0` — Request number
- `u64 key = 0` — Volume identifier
- `ddgi_volume_values values` — Volume values (bricks holds only the bricks finished this frame)
- `u32 total = 0` — Number of bricks in the volume
- `u32 done = 0` — Number of finished bricks (running total)
- `bool finished = false` — The final result (all bricks are done)
- `bool failed = false` — Failed (the volume disappeared or its shape changed)

### `ne::render::ddgi_bake_results`(struct)

```cpp
struct ddgi_bake_results
```

Type output in view_outputs

- `std::vector<ddgi_bake_result> results` — Results

### `ne::render::ddgi_lighting`(struct)

```cpp
struct ddgi_lighting
```

Lighting used for baking (sun and ambient). If it changes, placed bricks are re-baked

- `glm::vec3 sun_direction = glm::vec3( 0.0f, -1.0f, 0.0f )` — Direction the sunlight travels
- `glm::vec3 sun_illuminance = glm::vec3( 0.0f )` — Sun illuminance (RGB)
- `glm::vec3 sky_ambient = glm::vec3( 0.0f )` — Sky ambient (RGB)
- `glm::vec3 ground_ambient = glm::vec3( 0.0f )` — Ground ambient (RGB)
- `guid environment` — GUID of the environment map (empty if none)
- `float environment_intensity = 1.0f` — Environment map intensity
- `float environment_rotation = 0.0f` — Environment map rotation (radians)
- `static constexpr float direction_cos = 0.99996f` — Lower bound of the cosine at which sun directions count as the same (about 0.5 degrees)
- `static constexpr float relative_tolerance = 0.01f` — Difference at which brightness, color and intensity count as the same (as a fraction of the larger value; 0.01 is 1%)
- `static constexpr float rotation_tolerance = 0.01f` — Difference at which environment map rotations count as the same (radians)
- `bool matches( const ddgi_lighting& other ) const noexcept` — Not different enough to re-bake
- `asset::ddgi_format::lighting_info to_info() const noexcept` — Converts to the file form
- `static ddgi_lighting from( const asset::ddgi_format::lighting_info& info ) noexcept` — Creates from the file form

### `ne::render::ddgi_ray_tracing`(enum)

```cpp
enum class ddgi_ray_tracing : u8
```

Whether to use ray tracing (DXR 1.1) for baking

- `automatic` — Rays in frames with slot scene_tlas_complete (ne.scene_raytracing); raster (drawing 6 faces) otherwise
- `off` — Always bake with rasterization (drawing six faces)

### `ne::render::ddgi_raster_settings`(struct)

```cpp
struct ddgi_raster_settings
```

Raster baking (draws the 6 cube faces)

- `u32 max_updates = 8` — Probes baked per frame
- `u32 face_size = 32` — Resolution of one cube face (pixels; rounded to a multiple of 16)
- `u32 shadow_resolution = 2048` — Edge length of the shadow map used only for baking (texels)
- `float shadow_margin = 16.0f` — How far the shadow map extends beyond the bricks (meters; probes also see surfaces outside the volume)

### `ne::render::ddgi_ray_settings`(struct)

```cpp
struct ddgi_ray_settings
```

Ray baking (DXR 1.1)

- `ddgi_ray_tracing mode = ddgi_ray_tracing::automatic` — Whether to bake with rays (auto, always, never)
- `u32 max_updates = 32` — Probes baked per frame (rays are cheaper than drawing 6 faces)
- `u32 rays_per_block = 1` — Rays per cell (6 cube faces × 16²) (1 gives 1536 rays per probe)

### `ne::render::ddgi_bake_settings`(struct)

```cpp
struct ddgi_bake_settings
```

How to bake (used by ne.ddgi; the planner reads only ddgi_settings)

- `ddgi_raster_settings raster` — Rasterized bake settings
- `ddgi_ray_settings ray` — Ray bake settings

### `ne::render::ddgi_settings`(struct)

```cpp
struct ddgi_settings
```

DDGI planning settings (slot count, bakes per frame, ...)

- `u32 max_probes = 16384` — Number of probes the GPU buffer can hold (rounded to slots of 64; 1088 bytes each)
- `float min_spacing = 0.5f` — Lower limit of automatic spacing (meters; too fine makes baking slow)
- `float stream_distance = 48.0f` — Bricks within this distance of the camera are placed on the GPU (meters)
- `float unload_ratio = 1.25f` — Placed bricks are removed beyond stream_distance × this
- `float fade_time = 0.5f` — Time to move loaded bricks from the coarse substitute to the probes (seconds)
- `u32 max_updates = 8` — Probes baked per frame (including dynamic re-captures; ne.ddgi puts in the max_updates of that frame's bake method (ddgi_bake_settings))
- `float hysteresis = 0.85f` — dynamic: fraction of the old value kept on re-capture (larger is slower and smoother)
- `float bake_slot_ratio = 0.75f` — Fraction of slots used by full bakes (the rest are used for display near the camera)
- `u32 settle_frames = 30` — "Complete" when static objects are not loading and have not changed for this many frames
- `u32 bounces = 2` — Number of bounces when baking from scratch (from the second on, lit by the previous result)
- `u32 relocation_passes = 2` — Number of probe-moving bakes run first initially and when static objects change
- `u32 max_upload_bytes = 4u << 20` — Initial amount of brick data sent to the GPU per frame (bytes)
- `u32 cache_bytes = 64u << 20` — Upper limit for keeping removed bricks' values on the CPU (only those differing from the file; about 70 KB each; 0 keeps none)
- `float influence_distance = 4.0f` — Distance (from the bounding sphere surface) of probes re-baked when static objects change
- `float normal_bias = 0.1f` — Distance to offset lookups along the normal (meters; so light behind walls does not leak)
- `float view_bias = 0.2f` — Distance to offset lookups toward the camera (meters)
- `u32 slot_count() const noexcept` — Number of bricks the GPU can hold

### Functions, constants, type aliases and macros

- `inline constexpr u32 max_ddgi_volumes = shader::max_ddgi_volumes` — Maximum number of volumes
- `inline constexpr u32 ddgi_brick_probes = shader::ddgi_brick_probes` — Number of probes in one brick
- `using ddgi_asset = asset::asset<ddgi_data>` — Volume index asset reference
- `using ddgi_assets = asset::file_assets<ddgi_data>` — Volume index asset storage
- `using ddgi_brick_asset = asset::asset<ddgi_brick>` — Brick asset reference
- `using ddgi_brick_assets = asset::file_assets<ddgi_brick>` — Brick asset storage
- `using ddgi_mode = scene::ddgi_mode` — How the volume is updated (baked / dynamic; same type as scene)
- `glm::vec3 ddgi_box_size( glm::vec3 size ) noexcept` — Volume size (clamped to an absolute value of at least 0.01 per axis)
- `bool ddgi_usable_world( const glm::mat4& world ) noexcept` — Matrix usable for placement (finite and not degenerate)
- `float ddgi_spacing( std::span<const ddgi_volume> volumes, const ddgi_settings& settings ) noexcept` — Probe spacing (meters) shared by all volumes (the usable ones among the first max_ddgi_volumes). The finest spacing of at least min_spacing at which the bricks that can be placed around the camera fit in the slots (min_spacing if there are no volumes)
- `glm::uvec3 ddgi_counts( const glm::mat4& world, glm::vec3 size, float spacing ) noexcept` — Number of probes per volume axis from the spacing (world length ÷ spacing, rounded; at least 1)
- `glm::vec3 ddgi_position( const glm::mat4& world, glm::vec3 size, glm::uvec3 counts, glm::uvec3 cell ) noexcept` — World position of cell cell
- `asset::ddgi_format::static_signature static_signature_of( glm::vec3 center, float radius, u64 hash = 0 ) noexcept` — Rounds the bounding sphere to 1 mm. hash is ddgi_static_hash()
- `u64 ddgi_static_hash( const math::affine_rows& world, u64 mesh_hash, bool cast_shadows ) noexcept` — Content hash of a static object: world matrix (translation rounded to 1 mm, rotation and scale to 1e-4), mesh content (gpu_mesh::content_hash: shape, materials, textures) and whether it casts shadows
- `std::optional<std::array<glm::vec3, 6>> ddgi_ambient( std::span<const std::byte> probes ) noexcept` — Coarse substitute from a brick's probe values (brick_bytes) (average of 6-axis irradiance ÷ π; nullopt if no usable probes)

<a id="ne-render-ddgi_planner-h"></a>

## `ne/render/ddgi_planner.h`

DDGI (ne/render/ddgi.h) planning: which bricks go into which GPU slots, and which probes are baked when. Runs only on the CPU and does not depend on the GPU (ne.ddgi calls plan() every frame and turns the result into passes). The implementation is in engine/src/render/ddgi/ (planner.cpp calls things in frame order)

### `ne::render::ddgi_record`(struct)

```cpp
struct ddgi_record
```

Volumes on the GPU this frame (in the order of the volumes in the index)

- `u64 key = 0` — Volume identifier
- `glm::uvec3 counts = glm::uvec3( 1u )` — Number of probes (xyz)
- `glm::mat4 world = glm::mat4( 1.0f )` — World matrix
- `glm::vec3 size = glm::vec3( 1.0f )` — Size (m)
- `float spacing = 1.0f` — Probe spacing (m)

### `ne::render::ddgi_resident_brick`(struct)

```cpp
struct ddgi_resident_brick
```

Bricks placed on the GPU (used for readback)

- `u32 index = 0` — Index of the brick within the volume
- `u32 slot = 0` — Slot of the GPU buffer the brick is placed in
- `bool complete = false` — No probes are waiting to be baked (once the GPU finishes this frame's work)
- `std::span<const asset::ddgi_format::static_signature> accepted` — Static objects seen by probes (in ascending order)
- `std::optional<ddgi_lighting> lighting` — Lighting at bake time (sun and environment)

### `ne::render::ddgi_bounds`(struct)

```cpp
struct ddgi_bounds
```

World axis-aligned box

- `glm::vec3 min = glm::vec3( 0.0f )` — Minimum
- `glm::vec3 max = glm::vec3( 0.0f )` — Maximum

### `ne::render::ddgi_shadow_view`(struct)

```cpp
struct ddgi_shadow_view
```

Projection of the bake-only shadow map (orthographic from the sun; reversed-Z with the light side at depth 1)

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — World-to-shadow-map clip space matrix
- `float texel_size = 0.0f` — World size of one shadow map texel (meters)

### `ne::render::ddgi_upload`(struct)

```cpp
struct ddgi_upload
```

Values written directly into the GPU probe buffer (initial brick values; 0 if there are none yet)

- `u32 first_probe = 0` — First probe index
- `std::vector<std::byte> bytes` — Values to write

### `ne::render::ddgi_index_write`(struct)

```cpp
struct ddgi_index_write
```

Range to rewrite in the index buffer (slot ddgi_index)

- `u32 offset = 0` — Start of the range to rewrite (bytes)
- `u32 size = 0` — Size (bytes)

### `ne::render::ddgi_update`(struct)

```cpp
struct ddgi_update
```

Probes baked this frame

- `u32 probe = 0` — Index in the GPU buffer (slot × 64 + index within the brick)
- `glm::vec3 position = glm::vec3( 0.0f )` — Points of the probe grid (world; the GPU adds the relocation offsets)
- `bool relocate = false` — In this bake, moves probes away from walls and similar
- `float blend = 1.0f` — Fraction of the new value (1 replaces; dynamic re-captures use 1 − hysteresis)
- `float min_front = 0.0f` — Minimum distance from surfaces (shorter cell edge × 0.3)
- `float max_offset = 0.0f` — Maximum distance to move (the short side of the cell × 0.45)
- `float max_distance = 0.0f` — Maximum distance written into the distance map (cell diagonal × 1.5)

### `ne::render::ddgi_bake_brick`(struct)

```cpp
struct ddgi_bake_brick
```

Bricks read back this frame in a full bake

- `u32 index = 0` — Brick index
- `u32 slot = 0` — GPU slot
- `bool final = false` — Final value (if false, a first-pass value returned by ddgi_full_bake::deliver())
- `std::vector<asset::ddgi_format::static_signature> accepted` — Accepted static objects
- `std::optional<ddgi_lighting> lighting` — Sun and environment at bake time

### `ne::render::ddgi_bake_status`(struct)

```cpp
struct ddgi_bake_status
```

Progress of a full bake

- `u64 request = 0` — Request number
- `u64 key = 0` — Volume identifier
- `u32 total = 0` — Number of bricks to bake
- `u32 done = 0` — Number of finished bricks
- `bool finished = false` — Finished
- `bool failed = false` — Failed (the volume disappeared or its shape changed)

### `ne::render::ddgi_statistics`(struct)

```cpp
struct ddgi_statistics
```

DDGI statistics (placed bricks, bake counts, ...)

- `float spacing = 0.0f` — Probe spacing this frame (meters)
- `u32 volumes = 0` — Number of volumes in use
- `u32 bricks = 0` — Number of bricks resident and in use on the GPU
- `u32 probes = 0` — Number of probes in placed bricks (within the volume)
- `u32 updates = 0` — Number of probes baked this frame
- `u32 pending = 0` — Number of probes waiting to be baked (excluding this frame's)
- `u32 dropped = 0` — Number of volumes unusable because their placement matrix is broken
- `u32 loading = 0` — Index or bricks being loaded or being sent to the GPU
- `u32 waiting = 0` — Number of bricks that should be placed but do not fit in the slots
- `u32 refreshing = 0` — Number of bricks kept being recaptured because they are dynamic
- `u32 parked = 0` — Number of bricks removed but whose values remain in their slots
- `u32 cached = 0` — Number of bricks removed whose values are kept on the CPU

### `ne::render::ddgi_eviction`(struct)

```cpp
struct ddgi_eviction
```

Reads back the values of removed bricks (this frame; return them with ddgi_planner::store_evicted() after reading)

- `u64 key = 0` — Volume identifier
- `u32 brick = 0` — Brick index
- `u32 slot = 0` — GPU slot

### `ne::render::ddgi_full_bake`(class)

```cpp
class ddgi_full_bake final : non_copyable
```

Full bake of a volume (ddgi_planner::full_bake()). Places and bakes every brick of the volume regardless of the camera and hands finished bricks out for readback. If the volume fits in bake_slot_ratio of the slots, all bricks are placed at once; otherwise they are split into groups (the first-pass values are returned with deliver())

- `void start( u64 request, u64 key )` — Starts baking volume key (the previous one is discarded). Progresses from the next plan()
- `std::optional<ddgi_bake_status> status() const noexcept` — Progress (nullopt if not baking) and the bricks read back this frame
- `std::span<const ddgi_bake_brick> bricks() const noexcept` — Bricks read back this frame
- `void deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes )` — Returns the first-pass values (read back) of a grouped bake

### `ne::render::ddgi_planner`(class)

```cpp
class ddgi_planner final : non_copyable
```

Decides which bricks go where and which probes to bake when (CPU side; GPU independent)

- `ddgi_planner()` — Creates an empty owner

#### `scene_state`(struct)

```cpp
struct scene_state
```

Static objects (from static_signature_of()) are passed as deltas: statics_removed are removed or pre-change ones, statics_added are added or post-change ones. Only bricks near a change are re-compared. With statics_reset, the planner's list is cleared before adding statics_added, and all bricks are re-compared (at the start, and when changes could not be read). statics_settled: the scene's static objects are complete (nothing is loading). After settling, static objects in the file but absent now are treated as removed and their surroundings re-baked (before settling, they are assumed not to have appeared yet). Bricks placed before settling are re-compared when settled. lighting: the current lighting; nullopt means the lighting is not decided yet (the environment map is loading), so nothing is baked. camera: position used to choose bricks. bricks: loads bricks (if absent, bakes without file bricks)

- `bool statics_reset = false` — Re-add all static objects (statics_added is everything)
- `std::span<const asset::ddgi_format::static_signature> statics_removed` — Removed static objects
- `std::span<const asset::ddgi_format::static_signature> statics_added` — Added static objects
- `bool statics_settled = false` — Static objects are complete (nothing loading)
- `std::optional<ddgi_lighting> lighting` — Lighting used for baking (no baking if absent)
- `glm::vec3 camera = glm::vec3( 0.0f )` — Camera position (bricks placed from nearest)
- `float delta_time = 0.0f` — Time since the previous frame (seconds)
- `ddgi_brick_assets* bricks = nullptr` — Brick assets (nullptr means bricks are not loaded)

- `void plan( std::span<const ddgi_volume> volumes, const scene_state& scene_info, const ddgi_settings& settings )` — Plans this frame
- `void invalidate() noexcept` — The GPU buffer contents were lost (recreated). The next plan() starts everything over
- `void invalidate_region( glm::vec3 center, float radius )` — Re-bakes probes near the area (+ influence_distance). In the next plan(), placed bricks re-bake near the area; unplaced bricks are marked and baked whole later when placed from the file (the area itself is not remembered)
- `ddgi_full_bake& full_bake() noexcept` — Full bake of a volume
- `const ddgi_full_bake& full_bake() const noexcept` — State of the full bake
- `std::span<const ddgi_eviction> evictions() const noexcept` — Returns the values to read back for bricks removed this frame (different from the file and finished baking), and their read-back values (empty if unreadable)
- `void store_evicted( u64 key, u32 brick, std::span<const std::byte> probes )` — Remembers the read-back values of removed bricks
- `std::span<const ddgi_record> records() const noexcept` — Volumes on the GPU this frame
- `std::span<const ddgi_upload> uploads() const noexcept` — Values written to the GPU this frame
- `std::span<const ddgi_update> updates() const noexcept` — Probes baked this frame
- `const ddgi_statistics& statistics() const noexcept` — Statistics
- `std::span<const std::byte> index() const noexcept` — Contents of the index buffer (in the same layout as the GPU) and the range to rewrite this frame (everything for index_rewrite())
- `std::span<const ddgi_index_write> index_writes() const noexcept` — Range of the index buffer to rewrite this frame
- `bool index_rewrite() const noexcept` — Rewrites the whole index buffer
- `std::optional<ddgi_bounds> resident_bounds() const noexcept` — Box enclosing the placed bricks (nullopt if none; the range of the bake-only shadow map)
- `std::vector<ddgi_resident_brick> resident( u64 key ) const` — Placed bricks of a volume (in ascending order)
- `bool complete( u64 key ) const noexcept` — All placed bricks of the volume have finished baking and every brick that should be placed is placed

### Functions, constants, type aliases and macros

- `ddgi_shadow_view ddgi_shadow_projection( const ddgi_bounds& bounds, glm::vec3 sun_direction, float margin, u32 resolution ) noexcept` — Shadow map projection enclosing bounds expanded by margin. sun_direction is the direction light travels

<a id="ne-render-depth_of_field-h"></a>

## `ne/render/depth_of_field.h`

Depth of field: camera lens (a type put in view.parameters) and circle of confusion (blur size) computation. app::run() puts camera_lens from scene::camera, and the render features ne.depth_of_field (blurs) and ne.debug.circle_of_confusion (shows the size as color) read it through circle_of_confusion.

### `ne::render::camera_lens`(struct)

```cpp
struct camera_lens
```

Lens values that determine blur (same meaning as scene::camera)

- `float focus_distance = 10.0f` — Focus distance (meters)
- `float f_stop = 0.0f` — F-number; 0 means a pinhole (no blur)
- `float sensor_height = 0.024f` — Sensor height (meters). Mapped to the output height

### `ne::render::circle_of_confusion`(struct)

```cpp
struct circle_of_confusion
```

Thin-lens circle of confusion. Radius (pixels, negative in front) = scale × ( 1 − focus distance ÷ distance ). scale = f² ÷ ( F-number × ( focus distance − f ) ) ÷ 2 × output height ÷ sensor height (f from the vertical field of view and the sensor height). Computed with the same formula as the shader (shader::dof_coc_radius)

- `float scale = 0.0f` — Radius of the circle of confusion at infinity (pixels)
- `float focus_ratio = 0.0f` — Focus distance ÷ near plane distance (used in the radius formula)
- `static std::optional<circle_of_confusion> of( const camera_lens& lens, const render_camera& camera, u32 height ) noexcept` — Computed from the camera projection (vertical field of view, near plane) and the output height height. None when there is no blur (pinhole, focus distance at or below the focal length, non-positive near plane)
- `float radius_at_depth( float depth ) const noexcept` — Radius at reversed-Z infinite-far depth (1 = near plane, 0 = infinity)
- `float largest_radius() const noexcept` — Largest |radius| from the near plane to infinity

<a id="ne-render-environment-h"></a>

## `ne/render/environment.h`

Ambient lighting (IBL): specular uses a prefiltered cube map and a shared BRDF table (split-sum; ne/asset/brdf_lut_format.h); diffuse uses SH (irradiance ÷ π). The asset is .nibl (ne/asset/environment_format.h; ne_cook builds it from an HDR panorama (.hdr / .exr)).

app::run() turns the scene's scene::environment_light into environment_lighting in view.parameters, used by ne.lighting / ne.forward (without it, the hemisphere ambient of render_view::light). The background (where nothing is drawn) is drawn by ne.environment_background with mip 0 of the cube map. The background can use an environment different from the ambient lighting (environment_lighting::background). An environment is an asset or something created at run time (the ne.atmosphere sky; environment_source).

### `ne::render::gpu_environment`(struct)

```cpp
struct gpu_environment
```

Environment uploaded to the GPU

- `static constexpr std::string_view asset_type = "environment"` — Asset type name
- `guid id` — Asset GUID
- `rhi::texture_handle cube` — Prefiltered cube map (all mips; read through g_cube_textures[])
- `u32 cube_bindless = rhi::invalid_bindless_index` — Bindless index of the cube map
- `u32 face_size = 0` — Size of one face (pixels)
- `u32 mip_count = 0` — Number of mips
- `std::array<glm::vec3, shader::sh9_count> irradiance_sh = {}` — SH of irradiance ÷ π (ne orientation; basis in ne/interop/sh.h)

### `ne::render::environment_assets`(class)

```cpp
class environment_assets final : public asset::asset_loader<gpu_environment, std::vector<std::byte>>
```

Environment assets (type "environment"). Loading works like texture_assets (validation on workers, GPU upload in update()). Threads: load() from any thread; update() from the thread that uses rhi

- `environment_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — Creates it with a device, the asset list and the job system

### `ne::render::environment_source`(class)

```cpp
class environment_source
```

One environment: an asset (strong reference; not freed while drawing) or one created at run time (the ne.atmosphere sky)

- `environment_source() = default` — Creates an empty owner
- `environment_source( environment_asset environment ) noexcept` — Environment from an asset
- `environment_source( std::shared_ptr<const gpu_environment> generated ) noexcept` — Environment created at run time
- `const gpu_environment* get() const noexcept` — The environment (nullptr if not loaded yet)
- `bool loading() const noexcept` — Loading
- `explicit operator bool() const noexcept` — Has an environment

### `ne::render::environment_layer`(struct)

```cpp
struct environment_layer
```

An environment with the brightness and rotation applied to it (around the Y axis; radians; counterclockwise seen from above)

- `environment_source environment` — Environment
- `float intensity = 1.0f` — Brightness multiplier
- `float rotation = 0.0f` — Rotation (radians)

### `ne::render::environment_lighting`(struct)

```cpp
struct environment_lighting
```

Ambient lighting put in view.parameters. Environments still loading are not used

- `environment_layer lighting` — Environment used for diffuse and specular ambient light
- `std::optional<environment_layer> background` — Background (where nothing is drawn). If absent, lighting is drawn. While loading, no background is drawn (the render_view::background color; it does not briefly switch to the ambient environment)

### `ne::render::environment_background`(struct)

```cpp
struct environment_background
```

Environment drawn as the background, with its brightness and rotation

- `const gpu_environment* environment = nullptr` — Environment (no background if absent)
- `float intensity = 1.0f` — Brightness multiplier
- `float rotation = 0.0f` — Rotation (radians)

### Functions, constants, type aliases and macros

- `using environment_asset = asset::asset<gpu_environment>` — Environment asset reference
- `result<gpu_environment> create_gpu_environment( rhi::device& device, const asset::environment_file_view& file, std::string_view debug_name )` — Creates a GPU environment from .nibl
- `void destroy_gpu_environment( rhi::device& device, gpu_environment& environment )` — Destroys a GPU environment
- `result<std::shared_ptr<const gpu_environment>> create_gpu_environment( rhi::device& device, const baked_environment& baked, const guid& id, std::string_view debug_name )` — Uploads an environment built on the CPU (ne/render/environment_bake.h) to the GPU (half-precision cube map). If the return value is discarded, the cube map is freed after the GPU finishes using it (the device must outlive that)
- `inline std::optional<environment_background> background_of( const environment_lighting& lighting ) noexcept` — Environment to draw as the background (background or lighting; no value if not loaded)

<a id="ne-render-environment_bake-h"></a>

## `ne/render/environment_bake.h`

Builds ambient lighting (prefiltered cube map and diffuse SH) on the CPU, for environments created at run time (the ne.atmosphere sky). Asset environments (.nibl) are built on the GPU by ne_cook. Both follow the same method and orientation conventions; orientation layouts (panorama, cube map) and sample selection are shared in ne/interop/sampling.h:

```cpp
mip 0 is not blurred; mip m is importance-sampled with GGX at roughness m ÷ ( mip_count − 1 ) (N = V = R).
Samples are taken from panorama mips chosen by probability density (filtered importance sampling)
SH is irradiance ÷ π (basis in ne/interop/sh.h)
```

### `ne::render::environment_panorama`(struct)

```cpp
struct environment_panorama
```

Radiance panorama (rows in order; the top row is straight up; layout from shader::sampling::panorama_uv())

- `u32 width = 0` — Width of the panorama (pixels)
- `u32 height = 0` — Height of the panorama (pixels)
- `std::vector<glm::vec3> radiance` — Radiance (linear RGB)

### `ne::render::environment_bake_settings`(struct)

```cpp
struct environment_bake_settings
```

CPU bake settings (face size, sample count)

- `u32 face_size = 32` — Edge length of a cube map face (pixels; mips go down to 1 × 1)
- `u32 sample_count = 64` — Number of GGX samples per pixel from mip 1 onward

### `ne::render::baked_environment`(struct)

```cpp
struct baked_environment
```

Built environment

- `u32 face_size = 0` — Size of one face (pixels)
- `u32 mip_count = 0` — Number of mips
- `std::vector<u16> texels` — Half-precision RGBA. Per face (+X, −X, +Y, −Y, +Z, −Z), from mip 0; each mip in row order
- `std::array<glm::vec3, shader::sh9_count> irradiance_sh = {}` — SH of irradiance ÷ π (basis in ne/interop/sh.h)

### Functions, constants, type aliases and macros

- `std::size_t baked_texel_offset( const baked_environment& environment, u32 face, u32 mip ) noexcept` — Position of the pixels of a face's mip (index into texels; 4 RGBA values per pixel)
- `baked_environment bake_environment( const environment_panorama& panorama, const environment_bake_settings& settings = {} )` — Builds an environment (cube map mips and SH) from a panorama

<a id="ne-render-environment_capture-h"></a>

## `ne/render/environment_capture.h`

Environment map capture (the editor's "Lighting → Create environment map"; scene::environment_capture).

1. Draws the six faces from the position with 90° square views (cube_face_view()). Put environment_capture_request and render::still_view (no jitter, no history) in each view's parameters
2. ne.environment_capture (the editor adds it at the end of transparent in the scene panel's pipeline) reads back scene_color before post-processing (linear HDR, before exposure; the drawn size may differ from the face size) and, a few frames later, outputs it to environment_capture_results (app::render_result::frame_outputs)
3. Turn the 6 faces into a panorama (cube_to_panorama()) and write Radiance HDR (.hdr; asset::write_radiance_hdr()). ne_cook turns it into .nibl

Face layout is shared in ne/interop/sampling.h (TextureCube faces; z of the ne orientation flipped). Face images are in row order with the top row at face t = −1

### `ne::render::environment_capture_request`(struct)

```cpp
struct environment_capture_request
```

Request put in a view's parameters (reads back this view's scene_color)

- `u64 request = 0` — A non-zero number chosen by the requester (returned as is with the result)
- `u32 face = 0` — Index of the cube map face to capture

### `ne::render::environment_capture_face`(struct)

```cpp
struct environment_capture_face
```

One read-back face (linear HDR radiance; row order)

- `u64 request = 0` — Request number
- `u32 face = 0` — Face index
- `u32 width = 0` — Width of the face (pixels)
- `u32 height = 0` — Height of the face (pixels)
- `std::vector<glm::vec3> radiance` — Radiance (linear RGB)

### `ne::render::environment_capture_results`(struct)

```cpp
struct environment_capture_results
```

Result of ne.environment_capture (frame_outputs)

- `std::vector<environment_capture_face> faces` — Read-back faces

### Functions, constants, type aliases and macros

- `inline constexpr u32 cube_face_count = 6` — Number of cube map faces
- `glm::mat4 cube_face_view( u32 face, const glm::vec3& position ) noexcept` — View matrix that captures face face from position (right-handed; pair with a projection of 90° vertical field of view and aspect 1)
- `environment_panorama cube_to_panorama( std::span<const environment_capture_face, cube_face_count> faces, u32 width, u32 height )` — Turns 6 faces (faces[ i ] is face i; sizes per face) into a width × height panorama (bilinear within faces, clamped at edges)

<a id="ne-render-gpu_mesh-h"></a>

## `ne/render/gpu_mesh.h`

Mesh uploaded to the GPU (gpu_mesh): vertex and index buffers, and submesh and LOD ranges.

### `ne::render::gpu_submesh`(struct)

```cpp
struct gpu_submesh
```

A GPU submesh

- `u32 index_offset = 0` — Start of this submesh within the index buffer
- `u32 index_count = 0` — Number of indices
- `u32 material_index = 0` — Material slot index
- `asset::mesh_format::bounds bounds = {}` — Bounds of the submesh (sphere and AABB)

### `ne::render::gpu_lod`(struct)

```cpp
struct gpu_lod
```

One LOD level (index ranges of that level in submesh order; materials and bounds are the same as level 1)

- `float error = 0.0f` — Shape difference from the original mesh (distance in mesh space). This level can be used if this is small on screen
- `u32 index_count = 0` — Number of indices in this level (triangle count × 3)
- `std::vector<gpu_submesh> submeshes` — Index ranges of each submesh in this level

### `ne::render::gpu_mesh`(struct)

```cpp
struct gpu_mesh
```

Mesh uploaded to the GPU. Shaders read each buffer as a ByteAddressBuffer through bindless indices (vertex pulling)

```cpp
positions  : float3 × vertex_count
attributes : shader::vertex_attributes(= mesh_format::vertex_attributes)× vertex_count
indices    : u32 index buffer (also readable as a ByteAddressBuffer; vertices of the triangle a ray hit)
skin       : shader::skin_vertex × vertex_count (skinned meshes only; read by the skinning compute shader)
morph_ranges / morph_deltas : blend shapes (u32 × ( vertex_count + 1 ) and shader::morph_delta; only meshes with deltas)
lightmap_uvs : float2 × vertex_count (only meshes with lightmap UVs)
```

No materials: a submesh's material_index is a material slot (material_slots; named), and the material to draw is pointed to per slot by mesh_renderer::materials (empty fields use default_materials, or the default material if none; gpu_scene)

- `static constexpr std::string_view asset_type = asset::mesh_format::asset_type` — Name of the asset type (the inspector uses it to choose what can go into an asset field)
- `guid id` — Asset GUID
- `std::string source` — Name of the source file (shown in logs; empty if none)
- `rhi::buffer_handle positions` — Vertex position buffer
- `rhi::buffer_handle attributes` — Buffer of vertex attributes other than position
- `rhi::buffer_handle indices` — Index buffer
- `u32 vertex_count = 0` — Number of vertices
- `u32 index_count = 0` — Number of indices (level 1 = the original mesh)
- `std::vector<gpu_submesh> submeshes` — Submeshes (level 1 = the original mesh)
- `std::vector<gpu_lod> lods` — LOD levels (including level 1; at least one; vertex and index buffers are shared)
- `asset::mesh_format::bounds bounds = {}` — Bounds of the whole mesh (sphere and AABB)
- `std::vector<std::string> material_slots` — Material slot names (indexed by a submesh's material_index)
- `std::vector<guid> default_materials` — Default material per slot (.nmat GUID; invalid means the default material)
- `u64 content_hash = 0` — Hash of the shape content (only when loaded by mesh_assets; changes when rebuilt even with the same GUID; DDGI use it to detect changes to static objects)
- `rhi::buffer_handle skin` — Skin (if skin is invalid, the mesh has no skin)
- `guid skeleton` — Skeleton GUID (invalid without a skin)
- `u32 skin_joint_count = 0` — Number of skin joints
- `std::vector<asset::mesh_format::joint_bounds> joint_bounds` — Bounding sphere of each skin joint (bind pose; used for culling bounds)
- `rhi::buffer_handle morph_ranges` — Blend shapes (none if morph_deltas is invalid; vertices have the default weights baked in)
- `rhi::buffer_handle morph_deltas` — Blend shape delta buffer

#### `morph_target`(struct)

```cpp
struct morph_target
```

Blend shape targets

- `std::string name` — Target name
- `float default_weight = 0.0f` — Default weight (the weight baked into the vertices)
- `float max_displacement = 0.0f` — Maximum position delta per unit weight (expands culling bounds)

- `std::vector<morph_target> morph_targets` — Blend shape targets
- `rhi::buffer_handle lightmap_uvs` — Lightmap UVs (none if lightmap_uvs is invalid; then lightmap.resolution is 0)
- `asset::mesh_format::lightmap_info lightmap = {}` — Lightmap UV information
- `i32 find_morph_target( std::string_view name ) const noexcept` — Index of the named blend shape (index into scene::morph_weights). -1 if none

### Functions, constants, type aliases and macros

- `result<gpu_mesh> create_gpu_mesh( rhi::device& device, const asset::mesh_file_view& file, std::string_view debug_name )` — Creates a GPU mesh from .nmesh
- `void destroy_gpu_mesh( rhi::device& device, gpu_mesh& mesh )` — Destroys a GPU mesh

<a id="ne-render-gpu_scene-h"></a>

## `ne/render/gpu_scene.h`

GPU scene (gpu_scene): receives only scene deltas and rewrites only the changed parts of the instance buffers on the GPU.

### `ne::render::gpu_scene`(class)

```cpp
class gpu_scene final : non_copyable
```

GPU scene. Receives only scene deltas (scene_delta) and rewrites only the changed parts of the persistent GPU buffers.

GPU data (all read bindlessly as ByteAddressBuffers):

```cpp
instances       : shader::instance × instance count (packed)
previous_worlds : shader::affine_rows × instance count (previous frame's world matrices; for motion vectors)
instance_meshes : u32 × instance count (lower 24 bits mesh index, upper 8 bits flags shader::instance_flag_*)
instance_deforms  : shader::instance_deform × instance count (location of deformed vertices; base invalid without skin)
instance_lightmaps: shader::instance_lightmap × instance count (lightmap allocation and the mesh's lightmap UVs)
mesh_draws      : shader::mesh_draws × mesh count
groups          : shader::draw_group × draw group count (one per (mesh, LOD level, submesh); [0, normal_group_count())
                  are normal groups, followed by groups in the same order that are mid LOD transition (fade_group). group_count() is the total)
lod_states      : u32 × instance count × 2 sets × LOD state slots (previous frame's LOD level; culling reads it and the main pass
                  writes the other set; sets swap every apply()). Slots are per view (put the number returned by lod_slot_for( view number ) in
                  scene_source::lod_slot, so views with different cameras do not fight over the same state). Slots unused for a while are discarded
                  (slot 0 belongs to view number 0 and is kept)
```

Deformation (GPU skinning and blend shapes): from the delta's skins / morphs (anim::extract_deformations()), decides the deforming instances and the location of deformed vertices (engine/src/render/deformer.h, which also documents range allocation and bounding spheres). ne.scene_upload processes deform_batches() with the deformation compute shader, and drawing passes read from instance_deforms.

Call apply() once per frame. Previous-frame world matrices are rewritten only for instances moved in the previous apply() (a moving frame has the pre-move matrix; the frame after stopping has the current one; new instances have the current one). Instance removal moves the last element into the gap (the moved element is also rewritten). The draw group table is rebuilt only when mesh kinds or per-mesh instance counts change, or when a mesh finishes loading. Draw group g's visible list uses [ visible_base, visible_base + that mesh's instance count ).

Instances whose mesh is still loading are registered but have no draw groups (mesh_draws is empty), so they are not drawn. When loading finishes, the bounding spheres of that mesh's instances are recomputed and they become drawable. One strong reference is held per mesh and released when no instances remain.

Materials (mesh_renderer::materials): each entry of meshes() is a "mesh plus per-slot material combination" (instances with the same combination are drawn together). Materials in use are laid out in the materials buffer (an array of shader::material; 0 is the default material), and a submesh's draw group points to the material of its slot (gpu_submesh::material_index). Draw variants (double-sided, alpha cutout) are also decided by the material. Combinations with any material still loading are not drawn. Empty slots and failed materials use the default material. Reloading a material (content_hash changes) rebuilds the table.

#### `instance`(struct)

```cpp
struct instance
```

One instance (CPU-side copy)

- `entt::entity entity = entt::null` — Entity
- `u32 mesh_index = 0` — Mesh index (index into meshes())
- `u32 flags = 0` — Instance flags (shader::instance_flag_*)

#### `mesh_record`(struct)

```cpp
struct mesh_record
```

Record of one mesh

- `mesh_asset mesh` — Mesh (if empty, this index is unused)
- `std::vector<material_asset> materials` — Per material slot (empty references use the mesh default; trailing empties are trimmed)
- `std::vector<material_asset> defaults` — The mesh's default materials for empty fields (gpu_mesh::default_materials; for meshes that loaded)
- `std::optional<u64> defaults_for` — content_hash of the mesh defaults were computed from (none if not computed)
- `u32 instance_count = 0` — Number of instances of this mesh
- `u32 first_group = 0` — Draw group indices (per LOD level, in submesh order; level 1 first). Valid only when ready
- `bool ready = false` — Present in the draw group table (loaded and drawable)
- `u64 material_hash = 0` — Material content when the table was built (used to detect static object changes)
- `u64 material_version = 0` — The same plus texture index updates (the table is rebuilt if it changes)

#### `instance_change`(struct)

```cpp
struct instance_change
```

Bounding spheres (world) of instances whose shape or location changed in apply(). Moved or mesh-changed instances give two (before and after), added or newly loaded ones after, removed ones before, and deforming ones (skin, blend shapes) before and after every frame. Features that reuse shadows (ne.local_shadows) use it to decide what to redraw

- `glm::vec3 center = glm::vec3( 0.0f )` — Center of the bounding sphere of a changed instance (world)
- `float radius = 0.0f` — Radius of the bounding sphere of a changed instance
- `u32 flags = 0` — Instance flags (shader::instance_flag_*)
- `entt::entity entity = entt::null` — Entity

#### `draw_tables`(struct)

```cpp
struct draw_tables
```

What is passed to GPU-driven rendering

- `rhi::buffer_handle instances` — Instance buffer
- `rhi::buffer_handle previous_worlds` — Previous-frame world matrix buffer
- `rhi::buffer_handle instance_meshes` — Instance mesh buffer
- `rhi::buffer_handle mesh_draws` — Mesh draw table buffer
- `rhi::buffer_handle groups` — Draw group buffer
- `rhi::buffer_handle instance_deforms` — Instance deformation buffer
- `rhi::buffer_handle instance_lightmaps` — Instance lightmap buffer
- `rhi::buffer_handle lod_states` — Buffer of LOD levels chosen in the previous frame (read)
- `rhi::buffer_handle next_lod_states` — Buffer of LOD levels chosen this frame (written by the main pass)
- `rhi::buffer_handle deformed_positions` — Buffer of deformed vertex positions (invalid if nothing deforms)
- `rhi::buffer_handle deformed_previous_positions` — Buffer of deformed previous-frame positions
- `rhi::buffer_handle deformed_attributes` — Buffer of deformed vertex attributes
- `u32 instance_count = 0` — Number of instances
- `u32 group_count = 0` — Number of draw groups (normal groups plus fading groups)
- `u32 normal_group_count = 0` — Number of normal groups (groups fading between LODs follow, with the same count)
- `u32 normal_visible_capacity = 0` — Number of elements needed for the visible lists of normal groups (the same number for fading groups, after them)
- `std::array<u32, shader::material_class_count> class_group_counts = {}` — Number of normal groups per material class (shader::material_class_*; the same for fading groups)

#### `deform_batch`(struct)

```cpp
struct deform_batch
```

One dispatch of the deformation (blend shape and skinning) compute shader (per deforming mesh)

- `rhi::buffer_handle positions` — Buffer of mesh vertex positions
- `rhi::buffer_handle attributes` — Buffer the deformed vertex attributes are written to
- `rhi::buffer_handle skin` — Skin buffer (invalid for meshes without a skin)
- `rhi::buffer_handle morph_ranges` — Buffer of per-vertex blend shape delta ranges (invalid for meshes without blend shapes)
- `rhi::buffer_handle morph_deltas` — Blend shape delta buffer
- `u32 vertex_count = 0` — Number of vertices
- `u32 first_job = 0` — Start of this mesh's jobs within deform_jobs()
- `u32 job_count = 0` — Number of jobs for this mesh (number of deforming instances)

- `using material_loader = std::function<material_asset( const guid& id )>` — load_material: a function that loads a mesh's default materials (gpu_mesh::default_materials) (material_assets::load at run time). If empty, empty fields use the engine's default material. Loaded materials are held by the mesh combination (material_assets outlives this object)
- `gpu_scene( rhi::device& device, material_loader load_material )` — Creates it with a device and a material-loading function
- `void apply( const scene::scene_delta& delta )` — Applies the delta at the frame boundary (CPU-side update only). Meshes that finished loading are also reflected here. Call after mesh_assets::update()
- `void upload( rhi::command_context& context )` — Writes the changed parts to the GPU (copies with update_buffer). The destination buffers must be in copy_dest state (in the render graph, the ne.scene_upload pass declares the upload_targets() buffers as copy_dest)
- `void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const` — Buffers written by the next upload()
- `draw_tables tables( u32 lod_slot = 0 ) const noexcept` — Using the LOD state of lod_slot (slot 0 if absent)
- `u32 lod_slot_for( u64 view_key )` — LOD state slot for a view (view_key; 0 is the default view such as the swap chain). Created if missing (zeroed in the next upload()). The render thread calls it before drawing the view and puts it in scene_source::lod_slot
- `std::span<const deform_batch> deform_batches() const noexcept` — This frame's deformation (built by apply(); upload() writes palettes, jobs and blend shape weights)
- `rhi::buffer_handle skin_palettes() const noexcept` — Buffer of skin matrices for this frame (as shader::affine_rows)
- `rhi::buffer_handle deform_jobs() const noexcept` — Buffer of deformation jobs for this frame (as shader::deform_job)
- `rhi::buffer_handle morph_weights() const noexcept` — float (from a job's weights_offset, weight − default weight)
- `u32 deformed_instance_count() const noexcept` — Number of deforming instances
- `u32 deformed_vertex_capacity() const noexcept` — Size of the deformed vertex region (number of vertices)
- `const std::vector<shader::affine_rows>& previous_worlds() const noexcept` — Previous-frame world matrices
- `std::span<const instance_change> changes() const noexcept` — Instances whose shape or place changed in the last apply()
- `u64 revision() const noexcept` — Number of apply() calls. Features that read changes() every frame use it to detect frames they did not read (frames not drawn)
- `const std::vector<instance>& instances() const noexcept` — Instances
- `std::optional<u32> find_instance( entt::entity entity ) const noexcept` — Entity's instance index (index into instances())
- `const std::vector<shader::instance>& instance_data() const noexcept` — CPU-side copy holding the same values as instances on the GPU
- `const std::vector<shader::instance_deform>& instance_deforms() const noexcept` — Instance deformations
- `const std::vector<shader::instance_lightmap>& instance_lightmaps() const noexcept` — Instance lightmaps
- `const std::vector<mesh_record>& meshes() const noexcept` — Mesh records
- `const std::vector<shader::draw_group>& groups() const noexcept` — Draw groups
- `const std::vector<shader::material>& materials() const noexcept` — Material array (material_index of groups(); 0 is the default)
- `rhi::buffer_handle material_buffer() const noexcept` — Material buffer
- `u32 instance_count() const noexcept` — Number of instances
- `u32 group_count() const noexcept` — Number of draw groups
- `u32 normal_group_count() const noexcept` — Number of normal draw groups

<a id="ne-render-gpu_texture-h"></a>

## `ne/render/gpu_texture.h`

Textures uploaded to the GPU (gpu_texture) and texture asset loading (texture_assets).

### `ne::render::gpu_texture`(struct)

```cpp
struct gpu_texture
```

Texture uploaded to the GPU (all mips, or the remaining ones when texture_assets::set_skipped_mips() leaves out the largest). Shaders read it from g_textures[] by bindless index

- `static constexpr std::string_view asset_type = "texture"` — Asset type name
- `guid id` — Asset GUID
- `rhi::texture_handle texture` — Texture
- `u32 bindless = rhi::invalid_bindless_index` — Bindless index
- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `u32 mip_count = 0` — Number of mips
- `asset::texture_format::usage usage = asset::texture_format::usage::base_color` — Usage
- `u64 content_hash = 0` — Hash of the file content (changes when rebuilt even with the same GUID; DDGI use it to detect changes to static objects)

### `ne::render::staged_texture`(struct)

```cpp
struct staged_texture
```

Texture assets. Loading follows asset/asset_loader.h: requesting by GUID returns an asset<gpu_texture> in the loading state; reading and validation happen on workers, and GPU upload (copy queue) happens in update() (in completion order; about 64 MiB is uploaded per update()).

Threads: load() may be called from any thread (an internal lock serializes it). update() is called from the thread that uses rhi. A loaded and validated texture (the content hash is also computed on the worker)

- `std::vector<std::byte> file` — File content
- `u64 content_hash = 0` — Content hash (not rebuilt if the content is the same)

### `ne::render::texture_assets`(class)

```cpp
class texture_assets final : public asset::asset_loader<gpu_texture, staged_texture>
```

Texture assets (validated on workers, sent to the GPU in the render thread's update())

- `texture_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — Creates it with a device, the asset list and the job system
- `~texture_assets()` — Waits for loading jobs and destroys all remaining textures
- `void set_skipped_mips( u32 count )` — Lowers texture resolution: the largest count mips are not sent to the GPU (1 halves width and height and uses about a quarter of the VRAM). The largest remaining mip never gets smaller than 32 pixels. Changing it reloads what is already loaded (the old textures are drawn until then). Any thread
- `u32 skipped_mips() const noexcept` — The current count
- `void keep_full_resolution( const guid& asset_id )` — Never lowers the resolution of this texture (the engine asks this for UI images). It need not come before load(). Any thread

### Functions, constants, type aliases and macros

- `result<gpu_texture> create_gpu_texture( rhi::device& device, const asset::texture_file_view& file, std::string_view debug_name, u32 skipped_mips = 0 )` — Creates a GPU texture from .ntex (skipped_mips: number of largest mips to leave out)
- `void destroy_gpu_texture( rhi::device& device, gpu_texture& texture )` — Destroys a GPU texture
- `using texture_asset = asset::asset<gpu_texture>` — Texture asset reference

<a id="ne-render-indirect_renderer-h"></a>

## `ne/render/indirect_renderer.h`

Draws GPU scene instances GPU-driven (frustum culling and ExecuteIndirect).

### `ne::render::indirect_draw_set`(struct)

```cpp
struct indirect_draw_set
```

Groups to draw: for normal groups and fading groups (mid LOD transition; present only in the write pass with fade_step > 0), the material classes (bit k is shader::material_class k: double-sided, alpha cutout). Chosen by indirect_renderer::draw()

- `static constexpr u8 all_classes = static_cast<u8>( ( 1u << shader::material_class_count ) - 1u )` — Bits for all material classes
- `static constexpr u8 class_bit( u32 material_class ) noexcept` — Bits for a material class
- `u8 normal = all_classes` — Material classes drawn in normal groups
- `u8 fade = all_classes` — Material classes drawn in fading groups

### `ne::render::indirect_draw_list`(struct)

```cpp
struct indirect_draw_list
```

Frustum culling result (per viewpoint and condition). Temporary render graph buffers

- `rg_buffer commands` — Commands with instances, compacted to the front per range (command_stride bytes). [0, normal_groups) are normal groups and [normal_groups, normal_groups + fade_groups) fading groups; within each, ranges in material class order (class_group_counts each)
- `rg_buffer counts` — Number of compacted commands per range (u32 × shader::cull_range_count; the ExecuteIndirect count buffer)
- `rg_buffer visible` — List of visible instances (u32 instance indices)
- `rg_buffer instances` — Instance buffer (resident render scene; read-only)
- `rg_buffer previous_worlds` — Previous-frame world matrices
- `rg_buffer instance_meshes` — Instance meshes
- `rg_buffer groups` — Draw groups
- `rg_buffer instance_deforms` — Instance deformations
- `rg_buffer deformed_positions` — Deformed vertex positions (invalid if there are no skinned instances)
- `rg_buffer deformed_previous_positions` — Deformed previous-frame positions
- `rg_buffer deformed_attributes` — Deformed vertex attributes
- `u32 normal_groups = 0` — Number of normal groups (the maximum number of commands per range)
- `u32 fade_groups = 0` — Number of fading groups (only passes that use LOD transition fades; otherwise 0 and the visible list covers only normal groups)
- `std::array<u32, shader::material_class_count> class_group_counts = {}` — Number of normal groups per material class (the same for fading groups)
- `u32 command_offset = 0` — Start per viewpoint culled together (command index, u32 index in the count buffer, visible list element index; 0 for a single viewpoint)
- `u32 count_offset = 0` — Offset within the count buffer
- `u32 visible_offset = 0` — Offset within the visible instance list
- `explicit operator bool() const noexcept` — Culled
- `bool has_groups( const indirect_draw_set& set ) const noexcept` — Whether any group in set exists (checked before switching to the drawing pipeline)

### `ne::render::lod_selection`(struct)

```cpp
struct lod_selection
```

How LOD levels are chosen (the culling compute shader chooses per instance). Level l can be used if "error (mesh space) × instance scale × factor ≤ distance from the camera to the bounding sphere", and the coarsest usable level is drawn. When going coarser than the previous frame's level, the distance is multiplied by 0.8 (to avoid flickering at the boundary). gpu_scene holds two sets of previous-frame levels, and the write pass (main camera) writes the other set. All passes read the previous frame's levels, so passes in the same frame choose the same level

- `glm::vec3 camera = glm::vec3( 0.0f )` — Position used to choose the LOD (the main camera position, even in shadow passes)
- `float factor = 0.0f` — Half screen height × projection scale ÷ allowed pixels. 0 means level 1 only
- `u32 forced = ~0u` — If not ~0u, fixes the level to this one
- `u32 offset = 0` — Amount added to the chosen level (coarser)
- `bool write = false` — Keeps the chosen level on the GPU (true only for the main pass)
- `float fade_step = 0.0f` — With write, the fraction of the transition fade advanced per frame (0 switches immediately)
- `u32 slot = 0` — LOD state slot (scene_source::lod_slot; per view)
- `static lod_selection from( const render_view& view, u32 byte_offset = 0, bool writable = false ) noexcept` — Built from the view's main camera (no jitter) and lod_settings (render_view::parameters) (with write, also fade_step from fade_time and delta_time)

### `ne::render::cull_options`(struct)

```cpp
struct cull_options
```

Culling conditions (per viewpoint)

- `u32 required_flags = 0` — Draw only instances that have all of these flags (shader::instance_flag_*)
- `u32 excluded_flags = 0` — Instances with any of these flags are not drawn (shader::instance_flag_*)
- `bool ignore_near_plane = false` — No near-plane clipping (shadow maps: also draw occluders in front of the light)
- `lod_selection lod` — How the LOD is chosen (by default only the first level)

### `ne::render::cull_view_desc`(struct)

```cpp
struct cull_view_desc
```

One viewpoint (one of several culled together)

- `math::frustum frustum` — Frustum
- `cull_options options` — Culling settings

### `ne::render::indirect_renderer`(class)

```cpp
class indirect_renderer final : non_copyable
```

GPU-driven rendering: frustum-culls GPU scene instances on the GPU and draws each draw group (mesh, submesh) with one ExecuteIndirect command.

Usage (render graph):

```cpp
indirect_draw_list list = indirect.add_cull_passes( graph, scene, frustum, "main" );
graph.add_pass<...>( "opaque", ..., [ & ]( rg_builder& builder, ... ) {
    indirect.read( builder, list );             // declare reads in the drawing pass
    builder.color_target( ... );
}, [ = ]( ..., rg_context& context ) {
    context.commands().set_pipeline( pipeline );  // the vertex shader resolves the instance with ne_resolve_instance()
    context.commands().set_constant_buffer( frame );
    indirect.draw( context, list );
} );
```

Passes: {name}.cull_reset (write commands with instance count 0) → {name}.cull (count) → {name}.cull_compact (compact commands with instances). Drawing passes the count buffer to ExecuteIndirect and draws only the compacted count (no empty draw commands are processed). Command (40 bytes): index_buffer_view(16) + root constant draw_id(4) + draw_indexed(20)

- `static constexpr u32 command_stride = 40` — Size of an indirect draw command (bytes)
- `static constexpr u32 max_views = 256` — Maximum number of views a single culling pass can handle
- `static result<std::unique_ptr<indirect_renderer>> create( rhi::device& device, const std::filesystem::path& shader_directory )` — shader_directory: folder containing ne.instance_cull.*.cso (usually <executable folder>/shaders)
- `indirect_draw_list add_cull_passes( render_graph& graph, const gpu_scene& gpu, const math::frustum& frustum, std::string_view name, const cull_options& options = {}, std::optional<std::span<const u32>> instances = std::nullopt )` — Adds the command creation (reset) and culling (cull) passes. Returns an empty list if there is nothing to draw. With instances, only those instances (indices into gpu_scene::instances()) are culled (selection outlines, etc.; out-of-range indices are dropped; empty means nothing to draw). Restricted culling does not write LOD levels (lod.write asserts)
- `std::vector<indirect_draw_list> add_cull_passes( render_graph& graph, const gpu_scene& gpu, std::span<const cull_view_desc> views, std::string_view name, std::optional<std::span<const u32>> instances = std::nullopt )` — Culls several viewpoints (6 faces of a point light, cascades, ...) together in the same 3 passes (dispatch y is the viewpoint). The returned lists are in the same order as views, share buffers and differ only in their starts (command_offset, ...). Conditions (flags, LOD) can differ per viewpoint. LOD levels are written (lod.write) only with a single viewpoint. Up to max_views viewpoints
- `void read( rg_builder& builder, const indirect_draw_list& list ) const` — Call in the drawing pass's setup (declares reads of commands, visible lists and scene buffers)
- `using draw_set = indirect_draw_set` — Groups to draw
- `void draw( rg_context& context, const indirect_draw_list& list, draw_set set = {} ) const` — Call in the drawing pass's execute. The caller sets the pipeline and b1 constants. To draw each group kind with a different pipeline (no back-face culling for double-sided, pixel discard for cutout, ...), choose that kind with set and call (absent kinds do nothing). Omitting set draws everything with the same pipeline

<a id="ne-render-irradiance_volume-h"></a>

## `ne/render/irradiance_volume.h`

Irradiance volume (diffuse indirect light). In scenes where the light does not change, it complements the lightmaps on static objects by lighting dynamic objects and objects without lightmaps (for changing light, use DDGI; ne/render/ddgi.h). Probes hold SH L1 (sh_l1 in ne/interop/sh.h) computed from the same light as the lightmaps, arranged in sparse hierarchical bricks refined only near static surfaces (format in ne/asset/irradiance_volume_format.h, brick layout in ne/interop/irradiance_volume.h).

- Placement (place_irradiance_volume()): covers the volume with level-0 bricks (edge 4 × coarse_spacing) and splits bricks that touch the static objects' bounds grown by surface_distance into 8 until the spacing reaches fine_spacing. Children outside the volume hold no values. When leaf bricks exceed max_bricks, no further levels are split (logged).
- Lookup (irradiance_volume_layout::find()): follows children from the level-0 table and returns the leaf brick containing the position and the position within it in probe units.
- CPU sampling (irradiance_volume_data::sample()): blend the 8 probes in the brick trilinearly into irradiance ÷ π for the normal.
- Bake (ne.lightmaps; ne/render/lightmaps.h): the editor merges probes at the same position (brick borders) with irradiance_probe_set_of(), requests the bake, and turns the returned values into .nirvol values with finish_irradiance_volume(). Probes inside objects (where many paths first hit a back face) are not used and are filled with the average of usable neighboring probes in the brick.
- Rendering (ne.irradiance_volume): puts loaded volumes from irradiance_volumes in view.parameters on the GPU (atlas and lookup table; ne/interop/irradiance_volume.h) and writes the slot irradiance_volumes. ne.lighting reads the diffuse ambient light of pixels without lightmaps from it (shader in ne/irradiance_volume.hlsli). Usage: put scene::irradiance_volume in the scene (app::irradiance_volume_module) and place ne.irradiance_volume in after_opaque of the pipeline before ne.lighting.
- Volumes are drawn at the placement they were baked at (irradiance_volume_data::world). The values are the light at that place, so they do not follow the entity when it moves (bake again; the editor draws the frame of a volume whose placement or shape differs from the bake in another color).

### `ne::render::irradiance_volume_shape`(struct)

```cpp
struct irradiance_volume_shape
```

Volume shape (made from scene::irradiance_volume and its entity's placement)

- `glm::mat4 world = glm::mat4( 1.0f )` — Local to world
- `glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f )` — Local [-size/2, size/2] (meters)
- `float coarse_spacing = 8.0f` — Level-0 probe spacing (meters)
- `float fine_spacing = 1.0f` — Probe spacing at the finest level (meters; rounded to coarse_spacing divided by a power of 2)
- `float surface_distance = 2.0f` — Bricks within this distance (meters) of static objects are refined

### `ne::render::irradiance_volume_layout`(struct)

```cpp
struct irradiance_volume_layout
```

Leaf bricks and the table to look them up

- `glm::vec3 size = glm::vec3( 0.0f )` — Volume size (meters)
- `float coarse_spacing = 0.0f` — Level-0 probe spacing (meters)
- `u32 levels = 0` — Number of levels
- `glm::uvec3 top_counts = glm::uvec3( 0 )` — Number of level-0 bricks (xyz)
- `std::vector<u32> top` — An entry per level-0 brick
- `std::vector<u32> nodes` — The 8 child entries of each node
- `std::vector<asset::irradiance_volume_format::brick_info> bricks` — Leaf bricks

#### `hit`(struct)

```cpp
struct hit
```

The leaf brick containing the position. position is the position within the brick in probe units (0 to 4)

- `u32 brick = 0` — Leaf brick index
- `glm::vec3 position = glm::vec3( 0.0f )` — Position within the brick in probe units (0 to 4)

- `float spacing( u32 level ) const noexcept` — Probe spacing at level level
- `float normal_bias() const noexcept` — Distance the lookup position is offset along the normal (a quarter of the finest spacing; avoids probes behind the surface)
- `float fade_width() const noexcept` — Width over which the weight falls to 0 at the edges (half the level-0 spacing, at most a quarter of the shortest side)
- `glm::vec3 brick_origin( u32 brick ) const noexcept` — −x −y −z corner of the leaf brick (local)
- `glm::vec3 probe_position( u32 brick, u32 probe ) const noexcept` — Probe position (local)
- `std::optional<hit> find( glm::vec3 local ) const noexcept` — None if absent (outside the volume or no value)

### `ne::render::irradiance_volume_data`(struct)

```cpp
struct irradiance_volume_data
```

Baked data (.nirvol)

- `guid id` — Asset GUID
- `u64 serial = next_serial()` — Number that identifies the value (changes every time a value is made; a reloaded value gets a different number even with the same GUID)
- `glm::mat4 world = glm::mat4( 1.0f )` — Placement of the volume when baked (also used for drawing)
- `irradiance_volume_layout layout` — Leaf bricks and the table to look them up
- `std::vector<asset::irradiance_volume_format::probe> probes` — brick_probe_count per leaf brick, in leaf brick order
- `std::optional<glm::vec3> sample( glm::vec3 local, glm::vec3 normal ) const noexcept` — Irradiance ÷ π at local position local for the world-space normal normal (none if absent)
- `static constexpr std::string_view asset_type = "irradiance_volume"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "照度のボリューム"` — Type name shown in logs
- `static result<irradiance_volume_data> load( std::vector<std::byte> file, const guid& asset_id )` — Loads from a file (used by asset::file_assets)
- `static u64 next_serial() noexcept` — A new serial (from any thread)

### `ne::render::irradiance_atlas_layout`(struct)

```cpp
struct irradiance_atlas_layout
```

Atlas layout (from the number of leaf bricks; one brick is shader::irradiance_atlas_brick_width × irradiance_atlas_brick_height)

- `u32 row_bricks = 1` — Bricks per row
- `u32 width = 0` — Texels
- `u32 height = 0` — Texels

### `ne::render::irradiance_volumes`(struct)

```cpp
struct irradiance_volumes
```

Type placed in view.parameters (app::irradiance_volume_module makes it from the data of the scene's enabled scene::irradiance_volume components). Up to shader::max_irradiance_volumes from the front are used; values that are loading or failed are skipped

- `std::vector<irradiance_volume_asset> volumes`

### `ne::render::irradiance_probe_set`(struct)

```cpp
struct irradiance_probe_set
```

Probes to bake: world positions with probes at the same position (brick borders) merged into one, and a table from brick probes (brick × brick_probe_count + index) to merged indices

- `std::vector<glm::vec3> positions` — World positions of the merged probes
- `std::vector<u32> of_probe` — Table from the probes of bricks to merged indices

### Functions, constants, type aliases and macros

- `u32 irradiance_volume_levels( float coarse_spacing, float fine_spacing ) noexcept` — Number of levels (1 + log2( coarse_spacing ÷ fine_spacing ), rounded; 1 to max_levels)
- `irradiance_volume_layout place_irradiance_volume( const irradiance_volume_shape& shape, std::span<const math::box> statics, u32 max_bricks = asset::irradiance_volume_format::max_bricks )` — statics are the bounds of static objects (world axis-aligned boxes)
- `asset::irradiance_volume_format::probe pack_irradiance_probe( const shader::sh_l1::rgb& sh ) noexcept` — Converting between SH and the format's values (half)
- `shader::sh_l1::rgb unpack_irradiance_probe( const asset::irradiance_volume_format::probe& probe ) noexcept` — From the format's values to SH
- `using irradiance_volume_asset = asset::asset<irradiance_volume_data>` — Irradiance volume asset
- `using irradiance_volume_assets = asset::file_assets<irradiance_volume_data>` — Storage for irradiance volume assets
- `std::vector<std::byte> write_irradiance_volume( const irradiance_volume_data& data )` — Makes a file (the editor uses it to save; the GUID is data.id)
- `bool irradiance_volume_matches( const irradiance_volume_shape& shape, const irradiance_volume_data& data ) noexcept` — Whether the shape shape is the same as when data was baked (compares placement, size, level-0 spacing and number of levels, normalized by the same rules as place_irradiance_volume(); changes to static objects are not checked). If not, bake again
- `irradiance_atlas_layout irradiance_atlas_layout_of( u32 bricks ) noexcept` — Decides the atlas layout from the number of leaf bricks
- `std::array<std::vector<u16>, 3> irradiance_atlas_texels( const irradiance_volume_data& data, const irradiance_atlas_layout& atlas )` — The three atlas textures (t0, t1, t2; RGBA16F as 4 halves, row order)
- `std::vector<u32> irradiance_tree_of( const irradiance_volume_layout& layout )` — GPU lookup table (level-0 entries followed by node entries) and leaf bricks (uint4 × count: xyz position, w level)
- `std::vector<u32> irradiance_bricks_of( const irradiance_volume_layout& layout )` — Positions and levels of the leaf bricks (u32 × 4 × count)
- `irradiance_probe_set irradiance_probe_set_of( const irradiance_volume_layout& layout, const glm::mat4& world )` — Creates the probes to bake (world is the volume's placement)
- `irradiance_volume_data finish_irradiance_volume( irradiance_volume_layout layout, const glm::mat4& world, const irradiance_probe_set& set, std::span<const shader::sh_l1::rgb> sh, std::span<const float> back_ratio, float inside_ratio )` — Builds the data from baked values (in merged index order). Probes whose back_ratio exceeds inside_ratio are treated as inside objects and filled with the average of usable neighboring probes in the brick (or, failing that, the average of all usable probes)

<a id="ne-render-lightmap_atlas-h"></a>

## `ne/render/lightmap_atlas.h`

Lightmap atlas: assigns each static mesh instance a square lightmap region on a page (a page_size × page_size texture). To turn the mesh's lightmap UVs ([0, 1]; mesh_format::chunk_lightmap_uvs) into page UVs

```cpp
page_uv = uv * scale_offset.xy + scale_offset.zw
```

A region's edge is decided from surface area and texel density (texels per meter) (a multiple of 4, so BC blocks are not shared with others).

### `ne::render::lightmap_atlas_settings`(struct)

```cpp
struct lightmap_atlas_settings
```

Lightmap atlas settings

- `float texels_per_meter = 10.0f` — Texels per meter
- `u32 page_size = 1024` — Edge length of a page (texture) (texels, multiple of 4)
- `u32 min_size = 8` — Edge length of the region even small objects get (texels, multiple of 4)

### `ne::render::lightmap_request`(struct)

```cpp
struct lightmap_request
```

Instance to assign

- `float surface_area = 0.0f` — Surface area of the instance (world space, m²)
- `float scale = 1.0f` — Multiplier on texel density (scene::mesh_renderer::lightmap_scale)

### `ne::render::lightmap_placement`(struct)

```cpp
struct lightmap_placement
```

One placement in the atlas

- `u32 page = 0` — Page index
- `u32 x = 0` — Top-left x (texels)
- `u32 y = 0` — Top-left y (texels)
- `u32 size = 0` — Edge length of the region (texels)
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — Mesh UV → page UV scale (xy) and offset (zw)

### `ne::render::lightmap_atlas`(struct)

```cpp
struct lightmap_atlas
```

Atlas placement result

- `u32 page_count = 0` — Number of pages
- `std::vector<lightmap_placement> placements` — Placements (in the order lightmap_request was asked)

### Functions, constants, type aliases and macros

- `u32 lightmap_size( const lightmap_request& request, const lightmap_atlas_settings& settings ) noexcept` — Region edge (texels; from min_size to page_size)
- `lightmap_atlas pack_lightmaps( std::span<const lightmap_request> requests, const lightmap_atlas_settings& settings )` — Packs from the bottom of the page, largest first (skyline). Moves to the next page when nothing fits

<a id="ne-render-lightmaps-h"></a>

## `ne/render/lightmaps.h`

Lightmaps (directional indirect lighting for static objects). Each static object gets an atlas region (ne/render/lightmap_atlas.h), and the indirect light arriving at each surface is baked into the page (texture) texels:

```cpp
Color: irradiance ÷ π (RGB; excluding direct sunlight; sky, emission, and sunlight bounced off other surfaces)
Direction: dominant direction × directionality (length 0–1), and the half Lambert of the baked normal (at run time, normal maps bias the light)
```

Baking (ne.lightmaps; after_opaque, after ne.ddgi): while lightmap_bake is in view.parameters, pages are baked in order, and progress and finished page values are returned in lightmap_bake_results (app::render_result::frame_outputs; render_feature::publish_frame()). Removing it (or setting request to 0) stops baking. Changing request starts over. One page goes:

1. Raster: place the object's triangles on the page by lightmap UV, and find the surface position and normal each texel copies (including texels only touching an edge)
2. Trace (DXR 1.1; only in frames that have the slot scene_tlas_complete, otherwise wait): trace samples paths per texel, samples_per_frame per frame (path tracing: at each hit, add emission + sun × a shadow ray, and bounce diffusely up to bounces surfaces; a miss returns the sky)
3. Average → denoise (À-trous denoise_passes times) → fill texels without values from their neighbors dilation times → encode color to BC6H and read back

After the pages, bakes the irradiance volume probes (ne/render/irradiance_volume.h) with the same light (lightmap_bake::probes, max_probe_batch at a time). From each probe position, probe_samples paths are traced in all directions and the radiance is projected to SH L1. The fraction of paths that first hit a back face is also returned (to detect probes inside objects). Waits while object meshes are loading. Objects without lightmap UVs or that failed to load are skipped.

At run time: baked results are .nlmap (ne/asset/lightmap_format.h). lightmap_assets turns them into gpu_lightmap (per page, a BC6H color texture and a BC7 direction texture), passed through lightmap_view in view.parameters. For objects with an allocation (gpu_scene's instance_lightmaps, from scene::lightmap_instance) and lightmap UVs, ne.gbuffer computes the lightmap indirect (diffuse) light, adds it to scene_color, and sets ne_gbuffer_flag_lightmap in the GBuffer. ne.lighting does not add ambient diffuse for that pixel (specular is added). Run-time irradiance ÷ π = color × ( 0.5 × n·d + 0.5 ) ÷ w (d = direction.xyz × 2 − 1, w = direction.w; n is the normal including the normal map)

### `ne::render::lightmap_bake_target`(struct)

```cpp
struct lightmap_bake_target
```

Object to bake (a region of a page)

- `asset::asset<gpu_mesh> mesh` — Mesh
- `glm::mat4 world = glm::mat4( 1.0f )` — World matrix
- `u32 page = 0` — Page index
- `glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f )` — Transform from lightmap UV to page UV (xy is the scale, zw the offset)

### `ne::render::lightmap_bake`(struct)

```cpp
struct lightmap_bake
```

Bake request (put in view.parameters; none if request is 0)

- `u64 request = 0` — Request number
- `u32 page_resolution = 1024` — Edge length of a page (texels)
- `u32 page_count = 0` — Number of pages
- `std::vector<lightmap_bake_target> targets` — Objects to bake
- `std::vector<glm::vec3> probes` — Irradiance volume probes (world positions)

### `ne::render::lightmap_bake_settings`(struct)

```cpp
struct lightmap_bake_settings
```

How to bake (parameters of ne.lightmaps)

- `u32 samples = 512` — Number of paths traced per texel
- `u32 samples_per_frame = 4` — Number of paths traced per frame (per texel)
- `u32 bounces = 4` — Maximum surfaces along a path that gather light (from the third on, cut by Russian roulette)
- `u32 denoise_passes = 4` — Number of denoising (À-trous) iterations (spacing 1, 2, 4, …)
- `u32 dilation = 4` — Number of passes filling texels without values (texels to expand outside charts)
- `float inside_ratio = 0.25f` — Texels where the fraction of rays hitting back faces exceeds this are inside an object (no value; filled from neighbors)
- `u32 probe_samples = 1024` — Paths traced per probe
- `u32 probe_samples_per_frame = 16` — Samples added per probe per frame

### `ne::render::lightmap_page_values`(struct)

```cpp
struct lightmap_page_values
```

Values of one page (texel row order)

- `u32 page = 0` — Page index
- `u32 resolution = 0` — Resolution
- `std::vector<std::byte> color` — BC6H (unsigned; 4×4 blocks in row order; irradiance ÷ π)
- `std::vector<std::byte> direction` — RGBA8 (xyz direction × 0.5 + 0.5; w half Lambert of the baked normal)

### `ne::render::irradiance_probe_values`(struct)

```cpp
struct irradiance_probe_values
```

Values of the probe batch (in order from first in lightmap_bake::probes)

- `u32 first = 0` — Index of the first probe (within lightmap_bake::probes)
- `std::vector<shader::sh_l1::rgb> sh` — Radiance SH L1
- `std::vector<float> back_ratio` — Fraction of paths that first hit a back face (large means inside an object)

### `ne::render::lightmap_bake_state`(enum)

```cpp
enum class lightmap_bake_state : u8
```

Bake state

- `waiting` — Waiting for object meshes to load or for the acceleration structure (scene_tlas_complete)
- `baking` — Baking
- `finished` — Finished (the last page was returned)
- `failed` — Cannot continue (the reason is in error)

### `ne::render::lightmap_bake_result`(struct)

```cpp
struct lightmap_bake_result
```

Bake result (state and finished page values)

- `u64 request = 0` — Request number
- `lightmap_bake_state state = lightmap_bake_state::baking` — State
- `u32 page = 0` — Index of the page being baked
- `u32 page_count = 0` — Number of pages
- `float progress = 0.0f` — Overall progress (0–1)
- `std::optional<lightmap_page_values> values` — Values of the page finished this frame (none if none)
- `std::optional<irradiance_probe_values> probes` — Values of the probe batch that finished this frame (none if none)
- `std::string error` — Description on failure

### `ne::render::lightmap_bake_results`(struct)

```cpp
struct lightmap_bake_results
```

Type output in frame_outputs (one per frame while baking)

- `std::vector<lightmap_bake_result> results` — Results

### `ne::render::gpu_lightmap`(struct)

```cpp
struct gpu_lightmap
```

Lightmap sent to the GPU

- `static constexpr std::string_view asset_type = "lightmaps"` — Asset type name
- `guid id` — Asset GUID
- `u32 page_count = 0` — Number of pages
- `u32 resolution = 0` — Resolution
- `std::vector<rhi::texture_handle> textures` — Page textures (for each page, color (BC6H) then direction (BC7))
- `rhi::buffer_handle pages` — uint2 × page_count (bindless indices of color and direction; read by ne.gbuffer)
- `u32 pages_bindless = rhi::invalid_bindless_index` — Bindless index of the page texture array

### `ne::render::lightmap_assets`(class)

```cpp
class lightmap_assets final : public asset::asset_loader<gpu_lightmap, std::vector<std::byte>>
```

Lightmap assets (type "lightmaps"; converted with direction in BC7). Validation on workers, GPU upload in update()

- `lightmap_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — Creates it with a device, the asset list and the job system

### `ne::render::lightmap_view`(struct)

```cpp
struct lightmap_view
```

Lightmaps put in view.parameters (app::lightmap_module puts them from scene::lightmaps). Not used while loading

- `lightmap_asset lightmap` — Lightmaps

### Functions, constants, type aliases and macros

- `inline constexpr u32 max_probe_batch = 1u << 18` — Probes baked at a time
- `using lightmap_asset = asset::asset<gpu_lightmap>` — Lightmap asset reference
- `result<gpu_lightmap> create_gpu_lightmap( rhi::device& device, const asset::lightmap_file_view& file, std::string_view debug_name )` — Creates GPU lightmaps from .nlmap
- `void destroy_gpu_lightmap( rhi::device& device, gpu_lightmap& lightmap )` — Destroys GPU lightmaps

<a id="ne-render-local_lights-h"></a>

## `ne/render/local_lights.h`

Point lights and spot lights (a type put in render_view::parameters). ne.light_clusters sorts them into clusters and ne.lighting uses them. app::run() builds them from the scene's scene::point_light / scene::spot_light (app::lighting_from()).

### `ne::render::local_light`(struct)

```cpp
struct local_light
```

One point light or spot light

- `glm::vec3 position = glm::vec3( 0.0f )` — Position of the light (world)
- `float range = 10.0f` — Range of the light (meters; light reaches 0 here)
- `glm::vec3 intensity = glm::vec3( 1.0f )` — Luminous intensity (linear RGB; illuminance at distance d = intensity / d²)
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )` — Direction the spotlight shines (world)
- `float inner_angle = 0.0f` — Spot angle (half angle, radians). A point light if outer_angle is 0
- `float outer_angle = 0.0f` — Outer angle of the spotlight (half angle, radians; light reaches 0 here)
- `bool cast_shadows = false` — Casts shadows (drawn by ne.local_shadows)
- `u32 shadow_key = 0` — Key for reusing shadows (same value for the same light across frames; the app uses the entity)
- `bool spot() const noexcept` — Spot light

### `ne::render::local_lights`(struct)

```cpp
struct local_lights
```

Do not rewrite what this points to until drawing finishes. GPU light indices (lights in the ne.light_clusters buffer, light entries of ne.local_shadows) are indices into gpu_lights(). All features that lay out lights on the GPU use gpu_lights() (so indices stay consistent)

- `std::span<const local_light> lights` — Lights
- `std::span<const local_light> gpu_lights() const noexcept` — Lights sent to the GPU (up to shader::max_local_lights from the start; the rest are unused)
- `bool truncated() const noexcept` — Some lights were dropped for exceeding the limit

<a id="ne-render-local_shadows-h"></a>

## `ne/render/local_shadows.h`

Planning shadows for point and spot lights (CPU side; GPU independent). ne.local_shadows draws them (features/local_shadows.cpp).

Three ways to keep it light:

1. Select: from lights marked to cast shadows (cast_shadows) whose range is in the camera frustum, up to max_lights in order of on-screen size. Lights that are not selected light without shadows.
2. One atlas: each face borrows a power-of-two region from a quadtree (buddy allocator). The region size is decided by the on-screen size (farther lights get smaller regions). Point lights use 6 faces (cube) and spot lights use 1 face (6 faces if the half angle exceeds 60 degrees).
3. Reuse: region contents are kept, and a face is redrawn only when "the light moved, the region changed, or the shadow casters in the face's frustum changed" (gpu_scene::changes()). With static_cache, the depth of only static objects (instance_flag_static) is kept in a separate atlas, and when only moving objects changed, it is copied first and only the moving objects are drawn. Faces that do not overlap the camera frustum are not drawn. Up to max_updates faces are redrawn per frame (the rest wait for the next frame; faces never drawn yet have no shadow).

### `ne::render::local_shadow_settings`(struct)

```cpp
struct local_shadow_settings
```

Point and spot light shadow settings (atlas size, limits, ...)

- `u32 atlas_size = 4096` — Edge length of the atlas (texels, power of two)
- `u32 max_resolution = 1024` — Maximum edge length of the region assigned to one face (texels, power of two)
- `u32 min_resolution = 64` — Minimum edge length of the region assigned to one face (texels, power of two)
- `float resolution_scale = 1.0f` — max_resolution when the on-screen size (range sphere radius ÷ half the screen height) is 1
- `u32 max_lights = 16` — Maximum number of lights drawing shadows
- `u32 max_updates = 12` — Maximum number of faces redrawn per frame
- `bool static_cache = true` — Keeps a separate depth of static objects only (reduces redraws when only moving objects change; needs one more atlas)
- `float normal_offset = 1.5f` — Amount to offset shadow lookups along the normal (in texels)
- `i32 depth_bias = -4` — Rasterizer depth bias (negative because of reversed-Z)
- `float slope_scaled_depth_bias = -2.0f` — Slope-scaled depth bias

### `ne::render::shadow_tile`(struct)

```cpp
struct shadow_tile
```

Atlas tile (texels)

- `u32 x = 0` — x of the region's top left (texels)
- `u32 y = 0` — y of the region's top left (texels)
- `u32 size = 0` — Edge length of the region (texels; 0 means there is no region)
- `explicit operator bool() const noexcept` — Has a tile

### `ne::render::shadow_atlas`(class)

```cpp
class shadow_atlas
```

Splits a square atlas into power-of-two tiles and lends them out (quadtree buddy; returned tiles merge with their neighbors into larger tiles)

- `void reset( u32 tile_size, u32 min_tile )` — Frees everything (size and min_size are powers of two)
- `shadow_tile allocate( u32 tile_size )` — Rounds size to min_size..size(). An empty tile if nothing is free
- `void release( shadow_tile tile )` — Returns a tile
- `u32 size() const noexcept` — Atlas edge length (texels)
- `u32 min_size() const noexcept` — Lower limit of tile edge (texels)
- `u64 free_area() const noexcept` — Number of free texels

### `ne::render::local_shadow_camera`(struct)

```cpp
struct local_shadow_camera
```

Camera used for planning (no jitter)

- `glm::vec3 position = glm::vec3( 0.0f )` — Position
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — View × projection matrix
- `float projection_y = 1.0f` — [1][1] of the projection matrix (the scale relative to half the screen height; used to compute on-screen size)

### `ne::render::local_shadow_targets`(struct)

```cpp
struct local_shadow_targets
```

Atlas state passed to the GPU (valid and writes from render_graph::persistent_texture())

- `bool atlas_valid = false` — Atlas contents are still usable
- `u64 atlas_writes = 0` — Number of times the atlas was written
- `bool cache_valid = false` — The static atlas contents are still usable (checked only with static_cache)

### `ne::render::local_shadow_face`(struct)

```cpp
struct local_shadow_face
```

Faces used this frame (in the order of faces in the GPU buffer)

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — World → face clip space (reversed-Z, far plane at range)
- `shadow_tile tile` — Atlas tile
- `float texel_size = 0.0f` — Size of one texel at distance 1 from the light
- `bool ready = false` — Has content (including what is drawn this frame)
- `u32 light = 0` — Index of the light (index into gpu_lights())
- `glm::vec3 light_position = glm::vec3( 0.0f )` — Position used to choose LODs of static objects (the light position; independent of the camera)

### `ne::render::local_shadow_update`(struct)

```cpp
struct local_shadow_update
```

Faces drawn this frame

- `u32 face = 0` — Index of the face to draw (index into faces())
- `bool static_layer = false` — Also redraw static object depth (static_cache)

### `ne::render::local_shadow_statistics`(struct)

```cpp
struct local_shadow_statistics
```

Shadow planning statistics

- `u32 candidates = 0` — Number of lights marked to cast shadows whose range is in the view frustum
- `u32 lights = 0` — Number of lights drawing shadows (those with a region)
- `u32 faces = 0` — Number of faces used this frame
- `u32 updates = 0` — Number of faces drawn this frame
- `u32 pending = 0` — Faces that needed redrawing but were deferred because max_updates was exceeded
- `u32 dropped = 0` — Number of lights whose shadows could not be drawn for lack of regions

### `ne::render::local_shadow_planner`(class)

```cpp
class local_shadow_planner final : non_copyable
```

Point and spot light shadow planning (atlas tile allocation and faces to redraw)

- `static constexpr u32 guard_texels = 2` — Extra width drawn outside a face (so PCF does not read neighboring tiles)
- `local_shadow_planner()` — Creates an empty owner
- `void plan( const local_lights& lights, const local_shadow_camera& camera, std::span<const gpu_scene::instance_change> changes, const local_shadow_targets& targets, const local_shadow_settings& settings )` — Plans one frame. Uses lights.gpu_lights() (its indices are the light indices of light_entries() and light_clusters)
- `std::span<const u32> light_entries() const noexcept` — Entry per light (from shader::local_shadow_lights_offset in the buffer): invalid_index without shadows, otherwise the first face index (with shader::local_shadow_cube set for 6 faces)
- `std::span<const local_shadow_face> faces() const noexcept` — Faces used this frame
- `std::span<const local_shadow_update> updates() const noexcept` — Faces redrawn this frame
- `const local_shadow_statistics& statistics() const noexcept` — Statistics
- `static glm::mat4 face_view_projection( const local_light& light, bool cube, u32 face, u32 resolution, float* texel_size = nullptr )` — Face matrix (for tests and debug display). For cube, face is 0–5 (+X, −X, +Y, −Y, +Z, −Z)
- `static bool uses_cube( const local_light& light ) noexcept` — The light uses cube (6-face) shadows (point light)

<a id="ne-render-material_assets-h"></a>

## `ne/render/material_assets.h`

Material assets (.nmat; ne/asset/material_file.h). mesh_renderer::materials points to one per material slot of a mesh.

- Requesting by GUID returns an asset<gpu_material> in the loading state; text is read on a worker, update() requests textures, and it becomes ready once all have loaded (failed ones treated as absent)
- reload() (asset_loader): reloads reconverted materials (saved in the editor). Keeps the old value until done. Only the owner thread (render thread; gpu_scene) reads values. gpu_scene rewrites its draw tables when content_hash changes
- When only a texture was reloaded and its index changed, sync_textures() updates the materials

Threads: load() / reload() from any thread. update() from the render thread (uses texture bindless indices).

### `ne::render::texture_binding`(struct)

```cpp
struct texture_binding
```

Texture GUID referenced by a material → bindless index (none if not found or failed)

- `guid id` — Texture GUID
- `u32 bindless = rhi::invalid_bindless_index` — Bindless index

### `ne::render::gpu_material`(struct)

```cpp
struct gpu_material
```

Material sent to the GPU (location in the material buffer)

- `static constexpr std::string_view asset_type = "material"` — Asset type name
- `guid id` — Asset GUID
- `asset::material_format::material source = {}` — The values in the file (textures are referenced by GUID)
- `shader::material gpu = {}` — The GPU-side layout (textures are referenced by bindless index)
- `u32 group_flags = 0` — Draw group flags that come from the material (double-sided, cutout)
- `std::vector<texture_asset> textures` — Textures used (held while the material is alive)
- `u64 content_hash = 0` — Hash of values and texture contents (changes on reload)
- `u32 texture_changes = 0` — Number of times texture indices were updated after loading (sync_textures(); content_hash does not change)

### `ne::render::staged_material`(struct)

```cpp
struct staged_material
```

Loaded material (waits for textures to load)

- `guid id` — Asset GUID
- `asset::material_format::material value = {}` — Material values
- `std::vector<texture_asset> textures` — Referenced textures
- `bool textures_requested = false` — Textures requested

### `ne::render::material_assets`(class)

```cpp
class material_assets final : public asset::asset_loader<gpu_material, staged_material>
```

Material assets (sent to the GPU once textures are ready)

- `material_assets( const asset::asset_database& database, job::scheduler& jobs, texture_assets& textures )` — Creates it with the asset list, the job system and the texture assets
- `void sync_textures()` — Puts the new indices of reloaded textures into the materials that use them (revision() advances too). Call after textures.update() and before drawing, on the update() thread (application calls it every frame)

### Functions, constants, type aliases and macros

- `std::vector<guid> material_textures( const asset::material_format::material& material )` — Collects a material's texture GUIDs (no duplicates)
- `shader::material gpu_material_of( const asset::material_format::material& material, std::span<const texture_binding> textures ) noexcept` — GPU form of a material (texture GUIDs to bindless indices; none if not found)
- `u32 material_group_flags( const asset::material_format::material& material ) noexcept` — Material draw mode → draw group flags (shader::draw_group_flag_double_sided / alpha_mask)
- `shader::material default_gpu_material() noexcept` — Material for slots without one (empty with no mesh default, or failed to load): light gray, non-metal, roughness 0.5 (single-sided, opaque)
- `using material_asset = asset::asset<gpu_material>` — Material asset reference

<a id="ne-render-material_preview-h"></a>

## `ne/render/material_preview.h`

View input for material preview (ne.material_preview; the editor's material tab).

```cpp
render::material_preview preview{ .material = gpu_material_of( value, bindings ), .group_flags = material_group_flags( value ),
                                  .textures = loaded };
view.parameters.set( std::move( preview ) );
```

- Draws a sphere of radius 1 at the origin. The camera is the view's (placed outside the sphere)
- Lighting from light_direction (no shadows) and ambient (IBL if environment_lighting exists, otherwise the hemisphere colors of render_view::light)
- textures keeps textures alive until drawing finishes (put the textures of material's bindless indices)

### `ne::render::material_preview`(struct)

```cpp
struct material_preview
```

Material preview view input (material values and textures)

- `shader::material material = {}` — Material to draw with (GPU layout; made with gpu_material_of())
- `u32 group_flags = 0` — material_group_flags() (double-sided, alpha cutout)
- `glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) )` — Direction light travels (world space)
- `glm::vec3 light_illuminance = glm::vec3( 8.0f )` — Illuminance (linear RGB; same as the directional_light default)
- `std::vector<texture_asset> textures` — Textures referenced by the material

<a id="ne-render-mesh_assets-h"></a>

## `ne/render/mesh_assets.h`

Mesh asset loading (mesh_assets): files are read on workers and uploaded to the GPU in the render thread's update().

### `ne::render::staged_mesh`(struct)

```cpp
struct staged_mesh
```

A loaded mesh file (waiting for mesh_assets' finishing)

- `std::vector<std::byte> file` — File content
- `u64 file_hash = 0` — Hash of the file content (computed on the worker)

### `ne::render::mesh_assets`(class)

```cpp
class mesh_assets final : public asset::asset_loader<gpu_mesh, staged_mesh>
```

Mesh assets. Loading follows asset/asset_loader.h: requesting by GUID immediately returns an asset<gpu_mesh> in the loading state, and the file is read and validated on job system workers. GPU buffer creation (upload on the copy queue) happens in update() at the frame boundary, on the thread that uses rhi (the render thread) (in request order; about 64 MiB is uploaded per update()).

Meshes have no materials (only material slot names; the materials to draw come from material_assets).

The same GUID is loaded once and shared by all references. Meshes with no references are freed in update() (freed by rhi's deferred destruction after the GPU finishes using them).

Threads: load() may be called from the game thread and update() from the render thread (the thread that uses rhi). They are serialized by an internal lock (the lock is not held during GPU upload).

- `mesh_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )` — Creates it with a device, the asset list and the job system
- `~mesh_assets()` — Waits for loading jobs and destroys all remaining meshes

### Functions, constants, type aliases and macros

- `using mesh_asset = asset::asset<gpu_mesh>` — Mesh asset reference

<a id="ne-render-mesh_preview-h"></a>

## `ne/render/mesh_preview.h`

View input for mesh preview (ne.mesh_preview; the editor's mesh tab).

```cpp
render::mesh_preview preview{ .mesh = meshes.load( id ), .lod = 0, .mode = mesh_preview_mode::normals };
view.parameters.set( std::move( preview ) );
```

- Draws a mesh in mesh space (at the origin). The camera is the view's. Meshes loading or failed are not drawn (background only)
- Each submesh is drawn with the materials entry of its slot (single-sided culls back faces; cutout ones are cut out). Empty, loading, failed, and slots beyond shader::mesh_preview_max_materials use the default white
- Blend shapes use the weights in morph_weights (target order; default weights if short; up to shader::mesh_preview_max_morph_targets). Skins stay in the bind pose
- Lighting from light_direction (no shadows) and ambient (same as material_preview)

### `ne::render::mesh_preview_mode`(enum)

```cpp
enum class mesh_preview_mode : u32
```

Mesh preview display mode (material, normals, UVs, ...)

- `material` — Draws with materials and lighting
- `normals` — Shows normals as color
- `tangents` — Shows tangents as color
- `uv_checker` — Shows UVs as a checkerboard
- `submeshes` — Use a different color for each submesh
- `lods` — Use a different color for each LOD level
- `bone_weights` — Bone weights (selected_joint; if none, the number of influencing bones)

### `ne::render::mesh_preview`(struct)

```cpp
struct mesh_preview
```

Mesh preview view input

- `mesh_asset mesh` — Mesh
- `std::vector<material_asset> materials` — Materials to draw with (in material slot order)
- `u32 lod = 0` — LOD level to draw (the last level if beyond the level count)
- `mesh_preview_mode mode = mesh_preview_mode::material` — Display mode
- `i32 selected_joint = -1` — Bone shown for bone weights (skin joint index). -1 means none
- `std::vector<float> morph_weights` — Blend shape weights (target order)
- `glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) )` — Direction light travels (world space)
- `glm::vec3 light_illuminance = glm::vec3( 8.0f )` — Illuminance of the light (linear RGB)

<a id="ne-render-outline-h"></a>

## `ne/render/outline.h`

What to highlight with the selection outline (render feature ne.outline). Put in view.parameters. The line appearance (width, color, opacity) is a feature parameter. The editor collects the meshes of the selected entities and their descendants with editor::outline_targets() (ne/editor/selection.h).

### `ne::render::selection_outline`(struct)

```cpp
struct selection_outline
```

Instances highlighted by the selection outline

- `std::vector<entt::entity> entities` — Entities of GPU scene instances (missing ones are skipped)

<a id="ne-render-parameter-h"></a>

## `ne/render/parameter.h`

render_feature parameters (adjustable values).

Features list their member variables with names, types and ranges in parameters():

```cpp
void parameters( parameter_list& list ) override
{
    list.add( "strength", m_strength, 0.0f, 1.0f );
    list.add( "mode", m_mode, mode_names );   // enum; the names correspond to values 0, 1, ...
    list.add( "color", m_color, 0.0f, 1.0f );  // color (linear RGB; string "r,g,b")
}
```

The listed values are read and written as strings or numbers from the render pipeline definition ("<phase> <id> <type> name=value ..."), render_pipeline::set_parameter(), and the editor's pipeline editing. A parameter points directly at a member variable, so do not keep it longer than the feature. Only the render thread (the thread that calls build()) may change the values.

### `ne::render::parameter_type`(enum)

```cpp
enum class parameter_type : u8
```

Parameter type

- `boolean` — Boolean
- `integer` — Integer
- `real` — Real
- `choice` — Named choice (enum)
- `color` — Color (linear RGB; each component has a range)

### `ne::render::parameter`(class)

```cpp
class parameter final
```

One render feature parameter (an adjustable value)

- `std::string_view name() const noexcept` — Name
- `parameter_type type() const noexcept` — Type
- `double min() const noexcept` — Range for integer / real / color (per component) (inclusive). boolean is 0–1, choice is 0 to choice count − 1
- `double max() const noexcept` — Maximum
- `std::span<const std::string_view> choices() const noexcept` — Choices (empty if none)
- `double value() const noexcept` — Read and write as a number (boolean is 0 / 1, choice is the choice index). Out-of-range or non-integer values are errors. color cannot be expressed as one number, so value() is 0 and set_value() is an error (use color() / set_color())
- `result<void> set_value( double number )` — Writes as a number (error if out of range)
- `std::optional<glm::vec3> color() const noexcept` — Read and write color (no value / error if not color; out-of-range components are errors)
- `result<void> set_color( const glm::vec3& rgb )` — Writes as a color
- `std::string to_text() const` — Read and write as a string ("true" / "3" / "0.25" / a choice name / "1,0.5,0" (color))
- `result<void> set_text( std::string_view text )` — Writes as text (choice names, ...)

### `ne::render::parameter_list`(class)

```cpp
class parameter_list final
```

Parameter list (added to by render_feature::parameters())

- `void add( std::string_view name, bool& value )` — Adds a boolean parameter
- `void add( std::string_view name, i32& value, i32 min, i32 max )` — Adds an integer parameter
- `void add( std::string_view name, u32& value, u32 min, u32 max )` — Adds an unsigned integer parameter
- `void add( std::string_view name, float& value, float min, float max )` — Adds a real parameter
- `void add( std::string_view name, glm::vec3& value, float min, float max )` — Adds a color parameter (each component in the range min–max)
- `template <class E> requires std::is_enum_v<E> void add( std::string_view name, E& value, std::span<const std::string_view> names )` — Enum values correspond to names from 0 in order (names must be a static array)
- `parameter* find( std::string_view name ) noexcept` — Finds a parameter by name (nullptr if absent)
- `std::span<parameter> items() noexcept` — Parameters
- `std::span<const parameter> items() const noexcept` — Parameters
- `bool empty() const noexcept` — No parameters

<a id="ne-render-particles-h"></a>

## `ne/render/particles.h`

GPU particles. Spawning, updating and drawing happen on the GPU; the CPU only passes each emitter's "count to spawn this frame" and settings.

- app::particle_module builds particle_frame from the scene's scene::particle_emitter and puts it in the view's parameters.
- State (the particle pool) is held by particle_system (the module holds one, and ne.particles in every view's pipeline uses the same one). Updating happens only once per frame (particle_frame::frame), added to the graph of the first view drawn. Drawing happens per view.
- Particles move in world space or in the emitter's space (particle_space::local; they follow the emitter).
- Depth buffer collision uses the scene_depth of the first view drawn (no hits off screen or where hidden).

GPU layout and passes are in shaders/interop/particles.h

### `ne::render::particle_curve`(class template)

```cpp
template <class T> struct particle_curve
```

A value linearly interpolated between keys over the lifetime fraction (0–1). count is 1–max_particle_curve_keys (particle_system clamps times to 0–1, sorts them ascending and clamps count)

- `u32 count = 1` — Number of keys
- `std::array<float, max_particle_curve_keys> times = {}` — Lifetime fraction of the key
- `std::array<T, max_particle_curve_keys> values = {}` — Key value

### `ne::render::particle_settings`(struct)

```cpp
struct particle_settings
```

Emitter settings. Out-of-range values are corrected by particle_system (max = min if min > max, curves, scattering, ...)

- `u32 capacity = 1000` — Maximum number of particles alive at once
- `particle_shape shape = particle_shape::cone` — Emission shape
- `float radius = 0.1f` — Emission shape radius (m)
- `float angle = 0.44f` — Half angle of the cone shape (radians)
- `glm::vec3 box_size = glm::vec3( 1.0f )` — Size of the box shape (m)
- `float speed_min = 1.0f` — Minimum initial speed (m/s)
- `float speed_max = 2.0f` — Maximum initial speed (m/s)
- `float lifetime_min = 1.0f` — Minimum lifetime (seconds)
- `float lifetime_max = 2.0f` — Maximum lifetime (seconds)
- `glm::vec3 acceleration = glm::vec3( 0.0f )` — Acceleration (world, m/s²; gravity and so on)
- `float drag = 0.0f` — Air resistance (1/s; larger slows down sooner)
- `float noise_strength = 0.0f` — Strength of the curl noise acceleration (m/s²; 0 disables it)
- `float noise_frequency = 0.5f` — Frequency of the curl noise (1/m)
- `float noise_scroll = 0.3f` — Speed at which the curl noise flows over time
- `particle_collision collision = particle_collision::none` — Collision mode (none, depth, plane)
- `float bounce = 0.3f` — Restitution coefficient
- `float friction = 0.1f` — Friction on collision
- `float collision_thickness = 0.5f` — How many meters behind the depth surface count as a hit (m)
- `particle_space space = particle_space::world` — Simulation space
- `particle_curve<float> size = { .count = 1, .times = {}, .values = { 0.1f } }` — Change of size (edge length of the quad, m) over the lifetime
- `particle_curve<glm::vec4> color = { .count = 1, .times = {}, .values = { glm::vec4( 1.0f ) } }` — Change of color (linear RGBA, multiplied by the brightness factor) over the lifetime
- `float rotation_min = 0.0f` — Minimum angle of the quad when emitted (radians)
- `float rotation_max = 0.0f` — Maximum initial rotation (radians)
- `float spin_min = 0.0f` — Minimum rotation speed of the quad (radians/second)
- `float spin_max = 0.0f` — Maximum rotation speed (radians/second)
- `texture_asset texture` — Texture applied to the quad (a soft round dot if empty or not loaded)
- `u32 flipbook_columns = 1` — Number of flipbook columns (frames from dividing the texture vertically and horizontally; 1 × 1 means no flipbook)
- `u32 flipbook_rows = 1` — Number of flipbook rows
- `particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life` — How flipbook frames advance
- `float flipbook_fps = 10.0f` — Flipbook frame rate (frames/second)
- `bool flipbook_random_start = false` — For fps: randomizes the starting frame per particle
- `particle_blend blend = particle_blend::additive` — Blend mode (additive or alpha)
- `float soft_distance = 0.2f` — Width of the fade near the surface behind (m)
- `bool lit = false` — Receives light (sun, shadows, DDGI probes or ambient)
- `float scattering = 0.0f` — When lit: phase function g (−0.9–0.9; positive is brighter against the light)
- `float emission = 0.0f` — When lit: brightness emitted regardless of light (multiplied by color)

### `ne::render::particle_emitter_frame`(struct)

```cpp
struct particle_emitter_frame
```

One emitter for this frame

- `u64 id = 0` — Same value for the same emitter across frames (the app uses the entity)
- `glm::mat4 world = glm::mat4( 1.0f )` — Local-to-world matrix of the emission shape
- `u32 spawn = 0` — Count to emit this frame
- `particle_settings settings` — Settings

### `ne::render::particle_frame`(struct)

```cpp
struct particle_frame
```

Type put in the view's parameters

- `particle_system* system = nullptr` — Particle system
- `u64 frame = 0` — Frame number (a frame with the same value is updated only once)
- `u64 generation = 0` — Scene generation (all particles are cleared when it changes, e.g. when the scene is reloaded)
- `float delta_time = 0.0f` — Scene time advanced this frame (seconds; 0 while paused)
- `float time = 0.0f` — Scene clock (seconds; used to flow the noise)
- `std::span<const particle_emitter_frame> emitters` — Emitters this frame

### `ne::render::particle_pipelines`(struct)

```cpp
struct particle_pipelines
```

Pipelines of the update passes (created and passed by ne.particles; particles_simulate.hlsl)

- `rhi::pipeline_handle begin` — Initialization pipeline
- `rhi::pipeline_handle simulate` — Update pipeline
- `rhi::pipeline_handle emit` — Emission pipeline
- `rhi::pipeline_handle args` — Pipeline that builds draw arguments

### `ne::render::rg_particles`(struct)

```cpp
struct rg_particles
```

What to draw, imported into the view's graph. Additive commands come first, alpha commands after

- `rg_buffer emitters` — Table of interop particle_emitter
- `rg_buffer particles` — Particle buffer
- `rg_buffer alive` — Buffer of alive particle indices
- `rg_buffer commands` — Buffer of draw commands (as particle_draw_command)
- `u32 additive = 0` — Number of additive commands at the start
- `u32 alpha = 0` — Number of alpha commands following the additive ones
- `rg_buffer counters` — particle_counters (sorting reads the alive count)
- `u32 sort_length = 0` — Length of the list used to sort alpha (a power of two; 0 means no sorting)
- `u32 sort_used = 0` — Total of the alpha sections in the sort columns
- `bool lit = false` — Some emitter receives light (drawing sets particle_light)
- `explicit operator bool() const noexcept` — There is something to draw

### `ne::render::particle_statistics`(struct)

```cpp
struct particle_statistics
```

Particle statistics

- `u32 emitters = 0` — Number of emitters
- `u32 capacity = 0` — Total of the emitters' regions (number of particles that can be alive at once)
- `u32 pool = 0` — Pool size (number of particles)
- `u32 spawned = 0` — Count requested to emit this frame
- `u32 resets = 0` — Number of regions rebuilt this frame
- `u64 simulated_frame = 0` — Last updated frame

### `ne::render::particle_system`(class)

```cpp
class particle_system final : non_copyable
```

GPU particle system (holds the particle buffers and adds the update and draw passes)

- `explicit particle_system( rhi::device& device )` — Creates it with a device
- `rg_particles add_passes( render_graph& graph, const particle_frame& frame, const particle_pipelines& pipelines, rg_texture depth )` — If frame has not been updated yet, adds the update passes to graph, then imports and returns what to draw (the state as last updated this frame). depth is this view's scene_depth (for collision; no hits if absent). Empty if there is nothing
- `const particle_statistics& statistics() const noexcept` — Statistics

### Functions, constants, type aliases and macros

- `using particle_shape = scene::particle_shape` — Setting enums use the scene types as is (scene/particle_types.h)
- `using particle_blend = scene::particle_blend` — Particle blend mode
- `using particle_flipbook_mode = scene::particle_flipbook_mode` — How flipbook frames advance
- `using particle_collision = scene::particle_collision` — Particle collision mode
- `using particle_space = scene::particle_space` — Particle simulation space

<a id="ne-render-picking-h"></a>

## `ne/render/picking.h`

Finds what is drawn at a screen point (a GPU scene instance) on the GPU (render feature ne.pick).

```cpp
// put the request in view.parameters (applications put it in frame_packet::parameters; editor::selection_picker does)
view.parameters.set( render::picking{ .requests = requests } );
renderer.render( target, pipeline, view, &outputs );
// a few frames later (after the GPU finishes drawing), render() adds the result to pick_hits in outputs (applications read render_result::outputs)
```

- For each request, the same geometry as the GBuffer (after skin and blend shape deformation) is drawn with a projection that maps just that pixel to a 1×1 target (no jitter), and the nearest instance and depth are read back. No passes are built in frames without requests
- Result entities are looked up through the slot-to-entity table of the requesting frame (copied only in frames with a click). Some may have been destroyed by the time the result arrives, so the receiver checks registry.valid()
- Up to max_pick_requests requests are accepted per frame (the rest return a no-hit result)

### `ne::render::pick_request`(struct)

```cpp
struct pick_request
```

One picking request (a screen point)

- `u64 id = 0` — Number paired with the result (chosen by the requester)
- `glm::vec2 pixel = glm::vec2( 0.0f )` — Point to examine (physical pixels of the output; the top left is the origin)

### `ne::render::pick_hit`(struct)

```cpp
struct pick_hit
```

One picking result (the instance hit)

- `u64 id = 0` — Request number (pick_request::id)
- `entt::entity entity = entt::null` — The entity hit (null if nothing is drawn there)
- `glm::vec3 position = glm::vec3( 0.0f )` — Point hit (world; only when entity is set)

### `ne::render::picking`(struct)

```cpp
struct picking
```

Type put in view.parameters (this frame's requests)

- `std::vector<pick_request> requests` — Requests

### `ne::render::pick_hits`(struct)

```cpp
struct pick_hits
```

Type output in view_outputs (results read back; in request order)

- `std::vector<pick_hit> hits` — Results

### Functions, constants, type aliases and macros

- `inline constexpr u32 max_pick_requests = 8` — Maximum number of requests per frame
- `glm::mat4 pick_matrix( glm::vec2 pixel, glm::vec2 viewport ) noexcept` — Matrix that maps just point pixel of the output to one pixel of [-1, 1] (applied before view_projection; same as gluPickMatrix)

<a id="ne-render-render_feature-h"></a>

## `ne/render/render_feature.h`

render_feature: the unit of rendering functionality (GBuffer, lighting, SSAO, post effects, ...). Built-in and user features are built with this same interface.

- Holds state across frames (pipelines, settings, ...).
- Each frame, build() adds passes to the render graph. Resources are exchanged with other features only through blackboard slots (ne/render/slots.h).
- Adjustable values are listed in parameters() (ne/render/parameter.h).
- Registered in a render_pipeline with a "phase" and an "id". Swapping in a feature with the same id replaces it.

### `ne::render::render_phase`(enum)

```cpp
enum class render_phase : u8
```

Insertion point. build() is called in phase order (registration order within a phase)

- `prepare` — Scene data uploads and similar (runs first)
- `opaque` — Draws opaque objects (GBuffer or forward)
- `after_opaque` — Shadows, SSAO and so on (after opaque objects)
- `lighting` — Lighting
- `after_lighting` — After lighting (sky, background, ...)
- `transparent` — Transparent
- `post_process` — Post-processing
- `output` — Tone mapping, output conversion scene_color → final_output
- `after_output` — UI and similar (after output conversion)
- `compose` — With HDR10: combines scene and UI and encodes into final_output (does nothing for SDR)

### `ne::render::render_phase_set`(class)

```cpp
class render_phase_set
```

Set of phases (the phases a feature type can be placed in; feature_type::phases)

- `constexpr render_phase_set() noexcept = default` — Makes an empty set (containing no phases)
- `constexpr render_phase_set( std::initializer_list<render_phase> phases ) noexcept` — Creates it from a list of phases
- `static constexpr render_phase_set all() noexcept` — All phases
- `constexpr bool contains( render_phase phase ) const noexcept` — Contains the phase
- `constexpr bool empty() const noexcept` — Empty
- `constexpr u16 bits() const noexcept` — Phase bits

### `ne::render::render_camera`(struct)

```cpp
struct render_camera
```

Camera. The projection is assumed to be ne::math::perspective_reversed_z (reversed-Z, infinite far). projection / view_projection include jitter (subpixel offset) and are used for rasterization and for reconstructing positions from its depth. Matrices without jitter (unjittered_*) are used for things that should not shake per frame: motion vectors, history reprojection, shadow cascades, ...

- `glm::mat4 view = glm::mat4( 1.0f )` — View matrix
- `glm::mat4 projection = glm::mat4( 1.0f )` — Projection matrix (with jitter)
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — View × projection (with jitter)
- `glm::mat4 unjittered_projection = glm::mat4( 1.0f )` — Projection matrix without jitter
- `glm::mat4 unjittered_view_projection = glm::mat4( 1.0f )` — View × projection without jitter
- `glm::vec3 position = glm::vec3( 0.0f )` — Camera position
- `glm::vec2 jitter = glm::vec2( 0.0f )` — Jitter (in pixels; right and down are positive; -0.5–0.5)
- `static render_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix ) noexcept` — Computes the rest from view and projection (no jitter)
- `void set_jitter( const glm::vec2& pixels, u32 width, u32 height ) noexcept` — Shifts the image by pixels (in pixels of a width × height output). Only projection and view_projection change
- `glm::vec3 forward() const noexcept` — View direction (world space; -Z in view space)
- `float near_plane() const noexcept` — Near plane distance (projection z = near; distance = near ÷ depth)
- `float vertical_fov() const noexcept` — Vertical field of view (radians; derived from the projection matrix)

### `ne::render::directional_light`(struct)

```cpp
struct directional_light
```

Directional light and constant ambient (used by the default lighting)

- `glm::vec3 direction = glm::normalize( glm::vec3( -0.4f, -1.0f, -0.6f ) )` — Direction light travels (world space)
- `glm::vec3 illuminance = glm::vec3( 8.0f )` — Illuminance (linear RGB)
- `glm::vec3 sky_ambient = glm::vec3( 0.30f, 0.34f, 0.40f )` — Ambient light from above (the sky) (radiance, linear RGB)
- `glm::vec3 ground_ambient = glm::vec3( 0.10f, 0.09f, 0.08f )` — Ambient light from below (the ground) (radiance, linear RGB)

### `ne::render::output_mode`(enum)

```cpp
enum class output_mode : u8
```

Output format (renderer::render() decides it from the swap chain)

- `sdr` — sRGB. 0–1 after tone mapping. UI is drawn over final_output
- `hdr10` — PQ, Rec.2020 (R10G10B10A2). After tone mapping, "1 = paper white" up to peak / paper_white. UI is drawn into ui_overlay and combined in the compose phase

### `ne::render::output_settings`(struct)

```cpp
struct output_settings
```

Brightness when outputting HDR10 (nits). 0 means the monitor's value (filled in by renderer::render()). Not used for SDR

- `float paper_white = 0.0f` — Scene white (1 in tone mapping). 0 means Windows "SDR content brightness"
- `float ui_white = 0.0f` — UI white (UI color #fff). 0 means same as paper_white
- `float peak = 0.0f` — Brightest point. 0 means the monitor's maximum (1000 if unknown)
- `output_mode mode = output_mode::sdr` — Decided by renderer::render()

### `ne::render::lod_settings`(struct)

```cpp
struct lod_settings
```

How LODs are chosen (GPU culling chooses a level per instance; lod_selection in ne/render/indirect_renderer.h)

- `float pixel_error = 1.0f` — Allowed on-screen shape error (physical pixels). Larger uses coarser levels
- `i32 forced = -1` — If 0 or more, fixes everything to this level (debug; clamped to level count − 1)
- `u32 shadow_offset = 1` — Shadow passes add this to the level chosen for the main camera (shadows can be coarser)
- `float fade_time = 0.25f` — When switching levels, dither-blend with the previous level for this many seconds (0 switches immediately; shadows do not blend)
- `bool keep_state = true` — Store the chosen level and fade progress in the GPU scene. When drawing the same scene in several views, set false for all but one (only one set is stored; views with false choose levels with their own camera and do not fade)

### `ne::render::view_parameters`(class)

```cpp
class view_parameters
```

Per-feature parameters (looked up by type). A feature puts its parameter type in a header and reads it in build() with view.parameters.get<type>() (default values if not set). The view's creator sets it with set(). Adding features does not change the render_view type

```cpp
view.parameters.set( render::lod_settings{ .pixel_error = 2.0f } );
const render::lod_settings& lod = view.parameters.get<render::lod_settings>();
```

- `template<class T> void set( T value )` — Sets a parameter of type T
- `template<class T> void share( std::shared_ptr<const T> value )` — Sets an already built value without copying (for callers passing the same large value every frame; rebuilt only when changed)
- `template<class T> const T* find() const noexcept` — Parameter of type T (nullptr if absent)
- `template<class T> const T& get() const noexcept` — Parameter of type T (stops if absent)
- `std::size_t size() const noexcept` — Number of parameters

### `ne::render::still_view`(struct)

```cpp
struct still_view
```

Mark put in a view's parameters: a view drawn only once (environment map capture, ...). Temporal features (ne.taa) use neither jitter nor history and do not set temporal_accumulation (other features draw at the quality assumed without accumulation)

### `ne::render::view_outputs`(class)

```cpp
class view_outputs
```

Results produced by features (looked up by type; the output side of view_parameters). The view's drawer passes it to renderer::render() and reads it after drawing. A feature puts its result type in a header and appends to outputs.get<type>() in publish(). The reader clear()s it

```cpp
renderer.render( target, pipeline, view, &outputs );
if( render::pick_hits* hits = outputs.find<render::pick_hits>() ) { ... }
outputs.clear();
```

- `template<class T> T& get()` — Result of T (created with default values if absent)
- `template<class T> T* find() noexcept` — Result of type T (nullptr if absent)
- `template<class T> const T* find() const noexcept` — Result of type T (nullptr if absent)
- `void clear() noexcept` — Clears
- `bool empty() const noexcept` — No results

### `ne::render::scene_source`(struct)

```cpp
struct scene_source
```

Scene to draw (GPU scene and GPU-driven rendering). Put in render_view::parameters. Without it, scene-drawing features (ne.scene_upload, ne.gbuffer, ne.directional_shadows) do nothing

- `gpu_scene* scene = nullptr` — The resident render scene to draw
- `indirect_renderer* indirect = nullptr` — GPU-driven rendering (culling and indirect drawing). Without it, no shadows or culling
- `u32 lod_slot = 0` — LOD state slot (per view; gpu_scene::lod_slot_for())
- `bool deform = true` — Compute deformation (skinning and blend shapes) in this view. When drawing several views in a frame, set true only for the first, and later views read its result (decided by the render loop of app::run())

### `ne::render::render_view`(struct)

```cpp
struct render_view
```

What is needed to draw one view (a per-frame snapshot). Holds only common things every feature uses; per-feature things (scene, UI, LOD, HDR brightness, ...) go in parameters

- `render_camera camera` — Camera
- `directional_light light` — Directional light
- `std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f }` — Color where nothing is drawn (linear RGBA)
- `float time = 0.0f` — Scene time (seconds; used for time-driven effects)
- `float delta_time = 0.0f` — Time since the previous frame (seconds; used for auto-exposure adaptation, etc.)
- `view_parameters parameters` — Per-feature parameters: scene_source (scene to draw), output_settings (HDR10 brightness; mode and zero values are decided and reset by renderer::render()), lod_settings (LOD selection), ui::ui_overlay and ui::world_ui_panels (ne.ui; ne/ui/render_feature.h), ...
- `u32 width = 0` — Set by renderer::render(): output size
- `u32 height = 0` — Height to draw (pixels)
- `render_camera previous_camera` — Previous frame's camera (same as camera at first and after reset_history())
- `bool history_reset = false` — First frame and after reset_history(): do not use previous frame results
- `u64 frame_index = 0` — Number of frames drawn by this view (0 at first)
- `bool temporal_accumulation = false` — Set by features in prepare_view(): there is a feature that blends with previous frames (TAA). Noise may change per frame

### `ne::render::graphics_shaders`(struct)

```cpp
struct graphics_shaders
```

A vertex and pixel shader pair. Held by features that recreate pipelines (per output format, on depth bias changes, ...)

- `std::vector<std::byte> vertex` — Vertex shader (DXIL)
- `std::vector<std::byte> pixel` — Pixel shader (DXIL; if empty, only depth is written)
- `result<rhi::unique_pipeline> create_pipeline( rhi::device& device, rhi::graphics_pipeline_desc desc ) const` — Creates a pipeline with desc's shaders set to this pair (put everything except shaders in desc)

### `ne::render::feature_context`(struct)

```cpp
struct feature_context
```

What is passed when creating a feature

- `rhi::device& device` — GPU device
- `std::filesystem::path shader_directory` — Folder of compiled shaders (normally <executable folder>/shaders)
- `job::scheduler* jobs = nullptr` — For running heavy CPU work in the background (if absent, features process it inline)
- `std::shared_ptr<shared_resources> shared = std::make_shared<shared_resources>()` — A place for resources shared between features. Features of pipelines given the same one use a single instance (the runtime passes one to all pipelines; if omitted, sharing is only between this context and its copies)
- `result<std::vector<std::byte>> load_shader( std::string_view name ) const` — Reads <shader_directory>/<name>.cso (name example: "ne.lighting.cs")
- `result<graphics_shaders> load_graphics_shaders( std::string_view vertex, std::string_view pixel = {} ) const` — Reads a vertex shader and a pixel shader. Omitting pixel reads only the vertex shader
- `result<rhi::unique_pipeline> create_compute_pipeline( std::string_view shader_name ) const` — Pipeline of one compute shader. The debug name is the shader name
- `result<rhi::unique_pipeline> create_graphics_pipeline( std::string_view vertex, std::string_view pixel, const rhi::graphics_pipeline_desc& desc ) const`

  Graphics pipeline. Shaders are specified by name; put everything else in desc

  ```cpp
  context.create_graphics_pipeline( "ne.gbuffer.vs", "ne.gbuffer.ps", { .render_target_formats = { ... }, ... } )
  ```

- `result<shared_texture> brdf_lut() const` — BRDF table for specular ambient (one shared instance; loaded when first needed)

### `ne::render::render_feature`(class)

```cpp
class render_feature
```

Base of render features. build() adds passes to the render graph

- `virtual void prepare_view( render_view& )` — Called every frame before build() of all features. May change the view (TAA adds jitter to the camera, etc.). The changed view is passed to build() of all features
- `virtual void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) = 0` — Called every frame. Adds passes to the graph and reads and writes blackboard slots. Called after device::begin_frame() (the GPU has finished the frame that last used this frame number), so per-frame upload heap regions (frame_number() % frames_in_flight) may be written here
- `virtual void build_depth( render_graph&, rg_blackboard&, const render_view& )` — Depth prepass: only for features in the opaque phase, called every frame before any opaque feature's build() (in registration order). It adds depth only to scene_depth (created by ne.gbuffer). In build(), only pixels with equal depth are drawn to the GBuffer (hidden pixels are not shaded, whether drawn earlier or later). Features without a prepass also write depth in build()
- `virtual void publish( view_outputs& )` — Called after build() of all features (only when view_outputs is passed to renderer::render()). Appends results to outputs
- `virtual void publish_frame( view_outputs& )` — Called once at the end of the frame (regardless of which views were drawn; app::render_result::frame_outputs). Appends results of work that finishes in a frame after the requesting view (readbacks, ...)
- `virtual bool waiting() const` — There is unfinished work (readbacks, ...). The render thread keeps running frames even with nothing to draw (until it reaches publish_frame())
- `virtual void parameters( parameter_list& )` — Lists adjustable values (none by default). Changed values are used from the next build()
- `virtual void parameters_changed()` — Called after values are changed with render_pipeline::set_parameter() (also for definition values at creation). Rebuild things derived from values (pipelines per sample count, ...) here, and keep build() for drawing only (render thread; pipelines used by the previous frame's GPU may be released: rhi waits for the GPU before destroying them)

### Functions, constants, type aliases and macros

- `inline constexpr u32 render_phase_count = 10` — Number of phases
- `std::string_view to_string( render_phase phase ) noexcept` — Phase name
- `std::optional<render_phase> parse_render_phase( std::string_view text ) noexcept` — Phase by name (nullopt if absent)

<a id="ne-render-render_graph-h"></a>

## `ne/render/render_graph.h`

Render graph. Builds one frame of rendering as declarations of "passes" and "resources", and automatically removes unneeded passes, allocates temporary resources, inserts barriers, and begins and ends render passes.

Usage (every frame):

```cpp
graph.reset();
rg_texture color = ...;
struct pass_data { rg_texture color; };
graph.add_pass<pass_data>( "forward", queue_type::graphics,
    [ & ]( rg_builder& builder, pass_data& data ) {            // declaration (called immediately)
        data.color = builder.create_texture( "scene_color", { width, height, rhi::format::r16g16b16a16_float } );
        builder.color_target( data.color, rhi::load_op::clear );
        builder.depth_target( depth, { .load = rhi::load_op::clear } );
    },
    [ = ]( const pass_data& data, rg_context& context ) {     // recording (called during execute())
        context.commands().set_pipeline( pipeline );
        ...
    } );
if( graph.compile() ) graph.execute( commands );
```

Rules:

- setup is called once immediately. The execute lambda and pass_data live in the frame arena and are destroyed by reset(). The execute lambda must not capture stack variables by reference (capture by value, or pointers to things that outlive the frame).
- The first access to a temporary resource (create_texture / create_buffer) must be a write (its contents are undefined). For color and depth targets, use load_op::clear or discard.
- Within one pass, do not mix writes and other kinds of access to the same resource.
- Passes that write nothing that is an imported resource or read by a remaining pass are removed (side_effect() prevents removal).

Scope of the implementation:

- Passes are recorded in declaration order (not reordered). async_compute passes are recorded on the compute queue, and submission and GPU waits happen only where there are cross-queue dependencies. If the graphics queue has no pass it could run in the meantime, async_compute passes run on the graphics queue too (nothing would overlap, and handing work between queues costs time).
- Temporary resources are allocated from a pool; those with non-overlapping lifetimes reuse instances or are placed in the same GPU memory (aliasing).
- Barriers are legacy ResourceBarriers. Consecutive reads on the same queue are merged into one transition.
- GPU time is measured per pass (pass_timings()).

### `ne::render::queue_type`(enum)

```cpp
enum class queue_type : u8
```

Queue a pass runs on

- `graphics` — Runs in order on the graphics queue (both drawing and compute dispatch allowed)
- `async_compute` — Runs on the compute queue alongside graphics-queue passes (no render targets). Runs in order on the graphics queue when there is no graphics pass to run alongside, or with set_async_compute( false )

### `ne::render::rg_access`(enum)

```cpp
enum class rg_access : u8
```

How a pass uses a resource

- `shader_read` — Read SRV (all shader stages)
- `indirect_argument` — Indirect draw arguments
- `index_buffer` — Index buffer
- `copy_source` — Copy source
- `depth_read` — Only read as a depth target (depth_read state)
- `acceleration_structure_read` — Read an acceleration structure with rays (RayQuery), or read as a BLAS when building a TLAS
- `resolve_source` — Read an MSAA texture with resolve() (textures only)
- `render_target` — Write
- `depth_write` — Depth write
- `unordered_access` — Read and written as a UAV
- `copy_dest` — Copy destination
- `acceleration_structure_build` — Build an acceleration structure (destination of build_blas / build_tlas)
- `resolve_dest` — Destination of resolve() (single-sample textures only)

### `ne::render::rg_texture`(struct)

```cpp
struct rg_texture
```

Render graph texture

- `static constexpr u32 invalid = 0xFFFFFFFFu` — Invalid index
- `u32 index = invalid` — Index within the graph
- `explicit operator bool() const noexcept` — Valid (refers to a texture in the graph)

### `ne::render::rg_buffer`(struct)

```cpp
struct rg_buffer
```

Render graph buffer

- `static constexpr u32 invalid = 0xFFFFFFFFu` — Invalid index
- `u32 index = invalid` — Index within the graph
- `explicit operator bool() const noexcept` — Valid (refers to a buffer in the graph)

### `ne::render::rg_acceleration_structure`(struct)

```cpp
struct rg_acceleration_structure
```

Acceleration structure (imported only; the owner keeps the instance). No state transitions; UAV barriers are inserted for reading after building and for rebuilding

- `static constexpr u32 invalid = 0xFFFFFFFFu` — Invalid index
- `u32 index = invalid` — Index within the graph
- `explicit operator bool() const noexcept` — Valid (refers to an acceleration structure in the graph)

### `ne::render::rg_texture_desc`(struct)

```cpp
struct rg_texture_desc
```

How to create a temporary texture

- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `rhi::format format = rhi::format::unknown` — Format
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — Clear color (a value that makes render target clears faster)
- `float clear_depth = 0.0f` — Clear depth
- `u32 array_size = 1` — Number of array elements (2 or more makes a texture array; depth only)
- `u32 mip_levels = 1` — 2 or more adds mips (only color textures written via UAV; passes read and write all mips together)
- `u32 sample_count = 1` — Samples per pixel (MSAA: 1 / 2 / 4 / 8). 2 or more can be used as targets (color_target / depth_target), resolve_source and shader_read (not UAV or copies). If an average is enough use add_resolve_pass() (resolve_source and a single-sample resolve_dest); to read per sample, shader_read it and Load Texture2DMS g_ms_textures[ rg_context::bindless() ] in the shader

### `ne::render::rg_color_target`(struct)

```cpp
struct rg_color_target
```

How a color target is used (rg_builder::color_target())

- `rhi::load_op load = rhi::load_op::load` — How to treat the contents at the start
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — Clear color
- `bool raw_view = false` — Write through a view without sRGB conversion (back buffers only; rhi::color_attachment::raw_view)

### `ne::render::rg_depth_target`(struct)

```cpp
struct rg_depth_target
```

How a depth target is used (rg_builder::depth_target())

- `rhi::load_op load = rhi::load_op::load` — How to treat the contents at the start
- `float clear_depth = 0.0f` — Depth clear value (reversed-Z, so 0, meaning far, is usual)
- `bool read_only = false` — Use depth_read (it can also be read as an SRV in the same pass; load_op::load only)
- `u32 array_slice = 0` — For a texture array, the slice to draw (load_op also applies only to that slice)

### `ne::render::rg_buffer_desc`(struct)

```cpp
struct rg_buffer_desc
```

How to create a temporary buffer

- `u64 size = 0` — Size of the buffer (bytes, multiple of 4)

### `ne::render::rg_resource_pool`(class)

```cpp
class rg_resource_pool final : non_copyable
```

Pool of temporary resource instances. Reused across frames; those unused for a while are freed. Keep it alive longer than render_graph

- `explicit rg_resource_pool( rhi::device& device )` — Creates it with a device
- `void set_max_idle_frames( u32 frames ) noexcept` — Changes the number of unused frames before freeing
- `u32 texture_count() const noexcept` — Current number of textures

### `ne::render::rg_context`(class)

```cpp
class rg_context final : non_copyable
```

What is passed to the execute lambda

- `rhi::command_context& commands() noexcept` — Command recording
- `rhi::device& device() noexcept` — GPU device
- `const rg_texture_desc& desc( rg_texture graph_texture ) const` — How the texture was created
- `const rg_buffer_desc& desc( rg_buffer graph_buffer ) const` — How to create a buffer
- `rhi::texture_handle texture( rg_texture graph_texture ) const noexcept` — Instance (an invalid handle for back buffers)
- `rhi::buffer_handle buffer( rg_buffer graph_buffer ) const noexcept` — Buffer instance
- `rhi::acceleration_structure_handle acceleration_structure( rg_acceleration_structure structure ) const noexcept` — Acceleration structure instance
- `u32 bindless( rg_texture graph_texture ) const noexcept` — Bindless index (Texture2D g_textures[] / ByteAddressBuffer g_buffers[] / RaytracingAccelerationStructure g_acceleration_structures[]; TLAS only for acceleration structures). The back buffer can be read too (no sRGB conversion, so it returns the sRGB values as is)
- `u32 bindless( rg_buffer graph_buffer ) const noexcept` — Bindless index of a buffer
- `u32 bindless( rg_acceleration_structure structure ) const noexcept` — Bindless index of an acceleration structure
- `rhi::unordered_access_view uav( rg_texture graph_texture, u32 mip = 0 ) const noexcept` — Form passed to set_unordered_access()
- `rhi::unordered_access_view uav( rg_buffer graph_buffer ) const noexcept` — UAV of a buffer

### `ne::render::rg_builder`(class)

```cpp
class rg_builder final : non_copyable
```

What is passed to the setup lambda. Declares the resources this pass uses

- `rg_texture create_texture( std::string_view name, const rg_texture_desc& texture_desc )` — Creates a temporary texture
- `rg_buffer create_buffer( std::string_view name, const rg_buffer_desc& buffer_desc )` — Creates a temporary buffer
- `rg_texture read( rg_texture texture, rg_access access = rg_access::shader_read )` — Reads a texture
- `rg_texture write( rg_texture texture, rg_access access = rg_access::unordered_access )` — Writes a texture
- `rg_buffer read( rg_buffer buffer, rg_access access = rg_access::shader_read )` — Reads a buffer
- `rg_buffer write( rg_buffer buffer, rg_access access = rg_access::unordered_access )` — Writes a buffer
- `rg_acceleration_structure read( rg_acceleration_structure structure )` — Acceleration structures: read is acceleration_structure_read, write is acceleration_structure_build. Build inputs (vertices, indices, instance arrays) are buffer shader_read; scratch is unordered_access
- `rg_acceleration_structure write( rg_acceleration_structure structure )` — Builds (writes) an acceleration structure
- `void color_target( rg_texture texture, rhi::load_op load = rhi::load_op::load, const std::array<float, 4>& clear_color = { 0.0f, 0.0f, 0.0f, 0.0f } )` — Color targets (SV_Target0, 1, ... in call order). Treated as render_target writes
- `void color_target( rg_texture texture, const rg_color_target& target )` — Makes it a color target
- `void depth_target( rg_texture texture, const rg_depth_target& target = {} )` — Depth target (rg_depth_target specifies the load behavior, read-only, and texture array slice)
- `void side_effect() noexcept` — Not removed even if its output is unused
- `const rg_texture_desc& desc( rg_texture texture ) const` — How the texture was created
- `const rg_buffer_desc& desc( rg_buffer buffer ) const` — How to create a buffer

### `ne::render::rg_statistics`(struct)

```cpp
struct rg_statistics
```

Graph statistics

- `u32 passes = 0` — Number of passes
- `u32 culled_passes = 0` — Number of removed passes
- `u32 transient_textures = 0` — Number of temporary textures
- `u32 transient_buffers = 0` — Number of temporary buffers
- `u32 barriers = 0` — Number of barriers
- `u32 queue_waits = 0` — Number of waits between queues
- `u32 async_passes = 0` — Number of passes run on the compute queue
- `u32 aliasing_barriers = 0` — Number of aliasing barriers
- `u64 aliased_memory = 0` — Memory of transient resources overlapped by aliasing (bytes)
- `u64 unaliased_memory = 0` — Memory if the same resources were placed without aliasing (bytes)
- `bool reused_plan = false` — compile() reused the previous frame's result (set_plan_cache())

### `ne::render::rg_texture_history`(struct)

```cpp
struct rg_texture_history
```

Texture whose contents persist across frames (render_graph::history_texture()). Two textures are used alternately

- `rg_texture previous` — What was written as current in the previous frame (read only)
- `rg_texture current` — What is written this frame (next frame's previous)
- `bool valid = false` — previous holds the contents of the previous frame

### `ne::render::rg_persistent_texture`(struct)

```cpp
struct rg_persistent_texture
```

One texture whose contents persist across frames (render_graph::persistent_texture()). Kept in use while rewriting only parts

- `rg_texture texture` — Texture
- `bool valid = false` — The contents up to the previous frame are present (if false, the contents are undefined)
- `u64 writes = 0` — Number of frames the contents survived (increments when a writing pass actually runs; lets the next frame tell that a frame that should have written was discarded by a compile failure, etc.)

### `ne::render::rg_persistent_content`(class)

```cpp
class rg_persistent_content
```

Whether you still hold the contents of a persistent_texture() as your own writes (tables and shadow maps reused across frames). Call wrote() in the frame you added the writing pass. holds() is true if that pass actually ran (writes increased by 1) and was not discarded afterwards by recreation or invalidate_history() (false if the frame that should have written was lost to a compile() failure, etc.)

- `bool holds( const rg_persistent_texture& texture ) const noexcept` — Still holds the contents
- `void wrote( const rg_persistent_texture& texture ) noexcept` — Remembers that it wrote

### `ne::render::rg_persistent_buffer`(struct)

```cpp
struct rg_persistent_buffer
```

Buffer whose contents persist across frames (render_graph::persistent_buffer()). One buffer read and written continuously

- `rg_buffer buffer` — Buffers
- `bool valid = false` — The previous frame's contents are present (if false, the contents are undefined)

### `ne::render::rg_pass_timing`(struct)

```cpp
struct rg_pass_timing
```

GPU time of a pass (render_graph::pass_timings())

- `std::string name` — Pass name
- `std::string scope` — ID of the feature that added the pass
- `queue_type queue = queue_type::graphics` — The queue the pass actually ran on
- `float milliseconds = 0.0f` — GPU time of the pass (milliseconds; includes the barriers before the pass)
- `float start_ms = 0.0f` — Time it started on the GPU (milliseconds; the first pass of this graph is 0). Comparable across queues (shows compute overlap)

### `ne::render::rg_resource_info`(struct)

```cpp
struct rg_resource_info
```

Description of the built graph (render_graph::describe(); the editor shows tables of passes and resources)

- `std::string name` — Resource name
- `bool imported = false` — Imported from outside (resources that persist across frames, back buffers, ...)
- `bool texture = true` — A texture (false means a buffer or acceleration structure)

### `ne::render::rg_pass_info`(struct)

```cpp
struct rg_pass_info
```

Pass description

- `std::string name` — Pass name
- `std::string scope` — ID of the feature that added the pass
- `queue_type queue = queue_type::graphics` — The queue the pass actually runs on (decided after compile())
- `bool culled = false` — Removed because its output is unused
- `std::vector<u32> reads` — Index into rg_description::resources (no duplicates)
- `std::vector<u32> writes` — Indices of written resources

### `ne::render::rg_description`(struct)

```cpp
struct rg_description
```

Description of the built graph

- `std::vector<rg_pass_info> passes` — Passes (in the order added)
- `std::vector<rg_resource_info> resources` — Resources

### `ne::render::render_graph`(class)

```cpp
class render_graph final : non_copyable
```

Render graph: builds one frame of rendering as declarations of passes and resources

- `render_graph( rhi::device& rhi_device, rg_resource_pool& pool )` — Creates it with a device and a temporary resource pool
- `void reset()` — Starts a new frame's graph (discards the previous frame's declarations and arena)
- `rg_texture import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current, rhi::resource_state final_state )` — Imports an external resource. current is the current state, final_state is the state restored at the end of execute(). Importing the same instance twice returns the same handle
- `rg_buffer import_buffer( std::string_view debug_name, rhi::buffer_handle buffer, rhi::resource_state current = rhi::resource_state::common )` — Buffers return to common at the start of each frame, so normally current = common
- `rg_texture import_back_buffer( std::string_view debug_name, rhi::swap_chain& target )` — The swap chain's current back buffer (returned to the present state at the end)
- `bool is_back_buffer( rg_texture texture ) const noexcept` — texture is a back buffer (the view without sRGB conversion, rg_color_target::raw_view, can be used)
- `rg_acceleration_structure import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure )` — Acceleration structure (always in RAYTRACING_ACCELERATION_STRUCTURE state, so no state is passed)
- `rg_texture_history history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage = rhi::texture_usage::shader_resource | rhi::texture_usage::unordered_access )` — A resource whose contents persist across frames. The pool owns the object, keyed by "the current scope (feature id) + name". The graph remembers its GPU state (textures return to shader_resource and buffers to common at the end of the frame). valid becomes false when: it is used for the first time, it was recreated because desc or usage changed, or in an invalidate_history() frame. The contents are kept only in frames where a writing pass ran in execute() (in frames where compile() failed or the writing pass was culled, the previous state stays). Resources unused for max_idle_frames are discarded. Because the previous contents are kept, it is not subject to aliasing. It cannot be called twice with the same name in one frame. Drawing two views in one frame with the same graph uses the same object (it is not separated per view)
- `rg_persistent_texture persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage = rhi::texture_usage::shader_resource | rhi::texture_usage::unordered_access )` — One texture read and written continuously (unwritten parts keep previous contents). usage can include target uses (depth_stencil, ...)
- `rg_persistent_buffer persistent_buffer( std::string_view debug_name, const rg_buffer_desc& buffer_desc )` — usage is shader_resource | unordered_access
- `void invalidate_history() noexcept` — Do not use previous contents this frame (sets valid to false; call when the renderer switches cameras = view.history_reset)
- `template <class Data, class Setup, class Execute> const Data& add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn )` — Adds a pass (setup is called immediately, execute during execute())
- `rg_texture add_resolve_pass( std::string_view debug_name, rg_texture source )` — Adds a pass (graphics queue) that averages the samples of MSAA texture source into a new single-sample texture (temporary texture name name; pass name also name) and returns that texture. Size and format match source
- `const rg_texture_desc& desc( rg_texture texture ) const` — Returned references become invalid when resources are added (imported or created), so take them by value if used afterwards
- `const rg_buffer_desc& desc( rg_buffer buffer ) const` — How to create a buffer
- `std::string_view name( rg_texture texture ) const` — Texture name
- `void set_scope( std::string_view scope_name )` — Name prefixed to error messages (the render pipeline sets the feature id)
- `std::string_view scope() const noexcept` — Current name prefix (feature id)
- `void error( std::string_view message )` — Records a declaration error (compile() will fail)
- `result<void> compile()` — Removes unneeded passes, validates, allocates temporary resources and plans barriers (reuses the previous result if the declarations match the previous frame)
- `void execute( rhi::command_context& commands )` — Records. Call once after compile() succeeds. commands is the graphics command list (from begin_frame()). Async compute passes are recorded on the device's compute queue and may be submitted mid-frame (device::submit) for cross-queue synchronization
- `void set_view_constants( const shader::view_constants& constants )` — This view's common constants (b2; shader::view_constants). execute() sets them once each on the graphics and compute lists (the renderer sets them per view; not set if not given). Cleared by reset()
- `void set_async_compute( bool enabled ) noexcept` — Whether queue_type::async_compute passes run on the compute queue when they can overlap graphics passes (if false, they always run in order on the graphics queue). Takes effect from the next compile()
- `void set_aliasing( bool enabled ) noexcept` — Whether temporary resources with non-overlapping lifetimes are placed in the same GPU memory (memory aliasing). Applies to resources used on only one queue that need no initialization (render targets and depth are cleared or discarded first)
- `void set_plan_cache( bool enabled ) noexcept` — Whether to reuse compile() results (pass removal, state transitions, aliasing placement, temporary resource instances) when declarations match the previous frame (reused by default). Compared: pass order and queues, accesses, temporary resource definitions, graph settings. Frames where pool instances were added or discarded rebuild. false rebuilds every frame
- `void set_pass_timing( bool enabled ) noexcept` — Whether to measure GPU time per pass (measured by default). Takes effect from the next execute()
- `std::span<const rg_pass_timing> pass_timings() const noexcept` — GPU time per pass for the latest frame whose GPU completion has been waited for (rhi::frames_in_flight frames ago), in recording order. Passes on different queues run in parallel, so the sum does not match the frame time. Updated by execute()
- `const rg_statistics& statistics() const noexcept` — Statistics
- `rg_description describe() const` — Passes and resources of the current frame (until the next reset(); queues and removal are decided after compile())
- `frame_arena& arena() noexcept` — Memory that lives only for the frame (discarded by reset())
- `std::string_view numbered_name( std::string_view prefix, u32 number )` — Name "prefix + number" (written to arena; builds names for passes and resources created every frame without heap allocation)
- `rhi::device& device() noexcept` — GPU device

### Functions, constants, type aliases and macros

- `constexpr bool is_write( rg_access access ) noexcept` — Write access
- `float frame_span_ms( std::span<const rg_pass_timing> timings ) noexcept` — Total GPU time of one frame (from the start of the first pass to the end of the last; milliseconds; 0 if empty)
- `std::size_t median_frame( std::span<const std::vector<rg_pass_timing>> frames )` — Index of the frame with the median total time among several frames (for an even count, the lower middle; 0 if empty)
- `template <class Data, class Setup, class Execute> const Data& render_graph::add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn )` — Adds a pass (definition)

<a id="ne-render-render_pipeline-h"></a>

## `ne/render/render_pipeline.h`

Render pipeline: the definition of "which render_features, in which phase, in what order, with what settings", and its instance.

- render_pipeline_desc is data that can be saved and loaded (edited in the editor). One line is one feature:

```cpp
    <phase> <id> <type> [<parameter>=<value> ...]
    Example: "output tonemap ne.tonemap mode=neutral bloom_strength=0.05"
From '#' to the end of the line is a comment.
```

- Type names are instantiated through the factories registered in feature_registry. Register only the features you use (ne/render/builtin_features.h).
- Replace with replace( id, type ). Built-in features can be swapped with the same mechanism.
- Parameters are those listed by render_feature::parameters(). Only explicitly set ones remain in the definition.

render_pipeline is used from the render thread.

### `ne::render::render_pipeline_desc`(struct)

```cpp
struct render_pipeline_desc
```

Render pipeline definition (feature list and settings; can be saved as text)

#### `parameter_setting`(struct)

```cpp
struct parameter_setting
```

One parameter setting

- `std::string name` — Parameter name
- `std::string value` — Value (text)

#### `entry`(struct)

```cpp
struct entry
```

One feature (phase, id, type, parameters)

- `render_phase phase = render_phase::opaque` — Phase
- `std::string id` — Feature id (unique within the configuration; used to refer to it when replacing)
- `std::string type` — Name of the feature type (the name registered with feature_registry)
- `std::vector<parameter_setting> parameters` — Parameter settings

- `std::vector<entry> entries` — Feature list
- `std::string to_text() const` — Converts to text
- `static result<render_pipeline_desc> parse( std::string_view text )` — Reads text

### `ne::render::feature_parameter_info`(struct)

```cpp
struct feature_parameter_info
```

Description of features and parameters (the editor receives it from the render thread; render_pipeline::describe())

- `std::string name` — Parameter name
- `parameter_type type = parameter_type::real` — Type
- `double min = 0.0` — Minimum
- `double max = 0.0` — Maximum
- `std::vector<std::string> choices` — Choices for parameter_type::choice
- `std::string value` — The current value (text; parameter::to_text())
- `bool set = false` — Written in the definition (not left at the default)

### `ne::render::feature_info`(struct)

```cpp
struct feature_info
```

Feature description

- `render_phase phase = render_phase::opaque` — Phase
- `std::string id` — id
- `std::string type` — Kind
- `std::vector<feature_parameter_info> parameters` — Parameters

### `ne::render::feature_type`(struct)

```cpp
struct feature_type
```

Feature type: a name, a factory and the phases it can be placed in. Built-in features are in ne/render/builtin_features.h, UI in ne/ui/render_feature.h. Only registered types end up in the executable (code of unregistered features is not referenced anywhere). phases are the phases it can be placed in (the editor shows it only under those phases' "+"; placing it in another phase warns when the pipeline is built)

- `using create_function = result<std::unique_ptr<render_feature>> ( * )( const feature_context& )` — Function that creates a feature
- `std::string_view name` — Type name written in definitions (e.g. "ne.lighting")
- `create_function create = nullptr` — Factory function
- `render_phase_set phases = render_phase_set::all()` — Allowed phases

### `ne::render::feature_type_info`(struct)

```cpp
struct feature_type_info
```

Registered type names and allowed phases (for the editor; app::pipeline_report::types)

- `std::string name` — Type name
- `render_phase_set phases = render_phase_set::all()` — Allowed phases

### `ne::render::feature_registry`(class)

```cpp
class feature_registry final
```

Feature type name → factory and allowed phases

- `using factory = std::function<result<std::unique_ptr<render_feature>>( const feature_context& )>` — Function that creates a feature
- `void add( std::string type, factory factory_fn, render_phase_set allowed = render_phase_set::all() )` — The same name replaces the factory and phases. Omitting phases allows any phase
- `void add( const feature_type& type )` — Registers a type
- `bool contains( std::string_view type ) const noexcept` — The type is registered
- `result<std::unique_ptr<render_feature>> create( std::string_view type, const feature_context& context ) const` — Creates a feature of the type
- `std::vector<std::string> types() const` — Registered type names
- `std::vector<feature_type_info> type_infos() const` — Registered type names and allowed phases
- `render_phase_set phases( std::string_view type ) const noexcept` — Phases where that type can be placed (any phase if not registered)

### `ne::render::render_pipeline`(class)

```cpp
class render_pipeline final : non_copyable
```

Render pipeline: holds feature instances in order (render thread)

- `static result<std::unique_ptr<render_pipeline>> create( const render_pipeline_desc& pipeline_desc, const feature_registry& registry, const feature_context& context )` — Creates it from a definition
- `result<void> add( render_phase phase, std::string_view id, std::string_view type )` — Adds a feature (fails if the same id exists). Goes last within its phase
- `result<void> replace( std::string_view id, std::string_view type )` — Replaces feature id with a feature of another type (parameters become the new feature's defaults)
- `static constexpr std::string_view code_type = "(code)"` — Inserts a feature built in code, outside the definition (replaces if the id matches; describe() shows it with type code_type)
- `void set( render_phase phase, std::string_view id, std::unique_ptr<render_feature> feature )` — Places feature id (replaces if the same id exists)
- `bool remove( std::string_view id )` — Removes feature id
- `result<void> set_parameter( std::string_view id, std::string_view name, std::string_view value )` — Sets a parameter of feature id from a string (also kept in the definition)
- `parameter_list parameters( std::string_view id )` — Parameter list of feature id (for the editor; values changed directly are not kept in the definition). Empty if id does not exist
- `render_feature* find( std::string_view id ) noexcept` — Feature id (nullptr if absent)
- `bool has_phase( render_phase phase ) const noexcept` — There is at least one feature in that phase
- `bool has_type( std::string_view type ) const noexcept` — There is a feature of the type
- `const render_pipeline_desc& desc() const noexcept` — Current definition
- `std::vector<feature_info> describe()` — Features in phase order, with current parameter values and ranges (for the editor; includes features inserted with set())
- `void prepare_view( render_view& view )` — Calls each feature's prepare_view() in phase order
- `void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view )` — Calls each feature's build() in phase order (sets the id as the graph scope). Before the first opaque feature, calls build_depth() (the depth prepass) of the opaque features in registration order
- `void publish( view_outputs& outputs )` — Appends feature results to outputs
- `void publish_frame( view_outputs& outputs )` — Calls publish_frame() on all features
- `bool waiting() const` — Some feature is waiting (waiting())

<a id="ne-render-render_target-h"></a>

## `ne/render/render_target.h`

Render target (renderer::draw()): a swap chain back buffer or a texture (usage render_target | shader_resource). Textures end up in shader_resource state after drawing (UI can read them as images; app::view_target)

### `ne::render::render_target`(struct)

```cpp
struct render_target
```

Render target (swap chain or texture)

- `rhi::swap_chain* swap_chain = nullptr` — Swap chain (nullptr when drawing to a texture)
- `rhi::texture_handle texture` — Texture
- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `rhi::format format = rhi::format::unknown` — Format
- `rhi::resource_state state = rhi::resource_state::common` — State of the texture before drawing
- `static render_target back_buffer( rhi::swap_chain& target ) noexcept` — Uses the swap chain's current back buffer as the render target
- `bool valid() const noexcept` — Has a target

<a id="ne-render-renderer-h"></a>

## `ne/render/renderer.h`

renderer: draws one view following a render pipeline (to a swap chain or texture). Holds the view history (previous frame's camera, frame count) and sets it on the render_view. Builds the per-view common constants (b2; make_view_constants()) and sets them on all graph passes. Holds the render graph, temporary resource pool and blackboard, and runs graph building (each feature's build) → compile → execute.

- render(): one view per frame. Also performs the device's begin_frame() and end_frame() (present)
- draw(): several views per frame (the editor's scene panels, ...). The caller calls each view's renderer draw() between begin_frame() and end_frame() (views drawn to textures first, the swap chain last). Each view has its own history

Call from the thread that uses rhi (the render thread).

### `ne::render::renderer`(class)

```cpp
class renderer final : non_copyable
```

Draws one view following the render pipeline

- `explicit renderer( rhi::device& device )` — Creates it with a device
- `result<void> render( rhi::swap_chain& target, render_pipeline& pipeline, render_view view, view_outputs* outputs = nullptr )` — Returns an error if building the graph fails (that frame draws nothing and only advances). The same error is not logged repeatedly. If outputs is given, feature results (render_feature::publish()) are appended
- `result<void> draw( rhi::command_context& commands, const render_target& target, render_pipeline& pipeline, render_view view, view_outputs* outputs = nullptr )` — Call between the device's begin_frame() and end_frame() (commands from begin_frame()). Errors as in render()
- `void reset_history() noexcept` — Call when the camera jumps (scene switches, ...). The next frame treats the previous camera as the current one
- `const rg_statistics& statistics() const noexcept` — Graph statistics of the last frame
- `std::span<const rg_pass_timing> pass_timings() const noexcept` — GPU time per pass
- `rg_description describe() const` — Description of the graph for the last frame drawn (until the next one is drawn)
- `void set_async_compute( bool enabled ) noexcept` — Use async compute
- `void set_aliasing( bool enabled ) noexcept` — Overlap temporary resources
- `void set_pass_timing( bool enabled ) noexcept` — Measure GPU time per pass

### Functions, constants, type aliases and macros

- `void resolve_output( output_settings& output, const rhi::swap_chain& target ) noexcept` — Fills zero values of output with the swap chain monitor's values and decides mode (called by renderer::render())
- `void resolve_output( output_settings& output ) noexcept` — When drawing to a texture: always SDR. Zero values use default brightness

<a id="ne-render-scene_raytracing-h"></a>

## `ne/render/scene_raytracing.h`

Scene ray tracing acceleration structures (DXR 1.1 inline; device_caps::inline_raytracing()).

- The TLAS contains static instances (shader::instance_flag_static; mask raytracing_mask_static) and, with settings' dynamic_objects, non-static instances (mask raytracing_mask_dynamic). Bakes (DDGI probes, lightmaps) cast rays with only the static mask. The ID (InstanceID()) is the GPU scene instance index (index into gpu_scene::instances()), and the matrix is the world matrix from instance_data(). Everything is opaque (force_opaque).
- One BLAS per mesh (index into gpu_scene::meshes()), from level 1 (LOD 0) positions (float3) and indices, with triangle groups in submesh order (GeometryIndex() is the submesh index).
- Deforming instances (skin, blend shapes; deformed_objects) get a BLAS per instance from the deformed vertex region (allow_update), refit in frames where they deform, and rebuilt every deformed_rebuild_frames and when the deformed vertex location changes. Their mask is the same as non-static objects (bakes do not hit them). For hit surfaces, ne_hit_surface() reads the deformed vertices.
- Instances are recollected only when the set changes: gpu_scene::changes() shows objects added to the TLAS, a change in mesh or static-ness of objects in the TLAS, or objects no longer eligible; the instance count changed (removal moves indices); a frame where apply() was not read; dynamic_objects changed. Objects that merely moved do not trigger recollection. The TLAS is fully rebuilt when the set changes, when BLASes are built, and every frame while it contains moving objects. BLASes are built gradually, up to the settings' count per frame.
- A build or rebuild counts as done only when the pass actually ran (frames where compile() failed retry next frame).

### `ne::render::scene_raytracing_settings`(struct)

```cpp
struct scene_raytracing_settings
```

Scene ray tracing settings

- `u32 max_blas_builds = 16` — Maximum number of BLASes built per frame
- `u32 max_blas_triangles = 1u << 20` — BLAS triangles built per frame (the first is built even if it exceeds this)
- `bool dynamic_objects = true` — Also include non-static (non-deforming) objects (TLAS rebuilt every frame)
- `bool deformed_objects = true` — Also include deforming objects (skin, blend shapes) (a BLAS per instance)
- `u32 deformed_rebuild_frames = 60` — BLASes of deforming objects keep refitting and are rebuilt every this many frames (0 never rebuilds)

### `ne::render::scene_raytracing_statistics`(struct)

```cpp
struct scene_raytracing_statistics
```

Scene ray tracing statistics (BLAS count, ...)

- `u32 meshes = 0` — Number of meshes whose BLAS has been built
- `u32 pending_meshes = 0` — Number of meshes waiting for their BLAS to be built
- `u32 instances = 0` — Number of TLAS instances (in the last build)
- `u32 dynamic_instances = 0` — Of those, the number of non-static objects (including deforming ones)
- `u32 deformed_instances = 0` — Number of deforming objects that have a BLAS
- `u32 blas_builds = 0` — BLASes built this frame (including rebuilds of deforming objects)
- `u32 blas_updates = 0` — Number of BLASes of deforming objects refitted this frame
- `bool tlas_build = false` — The TLAS was rebuilt this frame
- `u64 memory = 0` — Memory of acceleration structures and their build input and scratch buffers (bytes)

### `ne::render::rg_raytracing_scene`(struct)

```cpp
struct rg_raytracing_scene
```

Scene tables read by ray-casting passes: the TLAS (slot scene_tlas) and the GPU scene buffers used to read hit surfaces. read() in the pass setup, and put what bind() returns during recording into root constants (shaders use ne/raytracing.hlsli). Mesh vertices, indices and materials are read bindlessly (not declared in the graph, as with drawing passes)

- `rg_acceleration_structure tlas` — TLAS
- `rg_buffer instances` — Instance buffer
- `rg_buffer instance_meshes` — Instance mesh buffer
- `rg_buffer mesh_draws` — Mesh draw table buffer
- `rg_buffer groups` — Draw group buffer
- `rg_buffer instance_deforms` — Instance deformation buffer
- `rg_buffer deformed_positions` — Buffer of deformed vertex positions (only when there are deforming instances; declared as read)
- `rg_buffer deformed_attributes` — Buffer of deformed vertex attributes
- `static rg_raytracing_scene read( rg_builder& builder, render_graph& graph, const gpu_scene& gpu, rg_acceleration_structure graph_tlas )` — Declares that the pass reads the scene tables
- `shader::raytracing_scene bind( const rg_context& context ) const noexcept` — Set of indices passed to shaders

### `ne::render::rg_scene_tlas`(struct)

```cpp
struct rg_scene_tlas
```

Result of add_passes()

- `rg_acceleration_structure tlas` — The scene's TLAS (invalid if there is no TLAS)
- `bool complete = false` — All static object BLASes are complete (no meshes waiting for BLASes)

### `ne::render::scene_raytracing`(class)

```cpp
class scene_raytracing final : non_copyable
```

Builds and maintains the scene ray tracing acceleration structures (BLAS and TLAS)

- `explicit scene_raytracing( rhi::device& device, const scene_raytracing_settings& options = {} )` — Creates it with a device and settings
- `rg_scene_tlas add_passes( render_graph& graph, const gpu_scene& gpu )` — Adds passes that build changed BLASes and the TLAS, and returns the TLAS. An invalid handle without DXR 1.1 support, before the first build, or without static instances. While BLASes are being built, a TLAS of only the finished ones (complete = false). Once per frame, after gpu_scene::apply() (render thread)
- `scene_raytracing_settings& settings() noexcept` — Used from the next add_passes()
- `const scene_raytracing_statistics& statistics() const noexcept` — Statistics

<a id="ne-render-shadow_cascades-h"></a>

## `ne/render/shadow_cascades.h`

Cascaded shadow map (CSM) computation for the directional light (CPU side; GPU independent).

- Split: from the camera's near plane to the shadow distance, divided by a mix of logarithmic and linear (λ).
- Each cascade is determined by a bounding sphere enclosing its frustum slice (size does not change when the camera rotates).
- The light's orthographic projection is reversed-Z (closer to the light is depth 1).
- Texel snapping: shifts the projection so the world origin lies on the shadow map texel grid (shadow edges do not shimmer when the camera moves).
- Assumes the camera projection is ne::math::perspective_reversed_z (symmetric perspective) and reads the near plane and field of view from the matrix.

### `ne::render::shadow_settings`(struct)

```cpp
struct shadow_settings
```

Directional light shadow settings (cascade count, distance, resolution, ...)

- `u32 cascade_count = 4` — Number of cascades (1–4)
- `u32 resolution = 2048` — Edge length of one cascade's shadow map (texels)
- `float distance = 100.0f` — Maximum shadow distance (along the camera's forward direction, meters)
- `float split_lambda = 0.75f` — How the splits are placed (0 is linear, 1 is logarithmic; values in between blend)
- `float blend_ratio = 0.1f` — Width of blending with the next cascade at cascade boundaries (fraction of the slice length)
- `float normal_offset = 1.5f` — Amount to offset shadow lookups along the normal (in texels)
- `i32 depth_bias = -4` — Rasterizer depth bias (negative because of reversed-Z)
- `float slope_scaled_depth_bias = -2.0f` — Slope-scaled depth bias

### `ne::render::shadow_cascade`(struct)

```cpp
struct shadow_cascade
```

One cascade

- `glm::mat4 view_projection = glm::mat4( 1.0f )` — World-to-shadow-map clip space matrix
- `float split_near = 0.0f` — Near distance of this cascade (along the camera forward direction, meters)
- `float split_far = 0.0f` — Far distance of this cascade (along the camera forward direction, meters)
- `float radius = 0.0f` — Radius of the bounding sphere this cascade covers (meters)
- `float texel_size = 0.0f` — World size of one texel (meters)
- `std::array<glm::vec4, 6> receivers = { glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ) }` — Planes that discard objects whose shadows cannot reach the receiving region (the range visible to the camera that reads this cascade, widened by the blend width and the shadow lookup offset). If a sphere is outside any plane (dot( n, center ) + w < −radius), moving it along the light direction cannot bring it in. Unused planes are (0, 0, 0, 1)

### `ne::render::shadow_cascade_set`(struct)

```cpp
struct shadow_cascade_set
```

Set of cascades

- `std::array<shadow_cascade, max_shadow_cascades> cascades = {}` — Cascades
- `u32 count = 0` — Number of cascades used

### Functions, constants, type aliases and macros

- `inline constexpr u32 max_shadow_cascades = shader::max_shadow_cascades` — Maximum number of cascades
- `shadow_cascade_set compute_shadow_cascades( const glm::mat4& view, const glm::mat4& projection, const glm::vec3& light_direction, const shadow_settings& settings )` — view / projection are the camera's. light_direction is the direction light travels
- `shader::shadow_cascades to_gpu( const shadow_cascade_set& set, const shadow_settings& settings )` — Form passed to the GPU (buffer of slot shadow_cascades; layout in ne/interop/shadow_cascades.h)

<a id="ne-render-shared_resources-h"></a>

## `ne/render/shared_resources.h`

shared_resources: a place for unchanging resources shared between render features (passed to features through feature_context::shared). Only created here: created when first needed and destroyed when all owners (this place and the features that received it) are gone. The runtime passes one to all pipelines.

```cpp
brdf_lut(): BRDF table for specular ambient (used by ne.lighting, ne.forward, and material and mesh preview)
```

### `ne::render::shared_texture`(struct)

```cpp
struct shared_texture
```

Shared texture (not destroyed while held)

- `std::shared_ptr<const rhi::unique_texture> texture` — Texture
- `u32 bindless = rhi::invalid_bindless_index` — Bindless index

### `ne::render::shared_resources`(class)

```cpp
class shared_resources final : non_copyable
```

A place for unchanging resources shared between render features

- `result<shared_texture> brdf_lut( rhi::device& device, const std::filesystem::path& shader_directory )` — Specular BRDF table (<shader_directory>/ne.brdf_lut.bin). Loaded on first call (returns an error if unreadable and retries next time)

<a id="ne-render-slots-h"></a>

## `ne/render/slots.h`

Built-in blackboard slots (a public specification). When replacing a render_feature, write a resource with the same specification to the same slot. Optional slots where defaults make no sense (shadows, exposure, bloom) are read with rg_blackboard::find(), and readers draw without that feature if absent.

### `ne::render::directional_shadow_views`(struct)

```cpp
struct directional_shadow_views
```

Directional light shadow cascades (CPU value; written by ne.directional_shadows together with directional_shadow). For objects not in the GPU scene (drawn by features themselves) to cast shadows, a feature after ne.directional_shadows in after_opaque adds depth to slice i of directional_shadow with load and writes directional_shadow back. Draw the same way as ne.directional_shadows: view = set.cascades[ i ].view_projection, depth test greater_equal with writes, no depth clip (pancake objects in front of the light), and this rasterizer depth bias

- `shadow_cascade_set set`
- `u32 resolution = 0` — Shadow map edge length (texels)
- `i32 depth_bias = 0`
- `float slope_scaled_depth_bias = 0.0f`

### Functions, constants, type aliases and macros

- `inline constexpr rg_slot<rg_texture> final_output{ .name = "final_output" }` — Final output (the view's back buffer). Written by the renderer at the start of the frame. Format depends on the swap chain
- `inline constexpr rg_slot<rg_texture> scene_color{ .name = "scene_color", .formats = { rhi::format::r16g16b16a16_float, rhi::format::r11g11b10_float } }` — Scene color. Linear HDR (RGBA16F or R11G11B10F). After tone mapping, linear display values (0–1, Rec.709 primaries)
- `inline constexpr rg_slot<rg_texture> scene_depth{ .name = "scene_depth", .formats = { rhi::format::d32_float } }` — Scene depth. D32F, reversed-Z (near is 1, far is 0), infinite far
- `inline constexpr rg_slot<rg_texture> gbuffer_a{ .name = "gbuffer_a", .formats = { rhi::format::r8g8b8a8_unorm_srgb } }`

  GBuffer (read with ne_decode_gbuffer() in ne/gbuffer.hlsli; d is per shading model)

  Drawing extra: opaque objects not in the GPU scene (drawn by features themselves) may be added by features after ne.gbuffer in the opaque phase. Use scene_depth (depth test greater_equal with writes), gbuffer_a–d, scene_color and motion_vectors as load targets; the pixel shader writes the GBuffer with ne_encode_gbuffer(), emission to scene_color (0 if none) and screen-space motion to motion_vectors. Afterwards, write the same slots back (later features read the result with the additions)

- `inline constexpr rg_slot<rg_texture> gbuffer_b{ .name = "gbuffer_b", .formats = { rhi::format::r10g10b10a2_unorm } }` — GBuffer B (normals)
- `inline constexpr rg_slot<rg_texture> gbuffer_c{ .name = "gbuffer_c", .formats = { rhi::format::r8g8b8a8_unorm } }` — GBuffer C (material)
- `inline constexpr rg_slot<rg_texture> gbuffer_d{ .name = "gbuffer_d", .formats = { rhi::format::r8g8b8a8_unorm } }` — GBuffer D (model values)
- `inline constexpr rg_slot<rg_texture> ambient_occlusion{ .name = "ambient_occlusion", .formats = { rhi::format::r8_unorm }, .optional = true, .default_value = { 1.0f, 1.0f, 1.0f, 1.0f } }` — Ambient occlusion. R8, 1 means no occlusion. Multiplied with indirect light (optional; 1 if no feature writes it)
- `inline constexpr rg_slot<rg_texture> specular_reflection{ .name = "specular_reflection", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }` — Specular reflections (optional; written by ne.reflections; without it, specular ambient uses only the environment map). RGBA16F at the size of scene_depth: rgb = radiance entering the lower layer's specular (linear), a = weight used instead of the environment map (0–1; 0 for rough surfaces and empty areas)
- `inline constexpr rg_slot<rg_texture> reflection_trace{ .name = "reflection_trace", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }`

  Intermediate data of ne.reflections (optional; for debugging, read by ne.debug.reflections). RGBA16F at trace size; content in shaders/interop/reflections.h

  ```cpp
  reflection_trace    : trace output (rgb = radiance, a = hit distance)
  reflection_temporal : temporal output (rgb = blended radiance, a = history length). Absent if temporal is disabled
  reflection_source   : where it was resolved (R8_UNORM: screen space, DXR, sky). ne.reflections' hybrid also uses it for the next frame's decision
  ```

- `inline constexpr rg_slot<rg_texture> reflection_temporal{ .name = "reflection_temporal", .formats = { rhi::format::r16g16b16a16_float }, .optional = true }` — Temporal accumulation of reflections
- `inline constexpr rg_slot<rg_texture> reflection_source{ .name = "reflection_source", .formats = { rhi::format::r8_unorm }, .optional = true }` — Source of reflections
- `inline constexpr rg_slot<rg_texture> motion_vectors{ .name = "motion_vectors", .formats = { rhi::format::r16g16_float }, .optional = true }` — Screen-space motion (optional; R16G16F). In UV units, "this frame's position − previous frame's position" (previous position is uv − motion). Without jitter. Includes both object and camera motion; 0 where nothing is drawn (background). Readers use find(), and compute camera motion from depth where absent or for background
- `inline constexpr rg_slot<rg_texture> directional_shadow{ .name = "directional_shadow", .formats = { rhi::format::d32_float }, .optional = true }` — Cascaded shadows of the directional light (optional; no shadows if no feature writes them) directional_shadow: D32F texture array (slice = cascade), reversed-Z (1 is closer to the light) shadow_cascades: cascade matrices and splits (shader::shadow_cascades in ne/interop/shadow_cascades.h, read through ne/shadow.hlsli)
- `inline constexpr rg_slot<rg_buffer> shadow_cascades{ .name = "shadow_cascades", .optional = true }` — Directional light shadow cascade table
- `inline constexpr rg_value_slot<directional_shadow_views> directional_shadow_views{ .name = "directional_shadow_views" }` — Directional light shadow cascades (optional; CPU value; render::directional_shadow_views)
- `inline constexpr rg_slot<rg_buffer> light_clusters{ .name = "light_clusters", .optional = true }` — Point and spot lights and per-cluster light lists of the frustum (optional; written by ne.light_clusters; without it, only directional light and ambient). Layout in ne/interop/light_clusters.h; shaders read it with ne/light_clusters.hlsli
- `inline constexpr rg_slot<rg_buffer> local_shadows{ .name = "local_shadows", .optional = true }` — Point and spot light shadows (optional; written by ne.local_shadows; no shadows if absent). local_shadows: faces per light and their atlas locations (ne/interop/local_shadows.h; shaders read with ne/local_shadows.hlsli). local_shadow_atlas: D32F 2D texture (split into tiles per face; reversed-Z, closer to the light is 1)
- `inline constexpr rg_slot<rg_texture> local_shadow_atlas{ .name = "local_shadow_atlas", .formats = { rhi::format::d32_float }, .optional = true }` — Point and spot light shadow atlas
- `inline constexpr rg_slot<rg_buffer> ddgi{ .name = "ddgi", .optional = true }` — DDGI (optional; written by ne.ddgi. Without them, diffuse ambient light is only the environment map or hemisphere colors). ddgi: probes (DDGI; slots of 64), ddgi_index: the index (volumes, slots, grids, brick tables, coarse fallbacks; ne/interop/ddgi.h, read by shaders through ne/ddgi.hlsli)
- `inline constexpr rg_slot<rg_buffer> ddgi_index{ .name = "ddgi_index", .optional = true }` — DDGI index
- `inline constexpr rg_slot<rg_buffer> irradiance_volumes{ .name = "irradiance_volumes", .optional = true }` — Irradiance volumes (optional; written by ne.irradiance_volume; layout in ne/interop/irradiance_volume.h, read in shaders with ne/irradiance_volume.hlsli). ne.lighting reads the diffuse ambient light of pixels without lightmaps from this inside volumes (before DDGI)
- `inline constexpr rg_slot<rg_acceleration_structure> scene_tlas{ .name = "scene_tlas", .optional = true }` — Scene ray tracing TLAS (optional; written by ne.scene_raytracing; absent without DXR 1.1). Contains only static instances; the instance ID (InstanceID()) is the GPU scene instance index, and the geometry index (GeometryIndex()) is the level-1 submesh index. Everything is opaque. Shaders read it with NE_ACCELERATION_STRUCTURE( index ) from ne/raytracing.hlsli. scene_tlas: while mesh BLASes are being built, a TLAS of only finished ones (for visual uses). scene_tlas_complete: the same TLAS, written only in frames where all static BLASes are complete (for uses like DDGI baking, where missing objects would leave lasting results)
- `inline constexpr rg_slot<rg_acceleration_structure> scene_tlas_complete{ .name = "scene_tlas_complete", .optional = true }` — Completed TLAS
- `inline constexpr rg_slot<rg_buffer> exposure{ .name = "exposure", .optional = true }` — Post effects (optional). exposure: exposure state (shader::exposure_state in ne/interop/exposure_state.h); multiplier 1 if absent. bloom: bloom (half the resolution of scene_color, linear HDR, before exposure); tone mapping mixes it with scene_color
- `inline constexpr rg_slot<rg_texture> bloom{ .name = "bloom", .optional = true }` — Bloom
- `inline constexpr rg_slot<rg_texture> ui_overlay{ .name = "ui_overlay", .formats = { rhi::format::r8g8b8a8_unorm }, .optional = true }` — UI for HDR10 (optional; written by ne.ui only for output_mode::hdr10). RGBA8 at the size of final_output, premultiplied-alpha sRGB values (the same values drawn over final_output in SDR). Combined in the compose phase

<a id="ne-render-view_constants-h"></a>

## `ne/render/view_constants.h`

Builds the per-view common constants (b2; shader::view_constants) from a render_view. renderer::draw() calls it once per view and sets them on all passes with render_graph::set_view_constants(). Tests compare values sent to the fake rhi against this

### Functions, constants, type aliases and macros

- `shader::view_constants make_view_constants( const render_view& view ) noexcept` — Built from the view after prepare_view() (jitter) and the previous frame's camera are applied
