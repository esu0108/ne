# physics — Physics (Jolt Physics)

Physics (Jolt Physics). Jolt headers are not exposed; only `engine/src/physics` reads them.

- There is one `physics::context` per process, holding Jolt initialization and the computation threads (`context.h`).
- There is one `physics_world` per scene, which advances at a fixed step in the simulation stage and writes results back to transform (held by `app::physics_module` in applications).
- Rigid bodies, shapes, characters and sensors are written as components (`components.h`). Queries such as raycasts and contact events are in `collision.h`.
- Collider lines can be drawn with `debug_draw.h` (no `physics_world` needed).

## Headers

- [`ne/physics/collision.h`](#ne-physics-collision-h) — Collision layers, query results and contact events
- [`ne/physics/components.h`](#ne-physics-components-h) — Physics components
- [`ne/physics/context.h`](#ne-physics-context-h) — Global physics state (one per process)
- [`ne/physics/debug_draw.h`](#ne-physics-debug_draw-h) — Debug drawing of colliders
- [`ne/physics/physics_world.h`](#ne-physics-physics_world-h) — The physics world (Jolt Physics, one per scene)

<a id="ne-physics-collision-h"></a>

## `ne/physics/collision.h`

Collision layers, query results (raycasts, ...), and contact events.

### `ne::physics::layer_table`(class)

```cpp
class layer_table
```

Table of which layers collide (symmetric). By default every layer pair collides. Static bodies are never tested against each other regardless of the table

- `constexpr layer_table()` — Creates a table where every layer pair collides
- `constexpr void set_collides( layer a, layer b, bool on )` — Sets whether layers a and b collide (symmetric)
- `constexpr bool collides( layer a, layer b ) const noexcept` — Layers a and b collide
- `constexpr u16 mask( layer a ) const noexcept` — Bits of layers that collide with layer a

### `ne::physics::query_filter`(struct)

```cpp
struct query_filter
```

Query target filter

- `u32 layers = all_layers` — Target layers (OR of layer_bit())
- `entt::entity ignore = entt::null` — Entity to exclude (yourself, ...)

### `ne::physics::ray_hit`(struct)

```cpp
struct ray_hit
```

Raycast result

- `entt::entity entity = entt::null` — Entity hit
- `glm::vec3 position = glm::vec3( 0.0f )` — Point hit (world space)
- `glm::vec3 normal = glm::vec3( 0.0f )` — Normal of the surface hit (outward, normalized)
- `float distance = 0.0f` — Distance from the origin (meters)

### `ne::physics::shape_hit`(struct)

```cpp
struct shape_hit
```

Result of moving a shape (physics_world::cast)

- `entt::entity entity = entt::null` — Entity hit
- `glm::vec3 position = glm::vec3( 0.0f )` — Point on the other body's surface that was hit (world space)
- `glm::vec3 normal = glm::vec3( 0.0f )` — Normal of the other surface (facing the moved shape)
- `float fraction = 0.0f` — Fraction of the movement advanced before the hit (0–1; 0 means overlapping from the start)

### `ne::physics::contact_event_type`(enum)

```cpp
enum class contact_event_type : u8
```

Contact events. Only pairs including a body with collider::report_contacts are reported. One begin and one end per body pair regardless of how many sub-shapes (mesh triangles, ...) touch. At end, the entity may already be destroyed (check registry.valid())

- `begin` — Started touching
- `end` — Separated (also when either body is destroyed)

### `ne::physics::sensor_event_type`(enum)

```cpp
enum class sensor_event_type : u8
```

Sensor (collider::sensor) events. Each step checks what is inside the shape and reports what entered and exited. If something inside is destroyed, it is removed immediately and exit goes into the next update()'s events (other is already destroyed; check registry.valid()). Nothing is reported when the sensor itself is destroyed

- `enter` — Entered
- `exit` — Exited (also when the collider was removed or destroyed)

### `ne::physics::sensor_event`(struct)

```cpp
struct sensor_event
```

Notification that something entered or exited a sensor

- `sensor_event_type type = sensor_event_type::enter` — Entered or exited
- `entt::entity sensor = entt::null` — Sensor entity
- `entt::entity other = entt::null` — Entity that entered or exited

### `ne::physics::contact_event`(struct)

```cpp
struct contact_event
```

Notification of contact between bodies

- `contact_event_type type = contact_event_type::begin` — Start or end of contact
- `entt::entity a = entt::null` — One entity in contact
- `entt::entity b = entt::null` — The other entity in contact
- `glm::vec3 position = glm::vec3( 0.0f )` — For begin: contact point (world space)
- `glm::vec3 normal = glm::vec3( 0.0f )` — For begin: contact normal (from a towards b)
- `float approach_speed = 0.0f` — For begin: approach speed (m/s; used for sound volume and similar)

### Functions, constants, type aliases and macros

- `using layer = u8` — Collision layer (collider::layer). 0..max_layers-1. Which layers collide is decided by layer_table. Meanings are up to the game (e.g. 0 = default, 1 = player, 2 = bullet, 3 = trigger only)
- `inline constexpr u32 max_layers = 16` — Maximum number of layers
- `inline constexpr u32 all_layers = ( 1u << max_layers ) - 1u` — Bits for all layers
- `inline constexpr u32 layer_bit( layer l )` — Layer bit (1 << l)

<a id="ne-physics-components-h"></a>

## `ne/physics/components.h`

Physics components. Kept close to POD; processing lives in physics::physics_world.

```cpp
collider only          : static body (ground, walls)
collider + rigid_body  : kinematic (moved by transform) or dynamic (moved by physics) per rigid_body::motion
character_controller   : walking character (see below; no collider attached)
```

A body (a Jolt body) is created for each entity with a collider at the start of physics_world::update(). Position and rotation come from transform, and the transform's scale is applied to the shape (per axis for boxes, the xyz maximum for spheres, and for capsules scaled_capsule(): the x/z maximum for the radius and y for the height). When changing collider / rigid_body, use patch() or replace() (the body is recreated). How transform is handled:

```cpp
static    : patch() moves it there (teleport)
kinematic : the patched position becomes the target, moved with velocity in the next step (pushes dynamic bodies it hits)
dynamic   : physics_world writes back physics results. patch() teleports (velocity kept)
```

With a parent (scene::set_parent()), transforms are handled as world transforms (walking parents):

```cpp
static / kinematic : if the parent moves and the world transform changes, the body moves too (static is moved, kinematic targets it)
dynamic / characters : physics decides the world transform, converted to the local relative to the parent and written back (not dragged when the parent moves).
                      If the parent's scale differs per axis, converting to local introduces error (warned once)
```

### `ne::physics::box_shape`(struct)

```cpp
struct box_shape
```

Box (centered at the origin)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — Half the size (meters, per axis)

### `ne::physics::sphere_shape`(struct)

```cpp
struct sphere_shape
```

Sphere (centered at the origin)

- `float radius = 0.5f` — Radius (m)

### `ne::physics::capsule_shape`(struct)

```cpp
struct capsule_shape
```

Capsule (along the local Y axis; centered at the origin)

- `float half_height = 0.5f` — Half the height of the cylinder part (meters; not including the hemispheres at both ends)
- `float radius = 0.25f` — Radius (m)

### `ne::physics::mesh_shape`(struct)

```cpp
struct mesh_shape
```

Triangle mesh (a converted .nmesh; the same asset GUID as rendering). Only for static and kinematic bodies (not dynamic). physics::context builds the shape asynchronously once per GUID, and the body is not created until it is ready. Cannot be used as a query (overlap / cast) shape

- `guid mesh` — Mesh asset GUID

### `ne::physics::collider`(struct)

```cpp
struct collider
```

Collision shape and surface properties

- `physics::shape shape = box_shape{}` — Shape
- `float friction = 0.5f` — Friction coefficient
- `float restitution = 0.0f` — Restitution (0: no bounce to 1: full bounce)
- `physics::layer layer = 0` — Collision layer (world_desc::layers decides which pairs collide)
- `bool report_contacts = false` — Emits contact events (physics_world::contact_events())
- `bool sensor = false` — A shape used only for hit detection (sensor, trigger). It does not push bodies back and is not hit by queries such as raycasts. Dynamic and kinematic bodies and characters entering or leaving the shape (static ones are not counted) are reported through physics_world::sensor_events() and sensor_overlaps(). Only objects on layers that collide with layer (world_desc::layers) are counted. Do not add a rigid_body (it is ignored if added; write transform to move it). Shapes are boxes, spheres and capsules (meshes cannot be used)

### `ne::physics::motion_type`(enum)

```cpp
enum class motion_type : u8
```

How a body moves (static, kinematic, dynamic)

- `kinematic` — Moved by transform (not by forces; pushes dynamic bodies it hits)
- `dynamic` — Moved by gravity and collisions (physics decides transform)

### `ne::physics::rigid_body`(struct)

```cpp
struct rigid_body
```

Properties of a moving body (attached with collider)

- `motion_type motion = motion_type::dynamic` — Motion type
- `float mass = 0.0f` — kg. 0 computes it from the shape's volume and density (1000 kg/m^3)
- `float linear_damping = 0.05f` — Linear damping (air drag)
- `float angular_damping = 0.05f` — Angular damping
- `float gravity_factor = 1.0f` — Gravity multiplier (0 ignores gravity)
- `bool continuous = false` — Prevents fast bodies from tunneling (continuous collision detection; somewhat costly)
- `bool allow_sleeping = true` — Puts the body to sleep when it stops, to save computation

### `ne::physics::character_controller`(struct)

```cpp
struct character_controller
```

Walking character (Jolt CharacterVirtual). Falls with gravity, climbs steps, and slides on steep slopes. transform's position is the feet (bottom of the capsule). Orientation (rotation) is neither read nor written (the game decides). Physics interpolates and writes back only the position. Patching transform teleports. The shape is an upright capsule that can push dynamic bodies. It is also hit by queries (raycasts, ...) (it holds an inner body of the same shape). Patching these settings recreates the character (velocity is lost). Write per-frame control into character_input

- `float height = 1.8f` — Height (from the feet to the head, meters)
- `float radius = 0.3f` — Capsule radius (m)
- `float max_slope = glm::radians( 50.0f )` — Slopes steeper than this cannot be climbed and slide (radians)
- `float step_height = 0.35f` — Height of steps climbed automatically (meters)
- `float mass = 70.0f` — Mass (kg; used to compute the force on bodies it pushes)
- `float max_push_force = 300.0f` — Maximum pushing force on bodies (N)
- `physics::layer layer = 0` — Collision layer

### `ne::physics::character_input`(struct)

```cpp
struct character_input
```

Control for a character. The game writes it directly every frame (no patch needed; no signals)

- `glm::vec3 move_velocity = glm::vec3( 0.0f )` — Desired horizontal velocity (m/s; vertical component ignored)
- `bool jump = false` — Jumps in the next step if grounded (physics resets it to false after use)
- `float jump_speed = 5.0f` — Upward speed when jumping (m/s)

### `ne::physics::ground_state`(enum)

```cpp
enum class ground_state : u8
```

State under the character's feet

- `on_ground` — On walkable ground
- `on_steep_ground` — On a steep slope (sliding)
- `not_supported` — Touching something that does not support it
- `in_air` — In the air

### Functions, constants, type aliases and macros

- `inline capsule_shape scaled_capsule( const capsule_shape& capsule, const glm::vec3& scale ) noexcept` — Scaled capsule (bodies, debug drawing and NavMesh input use the same rule): radius by the max of |x| and |z|, height by |y|
- `using shape = std::variant<box_shape, sphere_shape, capsule_shape, mesh_shape>` — Collision shape (box, sphere, capsule, mesh)
- `void register_components( scene::component_registry& components )` — Components saved in scene files (collider, rigid_body, character_controller). character_input is per-frame control and not saved

<a id="ne-physics-context-h"></a>

## `ne/physics/context.h`

Global physics state (Jolt initialization and the computation threads). Create one per process, shared by all physics_worlds.

```cpp
auto physics = physics::context::create().value();
auto world = physics::physics_world::create( *physics, scene ).value();
```

Threads are Jolt's bundled thread pool (JPH::JobSystemThreadPool), sleeping while not computing. Running on ne::job (enkiTS) made one step 25–35% slower in a scene with 2000 constantly moving bodies and complicated the code, so physics alone uses dedicated threads.

Mesh collider (physics::mesh_shape) shapes are also built here once per GUID and shared. A Jolt MeshShape is built from vertex positions and indices read from the converted .nmesh (the same asset as rendering). Loading and shape building happen asynchronously in the thread pool, and bodies are not created until done (physics_world waits). Built shapes remain until the context is destroyed.

Destroy after all physics_worlds.

### `ne::physics::context_desc`(struct)

```cpp
struct context_desc
```

Settings for creating the global physics state

- `u32 worker_threads = 0` — Number of computation threads. 0 means logical cores − 2 (leaving room for the game and render threads; at least 1)
- `const asset::asset_database* assets = nullptr` — Mesh colliders: the list for finding files by GUID and the job system used for loading (mesh colliders are unavailable if either is missing). Both must outlive the context
- `job::scheduler* jobs = nullptr` — Job system used for computation (nullptr makes physics create its own threads)

### `ne::physics::context`(class)

```cpp
class context final : non_copyable
```

Global physics state (Jolt initialization and computation threads). One per process

- `static result<std::unique_ptr<context>> create( const context_desc& desc = {} )` — Creates the global physics state
- `u32 worker_threads() const` — Number of computation threads

#### `impl`(struct)

```cpp
struct impl
```

Only engine/src/physics knows the contents (physics_world's implementation queries mesh shapes)

<a id="ne-physics-debug_draw-h"></a>

## `ne/physics/debug_draw.h`

Shows physics colliders with debug drawing (scene::debug_draw). Drawn from components, so no physics_world is needed

### `ne::physics::collider_colors`(struct)

```cpp
struct collider_colors
```

Collider line colors (per motion type)

- `glm::vec4 static_body = scene::debug_color::gray` — Color of static bodies
- `glm::vec4 kinematic = scene::debug_color::blue` — Color of kinematic bodies
- `glm::vec4 dynamic = scene::debug_color::green` — Color of dynamic bodies
- `glm::vec4 character = scene::debug_color::yellow` — Color of characters
- `glm::vec4 sensor = scene::debug_color::cyan` — Color of sensors

### Functions, constants, type aliases and macros

- `void draw_colliders( const entt::registry& registry, scene::debug_draw& debug, const collider_colors& colors = {}, bool depth_test = true )` — Draws colliders (boxes, spheres, capsules; mesh shapes are not drawn) and character_controller capsules with the world transform of transform (the scale applied to shapes is the same as physics_world: per axis for boxes, the xyz maximum for spheres, scaled_capsule() for capsules)

<a id="ne-physics-physics_world-h"></a>

## `ne/physics/physics_world.h`

Physics world (Jolt Physics). One per scene. Jolt headers are not exposed here (only engine/src/physics reads them).

```cpp
auto world = physics::physics_world::create( physics_context, scene ).value();   // one physics::context overall
physics::register_systems( runtime.schedule(), *world );   // calls world->update( frame.simulation ) in the simulation stage
```

How component changes are received: changes are not applied to bodies immediately, only recorded (Jolt is not touched inside signals). Only apply_changes() applies them (also called at the start of update()).

| Change                                 | Recorded as              | Applied (order within apply_changes())       |
| --- | --- | --- |
| transform patch (including reparenting) | moved                   | 1. teleport (static / dynamic), kinematic target, character. Scale changes go to recreation |
| collider / rigid_body / character_controller added, changed, removed | to recreate | 2. destroy then recreate (created together, destroyed together) |
| entity or body destroyed               | (cleaned up immediately) | 3. destroy pending bodies together           |

body_pose() and queries right after a patch see the previous transform until apply_changes() is called. Any number of patches in the same frame collapse into one application.

What update() does:

1. apply_changes() (table above), and static / kinematic children following their parents
2. Moves kinematic bodies toward their targets (transform) and characters by character_input while advancing frame.steps fixed steps (Jolt's computation runs in parallel on the physics::context threads)
3. Writes to the transform of moving dynamic bodies and characters the value interpolated by frame.alpha between the previous and the last step (patch). Bodies that stopped (fell asleep) are not written, so they do not appear in the scene changes either

Used only by the game thread (like the scene). Destroy before the scene and before physics::context.

### `ne::physics::world_desc`(struct)

```cpp
struct world_desc
```

Settings for creating a physics world

- `glm::vec3 gravity = glm::vec3( 0.0f, -9.81f, 0.0f )` — Gravity (m/s²)
- `u32 max_bodies = 65536` — Maximum number of bodies
- `u32 max_body_pairs = 65536` — Maximum number of body pairs overlapping in the broad phase
- `u32 max_contact_constraints = 32768` — Maximum number of contacts (contacts beyond this are ignored and a warning is logged)
- `u32 collision_steps = 1` — Number of collision passes per step (increase with many fast bodies)
- `u32 temp_allocator_bytes = 32u << 20` — Temporary memory during a step (shortfall is allocated with malloc)
- `layer_table layers` — Which collision layers collide (all by default)

### `ne::physics::physics_statistics`(struct)

```cpp
struct physics_statistics
```

Breakdown of update() time (totals since reset_statistics(); milliseconds)

- `u32 updates = 0` — Number of times update() was called
- `u32 steps = 0` — Number of fixed steps advanced
- `double apply_ms = 0.0` — Time spent applying component changes to bodies (milliseconds; body creation and removal)
- `double simulate_ms = 0.0` — Step: kinematic movement, Jolt computation, contact events
- `double read_ms = 0.0` — Time within the step spent reading transforms of moving bodies (milliseconds)
- `double write_ms = 0.0` — Per frame: writing interpolated transforms back to transform
- `u64 written = 0` — Number of transforms written back (those whose values changed)

### `ne::physics::physics_world`(class)

```cpp
class physics_world final : non_copyable
```

Physics world. Creates bodies from the scene's physics components, steps at a fixed rate, and writes back to transform

- `static result<std::unique_ptr<physics_world>> create( context& physics_context, scene::scene& target_scene, const world_desc& desc = {} )` — Creates a physics world (watches the scene's physics components)
- `~physics_world()` — Destroys all bodies (scene entities and components unchanged)
- `void update( const scene::simulation_frame& frame )` — Advances frame.steps steps and writes back moved dynamic transforms (see above). Component changes and interpolation are applied even when steps is 0
- `void apply_changes()` — Applies recorded component changes (table above) to bodies immediately (also done at the start of update()). Used when giving velocity to a just-created entity, querying right after moving, etc.
- `void set_linear_velocity( entt::entity entity, const glm::vec3& velocity )` — --- Velocity and forces (dynamic bodies; does nothing / returns 0 if absent) ---
- `glm::vec3 linear_velocity( entt::entity entity ) const` — Body velocity (m/s; 0 if no body)
- `void add_impulse( entt::entity entity, const glm::vec3& impulse )` — Applies an impulse at the center of mass (N·s; dynamic bodies only)
- `std::optional<ray_hit> raycast( const glm::vec3& origin, const glm::vec3& direction, float max_distance, const query_filter& filter = {} ) const` — First body hit from origin toward direction (normalized) up to max_distance
- `void overlap( const shape& s, const scene::transform& pose, std::vector<entt::entity>& out, const query_filter& filter = {} ) const` — Puts bodies overlapping shape s placed at pose into out (out is cleared first; each body once)
- `std::optional<shape_hit> cast( const shape& s, const scene::transform& start, const glm::vec3& displacement, const query_filter& filter = {} ) const` — First body hit when moving shape s from start by displacement
- `const std::vector<contact_event>& contact_events() const` — Contact events during the last update() (all steps). In step order, and within a step by entity index
- `const std::vector<sensor_event>& sensor_events() const` — --- Sensors (collider::sensor) --- Sensor events during the last update() (all steps). In step order, and within a step by sensor → other entity index
- `std::span<const entt::entity> sensor_overlaps( entt::entity sensor ) const` — What is currently inside the sensor (state at the last step; by entity index; empty if not a sensor)
- `ground_state character_ground( entt::entity entity ) const` — --- Characters (character_controller) --- State under the feet (in_air if no character). Velocity is read with linear_velocity()
- `std::optional<scene::transform> body_pose( entt::entity entity ) const` — Position and orientation of the last step on the physics side (nullopt if no body). transform holds interpolated values, so it lags slightly
- `const physics_statistics& statistics() const` — Statistics (body count, step times, ...)
- `void reset_statistics()` — Resets statistics to 0
- `u32 body_count() const` — Current number of bodies
- `u32 active_body_count() const` — Number of bodies not asleep (moving)

### Functions, constants, type aliases and macros

- `void register_systems( scene::frame_schedule& schedule, physics_world& world )` — Registers world.update( frame.simulation ) to the simulation stage (keep world alive until schedule.clear())
