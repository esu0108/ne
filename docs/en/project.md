# project — Projects and builds (ne_project)

Creating, building and launching game projects. Used by the launcher (`ne_launcher`). The library is `ne_project`.

- `project.h`: creates a new project from the template (`tools/project/templates/game/`) and inspects project folders.
- `build.h`: configures and builds with CMake, then launches the game or the editor (Windows only).
- `ide.h`: opens a project folder in an IDE (Windows only).
- `icon.h`: creates the game icon (`icon/app.ico`) and embeds it in the executable.
- `recent.h`: the list of recently opened projects.

## Headers

- [`ne/project/build.h`](#ne-project-build-h) — Building and launching projects
- [`ne/project/icon.h`](#ne-project-icon-h) — Game icons (.ico)
- [`ne/project/ide.h`](#ne-project-ide-h) — Opens projects in an IDE
- [`ne/project/messages.h`](#ne-project-messages-h) — Messages ne_project shows to people (English and Japanese)
- [`ne/project/project.h`](#ne-project-project-h) — Game projects (creating and opening)
- [`ne/project/recent.h`](#ne-project-recent-h) — Recently opened projects

<a id="ne-project-build-h"></a>

## `ne/project/build.h`

Building and launching projects (Windows only).

build(): finds Visual Studio (vswhere) and runs cmake --preset <preset> -B <build_folder()> and cmake --build <build_folder()> in the developer environment (vcvars64.bat). Output is received line by line or streamed straight to the console. Can be stopped. The executable to launch is the one CMake writes out (ne_project_executable() in the template CMakeLists.txt; executable_path()). There are two executables, game and editor (executable_kind). background_build runs the build (and launch) on another thread.

### `ne::project::configuration`(enum)

```cpp
enum class configuration
```

Build configuration

- `debug` — Debug (no optimization)
- `release` — Release (optimized)

### `ne::project::executable_kind`(enum)

```cpp
enum class executable_kind
```

Kind of executable to launch (game or editor)

- `game` — ne_project_executable( <target> )
- `editor` — ne_project_executable( <target> EDITOR )

### `ne::project::line_splitter`(class)

```cpp
class line_splitter
```

Splits arriving bytes into lines and passes them to sink (split at \n or \r\n; lines arriving in pieces are joined; the last line on flush())

- `explicit line_splitter( output_sink sink )` — Creates it with a function that receives lines
- `void feed( std::string_view bytes )` — Appends arriving bytes (passes complete lines to sink)
- `void flush()` — Passes the remaining last line

### `ne::project::line_kind`(enum)

```cpp
enum class line_kind
```

Kind of a build output line (the launcher colors and counts them). Recognizes MSVC, clang, CMake and ninja formats

- `normal` — Ordinary line
- `note` — background_build separator (starts with ---)
- `warning` — A warning line (contains ": warning" or "CMake Warning")
- `error` — 「: error」「: fatal error」「CMake Error」「FAILED:」

### `ne::project::build_progress`(struct)

```cpp
struct build_progress
```

ninja progress (leading [done/total])

- `u32 done = 0` — Number done
- `u32 total = 0` — Total number
- `float fraction() const noexcept` — Fraction done (0–1; 0 if total is 0)

### `ne::project::build_options`(struct)

```cpp
struct build_options
```

Build settings (folder, configuration, what to launch)

- `output_sink output` — Function that receives output lines (if empty, output goes straight to this process's console)
- `std::stop_token stop` — Stopping ends cmake, and build() returns a "stopped" error

### `ne::project::background_build`(class)

```cpp
class background_build final : non_copyable
```

Runs the build (and, on success, launch) on another thread (launcher and editor). Output lines accumulate and are collected with take_output(). A final result line ("built", failure reason, ...) is appended before finished() becomes true. Destroying it stops and waits

- `background_build( project_info target, configuration config, const messages& texts, std::optional<executable_kind> after = std::nullopt )` — texts: language of the lines added to the output and of error text. after: the executable to launch when the build succeeds (launch(); does not wait). If none, only builds
- `void stop()` — Stops (finished() becomes true a little later)
- `bool finished() const noexcept` — The build (and launch) has finished
- `bool succeeded() const noexcept` — Succeeded (meaningful after finished())
- `std::vector<std::string> take_output()` — Output lines that arrived since they were last taken

### Functions, constants, type aliases and macros

- `std::string_view preset_name( configuration config ) noexcept` — windows-debug / windows-release (template CMakePresets.json)
- `std::filesystem::path build_folder( const project_info& info, configuration config )` — Build folder (<project folder>/out/build/<preset>)
- `result<std::filesystem::path> executable_path( const project_info& info, configuration config, executable_kind kind = executable_kind::game, const messages& texts = {} )` — Built executable. Reads <build_folder()>/ne_project/<Debug|Release>/executable.txt (editor_executable.txt for the editor) written by CMake at configure time
- `using output_sink = std::function<void( std::string_view line )>` — Receives one build output line (UTF-8, without newline). Called on the thread that called build()
- `line_kind classify_line( std::string_view line ) noexcept` — Classifies a build output line
- `std::optional<build_progress> parse_progress( std::string_view line ) noexcept` — Reads progress from a line starting with "[n/m]" (none if it does not)
- `result<int> build( const project_info& info, configuration config, const messages& texts, const build_options& options = {} )` — Builds. Returns the cmake exit code (0 on success). An error if it cannot run, for example when Visual Studio is missing. texts is the language of error text. The output language of cl and link follows it too (VSLANG; if Visual Studio does not have that language, an installed one)
- `result<int> run( const project_info& info, configuration config, executable_kind kind = executable_kind::game, const messages& texts = {} )` — Builds, then launches the kind executable and waits for it to end. Returns its exit code (the build's exit code if the build fails)
- `result<void> launch( const std::filesystem::path& executable, const messages& texts = {} )` — Starts the executable and returns without waiting (the launcher opens the game and the editor). Console applications are started without a console window

<a id="ne-project-icon-h"></a>

## `ne/project/icon.h`

Game icon (.ico). Placed at the project's icon/app.ico and embedded in the game executable (ne_add_icon()). Also shown in the launcher's project list.

- Images are image::rgba8 (sRGB color, not premultiplied; resizing etc. in ne/core/image.h)
- Written .ico files hold all icon_sizes. 256 is PNG; smaller ones are 32-bit BMP (Windows convention)
- Reads PNG, JPEG, BMP, TGA, GIF (first frame) and .ico (32-bit BMP or PNG entries)

### Functions, constants, type aliases and macros

- `inline constexpr std::array<u32, 8> icon_sizes = { 16, 20, 24, 32, 40, 48, 64, 256 }` — Sizes put in the icon (pixels)
- `inline constexpr std::string_view icon_file = "icon/app.ico"` — Icon file in the project
- `inline constexpr u32 max_icon_source_size = 8192` — Maximum width and height of an icon image to read (pixels)
- `std::span<const std::byte> default_icon() noexcept` — ne's default icon (tools/icons/ne.ico; embedded in ne_project)
- `result<image::rgba8> decode_image( std::span<const std::byte> data, u32 preferred = 0, const messages& texts = {} )` — Reads an image or .ico (for .ico, the smallest entry at least preferred, or the largest if none; the largest if 0)
- `result<image::rgba8> load_image( const std::filesystem::path& path, u32 preferred = 0, const messages& texts = {} )`
- `result<std::vector<std::byte>> encode_icon( const image::rgba8& source, const messages& texts = {} )` — Builds an .ico from an image (adds transparent margins if not square; shrinking uses image::color_resize())

<a id="ne-project-ide-h"></a>

## `ne/project/ide.h`

Opens a project folder in an IDE (Windows only). Returns as soon as it launches (does not wait).

- Visual Studio: finds the devenv.exe of the newest Visual Studio with C++ tools via vswhere and opens the folder (it reads CMakePresets.json to configure, then can build and debug directly)
- VS Code: Code.exe one level above code (bin\code.cmd) on PATH, otherwise Code.exe in the default locations (per-user, all users). CMakePresets.json is read by the CMake Tools extension

### `ne::project::ide`(enum)

```cpp
enum class ide : u8
```

IDE to open

- `visual_studio` — Visual Studio
- `vscode` — Visual Studio Code

### Functions, constants, type aliases and macros

- `std::string_view ide_name( ide which ) noexcept` — Display name of the IDE (Visual Studio / VS Code)
- `std::wstring quote_argument( std::wstring_view argument )` — Quotes one argument (CommandLineToArgvW rules: inner " becomes \", and \ right before a quote is doubled, so "C:\" does not fail to close)
- `std::wstring ide_command_line( const std::filesystem::path& executable, const std::filesystem::path& folder )` — Command line: "<executable>" "<folder>"
- `result<std::filesystem::path> find_ide( ide which, const messages& texts = {} )` — IDE executable (if not found, an error suggesting how to install or change the setting)
- `result<void> open_in_ide( const project_info& info, ide which, const messages& texts )` — Opens the project folder in the IDE which

<a id="ne-project-messages-h"></a>

## `ne/project/messages.h`

Text that ne_project shows to people (build status lines and errors). Holds a table per language (English and Japanese) and looks up the chosen language. The launcher creates it with the current language and passes it to the library functions. Languages without a table use English (chosen the same way as the launcher's text_catalog).

```cpp
const project::messages texts( "ja" );
texts.format( project::message_id::build_started, name, preset );   // "--- my_game: ビルドします(windows-release)"
```

### `ne::project::message_id`(enum)

```cpp
enum class message_id : u16
```

Kinds of text. "Arguments" in the comments are the values passed to format(), in order

- `build_started` — The line that starts a build (arguments: name, preset; it starts with "---", so classify_line() treats it as a separator line)
- `build_succeeded` — The build succeeded
- `build_failed` — The build failed (argument: exit code)
- `build_stopped` — The build was stopped
- `launched` — Launched the executable (argument: executable name)
- `executable_record_missing` — The executable record is missing (argument: record file)
- `executable_record_empty` — The executable record is empty (argument: record file)
- `executable_missing` — The executable does not exist (argument: executable)
- `launch_failed` — Cannot launch (arguments: executable, error code)
- `vcvars_missing` — vcvars64.bat does not exist (argument: its path)
- `job_failed` — Cannot create a job object (argument: error code)
- `pipe_failed` — Cannot create the output pipe (argument: error code)
- `process_failed` — Cannot start the process (argument: error code)
- `build_windows_only` — Building is Windows-only
- `run_windows_only` — Running is Windows-only
- `launch_windows_only` — Launching is Windows-only
- `program_files_missing` — The environment variable ProgramFiles(x86) is not set
- `vswhere_missing` — vswhere.exe does not exist (Visual Studio is not installed)
- `vswhere_failed` — Cannot run vswhere.exe
- `visual_studio_missing` — No Visual Studio with the C++ tools
- `visual_studio_windows_only` — Finding Visual Studio is Windows-only (argument: the value looked up)
- `vscode_missing` — VS Code is not installed
- `visual_studio_hint` — When Visual Studio is missing, adds that VS Code can also be chosen (argument: the reason it is missing)
- `devenv_missing` — devenv.exe does not exist (argument: its path)
- `ide_launch_failed` — Cannot start the IDE (arguments: IDE name, executable, error code)
- `ide_windows_only` — Opening in an IDE is Windows-only (argument: IDE name)
- `list_separator` — Separator for the list added to unknown-value errors ("・" or ", ")
- `font_missing` — The font does not exist (argument: font file)
- `unknown_module` — Unknown module (arguments: id, list of usable ids)
- `unknown_language` — Unknown language (arguments: tag, list of usable tags)
- `no_language` — No language is chosen for the game
- `invalid_name` — The project name has characters that cannot be used (argument: name)
- `not_folder` — Not a folder (argument: path)
- `folder_not_empty` — The folder is not empty (argument: folder)
- `folder_create_failed` — Cannot create the folder (arguments: folder, reason)
- `file_write_failed` — Cannot write the file (argument: file)
- `font_copy_failed` — Cannot copy the font (arguments: file, reason)
- `not_project` — Not an ne project (arguments: the project.nproj name, folder)
- `invalid_project_name` — The name in project.nproj is not valid (arguments: project.nproj path, the name value)
- `image_unreadable` — Cannot read it as an image
- `image_too_large` — The image is too large (arguments: width, height, limit)
- `image_decode_failed` — Cannot decode the image
- `image_open_failed` — Cannot open the image file (argument: file)
- `image_error_in_file` — Adds the file to an image error (arguments: reason, file)
- `ico_header_broken` — The image header in the .ico is broken
- `ico_format_unsupported` — The image format in the .ico is not supported (argument: bit depth)
- `ico_data_short` — The image data in the .ico is too short
- `ico_directory_broken` — The .ico directory is broken
- `ico_no_image` — The .ico has no readable image
- `icon_image_empty` — The image for the icon is empty
- `icon_png_failed` — Cannot create the icon PNG
- `count` — Number of kinds (sentinel)

### `ne::project::messages`(class)

```cpp
class messages
```

- `static constexpr std::array<std::string_view, 2> languages = { "en", "ja" }`
- `using localized = std::array<std::string_view, languages.size()>` — One text per language (in languages order)
- `messages() = default` — English
- `explicit messages( std::string_view language_tag )` — language_tag is a BCP 47 tag. Looks for a language with a table, shortening the tag from the most specific (ne::language_fallbacks()); English if none
- `std::string_view language() const noexcept` — Language of the chosen table ("en" or "ja")
- `std::size_t column() const noexcept` — The chosen table column (index into languages)
- `std::string_view text( message_id id ) const noexcept`
- `std::string_view choose( const localized& per_language ) const noexcept` — The text in the chosen language
- `template <class... Args> std::string format( message_id id, const Args&... args ) const` — Uses the text as a std::format format string (fills in {})

<a id="ne-project-project-h"></a>

## `ne/project/project.h`

ne game projects (used by the launcher; tests check them without a screen).

- create(): writes the template (tools/project/templates/game; its CMakeLists.txt pulls ne via FetchContent) into a folder. Written files belong to the project (edit freely). Only these are replaced: {{name}}, {{engine}}, {{engine_version}}, {{languages}} (ja, en), {{language_strings}} ("ja", "en"), {{modules}} (physics, nav), lines for chosen extra modules ({{module_includes}}, {{module_list}}, {{module_libraries}}; module_options() below), {{guid:<key>}} (a new GUID per project; the same key gets the same value in every file: matching the template's .nmeta files with scene files that reference them), and template words {{text:<key>}} (such as scene entity names; in the language of the messages passed to create(); the same key gets the same value in every file, so the game code can look entities up by the same names as the scene).
- open(): reads a project folder (one with project.nproj).
- default_engine() etc.: values of the ne that built this ne_project.

Building and launching are in ne/project/build.h, recent projects in ne/project/recent.h, and icons in ne/project/icon.h. The language of text shown to people (errors and build status lines) is chosen by the messages passed to the functions (ne/project/messages.h). The entry points create(), open(), build(), background_build and open_in_ide() always take it. Other functions (such as normalize_modules()) can omit it, which means English.

### `ne::project::engine_git`(struct)

```cpp
struct engine_git
```

How ne is brought in: a published ne (Git URL and version tag), or a local ne folder

- `std::string repository` — URL of ne's Git repository
- `std::string tag` — Version tag

### `ne::project::engine_folder`(struct)

```cpp
struct engine_folder
```

Local ne folder

- `std::filesystem::path folder` — ne folder

### `ne::project::project_desc`(struct)

```cpp
struct project_desc
```

New project settings (name, folder, how ne is brought in, modules)

- `std::string name` — CMake target and executable name (valid_name())
- `engine_source engine` — How ne is brought in
- `std::vector<std::string> languages = { "en" }` — Languages the game supports (tags from the table in ne/core/language_catalog.h; at least one). assets/fonts gets the fonts needed to display them (Noto Sans and any needed CJK fonts), recorded in project.nproj
- `std::vector<std::string> modules` — Extra modules (ids from module_options()). Template code adds the modules, and CMake links their libraries
- `std::filesystem::path icon` — Image used as the game icon (anything ne/project/icon.h can read). ne's default icon if empty. Placed as icon/app.ico

### `ne::project::module_option`(struct)

```cpp
struct module_option
```

Selectable extra modules (in table order; the template uses this order too)

- `std::string_view id` — "physics", etc. (recorded in project.nproj)
- `std::string_view header` — Header the template game.cpp includes
- `std::string_view type` — What is added to runtime_desc::modules (ne::app::physics_module)
- `std::string_view library` — CMake target the game links (to use its headers)
- `std::string_view comment` — Description attached to the template line
- `std::string_view requires_module` — Ids of modules also required (empty if none)

### `ne::project::template_file`(struct)

```cpp
struct template_file
```

Template file (embedded in the exe; path is relative to the template folder)

- `std::string_view path` — Path relative to the template folder
- `std::string_view data` — File content

### `ne::project::template_guids`(class)

```cpp
class template_guids
```

Values of template {{guid:<key>}}. While creating one project, the same key gets the same GUID (created for a new key)

- `std::string_view get( std::string_view key )` — GUID for a key (created for a new key)

### `ne::project::project_info`(struct)

```cpp
struct project_info
```

Information about an opened project

- `std::filesystem::path folder` — Project folder
- `std::string name` — Project name
- `std::string engine_version` — ne version at creation
- `std::vector<std::string> languages` — Languages the game supports (chosen at creation)
- `std::vector<std::string> modules` — Extra modules (chosen at creation; empty if none)
- `std::filesystem::path icon` — icon/app.ico (empty if none; projects created before icons existed)

### Functions, constants, type aliases and macros

- `using engine_source = std::variant<engine_git, engine_folder>` — How ne is brought in (Git or folder)
- `std::span<const module_option> module_options() noexcept` — List of selectable extra modules (animation, physics, ...)
- `const module_option* find_module_option( std::string_view id ) noexcept` — Finds an extra module by id (nullptr if absent)
- `result<std::vector<std::string>> normalize_modules( std::span<const std::string> modules, const messages& texts = {} )` — Sorts into table order, removes duplicates and adds required ones. Unknown ids are errors (empty is fine)
- `bool valid_name( std::string_view name ) noexcept` — Usable as a project name (starts with a letter; only letters, digits, _ and -)
- `result<std::vector<std::string>> normalize_languages( std::span<const std::string> languages, const messages& texts = {} )` — Validates languages and normalizes them to table spelling ("zh-hans" → "zh-Hans"; duplicates removed). Empty or unknown languages are errors
- `result<void> create( const std::filesystem::path& folder, const project_desc& desc, std::string_view engine_version, const std::filesystem::path& fonts, const messages& texts )` — Writes the template, copies the fonts needed for desc.languages from fonts (a folder with font files) to assets/fonts, and writes the icon (desc.icon) to icon/app.ico. The folder must be absent or empty (created if absent). Fails without writing anything if it is not empty, languages are invalid, fonts are missing, or the icon image cannot be read
- `std::span<const template_file> templates() noexcept` — List of template files
- `std::string render_template( std::string_view text, const project_desc& desc, std::string_view engine_version, template_guids& guids, const messages& texts )` — Replaces {{name}} etc. (unknown {{…}} are left as is). Template words {{text:<key>}} use the language of texts
- `inline constexpr std::string_view project_file_name = "project.nproj"` — Project file name
- `result<project_info> open( const std::filesystem::path& folder, const messages& texts )`
- `engine_source default_engine()` — The ne that built this ne_project (values decided by CMake; installation.cpp). With NE_PROJECT_GIT_REPOSITORY, that URL and version tag; otherwise the ne folder
- `std::string_view engine_version() noexcept` — This ne's version

<a id="ne-project-recent-h"></a>

## `ne/project/recent.h`

Recently opened projects (the launcher's list).

### Functions, constants, type aliases and macros

- `inline constexpr std::size_t recent_limit = 10` — Folders of recently opened projects (newest first; no duplicates; at most recent_limit). The file is UTF-8, one per line
- `std::vector<std::filesystem::path> load_recent( const std::filesystem::path& file )` — Reads the list of recently opened projects (empty if missing or unreadable)
- `result<void> save_recent( const std::filesystem::path& file, std::span<const std::filesystem::path> folders )` — Writes the recent project list
- `std::vector<std::filesystem::path> add_recent( std::span<const std::filesystem::path> folders, const std::filesystem::path& folder )` — Moves folder to the top of the list (moves it forward if present)
