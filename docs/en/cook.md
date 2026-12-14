# cook — Asset cooking (ne_cook)

Asset conversion (cook). Used by the command-line `ne_cook` and by the editor (which converts imported and newly created items on the spot). The libraries are `ne_cook` and `ne_cook_gpu`, which bakes environments on the GPU.

- `cook.h`: converts the source asset folder into a converted folder and a list. Unchanged items are skipped (decided by key files).
- `model_folder.h`: imports models (`.gltf`, `.glb`, `.fbx`) and creates materials (`Materials/*.nmat`), image meta files, and `material.<name>` entries in the meta file.
- `mesh_settings.h` / `sound_import.h`: conversion settings in meta files (LOD, lightmap UVs, sound quality, ...) and inspection of source files.
- `environment_baker.h` / `gpu_environment_baker.h`: build ambient lighting (a prefiltered cube map and SH) from an HDR panorama.

## Headers

- [`ne/cook/cook.h`](#ne-cook-cook-h) — Asset cooking
- [`ne/cook/environment_baker.h`](#ne-cook-environment_baker-h) — Environment map baking
- [`ne/cook/gpu_environment_baker.h`](#ne-cook-gpu_environment_baker-h) — Bakes environments on the GPU
- [`ne/cook/mesh_settings.h`](#ne-cook-mesh_settings-h) — Model cook settings and source file inspection
- [`ne/cook/model_folder.h`](#ne-cook-model_folder-h) — Model import and model folders
- [`ne/cook/sound_import.h`](#ne-cook-sound_import-h) — Decoding sound source files and their cook settings

<a id="ne-cook-cook-h"></a>

## `ne/cook/cook.h`

Asset conversion (cook). Used by the command-line tool ne_cook and the editor (converting imported and newly created items on the spot).

- Environments (HDR panoramas .hdr / .exr) are converted with cook_options::environment (uses the GPU; fails without it; not needed when conversion is skipped because nothing changed)
- A meta file (<source file>.nmeta) is placed next to each source file (glTF, FBX, ...), storing the GUID and conversion settings. It is created if missing. Meta files go into version control with their source files.
- Images (PNG, JPEG, TGA, BMP) are standalone textures (.ntex, type "texture"). Usage is the meta file's usage (base_color, normal, orm, emissive).
- Models (glTF, FBX) become one mesh (.nmesh, type "mesh"; GUID from the model's meta file). Skeletons and animations are built together as child assets (cooked_asset::sub_assets). Materials and textures are the .nmat files and images placed by import (ne/cook/model_folder.h), each converted on its own.
- Progress: cook_options::progress is called from the conversion thread at each stage (fraction never goes back; 1 at the end on success).
- Output is <output_dir>/<GUID>.<extension>. Conversion is skipped if the source file, meta file and converter version match the previous run (decided by <output_dir>/.cache/<GUID>.key).

### `ne::cook::cook_stage`(enum)

```cpp
enum class cook_stage : u8
```

Conversion stage (what it is doing now)

- `read` — Reading the source file
- `animation` — Cooking skeletons and animations
- `build` — Building meshes (LOD) and sounds
- `write` — Writing the cooked files

### `ne::cook::cook_progress`(struct)

```cpp
struct cook_progress
```

Conversion progress (current asset and stage)

- `float fraction = 0.0f` — Progress within one source file (0–1)
- `cook_stage stage = cook_stage::read` — Current stage (read, convert, write)

### `ne::cook::cook_options`(struct)

```cpp
struct cook_options
```

Conversion settings

- `std::filesystem::path source_root` — Source file folder (the base of the relative paths written in the list)
- `std::filesystem::path output_dir` — Folder where converted files are written
- `bool force = false` — Always convert, ignoring the cache
- `environment_baker* environment = nullptr` — Environment baking (ne/cook/environment_baker.h; not owned)
- `std::function<void( const cook_progress& )> progress` — Function that reports progress (called from the cooking thread; nothing is reported if none)

### `ne::cook::cooked_asset`(struct)

```cpp
struct cooked_asset
```

One converted (or skipped) asset

- `guid id` — Asset GUID
- `std::string type` — Asset type ("mesh" and so on)
- `std::string output_file` — The cooked file (relative path from output_dir)
- `std::string source` — Relative path from source_root ('/' separators)
- `bool skipped = false` — Cooking was skipped because nothing changed
- `std::vector<cooked_asset> sub_assets` — Assets built together (model skeletons and animations, light probe bricks; source is "<source file>#<name>")

### `ne::cook::cook_summary`(struct)

```cpp
struct cook_summary
```

Summary of conversion results

- `std::vector<cooked_asset> assets` — Converted assets (those in the list)
- `u32 cooked = 0` — Number converted
- `u32 skipped = 0` — Number skipped because unchanged
- `u32 failed = 0` — Number failed

### Functions, constants, type aliases and macros

- `result<cooked_asset> cook_asset( const std::filesystem::path& source, const cook_options& options )` — Cooks one asset (for example when importing in the editor)
- `cook_summary cook_assets( std::span<const std::filesystem::path> sources, const cook_options& options )` — Converts several assets and writes the successful ones to output_dir/asset_manifest.txt (child assets become entries too). If any fails, no manifest is written (so the next build reruns).
- `std::vector<std::filesystem::path> source_dependencies( const std::filesystem::path& source )` — Files read when converting a source file (source file, meta file, model .bin, ...). Used for build dependencies (ne_cook --depfile)
- `asset::asset_entry manifest_entry( const cooked_asset& cooked, const std::filesystem::path& output_dir )` — Manifest entry for one converted item (excluding sub_assets) (path under output_dir)

<a id="ne-cook-environment_baker-h"></a>

## `ne/cook/environment_baker.h`

Environment map baking: from an HDR panorama (equirectangular), builds a GGX-prefiltered cube map (BC6H) and irradiance SH. cook converts environments (.hdr / .exr) with this (cook_options::environment). It is heavy, so the implementation is on the GPU (gpu_environment_baker.h).

Orientation is ne's (right-handed, Y up, -Z forward). The center of the panorama is -Z, going right is +X, the top edge is +Y (u = 0.5 + atan2( x, -z ) ÷ 2π, v = acos( y ) ÷ π). Output layout and orientation are in ne/asset/environment_format.h

### `ne::cook::panorama_image`(struct)

```cpp
struct panorama_image
```

Linear RGB HDR image (rows from the top; width × height × 3 floats)

- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `std::vector<float> rgb` — Pixel values (RGB order)

### `ne::cook::environment_bake_settings`(struct)

```cpp
struct environment_bake_settings
```

Environment map bake settings (cube map size, sample count, ...)

- `u32 face_size = 256` — Cube map face edge (power of two, 16–2048). Mips down to 4 × 4
- `u32 sample_count = 256` — Number of samples taken per pixel for prefiltering
- `bool high_quality = true` — Also try the two-partition BC6H modes (slower, but better quality)

### `ne::cook::baked_environment`(struct)

```cpp
struct baked_environment
```

Bake result (prefiltered cube map mips and irradiance SH)

- `u32 face_size = 0` — Size of one cube map face (pixels)
- `u32 mip_count = 0` — Number of mips
- `std::vector<std::byte> cube` — BC6H. Per face from mip 0 (the ECUB layout of environment_format)
- `std::array<std::array<float, 3>, 9> sh = {}` — SH of irradiance ÷ π (rgb; basis in ne/interop/sh.h)

### `ne::cook::environment_baker`(class)

```cpp
class environment_baker
```

Environment map baking interface (CPU and GPU implementations)

- `virtual result<baked_environment> bake( const panorama_image& panorama, const environment_bake_settings& settings ) = 0` — Bakes ambient lighting from a panorama
- `virtual u64 version() = 0` — Version of the bake contents (changes when shaders change; mixed into the conversion cache key; 0 if unreadable)
- `virtual result<std::vector<std::byte>> bake_brdf_lut() = 0` — Split-sum BRDF table (size and sample count from ne/asset/brdf_lut_format.h; R16G16_FLOAT packed row by row)

### Functions, constants, type aliases and macros

- `constexpr u32 environment_mip_count( u32 face_size ) noexcept` — Computes the number of mips from a face's edge length (down to 4 × 4)

<a id="ne-cook-gpu_environment_baker-h"></a>

## `ne/cook/gpu_environment_baker.h`

environment_baker that bakes environments on the GPU (rhi compute) (library ne_cook_gpu). Shaders are <shader_directory>/ne_cook.*.cso (tools/cook/shaders/).

- One bake is one gpu_runner::run() (record, submit, and read back once the GPU finishes)
- Without a runner, it creates its own device on the first bake (ne_cook_cli). The editor passes a runner that has the render thread record through app::gpu_work (D3D12 has one device per adapter, so no second rhi::device is created)

### `ne::cook::gpu_runner`(class)

```cpp
class gpu_runner
```

Interface for running one piece of GPU work

- `virtual result<rhi::device*> device() = 0` — The device to use (may be created on the first call; an error if it cannot be created)
- `virtual result<void> run( function_ref<void( rhi::command_context& )> record ) = 0` — Has record record its commands, submits them, and waits until the GPU finishes. record must record only what the compute queue supports (some runners run on the compute queue; do not use draws, render passes, or transitions to pixel shader states)

### Functions, constants, type aliases and macros

- `std::unique_ptr<gpu_runner> make_frame_runner( rhi::device& device )` — A runner that uses one frame on device (begin_frame() → end_frame() → wait_idle(); use it outside rendering frames; it does not own device)
- `std::unique_ptr<environment_baker> make_gpu_environment_baker( std::filesystem::path shader_directory, std::unique_ptr<gpu_runner> runner = {} )`

<a id="ne-cook-mesh_settings-h"></a>

## `ne/cook/mesh_settings.h`

Model conversion settings in meta files and inspecting model source files. Used when ne_cook builds meshes (.nmesh) and by the editor's model tab (conversion settings)

```cpp
optimize = true            merge duplicate vertices; optimize vertex cache, overdraw and vertex fetch
lod_count = 4              number of LOD levels (1–8; 1 builds none)
lod_reduction = 0.5        each level keeps this fraction of triangles (0.05–0.95)
lightmap_uv = none         lightmap UVs: none (do not build), auto (unwrap with xatlas), source (the second UV set of the source file).
                           none if absent. Cannot be built for skinned meshes
lightmap_resolution = 256  resolution at which lightmap UVs are laid out (32–4096)
```

### `ne::cook::lightmap_uv_mode`(enum)

```cpp
enum class lightmap_uv_mode
```

How lightmap UVs are built

- `none` — Do not build
- `automatic` — Unwrap with xatlas (auto in meta files)
- `source` — Use the source file's second UV set as is

### `ne::cook::mesh_settings`(struct)

```cpp
struct mesh_settings
```

Model conversion settings in meta files

- `bool optimize = true` — Optimize vertex order (meshoptimizer)
- `u32 lod_count = 4` — Number of LODs (including the original mesh)
- `float lod_reduction = 0.5f` — Triangle reduction ratio per LOD
- `lightmap_uv_mode lightmap_uv = lightmap_uv_mode::none` — How lightmap UVs are built (none, auto, source)
- `u32 lightmap_resolution = 256` — Lightmap resolution (pixels)

### `ne::cook::model_probe`(struct)

```cpp
struct model_probe
```

What is needed from a model source file (glTF, FBX) to choose conversion settings

- `bool second_uv = false` — Has a second UV set (lightmap_uv = source is possible)
- `bool skinned = false` — Has a skin (lightmap UVs cannot be built)

### Functions, constants, type aliases and macros

- `inline constexpr u32 min_lod_count = 1` — Minimum LOD count
- `inline constexpr u32 max_lod_count = 8` — Maximum LOD count
- `inline constexpr float min_lod_reduction = 0.05f` — Minimum per-LOD ratio
- `inline constexpr float max_lod_reduction = 0.95f` — Maximum per-LOD ratio
- `inline constexpr u32 min_lightmap_resolution = 32` — Minimum lightmap resolution
- `inline constexpr u32 max_lightmap_resolution = 4096` — Maximum lightmap resolution
- `result<mesh_settings> read_mesh_settings( const asset::meta_file& meta )` — Out-of-range numbers are clamped. Unknown lightmap_uv values are errors
- `void write_mesh_settings( asset::meta_file& meta, const mesh_settings& settings, asset::meta_keys keys = asset::meta_keys::as_needed )` — Writes (other keys kept; with as_needed, lightmap keys only when building or already written)
- `std::string_view lightmap_uv_text( lightmap_uv_mode mode ) noexcept` — Name written in meta files (none, auto, source)
- `result<model_probe> probe_model( const std::filesystem::path& source )` — Reads and inspects the source file (reads the whole file, so it is heavy; call on a worker)

<a id="ne-cook-model_folder-h"></a>

## `ne/cook/model_folder.h`

Importing models (.gltf, .glb, .fbx) and model folders (used by the editor's import and ne_cook --import).

```cpp
auto imported = cook::import_model( source_root, "models", "D:/download/plaza.gltf" );
// models/plaza/plaza.gltf (and .bin), models/plaza/Textures/*.png, models/plaza/Materials/*.nmat (all with meta files)
```

import_model():

- Creates <folder>/<name>/ ("<name> (2)" … if it exists) and copies the model and .bin (.bin keeps its location relative to the .gltf; fails if it points outside the folder)
- Images go in Textures/: external images are copied, embedded ones (data:, bufferView) are written out. .gltf image URIs are rewritten to Textures/. .glb and .fbx contents are unchanged (embedded images are written out by the following update_model_folder(); external FBX images are copied)
- Then update_model_folder(). Copied images not used by materials (AO-only images, ...) also become texture assets (default usage). On failure midway, the created folder is removed

update_model_folder(): adds what is missing next to an existing model (also used for re-import). Existing items are not changed.

```cpp
The editor calls it before conversion (asset_cooker; also for manually placed models). Build-time conversion (cook) does not write source files, so it does not call it
(if the meta file has no material.<name>, the default material is used with a warning)
```

- Creates the model's meta file if missing
- Writes Materials/<name>.nmat (values and texture GUIDs) per material and material.<name> = GUID into the model's meta file. Names already written are left as is (no .nmat written either). Names are material names (material_<index> if none; _2 … on collision; = and # become _)
- Images used by materials become texture assets: images inside the source file location stay as is; external and embedded images go in Textures/ (an existing file with the same name is used). If no meta file exists, it is written with the usage of first use (warning if also used for another usage)
- ORM is the single metallic-roughness image (if AO is a separate image, AO is not used; if only AO, no ORM; both warn)
- Missing or unreadable image formats give no texture (warning)
- Material values and textures that could not be represented (glTF sheen together with clearcoat, per-texture UV transforms, separate FBX roughness and metallic images, ...) are added to warnings when that material's .nmat is written ("<model>: material <key>: <reason>"). Not logged (the caller of import reports them)
- On failure midway, what was written so far is removed

### `ne::cook::model_folder_changes`(struct)

```cpp
struct model_folder_changes
```

What changed in a model folder import (files created or rewritten)

- `std::string model` — Model name (relative to the source file folder)
- `std::vector<std::string> files` — Newly placed source files (for import, the model first; .bin, images, .nmat)
- `std::vector<asset::asset_entry> entries` — Newly written meta file entries (path empty: awaiting conversion)
- `std::vector<std::filesystem::path> used` — External files read (the source model, .bin, images)
- `std::vector<std::string> warnings` — Things to report (not logged)

### Functions, constants, type aliases and macros

- `result<model_folder_changes> import_model( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file )` — Imports external file into folder under source_root ("" is the root)
- `result<model_folder_changes> update_model_folder( const std::filesystem::path& source_root, std::string_view model )` — Adds what is missing to the folder of model model (name from the source file location) inside source_root
- `std::vector<std::string> material_keys( std::span<const std::string> names )` — Material names used as material.<name> keys (in file order; material_<index> if none; _2 … on collision; =, # and control characters become _; surrounding spaces trimmed)

<a id="ne-cook-sound_import-h"></a>

## `ne/cook/sound_import.h`

Decoding sound source files (WAV / FLAC / MP3 / OGG Vorbis) and conversion settings in meta files. Used when ne_cook builds .nsound and by the editor's sound tab (waveform, preview, settings)

### `ne::cook::pcm_sound`(struct)

```cpp
struct pcm_sound
```

Decoded sound (16-bit PCM with channels interleaved)

- `u32 sample_rate = 0` — Sample rate (Hz)
- `u32 channels = 0` — Number of channels
- `std::vector<i16> samples` — Samples (interleaved channels)
- `std::optional<u64> loop_start` — Loop position from the source file (OGG LOOPSTART / LOOPLENGTH; frames)
- `std::optional<u64> loop_length` — Loop length from the source file (frames; if present)
- `u64 frame_count() const noexcept` — Number of frames (samples ÷ channels)

### `ne::cook::sound_settings`(struct)

```cpp
struct sound_settings
```

Sound conversion settings in meta files

```cpp
stream = true        stored as Ogg Vorbis and decoded bit by bit at run time (long sounds such as BGM)
quality = 0.4        Vorbis quality (-0.1–1.0)
loop_start = 22050   loop range (frames). Automatic if absent or empty (resolve_loop())
loop_end = 66150
```

- `bool stream = false` — Play by streaming (convert to Ogg Vorbis)
- `float quality = 0.4f` — Ogg Vorbis quality (0–1)
- `std::optional<u64> loop_start` — Loop start (frames)
- `std::optional<u64> loop_end` — Loop end (frames)

### `ne::cook::sound_loop`(struct)

```cpp
struct sound_loop
```

Loop range [start, end) (frames)

- `u64 start = 0` — Loop start (frames)
- `u64 end = 0` — Loop end (frames; exclusive)

### Functions, constants, type aliases and macros

- `result<pcm_sound> decode_sound( std::span<const std::byte> data, std::string_view extension )` — Decodes file contents. extension is lowercase with "." (".wav", ...). Three or more channels are mixed to stereo
- `result<sound_settings> read_sound_settings( const asset::meta_file& meta )` — Reads the sound settings from a meta file (an error for a quality out of range or a value that is not a frame count)
- `void write_sound_settings( asset::meta_file& meta, const sound_settings& settings )` — Writes (other keys kept; automatic values become empty if already written)
- `sound_loop resolve_loop( const pcm_sound& sound, std::optional<u64> loop_start, std::optional<u64> loop_end ) noexcept` — Loop range decided from settings (loop_start / loop_end in the meta file; automatic if absent or loop_end is 0). Automatic uses the source file's LOOPSTART / LOOPLENGTH (not used for end when loop_start is written), or 0 and the end if none. The range is not validated
- `bool is_sound_extension( std::string_view extension ) noexcept` — Convertible sound extensions (lowercase with ".")
