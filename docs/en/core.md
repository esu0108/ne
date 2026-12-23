# core — Basic types and utilities

Basic types and small tools used by every ne module. Depends on no other module and on no OS (`ne_core`).

- **Types**: aliases such as `u8`–`u64`, `i32`, `f32`, and the base class `non_copyable`, which can be neither copied nor moved (`types.h`).
- **Reporting failure**: no exceptions; failures are returned with `result<T>` and `error` (`result.h`). Unrecoverable errors use `NE_ASSERT` and `fatal_error()` (`assert.h`).
- **Handles and pools**: GPU resources and the like are referred to by generational `handle<Tag>` and stored in `pool<Tag, T>` (`handle.h`, `pool.h`).
- **Strings**: ne strings are UTF-8 `std::string` everywhere. Convert to and from paths with `path_to_utf8()` / `utf8_to_path()` (`utf8.h`); do not use `path::string()`.
- **Files**: read or write whole files with `read_binary_file()` / `read_text_file()` / `write_file_atomically()` (`file.h`).
- **Logging**: `log_info()` / `log_warning()` / `log_error()` (`log.h`). Callable from any thread.
- **Other**: per-frame arenas (`frame_arena.h`), GUIDs (`guid.h`), hashes (`hash.h`), "key = value" parsing (`key_value.h`), reflection (`reflect.h`).

```cpp
ne::result<std::string> text = ne::read_text_file( path );
if( !text )
{
    ne::log_error( "cannot read: {}", text.error().message );
    return;
}
```

## Headers

