# rhi — GPU (Direct3D 12)

A thin GPU abstraction (Render Hardware Interface). The only implementation is Direct3D 12, and D3D12 types are not exposed.

- **Device**: `rhi::device` creates resources and pipelines, and begins and submits frames (`device.h`). The GPU follows the CPU up to 2 frames behind, and resource destruction waits until those frames finish.
- **Handles**: textures, buffers and pipelines are referred to by handles such as `rhi::texture_handle` (`types.h`). Use `unique_handle` (`unique_handle.h`) when deciding ownership.
- **Recording**: `command_context` records barriers, render passes, draws, dispatches and copies (`command_context.h`). Normally the render graph (`render::render_graph`) inserts barriers and render passes, so only recording inside features is written directly.
- **Swap chain**: one per window, also handling HDR10 output and display information (`swap_chain.h`).
- **Threads**: rhi is used only by the render thread (creation and destruction may happen on any thread).

## Headers

- [`ne/rhi/agility_sdk.h`](#ne-rhi-agility_sdk-h) — Exports that enable the DirectX Agility SDK
- [`ne/rhi/command_context.h`](#ne-rhi-command_context-h) — Command recording
- [`ne/rhi/device.h`](#ne-rhi-device-h) — GPU device (D3D12)
- [`ne/rhi/swap_chain.h`](#ne-rhi-swap_chain-h) — Swap chains and monitor information
- [`ne/rhi/types.h`](#ne-rhi-types-h) — Common rhi types
- [`ne/rhi/unique_handle.h`](#ne-rhi-unique_handle-h) — Owner of rhi handles

<a id="ne-rhi-agility_sdk-h"></a>

## `ne/rhi/agility_sdk.h`

Exports that enable the DirectX Agility SDK.

The D3D12 runtime looks at these two values exported by the executable and loads D3D12Core.dll from the D3D12/ folder next to it. They can be discarded at link time if placed in a static library, so write them once at global scope in an executable source file (main.cpp, etc.).

```cpp
NE_AGILITY_SDK_EXPORTS()
```

CMake's ne_deploy_runtime() places the DLLs in D3D12/.

### Functions, constants, type aliases and macros

- `NE_AGILITY_SDK_EXPORTS()` — The two exports that enable the DirectX Agility SDK (write once in the executable's .cpp)

<a id="ne-rhi-command_context-h"></a>

## `ne/rhi/command_context.h`

Command recording (command_context): barriers, render passes, and draw, dispatch and copy commands.

### `ne::rhi::resource_ref`(class)

```cpp
class resource_ref
```

One resource a command targets: a buffer, a texture, or the current back buffer of a swap chain (or empty)

- `resource_ref() noexcept = default` — Makes an empty reference (points to nothing)
- `resource_ref( buffer_handle handle ) noexcept` — Refers to a buffer
- `resource_ref( texture_handle handle ) noexcept` — Refers to a texture
- `static resource_ref back_buffer( swap_chain& target ) noexcept` — Refers to the current back buffer of a swap chain
- `buffer_handle buffer() const noexcept` — Empty if it is not that kind (invalid handle / nullptr)
- `texture_handle texture() const noexcept` — The referenced texture (invalid if not a texture)
- `swap_chain* back_buffer_of() const noexcept` — Swap chain of the back buffer (nullptr if not a back buffer)
- `explicit operator bool() const noexcept` — false if empty or an invalid handle
- `template <class Fn> decltype( auto ) visit( Fn&& fn ) const` — Calls fn per kind (fn( buffer_handle ) / fn( texture_handle ) / fn( swap_chain* ) / fn( std::monostate ))

### `ne::rhi::color_attachment`(struct)

```cpp
struct color_attachment
```

Color target of a render pass. target is a texture or resource_ref::back_buffer()

- `resource_ref target` — Target to draw to
- `load_op load = load_op::clear` — How to treat the contents at the start (clear, load, discard)
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — Clear color
- `bool raw_view = false` — If true, writes through a view without sRGB conversion even for sRGB formats (the stored format as is). Back buffers only (UI that blends sRGB values as is, etc.). Use rhi::without_srgb() for the pipeline format

### `ne::rhi::depth_attachment`(struct)

```cpp
struct depth_attachment
```

Depth target of a render pass

- `texture_handle texture` — Depth texture (if invalid, depth is not used)
- `load_op load = load_op::clear` — How to treat the contents at the start
- `float clear_depth = 0.0f` — Depth clear value (reversed-Z, so 0, meaning far, is usual)
- `bool read_only = false` — Read only (used in the depth_read state)
- `u32 array_slice = 0` — Which slice of a texture array to draw to (clearing also affects only that slice)

### `ne::rhi::viewport`(struct)

```cpp
struct viewport
```

Area to draw to (pixels; origin top-left)

- `u32 x = 0` — x of the top left of the drawing area (pixels)
- `u32 y = 0` — y of the top left of the drawing area (pixels)
- `u32 width = 0` — Width of the drawing area (pixels)
- `u32 height = 0` — Height of the drawing area (pixels)

### `ne::rhi::render_pass_desc`(struct)

```cpp
struct render_pass_desc
```

Put the targets in render_target / depth_write (depth_read if read_only) state beforehand

- `std::span<const color_attachment> colors` — Color targets (up to max_color_attachments, in order from SV_Target0)
- `depth_attachment depth` — Depth target

### `ne::rhi::unordered_access_view`(struct)

```cpp
struct unordered_access_view
```

One entry of the UAV table: a buffer, or one mip of a texture. Empty means a null descriptor

- `static unordered_access_view of( buffer_handle buffer ) noexcept` — UAV of a buffer
- `static unordered_access_view of( texture_handle texture, u32 level = 0 ) noexcept` — UAV of mip level of a texture
- `resource_ref resource` — Resource to make a UAV of (buffer or texture)
- `u32 mip = 0` — For a texture, the mip index to make a UAV of

### `ne::rhi::resource_barrier`(struct)

```cpp
struct resource_barrier
```

One barrier. Create with transition() / uav() / aliasing()

#### `type`(enum)

```cpp
enum class type : u8
```

Barrier kind

- `transition` — Changes the state from before to after
- `uav` — Keeps writes to the same UAV in order
- `aliasing` — Switches use from another resource placed in the same memory to this resource

- `static resource_barrier transition( resource_ref target, resource_state from, resource_state to ) noexcept` — Barrier that changes the state from from to to
- `static resource_barrier uav( resource_ref target ) noexcept` — Barrier that waits for UAV writes to finish
- `static resource_barrier aliasing( resource_ref target ) noexcept` — Barrier that switches between resources overlapping in the same memory
- `resource_ref resource` — Target resource
- `type kind = type::transition` — Kind
- `resource_state before = resource_state::common` — For transition, the state before the change
- `resource_state after = resource_state::common` — State after the change

### `ne::rhi::command_context`(class)

```cpp
class command_context final : non_copyable
```

Command recording (graphics queue). Obtained from device::begin_frame().

Root arguments (constants, CBVs, UAV tables) are set on the side (graphics / compute) of the pipeline last set with set_pipeline(). Set the pipeline first.

Root signature shared by all shaders:

```cpp
b0 space0 : root constants (up to max_root_constants 32-bit values)
b1 space0 : root CBV
b2 space0 : root CBV (per-view common constants; set_view_constants())
t0 space1 : unbounded SRV table (bindless, ByteAddressBuffer)
t0 space2 : unbounded SRV table (bindless, Texture2D)
t0 space3 : unbounded SRV table (bindless, Texture2DArray)
t0 space4 : unbounded SRV table (bindless, TextureCube)
u0 space0 : UAV table (uav_table_size entries)
s0..s3    : static samplers (linear wrap, linear clamp, point wrap, point clamp)
s4        : comparison sampler (linear, clamp, GREATER_EQUAL; for reversed-Z shadow maps)
s5        : anisotropic 16, wrap (for material textures)
```

- `static constexpr u32 max_root_constants = 16` — Maximum number of root constants (in 32-bit units)
- `static constexpr u32 uav_table_size = 16` — Size of the UAV table
- `static constexpr u32 max_color_attachments = 8` — Maximum number of color targets

#### `impl`(struct)

```cpp
struct impl
```

Implementation (only inside engine/src/rhi)

- `void begin_render_pass( const render_pass_desc& desc )` — Begins a render pass (sets targets, handles load_op, sets viewport and scissor to the whole target). Inserts no barriers (the render graph does)
- `void end_render_pass()` — Ends the render pass
- `void set_viewport( const viewport& area )` — Changes the drawing area (viewport and scissor) inside a render pass. The next begin_render_pass() resets it to the whole target
- `void set_pipeline( pipeline_handle pipeline )` — Sets the pipeline (graphics or compute; set root arguments after this)
- `void set_constants( std::span<const u32> values, u32 offset = 0 )` — Sets root constants
- `template <class T> void set_constants( const T& value, u32 offset = 0 )` — Sets a struct as root constants
- `void set_constant_buffer( std::span<const std::byte> data )` — Sets the b1 root CBV to constants copied into this frame's area (aligned to 256 bytes)
- `template <class T> void set_constant_buffer( const T& value )` — Copies a struct into this frame's temporary area and sets it as a constant buffer
- `void set_view_constants( frame_constants constants )` — Sets the b2 root CBV to the per-view common constants (shader::view_constants copied with device::upload_constants()). Set on both the graphics and compute sides (only compute for compute-queue lists), kept across set_pipeline(), and set again on lists reopened by device::submit(). Valid until the next set_view_constants() or the end of the frame
- `void set_index_buffer( buffer_handle buffer )` — Sets the index buffer (32-bit indices)
- `void set_unordered_access( std::span<const buffer_handle> buffers )` — Lays out unordered_access buffers (RWByteAddressBuffer) and textures (RWTexture2D) in the UAV table from u0. Remaining slots are filled with null descriptors (copied into this frame's ring area)
- `void set_unordered_access( std::span<const unordered_access_view> views )` — Sets the UAV table
- `void barriers( std::span<const resource_barrier> list )` — Issues state transitions together (used by the render graph)
- `void barrier( buffer_handle buffer, resource_state before, resource_state after )` — Places a barrier that changes the state of one buffer
- `void uav_barrier( buffer_handle buffer )` — Places a barrier that keeps writes to the same UAV buffer in order
- `void uav_barrier( acceleration_structure_handle structure )` — Orders building an acceleration structure before reading it (tracing, adding to a TLAS)
- `void build_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 )` — Builds an acceleration structure (outside render passes; graphics or compute queue). dst is at least the size queried from desc / instance count; scratch is a buffer in unordered_access state (size bytes from scratch_offset, aligned to acceleration_structure_alignment). BLAS vertices and indices and the TLAS instance array (raytracing_instance) are in shader_resource state
- `void update_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 )` — Refits a built BLAS in place to new vertices with the same number of triangle groups, vertices and indices. dst was built with allow_update, desc.flags must match, and scratch is update_scratch sized
- `void build_tlas( acceleration_structure_handle dst, buffer_handle instances, u64 instance_offset, u32 instance_count, buffer_handle scratch, u64 scratch_offset = 0, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace )` — Builds a TLAS
- `void discard( texture_handle texture )` — Discards the contents of a texture that can be a render target to make it usable (D3D12 requires render-target-capable textures to be initialized by clear or discard before use). Call in render_target or depth_write state. Used by the render graph
- `void resolve( texture_handle dst, texture_handle src )` — Averages the samples of MSAA texture src and writes to single-sample dst (ResolveSubresource). Same format and size. Call with src in resolve_source and dst in resolve_dest state
- `void update_buffer( buffer_handle dst, u64 dst_offset, std::span<const std::byte> data )` — Updates part of a GPU-only buffer through this frame's temporary area. Put dst in copy_dest before calling
- `void copy_buffer( buffer_handle dst, u64 dst_offset, buffer_handle src, u64 src_offset, u64 size )` — Copies part of a buffer. dst is a GPU-only buffer in copy_dest state. src is an upload-heap buffer (no state) or a GPU-only buffer in copy_source state
- `void draw( u32 vertex_count, u32 instance_count = 1, u32 first_vertex = 0, u32 first_instance = 0 )` — Draws
- `void draw_indexed( u32 index_count, u32 instance_count = 1, u32 first_index = 0, u32 first_instance = 0 )` — base_vertex is not used (it is unclear whether it is included in SV_VertexID, so it is baked into the indices)
- `void dispatch( u32 x, u32 y = 1, u32 z = 1 )` — Runs a compute shader
- `void execute_indirect( command_signature_handle signature, u32 max_count, buffer_handle arguments, u64 arguments_offset = 0, buffer_handle count_buffer = {}, u64 count_offset = 0 )` — Executes up to max_count commands from the argument buffer (indirect_argument state). With count_buffer, the actual count is read from there (u32)
- `gpu_timer begin_timer()` — GPU timing. The GPU time between begin_timer() and end_timer() can be read with device::timer_results() frames_in_flight frames later. Call on the same command list (same queue), outside render passes. Returns an invalid timer when timing is not possible (unsupported GPU, or this frame's timers are used up); end_timer() ignores invalid timers
- `void end_timer( gpu_timer timer )` — Stops a GPU timer
- `explicit command_context( impl& context_impl )` — Created from the implementation (internal)
- `impl& internal() noexcept` — Implementation (only inside engine/src/rhi)

<a id="ne-rhi-device-h"></a>

## `ne/rhi/device.h`

GPU device (rhi::device; D3D12): creating resources and pipelines, starting and submitting frames.

### `ne::rhi::device_desc`(struct)

```cpp
struct device_desc
```

Settings for creating the device (debug layer, adapter selection)

- `bool debug_layer = is_debug_build` — Use the D3D12 debug layer
- `bool gpu_based_validation = false` — GPU-based validation (expensive; off by default)
- `bool dred = is_debug_build` — Use the mechanism for investigating device removal (DRED)

### `ne::rhi::device`(class)

```cpp
class device final : non_copyable
```

GPU device. Create only one per process and share it across all windows (swap chains).

Frame flow:

```cpp
command_context& ctx = device.begin_frame();
...   // the render graph (render::renderer) records into ctx; swap chain back buffers are graph resources too
device.end_frame();   // submits and presents the swap chains that were drawn
```

Frames that need no drawing do not have to call begin_frame().

Threads: the frame (begin_frame() to end_frame()) and command_context are used from one thread (the render thread). Creating and destroying resources and querying handles (bindless_index, etc.) may be done from any thread. An internal lock serializes them and the render thread holds it for the whole frame, so calls from other threads wait until the frame being drawn finishes (use this for occasional calls such as recreating on resize). frame_number(), timer_results() and gpu_frame_time_ms() take no lock, so call them from the render thread

#### `impl`(struct)

```cpp
struct impl
```

Implementation (only inside engine/src/rhi)

- `static result<std::unique_ptr<device>> create( const device_desc& desc = {} )` — Creates the device
- `const device_caps& caps() const noexcept` — GPU capabilities
- `result<std::unique_ptr<swap_chain>> create_swap_chain( const swap_chain_desc& desc )` — Creates a swap chain for a window
- `result<pipeline_handle> create_graphics_pipeline( const graphics_pipeline_desc& desc )` — Creates a graphics pipeline
- `result<pipeline_handle> create_compute_pipeline( const compute_pipeline_desc& desc )` — Creates a compute pipeline
- `void destroy( pipeline_handle pipeline )` — Destroys a pipeline (released after the GPU is done with it)
- `result<command_signature_handle> create_command_signature( const command_signature_desc& desc )` — Layout of ExecuteIndirect arguments. When it includes constants, it is tied to the common root signature
- `void destroy( command_signature_handle signature )` — Destroys a command signature (after the GPU has finished using it)
- `result<buffer_handle> create_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data = {} )` — Buffer. With initial_data, it is uploaded on the copy queue (the graphics queue waits on the GPU for the upload to finish)
- `void destroy( buffer_handle buffer )` — Destroys a buffer (after the GPU has finished using it)
- `u32 bindless_index( buffer_handle buffer ) const noexcept` — Bindless index of a shader_resource buffer (index into g_buffers[] in shaders)
- `u32 bindless_index( texture_handle texture ) const noexcept` — Texture2D g_textures[] : register( t0, space2 )
- `texture_desc texture_description( texture_handle texture ) const noexcept` — How the texture was created
- `static resource_state texture_initial_state( const texture_desc& desc ) noexcept` — State of a texture created from desc immediately after creation
- `bool supports_sample_count( format f, u32 count ) const noexcept` — Whether MSAA with count samples (2 / 4 / 8) is supported for render-target format f (1 is always true)
- `indirect_index_buffer_view index_buffer_view( buffer_handle buffer ) const noexcept` — Value for switching to the index buffer with ExecuteIndirect (32-bit indices)
- `std::byte* mapped_data( buffer_handle buffer ) const noexcept` — Write destination of a memory_type::upload buffer, or read source of a memory_type::readback buffer
- `result<texture_handle> create_texture( const texture_desc& desc, std::span<const texture_subresource_data> initial_data = {} )` — Texture. initial_data: initial data per mip (uploaded on the copy queue; required for block-compressed formats). After upload the texture is COMMON and is implicitly promoted to SRV when read by shaders
- `void destroy( texture_handle texture )` — Destroys a texture (after the GPU has finished using it)
- `memory_requirements texture_memory_requirements( const texture_desc& desc ) const` — GPU memory for aliasing. Place resources in it with texture_desc::memory / buffer_desc::placement. Destroy the resources placed in it first
- `memory_requirements buffer_memory_requirements( const buffer_desc& desc ) const` — Memory size and alignment needed to place a buffer
- `result<memory_handle> create_memory( u64 size, memory_category category, std::string_view debug_name = {} )` — Creates GPU memory (a heap) for placing overlapping resources
- `void destroy( memory_handle memory )` — Destroys memory (after the GPU has finished using it)
- `acceleration_structure_sizes blas_sizes( const blas_desc& desc ) const` — Ray tracing acceleration structures (only when caps().inline_raytracing(); otherwise an error / 0). See the notes in types.h
- `acceleration_structure_sizes tlas_sizes( u32 instance_count, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace ) const` — Size needed for a TLAS
- `result<acceleration_structure_handle> create_acceleration_structure( const acceleration_structure_desc& desc )` — Creates an acceleration structure
- `void destroy( acceleration_structure_handle structure )` — Destroys an acceleration structure (released after the GPU is done with it)
- `u64 acceleration_structure_address( acceleration_structure_handle structure ) const noexcept` — raytracing_instance::blas_address
- `u32 bindless_index( acceleration_structure_handle structure ) const noexcept` — Bindless index of a TLAS (index into g_acceleration_structures[] in shaders; invalid for BLASes)
- `command_context& begin_frame()` — Begins a frame and returns a command_context that records graphics-queue commands
- `void end_frame()` — Submits the rest and presents. Also waits for compute-queue work if any
- `command_context& compute_context()`

  Async compute (used between begin_frame() and end_frame())

  - compute_context(): this frame's compute-queue command list (opened on first use; no drawing or render passes)
  - submit(): submits the recorded commands, signals, and returns the value. The list is reopened so recording can continue. Not callable inside a render pass. Buffer states return to common when the submission completes (D3D12 implicit state decay)
  - queue_wait(): makes the waiter queue wait on the GPU until signaler reaches the value before commands submitted later

- `u64 submit( queue_type queue )` — Submits the recorded commands and returns the fence value
- `void queue_wait( queue_type waiter, queue_type signaler, u64 value )` — Makes the waiter queue wait on the GPU until signaler reaches value
- `frame_constants upload_constants( std::span<const std::byte> data )` — Copies constants into this frame's temporary area (between begin_frame() and end_frame(); from the render thread). The returned value can be set on command_contexts of either queue during this frame. Empty on failure
- `template <class T> frame_constants upload_constants( const T& value )` — Copies a struct into this frame's temporary area
- `u64 frame_number() const noexcept` — Number of frames submitted
- `gpu_timer_results timer_results() const noexcept` — GPU timing results, from frames_in_flight frames ago (the latest frame whose GPU completion has been waited for); updated by begin_frame()
- `double gpu_frame_time_ms() const noexcept` — GPU frame time (from the first to the last command on the graphics queue, including waits for the compute queue). Same frame as timer_results(). 0 if not yet available
- `driver_optimization_state set_driver_optimization( driver_optimization mode )` — Whether the driver keeps running its background shader optimizations (always) or decides for itself (automatic). Returns the current progress (unsupported / working / finished). The same shader takes a different time before and after optimization, so when measuring, call this every frame with always and measure once it is finished (it may never finish, so limit the wait). Go back to automatic afterwards. Callable from any thread
- `void wait_idle()` — Waits for all queues to finish
- `bool lost() const noexcept` — The GPU can no longer be used (device loss: TDR, driver update, GPU removal, or failures of per-frame command list, queue or Present calls). Callable from any thread. Does not recover (no recreation). Calls after the loss do nothing or fail, and the CPU does not wait for the GPU. app::run() ends on this
- `void* native_device() const noexcept` — The D3D12 device (ID3D12Device*), for passing to external libraries that compute on the same device. Callable from any thread. Does not add a reference; call AddRef() to keep it. wait_idle() does not wait for queues created externally, so finish external work before destroying the rhi::device. Do not change the debug layer settings (EnableDebugLayer() etc.); doing so loses the device
- `impl& internal() noexcept` — Implementation (only inside engine/src/rhi)

<a id="ne-rhi-swap_chain-h"></a>

## `ne/rhi/swap_chain.h`

Swap chain for one window (rhi::swap_chain) and information about the monitor the window is on.

### `ne::rhi::swap_chain_desc`(struct)

```cpp
struct swap_chain_desc
```

Settings for creating a swap chain

- `void* window = nullptr` — HWND(ne::platform::window::native_handle())
- `u32 width = 0` — Width of the back buffer (pixels)
- `u32 height = 0` — Height of the back buffer (pixels)
- `format view_format = format::r8g8b8a8_unorm_srgb` — Format of the back buffer view (RTV) (may be sRGB)
- `u32 buffer_count = 3` — Number of back buffers
- `bool vsync = true` — Wait for vertical sync
- `bool hdr = false` — Output HDR10 (R10G10B10A2, PQ, Rec.2020) when the monitor's HDR is enabled
- `std::string_view debug_name` — Debug name

### `ne::rhi::display_info`(struct)

```cpp
struct display_info
```

The monitor the window is currently on (swap_chain::display())

- `bool hdr = false` — HDR is enabled in Windows settings (output color space is PQ / Rec.2020)
- `float min_luminance = 0.0f` — Minimum luminance of the monitor (nits; 0 if unknown)
- `float max_luminance = 0.0f` — Peak luminance of the monitor (nits; the brightness reachable in a small area of the screen; 0 if unknown)
- `float max_full_frame_luminance = 0.0f` — Maximum luminance of the monitor (nits; the brightness reachable over the whole screen; 0 if unknown)
- `float sdr_white = 0.0f` — Windows "SDR content brightness" (SDR white in nits; 0 if unknown)

### `ne::rhi::swap_chain`(class)

```cpp
class swap_chain final : non_copyable
```

Swap chain for one window. There is one device, and each window has one of these. Destroy before the device.

#### `impl`(struct)

```cpp
struct impl
```

Implementation (only inside engine/src/rhi)

- `u32 width() const noexcept` — Width of the back buffer (pixels)
- `u32 height() const noexcept` — Height of the back buffer (pixels)
- `format view_format() const noexcept` — Format of the back buffer views
- `u32 bindless_index() const noexcept` — Bindless index of the current back buffer (no sRGB conversion: reads the values as written). Keep it in the shader_resource state while reading
- `result<void> resize( u32 pixel_width, u32 pixel_height )` — Resizes. Waits only for the last frame that used this swap chain
- `void set_vsync( bool enabled ) noexcept` — Changes whether to wait for vertical sync (from the next Present; callable from any thread)
- `bool vsync() const noexcept` — Wait for vertical sync
- `void set_hdr( bool enabled ) noexcept` — Whether to output HDR10 (only when the monitor's HDR is enabled). Takes effect from the next update_display()
- `bool hdr_requested() const noexcept` — HDR10 output has been requested
- `bool hdr() const noexcept` — Currently outputting HDR10 (view_format() is r10g10b10a2_unorm)
- `result<bool> update_display()` — Call every frame outside the frame (in the same place as resize()). Rechecks when the window moves to another monitor or monitor settings change, and switches between HDR10 and SDR (recreating back buffers). true if the format changed
- `const display_info& display() const noexcept` — Information about the monitor the window is on
- `impl& internal() noexcept` — Implementation (only inside engine/src/rhi)
- `explicit swap_chain( std::unique_ptr<impl> swap_chain_impl )` — Creates from an implementation (used by device::create_swap_chain())

<a id="ne-rhi-types-h"></a>

## `ne/rhi/types.h`

Common rhi types: handles, resource and pipeline definitions, states and formats.

### `ne::rhi::queue_type`(enum)

```cpp
enum class queue_type : u8
```

Command queue kind

- `graphics` — Graphics
- `compute` — Compute
- `copy` — Copy

### `ne::rhi::driver_optimization`(enum)

```cpp
enum class driver_optimization : u8
```

The driver re-optimizing shaders while the program runs (device::set_driver_optimization())

- `automatic` — Left to the driver (default; it turns on and off with CPU load and so on)
- `always` — Always keeps running (for measuring GPU time; uses more CPU)

### `ne::rhi::driver_optimization_state`(enum)

```cpp
enum class driver_optimization_state : u8
```

Progress of the driver's shader optimization

- `unsupported` — Cannot be controlled
- `working` — In progress (the driver wants to observe more frames, or is compiling in the background)
- `finished` — Finished

### `ne::rhi::format`(enum)

```cpp
enum class format : u16
```

Texture format

- `unknown` — Unknown
- `r8g8b8a8_unorm` — RGBA 8bit
- `r8g8b8a8_unorm_srgb` — RGBA 8bit(sRGB)
- `b8g8r8a8_unorm` — BGRA 8bit
- `b8g8r8a8_unorm_srgb` — BGRA 8bit(sRGB)
- `r10g10b10a2_unorm` — RGB 10bit + A 2bit
- `r16g16b16a16_float` — RGBA 16-bit float
- `r11g11b10_float` — RG 11-bit + B 10-bit float
- `r8_unorm` — R 8bit
- `r16_float` — R 16-bit float
- `r16g16_float` — RG 16-bit float
- `r32_float` — R 32-bit float
- `d32_float` — Depth 32-bit float
- `bc5_unorm` — Block compression (16 bytes per 4×4 pixels). Read-only in shaders (created with initial data)
- `bc7_unorm` — BC7
- `bc7_unorm_srgb` — BC7(sRGB)
- `bc6h_ufloat` — BC6H (HDR, unsigned half-float range; used for environment maps)

### `ne::rhi::cull_mode`(enum)

```cpp
enum class cull_mode : u8
```

Faces not drawn

- `none` — No culling
- `front` — Cull front faces
- `back` — Cull back faces

### `ne::rhi::primitive_topology`(enum)

```cpp
enum class primitive_topology : u8
```

Primitive topology

- `triangle_list` — Triangle list
- `triangle_strip` — Triangle strip
- `line_list` — Line list
- `point_list` — Point list

### `ne::rhi::frame_constants`(struct)

```cpp
struct frame_constants
```

Constants copied into this frame's temporary area with device::upload_constants(). During this frame, they can be set on lists of either queue with command_context::set_view_constants() (copy once, set on both graphics and compute)

- `u64 address = 0` — GPU address of the constants (0 if none)
- `u32 size = 0` — Size of the constants (bytes)
- `explicit operator bool() const noexcept` — Valid (the constants could be placed)

### `ne::rhi::gpu_timer`(struct)

```cpp
struct gpu_timer
```

One GPU timer (returned by begin_timer())

- `static constexpr u32 invalid = 0xFFFFFFFFu` — Invalid value
- `u32 index = invalid` — Index into the milliseconds of device::timer_results()
- `explicit operator bool() const noexcept` — Valid (the timer could be started)

### `ne::rhi::gpu_timer_results`(struct)

```cpp
struct gpu_timer_results
```

Timer results of one frame

- `u64 frame_number = 0` — Measured frame number (device::frame_number())
- `std::span<const float> milliseconds` — Time per gpu_timer::index. Empty if there are no results
- `std::span<const float> begin_ms` — Start time per gpu_timer::index (milliseconds; the first timer of the frame starts at 0). The graphics and compute queue clocks are aligned to the CPU clock with GetClockCalibration, so they can be compared across queues (same count as milliseconds)

### `ne::rhi::memory_category`(enum)

```cpp
enum class memory_category : u8
```

GPU memory category. With D3D12 Resource Heap Tier 1, one heap can hold only one of these

- `buffers` — Buffers
- `textures` — Texture (excluding render targets and depth)
- `render_targets` — Render target and depth textures

### `ne::rhi::memory_requirements`(struct)

```cpp
struct memory_requirements
```

Memory needed to place a resource

- `u64 size = 0` — Size (bytes)
- `u64 alignment = 0` — Alignment (bytes)
- `memory_category category = memory_category::buffers` — Category

### `ne::rhi::enable_flags`(class template)

```cpp
template <class E> struct enable_flags : std::false_type
```

Enum usable with bit operations

### `ne::rhi::buffer_usage`(enum)

```cpp
enum class buffer_usage : u32
```

Buffer usage (flags)

- `none` — None
- `shader_resource` — Read in shaders as ByteAddressBuffer (bindless)
- `unordered_access` — Written in shaders as RWByteAddressBuffer (set at u0.. with set_unordered_access)
- `index` — Index buffer (32-bit indices)
- `indirect_argument` — Argument buffer for ExecuteIndirect

### `ne::rhi::enable_flags`(struct)

```cpp
template <> struct enable_flags<buffer_usage> : std::true_type
```

Makes buffer_usage a flag type

### `ne::rhi::memory_type`(enum)

```cpp
enum class memory_type : u8
```

Memory a buffer lives in (GPU, upload, readback)

- `gpu` — Memory used only by the GPU (initial data is sent on the copy queue)
- `upload` — Memory the CPU can write (always mapped)
- `readback` — Read back from the GPU to the CPU (persistently mapped; used only as a copy_buffer destination and stays in copy_dest; usage is none; read mapped_data() after the GPU finishes the frame that wrote it)

### `ne::rhi::buffer_desc`(struct)

```cpp
struct buffer_desc
```

How to create a buffer

- `u64 size = 0` — Size in bytes (a multiple of 4 for shader_resource)
- `buffer_usage usage = buffer_usage::shader_resource` — Usage
- `memory_type memory = memory_type::gpu` — Memory to place it in
- `std::string_view debug_name` — Debug name
- `memory_handle placement` — If valid, placed at placement_offset in this memory (memory_type::gpu only; for aliasing)
- `u64 placement_offset = 0` — Offset inside memory from create_memory() (when overlapping)

### `ne::rhi::resource_state`(enum)

```cpp
enum class resource_state : u32
```

Resource states (D3D12 legacy resource states). Read states can be combined with |. GPU-only buffers are back in common at the start of each frame (D3D12 implicit state decay). Texture states persist across frames.

- `common` — The common state (also used when presenting the back buffer)
- `copy_dest` — Copy destination
- `copy_source` — Copy source
- `shader_resource` — Read from shaders (all shader stages)
- `index_buffer` — Index buffer
- `unordered_access` — UAV
- `indirect_argument` — Indirect draw arguments
- `render_target` — Render target
- `depth_write` — Depth write
- `depth_read` — Depth read
- `compute_shader_resource` — Read only from compute shaders (the read state usable on the compute queue)
- `resolve_source` — Read an MSAA texture with resolve()
- `resolve_dest` — Destination of resolve()
- `present` — Present

### `ne::rhi::enable_flags`(struct)

```cpp
template <> struct enable_flags<resource_state> : std::true_type
```

Makes resource_state a flag type

### `ne::rhi::load_op`(enum)

```cpp
enum class load_op : u8
```

What to do with the target contents at the start of a render pass

- `load` — Keep the previous contents
- `clear` — Clear to the given value
- `discard` — Previous contents are not needed (when overwriting everything)

### `ne::rhi::texture_usage`(enum)

```cpp
enum class texture_usage : u32
```

Texture usage (flags)

- `none` — None
- `shader_resource` — Read in shaders
- `render_target` — Render target
- `depth_stencil` — Depth stencil
- `unordered_access` — Written from shaders as RWTexture2D (sRGB formats are not allowed)

### `ne::rhi::enable_flags`(struct)

```cpp
template <> struct enable_flags<texture_usage> : std::true_type
```

Makes texture_usage a flag type

### `ne::rhi::texture_dimension`(enum)

```cpp
enum class texture_dimension : u8
```

Texture dimension (2D, cube map, array)

- `texture_2d` — Texture2D (Texture2DArray if array_size is 2 or more)
- `cube` — Cube map (array_size = 6; faces in the order +X, -X, +Y, -Y, +Z, -Z; read through TextureCube g_cube_textures[])

### `ne::rhi::texture_desc`(struct)

```cpp
struct texture_desc
```

How the texture was created

- `u32 width = 1` — Width (pixels)
- `u32 height = 1` — Height (pixels)
- `format texture_format = format::unknown` — Format
- `texture_usage usage = texture_usage::shader_resource` — Usage
- `std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f }` — Clear color (optimized value for render targets)
- `float clear_depth = 0.0f` — Depth clear value (reversed-Z, so 0, meaning far, is usual)
- `texture_dimension dimension = texture_dimension::texture_2d` — Dimension
- `u32 array_size = 1` — 2 or more makes a texture array (depth and cube maps only; read through Texture2DArray g_texture_arrays[])
- `u32 mip_levels = 1` — 2 or more adds mips (not for depth or render targets; with UAV, one UAV per mip)
- `u32 sample_count = 1` — Samples per pixel (MSAA: 1 / 2 / 4 / 8). 2 or more is a render target (render_target or depth_stencil) with 1 mip, array size 1, no UAV and no initial data. With shader_resource, shaders can read per sample (Texture2DMS g_ms_textures[]; index from bindless_index()). If an average is enough, resolve() into a single-sample texture. Check supported counts with device::supports_sample_count()
- `std::string_view debug_name` — Debug name
- `memory_handle memory` — If valid, placed at memory_offset in this memory (placed resource; does not own the memory; for aliasing). When placed where other resources overlap, insert an aliasing barrier at first use, and initialize render targets and depth by clear or discard before use
- `u64 memory_offset = 0` — Offset inside memory from create_memory() (when overlapping)

### `ne::rhi::texture_subresource_data`(struct)

```cpp
struct texture_subresource_data
```

Initial data (create_texture). All mips per slice (face for cube maps) in order (D3D12 subresource order). For each mip, rows (block rows for block compression) packed at row_pitch bytes each

- `std::span<const std::byte> data` — Contents
- `u32 row_pitch = 0` — Bytes per row
- `u32 rows = 0` — Number of rows

### `ne::rhi::blend_mode`(enum)

```cpp
enum class blend_mode : u8
```

Color blending (shared by all render targets)

- `none` — Overwrite without blending
- `premultiplied_alpha` — dst = src + dst × (1 - src.a). src is a premultiplied color (alpha uses the same formula)
- `additive` — Add (dst = src + dst)
- `max` — dst = max( src, dst ) (per component, including alpha)

### `ne::rhi::compare_op`(enum)

```cpp
enum class compare_op : u8
```

Depth test comparison (reversed-Z)

- `greater_equal` — Passes if nearer (greater depth)
- `always` — Always passes (full-screen draws that overwrite depth, etc.)
- `equal` — Passes if the depth is equal (redrawing the same positions after a depth prepass)

### `ne::rhi::graphics_pipeline_desc`(struct)

```cpp
struct graphics_pipeline_desc
```

How to create a graphics pipeline

- `std::span<const std::byte> vertex_shader` — Vertex shader (DXIL)
- `std::span<const std::byte> pixel_shader` — Pixel shader (DXIL)
- `std::array<format, 8> render_target_formats = {}` — Render target formats. Fill from the start and leave unused entries as format::unknown
- `format depth_format = format::unknown` — Depth format (unknown means no depth)
- `primitive_topology topology = primitive_topology::triangle_list` — Primitive topology
- `cull_mode cull = cull_mode::back` — Faces not drawn (the front face is counter-clockwise, as in glTF)
- `blend_mode blend = blend_mode::none` — Blend mode
- `bool depth_test = false` — Performs depth testing (comparison is depth_compare; reversed-Z)
- `compare_op depth_compare = compare_op::greater_equal` — Depth comparison
- `bool depth_write = false` — Write depth
- `bool depth_clip = true` — false disables near/far clipping and clamps depth into [0, 1] (for shadow maps)
- `i32 depth_bias = 0` — Rasterizer depth bias (negative pushes farther because of reversed-Z)
- `float slope_scaled_depth_bias = 0.0f` — Slope-scaled depth bias
- `float depth_bias_clamp = 0.0f` — Depth bias clamp
- `u32 sample_count = 1` — Sample count of the target (MSAA; must match the target texture's sample_count)
- `std::string_view debug_name` — Debug name

### `ne::rhi::compute_pipeline_desc`(struct)

```cpp
struct compute_pipeline_desc
```

How to create a compute pipeline

- `std::span<const std::byte> compute_shader` — Compute shader (DXIL)
- `std::string_view debug_name` — Debug name

### `ne::rhi::indirect_argument_type`(enum)

```cpp
enum class indirect_argument_type : u8
```

ExecuteIndirect argument kind. One command in the argument buffer packs the arguments in the order of arguments

- `draw` — Draw (indirect_draw; 16 bytes)
- `draw_indexed` — indirect_draw_indexed (20 bytes)
- `dispatch` — Dispatch (indirect_dispatch; 12 bytes)
- `index_buffer` — indirect_index_buffer_view (16 bytes)
- `constants` — Part of the b0 root constants (4 × constant_count bytes)

### `ne::rhi::indirect_argument`(struct)

```cpp
struct indirect_argument
```

One indirect execution argument

- `indirect_argument_type type = indirect_argument_type::draw` — Argument kind
- `u32 constant_offset = 0` — For constants: the index in b0 from which to overwrite values
- `u32 constant_count = 0` — For constants: number of 32-bit values to overwrite

### `ne::rhi::command_signature_desc`(struct)

```cpp
struct command_signature_desc
```

How to create a command signature

- `std::span<const indirect_argument> arguments` — Argument order
- `u32 stride = 0` — Size of one command in bytes (0 means the packed size of the arguments)
- `std::string_view debug_name` — Debug name

### `ne::rhi::indirect_draw`(struct)

```cpp
struct indirect_draw
```

Data written to argument buffers (same layout as the D3D12 structs; shaders write the same layout)

- `u32 vertex_count = 0` — Number of vertices
- `u32 instance_count = 0` — Number of instances
- `u32 first_vertex = 0` — First vertex
- `u32 first_instance = 0` — First instance

### `ne::rhi::indirect_draw_indexed`(struct)

```cpp
struct indirect_draw_indexed
```

Arguments of an indexed draw

- `u32 index_count = 0` — Number of indices
- `u32 instance_count = 0` — Number of instances
- `u32 first_index = 0` — First index
- `i32 base_vertex = 0` — Value added to vertex indices
- `u32 first_instance = 0` — First instance

### `ne::rhi::indirect_dispatch`(struct)

```cpp
struct indirect_dispatch
```

Dispatch arguments

- `u32 x = 0` — Number of groups in x
- `u32 y = 0` — Number of groups in y
- `u32 z = 0` — Number of groups in z

### `ne::rhi::indirect_index_buffer_view`(struct)

```cpp
struct indirect_index_buffer_view
```

16 bytes for switching index buffers with ExecuteIndirect (filled by device::index_buffer_view()). The content is API specific (D3D12_INDEX_BUFFER_VIEW on D3D12), so callers copy it to the GPU buffer without reading it

- `std::array<u32, 4> bits = {}` — Content of a D3D12_INDEX_BUFFER_VIEW

### `ne::rhi::device_caps`(struct)

```cpp
struct device_caps
```

GPU capabilities checked at startup

- `std::string adapter_name` — GPU name
- `u64 dedicated_video_memory = 0` — Dedicated video memory (bytes)
- `u32 feature_level = 0` — Direct3D feature level (e.g. 0xc100 = 12_1)
- `u32 shader_model = 0` — Supported shader model (e.g. 0x66 = 6.6)
- `u32 resource_binding_tier = 0` — Resource binding tier
- `u32 resource_heap_tier = 0` — Resource heap tier
- `u32 root_signature_version = 0` — Root signature version (0x10 = 1.0, 0x11 = 1.1)
- `bool enhanced_barriers = false` — Supports Enhanced Barriers
- `u32 raytracing_tier = 0` — DXR: 0 = none, 0x10 = 1.0, 0x11 = 1.1
- `bool mesh_shader = false` — Supports mesh shaders
- `bool wave_ops = false` — Supports wave operations
- `bool tearing = false` — DXGI_FEATURE_PRESENT_ALLOW_TEARING
- `bool inline_raytracing() const noexcept` — Compute shaders can cast rays with RayQuery (DXR 1.1 and shader model 6.5). Acceleration structures can be created only in this case

### `ne::rhi::acceleration_structure_kind`(enum)

```cpp
enum class acceleration_structure_kind : u8
```

Acceleration structure kind (BLAS or TLAS)

- `bottom_level` — Acceleration structure holding a set of triangles (BLAS)
- `top_level` — Acceleration structure holding the set of instances that place BLASes (TLAS)

### `ne::rhi::acceleration_structure_flags`(enum)

```cpp
enum class acceleration_structure_flags : u8
```

Flags for building acceleration structures

- `none` — None
- `prefer_fast_trace` — Slower to build, but faster to trace rays against
- `prefer_fast_build` — Faster to build (for things rebuilt every frame)
- `allow_update` — Allow updating without rebuilding (refit)

### `ne::rhi::enable_flags`(struct)

```cpp
template <> struct enable_flags<acceleration_structure_flags> : std::true_type
```

Makes acceleration_structure_flags a flag type

### `ne::rhi::blas_geometry`(struct)

```cpp
struct blas_geometry
```

One triangle group of a BLAS. Positions are float3 arrays (vertex spacing vertex_stride) and indices are 32-bit. Both buffers must be in shader_resource state

- `buffer_handle vertices` — Vertex buffer
- `u64 vertex_offset = 0` — Start within the vertex buffer (bytes, multiple of 4)
- `u32 vertex_count = 0` — Number of vertices
- `u32 vertex_stride = 12` — Stride between vertices (bytes, multiple of 4)
- `buffer_handle indices` — Index buffer
- `u64 index_offset = 0` — Start within the index buffer (bytes, multiple of 4)
- `u32 index_count = 0` — Number of indices (multiple of 3)
- `bool opaque = true` — If false, returned as RayQuery candidates (alpha cutout)

### `ne::rhi::blas_desc`(struct)

```cpp
struct blas_desc
```

How to create a BLAS

- `std::span<const blas_geometry> geometries` — Triangle groups
- `acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace` — Flags

### `ne::rhi::raytracing_instance_flags`(enum)

```cpp
enum class raytracing_instance_flags : u8
```

TLAS instance flags

- `none` — None
- `triangle_cull_disable` — Hit both the back and front of triangles (double-sided)
- `triangle_front_counterclockwise` — Counterclockwise is the front face
- `force_opaque` — Force everything opaque
- `force_non_opaque` — Force everything non-opaque

### `ne::rhi::enable_flags`(struct)

```cpp
template <> struct enable_flags<raytracing_instance_flags> : std::true_type
```

Makes raytracing_instance_flags a flag type

### `ne::rhi::raytracing_instance`(struct)

```cpp
struct raytracing_instance
```

One TLAS instance (same layout as D3D12_RAYTRACING_INSTANCE_DESC; laid out in a GPU buffer and passed to build_tlas())

- `float transform[ 3 ][ 4 ] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }` — Object-to-world matrix (row-major 3×4)
- `u32 id_and_mask = 0xFF000000u` — Lower 24 bits are the ID (InstanceID()); upper 8 bits are the mask
- `u32 contribution_and_flags = 0` — Lower 24 bits unused (0 for inline); upper 8 bits are raytracing_instance_flags
- `u64 blas_address = 0` — device::acceleration_structure_address()
- `void set_id( u32 instance_id ) noexcept` — Writes the InstanceID() value (24 bits)
- `void set_mask( u8 mask ) noexcept` — Writes the ray mask
- `void set_flags( raytracing_instance_flags value ) noexcept` — Writes the flags
- `u32 id() const noexcept` — InstanceID() value
- `raytracing_instance_flags flags() const noexcept` — Flags

### `ne::rhi::acceleration_structure_sizes`(struct)

```cpp
struct acceleration_structure_sizes
```

Sizes needed for an acceleration structure (result and scratch)

- `u64 structure = 0` — Size of the acceleration structure (bytes)
- `u64 scratch = 0` — Size of the scratch buffer needed to build it (bytes)
- `u64 update_scratch = 0` — Size of the scratch buffer for updating (with allow_update)

### `ne::rhi::acceleration_structure_desc`(struct)

```cpp
struct acceleration_structure_desc
```

How to create an acceleration structure

- `acceleration_structure_kind kind = acceleration_structure_kind::bottom_level` — Kind
- `u64 size = 0` — At least acceleration_structure_sizes::result
- `std::string_view debug_name` — Debug name

### Functions, constants, type aliases and macros

- `inline constexpr u32 frames_in_flight = 2` — Number of frames that can be in flight on the GPU (the GPU side of the three stages: game N / render N-1 / GPU N-2)
- `inline constexpr u32 queue_type_count = 3` — Number of queue kinds
- `using pipeline_handle = handle<struct pipeline_tag>` — Pipeline handle
- `using buffer_handle = handle<struct buffer_tag>` — Buffer handle
- `using texture_handle = handle<struct texture_tag>` — Texture handle
- `using command_signature_handle = handle<struct command_signature_tag>` — Command signature handle
- `using memory_handle = handle<struct memory_tag>` — Handle to GPU memory for placing resources (for aliasing)
- `using acceleration_structure_handle = handle<struct acceleration_structure_tag>` — Handle to a ray tracing acceleration structure (BLAS / TLAS)
- `constexpr u32 group_count( u32 threads, u32 group_size ) noexcept` — Number of compute dispatch groups (threads in groups of group_size; rounded up)
- `inline constexpr u32 max_gpu_timers = 256` — GPU timing (command_context::begin_timer() / end_timer()). Up to max_gpu_timers per frame
- `inline constexpr u32 memory_category_count = 3` — Number of memory categories
- `inline constexpr u32 invalid_bindless_index = 0xFFFFFFFFu` — Value meaning there is no bindless descriptor index (used in shaders as g_buffers[ index ])
- `template <class E> requires enable_flags<E>::value constexpr E operator|( E a, E b ) noexcept` — Combines flags
- `template <class E> requires enable_flags<E>::value constexpr E& operator|=( E& a, E b ) noexcept` — Adds flags
- `template <class E> requires enable_flags<E>::value constexpr bool has_flag( E value, E flag ) noexcept` — value has flag
- `constexpr bool is_compute_queue_state( resource_state state ) noexcept` — Whether only states usable before and after transitions on the compute queue (its command lists) are involved
- `inline constexpr u32 max_texture_array_size = 8` — Maximum number of texture array elements
- `inline constexpr u32 max_texture_mip_levels = 16` — Maximum number of mips
- `inline constexpr u32 max_texture_uav_mip_levels = 8` — Maximum number of mips that can have UAVs
- `inline constexpr u32 max_sample_count = 8` — Maximum MSAA sample count
- `constexpr bool is_valid_sample_count( u32 count ) noexcept` — Usable as an MSAA sample count (1, 2, 4, 8)
- `constexpr std::optional<std::string_view> sample_count_error( const texture_desc& desc ) noexcept` — If a texture_desc does not meet the sample count (MSAA) requirements, the reason (shared by the D3D12 implementation and the fake rhi)
- `constexpr format without_srgb( format value ) noexcept` — Converts an sRGB format to the format with the same storage and no sRGB conversion (others unchanged)
- `constexpr bool is_block_compressed( format value ) noexcept` — Block-compressed format
- `inline constexpr u64 acceleration_structure_alignment = 256` — Alignment of the start of acceleration structures and scratch buffers (bytes)
- `inline constexpr u64 raytracing_instance_alignment = 16` — Alignment of the start of the instance array (raytracing_instance array), in bytes

<a id="ne-rhi-unique_handle-h"></a>

## `ne/rhi/unique_handle.h`

Owner of an rhi handle (a handle version of std::unique_ptr). Calls device::destroy() when destroyed (freed after the GPU finishes using it). The device must outlive it.

```cpp
auto pipeline = rhi::adopt( device, device.create_compute_pipeline( desc ) );   // result<unique_pipeline>
```

### `ne::rhi::unique_handle`(class template)

```cpp
template <class Handle> class unique_handle final
```

Owner of an rhi handle. Calls device::destroy() when destroyed

- `unique_handle() noexcept = default` — Creates an empty owner
- `unique_handle( device& owner, Handle handle ) noexcept` — Takes a device and a handle
- `Handle get() const noexcept` — Handle
- `explicit operator bool() const noexcept` — Holds a handle
- `void reset() noexcept` — Destroys the handle and becomes empty

### Functions, constants, type aliases and macros

- `using unique_pipeline = unique_handle<pipeline_handle>` — Pipeline owner
- `using unique_buffer = unique_handle<buffer_handle>` — Buffer owner
- `using unique_texture = unique_handle<texture_handle>` — Texture owner
- `using unique_memory = unique_handle<memory_handle>` — Memory owner
- `using unique_acceleration_structure = unique_handle<acceleration_structure_handle>` — Acceleration structure owner
- `template <class Handle> result<unique_handle<Handle>> adopt( device& owner, result<Handle> created )` — Hands the result of device::create_*() to an owner
