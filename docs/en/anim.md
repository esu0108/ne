# anim — Animation

Skeletal animation. Applies clips (`.nanim`) to skeletons (`.nskel`) to build poses, and passes skin matrices and blend shape weights to rendering.

- There is one `animation_world` per scene, which builds poses in the animation stage (held by `app::animation_module` in applications).
- Entities get the components in `components.h` (animator, layers, playback state). Clips are blended by layer weights and fades.
- Spring bones (`spring_bones.h`) and joint attachments (`joint_attachments.h`) run in the secondary_animation stage, after physics.
- `deformations.h` adds the deformation results to the render delta, and skinning runs on the GPU.

## Headers

- [`ne/anim/animation_world.h`](#ne-anim-animation_world-h) — Advances the scene's animation every frame (layer blending, events)
- [`ne/anim/clip.h`](#ne-anim-clip-h) — Animation clips (.nanim) and sampling
- [`ne/anim/components.h`](#ne-anim-components-h) — Animation components (animator, pose, etc.)
- [`ne/anim/deformations.h`](#ne-anim-deformations-h) — Passes skinning and blend shape results to rendering
- [`ne/anim/joint_attachments.h`](#ne-anim-joint_attachments-h) — Attaches entities to joints so they follow them
- [`ne/anim/skeleton.h`](#ne-anim-skeleton-h) — Skeletons (.nskel)
- [`ne/anim/spring_bones.h`](#ne-anim-spring_bones-h) — Spring bones (same model as VRM 1.0 SpringBone)

<a id="ne-anim-animation_world-h"></a>

## `ne/anim/animation_world.h`

Scene animation. One per scene, update()d on the game thread every rendered frame.

For each entity with an animator (in parallel with the job system):

1. Advance layer time and fades
2. Sample clips per layer and blend by weight (translation and scale by weighted average, rotation by normalizing the sign-aligned sum)
3. Multiply matrices from parent to child into model space and build skin matrices (anim::pose)

pose is attached and removed on the game thread at the start of update() (the parallel part writes only component contents). Spring bones (spring_bone_world) and joint attachments (place_joint_attachments()) run afterwards in the secondary_animation stage.

### `ne::anim::animation_statistics`(struct)

```cpp
struct animation_statistics
```

Animation update statistics (this frame's time and counts)

- `u32 animated = 0` — Number of entities whose pose was made in the last update()
- `double update_ms = 0.0` — Time taken by the last update() (milliseconds)

### `ne::anim::animation_world`(class)

```cpp
class animation_world final : non_copyable
```

Scene animation. Builds poses and blend shape weights of entities with animators every frame

- `animation_world( scene::scene& world, job::scheduler& jobs )` — Creates it with the scene and the job system that builds poses in parallel
- `void update( float delta_time )` — Advances layer times and builds poses and blend shape weights. As write destinations, attaches pose to animators whose skeleton has loaded, and scene::morph_weights to animators that play blend shape clips
- `const animation_statistics& statistics() const noexcept` — Statistics of the last update()

### Functions, constants, type aliases and macros

- `void register_systems( scene::frame_schedule& schedule, animation_world& world, spring_bone_world* springs = nullptr )` — Registers world.update() to the animation stage, and springs->update() (if present) → place_joint_attachments() to the secondary_animation stage in this order (keep world and springs alive until schedule.clear())

<a id="ne-anim-clip-h"></a>

## `ne/anim/clip.h`

Animation clip (a loaded .nanim). Has evenly spaced frames; sample() linearly interpolates the two surrounding frames (nlerp for rotation) (no keyframe search; format in asset/animation_format.h).

### `ne::anim::clip`(struct)

```cpp
struct clip
```

Animation clip (a loaded .nanim)

- `guid id` — Asset GUID
- `guid skeleton_id` — Skeleton this clip animates
- `float duration = 0.0f` — Length of the clip (seconds)
- `u32 frame_count = 0` — Number of evenly spaced frames (2 or more; a zero-length clip also stores the same frame twice)
- `u32 frame_stride = 0` — Number of floats per frame (the distance from one frame to the next in frames)
- `std::vector<asset::animation_format::track> tracks` — Tracks (ranges in frames or constants per joint and channel)
- `std::vector<float> frames` — Values of the evenly spaced frames (all tracks laid out consecutively)
- `std::vector<float> constants` — Values of tracks that do not change (not stored in frames; one value per track)
- `u32 morph_count = 0` — Number of targets driven by blend shape weight tracks (the largest target index referenced + 1; 0 if none)
- `void sample( float time, std::span<joint_transform> pose, std::span<std::optional<float>> morph_weights = {} ) const noexcept` — Writes the pose at time (clamped to 0–duration) into pose, only for components that have tracks (others unchanged). pose has the skeleton's joint count (tracks for out-of-range joints are ignored). Blend shape weight tracks write into morph_weights (in target index order; only targets with tracks get values; out of range is ignored)
- `static constexpr std::string_view asset_type = "animation"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "アニメーション"` — Name of the asset type shown in logs
- `static result<clip> load( std::vector<std::byte> file, const guid& asset_id )` — Validates a converted file and turns it into a clip

### Functions, constants, type aliases and macros

- `using clip_asset = asset::asset<clip>` — Clip asset reference
- `using clip_assets = asset::file_assets<clip>` — Clip asset storage

<a id="ne-anim-components-h"></a>

## `ne/anim/components.h`

Animation components (read and written every frame by anim::animation_world).

```cpp
auto& a = registry.emplace<anim::animator>( fox, anim::animator{ .skeleton = skeletons.load( id ) } );
a.play( clips.load( walk ) );                       // crossfades from the previous clip over 0.25 seconds
a.play( clips.load( run ), { .fade = 0.5f } );
...
const anim::pose& p = registry.get<anim::pose>( fox );   // built and written by animation_world
```

animator holds all playback state (saving and reloading gives the same pose). Clips have evenly spaced frames, so no run-time caches such as keyframe positions are needed.

### `ne::anim::animation_layer`(struct)

```cpp
struct animation_layer
```

One animator layer (playing clip, time, weight)

- `clip_asset clip` — The clip to play (while loading it does not contribute to the pose, and time does not advance)
- `float time = 0.0f` — Playback position (seconds from the start of the clip)
- `float speed = 1.0f` — Playback speed (1 is normal; negative plays backwards)
- `float weight = 1.0f` — Weight of this layer (blended by the ratio of all layer weights)
- `bool loop = true` — Returns to the start after playing to the end (false stops on the last frame)
- `float target_weight = 1.0f` — Weight approached by fades (0–1)
- `float fade_speed = 0.0f` — Speed at which weight approaches target_weight (change per second; 0 means it does not move). A layer whose target_weight is 0 is removed when weight reaches 0

### `ne::anim::play_desc`(struct)

```cpp
struct play_desc
```

Settings for play()

- `float fade = 0.25f` — Time to switch from the current layer (seconds). 0 removes other layers immediately
- `float speed = 1.0f` — Playback speed (1 is normal)
- `bool loop = true` — Loops back to the start after playing to the end
- `float start_time = 0.0f` — Time to start playback at (seconds)

### `ne::anim::animator`(struct)

```cpp
struct animator
```

Animator component. Builds a pose by layering

- `skeleton_asset skeleton` — The skeleton to animate. Does nothing while it is loading (no pose is made). If empty, there is no skeleton (only blend shape weights are animated)
- `std::vector<animation_layer> layers` — Layers (later ones stack on top)
- `void play( const clip_asset& clip, const play_desc& desc = {} )` — Starts playing clip and removes other layers over fade seconds (if a layer with the same clip exists, it is faded back in and reused)
- `void stop( float fade = 0.25f )` — Removes all layers over fade seconds (the initial pose once gone)

### `ne::anim::pose`(class)

```cpp
class pose final : pinned_component
```

Pose (an engine-owned component; read only; rules in ne/core/engine_component.h). animation_world attaches and writes it to animators whose skeleton has loaded, and spring bones rewrite it. Playing a clip with blend shape weight tracks also attaches and writes scene::morph_weights. If removed, the next animation_world::update() reattaches it

- `explicit pose( engine_component_key<detail::pose_access> ) noexcept` — Only created inside the engine (uses the key type)
- `std::span<const joint_transform> local() const noexcept` — Transform of each joint relative to its parent (translation, rotation, scale)
- `std::span<const glm::mat4> model() const noexcept` — Model-space matrix of each joint
- `std::span<const glm::mat4> skin() const noexcept` — Skin matrices (model-space matrix × inverse bind pose matrix, in skin_joints order; passed directly to GPU skinning)

### Functions, constants, type aliases and macros

- `void register_components( scene::component_registry& components )` — Components saved in scene files (animator, spring_bones, joint_attachment; layer times and weights are also saved, so reloading gives the same pose). Functions that load clips and skeletons are registered by whoever owns their storage (app::animation_module; components.types().asset_loader<clip>(), ...). pose is not saved

<a id="ne-anim-deformations-h"></a>

## `ne/anim/deformations.h`

Adds animation results (skin matrices and blend shape weights) to the delta passed to the render thread. gpu_scene uses them for deformation (skinning and blend shapes).

### Functions, constants, type aliases and macros

- `void extract_deformations( const entt::registry& registry, scene::scene_delta& delta )` — Adds to delta the skin matrices of entities with pose and mesh_renderer, and the blend shape weights of entities with scene::morph_weights and mesh_renderer (on the game thread, after animation_world::update() and scene::extract_changes())

<a id="ne-anim-joint_attachments-h"></a>

## `ne/anim/joint_attachments.h`

Joint attachments: attach entities to joints of a parent skeleton and move them (a sword in a hand, a hat on a head, ...).

```cpp
const entt::entity hat = registry.create();
registry.emplace<scene::transform>( hat );
scene::set_parent( registry, hat, fox, false );   // the parent is the entity with an animator (and pose)
registry.emplace<anim::joint_attachment>( hat, anim::joint_attachment{ .joint = "b_Head_05",
                                                                       .offset = { .position = { 0.1f, 0.05f, 0.0f } } } );
```

place_joint_attachments() sets the child's transform (relative to the parent) to "joint model-space matrix × offset" (patching only when the value changes, so physics, audio and render deltas see it). It runs in the frame's secondary_animation stage after spring bones (so it also follows swung joints). transform is written every frame, so adjust the attached object's position with offset (moving transform with a gizmo snaps back). Joints are referred to by name. Names not in the skeleton warn once and leave transform alone. transform holds only position, rotation and scale, so if the joint has non-uniform scale and offset is rotated, shear is lost.

### `ne::anim::joint_attachment`(struct)

```cpp
struct joint_attachment
```

Joint attachment component. Attaches to a joint of the parent skeleton and moves with it

- `std::string joint` — Name of the parent skeleton's joint
- `scene::transform offset` — Position, rotation and scale relative to the joint (how far the attached object is offset from the joint)

### Functions, constants, type aliases and macros

- `void place_joint_attachments( entt::registry& registry )` — Aligns joint attachment transforms to joints of the parent's anim::pose. Call on the game thread after spring bones (anim::register_systems() registers them in that order in the secondary_animation stage)

<a id="ne-anim-skeleton-h"></a>

## `ne/anim/skeleton.h`

Skeleton (a loaded .nskel). Joint hierarchy, initial pose, skin joints and inverse bind matrices.

Joints are always ordered with parents before children (computing parent matrix × own matrix from the start gives model space). Skin joints (skin_joints) map the indices referenced by mesh vertices to joint indices.

### `ne::anim::joint_transform`(struct)

```cpp
struct joint_transform
```

Transform of a joint relative to its parent (translation, rotation, scale)

- `glm::vec3 translation = glm::vec3( 0.0f )` — Position relative to the parent
- `glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f )` — Rotation relative to the parent
- `glm::vec3 scale = glm::vec3( 1.0f )` — Scale (per-axis factor)
- `glm::mat4 matrix() const noexcept` — Matrix combining translation, rotation and scale (multiplied in the order translation × rotation × scale)

### `ne::anim::skeleton`(struct)

```cpp
struct skeleton
```

Skeleton (a loaded .nskel)

- `guid id` — Asset GUID
- `std::vector<i32> parents` — Parent index of each joint (no_parent or an index earlier than itself)
- `std::vector<joint_transform> rest` — Initial pose (joints the animation does not move stay like this)
- `std::vector<std::string> names` — Joint names (in joint index order)
- `std::vector<u32> skin_joints` — Table from skin joint index to joint index (mesh vertices refer to skin joint indices)
- `std::vector<glm::mat4> inverse_bind` — Inverse bind matrix per skin joint
- `u32 joint_count() const noexcept` — Number of joints
- `u32 skin_joint_count() const noexcept` — Number of skin joints
- `i32 find_joint( std::string_view name ) const noexcept` — Index of the joint named name (-1 if none)
- `static constexpr std::string_view asset_type = "skeleton"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "スケルトン"` — Name of the asset type shown in logs
- `static result<skeleton> load( std::vector<std::byte> file, const guid& asset_id )` — Validates a converted file and turns it into a skeleton

### Functions, constants, type aliases and macros

- `inline constexpr i32 no_parent = -1` — Parent index of root joints
- `using skeleton_asset = asset::asset<skeleton>` — Skeleton asset reference
- `using skeleton_assets = asset::file_assets<skeleton>` — Skeleton asset storage
- `void local_to_model( const skeleton& skel, std::span<const joint_transform> local, std::span<glm::mat4> model ) noexcept` — Computes model-space matrices from per-joint transforms (relative to parents) (root × … × parent × self)
- `void skin_matrices( const skeleton& skel, std::span<const glm::mat4> model, std::span<glm::mat4> skin ) noexcept` — Skin matrices (model-space matrix × inverse bind matrix; in skin_joints order). Passed as is to GPU skinning

<a id="ne-anim-spring_bones-h"></a>

## `ne/anim/spring_bones.h`

Spring bones. Secondary motion that swings joint chains (hair, tails, cloth edges, ...) lagging behind the body. The computation matches VRM 1.0 SpringBone (VRMC_springBone), and the parameters mean the same, so VRM values can be used as is.

```cpp
registry.emplace<anim::spring_bones>( fox, anim::spring_bones{
    .chains = { { .joints = { "b_Tail01_012" }, .stiffness = 2.0f, .drag = 0.3f, .gravity_power = 0.3f } },
    .colliders = { { .joint = "b_Hip_01", .shape = anim::spring_sphere{ .offset = { 0.1f, 0, 0 }, .radius = 0.08f } } } } );
```

For each joint, keeps the world position of the bone tip (the next joint, or a virtual tip at the end of the chain) and its position at the previous step. Every fixed step (120 Hz), the tip moves in this order:

1. Inertia: the movement since the previous step × ( 1 − drag )
2. Restoring force: toward the bone direction of the animation pose, stiffness × time step
3. Gravity: gravity_dir × gravity_power × time step
4. Length: restores the bone length from the attached root
5. Collision: pushes the tip out of collider spheres and capsules (+ hit_radius) and restores the length

After moving, each joint's rotation is corrected by the smallest rotation from "the animation's bone direction → the computed tip direction" (this propagates to children). The result rewrites anim::pose (model and skin). It runs in the frame's secondary_animation stage, after animation_world has built the pose.

Joints are referred to by name (so they can be saved in scene files and edited in the inspector). They are resolved to indices once the skeleton has loaded. Values such as stiffness are read from spring_bones every step, so patching does not stop the motion. The computation restarts from the animation pose when it first runs, when the joint list or colliders change, when the skeleton changes, or when the entity moves farther than reset_distance in one frame (teleport).

### `ne::anim::spring_chain`(struct)

```cpp
struct spring_chain
```

Joint chain and how it swings

- `std::vector<std::string> joints` — Joint names from root to end (parent to child). If only one, follows the first child from that joint to the end. The last joint gets a virtual tip with the same direction and length as its initial pose translation (the bone from parent to itself)
- `float stiffness = 1.0f` — Strength of returning to the animation pose direction (length moved per second, m)
- `float drag = 0.4f` — Damping strength (0–1; larger stops motion sooner)
- `float gravity_power = 0.0f` — Gravity strength (length moved per second, m)
- `glm::vec3 gravity_dir = glm::vec3( 0.0f, -1.0f, 0.0f )` — Direction of gravity (world direction)
- `float hit_radius = 0.02f` — Collision radius of the bone tip (m)
- `std::vector<u32> colliders` — Indices of spring_bones::colliders it collides with (all if empty)

### `ne::anim::spring_sphere`(struct)

```cpp
struct spring_sphere
```

Collision shape attached to a joint (position relative to the joint; size in m unaffected by entity scale)

- `glm::vec3 offset = glm::vec3( 0.0f )` — Center position relative to the joint (m)
- `float radius = 0.05f` — Radius (m)

### `ne::anim::spring_capsule`(struct)

```cpp
struct spring_capsule
```

Collision capsule attached to a joint (connects two points relative to the joint)

- `glm::vec3 offset = glm::vec3( 0.0f )` — One end of the capsule (position relative to the joint, m)
- `glm::vec3 tail = glm::vec3( 0.0f )` — The other end of the capsule (position relative to the joint, m)
- `float radius = 0.05f` — Radius (m)

### `ne::anim::spring_collider`(struct)

```cpp
struct spring_collider
```

One spring bone collider (joint to attach to and shape)

- `std::string joint` — Name of the joint to attach to
- `spring_shape shape = spring_sphere{}` — Collision shape

### `ne::anim::spring_bones`(struct)

```cpp
struct spring_bones
```

Spring bone component. Add it to an entity that has an animator (and a pose)

- `std::vector<spring_chain> chains` — Joint chains to swing
- `std::vector<spring_collider> colliders` — Colliders the chains avoid
- `float reset_distance = 1.0f` — Restart the simulation if it moves more than this in one frame (m)

### `ne::anim::spring_bone_statistics`(struct)

```cpp
struct spring_bone_statistics
```

Spring bone update statistics

- `u32 entities = 0` — Entities swung in the last update()
- `u32 joints = 0` — Number of joints simulated in the last update()
- `u32 steps = 0` — Total fixed steps advanced (all entities; a step counts as one regardless of joint count)
- `double update_ms = 0.0` — Time taken by the last update() (milliseconds)

### `ne::anim::spring_bone_world`(class)

```cpp
class spring_bone_world final : non_copyable
```

Scene spring bones. One per scene, update()d on the game thread in the secondary_animation stage (registered by anim::register_systems( schedule, animation, &springs )). Swings entities with spring_bones, animator and pose in parallel with the job system

- `static constexpr float step = 1.0f / 120.0f` — Length of the fixed step that advances the spring bone simulation (seconds)
- `static constexpr u32 max_steps = 4` — Maximum number of fixed steps advanced per update() (time beyond that is discarded)
- `spring_bone_world( scene::scene& world, job::scheduler& jobs )` — Creates it with the scene and the job system that swings chains in parallel
- `void update( float delta_time )` — If delta_time is 0 (paused), does not advance and only corrects the pose with the previous tip positions (since the animation rebuilds the pose)
- `const spring_bone_statistics& statistics() const noexcept` — Statistics of the last update()

### Functions, constants, type aliases and macros

- `using spring_shape = std::variant<spring_sphere, spring_capsule>` — Collision shape (sphere or capsule)
