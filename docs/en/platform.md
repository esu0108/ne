# platform — OS (windows, input, file dialogs)

The parts that touch the OS (Windows / Win32): windows, keyboard, mouse and gamepad input, the clipboard, and file dialogs.

- **Startup**: `platform::initialize()` prepares the whole process, and the main thread processes window messages (`platform.h`).
- **Windows**: create with `platform::window`, which handles size, minimizing, close requests, IME and the cursor (`window.h`). Hit testing for custom-drawn title bars is in `title_bar.h`.
- **Input**: `input_state` is a copy of one frame of input (`input.h`). Games query named actions (`input_map.h`; files are `.ninput`).
- When used from an application, `app::run()` handles message processing and thread routing. Game code only needs to read the input in `frame_context`.

## Headers

- [`ne/platform/clipboard.h`](#ne-platform-clipboard-h) — Clipboard (text only)
- [`ne/platform/file_dialog.h`](#ne-platform-file_dialog-h) — File dialogs and showing files in Explorer
- [`ne/platform/gamepad.h`](#ne-platform-gamepad-h) — Gamepads (XInput)
- [`ne/platform/input.h`](#ne-platform-input-h) — Keyboard, mouse and gamepad input
- [`ne/platform/input_map.h`](#ne-platform-input_map-h) — Input bindings (actions)
- [`ne/platform/platform.h`](#ne-platform-platform-h) — Process initialization and window message handling
- [`ne/platform/title_bar.h`](#ne-platform-title_bar-h) — Hit testing for custom-drawn title bars
- [`ne/platform/window.h`](#ne-platform-window-h) — Windows

<a id="ne-platform-clipboard-h"></a>

## `ne/platform/clipboard.h`

OS clipboard (text only, UTF-8). Callable from threads other than the main thread (opens the clipboard only briefly)

### Functions, constants, type aliases and macros

- `std::string clipboard_text()` — String on the clipboard (UTF-8; empty if there is no text)
- `bool set_clipboard_text( std::string_view utf8 )` — Writes a string to the clipboard (false on failure, e.g. another application has it open)

<a id="ne-platform-file_dialog-h"></a>

## `ne/platform/file_dialog.h`

OS file and folder picker dialogs (the Windows "Open" dialog) and showing files in Explorer. Blocks the calling thread until a choice is made (called from the game thread, frames stop meanwhile; meant for tools).

### `ne::platform::file_filter`(struct)

```cpp
struct file_filter
```

File type filter (UTF-8). patterns are wildcards separated by ; ("*.png;*.jpg")

- `std::string_view name` — Display name ("Images", etc.)
- `std::string_view patterns` — Wildcards (separated by ;)

### Functions, constants, type aliases and macros

- `std::optional<std::filesystem::path> choose_folder( std::string_view title, const std::filesystem::path& start = {} )` — Picks a folder. title is the dialog title (UTF-8); start is the initial folder (empty lets the OS decide). Empty on cancel
- `std::optional<std::filesystem::path> choose_file( std::string_view title, std::span<const file_filter> filters, const std::filesystem::path& start = {} )` — Picks one file to open. The first entry of filters is selected initially (empty means all files). Empty on cancel
- `std::vector<std::filesystem::path> choose_files( std::string_view title, std::span<const file_filter> filters, const std::filesystem::path& start = {} )` — Picks several files to open (Ctrl / Shift+click). Empty on cancel
- `bool reveal_in_explorer( const std::filesystem::path& file )` — Opens the folder containing file in Explorer and selects file (non-blocking). file may be relative or contain "/". false if it cannot be opened (reason logged)

<a id="ne-platform-gamepad-h"></a>

## `ne/platform/gamepad.h`

Gamepads (XInput).

XInput can only be polled, so reading is decoupled from the message loop and frame loop to avoid waking applications that sleep waiting for messages (the editor and tools):

- A dedicated thread reads at a fixed interval with a waitable timer only while enabled and a gamepad is connected. Otherwise (disabled or nothing connected) it sleeps doing nothing.
- Connection and disconnection are learned from WM_DEVICECHANGE (reported by window), and only connected indices are read (polling unconnected indices is expensive).
- Writes to gamepad_accumulator only when the state changes and wakes the window set with set_wake_window() (window::wake()).
- Vibration is set_vibration(). With a duration, the reading thread stops it after that time.

read() is called from the game thread; other calls from any thread.

### `ne::platform::gamepad_desc`(struct)

```cpp
struct gamepad_desc
```

Gamepad reading settings

- `bool enabled = true` — Tools can keep it false and enable it only when needed
- `std::chrono::microseconds interval{ 4000 }` — Interval for reading gamepads (while connected)
- `float left_stick_deadzone = 7849.0f / 32767.0f` — Left stick dead zone (0–1; the default is the XInput recommended value)
- `float right_stick_deadzone = 8689.0f / 32767.0f` — Right stick dead zone (0–1; the default is the XInput recommended value)
- `float trigger_threshold = 30.0f / 255.0f` — Trigger dead zone (0–1; presses shallower than this become 0)

### `ne::platform::gamepad_service`(class)

```cpp
class gamepad_service final : non_copyable
```

Reads gamepads (XInput) on a separate thread and accumulates the state

- `static result<std::unique_ptr<gamepad_service>> create( const gamepad_desc& desc = {} )` — Creates the reading thread and starts reading
- `gamepad_states read()` — State since the previous read() (pressed and released buttons include everything in between)
- `void set_enabled( bool on )` — Stops or starts reading
- `bool enabled() const noexcept` — Reading
- `void set_interval( std::chrono::microseconds interval )` — Changes the reading interval
- `u32 connected_mask() const noexcept` — Bits of connected gamepad indices (bit i set means index i is connected)
- `void set_vibration( u32 index, float low, float high, std::chrono::milliseconds duration = {} )` — Vibration. low is the strength of the left (low-frequency, heavy) motor and high of the right (high-frequency, light) motor (0..1). A duration of 0 continues until stop_vibration()
- `void stop_vibration( u32 index )` — Stops vibration
- `void set_wake_window( window* target )` — Window to wake when the state changes (nullptr to stop). Set it to nullptr or destroy this service before the window

#### `impl`(struct)

```cpp
struct impl
```

Implementation (only inside engine/src/platform)

<a id="ne-platform-input-h"></a>

## `ne/platform/input.h`

Keyboard, mouse and gamepad input (the OS-independent part).

The window (main thread) writes messages into input_accumulator, and the game thread takes them out as input_state with read() at the start of each frame. Held keys and buttons remain after reading; presses, movement, wheel and button events are cleared on every read (they cover the time since the previous read()).

Gamepads are read by platform::gamepad_service (ne/platform/gamepad.h), which writes into gamepad_accumulator.

Text input (used by ui::text_field) puts keys, including auto-repeat, and typed characters (including strings committed by the IME) into text_events in the order they happened. The string being composed in the IME is composition (the current state).

Files dropped from Explorer (only for windows with window_desc::accept_files) are in file_drops (since the previous read()).

### `ne::platform::key`(enum)

```cpp
enum class key : u8
```

Keys. Values match Win32 virtual key codes (letters and digits are ASCII uppercase letters and digits)

- `backspace` — Backspace key
- `tab` — Tab key
- `enter` — Enter key
- `shift` — Shift key
- `control` — Ctrl key
- `alt` — Alt key
- `escape` — Esc key
- `space` — Space key
- `page_up` — Page Up key
- `page_down` — Page Down key
- `end` — End key
- `home` — Home key
- `left` — ← key
- `up` — ↑ key
- `right` — → key
- `down` — ↓ key
- `delete_key` — Delete key
- `apps` — Application key (context menu)
- `digit_0` — Digit 0 key
- `digit_1` — Digit 1 key
- `digit_2` — Digit 2 key
- `digit_3` — Digit 3 key
- `digit_4` — Digit 4 key
- `digit_5` — Digit 5 key
- `digit_6` — Digit 6 key
- `digit_7` — Digit 7 key
- `digit_8` — Digit 8 key
- `digit_9` — Digit 9 key
- `a` — A key
- `b` — B key
- `c` — C key
- `d` — D key
- `e` — E key
- `f` — F key
- `g` — G key
- `h` — H key
- `i` — I key
- `j` — J key
- `k` — K key
- `l` — L key
- `m` — M key
- `n` — N key
- `o` — O key
- `p` — P key
- `q` — Q key
- `r` — R key
- `s` — S key
- `t` — T key
- `u` — U key
- `v` — V key
- `w` — W key
- `x` — X key
- `y` — Y key
- `z` — Z key
- `f1` — F1 key
- `f2` — F2 key
- `f3` — F3 key
- `f4` — F4 key
- `f5` — F5 key
- `f6` — F6 key
- `f7` — F7 key
- `f8` — F8 key
- `f9` — F9 key
- `f10` — F10 key
- `f11` — F11 key
- `f12` — F12 key

### `ne::platform::mouse_button`(enum)

```cpp
enum class mouse_button : u8
```

Mouse buttons

- `left` — Left button
- `right` — Right button
- `middle` — Middle button

### `ne::platform::cursor_shape`(enum)

```cpp
enum class cursor_shape : u8
```

Mouse cursor shape (window::set_cursor())

- `arrow` — Arrow
- `hand` — Hand (something clickable)
- `text` — I-beam (text input)
- `move` — Move (four-way arrow)
- `resize_horizontal` — Resize horizontally
- `resize_vertical` — Resize vertically
- `resize_diagonal` — Diagonal double arrow: top left and bottom right (the bottom-right corner of a window)
- `resize_antidiagonal` — Diagonal double arrow: top right and bottom left
- `not_allowed` — Not allowed (a prohibition mark)
- `hidden` — Hide the cursor

### `ne::platform::pointer_event`(struct)

```cpp
struct pointer_event
```

Button press and release events (in order; position is the cursor at that time). Passed in order so even fast clicks do not mix up the press and release positions

- `mouse_button button = mouse_button::left` — Button
- `bool down = false` — Pressed (false means released)
- `glm::vec2 position = glm::vec2( 0.0f )` — Cursor position at that time (physical pixels)

### `ne::platform::text_event`(struct)

```cpp
struct text_event
```

Text input event (in order)

#### `kind`(enum)

```cpp
enum class kind : u8
```

Event kind (text or key)

- `text` — Typed text (UTF-8; no control characters; a string committed by the IME is one event)
- `key` — A key was pressed (each auto-repeat counts once too)

- `kind type = kind::text` — Event kind (text or key)
- `key pressed_key = key::backspace` — For key (virtual key code; some have no name in key)
- `bool shift = false` — Shift was held
- `bool control = false` — Ctrl was held
- `bool alt = false` — Alt was held (used for menu bar access keys)
- `std::string text` — Typed text (UTF-8)

### `ne::platform::file_drop`(struct)

```cpp
struct file_drop
```

Files and folders dropped from Explorer (one drop)

- `std::vector<std::filesystem::path> paths` — Paths of the dropped files and folders
- `glm::vec2 position = glm::vec2( 0.0f )` — Drop position (physical pixels inside the window)

### `ne::platform::ime_composition`(struct)

```cpp
struct ime_composition
```

String being composed in the IME (UTF-8). Positions are bytes

- `std::string text` — String being composed
- `u32 caret = 0` — Caret position within the composition string (bytes)
- `u32 target_begin = 0` — Start of the target clause in the composition (bytes; the range drawn with a thick underline)
- `u32 target_end = 0` — End of the conversion target (bytes)
- `bool active() const noexcept` — Composing

### `ne::platform::input_state`(struct)

```cpp
struct input_state
```

One frame of input (a copy of keys, mouse, text, IME and drops)

- `std::bitset<key_count> keys_down` — Held keys
- `std::bitset<key_count> keys_pressed` — Keys pressed since the last read()
- `std::bitset<mouse_button_count> buttons_down` — Held mouse buttons
- `std::bitset<mouse_button_count> buttons_pressed` — Mouse buttons pressed this frame
- `glm::vec2 mouse_delta = glm::vec2( 0.0f )` — Mouse movement (Raw Input counts; right and down are positive)
- `float wheel = 0.0f` — Vertical wheel rotation (notches; rolling away is positive)
- `float wheel_horizontal = 0.0f` — Horizontal wheel rotation (notches; right is positive)
- `glm::vec2 cursor = glm::vec2( -1.0f )` — Cursor position (physical pixels inside the window; origin top-left)
- `bool cursor_inside = false` — Whether the cursor is inside the window (true outside while a button is held)
- `std::vector<pointer_event> pointer_events` — Mouse button events since the last read() (in order)
- `std::vector<text_event> text_events` — Character input since the last read() (in order)
- `std::vector<file_drop> file_drops` — File drops since the previous read()
- `ime_composition composition` — The current IME composition string (empty if not composing)
- `float double_click_time = 0.5f` — Double click: limits on the time until the second press and on the position difference from the first (each axis, physical pixels). The window fills them from OS settings (GetDoubleClickTime, half of SM_CXDOUBLECLK). Defaults match Windows defaults
- `float double_click_distance = 2.0f` — Distance treated as a double click (logical pixels)
- `bool down( key k ) const noexcept` — The key is held
- `bool pressed( key k ) const noexcept` — The key was pressed this frame
- `bool down( mouse_button b ) const noexcept` — The mouse button is held
- `bool pressed( mouse_button b ) const noexcept` — The mouse button was pressed this frame

### `ne::platform::input_accumulator`(class)

```cpp
class input_accumulator final : non_copyable
```

Accumulates input. Writing (main thread) and read() (another thread) may be called concurrently

- `void key_changed( u8 virtual_key, bool is_down )` — A key was pressed or released (main thread)
- `void button_changed( mouse_button button, bool is_down )` — A mouse button was pressed or released (the position is the current cursor)
- `void button_changed( mouse_button button, bool is_down, glm::vec2 position )` — A mouse button was pressed or released
- `void mouse_moved( glm::vec2 delta )` — The mouse moved (raw movement)
- `void wheel_rotated( float notches )` — The wheel rotated (notches)
- `void wheel_rotated_horizontal( float notches )` — The horizontal wheel rotated (notches)
- `void cursor_moved( glm::vec2 position )` — The cursor moved (client coordinates)
- `void cursor_left()` — The cursor left the window (while no button is pressed)
- `void text_typed( std::string_view utf8 )` — Text input: typed characters and committed strings
- `void key_typed( u8 virtual_key, bool shift, bool control, bool alt = false )` — A key was pressed (including auto-repeat)
- `void composition_changed( const ime_composition& composition )` — The IME composition string changed (empty means composition ended)
- `void set_double_click( float seconds, float distance )` — Sets the time and position difference that count as a double click (OS settings)
- `void files_dropped( file_drop drop )` — Files were dropped from Explorer
- `void release_all()` — On focus loss: treat held keys and buttons as released (no release notification arrives)
- `void release_buttons()` — On mouse capture loss: treat only buttons as released
- `input_state read()` — Takes out the input since the last call
- `void wake()` — Wakes a wait() for events without input (size changes, close requests, etc.)
- `bool wait( std::chrono::milliseconds timeout )` — Waits (up to timeout) until there is input or wake() after the previous read(). true if there was (may return without waiting)
- `void forward_wake( input_accumulator* other ) noexcept` — Also wakes other on input or wake() (input in a tool window wakes the game thread waiting on the main window). other must outlive this

### `ne::platform::gamepad_button`(enum)

```cpp
enum class gamepad_button : u16
```

Buttons (values are the same bits as XInput)

- `dpad_up` — D-pad up button
- `dpad_down` — D-pad down button
- `dpad_left` — D-pad left button
- `dpad_right` — D-pad right button
- `start` — START button
- `back` — BACK button
- `left_thumb` — Left stick press button
- `right_thumb` — Right stick press button
- `left_shoulder` — LB button
- `right_shoulder` — RB button
- `a` — A button
- `b` — B button
- `x` — X button
- `y` — Y button

### `ne::platform::gamepad_reading`(struct)

```cpp
struct gamepad_reading
```

State at a point in time (dead zones removed and normalized to 0..1). Sticks are positive to the right and up

- `bool connected = false` — Connected
- `u16 buttons = 0` — Bits of held buttons
- `glm::vec2 left_stick = glm::vec2( 0.0f )` — Left stick (-1..1)
- `glm::vec2 right_stick = glm::vec2( 0.0f )` — Right stick (-1..1)
- `float left_trigger = 0.0f` — Left trigger (0..1)
- `float right_trigger = 0.0f` — Right trigger (0..1)

### `ne::platform::gamepad_state`(struct)

```cpp
struct gamepad_state : gamepad_reading
```

Gamepad state read on the game thread (including pressed and released buttons)

- `u16 pressed_buttons = 0` — Bits of buttons pressed since the last read()
- `u16 released_buttons = 0` — Bits of buttons released since the last read()
- `bool down( gamepad_button b ) const noexcept` — The button is held
- `bool pressed( gamepad_button b ) const noexcept` — The button was pressed this frame
- `bool released( gamepad_button b ) const noexcept` — The button was released this frame

### `ne::platform::gamepad_accumulator`(class)

```cpp
class gamepad_accumulator final : non_copyable
```

Accumulates gamepad state. Writing (reading thread) and read() (game thread) may be called concurrently

- `void set( u32 index, const gamepad_reading& reading )` — Writes the current state of gamepad index
- `gamepad_states read()` — Reads the accumulated state and clears pressed and released

### Functions, constants, type aliases and macros

- `inline constexpr u32 key_count = 256` — Number of keys
- `inline constexpr u32 mouse_button_count = 3` — Number of mouse buttons
- `inline constexpr u32 max_gamepads = 4` — Maximum number of gamepads
- `using gamepad_states = std::array<gamepad_state, max_gamepads>` — State of all gamepads
- `glm::vec2 apply_stick_deadzone( glm::vec2 raw, float deadzone ) noexcept` — Stick dead zone: 0 if the length is at most deadzone; beyond that, stretched to 0..1 (direction kept)
- `float apply_trigger_threshold( float raw, float threshold ) noexcept` — Trigger dead zone: 0 at or below threshold; above, stretched to 0..1

<a id="ne-platform-input_map-h"></a>

## `ne/platform/input_map.h`

Input bindings (actions). Keys, mouse and gamepad inputs are bound to names such as "menu" and "move", and the game queries by name.

```cpp
platform::input_actions actions;
actions.set_bindings( platform::parse_input_map( text, "game.ninput" ).bindings );   // from a file (.ninput)
actions.bind( "jump", "pad.a" );                                                     // from code (same syntax as a line)
actions.update( input, gamepads );    // every frame
if( actions.pressed( "jump" ) ) …     // pressed, released, held
glm::vec2 move = actions.axis2( "move" );
```

A file (.ninput) has one binding per line: <action> <input> [<modifier> ...]. From # to the end of the line is a comment.

```cpp
Inputs: key.<name> (a..z, digit_0..9, f1..f12, space, enter, escape, tab, shift, control, alt, backspace, left, right, up, down,
      page_up, page_down, home, end, delete), mouse.left, right, middle (buttons), mouse.delta (movement; right and down are positive),
      mouse.wheel (away is positive), pad.<button> (a, b, x, y, start, back, left_shoulder, right_shoulder, left_thumb, right_thumb,
      dpad_up, dpad_down, dpad_left, dpad_right), pad.left_stick, pad.right_stick (right and up are positive), pad.left_trigger, pad.right_trigger (0..1)
Modifiers: +x, -x, +y, -y (which axis of a 2-axis value to add to; for 2-value inputs, the component used), +, - (direction), scale=<number> (multiplier)
```

Rules:

- Held: any button is held or an axis input has magnitude 0.5 or more. pressed() / released() compare with the previous frame (pressing and releasing a button within one frame still makes pressed() true)
- axis() / axis2(): bindings are summed. Contributions from keys, buttons, sticks and triggers are clamped to -1..1 (2-axis values to length 1, so diagonals are not faster); mouse contributions (movement, wheel) are added as is (clamping would prevent fast movement)
- To use a single-value input (key, trigger, wheel) with axis2(), write +x or similar (without it, it adds to x). To use a two-value input (stick, mouse movement) with axis(), pick the component with +x / +y (default x)
- By default all gamepads are combined. set_gamepad( index ) restricts to one
- Querying an unknown action gives not held / 0

### `ne::platform::input_kind`(enum)

```cpp
enum class input_kind : u8
```

Kind of input bound to an action

- `key` — Key
- `mouse_button` — Mouse buttons
- `mouse_delta` — Mouse movement
- `mouse_wheel` — Mouse wheel
- `pad_button` — Gamepad button
- `pad_left_stick` — Left stick
- `pad_right_stick` — Right stick
- `pad_left_trigger` — Left trigger
- `pad_right_trigger` — Right trigger

### `ne::platform::input_binding`(struct)

```cpp
struct input_binding
```

One input binding for an action (one line of .ninput)

- `std::string action` — Action name
- `input_kind kind = input_kind::key` — Input kind
- `u16 code = 0` — Value of key, mouse_button or gamepad_button
- `int component = -1` — Which of the two axis values to use (0 is x, 1 is y, -1 means not written)
- `float sign = 1.0f` — Direction added to the axis (1 or -1)
- `float scale = 1.0f` — Multiplier applied to the axis
- `u32 line = 0` — Line number in the file

### `ne::platform::input_map_parse_result`(struct)

```cpp
struct input_map_parse_result
```

Result of parse_input_map()

- `std::vector<input_binding> bindings` — Bindings that were read
- `u32 errors = 0` — Number of lines that could not be read (logged)
- `std::vector<std::string> messages` — "file name:line: reason" for lines that could not be read (also logged)

### `ne::platform::input_actions`(class)

```cpp
class input_actions
```

State of named actions (update() every frame, query by name)

- `void set_bindings( std::vector<input_binding> list )` — Replaces the bindings (pressed states from the previous frame carry over by action name)
- `bool bind( std::string_view action, std::string_view source )` — Adds a binding written like a line ("key.w +y", etc.). false if it cannot be read (logged)
- `std::span<const input_binding> bindings() const noexcept` — The current bindings
- `void set_gamepad( std::optional<u32> index ) noexcept` — Gamepad to use (nullopt means any)
- `void update( const input_state& input, std::span<const gamepad_state> gamepads )` — Computes the action state from this frame's input
- `bool down( std::string_view action ) const noexcept` — The action's input is held
- `bool pressed( std::string_view action ) const noexcept` — The action's input was pressed this frame
- `bool released( std::string_view action ) const noexcept` — The action's input was released this frame
- `float axis( std::string_view action ) const noexcept` — Axis value of the action (-1..1)
- `glm::vec2 axis2( std::string_view action ) const noexcept` — Two-axis value of the action (sticks, etc.)

### Functions, constants, type aliases and macros

- `input_map_parse_result parse_input_map( std::string_view text, std::string_view file_name = "<input>" )` — Reads an input binding file (.ninput)
- `std::string input_source_name( input_kind kind, u16 code = 0 )` — Input name ("key.w", "pad.left_stick", etc.; modifiers not included). Empty if unknown
- `std::string format_input_binding( const input_binding& binding )` — The input and modifiers written as one line ("key.w +y scale=2"). Reading it back gives the same binding
- `std::optional<input_binding> first_pressed_input( const input_state& input, std::span<const gamepad_state> gamepads )` — One input pressed (pushed, pulled) this frame (the editor's "press to bind"). Checked in order key → mouse button → gamepad. Sticks and triggers at 0.5 or more. nullopt if none

<a id="ne-platform-platform-h"></a>

## `ne/platform/platform.h`

Process-wide initialization and window message processing (Win32). Call from the main thread.

### Functions, constants, type aliases and macros

- `result<void> initialize()` — Process-wide initialization. Call once first (enables Per-Monitor V2 DPI awareness)
- `bool pump_messages( bool wait )` — Processes window messages. If wait is true, sleeps until a message arrives and then processes. Returns false when WM_QUIT is received.
- `int wait_for_messages_or( std::span<void* const> handles )` — Sleeps until a message arrives or one of handles (Win32 HANDLEs such as threads) becomes signaled. Returns the index of the signaled handle, or -1 when a message arrived (process it with pump_messages( false ))
- `void request_quit( int exit_code = 0 )` — Ends the process (posts WM_QUIT; message processing ends)
- `std::filesystem::path executable_directory()` — Folder containing the executable
- `result<std::vector<std::byte>> read_file( const std::filesystem::path& path )` — Reads the whole content of a file
- `std::filesystem::path user_data_directory()` — Per-user ne data folder (%LOCALAPPDATA%\ne on Windows; not created if missing; empty if unknown)
- `std::string ui_language()` — OS UI language (BCP 47, e.g. "ja-JP"). "en" if unknown
- `void show_error( std::string_view title, std::string_view body )` — Shows an error that cannot be recovered from to the user (a message box on Windows; blocks the calling thread until it is closed). app::run() uses it when startup fails and when it stops because of an error while running, so the error is visible even in executables without a console

<a id="ne-platform-title_bar-h"></a>

## `ne/platform/title_bar.h`

Hit testing for a custom-drawn title bar (window_desc::custom_title_bar).

Pass the UI layout (bar height, minimize/maximize/close buttons, places in the bar that act as UI) as title_bar_layout to window::set_title_bar_layout(); the main thread reads it in WM_NCHITTEST and treats empty parts of the bar as the Windows title bar (drag, double-click to maximize, right-click menu). The classification is classify_title_bar_point() (testable because it does not use Win32).

### `ne::platform::pixel_rect`(struct)

```cpp
struct pixel_rect
```

Rectangle in physical pixels of the client area ([left, right) × [top, bottom))

- `i32 left = 0` — Left edge (inclusive)
- `i32 top = 0` — Top edge (inclusive)
- `i32 right = 0` — Right edge (exclusive)
- `i32 bottom = 0` — Bottom edge (exclusive)
- `bool empty() const noexcept` — Width or height is 0
- `bool contains( i32 x, i32 y ) const noexcept` — Contains point (x, y)

### `ne::platform::title_bar_layout`(struct)

```cpp
struct title_bar_layout
```

Hit-test layout of a custom-drawn title bar (buttons and draggable area)

- `i32 height = 0` — Height of the title bar strip (from the top of the client area; physical pixels)
- `pixel_rect minimize` — Location of the minimize button (empty if there is no button)
- `pixel_rect maximize` — Location of the maximize/restore button (empty if there is no button; shows Windows 11 snap layouts)
- `pixel_rect close` — Close button
- `std::vector<pixel_rect> interactive` — Areas in the strip treated as UI (tabs, menus and so on; dragging does not move the window)

### `ne::platform::title_bar_hit`(enum)

```cpp
enum class title_bar_hit : u8
```

Title bar hit-test result

- `client` — UI (outside the bar, UI inside the bar; minimize and close buttons are also pressed as UI)
- `caption` — Empty areas in the strip (treated as the Windows title bar; dragging moves the window)
- `minimize` — Minimize button
- `maximize` — Maximize button
- `close` — Close button
- `top` — Top border (drag to resize)
- `top_left` — Top-left corner (resize)
- `top_right` — Top-right corner (resize)

### Functions, constants, type aliases and macros

- `constexpr title_bar_hit classify_title_bar_point( const title_bar_layout& layout, i32 x, i32 y, i32 width, i32 resize_border ) noexcept` — Classifies a point in the client area. width is the client width; resize_border is the thickness of the top border (0 when maximized; the left, right and bottom borders are outside the client area and Windows tests them)

<a id="ne-platform-window-h"></a>

## `ne/platform/window.h`

Win32 window (platform::window): creation, size, minimize, close requests, input and the title bar.

### `ne::platform::window_desc`(struct)

```cpp
struct window_desc
```

Settings for creating a window

- `std::string_view title = "ne"` — Title
- `u32 width = 1280` — Width of the client area (logical pixels, independent of DPI)
- `u32 height = 720` — Height of the client area (logical pixels, independent of DPI)
- `bool resizable = true` — Resizable
- `bool custom_title_bar = false` — Draw the title bar yourself (removes the standard title bar and top frame and extends the client area to the top; the side and bottom borders, shadow and rounded corners stay as Windows draws them). Pass the bar hit testing with set_title_bar_layout()
- `bool fullscreen = false` — Create it in fullscreen (set_fullscreen(); width and height are the size used when leaving fullscreen)
- `void* owner = nullptr` — Owner window (HWND; native_handle()). If set, the window is owned: it stays in front of the owner, hides when the owner is minimized and does not appear on the taskbar (tool windows; app::sub_windows)
- `bool visible = true` — If false, the window is created hidden (show it with show()). Showing after presenting the first frame avoids a white screen right after creation
- `bool accept_files = false` — Accept files dropped from Explorer (input_state::file_drops; the editor)

### `ne::platform::text_input_area`(struct)

```cpp
struct text_input_area
```

Win32 window. Created and destroyed on the main thread, which also processes its messages. It keeps a pointer to itself in GWLP_USERDATA, so it can be neither copied nor moved.

Reading state (size, minimized, close requests, resize and repaint notifications), read_input() and set_title() may be called from any thread (so the game and render threads can read without waiting for the main thread). Text input position (physical pixels of the client area; the caret rectangle)

- `i32 x = 0` — Left x (client coordinates)
- `i32 y = 0` — Top y
- `i32 width = 0` — Width
- `i32 height = 0` — Height

### `ne::platform::window`(class)

```cpp
class window final : non_copyable
```

Win32 window

- `static result<std::unique_ptr<window>> create( const window_desc& desc )` — Creates a window (main thread)
- `void* native_handle() const noexcept` — Win32 window handle (HWND)

#### `size`(struct)

```cpp
struct size
```

Client area size (physical pixels). Width and height are read as a pair from the same moment

- `u32 width = 0` — Width (physical pixels)
- `u32 height = 0` — Height (physical pixels)

- `size client_size() const noexcept` — Client area size (width and height as a pair)
- `u32 width() const noexcept` — Client area width (physical pixels)
- `u32 height() const noexcept` — Client area height (physical pixels)
- `float dpi_scale() const noexcept` — DPI scale (1 at 96 dpi)
- `bool minimized() const noexcept` — Minimized
- `bool visible() const noexcept` — Shown (show() was called, or it was shown when created)
- `bool maximized() const noexcept` — Maximized
- `bool active() const noexcept` — Active (in front and receiving input)
- `bool close_requested() const noexcept` — A close was requested
- `bool consume_resize() noexcept` — Returns true if the size changed since the last call and clears the state
- `bool consume_redraw() noexcept` — Returns true if a repaint is needed and clears the state
- `input_state read_input()` — Keyboard and mouse input since the last call (ne/platform/input.h). Mouse movement is Raw Input values; the cursor position is in physical pixels of the client area. The mouse is captured while a button is held, so drags continue outside the window
- `bool wait_for_events( std::chrono::milliseconds timeout )` — Waits (up to timeout) until there is input, a size change, a close request or a repaint request after the previous read_input(). true if there was. Keeps the game thread asleep while frames are not being drawn (app::run())
- `void set_cursor( cursor_shape shape )` — Cursor shape (while over the client area). Callable from any thread (forwarded to the main thread)
- `cursor_shape cursor() const noexcept` — Current cursor shape
- `void set_text_input( bool enabled, const text_input_area& area = {} )` — Text input (IME). The IME is usable only while enabled (disabled by default so IME windows do not appear during game controls), and the candidate window is shown near area (the caret). The composition string is drawn by the application (input_state::composition). Callable from any thread (forwarded to the main thread only when it changes)
- `void cancel_composition()` — Discards the IME composition. Call when focus moves to another input field mid-composition (text_field::committed_composition(); the original field already committed it, so what remains in the IME must not go into the next field). From the next read_input() there is no composition. Callable from any thread
- `void wake()` — Requests a repaint and wakes the main thread sleeping on messages (callable from any thread; for events other than window messages, such as gamepad state changes)
- `void forward_wake_to( window& other ) noexcept` — Input in this window also wakes other's wait_for_events() (tool windows; other must outlive this)
- `void set_title( std::string_view title )` — UTF-8. When called from a thread other than the main thread, the change is forwarded to the main thread and applied asynchronously (SetWindowText waits for the window thread to respond, so calling it directly from the render thread could deadlock)
- `void set_fullscreen( bool enabled )` — Fullscreen: removes the frame and covers the current monitor (a borderless window; the display mode does not change, so switching to other windows is instant). Leaving it restores the previous position and size (or the maximized state). Callable from any thread. The client area size changes shortly afterwards (consume_resize())
- `bool fullscreen() const noexcept` — Whether it is in fullscreen (the last requested state)
- `void set_custom_title_bar( bool enabled )` — --- Custom-drawn title bar (platform/title_bar.h) --- May be switched at run time (the client area size changes). Callable from any thread
- `bool custom_title_bar() const noexcept` — Uses a custom-drawn title bar
- `void set_title_bar_layout( const title_bar_layout& layout )` — Bar hit testing (may be passed every frame after laying out the UI; copied only when it changes). The main thread reads the copy in WM_NCHITTEST (without waiting for other threads). Until it is passed, the standard title bar height at the top is treated as the bar
- `void minimize()` — Minimizes (the button operations below may be called from any thread)
- `void toggle_maximize()` — Toggles between maximized and the original size
- `void bring_to_front()` — Restores if minimized and brings it to the front
- `void show()` — Shows a window created with window_desc::visible false (does nothing if already shown)
- `void request_close()` — Sets close_requested() to true (same as ×)
- `void clear_close_request()` — Resets close_requested() to false (when the application answers app::run() that it will not close)
- `std::intptr_t handle_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam )` — Called from the window procedure (internal)
