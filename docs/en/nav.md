# nav — Navigation (Recast / Detour)

Navigation (Recast / Detour). Recast and Detour types are not exposed.

- **Build**: `nav_builder` builds a NavMesh from triangles (`nav_builder.h`). The editor's "Bake NavMesh" collects triangles from the scene with `scene_input.h`. The file is `.nnav` (`nav_format.h`).
- **Use**: `nav_mesh` is a tiled NavMesh; query paths and nearest points with `nav_query`.
- **Move**: `crowd` moves entities with `nav_agent` to their destinations and makes them avoid each other.
- `nav_world` bundles these per scene and advances them every frame (held by `app::nav_module` in applications).

## Headers

- [`ne/nav/components.h`](#ne-nav-components-h) — NavMesh components
- [`ne/nav/crowd.h`](#ne-nav-crowd-h) — Crowds (moves agents and makes them avoid each other)
- [`ne/nav/debug_draw.h`](#ne-nav-debug_draw-h) — Debug drawing of NavMeshes, paths and agents
- [`ne/nav/nav_builder.h`](#ne-nav-nav_builder-h) — Builds NavMeshes from triangles (Recast)
- [`ne/nav/nav_format.h`](#ne-nav-nav_format-h) — NavMesh (.nnav) format
- [`ne/nav/nav_mesh.h`](#ne-nav-nav_mesh-h) — Tiled NavMeshes (Detour)
- [`ne/nav/nav_query.h`](#ne-nav-nav_query-h) — NavMesh queries (paths, rays)
- [`ne/nav/nav_types.h`](#ne-nav-nav_types-h) — Common NavMesh types
- [`ne/nav/nav_world.h`](#ne-nav-nav_world-h) — Advances the scene's navigation every frame
- [`ne/nav/scene_input.h`](#ne-nav-scene_input-h) — Collects NavMesh input from a scene

<a id="ne-nav-components-h"></a>

## `ne/nav/components.h`

NavMesh components (saved in scene files).

- nav_mesh_settings: one per scene. Agent and build settings, and the baked NavMesh (.nnav). The editor's "Bake NavMesh" builds it from scene objects and puts it in baked. Games read baked and use it with nav_query (app::nav_module registers the loader)
- nav_modifier: changes the area inside the box (using the transform of transform; impassable by default). Used when baking
- nav_agent: something that moves on the NavMesh (moved by nav::crowd; destination via nav::set_destination(); crowd.h)
- nav_link: off-mesh link (from transform's position to an end entity or end_offset; included in the NavMesh when baked)
- nav_obstacle: moving obstacle (nav::nav_world; when stopped it carves a hole in the NavMesh; when moving, agents avoid it)

### `ne::nav::nav_mesh_settings`(struct)

```cpp
struct nav_mesh_settings
```

NavMesh settings component (one per scene; agent size, build settings, baked result)

- `agent_type agent` — Agent size and movement limits
- `build_settings build` — Build settings
- `asset::asset<nav_mesh> baked` — Baked NavMesh

### `ne::nav::nav_modifier`(struct)

```cpp
struct nav_modifier
```

Component that changes the area of a region (non-walkable, water, ...)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — Half size of the box (m; local)
- `area_id area = not_walkable` — Area applied to the region

### `ne::nav::nav_link`(struct)

```cpp
struct nav_link
```

Component linking two separate points (dropping down, jumps, ladders, ...)

- `entt::entity end = entt::null` — End entity (end_offset if absent; can be moved to place it)
- `glm::vec3 end_offset = glm::vec3( 0.0f, 0.0f, 2.0f )` — End point of the link (local to this entity; used when there is no end entity)
- `float radius = 0.5f` — Connects the link's ends to the NavMesh within this radius (m)
- `bool bidirectional = true` — Traversable in both directions
- `area_id area = ground` — Link area
- `link_kind kind = link_kind::jump` — Link kind

### `ne::nav::nav_agent`(struct)

```cpp
struct nav_agent
```

Component of an agent moving on the NavMesh (moved by nav::crowd)

- `float speed = 3.5f` — Maximum speed (m/s)
- `float acceleration = 8.0f` — Acceleration (m/s²)
- `float stopping_distance = 0.2f` — Stops when within this distance of the destination (m)
- `float priority = 1.0f` — Avoidance priority (larger yields less; greater than 0)
- `bool face_movement = true` — Turn toward the movement direction (local +Z is forward)

### `ne::nav::obstacle_box_shape`(struct)

```cpp
struct obstacle_box_shape
```

Obstacle shape (local; transform's scale applied)

- `glm::vec3 half_extents = glm::vec3( 0.5f )` — Half size of the box (m; the transform position is the center)

### `ne::nav::obstacle_cylinder_shape`(struct)

```cpp
struct obstacle_cylinder_shape
```

Cylinder obstacle shape

- `float radius = 0.5f` — Radius of the cylinder (m; the transform position is the bottom)
- `float height = 1.0f` — Height (m)

### `ne::nav::nav_obstacle`(struct)

```cpp
struct nav_obstacle
```

Moving obstacle component (carves a hole in the NavMesh or is avoided by crowds)

- `std::variant<obstacle_box_shape, obstacle_cylinder_shape> shape = obstacle_box_shape{}` — Shape of the obstacle (box or cylinder)
- `bool carve = true` — Carves a hole when stopped (when the baked NavMesh uses dynamic_obstacles)
- `float carve_delay = 0.5f` — Time from stopping to cutting a hole (seconds)

### Functions, constants, type aliases and macros

- `void register_components( scene::component_registry& components )` — nav_mesh_settings, nav_modifier, nav_link, nav_agent, nav_obstacle (and agent_type, build_settings, shape and link kind types). The owner registers the NavMesh loader (components.types().asset_loader<nav_mesh>())
- `obstacle_shape world_obstacle_shape( const nav_obstacle& obstacle, const scene::transform& pose )` — World shape of an obstacle (pose is world_pose; scale applied; boxes use only rotation about the Y axis)
- `const nav_mesh* baked_nav_mesh( const entt::registry& registry )` — The baked NavMesh of the scene's nav_mesh_settings (nullptr if not loaded or absent)

<a id="ne-nav-crowd-h"></a>

## `ne/nav/crowd.h`

Crowds: move entities with nav_agent to destinations on the NavMesh while avoiding each other.

```cpp
registry.emplace<nav::nav_agent>( e );                     // components.h (saved in the scene)
nav::set_destination( registry, e, target );
crowd.update( registry, mesh, frame.delta_time, &jobs );   // every frame (app::nav_module calls it in the game stage)
if( nav::status_of( registry, e ) == nav::agent_status::arrived ) { … }
```

One update():

1. Path: find_path for those whose destination changed (up to path_searches_per_update searches per update; the rest wait their turn). While moving, the path is searched again every replan_interval. When the NavMesh changes (rebaked or loaded), everyone searches again
2. Desired velocity: toward the next corner. Slows to a stoppable speed before the destination
3. Avoidance (ORCA, on the XZ plane): a velocity that does not collide for time_horizon seconds with nearby agents (looked up in a grid; up to max_neighbors nearest within neighbor_radius). The share of yielding is the ratio of priorities. Each agent is independent, so this runs in parallel as jobs
4. Move: changes velocity within the acceleration limit, slides on the NavMesh (stopping at walls), takes the height from the polygon and writes the transform. Entities with physics::character_controller do not move the transform; instead it becomes the velocity of physics::character_input (slopes, steps and collisions are handled by physics; the physics stage comes after the game stage)
- Agent radius and height come from the NavMesh's agent (agent_type at bake time). The entity must have no parent
- Arrived agents remain avoidance targets and return to their destination if pushed away
- obstacles: moving obstacles (circles) that do not carve holes. They are avoided and do not yield
- tiles_changed(): NavMesh tiles were rebuilt (obstacles). Agents in those tiles or with paths through them re-search
- Off-mesh links: when a path reaches a link's start, the agent becomes on_link and crosses to the end (jumps follow a parabola, ladders at half speed; physics characters are also moved directly by position). While crossing, no avoidance and no re-search (destination changes take effect after crossing)
- State (nav_agent_state) is not saved

### `ne::nav::agent_status`(enum)

```cpp
enum class agent_status : u8
```

Agent state

- `idle` — No destination
- `waiting` — Waiting for its turn to search a path
- `moving` — Moving toward the destination
- `arrived` — Arrived (within stopping_distance of the destination)
- `unreachable` — No path reaches the destination (stopped at the nearest reachable point)
- `on_link` — Crossing an off-mesh link (nav_agent_state::link is the kind)

### `ne::nav::path_corner`(struct)

```cpp
struct path_corner
```

A path corner. With link, reached from the previous corner by crossing an off-mesh link of that kind

- `glm::vec3 position = glm::vec3( 0.0f )` — Corner position
- `std::optional<link_kind> link` — Kind of link crossed from the previous corner to here (normal walking if none)

### `ne::nav::nav_agent_state`(struct)

```cpp
struct nav_agent_state
```

Current agent state (written by crowd; read only)

- `agent_status status = agent_status::idle` — State
- `glm::vec3 destination = glm::vec3( 0.0f )` — Destination
- `glm::vec3 velocity = glm::vec3( 0.0f )` — The current velocity (m/s)
- `std::vector<path_corner> path` — Corners of the remaining path (the last is the destination; the nearest point if it cannot be reached)
- `std::optional<link_kind> link` — Kind of off-mesh link being crossed (while on_link)

### `ne::nav::crowd_desc`(struct)

```cpp
struct crowd_desc
```

Crowd settings

- `query_filter filter` — Traversable areas and costs (same for everyone)
- `u32 path_searches_per_update = 32` — Maximum paths searched per update()
- `float replan_interval = 2.0f` — Interval for re-planning the path while moving (seconds)
- `float neighbor_radius = 5.0f` — Radius for finding others to avoid (meters)
- `u32 max_neighbors = 10` — Maximum nearby agents considered when avoiding
- `float time_horizon = 1.5f` — How many seconds ahead it avoids collisions (seconds)

### `ne::nav::obstacle_disc`(struct)

```cpp
struct obstacle_disc
```

A circle to avoid (a moving obstacle that does not carve)

- `glm::vec3 position = glm::vec3( 0.0f )` — Position
- `glm::vec3 velocity = glm::vec3( 0.0f )` — Velocity (m/s)
- `float radius = 0.5f` — Radius (m)

### `ne::nav::crowd_statistics`(struct)

```cpp
struct crowd_statistics
```

Crowd update statistics

- `u32 agents = 0` — Number of agents being moved
- `u32 path_searches = 0` — Number of paths searched in the previous update()
- `u32 waiting = 0` — Number waiting for their turn to search a path after the previous update()
- `float milliseconds = 0.0f` — Time taken by the last update() (milliseconds)

### `ne::nav::crowd`(class)

```cpp
class crowd final
```

Crowd: moves entities with nav_agent to their destinations and makes them avoid each other

- `explicit crowd( const crowd_desc& desc = {} )` — Creates it with settings
- `void update( entt::registry& registry, const nav_mesh* mesh, float delta_time, job::scheduler* jobs = nullptr, std::span<const obstacle_disc> obstacles = {} )` — Does nothing without mesh (waits for loading). If delta_time is 0, only searches paths (stationary)
- `void tiles_changed( entt::registry& registry, std::span<const tile_coord> tiles )` — Notifies that tiles changed (paths are re-searched)
- `void mesh_replaced() noexcept` — The NavMesh passed in was rebuilt (contents differ even at the same address). Paths and search are rebuilt in the next update()
- `const crowd_statistics& statistics() const noexcept` — Statistics of the last update()

### Functions, constants, type aliases and macros

- `void set_destination( entt::registry& registry, entt::entity agent, const glm::vec3& destination )` — Sets an agent's destination
- `void stop( entt::registry& registry, entt::entity agent )` — Clears the agent's destination and stops it where it is
- `agent_status status_of( const entt::registry& registry, entt::entity agent ) noexcept` — Agent state

<a id="ne-nav-debug_draw-h"></a>

## `ne/nav/debug_draw.h`

Draws the NavMesh, paths and agents as debug-draw lines (scene::debug_draw). Polygon outlines are drawn in their area color, lifted slightly (so they are not buried in the ground). Agents: a ring of their radius (colored by state: moving green, arrived light blue, waiting or stopped gray, unreachable orange), the remaining path, and a velocity arrow. Obstacles: box and cylinder outlines

### `ne::nav::nav_draw_options`(struct)

```cpp
struct nav_draw_options
```

How NavMesh lines are shown

- `float lift = 0.05f` — Height to lift lines above the NavMesh (meters; so they are not buried in the ground)
- `bool depth_test = true` — Hide lines behind objects
- `float width = 1.5f` — Line width (pixels)

### Functions, constants, type aliases and macros

- `glm::vec4 area_color( area_id area ) noexcept` — Line color of an area (light blue for ground, others derived from the ID)
- `void draw_nav_mesh( const nav_mesh& mesh, scene::debug_draw& debug, const nav_draw_options& options = {} )` — Draws NavMesh polygons as lines
- `void draw_nav_path( const nav_path& path, scene::debug_draw& debug, const glm::vec4& color = scene::debug_color::yellow, float lift = 0.1f )` — Draws a path as lines (lifted by lift)
- `void draw_nav_agents( const entt::registry& registry, float radius, scene::debug_draw& debug )` — Draws agents as circles
- `void draw_nav_obstacles( const entt::registry& registry, scene::debug_draw& debug )` — Draws nav_obstacle shapes as lines (orange)
- `void draw_nav_links( std::span<const off_mesh_link> links, scene::debug_draw& debug, const glm::vec4& color = glm::vec4( 0.9f, 0.4f, 1.0f, 1.0f ) )` — Off-mesh links (arcs for jumps, lines otherwise; radius rings at the ends, a direction arrow; only the end for one-way)

<a id="ne-nav-nav_builder-h"></a>

## `ne/nav/nav_builder.h`

Builds a NavMesh from triangles (Recast: voxelizes to find walkable space, splits into regions, and turns them into polygons).

```cpp
nav::build_input input;                            // world triangles (nav::collect_build_input() collects them from the scene)
input.vertices = …; input.indices = …;
auto mesh = nav::build_nav_mesh( input, agent, settings, &jobs );
```

- Built per tile (in parallel if jobs is given, otherwise in order on this thread). The range is the box enclosing the input triangles
- Among triangle areas (areas; all ground if empty), slopes steeper than max_slope are impassable. 0 is impassable
- area_volume: changes the area inside the box (0 makes it impassable). The box applies as its convex hull projected onto XZ plus its Y range
- links: off-mesh links (also kept in nav_mesh::links())
- build_tile(): builds just one tile (for rebuilds). Empty if nothing is walkable

### `ne::nav::area_volume`(struct)

```cpp
struct area_volume
```

Range that changes the area (a box)

- `glm::mat4 world = glm::mat4( 1.0f )` — Transform of the box (the center is the origin)
- `glm::vec3 half_extents = glm::vec3( 0.5f )` — Half size of the box (m)
- `area_id area = not_walkable` — Area applied to the region

### `ne::nav::build_input`(struct)

```cpp
struct build_input
```

Input for building a NavMesh (triangles and area regions)

- `std::vector<glm::vec3> vertices` — Vertices (world space)
- `std::vector<u32> indices` — Vertex indices of the triangles (3 per triangle)
- `std::vector<area_id> areas` — Area of each triangle (all ground if empty)
- `std::vector<area_volume> volumes` — Regions that change areas
- `std::vector<off_mesh_link> links` — Goes in the tile containing its start (ends connect to the NavMesh within radius)

### `ne::nav::build_stats`(struct)

```cpp
struct build_stats
```

Counts of the build result

- `u32 tiles = 0` — Number of tiles with walkable areas
- `u32 polygons = 0` — Number of polygons
- `float milliseconds = 0.0f` — Time taken (milliseconds)

### Functions, constants, type aliases and macros

- `result<nav_mesh> build_nav_mesh( const build_input& input, const agent_type& agent, const build_settings& settings, job::scheduler* jobs = nullptr, build_stats* stats = nullptr )` — Builds a NavMesh from triangles (tiles in parallel with jobs)
- `result<std::vector<u8>> build_tile( const build_input& input, const nav_mesh& mesh, tile_coord at )` — Builds one tile with mesh's origin, agent and build settings (pass to mesh.baked()->add())

<a id="ne-nav-nav_format-h"></a>

## `ne/nav/nav_format.h`

NavMesh file (.nnav) format. Places the following chunks in asset::chunk_file storage (header, table of contents, chunks):

```cpp
INFO  nav_info × 1              agent, build settings, origin, tile limit
NAME  char                       agent name (UTF-8, no terminator)
LINK  link_record × link count   off-mesh links (empty if none)
TILE  tile_record × count        baked tiles (layer 0), or intermediate-data layers of a NavMesh using moving obstacles
DATA  byte                       concatenated tile data (offset and size from tile_record)
```

The header's asset_guid is the NavMesh GUID (none for freshly baked ones). Little endian.

### `ne::nav::nav_format::nav_info`(struct)

```cpp
struct nav_info
```

Content of the INFO chunk (agent and build settings)

- `float radius` — Agent radius (m). The values down to max_slope below are those of agent_type
- `float height` — Agent height (m)
- `float max_climb` — Climbable step height (m)
- `float max_slope` — Walkable slope angle (degrees)
- `float cell_size` — Voxel size in XZ (m). The values down to max_obstacles below are those of build_settings
- `float cell_height` — Voxel height (m)
- `u32 tile_size` — Tile size (cells)
- `float max_edge_length` — Maximum edge length (m)
- `float max_simplification` — Maximum error when simplifying contours (cells)
- `u32 min_region_cells` — Minimum number of cells in a region
- `u32 merge_region_cells` — Regions smaller than this merge with neighbors
- `float detail_sample_distance` — Detail mesh sample spacing (cells)
- `float detail_max_error` — Maximum detail mesh error (cells)
- `u32 dynamic_obstacles` — Use moving obstacles (0 / 1)
- `u32 max_obstacles` — Maximum number of moving obstacles
- `float origin[ 3 ]` — XZ corner of tile (0, 0). The values down to max_tiles below are those of nav_mesh_desc
- `u32 max_tiles` — Maximum number of tiles

### `ne::nav::nav_format::link_record`(struct)

```cpp
struct link_record
```

One link in the LINK chunk

- `float start[ 3 ]` — Start
- `float end[ 3 ]` — End
- `float radius` — Radius (m)
- `u32 bidirectional` — Can be crossed both ways (0 / 1)
- `u32 area` — Area of the link (area_id)
- `u32 kind` — Kind of link (link_kind)

### `ne::nav::nav_format::tile_record`(struct)

```cpp
struct tile_record
```

One tile in the TILE chunk

- `i32 x` — Tile x
- `i32 z` — Tile z
- `u32 layer` — Tile layer
- `u32 size` — Size of the tile data in bytes
- `u64 offset` — Position of the tile data within the DATA chunk (bytes)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'N', 'V' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version (raise it when it changes; other versions are not loaded and are rebaked)
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one nav_info)
- `inline constexpr u32 chunk_name = make_fourcc( 'N', 'A', 'M', 'E' )` — ID of the NAME chunk (contains the agent name)
- `inline constexpr u32 chunk_links = make_fourcc( 'L', 'I', 'N', 'K' )` — ID of the LINK chunk (contains the links as a sequence of link_record)
- `inline constexpr u32 chunk_tiles = make_fourcc( 'T', 'I', 'L', 'E' )` — ID of the TILE chunk (contains the tile table of contents as a sequence of tile_record)
- `inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' )` — ID of the DATA chunk (contains the tile data)

<a id="ne-nav-nav_mesh-h"></a>

## `ne/nav/nav_mesh.h`

Tiled NavMesh (wraps Detour's dtNavMesh; Recast and Detour types are not exposed).

```cpp
nav::nav_mesh mesh = nav::build_nav_mesh( input, agent, settings ).value();   // build (nav_builder.h)
nav::nav_query query( mesh );                                                   // query (nav_query.h)
std::vector<std::byte> file = mesh.write();                                     // write to .nnav
```

- Tiles form an XZ grid (edge settings.cell_size × settings.tile_size meters, origin origin()). Do not query the same NavMesh while changing tiles (do them in sequence on the same thread)
- How tiles are held depends on the build settings (settings().dynamic_obstacles), and only one of the two is used:- baked(): holds baked tiles (Detour data) as they are. Add, remove, replace (the basis for rebuilding, loading and discarding)- obstacles(): holds intermediate tile data (DetourTileCache layers; one tile can have several layers at different heights) and builds tiles from it. Makes the inside of moving obstacles (boxes, cylinders) impassable and rebuilds the tiles they touch
- Polygon refs are 32 bits (tile bits + polygon bits = 22). Maximum polygons per tile is 2^(22 − tile bits)
- .nnav: agent, build settings, origin, tile limit, off-mesh links, and tiles (Detour data) or intermediate data (format in ne/nav/nav_format.h). Readable with asset::file_assets<nav_mesh> (asset_type "navmesh")
- clone(): a copy with the same tiles, intermediate data and links (the as-baked form before holes are carved)

### `ne::nav::nav_mesh_desc`(struct)

```cpp
struct nav_mesh_desc
```

Settings for creating an empty NavMesh

- `agent_type agent` — Agent size and movement limits
- `build_settings settings` — Build settings
- `glm::vec3 origin = glm::vec3( 0.0f )` — XZ corner of tile (0, 0) (Y unused)
- `u32 max_tiles = 256` — Maximum number of tiles (rounded up to a power of two; at most 2^14)

### `ne::nav::tile_layer`(struct)

```cpp
struct tile_layer
```

One intermediate-data layer of a NavMesh tile with moving obstacles (built by nav_builder)

- `tile_coord at` — Tile position
- `u32 layer = 0` — Layer within the tile (from 0)
- `std::span<const u8> data` — Intermediate data

### `ne::nav::nav_mesh`(class)

```cpp
class nav_mesh final
```

Tiled NavMesh (wraps Detour's dtNavMesh)

- `static constexpr std::string_view asset_type = "navmesh"` — Asset type name
- `static constexpr std::string_view label = "NavMesh"` — Type name shown in logs
- `static result<nav_mesh> create( const nav_mesh_desc& desc )` — Creates an empty NavMesh
- `static result<nav_mesh> from_layers( const nav_mesh_desc& desc, std::span<const tile_layer> layers, std::span<const off_mesh_link> link_list )` — Creates from intermediate data (desc.settings.dynamic_obstacles must be set). links are added when tiles are built
- `static result<nav_mesh> read( std::span<const std::byte> file )` — Reads a file (.nnav)
- `static result<nav_mesh> load( std::vector<std::byte> file, const guid& asset_id )` — Loads a cooked file (used by asset::file_assets)
- `std::vector<std::byte> write() const` — Writes a file (.nnav)
- `result<nav_mesh> clone() const` — Makes a copy with the same tiles, intermediate data and links (fails if out of memory)
- `baked_tiles* baked() noexcept` — How tiles are held (exactly one is non-null)
- `const baked_tiles* baked() const noexcept` — Baked tiles (nullptr if none)
- `obstacle_tiles* obstacles() noexcept` — Moving obstacle tiles (nullptr if none)
- `const obstacle_tiles* obstacles() const noexcept` — Moving obstacle tiles (nullptr if none)
- `bool has_tile( tile_coord at ) const` — The tile at at exists
- `std::vector<tile_coord> tiles() const` — Returns the positions of the existing tiles
- `u32 polygon_count() const` — Number of polygons
- `void set_links( std::span<const off_mesh_link> all )` — Off-mesh links (as baked). Baked tiles also contain them in the tile data. Tiles built from intermediate data add these when built (before obstacle_tiles::build())
- `std::span<const off_mesh_link> links() const noexcept` — Links
- `tile_coord tile_of( const glm::vec3& position ) const noexcept` — Tile containing the position
- `float tile_width() const noexcept` — Edge length of a tile (meters)
- `const agent_type& agent() const noexcept` — Agent size and movement limits
- `const build_settings& settings() const noexcept` — Build settings
- `glm::vec3 origin() const noexcept` — Origin of the tile grid
- `const guid& id() const noexcept` — GUID of the asset (only when loaded as an asset)
- `std::optional<glm::vec3> intersect( const glm::vec3& origin_point, const glm::vec3& direction, float max_distance = 1000.0f ) const` — The first point on the NavMesh hit by a ray (for choosing a destination by clicking, editor tools). Narrows down by tile boxes and tests polygons in turn
- `void for_each_polygon( const std::function<void( std::span<const glm::vec3> points, area_id area )>& visit ) const` — Polygon outlines (debug drawing, tests). points are polygon vertices (convex, world)

#### `impl`(struct)

```cpp
struct impl
```

Contents known only to engine/src/nav (nav_query uses Detour's NavMesh)

- `impl& internals() noexcept` — Detour instance (used only inside engine/src/nav)
- `const impl& internals() const noexcept` — Detour instance (used only inside engine/src/nav)

### `ne::nav::baked_tiles`(class)

```cpp
class baked_tiles final
```

Baked tiles (Detour data; built by nav_builder's build_tile())

- `result<void> add( tile_coord at, std::span<const u8> data )` — Places a tile (replaces one at the same place; empty data is the same as remove())
- `void remove( tile_coord at )` — Removes a tile

### `ne::nav::box_obstacle`(struct)

```cpp
struct box_obstacle
```

Shape of a hole-carving obstacle (world). Holes are expanded by the agent radius

- `glm::vec3 center = glm::vec3( 0.0f )` — Center (m)
- `glm::vec3 half_extents = glm::vec3( 0.5f )` — Half size (m)
- `float yaw = 0.0f` — Rotation about the Y axis (radians)

### `ne::nav::cylinder_obstacle`(struct)

```cpp
struct cylinder_obstacle
```

Cylinder obstacle (world)

- `glm::vec3 bottom = glm::vec3( 0.0f )` — Center of the cylinder's bottom (m)
- `float radius = 0.5f` — Radius (m)
- `float height = 2.0f` — Height (m)

### `ne::nav::obstacle_tiles`(class)

```cpp
class obstacle_tiles final
```

Tiles built from intermediate data, and moving obstacles

- `result<obstacle_id> add( const obstacle_shape& shape )` — An error if the limit (settings().max_obstacles) is exceeded
- `void remove( obstacle_id id )` — Removes an obstacle
- `bool update( u32 max_tiles, std::vector<tile_coord>* changed = nullptr )` — Applies obstacle changes to tiles (rebuilding up to max_tiles per call). Returns true when everything is applied and adds rebuilt tiles to changed

#### `parts`(struct)

```cpp
struct parts
```

DetourTileCache(engine/src/nav/tile_cache.h)

### Functions, constants, type aliases and macros

- `using nav_mesh_assets = asset::file_assets<nav_mesh>` — NavMesh asset storage
- `using obstacle_shape = std::variant<box_obstacle, cylinder_obstacle>` — Shape of the obstacle (box or cylinder)
- `using obstacle_id = u32` — Obstacle number (0 means none)

<a id="ne-nav-nav_query-h"></a>

## `ne/nav/nav_query.h`

NavMesh queries (wraps Detour's dtNavMeshQuery).

```cpp
nav::nav_query query( mesh );
nav::nav_path path = query.find_path( from, to );          // points connecting corners (nearest point if unreachable)
auto hit = query.raycast( from, to );                      // whether going straight on the NavMesh hits a wall
auto p = query.nearest_point( position );                  // nearest point on the NavMesh
```

- Positions are first snapped to a NavMesh polygon (the nearest polygon within the search_extent box; fails if none)
- query_filter: cost per area (multiplied into distance; default 1) and areas not traversed
- A query keeps mid-search state, so create one per thread. Destroy before mesh. Do not use while mesh tiles are being changed

### `ne::nav::query_filter`(class)

```cpp
class query_filter
```

How areas are treated when searching paths (excluded areas and costs)

- `query_filter() noexcept` — Creates one where all areas are traversable at cost 1
- `void set_cost( area_id area, float area_cost ) noexcept` — Sets the cost of an area (multiplied by distance; values below 1 are not used, because the search could no longer guarantee the shortest path)
- `void exclude( area_id area, bool on = true ) noexcept` — Excludes an area
- `float cost( area_id area ) const noexcept` — Area cost
- `bool excluded( area_id area ) const noexcept` — Area is excluded

### `ne::nav::path_link`(struct)

```cpp
struct path_link
```

An off-mesh link in a path (crossing from points[ corner ] to points[ corner + 1 ])

- `u32 corner = 0` — Index of the corner before the link
- `link_kind kind = link_kind::jump` — Link kind

### `ne::nav::nav_path`(struct)

```cpp
struct nav_path
```

Found path (corners and links)

- `std::vector<glm::vec3> points` — From the start (snapped) to the end (snapped). Empty if not found
- `std::vector<path_link> links` — Off-mesh links crossed along the path (in points order)
- `bool complete = false` — Reaches the end (if false, up to the nearest reachable point)
- `bool found() const noexcept` — A path was found

### `ne::nav::raycast_hit`(struct)

```cpp
struct raycast_hit
```

Raycast result on the NavMesh

- `bool hit = false` — Hit a wall (NavMesh edge)
- `glm::vec3 position = glm::vec3( 0.0f )` — The point hit (if nothing is hit, the NavMesh point directly above the end)
- `glm::vec3 normal = glm::vec3( 0.0f )` — Direction of the wall hit (XZ)
- `float fraction = 1.0f` — Where along start to end it hit (0–1)

### `ne::nav::query_options`(struct)

```cpp
struct query_options
```

Query settings

- `glm::vec3 search_extent = glm::vec3( 2.0f, 4.0f, 2.0f )` — Half size of the box searched when snapping a position to the NavMesh (m)
- `u32 max_nodes = 2048` — Maximum number of polygons opened in the search
- `u32 max_path_polygons = 512` — Maximum polygons in a path

### `ne::nav::nav_query`(class)

```cpp
class nav_query final
```

NavMesh queries (wraps Detour's dtNavMeshQuery)

- `explicit nav_query( const nav_mesh& mesh, const query_options& options = {} )` — Creates it with a NavMesh and settings
- `std::optional<glm::vec3> nearest_point( const glm::vec3& position, const query_filter& filter = {} )` — Nearest point on the NavMesh (nullopt if none)
- `nav_path find_path( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} )` — Finds a path from from to to
- `std::optional<raycast_hit> raycast( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} )` — Moves straight from the start to the end on the NavMesh and checks whether it hits a wall (none if the start is not on the NavMesh)

<a id="ne-nav-nav_types-h"></a>

## `ne/nav/nav_types.h`

Common NavMesh types (ne::nav).

- Coordinates are world (meters, +Y up). Tiles split the XZ plane into squares (not split vertically)
- Area: traversal kind per triangle or polygon (0–62). 0 is "impassable". Default is ground (1). Identified by number, not name (the game decides meanings and assigns costs with query_filter)
- A separate NavMesh per agent type (different radius, height, step and slope mean different walkable space)

### `ne::nav::agent_type`(struct)

```cpp
struct agent_type
```

Walking agent size and movement limits

- `std::string name = "default"` — Agent type name
- `float radius = 0.4f` — Agent radius (meters; it walks this far away from walls)
- `float height = 1.8f` — Agent height (meters; the clearance needed above its head)
- `float max_climb = 0.4f` — Height of steps it can climb up and down (meters)
- `float max_slope = 45.0f` — Walkable slope angle (degrees)

### `ne::nav::build_settings`(struct)

```cpp
struct build_settings
```

Build settings (balance between detail and speed)

- `float cell_size = 0.2f` — Voxel size in XZ (meters; about half the radius)
- `float cell_height = 0.1f` — Voxel size in Y (meters)
- `u32 tile_size = 64` — Cells per tile edge (edge = cell_size × tile_size meters)
- `float max_edge_length = 12.0f` — Maximum polygon edge length (meters; 0 is unlimited)
- `float max_simplification = 1.3f` — Allowed deviation when simplifying contours (cells)
- `u32 min_region_cells = 64` — Isolated islands smaller than this are discarded (cells)
- `u32 merge_region_cells = 400` — Regions smaller than this merge with neighbors (cells)
- `float detail_sample_distance = 6.0f` — Height detail sample spacing (cells; 0 builds no detail)
- `float detail_max_error = 1.0f` — Allowed height detail deviation (multiple of cell_height)
- `bool dynamic_obstacles = false` — Allows holes to be carved by moving obstacles (nav_obstacle). Tile intermediate data (DetourTileCache layers) is also stored in .nnav, and tiles are built from it when loading (no height detail; .nnav gets larger). tile_size plus the border must be at most 255 cells
- `u32 max_obstacles = 256` — Maximum number of obstacles that can cut holes at the same time

### `ne::nav::link_kind`(enum)

```cpp
enum class link_kind : u8
```

How an off-mesh link (connecting separate parts of the NavMesh: jumps, drops, ladders) is crossed. The game chooses animations

- `walk` — Crossed by walking straight
- `jump` — Crossed by jumping in a parabola
- `climb` — Crossed straight (a ladder; at half walking speed)

### `ne::nav::off_mesh_link`(struct)

```cpp
struct off_mesh_link
```

Link connecting two separate points

- `glm::vec3 start = glm::vec3( 0.0f )` — Start point (world)
- `glm::vec3 end = glm::vec3( 0.0f )` — End
- `float radius = 0.5f` — Connects the link's ends to the NavMesh within this radius (m)
- `bool bidirectional = true` — Can also be crossed in reverse
- `area_id area = ground` — Area of the link (cost and exclusion are decided by query_filter)
- `link_kind kind = link_kind::jump` — Link kind

### `ne::nav::tile_coord`(struct)

```cpp
struct tile_coord
```

Tile position

- `i32 x = 0` — Tile x
- `i32 z = 0` — Tile z

### Functions, constants, type aliases and macros

- `using area_id = u8` — Area number
- `inline constexpr area_id not_walkable = 0` — Non-walkable area
- `inline constexpr area_id ground = 1` — Ground area
- `inline constexpr u32 area_count = 63` — Number of area IDs (0–62)
- `inline glm::vec3 link_point( const glm::vec3& from, const glm::vec3& to, link_kind kind, float t ) noexcept` — Position partway across a link (t: 0–1). Jumps follow a parabola (height 1/4 of the horizontal distance, at least 0.3 m, plus any rise). Moved by crowd, drawn by debug drawing

<a id="ne-nav-nav_world-h"></a>

## `ne/nav/nav_world.h`

Advances scene navigation together every frame (held by app::nav_module, which calls update() in the game stage):

```cpp
nav::nav_world world;
world.update( registry, frame.delta_time, &jobs );   // with the baked NavMesh (nav_mesh_settings::baked)
nav::nav_query query( *world.mesh() );               // the current NavMesh including obstacle holes
```

1. NavMesh: uses the baked one (once loaded). With dynamic_obstacles it makes a copy (because it cuts holes) and uses that. When the baked one is replaced, the copy is rebuilt (holes are cut again)
2. Obstacles (nav_obstacle): cuts a hole once one stays put (position within obstacle_move_tolerance, rotation within 3°) for carve_delay seconds, and restores it when it moves. Holes of removed or destroyed obstacles are restored too. Touched tiles are rebuilt obstacle_tiles_per_update at a time, and the crowd is notified when done (crowd::tiles_changed()). Obstacles without a hole (moving, carve false, or a NavMesh that is not dynamic) become circles the crowd avoids (obstacle_disc; boxes use the circumscribed circle in XZ)
3. Advances the crowd (crowd)

After emptying the scene, clear the state with clear() (references to the baked NavMesh, the copy and its holes, obstacle records, and crowd paths and searches; app::nav_module's clear_scene()). Otherwise, if the next scene's NavMesh lands at the address of the discarded one, the old copy keeps being used

### `ne::nav::nav_world_desc`(struct)

```cpp
struct nav_world_desc
```

Navigation summary settings

- `crowd_desc crowd` — Crowd settings
- `u32 obstacle_tiles_per_update = 4` — Maximum obstacle tiles rebuilt per update()
- `float obstacle_move_tolerance = 0.05f` — Maximum position change at which an obstacle counts as stopped (meters)

### `ne::nav::nav_world`(class)

```cpp
class nav_world final
```

Scene navigation summary (obstacle holes, crowd)

- `explicit nav_world( const nav_world_desc& desc = {} )` — Creates it with settings
- `void update( entt::registry& registry, float delta_time, job::scheduler* jobs = nullptr )` — Advances using the baked NavMesh found by baked_nav_mesh( registry )
- `void update( entt::registry& registry, const nav_mesh* baked, float delta_time, job::scheduler* jobs = nullptr )` — Re-carves obstacle holes and advances the crowd
- `void clear()` — Clears all state, back to as created (references from crowd() remain usable). Settings (nav_world_desc) are kept
- `const nav_mesh* mesh() const noexcept` — The NavMesh in use now (including obstacle holes; nullptr if none)
- `nav::crowd& crowd() noexcept` — Crowd
- `u32 carved_obstacles() const noexcept` — Number of obstacles carving holes
- `bool obstacles_up_to_date() const noexcept` — All hole changes have been applied to tiles

<a id="ne-nav-scene_input-h"></a>

## `ne/nav/scene_input.h`

Collects NavMesh input from a scene (used by the editor's "Bake NavMesh").

- Walkable surfaces: shapes of non-moving objects (only physics::collider with no rigid_body; sensors excluded). Boxes, spheres and capsules become triangles; meshes (physics::mesh_shape) are read from the cooked .nmesh in assets (skipped with a note in warnings if assets is missing or the mesh cannot be read). Transforms are world transforms (following parents). Shape scale is the same as physics (per axis for boxes, the xyz maximum for spheres and capsules)
- Render-only objects (meshes without colliders) are not used (unwalkable decorations are excluded)
- nav_modifier boxes go into volumes, nav_link into links (collect_links())

### Functions, constants, type aliases and macros

- `build_input collect_build_input( const entt::registry& registry, const asset::asset_database* assets = nullptr, std::vector<std::string>* warnings = nullptr )` — Collects NavMesh input (triangles and area regions) from a scene
- `std::vector<off_mesh_link> collect_links( const entt::registry& registry )` — The scene's nav_links (world; end_offset if the end entity is missing or destroyed)