- [`ne/core/ascii.h`](#ne-core-ascii-h) — ASCII whitespace and trimming
- [`ne/core/assert.h`](#ne-core-assert-h) — Precondition checks and fatal errors
- [`ne/core/engine_component.h`](#ne-core-engine_component-h) — Tools for components whose values the engine controls
- [`ne/core/file.h`](#ne-core-file-h) — Reads and writes whole files
- [`ne/core/frame_arena.h`](#ne-core-frame_arena-h) — Per-frame arena
- [`ne/core/function_ref.h`](#ne-core-function_ref-h) — Non-owning reference to a callable
- [`ne/core/guid.h`](#ne-core-guid-h) — 128-bit GUIDs
- [`ne/core/handle.h`](#ne-core-handle-h) — Generational handles
- [`ne/core/hash.h`](#ne-core-hash-h) — Hashes for change detection
- [`ne/core/image.h`](#ne-core-image-h) — CPU images and resizing, mips and color space conversion
- [`ne/core/key_value.h`](#ne-core-key_value-h) — Reads "key = value" lines
- [`ne/core/language.h`](#ne-core-language-h) — Language tags (BCP 47)
- [`ne/core/language_catalog.h`](#ne-core-language_catalog-h) — ne's language and font catalog
- [`ne/core/log.h`](#ne-core-log-h) — Logging and log subscriptions
- [`ne/core/math.h`](#ne-core-math-h) — Math helpers (GLM)
- [`ne/core/overloaded.h`](#ne-core-overloaded-h) — Combines per-type functions for std::visit
- [`ne/core/pool.h`](#ne-core-pool-h) — Pool managed with generational handles
- [`ne/core/reflect.h`](#ne-core-reflect-h) — Type information (reflection)
- [`ne/core/result.h`](#ne-core-result-h) — result<T>, holding either a value or an error
- [`ne/core/string_map.h`](#ne-core-string_map-h) — String-keyed map
- [`ne/core/types.h`](#ne-core-types-h) — Basic type aliases and non_copyable
- [`ne/core/utf8.h`](#ne-core-utf8-h) — UTF-8 conversion

<a id="ne-core-ascii-h"></a>

## `ne/core/ascii.h`

ASCII whitespace and functions that trim it (used when reading settings files, definition files and markup). Some places give line breaks meaning, so there are three ranges of whitespace:

| Function                     | Treated as whitespace       | Used for                                        |
| --- | --- | --- |
| is_blank / trim_blanks       | space, tab                  | text inside a line (line breaks are part of the text; rich text) |
| is_line_space / trim_line    | space, tab, CR              | line-based definitions (LF separates lines; the CR of CRLF is whitespace) |
| is_space / trim              | space, tab, CR, LF          | whole files and formats that do not use line breaks as separators |

Unicode whitespace (such as the ideographic space) is not treated as whitespace.

### Functions, constants, type aliases and macros

- `constexpr bool is_blank( char c ) noexcept` — Space or tab
- `constexpr bool is_line_space( char c ) noexcept` — Space, tab or CR
- `constexpr bool is_space( char c ) noexcept` — Space, tab, CR or LF
- `constexpr std::string_view trim_blanks( std::string_view s ) noexcept` — Trims leading and trailing spaces and tabs
- `constexpr std::string_view trim_line( std::string_view s ) noexcept` — Trims leading and trailing spaces, tabs and CRs
- `constexpr std::string_view trim( std::string_view s ) noexcept` — Trims leading and trailing spaces, tabs, CRs and LFs

<a id="ne-core-assert-h"></a>

## `ne/core/assert.h`

Precondition checks (NE_ASSERT and friends; enabled in Debug only) and unrecoverable errors (fatal_error()).

### Functions, constants, type aliases and macros

- `NE_ASSERT( expression )` — In Debug, logs and stops if expression is false (does nothing in Release)
- `NE_ASSERT_FAIL( message )` — A place that must never be reached (an invalid handle, etc.)

<a id="ne-core-engine_component-h"></a>

## `ne/core/engine_component.h`

Tools for making components whose values the engine sets (the user only reads them).

The registry is open to users, so invariants owned by the engine (parent/child order, world matrices, prefab part marks, animation poses, ...) are protected by types:

- Fields are private and only readers are public. Only the internal entry point the type befriends (*_access in src) writes them
- The constructor takes engine_component_key<entry point>. Only the entry point can create the key, so users cannot write registry.emplace<T>()
- Derives from pinned_component and can be neither copied nor moved (EnTT pinned type; storage uses in-place delete). Assignments inside registry.replace() / patch() and copies from other entities cannot overwrite it either
- registry.remove() and destruction are allowed (each type stays consistent when removed)

### `ne::engine_component_key`(class template)

```cpp
template <class Access> class engine_component_key final
```

Key for creating engine-owned components (only Access can create it)

### `ne::pinned_component`(class)

```cpp
class pinned_component
```

Base for components that can be neither copied nor moved (EnTT pinned type)

<a id="ne-core-file-h"></a>

## `ne/core/file.h`

Reading and writing whole files (std::fstream; callable from any thread).

```cpp
auto text = read_text_file( path );            // failures read e.g. "Cannot open file: <path>"
auto written = write_file_atomically( path, text );
```

- read_binary_file() / read_text_file(): return the content as is (text stays UTF-8; line breaks are unchanged)
- write_file_atomically(): creates missing parent folders, writes to a temporary file next to it (<name>.saving) and then replaces the file (if anything fails, the previous file is kept and the temporary file is removed)

Asynchronous asset loading uses platform::read_file() (replaced in tests).

### Functions, constants, type aliases and macros

- `result<std::vector<std::byte>> read_binary_file( const std::filesystem::path& path )` — Reads the file content as is
- `result<std::string> read_text_file( const std::filesystem::path& path )` — Reads the file content as a string (kept as UTF-8; line breaks are unchanged)
- `result<void> write_file_atomically( const std::filesystem::path& path, std::span<const std::byte> data )` — Writes bytes to a temporary file and then replaces the file
- `result<void> write_file_atomically( const std::filesystem::path& path, std::string_view text )` — Writes text to a temporary file and then replaces the file

<a id="ne-core-frame_arena-h"></a>

## `ne/core/frame_arena.h`

Per-frame arena (frame_arena): allocates by bumping from the front and discards everything at once with reset().

### `ne::frame_arena`(class)

```cpp
class frame_arena final : non_copyable
```

Per-frame arena. Allocation just bumps from the front, and reset() discards everything at once. Destructors of objects made with create<T>() run in reverse order on reset() (trivial ones are skipped). Blocks are reused instead of freed, so once warmed up no memory is allocated during a frame. Not thread-safe (keep one per thread or per purpose).

- `explicit frame_arena( std::size_t block_size = 64 * 1024 )` — Creates the arena with the given block size (bytes)
- `void* allocate( std::size_t size, std::size_t alignment )` — Returns size bytes aligned to alignment (a power of two). The address itself is aligned (block starts are only aligned for ordinary types, so the address is aligned rather than the offset). A size so large that the computation overflows is an unrecoverable error (detail::fatal_error; exceptions are not used)
- `template <class T, class... Args> T* create( Args&&... args )` — Creates a T in the arena (its destructor runs on reset())
- `std::string_view join( std::initializer_list<std::string_view> parts )` — Copies the concatenation of parts into the arena (valid until reset()). Used to keep per-frame names (render graph passes and resources) without heap allocation
- `void reset() noexcept` — Discards the contents (runs destructors in reverse order and rewinds to the start)

<a id="ne-core-function_ref-h"></a>

## `ne/core/function_ref.h`

Non-owning reference to a callable (function_ref).

### `ne::function_ref`(class template)

```cpp
template <class R, class... Args> class function_ref<R( Args... )>
```

Non-owning reference to a callable (equivalent to C++26 std::function_ref). Does not allocate. The referenced callable must outlive the function_ref.

- `template <class F> requires( !std::is_same_v<std::remove_cvref_t<F>, function_ref> && std::is_invocable_r_v<R, F&, Args...> ) function_ref( F&& function ) noexcept` — NOLINT: implicitly constructed from a callable (function or lambda), so it can be passed directly as an argument
- `R operator()( Args... args ) const` — Calls the referenced callable

<a id="ne-core-guid-h"></a>

## `ne/core/guid.h`

128-bit GUIDs (asset identifiers) and conversion to and from strings.

### `ne::guid`(struct)

```cpp
struct guid
```

128-bit GUID used as an asset identifier (stored in meta files; unchanged by moving or renaming)

The string form is 32 lowercase hexadecimal digits (no separators). Example: 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071

- `u64 high = 0` — Upper 64 bits
- `u64 low = 0` — Lower 64 bits
- `static guid generate()` — Creates a new GUID
- `static std::optional<guid> parse( std::string_view text ) noexcept` — Parses a string (32 hexadecimal digits). Returns nullopt if it cannot be parsed
- `std::string to_string() const` — Converts to a 32-digit hexadecimal string
- `constexpr bool valid() const noexcept` — A valid GUID (not 0)
- `constexpr explicit operator bool() const noexcept` — A valid GUID (not 0)

### `::hash`(struct)

```cpp
template <> struct std::hash<ne::guid>
```

std::hash for using guid as a key

- `std::size_t operator()( const ne::guid& g ) const noexcept` — Hash value

<a id="ne-core-handle-h"></a>

## `ne/core/handle.h`

Generational handles (handle<Tag>) that point at elements of a pool (ne/core/pool.h).

### `ne::handle`(class template)

```cpp
template <class Tag> class handle
```

Generational handle (32 bits: 20-bit index / 12-bit generation)

Tag distinguishes the types. Example: using pipeline_handle = handle<struct pipeline_tag>; the all-ones value is invalid. Pools retire slots whose generation reaches the maximum, so a valid handle never equals the invalid value.

- `static constexpr u32 index_bits = 20` — Number of index bits
- `static constexpr u32 generation_bits = 12` — Number of generation bits
- `static constexpr u32 index_mask = ( 1u << index_bits ) - 1` — Index mask
- `static constexpr u32 generation_mask = ( 1u << generation_bits ) - 1` — Generation mask
- `static constexpr u32 max_generation = generation_mask - 1` — Maximum generation used (an index whose generation reaches this is no longer used)
- `static constexpr u32 invalid_value = 0xFFFFFFFFu` — Value of an invalid handle
- `constexpr handle() noexcept = default` — Creates an invalid handle
- `constexpr handle( u32 slot_index, u32 slot_generation ) noexcept` — index up to index_mask, generation up to max_generation (larger values are truncated into a different handle; both at maximum equals the invalid value). Ranges are checked in Debug
- `static constexpr handle from_value( u32 packed ) noexcept` — Creates a handle from a packed value
- `constexpr u32 index() const noexcept` — Element index (position within the pool)
- `constexpr u32 generation() const noexcept` — Generation (increases each time the same index is reused, to tell it apart from old handles)
- `constexpr u32 value() const noexcept` — Packed index and generation
- `constexpr bool valid() const noexcept` — A valid handle (not the invalid value; ask the pool whether the element still exists)
- `constexpr explicit operator bool() const noexcept` — A valid handle (not the invalid value; ask the pool whether the element still exists)

### `::hash`(class template)

```cpp
template <class Tag> struct std::hash<ne::handle<Tag>>
```

std::hash for using handle as a key

- `std::size_t operator()( ne::handle<Tag> h ) const noexcept` — Hash value

<a id="ne-core-hash-h"></a>

## `ne/core/hash.h`

Hashes for change detection and identification (FNV-1a and others; not for cryptography).

### `ne::fnv1a64`(class)

```cpp
class fnv1a64
```

FNV-1a 64-bit, for change detection and identification (not for cryptography)

- `static constexpr u64 offset_basis = 0xcbf29ce484222325ull` — FNV-1a 64-bit offset basis
- `static constexpr u64 prime = 0x100000001b3ull` — FNV-1a 64-bit prime
- `constexpr fnv1a64& update( std::span<const std::byte> data ) noexcept` — Adds bytes
- `constexpr fnv1a64& update( std::string_view text ) noexcept` — Adds a string
- `constexpr fnv1a64& update( u64 raw ) noexcept` — Adds a 64-bit value
- `constexpr u64 value() const noexcept` — Current hash value

### Functions, constants, type aliases and macros

- `inline u64 hash_bytes( std::span<const std::byte> data ) noexcept` — Content hash for large data (mixes 8 bytes at a time; faster than FNV-1a; for change detection)

<a id="ne-core-image-h"></a>

## `ne/core/image.h`

CPU images (RGBA) with resizing, mips and color-space conversion. Used by asset cooking (ne_cook) and tools (icons).

- rgba8: 8-bit RGBA. Whether colors are sRGB or linear is up to the user (encoding). Alpha is not premultiplied
- rgba32f: floating-point RGBA. Interpolation and averaging happen here (colors linear, alpha premultiplied; the color_* functions do this)
- resize: a separable tent filter applied horizontally and vertically. Enlarging matches bilinear; shrinking widens the filter to the scale (shrinking a lot with plain bilinear skips pixels and flickers)

### `ne::image::rgba8`(struct)

```cpp
struct rgba8
```

8-bit RGBA image

- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `std::vector<u8> pixels` — Pixel values (width × height × 4; RGBA, starting from the top row)
- `bool empty() const noexcept` — Has no pixels
- `u8* at( u32 x, u32 y ) noexcept` — Start of pixel (x, y) (4 bytes)
- `const u8* at( u32 x, u32 y ) const noexcept` — Start of pixel (x, y) (4 bytes)

### `ne::image::rgba32f`(struct)

```cpp
struct rgba32f
```

Floating-point RGBA image

- `u32 width = 0` — Width (pixels)
- `u32 height = 0` — Height (pixels)
- `std::vector<float> pixels` — Pixel values (width × height × 4; RGBA, starting from the top row)
- `bool empty() const noexcept` — Has no pixels
- `float* at( u32 x, u32 y ) noexcept` — Start of pixel (x, y) (4 floats)
- `const float* at( u32 x, u32 y ) const noexcept` — Start of pixel (x, y) (4 floats)

### `ne::image::encoding`(enum)

```cpp
enum class encoding
```

Meaning of 8-bit RGB values (alpha is always linear)

- `srgb` — Color (sRGB transfer function; converted to linear as floats)
- `linear` — Data (roughness, metalness, normals, ...; used as 0..1 as is)

### Functions, constants, type aliases and macros

- `float srgb_to_linear( float value ) noexcept` — Converts an sRGB value (0..1) to linear
- `float linear_to_srgb( float value ) noexcept` — Converts a linear value to an sRGB value (clamped to 0–1)
- `rgba32f to_float( const rgba8& pixels, encoding rgb )` — Converts an 8-bit image to floating point (linearizing rgb if it is sRGB)
- `rgba8 to_rgba8( const rgba32f& pixels, encoding rgb )` — Converts a floating-point image to an 8-bit image (clamped to 0–1 and rounded; rgb means the values are RGB)
- `void premultiply( rgba32f& pixels ) noexcept` — Multiplies RGB by alpha
- `void unpremultiply( rgba32f& pixels ) noexcept` — Divides RGB by opacity to undo premultiplication (pixels with opacity 0 get color 0)
- `rgba32f resize( const rgba32f& pixels, u32 width, u32 height )` — Resizes (interpolates the four channels independently; premultiply colors first). Empty if either size is 0
- `rgba32f half_size( const rgba32f& pixels )` — Next mip (halves width and height, not below 1; 2×2 average; odd edges repeat the border)
- `rgba8 pad_to_square( const rgba8& pixels )` — Pads with transparent margins to make it square (picture centered)
- `rgba8 color_resize( const rgba8& pixels, u32 width, u32 height )` — Resizes a color image (sRGB with alpha). Interpolates in linear space with premultiplied alpha
- `std::vector<rgba8> color_mips( const rgba8& pixels )` — Builds the mips of a color image down to 1x1 (the first is image itself). Averages in linear space with premultiplied alpha

<a id="ne-core-key_value-h"></a>

## `ne/core/key_value.h`

Reads sequences of "key = value" lines (.nmeta, .nmat, .ntxt, settings and project files).

```cpp
for( const key_value::line& l : key_value::lines( text ) )
{
    if( !l.has_equal ) { /* line without '=' (the reader decides whether it is an error or skipped) */ continue; }
    if( l.key == "guid" ) { ... l.value ... }
}
```

- Lines are split at LF (the CR of CRLF is whitespace). A leading BOM is skipped
- Empty lines and lines starting with # (comments) are not passed on
- key and value are what comes before and after the first '=' (with spaces, tabs and CRs trimmed). Later '=' characters stay in the value

### `ne::key_value::line`(struct)

```cpp
struct line
```

One "key = value" line

- `u32 number = 0` — Line number (from 1)
- `std::string_view text` — Contents of the line (with leading and trailing whitespace removed)
- `std::string_view key` — Key (before the '='; empty if there is no '=')
- `std::string_view value` — Value (after the '='; empty if there is no '=')
- `bool has_equal = false` — Has '='

### `ne::key_value::lines`(class)

```cpp
class lines
```

A range that reads the "key = value" lines of a text in order (skipping empty lines and # comments)

- `explicit lines( std::string_view text ) noexcept` — Creates the range over a text (does not copy it)

#### `iterator`(class)

```cpp
class iterator
```

Line iterator

- `using value_type = line` — Line
- `using difference_type = std::ptrdiff_t` — Difference type
- `iterator() noexcept = default` — Creates the end iterator
- `explicit iterator( std::string_view rest ) noexcept` — Creates an iterator over the remaining text
- `const line& operator*() const noexcept` — Current line
- `const line* operator->() const noexcept` — Current line
- `iterator& operator++() noexcept` — Advances to the next line
- `iterator operator++( int ) noexcept` — Advances to the next line (returns the previous value)

- `iterator begin() const noexcept` — First line
- `std::default_sentinel_t end() const noexcept` — End

<a id="ne-core-language-h"></a>

## `ne/core/language.h`

Language tags (BCP 47, e.g. "ja-JP", "zh-Hant-TW"). Used to look up things that differ per language (font order, text).

### Functions, constants, type aliases and macros

- `std::vector<std::string> language_fallbacks( std::string_view tag )` — tag shortened step by step from most to least specific (lowercase, separated by -). "zh_Hant_TW" → { "zh-hant-tw", "zh-hant", "zh" }. Empty if empty

<a id="ne-core-language_catalog-h"></a>

## `ne/core/language_catalog.h`

The table of languages and fonts that ne supports (generated from cmake/ne_languages.cmake; add languages and fonts there).

- Fonts: the Noto Sans family. The first is Noto Sans (Latin, Greek, Cyrillic; always included). CJK fonts are per language because the glyph shapes differ by region. The editor (editor::ui_fonts) has all of them; game projects (ne_project) only have the ones their supported languages need.
- Languages: the languages a game can support and the fonts needed to display them.

Usable anywhere (independent of OS and GPU).

### `ne::catalog_font`(struct)

```cpp
struct catalog_font
```

One font in the language and font table

- `std::string_view key` — Name used to look it up from the language table ("latin", "ja", "sc", ...)
- `std::string_view name` — Display name ("Noto Sans JP")
- `std::string_view file` — File name ("NotoSansJP.ttf"; see license_file_name() for the license)
- `u64 bytes = 0` — Size of the font file (bytes)
- `std::span<const std::string_view> languages` — Preferred languages (BCP 47, passed to font_library::add(); empty means any language)

### `ne::catalog_language`(struct)

```cpp
struct catalog_language
```

One language in the language and font table (tag and the fonts it uses)

- `std::string_view tag` — Language tag (BCP 47; "ja", "zh-Hans")
- `std::string_view native_name` — Name in that language ("日本語", "简体中文")
- `std::string_view english_name` — Name in English ("Japanese"; used when searching the list)
- `std::string_view font` — Keys of the fonts needed to display it ("latin" if Noto Sans is enough)

### Functions, constants, type aliases and macros

- `std::span<const catalog_font> catalog_fonts() noexcept` — List of fonts in the table (Noto Sans first)
- `std::span<const catalog_language> catalog_languages() noexcept` — List of languages in the table (in table order)
- `const catalog_font* find_catalog_font( std::string_view key ) noexcept` — Finds the font with the key (nullptr if none)
- `const catalog_language* find_catalog_language( std::string_view tag ) noexcept` — Finds the language for a tag (compared with the table's tags as they are, case-insensitively; nullptr if none)
- `std::string license_file_name( const catalog_font& font )` — Name of the license file ("NotoSansJP.ttf" → "NotoSansJP.OFL.txt")
- `std::vector<const catalog_font*> fonts_for_languages( std::span<const std::string> tags )` — Fonts needed to display the language (Noto Sans first; each font once; in table order). Unknown tags are skipped
- `std::string_view default_language( std::string_view os_language ) noexcept` — The table language matching the OS language (BCP 47, e.g. "ja-JP", "zh-TW"). Searches from the most specific tag and also checks font languages (zh-TW → Traditional Chinese). "en" if nothing matches
- `bool language_matches( const catalog_language& language, std::string_view query ) noexcept` — Search: true if query (with whitespace removed) is contained in the tag, the native name or the English name (Latin letters case-insensitive). True if empty

<a id="ne-core-log-h"></a>

## `ne/core/log.h`

Logging (log_info() and friends) and log_subscription, which receives written log lines. Thread-safe.

### `ne::log_level`(enum)

```cpp
enum class log_level
```

Log level

- `trace` — Detailed information (Debug only)
- `info` — Information
- `warning` — Warning
- `error` — Error

### `ne::log_subscription`(class)

```cpp
class log_subscription
```

Receives log lines while alive (the editor console). listener is called from any thread inside the log lock: only copy and return (do not log or wait inside). Creating and destroying are also thread-safe (not called after destruction)

- `using listener = std::function<void( log_level, std::string_view )>` — Function that receives log lines
- `explicit log_subscription( listener fn )` — Registers a function that receives log lines

### Functions, constants, type aliases and macros

- `void write_log( log_level level, std::string_view message )` — Writes to both the debugger output window and standard error, and passes the line to log_subscription. Thread-safe
- `template <class... Args> void log( log_level level, std::format_string<Args...> format, Args&&... args )` — Writes a log line at level (std::format style)
- `template <class... Args> void log_info( std::format_string<Args...> format, Args&&... args )` — Writes an information line
- `template <class... Args> void log_warning( std::format_string<Args...> format, Args&&... args )` — Writes a warning
- `template <class... Args> void log_error( std::format_string<Args...> format, Args&&... args )` — Writes an error

<a id="ne-core-math-h"></a>

## `ne/core/math.h`

Math helpers (GLM). Right-handed coordinates with +Y up. Depth is reversed-Z (near is 1, far is 0).

### `ne::math::affine_rows`(struct)

```cpp
struct affine_rows
```

Affine transform passed to an HLSL row_major float3x4 (the top three rows of a 4x4, 12 floats in row order)

- `float rows[ 3 ][ 4 ]` — 3 rows × 4 columns

### `ne::math::box`(struct)

```cpp
struct box
```

Axis-aligned box (minimum and maximum corners)

- `glm::vec3 min = glm::vec3( 0.0f )` — Minimum corner
- `glm::vec3 max = glm::vec3( 0.0f )` — Maximum corner
- `glm::vec3 center() const noexcept` — Center
- `float radius() const noexcept` — Radius of the circumscribed sphere
- `glm::vec3 corner( u32 index ) const noexcept` — The index-th of the 8 corners (where bits 1, 2 and 4 of index are set, x, y and z are on the max side)
- `bool overlaps( const box& other ) const noexcept` — Whether the interiors overlap (touching faces do not count)
- `box merged( const box& other ) const noexcept` — Box enclosing both

### `ne::math::frustum`(struct)

```cpp
struct frustum
```

View frustum. Planes are (normal, d); inside means dot( normal, p ) + d >= 0. Normals are normalized

- `std::array<glm::vec4, 6> planes` — The six planes of the frustum (in the order left, right, bottom, top, near, far)

### Functions, constants, type aliases and macros

- `inline constexpr float pi = 3.14159265358979323846f` — Pi
- `inline float damp_factor( float delta_time, float time_constant ) noexcept` — Fraction of the difference removed in delta_time seconds when approaching a target exponentially with time constant time_constant (seconds), giving the same motion at any frame rate. 1 (immediate) if time_constant <= 0; 0 (no progress) if delta_time <= 0
- `template <class T> T damp( const T& value, const T& target, float delta_time, float time_constant ) noexcept` — Moves value toward target (shrinks the difference by damp_factor)
- `inline float damp_log( float value, float target, float delta_time, float time_constant ) noexcept` — Approaches a positive value logarithmically (zoom or distance: growing and shrinking look equally fast)
- `inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z )` — Right-handed, reversed-Z, infinite-far perspective projection. View-space z = -near_z maps to depth 1 and infinity to depth 0 (depth test GREATER_EQUAL).
- `inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z, float far_z )` — Right-handed, reversed-Z perspective projection with a far plane (point and spot light shadow maps). View-space z = -near_z maps to depth 1 and z = -far_z to depth 0
- `inline glm::mat4 crop_matrix( glm::vec2 origin, glm::vec2 size, glm::vec2 viewport )` — Matrix that maps only a screen rectangle (pixels; origin top-left, y down) to [-1, 1]. Applied before the projection, it draws that rectangle filling the target (a rectangle version of gluPickMatrix; a single pixel gives a picking matrix)
- `inline affine_rows to_affine_rows( const glm::mat4& m )` — Converts a 4x4 matrix into affine_rows of its top three rows
- `inline box transform_box( const glm::mat4& m, const box& b ) noexcept` — Transforms the box b by the matrix m and returns the axis-aligned box enclosing it (transforms the 8 corners and encloses them)
- `inline float halton( u32 index, u32 base )` — The index-th element (from 1) of the Halton sequence. base is a prime. Uniformly spread over 0..1 (TAA jitter, etc.)
- `inline frustum extract_frustum( const glm::mat4& view_projection )` — Extracts frustum planes from a view-projection matrix (clip = M * world) (Gribb-Hartmann). Assumes a reversed-Z depth range (near 1, far 0). With an infinite-far projection the far plane degenerates, so it becomes the always-inside plane (0, 0, 0, 1)

<a id="ne-core-overloaded-h"></a>

## `ne/core/overloaded.h`

A set of per-type functions to pass to std::visit.

```cpp
std::visit( ne::overloaded{ []( const box& b ) { … }, []( const sphere& s ) { … } }, shape );
```

### `ne::overloaded`(class template)

```cpp
template <class... F> struct overloaded : F...
```

Function object that bundles lambdas and dispatches by type in std::visit

### Functions, constants, type aliases and macros

- `template <class... F> overloaded( F... ) -> overloaded<F...>` — Deduction guide for overloaded

<a id="ne-core-pool-h"></a>

## `ne/core/pool.h`

A pool that manages elements through generational handles (pool<Tag, T>).

### `ne::pool`(class template)

```cpp
template <class Tag, class T> class pool
```

A pool that manages elements through generational handles. Not thread-safe

- Slots freed by destroy() are reused with an incremented generation
- Slots whose generation reaches handle::max_generation are retired and never used again

- `using handle_type = handle<Tag>` — Element handle type
- `static constexpr u32 capacity = handle_type::index_mask + 1` — Maximum number of elements
- `template <class... Args> handle_type create( Args&&... args )` — Creates an element and returns its handle
- `void destroy( handle_type h )` — Destroys an element (the handle becomes invalid)
- `bool contains( handle_type h ) const noexcept` — Has the element for h
- `T* get( handle_type h ) noexcept` — Element for h (nullptr if none)
- `const T* get( handle_type h ) const noexcept` — Element for h (nullptr if none)
- `u32 size() const noexcept` — Number of elements
- `bool empty() const noexcept` — Has no elements
- `template <class F> void for_each( F&& f )` — Visits all live elements. f( handle_type, T& )
- `void clear()` — Destroys everything (generations advance, so old handles stay invalid; retired slots are not used)

<a id="ne-core-reflect-h"></a>

## `ne/core/reflect.h`

Type information (reflection). Keeps the shape of types (fields, enumerators, element types) at run time so values can be read and written by name. Used by scene files (ne/scene/scene_file.h) and by tools that inspect and edit values.

```cpp
reflect::type_registry types;
types.enumeration<motion_type>( "motion_type", { { "kinematic", motion_type::kinematic }, { "dynamic", motion_type::dynamic } } );
types.structure<rigid_body>( "rigid_body" )
    .field<&rigid_body::motion>( "motion" )
    .field<&rigid_body::mass>( "mass" );
```

Supported types:

```cpp
- Built-in: bool, integers (8 to 64 bits), float / double, std::string, glm::vec2..4, glm::quat, guid
- Containers: std::optional<T>, std::vector<T>, std::variant<T...> (each T a supported type; created on first use)
- Asset references (asset::asset<T>; read and written as GUIDs; register the loading function with asset_loader<T>()). reflect does not name asset types
  (core is a lower layer than asset): it recognizes them by the shape of the reference (asset_reference)
- Structs and enums (register them first with structure() / enumeration())
- Entities (register with entity_type<E>(); ne_core does not know EnTT, so they are treated as 32-bit enums)
```

Pass string literals for type and field names (the registered types keep them). Register on the game thread at startup. After registration is finished, reading is allowed from any thread.

### `ne::reflect::kind`(enum)

```cpp
enum class kind : u8
```

Kind of value type

- `boolean` — Boolean
- `signed_integer` — Signed integer
- `unsigned_integer` — Unsigned integer
- `floating` — Floating point (float / double)
- `string` — String (std::string)
- `vector` — glm::vec2..4 (components is the number of elements)
- `quaternion` — Quaternion (glm::quat)
- `guid` — GUID
- `enumeration` — Enum
- `structure` — Struct
- `optional` — std::optional (element is the contained type)
- `array` — Array (std::vector; element is the element type)
- `variant` — alternatives are the alternative types (in std::variant order)
- `entity` — Entity (a 32-bit enum such as entt::entity)
- `asset` — Asset reference (asset_reference; asset::asset<T>)

### `ne::reflect::field_info`(struct)

```cpp
struct field_info
```

A struct field

- `std::string_view name` — Field name
- `const type_info* type = nullptr` — Field type
- `void* ( *address )( void* object ) = nullptr` — Location of this field inside object
- `std::string_view editor` — For the editor (struct_builder::editor() / edited()): name of the inspector widget (empty means the type's widget)
- `void ( *edited )( void* object ) = nullptr` — Called on the owner after a person edits this field in the inspector
- `void* in( void* object ) const` — Location of the field inside the struct
- `const void* in( const void* object ) const` — Location of the field inside the struct

### `ne::reflect::enumerator`(struct)

```cpp
struct enumerator
```

One enumerator

- `std::string_view name` — Enumerator name
- `i64 value = 0` — Enumerator value

### `ne::reflect::type_info`(struct)

```cpp
struct type_info
```

The shape of a type and type-erased operations. kind decides which are used (others are empty)

- `std::string name` — Type name
- `reflect::kind kind = kind::structure` — Kind of type
- `u32 size = 0` — Size of the type (sizeof, bytes)
- `u32 components = 0` — Number of components for kind::vector
- `std::vector<field_info> fields` — Fields for kind::structure
- `std::vector<enumerator> enumerators` — Enumerators for kind::enumeration
- `const type_info* element = nullptr` — The contained type for kind::optional, the element type for kind::array
- `std::vector<const type_info*> alternatives` — Alternative types for kind::variant
- `u32 null_entity = 0` — For kind::entity, the value meaning it points to nothing
- `bool signed_values = false` — For kind::enumeration, the underlying integer type is signed
- `bool ( *has_value )( const void* ) = nullptr` — For optional: has a value
- `void* ( *emplace_value )( void* ) = nullptr` — For optional: stores a default value and returns the location of the contained value
- `void ( *reset_value )( void* ) = nullptr` — For optional: clears the value
- `const void* ( *value_of )( const void* ) = nullptr` — For optional: location of the contained value (nullptr if none)
- `std::size_t ( *array_size )( const void* ) = nullptr` — For array: number of elements
- `void ( *array_resize )( void*, std::size_t ) = nullptr` — For array: changes the array length
- `void* ( *array_at )( void*, std::size_t ) = nullptr` — For array: location of an element
- `void ( *array_insert )( void*, std::size_t ) = nullptr` — For array: inserts a default value before index (at the end if index == size)
- `void ( *array_erase )( void*, std::size_t ) = nullptr` — For array: removes an element
- `void ( *array_swap )( void*, std::size_t, std::size_t ) = nullptr` — For array: swaps two elements
- `void ( *array_duplicate )( void*, std::size_t ) = nullptr` — For array: inserts a copy of index right after it (nullptr if the element cannot be copied)
- `std::size_t ( *variant_index )( const void* ) = nullptr` — For variant: index of the current alternative
- `void* ( *variant_emplace )( void*, std::size_t ) = nullptr` — For variant: stores the alternative at index with a default value and returns its location
- `const void* ( *variant_value )( const void* ) = nullptr` — For variant: location of the current alternative's value
- `guid ( *asset_id )( const void* ) = nullptr` — For asset: GUID of the referenced asset
- `bool ( *asset_ready )( const void* ) = nullptr` — For asset: finished loading
- `bool ( *asset_failed )( const void* ) = nullptr` — For asset: failed to load (including an empty reference). Loading if neither ready nor failed
- `void ( *asset_reset )( void* ) = nullptr` — For asset: clears the asset reference
- `std::function<void( void*, const guid& )> asset_load` — Registered with asset_loader<T>() (cannot be loaded otherwise)
- `std::string_view asset_type` — Set by asset_loader<T>() if T::asset_type exists (compared with asset_entry::type)
- `const field_info* find_field( std::string_view field_name ) const noexcept` — Finds the field with the name (nullptr if none)
- `const enumerator* find_enumerator( std::string_view enumerator_name ) const noexcept` — Finds the enumerator with the name (nullptr if none)
- `const enumerator* find_enumerator( i64 value ) const noexcept` — Finds the enumerator with the value (nullptr if none)
- `std::size_t find_alternative( std::string_view alternative_name ) const noexcept` — Index of the alternative with the name (alternatives.size() if none)

### `ne::reflect::struct_builder`(class template)

```cpp
template <class T> class struct_builder
```

Lists the fields of a struct (returned by type_registry::structure())

- `struct_builder( type_registry& types, type_info& entry ) noexcept` — Creates the builder from the registry and the type information (used by type_registry::structure())
- `template <auto Member> struct_builder& field( std::string_view name )` — Member is &T::field. The field type must be a supported type
- `struct_builder& editor( std::string_view name )` — Shows the previous field in the inspector with the named widget (for cases the type widget is not enough)
- `template <void ( *Fn )( T& )> struct_builder& edited()` — When a person edits the previous field in the inspector, calls Fn on the owner in the same operation (e.g. clear material overrides when the mesh changes)
- `const type_info& info() const noexcept` — Information of the type being built

### `ne::reflect::type_registry`(class)

```cpp
class type_registry : non_copyable
```

Table of type information

- `type_registry()` — Creates the table with the built-in types registered
- `template <class T> const type_info& of()` — Type information for T. Built-in types and containers are created on first use. Asserts for structs, enums and entities that are not registered
- `template <class T> const type_info* find() const noexcept` — Finds only registered types (does not create them)
- `const type_info* find( std::string_view name ) const noexcept` — Finds by name (struct, enum and built-in type names)
- `template <class T> struct_builder<T> structure( std::string_view name )` — Registers a struct type and returns a struct_builder for listing its fields
- `template <class E> void enumeration( std::string_view name, std::initializer_list<std::pair<std::string_view, E>> values )` — Registers an enum type (name and value pairs)
- `template <class E> void enumeration( std::string_view name, std::span<const std::pair<std::string_view, E>> values )` — Value names must outlive the registration (string constants, etc.)
- `template <class E> void entity_type( std::string_view name, E null )` — 32-bit enum that represents an entity (entt::entity). null is the value that points at nothing
- `template <class T, class Load> void asset_loader( Load load )` — Function that loads an asset reference (asset::asset<T>) from a GUID (used when loading scenes). T is the referenced type; load returns the reference. Registering again for the same T replaces it

### Functions, constants, type aliases and macros

- `bool read_bool( const void* value ) noexcept` — --- Reading and writing numbers (bool, integers, floating point, enums, entities; size decides the width) ---
- `void write_bool( void* value, bool b ) noexcept` — Writes a boolean
- `i64 read_signed( const type_info& type, const void* value ) noexcept` — Reads a signed integer (width depends on the type)
- `void write_signed( const type_info& type, void* value, i64 v ) noexcept` — Writes a signed integer
- `u64 read_unsigned( const type_info& type, const void* value ) noexcept` — Reads an unsigned integer
- `void write_unsigned( const type_info& type, void* value, u64 v ) noexcept` — Writes an unsigned integer
- `double read_floating( const type_info& type, const void* value ) noexcept` — Reads a floating-point value
- `void write_floating( const type_info& type, void* value, double v ) noexcept` — Writes a floating-point value
- `bool fits( const type_info& type, i64 v ) noexcept` — Whether v fits in the integer type (signed_integer / unsigned_integer)
- `bool fits( const type_info& type, u64 v ) noexcept` — v is within the range of the type
- `i64 read_enum( const type_info& type, const void* value ) noexcept` — enumeration is read and written by the values of enumerators (width and signedness follow the underlying type)
- `void write_enum( const type_info& type, void* value, i64 v ) noexcept` — Writes an enum value
- `u32 read_entity( const void* value ) noexcept` — Reads an entity number
- `void write_entity( void* value, u32 v ) noexcept` — Writes an entity number
- `template <auto Member> struct_builder<T>& struct_builder<T>::field( std::string_view name )` — Adds a member as a field
- `template <class T> type_info& type_registry::describe()` — Type information for T (created on first use)
- `template <class T> type_info& type_registry::describe_scalar()` — Built-in types (bool, integers, floating point, string, vec, quat, guid)
- `template <class T> type_info& type_registry::describe_optional()` — Type information for std::optional<T>
- `template <class T> type_info& type_registry::describe_array()` — Type information for std::vector<T>
- `template <class T> type_info& type_registry::describe_variant()` — Type information for std::variant
- `template <class T> type_info& type_registry::describe_asset()` — Type information for asset references

<a id="ne-core-result-h"></a>

## `ne/core/result.h`

result<T>, which holds either a success value or a failure (error) (a replacement for std::expected).

### `ne::error`(struct)

```cpp
struct error
```

Description of a failure. code holds the original error code such as an HRESULT

- `std::string message` — Description of the failure (in Japanese; a sentence that can be shown to people as is)
- `i32 code = 0` — The original error code (such as an OS HRESULT; 0 if none)

### `ne::result`(class template)

```cpp
template <class T> class [[nodiscard]] result
```

Holds either a success value or an error on failure (equivalent to C++23 std::expected; implemented here because ne uses C++20).

- T is an object type that is not a reference, an array, const / volatile qualified, or ne::error itself (success without a value is result<void>)
- Call value() / operator* / operator-> only on success and error() only on failure. Calling them the other way is a usage error: regardless of build type, it is logged and execution stops (value() also logs the failure)
- value_or( default ): the default on failure

- `result( T success )` — Creates from a success value
- `result( ne::error failure )` — Creates from a failure
- `template <class U> requires( std::is_convertible_v<U &&, T> && !std::is_same_v<std::remove_cvref_t<U>, T> && !std::is_same_v<std::remove_cvref_t<U>, ne::error> ) result( U&& success ) : m_state( std::in_place_index<0>, std::forward<U>( success ) )` — A value convertible to T (e.g. std::unique_ptr<derived> → result<std::unique_ptr<base>>)
- `bool has_value() const noexcept` — Succeeded
- `explicit operator bool() const noexcept` — Succeeded
- `T& value() &` — Success value
- `const T& value() const&` — Success value
- `T&& value() &&` — Success value (moved)
- `template <class U> T value_or( U&& fallback ) const&` — Success value, or fallback on failure
- `template <class U> T value_or( U&& fallback ) &&` — Success value, or fallback on failure (moved)
- `T* operator->()` — Member of the success value
- `const T* operator->() const` — Member of the success value
- `T& operator*() &` — Success value
- `const T& operator*() const&` — Success value
- `const ne::error& error() const` — Description of the failure

### `ne::result`(class)

```cpp
template <> class [[nodiscard]] result<void>
```

result without a value (only success or failure)

- `result() = default` — Creates a success
- `result( ne::error failure )` — Creates from a failure
- `bool has_value() const noexcept` — Succeeded
- `explicit operator bool() const noexcept` — Succeeded
- `const ne::error& error() const` — Description of the failure

### Functions, constants, type aliases and macros

- `inline ne::error make_error( std::string message, i32 code = 0 )` — Creates an error

<a id="ne-core-string_map-h"></a>

## `ne/core/string_map.h`

A table keyed by strings (holds std::string and can be looked up with std::string_view without making a new string). Used by the editor's indexes (asset list rows, localization keys, usage counts) and by the render graph's table of resources that persist across frames.

```cpp
string_map<std::size_t> index;
index.find( std::string_view( "screen.title" ) );
```

### `ne::string_hash`(struct)

```cpp
struct string_hash
```

Hash usable with both std::string and std::string_view

- `using is_transparent = void` — Mark that enables transparent comparison
- `std::size_t operator()( std::string_view s ) const noexcept` — Hash value

### Functions, constants, type aliases and macros

- `template<typename T> using string_map = std::unordered_map<std::string, T, string_hash, std::equal_to<>>` — A string-keyed map (also looked up with std::string_view)

<a id="ne-core-types-h"></a>

## `ne/core/types.h`

Aliases for basic types (u8, u32, i64, ...) and non_copyable, a base class that can be neither copied nor moved.

### `ne::non_copyable`(class)

```cpp
class non_copyable
```

Base class that forbids copying and moving

### Functions, constants, type aliases and macros

- `using u8 = std::uint8_t` — Unsigned 8-bit integer
- `using u16 = std::uint16_t` — Unsigned 16-bit integer
- `using u32 = std::uint32_t` — Unsigned 32-bit integer
- `using u64 = std::uint64_t` — Unsigned 64-bit integer
- `using i8 = std::int8_t` — Signed 8-bit integer
- `using i16 = std::int16_t` — Signed 16-bit integer
- `using i32 = std::int32_t` — Signed 32-bit integer
- `using i64 = std::int64_t` — Signed 64-bit integer
- `inline constexpr bool is_debug_build = true` — Debug build (NE_DEBUG)

<a id="ne-core-utf8-h"></a>

## `ne/core/utf8.h`

UTF-8 conversion. Strings in ne are UTF-8 (std::string); convert to wide only when passing to OS APIs.

- utf8_to_utf16 / utf16_to_utf8: UTF-8 and UTF-16
- utf8_to_wide / wide_to_utf8: UTF-8 and wchar_t strings (UTF-16 on Windows, UTF-32 elsewhere)
- path_to_utf8 / path_to_generic_utf8 / utf8_to_path: std::filesystem::path and UTF-8. Converting path with std::string (string(), path(std::string)) uses ANSI on Windows, so use these instead

Invalid sequences become U+FFFD. For UTF-8 this follows the replacement recommended by Unicode (one per correctly started sequence up to the broken point). The implementation is the same on every OS, so the results are too.

### Functions, constants, type aliases and macros

- `std::u16string utf8_to_utf16( std::string_view utf8 )` — Converts UTF-8 to UTF-16
- `std::string utf16_to_utf8( std::u16string_view utf16 )` — Converts UTF-16 to UTF-8
- `std::wstring utf8_to_wide( std::string_view utf8 )` — Converts UTF-8 to a wchar_t string (for Windows APIs)
- `std::string wide_to_utf8( std::wstring_view wide )` — Converts a wchar_t string to UTF-8
- `std::string path_to_utf8( const std::filesystem::path& path )` — Converts path to a UTF-8 string (OS separator; \ on Windows)
- `std::string path_to_generic_utf8( const std::filesystem::path& path )` — Converts path to a UTF-8 string (separator is /)
- `std::filesystem::path utf8_to_path( std::string_view utf8 )` — Converts a UTF-8 string to a path
