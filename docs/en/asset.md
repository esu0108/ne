# asset — Asset formats and loading

Asset formats (converted files) and the loading foundation.

**Source files and converted files**

- Next to each source file (`.gltf`, `.png`, `.wav`, ...) sits a meta file `<source file>.nmeta` (GUID and conversion settings) (`meta_file.h`).
- `ne_cook` turns source files into converted files (`.nmesh`, `.ntex`, `.nsound`, ...) and writes the list `asset_manifest.txt`. Games use `asset_database` to look up converted files by GUID or source file name.
- Use the constants in `extensions.h` for extension strings.

**Loading**

- `asset<T>` is a reference-counted strong reference with the states loading / ready / failed (`asset.h`). Contents can be read only once ready.
- `asset_loader` reads and stages files on workers and finishes them in the owner thread's `update()`. The same GUID is read once and shared by all references (`asset_loader.h`).
- Assets not sent to the GPU (sounds, skeletons, clips) use `file_assets.h`; those sent to the GPU use `mesh_assets` / `texture_assets` in `render`.

**Formats**: each `*_format.h` defines a converted file format, and each `*_file.h` provides a view that reads it without copying, plus a writer. Versioned formats are currently at version 1.

## Headers

- [`ne/asset/animation_file.h`](#ne-asset-animation_file-h) — Writing .nanim and a view for reading it
- [`ne/asset/animation_format.h`](#ne-asset-animation_format-h) — Animation clip (.nanim) format
- [`ne/asset/asset.h`](#ne-asset-asset-h) — Reference-counted asset handles and storage
- [`ne/asset/asset_database.h`](#ne-asset-asset_database-h) — The list of cooked assets (asset_manifest.txt)
- [`ne/asset/asset_loader.h`](#ne-asset-asset_loader-h) — The foundation for asynchronous asset loading
- [`ne/asset/asset_references.h`](#ne-asset-asset_references-h) — Finds asset names in game code
- [`ne/asset/brdf_lut_format.h`](#ne-asset-brdf_lut_format-h) — Format of the BRDF table for environment lighting
- [`ne/asset/chunk_file.h`](#ne-asset-chunk_file-h) — Common layout of chunk-based files
- [`ne/asset/ddgi_file.h`](#ne-asset-ddgi_file-h) — Reading and writing .nddgi and .nddgibrick
- [`ne/asset/ddgi_format.h`](#ne-asset-ddgi_format-h) — DDGI format
- [`ne/asset/environment_file.h`](#ne-asset-environment_file-h) — A view for reading .nibl
- [`ne/asset/environment_format.h`](#ne-asset-environment_format-h) — Environment (.nibl) format
- [`ne/asset/extensions.h`](#ne-asset-extensions-h) — ne file extensions
- [`ne/asset/file_assets.h`](#ne-asset-file_assets-h) — Storage for assets that only need to be read from a file
- [`ne/asset/font_format.h`](#ne-asset-font_format-h) — Font (.nfont) format
- [`ne/asset/gltf_references.h`](#ne-asset-gltf_references-h) — Files referenced by .gltf and URI rewriting
- [`ne/asset/irradiance_volume_file.h`](#ne-asset-irradiance_volume_file-h) — Reading and writing .nirvol
- [`ne/asset/irradiance_volume_format.h`](#ne-asset-irradiance_volume_format-h) — Irradiance volume (.nirvol) format
- [`ne/asset/lightmap_file.h`](#ne-asset-lightmap_file-h) — Reading and writing .nlmap
- [`ne/asset/lightmap_format.h`](#ne-asset-lightmap_format-h) — Lightmap (.nlmap) format
- [`ne/asset/material_file.h`](#ne-asset-material_file-h) — Material files (.nmat)
- [`ne/asset/material_format.h`](#ne-asset-material_format-h) — Material values
- [`ne/asset/memory_assets.h`](#ne-asset-memory_assets-h) — Storage that turns in-memory values into assets
- [`ne/asset/mesh_data.h`](#ne-asset-mesh_data-h) — Meshes built at run time, and conversion to .nmesh contents
- [`ne/asset/mesh_file.h`](#ne-asset-mesh_file-h) — A view for reading .nmesh
- [`ne/asset/mesh_format.h`](#ne-asset-mesh_format-h) — Mesh (.nmesh) format
- [`ne/asset/meta_file.h`](#ne-asset-meta_file-h) — Reading and writing meta files (.nmeta)
- [`ne/asset/radiance_hdr.h`](#ne-asset-radiance_hdr-h) — Writes Radiance HDR (.hdr)
- [`ne/asset/runtime_settings_file.h`](#ne-asset-runtime_settings_file-h) — Runtime settings file (runtime.nrs)
- [`ne/asset/shading_models.h`](#ne-asset-shading_models-h) — Table of shading model values
- [`ne/asset/skeleton_file.h`](#ne-asset-skeleton_file-h) — Writing .nskel and a view for reading it
- [`ne/asset/skeleton_format.h`](#ne-asset-skeleton_format-h) — Skeleton (.nskel) format
- [`ne/asset/sound_file.h`](#ne-asset-sound_file-h) — A view for reading .nsound
- [`ne/asset/sound_format.h`](#ne-asset-sound_format-h) — Sound (.nsound) format
- [`ne/asset/source_types.h`](#ne-asset-source_types-h) — Convertible source file extensions and asset types
- [`ne/asset/texture_file.h`](#ne-asset-texture_file-h) — A view for reading .ntex
- [`ne/asset/texture_format.h`](#ne-asset-texture_format-h) — Texture (.ntex) format

<a id="ne-asset-animation_file-h"></a>

## `ne/asset/animation_file.h`

Writing .nanim (animation clips) (build_animation_file()) and a view that reads it without copying (animation_file_view).

### `ne::asset::animation_file_contents`(struct)

```cpp
struct animation_file_contents
```

Contents for writing .nanim (used by ne_cook and tests). Counts in info are derived from the contents

- `guid id` — Asset GUID
- `guid skeleton` — GUID of the referenced skeleton
- `float duration = 0.0f` — Length (seconds)
- `u32 frame_count = 0` — Number of frames
- `u32 frame_stride = 0` — Number of values per frame
- `std::vector<animation_format::track> tracks` — Tracks
- `std::vector<float> frames` — Frame values (frame_count × frame_stride values, in frame order)
- `std::vector<float> constants` — Values of constant tracks

### `ne::asset::animation_file_view`(class)

```cpp
class animation_file_view
```

View that refers to .nanim contents without copying. open() validates frame counts and track position ranges

- `static result<animation_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `guid asset_guid() const noexcept` — Asset GUID
- `const animation_format::clip_info& info() const noexcept` — Clip information
- `std::span<const animation_format::track> tracks() const noexcept` — Tracks
- `std::span<const float> frames() const noexcept` — Frame values
- `std::span<const float> constants() const noexcept` — Values of constant tracks

### Functions, constants, type aliases and macros

- `inline std::vector<std::byte> build_animation_file( const animation_file_contents& contents )` — Builds .nanim bytes

<a id="ne-asset-animation_format-h"></a>

## `ne/asset/animation_format.h`

Format of converted animation clips (.nanim). ne_cook writes them from glTF animations; the engine (ne::anim) loads them. The file consists of chunks (ne/asset/chunk_file.h).

- Evenly spaced samples: frame_count frames are placed evenly from 0 to duration (the last frame exactly at duration). Conversion resamples with glTF interpolation (STEP / LINEAR / CUBICSPLINE), so playback just interpolates the two surrounding frames linearly (nlerp for rotation) without keyframe search
- Frames in order (1 frame = frame_stride floats). All tracks for the same time are adjacent, so one sample reads two consecutive frames
- Tracks whose values do not change are not in frames; a single value goes in constants
- Tracks refer to joints of the skeleton (skeleton) by index (a skeleton converted from the same glTF). Blend shape weights (morph_weight) refer to mesh targets by index (a mesh converted from the same glTF). Clips without a skeleton (skeleton invalid) hold only weights

### `ne::asset::animation_format::clip_info`(struct)

```cpp
struct clip_info
```

Content of the INFO chunk

- `guid skeleton` — GUID of the referenced skeleton
- `float duration` — Length (seconds)
- `u32 frame_count` — 2 or more (zero-length clips place the same frame twice)
- `u32 frame_stride` — Number of floats per frame
- `u32 track_count` — Number of tracks
- `u32 constant_count` — Number of values of non-changing tracks (number of floats)
- `u32 padding[ 3 ]` — Padding to 16-byte alignment

### `ne::asset::animation_format::property`(enum)

```cpp
enum class property : u8
```

Value a track animates (translation, rotation, scale, blend shape weight)

- `translation` — Translation (three floats)
- `rotation` — float × 4 (xyzw; in the same hemisphere as the adjacent frame; normalized by the reader)
- `scale` — Scale (three floats)
- `morph_weight` — float × 1 (track::joint is the blend shape target index)

### `ne::asset::animation_format::track`(struct)

```cpp
struct track
```

One track (joint or weight, and value position)

- `u16 joint` — Joint index (target index for morph_weight)
- `property target` — Animated value
- `u8 flags` — Flags (constant track, ...)
- `u32 offset` — Position within a frame (or within constants) (in floats)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'A', 'N' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one clip_info)
- `inline constexpr u32 chunk_tracks = make_fourcc( 'T', 'R', 'C', 'K' )` — ID of the TRCK chunk (contains track_count track values)
- `inline constexpr u32 chunk_frames = make_fourcc( 'F', 'R', 'M', 'S' )` — ID of the FRMS chunk (contains frame_count × frame_stride floats)
- `inline constexpr u32 chunk_constants = make_fourcc( 'C', 'N', 'S', 'T' )` — ID of the CNST chunk (contains constant_count floats)
- `inline constexpr u8 track_flag_constant = 1u << 0` — offset is within constants (the value does not change)
- `constexpr u32 component_count( property p ) noexcept` — Number of value components (3 for translation, 4 for rotation, ...)

<a id="ne-asset-asset-h"></a>

## `ne/asset/asset.h`

Reference-counted asset references asset<T> and their storage asset_storage<T>.

- asset<T> is a strong reference. Copying increments the reference count and destruction decrements it (from any thread).
- The reference count lives in the slot (asset<T> itself is a 16-byte "pointer to storage + slot index").
- States are loading / ready / failed. An asset<T> can exist before loading completes (asynchronous loading).
- Slots whose reference count reached 0 are freed by the storage's owner thread in collect(). When it hits 0 there are no other references, and new ones can be created only by "owner operations", so no resurrection race occurs.
- "Owner thread only" operations (find, allocate, collect, ...) are called from one thread, or a derived class guards them together with one lock (asset_loader calls them inside m_mutex so load() can be called from any thread).
- Contents can be read only once ready (get() returns nullptr unless ready).

A storage (a class derived from asset_storage<T>) must live until every asset<T> pointing to it is destroyed.

### `ne::asset::asset_state`(enum)

```cpp
enum class asset_state : u8
```

Asset state

- `loading` — Loading
- `ready` — Usable
- `failed` — Failed to load

### `ne::asset::chunked_array`(class template)

```cpp
template <class T, u32 ChunkSize = 256, u32 MaxChunks = 4096> class chunked_array final : non_copyable
```

Array whose element addresses do not change. Only the owner thread grows it; grown elements can be read from any thread (chunk pointers are published atomically)

- `static constexpr u32 max_size = ChunkSize * MaxChunks` — Maximum number of elements
- `chunked_array() = default` — Creates an empty owner
- `bool ensure( u32 count )` — Makes up to count elements usable (adds chunks if needed; only the owner thread calls it)
- `T& operator[]( u32 index ) noexcept` — Element index
- `const T& operator[]( u32 index ) const noexcept` — Element index

### `ne::asset::asset_storage_base`(class)

```cpp
class asset_storage_base : non_copyable
```

Type-independent part (reference count, state, GUID, accepting releases)

- `static constexpr u32 invalid_index = 0xFFFFFFFFu` — Invalid index
- `void add_ref( u32 index ) noexcept` — Adds a reference
- `void release( u32 index ) noexcept` — Removes a reference (when it reaches 0, the owner thread frees it in collect())
- `asset_state state( u32 index ) const noexcept` — State
- `const guid& id( u32 index ) const noexcept` — GUID
- `u32 ref_count( u32 index ) const noexcept` — Number of references

### `ne::asset::asset`(class template)

```cpp
template <class T> class asset
```

Strong reference to an asset (the asset is not discarded while held)

- `using value_type = T` — Referenced type (used by reflect::asset_reference to tell them apart)
- `asset() noexcept = default` — Creates an empty reference
- `void reset() noexcept` — Releases the reference
- `void swap( asset& other ) noexcept` — Swaps
- `explicit operator bool() const noexcept` — Not empty
- `asset_state state() const noexcept` — State
- `bool ready() const noexcept` — Usable
- `bool failed() const noexcept` — Failed to load
- `guid id() const noexcept` — GUID
- `u32 index() const noexcept` — Index within the storage (the same value for the same asset; used as a table key)
- `const T* get() const noexcept` — The contents (only when ready; otherwise nullptr)

### `ne::asset::asset_storage`(class template)

```cpp
template <class T> class asset_storage : public asset_storage_base
```

Storage for assets of type T. Derived classes decide how to load (e.g. ne::render::mesh_assets)

- `const T* value( u32 index ) const noexcept` — Contents if ready, otherwise nullptr (any thread)

<a id="ne-asset-asset_database-h"></a>

## `ne/asset/asset_database.h`

Converted asset list (asset_manifest.txt): looks up converted files and types from GUIDs and source file names.

### `ne::asset::asset_entry`(struct)

```cpp
struct asset_entry
```

One line of the list (GUID, type, file, source file)

- `guid id` — GUID
- `std::string type` — Asset type ("mesh" and so on)
- `std::filesystem::path path` — Absolute path of the cooked file
- `std::string source` — Source file (relative to SOURCE_ROOT; '/' separators)

### `ne::asset::asset_database`(class)

```cpp
class asset_database
```

Converted asset list (asset_manifest.txt written by ne_cook). Assets are specified by GUID. They can also be looked up by source file name (find_by_source()).

- The editor adds or replaces converted assets with add_or_replace() (any thread; may be called concurrently with find())
- Pointers returned by find() etc. stay valid while this object lives (after replacement they keep the old contents)

- `asset_database()` — Creates an empty list
- `static result<asset_database> load( const std::filesystem::path& assets_directory )` — Reads a folder's asset_manifest.txt
- `const asset_entry* find( guid id ) const noexcept` — Finds the asset by GUID (nullptr if absent)
- `const asset_entry* find_by_source( std::string_view source ) const noexcept` — Finds the asset by source file name (nullptr if absent)
- `std::vector<const asset_entry*> entries() const` — Current entries (in order added; only the newer of replaced ones)
- `const asset_entry& add_or_replace( asset_entry entry )` — Adds. Replaces any entry with the same GUID or the same source file (the old GUID / source file no longer find it)
- `const std::filesystem::path& directory() const noexcept` — Converted folder

### Functions, constants, type aliases and macros

- `inline constexpr const char* manifest_file_name = "asset_manifest.txt"` — Contents of the manifest (asset_manifest.txt). directory is the converted folder (paths are written relative to it)
- `std::string manifest_text( const std::filesystem::path& directory, std::span<const asset_entry* const> entries )` — Builds the text of the list (asset_manifest.txt)

<a id="ne-asset-asset_loader-h"></a>

## `ne/asset/asset_loader.h`

Base of asset loading. Requesting by GUID returns an asset<T> in the loading state; file reading and staging (stage) happen on workers, and finishing (finish) happens in the owner thread's update(). The same GUID is read once and shared by all references. Those with no references are discarded in update() (after loading finishes if in progress). reload() rereads loaded ones (after reconversion). The old value stays until finishing completes, then update() swaps it in (the old value is destroy()ed). replace() reloads from given contents instead of the file (the editor shows unsaved values). For reloads of the same GUID, the later request wins (an earlier request finishing later does not swap in). create() makes an asset that has no file from given contents (shapes a game builds at run time, for example); the rest of the flow is the same as load(). If reloading fails, the old value stays (logged). Because values are swapped, use it with types whose values only the owner thread reads.

Per-type differences are written by the derived class in these functions:

```cpp
stage( file, id )          worker. Validates the read file and builds what goes to finishing (Staged). Must be thread-safe
finish( staged, source )   owner thread. Builds the value (T). nullopt if it cannot be built yet (called again in the next update())
destroy( value )           owner thread. Cleanup before discarding a value (destroying GPU resources, ...; nothing by default)
staged_bytes( staged )     owner thread. Size counted against the per-update() limit (upload_budget) (0 by default)
```

The derived class's destructor calls shutdown() first (waits for loading jobs and destroy()s remaining values; the base destructor cannot call derived functions).

Threads: load() may be called from any thread. update() is called from the owner thread (one). They are serialized by an internal lock (the lock is not held during finish()).

Assets used after just reading and validating files are in file_assets.h; those sent to the GPU in render/gpu_texture.h and render/mesh_assets.h.

### `ne::asset::asset_loader_desc`(struct)

```cpp
struct asset_loader_desc
```

asset_loader settings (limit on finishing per update(), ...)

- `std::string_view type` — Manifest type ("texture", ...). GUIDs of a different type become failed
- `std::string_view label` — Name of the asset type shown in logs ("texture" and so on)
- `bool ordered = false` — If true, finishes in request order (later ones are not finished until earlier ones finish loading). If false, in completion order
- `u64 upload_budget = 0` — Rough amount of finishing started per update() (sum of staged_bytes(); excess carries to the next update(); at least one is finished). 0 is unlimited

### `ne::asset::asset_loader`(class template)

```cpp
template <class T, class Staged> class asset_loader : public asset_storage<T>
```

Base of asset loading (staged on workers, finished on the owner thread)

- `asset<T> load( const guid& asset_id )` — GUIDs not found or of a different type are returned failed (errors are logged)
- `asset<T> create( const guid& asset_id, std::string name, std::vector<std::byte> contents )` — Makes an asset not in the list from contents (same form as the file; the GUID inside is asset_id). name appears in logs. asset_id must be unique (guid::generate(); returns empty if already loaded). Any thread
- `void reload( const guid& asset_id )` — Reloads (does nothing for unloaded GUIDs or GUIDs not in the list). Any thread
- `void reload_all()` — Reloads everything loaded or being loaded (when a setting that affects loading changed). Any thread
- `void replace( const guid& asset_id, std::vector<std::byte> contents )` — Reloads from contents (same form as the file) instead of the file (does nothing for unloaded GUIDs or GUIDs not in the list). Any thread
- `void update()` — Called from the owner thread. Finishes loaded items into ready and discards those with no references
- `u64 revision() const noexcept` — Number of times update() set a value (including reload swaps), marked a failure, or edited values through edit_loaded(). From the update() thread. If it differs from the last seen value, loaded content's appearance changed
- `u32 loading_count() const noexcept` — Number in progress (including those awaiting finishing). Any thread

<a id="ne-asset-asset_references-h"></a>

## `ne/asset/asset_references.h`

Finds strings that look like asset names in game code (used by ne_cook's --check-references and when the editor renames or moves assets).

Strings that look like asset names: "…" contents ending with a source file extension (ne/asset/source_types.h) and containing no spaces or escapes

```cpp
rt.find_asset( "models/cube.gltf" ), ui_screen::create( rt, "ui/main.nui" ), scene_file = "scenes/main.nscene", etc.
```

Not counted: inside comments, raw strings (R"(…)"), character literals. Names assembled at run time ("models/" + name) cannot be found.

### `ne::asset::asset_name_in_text`(struct)

```cpp
struct asset_name_in_text
```

Something that looks like an asset name found in a string (position and name)

- `u32 line = 1` — Line number (from 1)
- `std::string name` — String contents (asset name; relative to the source file location)

### `ne::asset::asset_reference`(struct)

```cpp
struct asset_reference
```

One asset reference in game code

- `std::filesystem::path file` — The code file where the reference is written
- `u32 line = 1` — Line number
- `std::string name` — Asset name

### Functions, constants, type aliases and macros

- `bool is_code_file( const std::filesystem::path& path )` — C++ code files (.cpp .cc .cxx .h .hpp .hh .inl)
- `std::vector<std::filesystem::path> code_files( std::span<const std::filesystem::path> folders )` — Code files under folders (by file name; missing folders are skipped)
- `std::vector<asset_name_in_text> find_asset_names( std::string_view code )` — Asset-name-like strings in C++ text (in order of appearance)
- `std::vector<asset_reference> find_asset_references( std::span<const std::filesystem::path> folders )` — From all code (.cpp .cc .cxx .h .hpp .hh .inl) under folders (by file name)
- `std::vector<asset_reference> find_missing_asset_references( std::span<const std::filesystem::path> folders, const std::filesystem::path& source_root )` — Those of them with no file under source_root (ne_cook --check-references)

<a id="ne-asset-brdf_lut_format-h"></a>

## `ne/asset/brdf_lut_format.h`

Split-sum BRDF table (ambient specular; Karis 2013). Determined only by GGX and the Smith height-correlated visibility term (ne/brdf.hlsli) and independent of the environment, so the engine keeps one as shared data.

- Source: engine/data/brdf_lut.bin (can be rebuilt on the GPU with ne_cook_cli --brdf-lut <output>). The build copies it to <shader folder>/ne.brdf_lut.bin
- Contents: size × size R16G16_FLOAT packed row by row (no header). The center of pixel (x, y) is n·v = ( x + 0.5 ) ÷ size and roughness (perceptual roughness; α = r²) = ( y + 0.5 ) ÷ size. R = F0 scale, G = F90 scale (ne_surface_f90; lower for less reflective surfaces)
- Shaders read it with ne_environment_brdf_lut() (shaders/ne/environment.hlsli)

### Functions, constants, type aliases and macros

- `inline constexpr u32 size = 128` — Table edge length (pixels)
- `inline constexpr u32 sample_count = 1024` — Importance samples used when building
- `inline constexpr u32 pixel_bytes = 4` — Bytes per pixel (R16G16_FLOAT)
- `inline constexpr u64 file_size = u64{ size } * size * pixel_bytes` — File size (bytes)
- `inline constexpr const char* file_name = "ne.brdf_lut.bin"` — File name

<a id="ne-asset-chunk_file-h"></a>

## `ne/asset/chunk_file.h`

Common form of chunked converted files (.nmesh / .nskel / .nanim) and reading/writing it.

File layout:

```
file_header
chunk_entry × chunk_count        (table of contents)
data of each chunk               (aligned to 16 bytes)
```

Little endian. Chunk contents are laid out so they can be read directly as typed arrays (no conversion on load). The writer is used by ne_cook and tests.

### `ne::asset::chunk_file::file_header`(struct)

```cpp
struct file_header
```

File header

- `u32 magic` — Mark identifying the file type
- `u32 version` — Format version
- `u32 chunk_count` — Number of chunks
- `u32 flags` — Flags
- `guid asset_guid` — GUID from the source file's meta file (sub-assets derive it from the source GUID)

### `ne::asset::chunk_file::chunk_entry`(struct)

```cpp
struct chunk_entry
```

One table-of-contents entry (chunk id, position, size)

- `u32 id` — Chunk id
- `u32 reserved` — Reserved
- `u64 offset` — Position from the start of the file (bytes)
- `u64 size` — Size (bytes)

### `ne::asset::chunk_file::view`(class)

```cpp
class view
```

View referring to file contents without copying. open() validates the header and table of contents

- `static result<view> open( std::span<const std::byte> data, u32 magic, u32 version, std::string_view kind )` — Validates the bytes and creates a view (kind is the name used in error messages, such as "mesh")
- `const file_header& header() const noexcept` — Header
- `guid asset_guid() const noexcept` — Asset GUID
- `std::span<const std::byte> bytes( u32 id ) const noexcept` — Raw data of chunk id (empty if none)
- `template <class T> std::span<const T> chunk( u32 id ) const noexcept` — Reads a chunk as an array of T (empty if missing, size not divisible, or misaligned)

### `ne::asset::chunk_file::writer`(class)

```cpp
class writer
```

Lays out chunks into a file. Data passed to add() must live until finish()

- `template <class T> void add( u32 id, std::span<const T> items )` — Adds an element array as a chunk
- `template <class T> void add( u32 id, const std::vector<T>& items )` — Adds an element array as a chunk
- `template <class T> void add_value( u32 id, const T& item )` — Adds one value as a chunk
- `std::vector<std::byte> finish( u32 magic, u32 version, const guid& id ) const` — Builds bytes with a header and table of contents

### Functions, constants, type aliases and macros

- `constexpr u32 make_fourcc( char a, char b, char c, char d ) noexcept` — Builds a 32-bit value from 4 characters
- `inline constexpr u32 alignment = 16` — Chunk alignment (bytes)

<a id="ne-asset-ddgi_file-h"></a>

## `ne/asset/ddgi_file.h`

Reading and writing .nddgi (volume index) and .nddgibrick (bricks). Format in ne/asset/ddgi_format.h

### `ne::asset::ddgi_file_view`(class)

```cpp
class ddgi_file_view
```

View referring to a volume index without copying. open() checks chunk sizes and order

- `static result<ddgi_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `guid asset_guid() const noexcept` — Asset GUID
- `const ddgi_format::volume_info& info() const noexcept` — Volume information
- `bool is_inline() const noexcept` — Brick contents are held inside the index (source file)
- `u64 total_bricks() const noexcept` — Number of bricks
- `std::span<const ddgi_format::brick_entry> bricks() const noexcept` — Brick list
- `std::span<const std::byte> probes() const noexcept` — Source file only: brick_bytes per brick in brick order
- `std::span<const std::byte> probes_of( std::size_t brick ) const noexcept` — Brick probes (only when inline)
- `std::span<const ddgi_format::static_signature> statics() const noexcept` — Static object hashes
- `std::span<const ddgi_format::static_signature> statics_of( std::size_t brick ) const noexcept` — Static objects affecting the brick
- `std::optional<ddgi_format::lighting_info> lighting_of( std::size_t brick ) const noexcept` — Sun and environment when the brick was baked (nullopt if none)

### `ne::asset::ddgi_brick_view`(class)

```cpp
class ddgi_brick_view
```

View of a brick file (.nddgibrick)

- `static result<ddgi_brick_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `guid asset_guid() const noexcept` — Asset GUID
- `const ddgi_format::brick_info& info() const noexcept` — Brick information
- `std::span<const std::byte> probes() const noexcept` — Probes
- `std::span<const ddgi_format::static_signature> statics() const noexcept` — Static objects affecting the brick
- `std::optional<ddgi_format::lighting_info> lighting() const noexcept` — Sun and environment at bake time (nullopt if none)

### `ne::asset::ddgi_brick_contents`(struct)

```cpp
struct ddgi_brick_contents
```

The contents of one brick (when writing a file)

- `u32 index = 0` — Brick index
- `std::span<const std::byte> probes` — Probe data (brick_bytes bytes)
- `std::span<const ddgi_format::static_signature> statics` — Static objects affecting the brick
- `std::optional<ddgi_format::lighting_info> lighting` — Sun and environment at bake time

### `ne::asset::ddgi_file_contents`(struct)

```cpp
struct ddgi_file_contents
```

Contents written to the index. If inline, bricks and contents have the same count and order (source file); otherwise only brick GUIDs (converted)

- `ddgi_format::volume_info info = {}` — Volume information (brick_count and flags are fixed up when writing)
- `std::span<const ddgi_format::brick_entry> bricks` — In ascending index order. static_first / static_count and brick_lighting are fixed up
- `std::span<const ddgi_brick_contents> contents` — Brick contents (inline only)
- `bool inline_bricks = false` — Brick contents are held inside the index

### Functions, constants, type aliases and macros

- `inline std::vector<std::byte> write_ddgi_file( const ddgi_file_contents& contents, const guid& id )` — Builds index bytes
- `inline std::vector<std::byte> write_ddgi_brick( const ddgi_brick_contents& contents, const guid& id )` — Builds brick bytes
- `inline ddgi_brick_contents brick_contents_of( const ddgi_file_view& view, std::size_t brick )` — Extracts the contents of one brick from a source file (inline)

<a id="ne-asset-ddgi_format-h"></a>

## `ne/asset/ddgi_format.h`

DDGI format. A volume's probes are split into bricks of brick_size³ (4³ = 64), and bricks are the unit of loading and GPU placement.

Volume index (.nddgi; type "ddgi"): the engine (editor) writes bake results (source file), and ne_cook splits them into per-brick child assets (.nddgibrick; type "ddgi_brick"; GUIDs derived from the index GUID and brick index), leaving only those GUIDs in the index (converted). Source files are volume_inline and hold brick contents inside the index.

Index chunks (ne/asset/chunk_file.h):

```cpp
LINF  volume_info
LBRK  brick_entry × brick_count (bricks with values; ascending index)
Source file (volume_inline) only:
LPRB  brick_bytes × brick_count (same order as LBRK; same layout as the GPU probe buffer (DDGI); layout in ne/interop/ddgi.h)
LSTA  static_signature (per-brick ranges are brick_entry::static_first / static_count)
LLIT  lighting_info × brick_count (only entries marked brick_lighting are meaningful)
```

Brick chunks:

```
LBIN  brick_info
LPRB  brick_bytes
LSTA  static_signature × static_count
LLIT  lighting_info (optional)
```

Probes sit at the centers of cells dividing the volume (local [-size/2, size/2]) evenly by counts. Cell ( x, y, z ) is ( x, y, z ) % brick_size within brick ( x, y, z ) / brick_size (index with x fastest, then y, z). Brick indices use the same order. Bricks at the volume edge leave the part beyond counts unused (value 0). If the volume's placement (world), size or count differ from the scene's volume, loaded values are not used and it is re-baked. Static objects (bounding sphere and a hash of placement, mesh, material, textures and shadow casting) are used to detect static objects being added, removed, moved, rotated or changed at run time (no redraw if unchanged). If the sun or environment differ from a brick's LLIT, that brick is re-baked. brick_entry::ambient is the coarse substitute used while the brick is not loaded (average of the brick's probes' 6-axis irradiance ÷ π).

### `ne::asset::ddgi_format::volume_info`(struct)

```cpp
struct volume_info
```

Content of the INFO chunk (volume placement, size, counts)

- `u32 counts[ 3 ]` — Probe count per axis
- `u32 brick_count` — Number of bricks (number of LBRK elements)
- `float size[ 3 ]` — Size of the volume (local; meters)
- `u32 flags` — Flags (volume_inline)
- `float world[ 16 ]` — Transform from the volume's local space to the world (column-major)
- `float spacing` — Probe spacing at bake time (meters; kept only as information)
- `u32 reserved[ 3 ]` — Reserved

### `ne::asset::ddgi_format::brick_entry`(struct)

```cpp
struct brick_entry
```

One brick list entry (GUID or position, static object count, coarse substitute value)

- `u32 index` — Brick index (x + bx × ( y + by × z ); bx, by are brick counts per axis)
- `u32 flags` — brick_lighting | brick_ambient
- `u32 static_first` — For source files: start of the range in LSTA of the static objects that affect it
- `u32 static_count` — Number of affecting static objects
- `guid brick` — After cooking: GUID of the brick asset (empty in source files)
- `u16 ambient[ 6 ][ 4 ]` — 6-axis (+X, −X, +Y, −Y, +Z, −Z) irradiance ÷ π (half; rgb, a is 0)

### `ne::asset::ddgi_format::brick_info`(struct)

```cpp
struct brick_info
```

Content of a brick file's INFO chunk

- `u32 index` — Brick index
- `u32 static_count` — Number of affecting static objects
- `u32 reserved[ 2 ]` — Reserved

### `ne::asset::ddgi_format::static_signature`(struct)

```cpp
struct static_signature
```

Static object: bounding sphere as integers in 1 mm units (for proximity checks) and a content hash (render::ddgi_static_hash(); same value every run, so comparable)

- `i32 center[ 3 ]` — Bounding sphere center (mm)
- `i32 radius` — Bounding sphere radius (mm)
- `u64 hash` — Content hash

### `ne::asset::ddgi_format::lighting_info`(struct)

```cpp
struct lighting_info
```

Lighting at bake time (sun and ambient; used to decide whether to rebake when it changes)

- `float sun_direction[ 3 ]` — Direction the sunlight travels
- `float sun_illuminance[ 3 ]` — Sun illuminance (RGB)
- `float sky_ambient[ 3 ]` — Ambient light from the sky (RGB; the hemisphere color when there is no environment map)
- `float ground_ambient[ 3 ]` — Ground ambient (RGB)
- `guid environment` — GUID of the environment map asset (empty if none)
- `float environment_intensity` — Environment map intensity
- `float environment_rotation` — Environment map rotation (radians)
- `u32 reserved[ 2 ]` — Reserved

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'P' )` — Mark at the start of an index file
- `inline constexpr u32 brick_magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'B' )` — Mark at the start of a brick file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'L', 'I', 'N', 'F' )` — ID of the LINF chunk (contains one volume_info)
- `inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'L', 'B', 'R', 'K' )` — ID of the LBRK chunk (contains the brick list: brick_count brick_entry values)
- `inline constexpr u32 chunk_brick_info = chunk_file::make_fourcc( 'L', 'B', 'I', 'N' )` — ID of the LBIN chunk (contains one brick_info; in brick files)
- `inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'L', 'P', 'R', 'B' )` — ID of the LPRB chunk (contains the probe data)
- `inline constexpr u32 chunk_static = chunk_file::make_fourcc( 'L', 'S', 'T', 'A' )` — ID of the LSTA chunk (contains the static objects that affect it, as a sequence of static_signature)
- `inline constexpr u32 chunk_lighting = chunk_file::make_fourcc( 'L', 'L', 'I', 'T' )` — ID of the LLIT chunk (contains one lighting_info)
- `inline constexpr u32 probe_bytes = 1088` — One probe (same as shader::ddgi_stride)
- `inline constexpr u32 brick_size = 4` — Probes per brick edge (shader::ddgi_brick_size)
- `inline constexpr u32 brick_probes = brick_size * brick_size * brick_size` — Number of probes in one brick (4 × 4 × 4 = 64)
- `inline constexpr u32 brick_bytes = brick_probes * probe_bytes` — Size of one brick in bytes (69632)
- `inline constexpr u32 max_axis_probes = 1u << 14` — Maximum probes per axis
- `inline constexpr u32 max_bricks = 1u << 20` — Maximum bricks per volume
- `inline constexpr u32 volume_inline = 1u` — volume_info::flags: brick contents are held by the index (source file)
- `inline constexpr u32 brick_lighting = 1u` — brick_entry::flags: has an LLIT value
- `inline constexpr u32 brick_ambient = 2u` — brick_entry::flags: has ambient (there were usable probes)
- `inline constexpr u32 bricks_along( u32 probes ) noexcept` — Computes the number of bricks along each axis from the number of probes

<a id="ne-asset-environment_file-h"></a>

## `ne/asset/environment_file.h`

View that reads .nibl (ambient lighting) without copying. Format in ne/asset/environment_format.h.

### `ne::asset::environment_file_view`(class)

```cpp
class environment_file_view
```

View referring to .nibl contents without copying. open() checks chunk sizes

- `static result<environment_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `guid asset_guid() const noexcept` — Asset GUID
- `const environment_format::environment_info& info() const noexcept` — Environment information
- `std::array<environment_format::sh_coefficient, environment_format::sh_count> irradiance() const noexcept` — Irradiance SH coefficients
- `std::span<const std::byte> cube_bytes( u32 face, u32 mip ) const noexcept` — Contents of mip of face face (layout from environment_format::layout_of())

<a id="ne-asset-environment_format-h"></a>

## `ne/asset/environment_format.h`

Format of converted environments (.nibl). ne_cook writes them from HDR panoramas; the engine loads them (render::environment_assets). Contents are specular ambient (a GGX-prefiltered cube map) and diffuse ambient (SH). The split-sum BRDF table is independent of the environment, so it is not included (shared engine data; ne/asset/brdf_lut_format.h).

Chunk file (ne/asset/chunk_file.h):

```cpp
EINF  environment_info
ESH9  sh_coefficient × 9 (irradiance ÷ π; basis below)
ECUB  cube map (BC6H): per face (+X, -X, +Y, -Y, +Z, -Z), from mip 0 in order; each mip packs block rows
```

Coordinates are ne orientation (right-handed, Y up). Cube map faces follow Direct3D TextureCube conventions (left-handed), so ne direction (x, y, z) is read as (x, y, -z) (shaders/ne/environment.hlsli). SH is in ne orientation. The roughness (perceptual; α = r²) of mip m is m ÷ ( mip_count − 1 ).

SH basis and order are in ne/interop/sh.h (shader::sh9_basis_at()). Diffuse = albedo × max( 0, Σ sh[ i ] × Y_i( N ) )

### `ne::asset::environment_format::pixel_format`(enum)

```cpp
enum class pixel_format : u32
```

Cube map format (BC6H only; ne_cook compresses on the GPU)

- `bc6h` — BC6H_UF16 (16 bytes per 4 × 4 pixels; face edge a multiple of 4)

### `ne::asset::environment_format::environment_info`(struct)

```cpp
struct environment_info
```

Content of the INFO chunk

- `pixel_format format` — Pixel format
- `u32 face_size` — Cube map face edge length (pixels)
- `u32 mip_count` — Number of mips
- `u32 padding = 0` — Padding

### `ne::asset::environment_format::sh_coefficient`(struct)

```cpp
struct sh_coefficient
```

One SH coefficient (RGB)

- `float r, g, b` — RGB value

### `ne::asset::environment_format::subresource_layout`(struct)

```cpp
struct subresource_layout
```

Layout of one mip of one face (block rows packed; mips smaller than 4 × 4 are one block)

- `u32 row_pitch` — Bytes per block row
- `u32 rows` — Number of block rows
- `u64 size() const noexcept` — Size (bytes)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'E', 'V' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'E', 'I', 'N', 'F' )` — ID of the EINF chunk (contains one environment_info)
- `inline constexpr u32 chunk_sh = chunk_file::make_fourcc( 'E', 'S', 'H', '9' )` — ID of the ESH9 chunk (contains the irradiance SH coefficients: sh_count sh_coefficient values)
- `inline constexpr u32 chunk_cube = chunk_file::make_fourcc( 'E', 'C', 'U', 'B' )` — ID of the ECUB chunk (contains the BC6H cube map, each face in order from mip 0)
- `inline constexpr u32 face_count = 6` — Number of cube map faces
- `inline constexpr u32 sh_count = 9` — Number of SH coefficients (order 3)
- `inline constexpr u32 max_mips = 16` — Maximum number of mips
- `constexpr subresource_layout layout_of( u32 face_size, u32 mip ) noexcept` — Computes the layout from face size and mip
- `constexpr u64 cube_size( u32 face_size, u32 mip_count ) noexcept` — Total bytes of the cube map (faces × mips)

<a id="ne-asset-extensions-h"></a>

## `ne/asset/extensions.h`

ne file extensions (all lowercase starting with .n). Use the constants here wherever extensions are written. The table of convertible source extensions and types is in ne/asset/source_types.h.

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view meta = ".nmeta"` — Source files (placed in assets/ and converted by ne_cook; text ones keep the same extension after conversion)
- `inline constexpr std::string_view scene = ".nscene"` — Scenes and prefabs
- `inline constexpr std::string_view ddgi = ".nddgi"` — DDGI index
- `inline constexpr std::string_view lightmaps = ".nlmap"` — Lightmaps
- `inline constexpr std::string_view irradiance_volume = ".nirvol"`
- `inline constexpr std::string_view navmesh = ".nnav"` — NavMesh
- `inline constexpr std::string_view ui = ".nui"` — UI element tree
- `inline constexpr std::string_view style = ".nss"` — UI style sheet
- `inline constexpr std::string_view render_pipeline = ".nrp"` — Render pipeline
- `inline constexpr std::string_view runtime_settings = ".nrs"` — Runtime settings
- `inline constexpr std::string_view input = ".ninput"` — Input bindings
- `inline constexpr std::string_view material = ".nmat"` — Material
- `inline constexpr std::string_view strings = ".ntxt"` — UI text table
- `inline constexpr std::string_view mesh = ".nmesh"` — Converted files (written by ne_cook)
- `inline constexpr std::string_view skeleton = ".nskel"` — Skeleton (converted)
- `inline constexpr std::string_view animation = ".nanim"` — Animation clip (converted)
- `inline constexpr std::string_view sound = ".nsound"` — Sound (converted)
- `inline constexpr std::string_view font = ".nfont"` — Font (converted)
- `inline constexpr std::string_view texture = ".ntex"` — Texture (converted)
- `inline constexpr std::string_view environment = ".nibl"` — Ambient lighting (converted)
- `inline constexpr std::string_view ddgi_brick = ".nddgibrick"` — DDGI brick (converted)

<a id="ne-asset-file_assets-h"></a>

## `ne/asset/file_assets.h`

Storage for assets usable after just reading and validating the file (not sent to the GPU). Used by sounds, skeletons and animation clips.

Loading follows asset_loader.h (requesting by GUID returns an asset<T> in the loading state; reading and validating the file (T::load) happens on workers; loaded ones become ready in update(); those with no references are freed in update()).

What T needs:

```cpp
static constexpr std::string_view asset_type   manifest type ("sound", ...)
static constexpr std::string_view label        name shown in logs ("sound", ...)
static result<T> load( std::vector<std::byte> file, const guid& id )   called on workers (must be thread-safe)
```

Threads: load() may be called from any thread. update() is called from the owner thread (game thread).

### `ne::asset::file_assets`(class template)

```cpp
template <class T> class file_assets final : public asset_loader<T, T>
```

Storage for assets usable after just reading and validating the file

- `file_assets( const asset_database& database, job::scheduler& jobs )` — Creates it with the asset list and the job system
- `~file_assets()` — Waits for loading jobs

<a id="ne-asset-font_format-h"></a>

## `ne/asset/font_format.h`

Format of converted font files (.nfont). ne_cook writes them from TrueType / OpenType files; the engine (ne::ui) loads them. The file consists of chunks (ne/asset/chunk_file.h).

The original font file is kept as is (HarfBuzz lays out glyphs and extracts outlines at run time). Only glyphs in use are turned into GPU data at run time (ne/ui/text.h), so no prebaked images are stored.

### `ne::asset::font_format::font_info`(struct)

```cpp
struct font_info
```

Content of the INFO chunk

- `u32 face_index` — Which face of a TTC (a file bundling several fonts) to use. 0 otherwise
- `float weight` — Variable font weight (wght axis; 100–900). 0 means 400 (the axis default if outside the axis range)
- `u32 reserved[ 2 ]` — Reserved

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'F', 'T' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one font_info)
- `inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' )` — ID of the DATA chunk (contains the original font file: TTF / OTF / TTC)

<a id="ne-asset-gltf_references-h"></a>

## `ne/asset/gltf_references.h`

External files referenced by .gltf (buffer and image URIs) and rewriting image URIs. Used by model import (ne/cook/model_folder.h).

- URIs are relative paths with % decoded ('/' separators). data: (embedded) URIs and images read from bufferViews are not external files and are excluded
- Empty for unreadable JSON (conversion reports .gltf errors)

### Functions, constants, type aliases and macros

- `std::vector<std::string> gltf_dependencies( std::string_view json )` — URIs of buffers and images (no duplicates; buffers first)
- `std::vector<std::string> gltf_images( std::string_view json )` — Extracts only the images URIs from glTF JSON (excluding embedded data:)
- `std::vector<std::string> gltf_buffers( std::string_view json )` — Extracts only the buffers URIs from glTF JSON (excluding embedded data:)
- `bool is_inside_relative( std::string_view uri ) noexcept` — A relative path pointing inside the .gltf folder (no .., absolute paths, schemes, \, or empty segments)
- `std::optional<std::string> set_gltf_image_uris( std::string_view json, std::span<const std::string> uris )` — Sets the URI of images[ i ] to uris[ i ] (relative path, written %-encoded; unchanged if empty). bufferView and mimeType are removed (the external file is read). Everything else is kept (formatting normalized). nullopt for unreadable JSON

<a id="ne-asset-irradiance_volume_file-h"></a>

## `ne/asset/irradiance_volume_file.h`

Reading and writing .nirvol. The format is in ne/asset/irradiance_volume_format.h

### `ne::asset::irradiance_volume_file_contents`(struct)

```cpp
struct irradiance_volume_file_contents
```

Contents of the file (passed when writing; when reading, irradiance_volume_file_view returns the same form)

- `irradiance_volume_format::volume_info info = {}` — Volume information
- `std::span<const u32> top` — An entry per level-0 brick (product of top_counts x, y, z)
- `std::span<const u32> nodes` — The 8 child entries of each node (node_count × 8)
- `std::span<const irradiance_volume_format::brick_info> bricks` — Leaf bricks (brick_count)
- `std::span<const irradiance_volume_format::probe> probes` — Probe values (brick_probe_count per leaf brick, in leaf brick order)

### `ne::asset::irradiance_volume_file_view`(class)

```cpp
class irradiance_volume_file_view
```

View that references an irradiance volume without copying. open() checks the sizes and entry ranges

- `static result<irradiance_volume_file_view> open( std::span<const std::byte> data )` — Validates the bytes and creates the view (chunk sizes, entry ranges)
- `const irradiance_volume_file_contents& contents() const noexcept` — Contents (pointing into the original bytes)
- `guid asset_guid() const noexcept` — Asset GUID

### Functions, constants, type aliases and macros

- `inline std::vector<std::byte> write_irradiance_volume_file( const irradiance_volume_file_contents& contents, const guid& id )` — Makes a file from the contents (match the sizes of the arrays to brick_count, node_count and top_counts in info)

<a id="ne-asset-irradiance_volume_format-h"></a>

## `ne/asset/irradiance_volume_format.h`

Irradiance volume format (.nirvol; type "irradiance_volume"). The editor bakes it together with the lightmaps and writes it out.

Probes are arranged in sparse hierarchical bricks (layout and lookup rules in ne/interop/irradiance_volume.h). Level-0 bricks form a grid with edge brick_cells × coarse_spacing from the −size/2 corner of the volume (local [-size/2, size/2]), and each level halves the probe spacing (8 children). Only leaf bricks hold values.

Chunks (ne/asset/chunk_file.h):

```cpp
VINF  volume_info
VTOP  u32 × product of top_counts (an entry per level-0 brick; x varies fastest, then y, then z)
VNOD  u32 × 8 × node_count (the 8 child entries of each node)
VBRK  brick_info × brick_count (level and position of the leaf bricks)
VPRB  probe × brick_probe_count × brick_count (same order as VBRK; within a brick, in probe index order)
```

### `ne::asset::irradiance_volume_format::volume_info`(struct)

```cpp
struct volume_info
```

Volume information

- `float size[ 3 ]` — Size of the volume (local; meters)
- `u32 levels` — Number of levels (1 to max_levels)
- `float world[ 16 ]` — Transform from the volume's local space to the world (column-major)
- `float coarse_spacing` — Level-0 probe spacing (meters)
- `u32 top_counts[ 3 ]` — Number of level-0 bricks along each axis
- `u32 brick_count` — Number of leaf bricks
- `u32 node_count` — Number of nodes
- `u32 reserved[ 2 ]` — Reserved (0)

### `ne::asset::irradiance_volume_format::brick_info`(struct)

```cpp
struct brick_info
```

Leaf bricks

- `u32 level` — Level
- `u32 coord[ 3 ]` — Grid position of the brick at level level

### `ne::asset::irradiance_volume_format::probe`(struct)

```cpp
struct probe
```

One probe: halves in RGBA order across the three GPU texels (t0, t1, t2)

- `u16 values[ 12 ]` — RGB SH L1 (halves: r0 g0 b0 r1 g1 b1 r2 g2 b2 r3 g3 b3)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'I', 'V' )` — File type value
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'V', 'I', 'N', 'F' )` — Chunk: volume information (volume_info)
- `inline constexpr u32 chunk_top = chunk_file::make_fourcc( 'V', 'T', 'O', 'P' )` — Chunk: an entry per level-0 brick (u32)
- `inline constexpr u32 chunk_nodes = chunk_file::make_fourcc( 'V', 'N', 'O', 'D' )` — Chunk: the 8 child entries of each node (u32 × 8)
- `inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'V', 'B', 'R', 'K' )` — Chunk: leaf bricks (brick_info)
- `inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'V', 'P', 'R', 'B' )` — Chunk: probe values (probe)
- `inline constexpr u32 brick_cells = 4` — Cells along a brick edge (shader::irradiance_brick_cells)
- `inline constexpr u32 brick_probes = brick_cells + 1` — Probes along a brick edge
- `inline constexpr u32 brick_probe_count = brick_probes * brick_probes * brick_probes` — Probes in one brick (125)
- `inline constexpr u32 max_levels = 5` — Maximum number of levels (shader::irradiance_max_levels)
- `inline constexpr u32 max_top_axis = 4096` — Maximum number of level-0 bricks along one axis
- `inline constexpr u32 max_bricks = 1u << 18` — Maximum number of leaf bricks
- `inline constexpr u32 max_nodes = 1u << 18` — Maximum number of nodes
- `inline constexpr u32 entry_empty = 0xFFFFFFFFu` — No value
- `inline constexpr u32 entry_node = 0x80000000u` — The lower 31 bits are the node index
- `inline constexpr u32 brick_bytes = brick_probe_count * static_cast<u32>( sizeof( probe ) )` — Bytes in one brick (3000)

<a id="ne-asset-lightmap_file-h"></a>

## `ne/asset/lightmap_file.h`

Reading and writing .nlmap. Format in ne/asset/lightmap_format.h

### `ne::asset::lightmap_file_view`(class)

```cpp
class lightmap_file_view
```

View referring to lightmaps without copying. open() checks sizes

- `static result<lightmap_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `const lightmap_format::lightmap_info& info() const noexcept` — Lightmap information
- `guid asset_guid() const noexcept` — Asset GUID
- `std::span<const std::byte> color( u32 page ) const noexcept` — Color texture of page (BC6H)
- `std::span<const std::byte> direction( u32 page ) const noexcept` — Direction texture of page

### Functions, constants, type aliases and macros

- `inline std::vector<std::byte> write_lightmap_file( const lightmap_format::lightmap_info& info, std::span<const std::byte> color, std::span<const std::byte> direction, const guid& id )` — Builds a file from concatenated page colors and directions (sizes must match info.page_count, resolution and direction)

<a id="ne-asset-lightmap_format-h"></a>

## `ne/asset/lightmap_format.h`

Format of lightmaps (.nlmap; type "lightmaps"). The editor writes bake results (source file; direction in RGBA8), and ne_cook converts direction to BC7 (converted). The file consists of chunks (ne/asset/chunk_file.h). Little endian.

Two per page (a resolution × resolution texture): color (BC6H unsigned; irradiance ÷ π) and direction (xyz dominant direction × 0.5 + 0.5, w half Lambert of the baked normal; ne/render/lightmaps.h). Neither has mips; block rows packed in order.

### `ne::asset::lightmap_format::direction_encoding`(enum)

```cpp
enum class direction_encoding : u32
```

How the direction texture is stored

- `rgba8` — RGBA8 (source file; written by the editor)
- `bc7` — BC7 (after cooking)

### `ne::asset::lightmap_format::lightmap_info`(struct)

```cpp
struct lightmap_info
```

Content of the INFO chunk (resolution, page count, direction format)

- `u32 page_count` — Number of pages
- `u32 resolution` — Resolution (texels per side; a multiple of 4)
- `direction_encoding direction` — Direction format (RGBA8 or BC7)
- `u32 reserved` — Reserved

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'L', 'M' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one lightmap_info)
- `inline constexpr u32 chunk_color = make_fourcc( 'C', 'O', 'L', 'R' )` — ID of the COLR chunk (contains the color pages in order, color_page_bytes each)
- `inline constexpr u32 chunk_direction = make_fourcc( 'D', 'I', 'R', 'S' )` — ID of the DIRS chunk (contains the direction pages in order, direction_page_bytes each)
- `inline constexpr u32 max_resolution = 4096` — Maximum resolution
- `inline constexpr u32 max_pages = 256` — Maximum page count
- `constexpr u64 color_page_bytes( u32 resolution ) noexcept` — Bytes per page (BC6H / BC7 are 16 bytes per 4×4)
- `constexpr u64 direction_page_bytes( u32 resolution, direction_encoding encoding ) noexcept` — Bytes per direction texture page

<a id="ne-asset-material_file-h"></a>

## `ne/asset/material_file.h`

Material files (.nmat). Materials made in the editor or written by model import; mesh_renderer assigns them to a mesh's material slots. Text lines of "key = value" (lines starting with # are comments). Unwritten keys use defaults (default_material()).

```cpp
# ne material
base_color = 1 1 1 1
base_color_texture = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   (textures are converted texture GUIDs; omitted if none)
metallic = 0
roughness = 0.5
emissive = 0 0 0
normal_scale = 1
occlusion_strength = 1
alpha = opaque                                          (opaque / mask / blend; blend is drawn as opaque)
alpha_cutoff = 0.5
double_sided = false
shading_model = sheen                                   (default_lit / unlit / sheen / clearcoat / subsurface / hair。
                                                         omitted for default_lit; followed only by that model's keys)
sheen_color = 0.8 0.8 0.8       sheen_roughness = 0.5      sheen_texture = … (rgb color, a roughness)
clearcoat = 1                   clearcoat_roughness = 0.1  clearcoat_texture = … (r strength, g roughness)
subsurface_color = 1 0.3 0.2    opacity = 0.5              subsurface_texture = … (rgb color, a opacity)
hair_scatter = 0.5              hair_backlit = 0.5         hair_bitangent = false (strand direction is the bitangent)
```

Values mean the same as material_format::material (glTF metallic-roughness). Model keys are those in the table in ne/asset/shading_models.h. Unknown keys, unreadable values and keys of other models are errors (with the line number). Unwritten model keys use the model's defaults (set_shading_model()). ne_cook checks for errors and copies the text as is; at run time it is read with this.

### Functions, constants, type aliases and macros

- `material_format::material default_material() noexcept` — Values of unwritten keys (white, non-metal, roughness 0.5, opaque, single-sided, default_lit)
- `result<material_format::material> parse_material( std::string_view text )` — Reads .nmat text
- `std::string serialize_material( const material_format::material& material )` — Writes all keys in a fixed order (only valid textures). Reading back with parse_material() gives the same values

<a id="ne-asset-material_format-h"></a>

## `ne/asset/material_format.h`

Material values (contents of .nmat; ne/asset/material_file.h converts to and from text). Model import (ne_cook) builds them from glTF and FBX, and at run time render::material_assets turns them into the GPU form (shader::material)

### `ne::asset::material_format::alpha_mode`(enum)

```cpp
enum class alpha_mode : u32
```

Alpha handling

- `opaque` — Opaque
- `mask` — Cut out by threshold
- `blend` — Blended (translucent)

### `ne::asset::material_format::shading_model`(enum)

```cpp
enum class shading_model : u32
```

Shading model (same numbers as the shaders' ne_shading_model_*; light response in ne/brdf.hlsli)

- `default_lit` — GGX specular + Lambert diffuse (glTF standard)
- `unlit` — Unlit (KHR_materials_unlit)
- `sheen` — Cloth (KHR_materials_sheen)
- `clearcoat` — An extra layer on top (KHR_materials_clearcoat)
- `subsurface` — Skin and similar (diffuse with light wrapping around, and transmission through thin areas; simplified)
- `hair` — Hair (Marschner / Karis model)

### `ne::asset::material_format::material`(struct)

```cpp
struct material
```

glTF metallic-roughness PBR and shading model values. Textures are referenced by texture asset (.ntex) GUID (invalid GUID means none). Factors multiply texture values (as in glTF). Model values (model_color, model_values, model_texture) mean different things per model:

```cpp
sheen       model_color rgb: sheen color  values[0]: sheen roughness  texture: rgb color, a roughness (sRGB)
clearcoat   values[0]: strength  values[1]: roughness  texture: r strength, g roughness (linear)
subsurface  model_color rgb: subsurface color  values[0]: opacity  texture: rgb color, a opacity (sRGB)
hair        values[0]: scatter  values[1]: backlit  model_flags: material_model_flag_hair_bitangent
```

- `float base_color[ 4 ]` — Base color (linear RGBA)
- `float emissive[ 3 ]` — Emission (linear RGB)
- `float metallic` — Metallic (0–1)
- `float roughness` — Roughness (0–1)
- `float alpha_cutoff` — Cutout threshold (for mask)
- `alpha_mode alpha` — Alpha handling
- `u32 flags` — Flags (double-sided, ...)
- `float normal_scale` — Strength of the normal map (multiplied with xy)
- `float occlusion_strength` — AO strength (0 disables, 1 uses the texture as is)
- `shading_model model` — Shading model
- `u32 model_flags` — Shading model flags
- `guid base_color_texture` — GUID of the base color texture (BC7 sRGB)
- `guid normal_texture` — GUID of the normal map (BC5; tangent-space xy)
- `guid orm_texture` — BC7(R = AO、G = roughness、B = metallic)
- `guid emissive_texture` — GUID of the emissive texture (BC7 sRGB)
- `float model_color[ 4 ]` — Shading model color
- `float model_values[ 4 ]` — Shading model values
- `guid model_texture` — Shading model texture GUID

### Functions, constants, type aliases and macros

- `inline constexpr u32 material_flag_double_sided = 1u << 0` — Draw both sides
- `inline constexpr u32 material_model_flag_hair_bitangent = 1u << 0` — hair: strand direction is the bitangent (UV V). Otherwise the tangent (UV U)

<a id="ne-asset-memory_assets-h"></a>

## `ne/asset/memory_assets.h`

Storage that turns values at hand directly into assets (not read from files; immediately ready). For the editor previewing sounds built from source files, etc.

```cpp
asset::memory_assets<audio::sound> previews;
audio::sound_asset s = previews.add( std::move( value ) );   // the GUID is a number local to the storage
previews.collect();                                          // discards those with no references (occasionally, on the owner thread)
```

Destroy the storage after all references to created assets are gone.

### `ne::asset::memory_assets`(class template)

```cpp
template <class T> class memory_assets final : public asset_storage<T>
```

Storage that turns values at hand directly into assets (immediately ready)

- `asset<T> add( T loaded )` — Inserts value and returns a ready asset (empty if it could not be inserted)
- `void collect()` — Discards assets with no references left

<a id="ne-asset-mesh_data-h"></a>

## `ne/asset/mesh_data.h`

Meshes built at run time from vertices and triangles, and conversion to .nmesh contents.

```cpp
asset::mesh_data data;
const u32 stone = data.add_slot( "stone", stone_material_guid );
data.positions.push_back( { 0.0f, 0.0f, 0.0f } ); ...                    // vertices, and triangles per slot (counterclockwise is the front)
data.slots[ stone ].indices.insert( data.slots[ stone ].indices.end(), { 0, 1, 2 } );
const guid id = guid::generate();
render::mesh_asset mesh = rt.meshes().create( id, "wall", asset::write_mesh( data, id ) );
```

Has no LODs, skin, blend shapes, or lightmap UVs. Models with source files are converted by ne_cook.

### `ne::asset::mesh_data` (struct)

```cpp
struct mesh_data
```

- `std::vector<glm::vec3> positions`
- `std::vector<mesh_format::vertex_attributes> attributes` — Same order as positions
- `std::vector<slot> slots` — Material slots and the triangles drawn with them (`name`, `material` (GUID of the default material), `indices`)
- `u32 add_slot( std::string name, const guid& material )` — Adds a slot and returns its number
- `bool empty() const noexcept` — No triangles

### Functions

- `std::vector<std::byte> write_mesh( const mesh_data& data, const guid& id )` — Converts to .nmesh contents (pass to mesh_assets::create()). Slots without triangles do not become submeshes. data must not be empty

<a id="ne-asset-mesh_file-h"></a>

## `ne/asset/mesh_file.h`

View that reads .nmesh (meshes) without copying. Format in ne/asset/mesh_format.h.

### `ne::asset::mesh_file_view`(class)

```cpp
class mesh_file_view
```

View referring to .nmesh contents without copying. open() validates the header, table of contents and chunk sizes, and returns each chunk as a typed span.

- `static result<mesh_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `const mesh_format::file_header& header() const noexcept` — Header
- `const mesh_format::mesh_info& info() const noexcept` — Mesh information
- `guid asset_guid() const noexcept` — Asset GUID
- `std::span<const float[ 3 ]> positions() const noexcept` — Vertex positions
- `std::span<const mesh_format::vertex_attributes> attributes() const noexcept` — Vertex attributes other than position
- `std::span<const u32> indices() const noexcept` — Index
- `std::span<const mesh_format::submesh> submeshes() const noexcept` — Submeshes
- `std::span<const mesh_format::material_slot> material_slots() const noexcept` — Material slots (indexed by a submesh's material_index) and names
- `guid material_slot_default( u32 slot ) const noexcept` — Default material GUID per slot
- `std::string_view material_slot_name( u32 slot ) const noexcept` — Slot name
- `std::span<const mesh_format::lod> lods() const noexcept` — LOD (lods is empty if none; then there is a single level). lod_ranges start at level 2, in submesh order per level
- `std::span<const mesh_format::lod_range> lod_ranges() const noexcept` — Index ranges per LOD and submesh
- `const std::optional<mesh_format::skin_info>& skin_info() const noexcept` — Skin (skin_info absent and skin empty if none)
- `std::span<const mesh_format::skin_vertex> skin() const noexcept` — Skin vertices (empty if none)
- `std::span<const mesh_format::joint_bounds> joint_bounds() const noexcept` — Per-joint bounding spheres (empty if none)
- `const std::optional<mesh_format::morph_info>& morph_info() const noexcept` — Blend shapes (morph_info absent and others empty if none)
- `std::span<const mesh_format::morph_target> morph_targets() const noexcept` — Blend shape targets (empty if none)
- `std::span<const char> morph_names() const noexcept` — Target names concatenated
- `std::string_view morph_name( const mesh_format::morph_target& t ) const noexcept` — Target name
- `std::span<const u32> morph_ranges() const noexcept` — Per-vertex delta ranges
- `std::span<const mesh_format::morph_delta> morph_deltas() const noexcept` — Deltas
- `const std::optional<mesh_format::lightmap_info>& lightmap_info() const noexcept` — Lightmap UVs (lightmap_info absent and lightmap_uvs empty if none)
- `std::span<const float[ 2 ]> lightmap_uvs() const noexcept` — Lightmap UVs (empty if none)
- `std::span<const std::byte> chunk_bytes( u32 id ) const noexcept` — Raw data of chunk id (for GPU upload)

<a id="ne-asset-mesh_format-h"></a>

## `ne/asset/mesh_format.h`

Format of converted mesh files (.nmesh). Written by ne_cook, loaded by the engine. The file consists of chunks (ne/asset/chunk_file.h).

Vertex data and indices are stored in a layout uploadable to the GPU as is. No conversion on load. Little endian.

Coordinates are right-handed, Y up, in meters. Front faces are counterclockwise.

### `ne::asset::mesh_format::bounds`(struct)

```cpp
struct bounds
```

Bounds (bounding sphere and AABB)

- `float center[ 3 ]` — Sphere center
- `float radius` — Sphere radius
- `float aabb_min[ 3 ]` — AABB minimum
- `float padding0` — Padding
- `float aabb_max[ 3 ]` — AABB maximum
- `float padding1` — Padding

### `ne::asset::mesh_format::mesh_info`(struct)

```cpp
struct mesh_info
```

Content of the INFO chunk

- `u32 vertex_count` — Number of vertices
- `u32 index_count` — Number of indices (original mesh)
- `u32 submesh_count` — Number of submeshes
- `u32 material_count` — Number of material slots
- `bounds mesh_bounds` — Bounds of the whole mesh

### `ne::asset::mesh_format::vertex_attributes`(struct)

```cpp
struct vertex_attributes
```

Vertex attributes other than position (positions are a separate stream because depth passes and culling use them alone)

- `float normal[ 3 ]` — Normals
- `float tangent[ 4 ]` — Tangent (w is the bitangent direction, ±1)
- `float uv[ 2 ]` — UV

### `ne::asset::mesh_format::submesh`(struct)

```cpp
struct submesh
```

Submesh (a range drawn with the same material)

- `u32 index_offset` — First index
- `u32 index_count` — Number of indices
- `u32 material_index` — Material slot index
- `u32 padding` — Padding
- `bounds submesh_bounds` — Submesh bounds

### `ne::asset::mesh_format::material_slot`(struct)

```cpp
struct material_slot
```

Material slot (material_count of them; a submesh's material_index is this index). Names are in MSLN. The mesh holds no material values: the material to draw (.nmat) is pointed to per slot by mesh_renderer::materials, and empty fields use material (material.<name> in the model's meta file; the default material if invalid)

- `guid material` — GUID of the default material (.nmat)
- `u32 name_offset` — Position of the name (byte offset within the MSLN chunk)
- `u32 name_length` — Name length (bytes)

### `ne::asset::mesh_format::skin_info`(struct)

```cpp
struct skin_info
```

Skin: joints that move a vertex (up to 4). Position, normal and tangent are in bind-pose mesh space (position = Σ weight × skin_palette[ joint ] × vertex; skin_palette is in the skeleton's skin_joints order)

- `guid skeleton` — Skeleton (.nskel) GUID
- `u32 joint_count` — The skeleton's skin_joint_count (joint indices are below this)
- `u32 padding[ 3 ]` — Padding

### `ne::asset::mesh_format::skin_vertex`(struct)

```cpp
struct skin_vertex
```

One skin vertex

- `u16 joints[ skin_influences ]` — Indices of influencing joints
- `u16 weights[ skin_influences ]` — Weights (unorm16; they sum to 65535; in descending weight order)

### `ne::asset::mesh_format::morph_info`(struct)

```cpp
struct morph_info
```

Blend shapes: per vertex, only deltas of targets that move it (sparse). Deformed vertex = vertex + Σ ( weight − default weight ) × delta (vertices have the default weights baked in; normals and tangents are normalized after adding). Every LOD level uses the same vertices, so it applies as is

- `u32 target_count` — Number of targets
- `u32 delta_count` — Number of deltas
- `u32 padding[ 2 ]` — Padding

### `ne::asset::mesh_format::morph_target`(struct)

```cpp
struct morph_target
```

One blend shape target

- `u32 name_offset` — Position of the name (byte offset within the MRPN chunk)
- `u32 name_length` — Name length (bytes)
- `float default_weight` — glTF default weight (baked into vertices)
- `float max_displacement` — Maximum position delta length (per unit weight; expands culling bounds)

### `ne::asset::mesh_format::morph_delta`(struct)

```cpp
struct morph_delta
```

Delta for one vertex and one target

- `u32 target` — Target index
- `float position[ 3 ]` — Position delta
- `float normal[ 3 ]` — Normal delta
- `float tangent[ 3 ]` — Tangent delta

### `ne::asset::mesh_format::lod`(struct)

```cpp
struct lod
```

One LOD level. From level 2, reduced indices using the same vertices (continuing INDX) are held per submesh as lod_ranges

- `float error` — Shape difference from the original mesh (mesh-space distance; 0 for level 1). This level can be used if this is small on screen
- `u32 index_count` — Number of indices at this level (sum over submeshes)
- `u32 padding[ 2 ]` — Padding

### `ne::asset::mesh_format::lod_range`(struct)

```cpp
struct lod_range
```

Index range for one LOD and one submesh

- `u32 index_offset` — First index
- `u32 index_count` — Number of indices

### `ne::asset::mesh_format::lightmap_info`(struct)

```cpp
struct lightmap_info
```

Lightmap UV information. UVs are laid out for this resolution (texels per edge) with gaps between charts. The scene atlas allocates at this resolution or higher (smaller makes chart colors bleed)

- `u32 resolution` — Resolution (texels per edge)
- `float surface_area` — Surface area (mesh-space m²; used to decide resolution from texel density)
- `u32 padding[ 2 ]` — Padding

### `ne::asset::mesh_format::joint_bounds`(struct)

```cpp
struct joint_bounds
```

Bounding sphere per skin joint (bind-pose mesh space), enclosing vertices whose largest weight is that joint. At run time, spheres moved by skin matrices are combined into the instance bounds (for culling). radius < 0 means a joint with no vertices

- `float center[ 3 ]` — Center
- `float radius` — Radius

### Functions, constants, type aliases and macros

- `using file_header = chunk_file::file_header` — File header
- `using chunk_entry = chunk_file::chunk_entry` — One table-of-contents entry
- `inline constexpr std::string_view asset_type = "mesh"` — Asset type name
- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'M', 'S' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one mesh_info)
- `inline constexpr u32 chunk_positions = make_fourcc( 'V', 'P', 'O', 'S' )` — ID of the VPOS chunk (contains vertex_count float3 values)
- `inline constexpr u32 chunk_attributes = make_fourcc( 'V', 'A', 'T', 'R' )` — ID of the VATR chunk (contains vertex_count vertex_attributes values)
- `inline constexpr u32 chunk_indices = make_fourcc( 'I', 'N', 'D', 'X' )` — ID of the INDX chunk (contains index_count u32 values)
- `inline constexpr u32 chunk_submeshes = make_fourcc( 'S', 'U', 'B', 'M' )` — ID of the SUBM chunk (contains submesh_count submesh values)
- `inline constexpr u32 chunk_material_slots = make_fourcc( 'M', 'S', 'L', 'T' )` — ID of the MSLT chunk (contains material_count material_slot values)
- `inline constexpr u32 chunk_material_names = make_fourcc( 'M', 'S', 'L', 'N' )` — ID of the MSLN chunk (contains the slot names concatenated; UTF-8, no terminator)
- `inline constexpr u32 chunk_skin_info = make_fourcc( 'S', 'K', 'N', 'I' )` — ID of the SKNI chunk (contains one skin_info; only for skinned meshes)
- `inline constexpr u32 chunk_skin = make_fourcc( 'S', 'K', 'I', 'N' )` — ID of the SKIN chunk (contains vertex_count skin_vertex values; only for skinned meshes)
- `inline constexpr u32 chunk_joint_bounds = make_fourcc( 'S', 'K', 'B', 'D' )` — ID of the SKBD chunk (contains skin_info::joint_count joint_bounds values; only for skinned meshes)
- `inline constexpr u32 chunk_lods = make_fourcc( 'L', 'O', 'D', 'S' )` — ID of the LODS chunk (contains one lod per level; the first level is the original mesh; if absent there is only one level)
- `inline constexpr u32 chunk_lod_ranges = make_fourcc( 'L', 'O', 'D', 'R' )` — ID of the LODR chunk (contains ( level count - 1 ) × submesh_count lod_range values, from the second level, submeshes in order within each level)
- `inline constexpr u32 chunk_morph_info = make_fourcc( 'M', 'R', 'P', 'I' )` — ID of the MRPI chunk (contains one morph_info; only for meshes with blend shapes)
- `inline constexpr u32 chunk_morph_targets = make_fourcc( 'M', 'R', 'P', 'T' )` — ID of the MRPT chunk (contains target_count morph_target values)
- `inline constexpr u32 chunk_morph_names = make_fourcc( 'M', 'R', 'P', 'N' )` — ID of the MRPN chunk (contains the target names concatenated; UTF-8, no terminator)
- `inline constexpr u32 chunk_morph_ranges = make_fourcc( 'M', 'R', 'P', 'V' )` — ID of the MRPV chunk (contains ( vertex_count + 1 ) u32 values; the deltas of vertex v are [ v, v + 1 ))
- `inline constexpr u32 chunk_morph_deltas = make_fourcc( 'M', 'R', 'P', 'D' )` — ID of the MRPD chunk (contains delta_count morph_delta values, in vertex order)
- `inline constexpr u32 chunk_lightmap_info = make_fourcc( 'L', 'M', 'A', 'P' )` — ID of the LMAP chunk (contains one lightmap_info; only for meshes with a second UV set)
- `inline constexpr u32 chunk_lightmap_uvs = make_fourcc( 'L', 'M', 'U', 'V' )` — ID of the LMUV chunk (contains vertex_count float2 values in [0, 1]; charts do not overlap)
- `inline constexpr u32 skin_influences = 4` — Maximum joints influencing a vertex

<a id="ne-asset-meta_file-h"></a>

## `ne/asset/meta_file.h`

Reading and writing asset meta files (<source file>.nmeta).

### `ne::asset::meta_keys`(enum)

```cpp
enum class meta_keys : u8
```

Which keys to write when writing settings to a meta file (used by read_* / write_* pairs)

- `as_needed` — Those differing from defaults plus those already written (keeps meta files short)
- `all` — All (writing and reading back gives the same values; editor undo state, ...)

### `ne::asset::meta_file`(class)

```cpp
class meta_file
```

Asset meta file (<source file>.nmeta; read and written by ne_cook, created by the editor)

```cpp
# ne asset meta
guid = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071
type = model
scale = 1
optimize = true
```

A list of "key = value" lines. Lines starting with # are comments. Key order is preserved. Keys starting with editor. are values used only by the editor (ne_cook ignores them, and changing them does not trigger reconversion; without_editor_keys()).

- `static result<meta_file> parse( std::string_view text )` — Reads meta file text
- `static result<meta_file> load( const std::filesystem::path& path )` — Reads from a file (unreadable files and errors give errors with the path)
- `std::string serialize() const` — Converts to meta file text
- `guid id() const noexcept` — Asset GUID
- `void set_id( guid value ) noexcept` — Writes the GUID
- `const std::string& type() const noexcept` — Asset type
- `void set_type( std::string value )` — Writes the type
- `std::string_view get( std::string_view key, std::string_view fallback = {} ) const` — Value of a cook setting (fallback if the key is missing)
- `float get_float( std::string_view key, float fallback ) const` — Reads a key's value as a number (fallback if absent or unreadable)
- `bool get_bool( std::string_view key, bool fallback ) const` — Reads a key's value as a boolean (fallback if absent or unreadable)
- `bool set_default( std::string_view key, std::string_view value )` — Adds the value if the key is missing (true if added)
- `void set( std::string_view key, std::string_view value )` — Changes a value (adds the key if missing)
- `static bool is_editor_key( std::string_view key ) noexcept` — A key used only by the editor (does not affect conversion)
- `meta_file without_editor_keys() const` — Copy without editor-only keys (ne_cook uses it to decide whether to reconvert)

### Functions, constants, type aliases and macros

- `std::filesystem::path meta_path_for( const std::filesystem::path& source )` — Path of source's meta file (<source>.nmeta)

<a id="ne-asset-radiance_hdr-h"></a>

## `ne/asset/radiance_hdr.h`

Writes Radiance HDR (.hdr; RGBE). Used by environment map capture (editor). ne_cook reads it (panorama_reader). For widths 8–32767, new-style per-row RLE (raw runs only); otherwise pixels are written as is. Negative, NaN and infinity become 0

### Functions, constants, type aliases and macros

- `std::vector<std::byte> write_radiance_hdr( u32 width, u32 height, std::span<const glm::vec3> radiance )` — File contents of width × height linear values (row order, from the top row)

<a id="ne-asset-runtime_settings_file-h"></a>

## `ne/asset/runtime_settings_file.h`

Runtime settings file (runtime.nrs at the root of the source asset folder; one per project). Values read when the game starts (ne/app/runtime_settings.h), written by "Use in game" in the editor's pipeline workspace. ne_cook validates it as type runtime_settings and copies the text as is.

```cpp
# ne runtime settings
pipeline = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   ← GUID of the render pipeline (.nrp) the game draws with
input = 8d1e…                                  ← GUID of the game's input bindings (.ninput) (app::game_input::create( rt ))
```

"key = value" lines (lines starting with # are comments). Unwritten keys use defaults (all none). Unknown keys and unreadable values are errors (with the line number)

### `ne::asset::runtime_settings`(struct)

```cpp
struct runtime_settings
```

Runtime settings (first scene, window, language, ...)

- `guid pipeline` — GUID of the render pipeline (.nrp) (if invalid, the standard one)
- `guid input` — GUID of the input bindings (.ninput) (none if invalid)

### Functions, constants, type aliases and macros

- `inline constexpr std::string_view runtime_settings_asset_type = "runtime_settings"` — Runtime settings asset type
- `inline constexpr std::string_view runtime_settings_file = "runtime.nrs"` — Runtime settings file name
- `result<runtime_settings> parse_runtime_settings( std::string_view text )` — Reads runtime settings text
- `std::string serialize_runtime_settings( const runtime_settings& settings )` — Writes all keys (keys with invalid GUIDs are not written). Reading back with parse_runtime_settings() gives the same values

<a id="ne-asset-shading_models-h"></a>

## `ne/asset/shading_models.h`

Table of shading model values (per-model meanings of the generic fields model_color, model_values, model_texture and model_flags of material_format::material). .nmat keys (material_file), model defaults (set_shading_model()) and the rows of the editor's material tab are all built from this table. Shaders (ne/material.hlsli) read the same fields of the GPU form (shader::material) with the same meanings.

```cpp
for( const model_parameter& p : shading_model_parameters( m.model ) )
{
    std::span<float> values = parameter_values( m, p );   // 3 for colors, 1 for values (empty for textures and flags)
}
```

### `ne::asset::model_slot`(enum)

```cpp
enum class model_slot : u8
```

The material field that holds a shading model value

- `color` — rgb of model_color (linear)
- `value0` — model_values[ 0 ]
- `value1` — model_values[ 1 ]
- `texture` — model_texture
- `flag` — One bit of model_flags (model_parameter::flag)

### `ne::asset::color_default`(enum)

```cpp
enum class color_default : u8
```

Default color (derived from base_color when the model is chosen)

- `base_color` — The same color as the base color
- `sqrt_base_color` — √ (same hue, slightly brighter; Filament's sheen default)

### `ne::asset::model_parameter`(struct)

```cpp
struct model_parameter
```

One shading model value (name, field, range)

- `std::string_view key` — .nmat key. Editor text is "material.<key>"
- `model_slot slot` — The field that holds the value
- `float default_value = 0.0f` — Default value (when slot is value0 / value1)
- `color_default color = color_default::base_color` — Default color (when slot is color)
- `texture_format::usage usage = texture_format::usage::base_color` — Texture usage (when slot is texture)
- `u32 flag = 0` — Bit of model_flags set when used (when slot is flag)

### Functions, constants, type aliases and macros

- `inline constexpr material_format::shading_model all_shading_models[] = { material_format::shading_model::default_lit, material_format::shading_model::unlit, material_format::shading_model::sheen, material_format::shading_model::clearcoat, material_format::shading_model::subsurface, material_format::shading_model::hair, }` — All shading models (in the editor's list order)
- `constexpr std::span<const model_parameter> shading_model_parameters( material_format::shading_model model ) noexcept` — List of values of a shading model (none for default_lit and unlit)
- `constexpr const model_parameter* shading_model_texture( material_format::shading_model model ) noexcept` — The texture value of a shading model (nullptr if none)
- `std::string_view shading_model_name( material_format::shading_model model ) noexcept` — Name of the shading model (the value written in .nmat, such as "default_lit")
- `std::optional<material_format::shading_model> parse_shading_model( std::string_view name ) noexcept` — Shading model by name (nullopt if absent)
- `void set_shading_model( material_format::material& material, material_format::shading_model model ) noexcept` — Changes the model and resets model values to that model's defaults (value meanings differ per model)
- `std::span<float> parameter_values( material_format::material& material, const model_parameter& parameter ) noexcept` — Location of values (3 for colors, 1 for values; empty for textures and flags)
- `std::span<const float> parameter_values( const material_format::material& material, const model_parameter& parameter ) noexcept` — Location of values within the material

<a id="ne-asset-skeleton_file-h"></a>

## `ne/asset/skeleton_file.h`

Writing .nskel (skeletons) and a view that reads it without copying (skeleton_file_view).

### `ne::asset::skeleton_file_contents`(struct)

```cpp
struct skeleton_file_contents
```

Contents for writing .nskel (used by ne_cook and tests)

- `guid id` — Asset GUID
- `std::vector<skeleton_format::joint> joints` — Joints
- `std::vector<skeleton_format::joint_name> names` — Joint names (same count as joints)
- `std::vector<u32> skin_joints` — Skin joint indices
- `std::vector<skeleton_format::matrix> inverse_bind` — Inverse bind pose matrices (same count as skin_joints)

### `ne::asset::skeleton_file_view`(class)

```cpp
class skeleton_file_view
```

View referring to .nskel contents without copying. open() validates joint order (parents first) and index ranges

- `static result<skeleton_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `guid asset_guid() const noexcept` — Asset GUID
- `const skeleton_format::skeleton_info& info() const noexcept` — Skeleton information
- `std::span<const skeleton_format::joint> joints() const noexcept` — Joints
- `std::span<const skeleton_format::joint_name> names() const noexcept` — Joint names
- `std::span<const u32> skin_joints() const noexcept` — Skin joint indices
- `std::span<const skeleton_format::matrix> inverse_bind() const noexcept` — Inverse bind matrices of skin joints

### Functions, constants, type aliases and macros

- `inline std::vector<std::byte> build_skeleton_file( const skeleton_file_contents& contents )` — Builds .nskel bytes

<a id="ne-asset-skeleton_format-h"></a>

## `ne/asset/skeleton_format.h`

Format of converted skeleton files (.nskel). ne_cook writes them from glTF skins; the engine (ne::anim) loads them. The file consists of chunks (ne/asset/chunk_file.h).

- Joints are the glTF nodes that are skin joints and their ancestors (up to the scene root). Parents always come before children (computing parent matrix × own matrix from the start gives model space)
- Skin joints (skin_joints) are the list of indices referenced by mesh vertices. Inverse bind matrices are in the same order
- Conversion scale (scale in the meta file) is baked into translation components (initial pose, animation, inverse bind matrices) and mesh vertices (uniform scale can be moved out of the parent-child matrices, so no matrix needs to be applied at the root)

### `ne::asset::skeleton_format::matrix`(struct)

```cpp
struct matrix
```

4x4 matrix (column-major)

- `float m[ 16 ]` — Elements (column-major, as in GLM)

### `ne::asset::skeleton_format::skeleton_info`(struct)

```cpp
struct skeleton_info
```

Content of the INFO chunk

- `u32 joint_count` — Number of joints
- `u32 skin_joint_count` — Number of skin joints
- `u32 padding[ 2 ]` — Padding

### `ne::asset::skeleton_format::joint`(struct)

```cpp
struct joint
```

Joints and initial pose (joints the animation does not move stay in this pose)

- `i32 parent` — Index of the parent joint (no_parent or an index earlier than itself)
- `u32 padding0[ 3 ]` — Padding
- `float translation[ 3 ]` — Translation
- `float padding1` — Padding
- `float rotation[ 4 ]` — Rotation (quaternion, xyzw)
- `float scale[ 3 ]` — Scale
- `float padding2` — Padding

### `ne::asset::skeleton_format::joint_name`(struct)

```cpp
struct joint_name
```

Joint name (fixed length)

- `char text[ 64 ]` — Name (UTF-8, NUL-terminated)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = make_fourcc( 'N', 'E', 'S', 'K' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one skeleton_info)
- `inline constexpr u32 chunk_joints = make_fourcc( 'J', 'O', 'I', 'N' )` — ID of the JOIN chunk (contains joint_count joint values)
- `inline constexpr u32 chunk_names = make_fourcc( 'N', 'A', 'M', 'E' )` — ID of the NAME chunk (contains joint_count joint_name values)
- `inline constexpr u32 chunk_skin_joints = make_fourcc( 'S', 'K', 'J', 'T' )` — ID of the SKJT chunk (contains the skin joint indices: skin_joint_count u32 values)
- `inline constexpr u32 chunk_inverse_bind = make_fourcc( 'I', 'B', 'N', 'D' )` — ID of the IBND chunk (contains skin_joint_count matrix values)
- `inline constexpr i32 no_parent = -1` — Parent index of root joints

<a id="ne-asset-sound_file-h"></a>

## `ne/asset/sound_file.h`

View that reads .nsound (sounds) without copying. Format in ne/asset/sound_format.h.

### `ne::asset::sound_file_view`(class)

```cpp
class sound_file_view
```

View referring to .nsound contents without copying. open() validates format, length, loop range and data size

- `static result<sound_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `const sound_format::sound_info& info() const noexcept` — Sound information
- `guid asset_guid() const noexcept` — Asset GUID
- `std::span<const i16> samples() const noexcept` — pcm_s16: interleaved samples (aligned to 16 bytes, so readable as i16)
- `std::span<const std::byte> encoded() const noexcept` — The Ogg Vorbis stream (when codec is vorbis)

<a id="ne-asset-sound_format-h"></a>

## `ne/asset/sound_format.h`

Format of converted sound files (.nsound). Written by ne_cook, loaded by the engine (in chunk_file.h form).

Chunks:

```cpp
INFO  sound_info (format, sample rate, channel count, length, loop range)
DATA  pcm_s16 … interleaved 16-bit signed integers (frame_count × channels)
      vorbis  … Ogg Vorbis stream (decoded bit by bit at run time; streamed sounds)
```

The original sample rate and channel count (1 or 2) are kept as is. Conversion to the output device rate is done by the player (XAudio2). The loop range is [loop_start, loop_end) in frames. Looping sounds play from the start to loop_end, then return to loop_start (allowing an intro followed by a repeating section). Little endian.

### `ne::asset::sound_format::codec`(enum)

```cpp
enum class codec : u32
```

Content format

- `pcm_s16` — 16-bit PCM
- `vorbis` — Ogg Vorbis

### `ne::asset::sound_format::sound_info`(struct)

```cpp
struct sound_info
```

Content of the INFO chunk

- `codec format` — Content format
- `u32 sample_rate` — Sampling rate (Hz)
- `u32 channels` — Number of channels (1 or 2)
- `u32 reserved` — Reserved
- `u64 frame_count` — Number of frames (samples per channel)
- `u64 loop_start` — Loop start (frames)
- `u64 loop_end` — Frames (loop_start < loop_end <= frame_count)

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'S', 'D' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 max_channels = 2` — Maximum number of channels
- `inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'I', 'N', 'F', 'O' )` — ID of the INFO chunk (contains one sound_info)
- `inline constexpr u32 chunk_data = chunk_file::make_fourcc( 'D', 'A', 'T', 'A' )` — ID of the DATA chunk (contains the sound data: PCM or Ogg Vorbis)

<a id="ne-asset-source_types-h"></a>

## `ne/asset/source_types.h`

Convertible source file extensions and their asset types (ne_cook's cook_asset() dispatch, meta files the editor writes when creating or importing). The extension list is compared in tests with ne_asset_extensions() in cmake/ne_assets.cmake. Type names are also compared in tests with each module's constants (render::gpu_mesh::asset_type, ...; held as strings since ne_core cannot see them).

### `ne::asset::source_type`(struct)

```cpp
struct source_type
```

One convertible source file kind (extension and type)

- `std::string_view extension` — Extension (lowercase, such as ".gltf")
- `std::string_view type` — Meta file type ("model"). May differ from the type of the converted index (models become mesh)

### Functions, constants, type aliases and macros

- `std::span<const source_type> source_types() noexcept` — All (no overlapping extensions). Models, sounds, fonts, environments, textures (images; images used by .gltf are skipped during conversion), UI, style sheets, scenes, DDGI, render pipelines, input bindings, materials
- `std::string lower_extension( const std::filesystem::path& path )` — Extension in ASCII lowercase (".GLTF" → ".gltf"; names that are only ".gltf" and names ending in a folder separator have no extension)
- `std::optional<std::string_view> source_type_of( const std::filesystem::path& path )` — Asset type of path (source file) (none for unconvertible extensions)
- `bool is_source_file( const std::filesystem::path& path )` — A source file that can be cooked

<a id="ne-asset-texture_file-h"></a>

## `ne/asset/texture_file.h`

View that reads .ntex (textures) without copying, and a function that reads only the usage. Format in ne/asset/texture_format.h.

### `ne::asset::texture_file_view`(class)

```cpp
class texture_file_view
```

View referring to .ntex contents without copying. open() validates the header and mip table

- `static result<texture_file_view> open( std::span<const std::byte> data )` — Validates bytes and creates a view
- `const texture_format::file_header& header() const noexcept` — Header
- `guid asset_guid() const noexcept` — Asset GUID
- `u32 mip_count() const noexcept` — Number of mips
- `const texture_format::mip_entry& mip( u32 index ) const noexcept` — One mip table entry
- `std::span<const std::byte> mip_bytes( u32 index ) const noexcept` — Mip bytes

### Functions, constants, type aliases and macros

- `inline std::optional<texture_format::usage> read_texture_usage( const std::filesystem::path& path )` — Usage of a .ntex file (reads only the header; the editor checks whether it fits a material row). None if unreadable or a different version

<a id="ne-asset-texture_format-h"></a>

## `ne/asset/texture_format.h`

Format of converted texture files (.ntex). Written by ne_cook, loaded by the engine.

File layout:

```
file_header
mip_entry × mip_count     (mip 0 is the largest)
data of each mip          (aligned to 16 bytes)
```

Each mip packs rows of blocks (BC is 4×4 pixels) at row_pitch bytes each (GPU row alignment is done by the reader). Little endian.

### `ne::asset::texture_format::pixel_format`(enum)

```cpp
enum class pixel_format : u32
```

Pixel format

- `bc7_srgb` — BC7 sRGB (color: base color, emissive)
- `bc7` — Linear data (ORM: R = AO, G = roughness, B = metallic)
- `bc5` — Normal (tangent-space xy; z is sqrt( 1 - x² - y² ))

### `ne::asset::texture_format::usage`(enum)

```cpp
enum class usage : u32
```

Texture usage (how it is cooked and what it means in materials)

- `base_color` — Base color (sRGB)
- `normal` — Normal map
- `orm` — Occlusion, roughness, metallic
- `emissive` — Emission (sRGB)

### `ne::asset::texture_format::file_header`(struct)

```cpp
struct file_header
```

File header

- `u32 magic` — Mark at the start of the file
- `u32 version` — Format version
- `guid asset_guid` — Asset GUID
- `pixel_format format` — Pixel format
- `u32 width` — Width
- `u32 height` — Height
- `u32 mip_count` — Number of mips
- `usage texture_usage` — Usage
- `u32 reserved[ 3 ]` — Reserved

### `ne::asset::texture_format::mip_entry`(struct)

```cpp
struct mip_entry
```

One mip table entry (position, size)

- `u64 offset` — Position from the start of the file (bytes)
- `u64 size` — Size (bytes; row_pitch × rows)
- `u32 width` — Width (pixels)
- `u32 height` — Height
- `u32 row_pitch` — Bytes per block row
- `u32 rows` — Number of block rows

### Functions, constants, type aliases and macros

- `inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'T', 'X' )` — Mark at the start of the file
- `inline constexpr u32 version = 1` — Format version
- `inline constexpr u32 data_alignment = 16` — Data alignment (bytes)
- `inline constexpr u32 max_mips = 16` — Maximum number of mips
- `constexpr std::string_view usage_name( usage u ) noexcept` — Usage name (usage in meta files: base_color, normal, orm, emissive)
- `inline constexpr usage all_usages[] = { usage::base_color, usage::normal, usage::orm, usage::emissive }` — All usages (menu order) and the usage when absent from the meta file
- `inline constexpr usage default_usage = usage::base_color` — Default usage
- `constexpr std::optional<usage> parse_usage( std::string_view name ) noexcept` — Usage by name (nullopt if absent)
- `constexpr u32 block_bytes( pixel_format ) noexcept` — Bytes per block (4×4 pixels). 16 for both BC5 and BC7
