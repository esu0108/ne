# ui — UI (retained document, nui, nss)

Retained-mode UI. Both the game's screen UI and the editor's UI are built with it. Drawing is done by the render feature `ne.ui`.

- **document**: a tree of elements. Computes layout (a subset of CSS Flexbox and Grid), draws into a `draw_list`, and hit-tests (`document.h`). Only changed subtrees are re-laid out and redrawn.
- **Styles**: appearance is written in `.nss` (a subset of CSS: classes and states), and structure in `.nui` (`markup.h`). Things valid in CSS but not supported by nss are reported when read (`style_sheet.h`).
- **Input**: `interaction` turns input to a document (pointer, keyboard, gamepad) into events. When a window has several UIs, `ui_root` decides which UI receives the pointer and keyboard, and holds the popup layer.
- **Widgets**: input fields (`text_field.h`); checkboxes, number fields, dropdowns, sliders and progress bars (`widgets.h`); tooltips (`tooltip.h`); menus (`context_menu.h`, `menu_bar.h`); docking (`dock.h`); virtualized long lists (`virtual_list.h`, `virtual_grid.h`). Widgets take a document and an interaction when created, and `process()` is called every frame.
- **Text**: shaping, fallback and wrapping are in `text.h`. Font families and languages are in `font_library.h`; translation is in `string_table.h` and `localization.h` (`@key` in `.nui`).
- **UI in 3D**: `world_panel.h` and `world_ui.h`.
- **For debugging**: immediate-mode UI (`immediate.h`).

Threads: used on the game thread; the `draw_list` produced by `paint()` is passed to the render thread.

## Headers

- [`ne/ui/bezier.h`](#ne-ui-bezier-h) — Bezier curve math
- [`ne/ui/context_menu.h`](#ne-ui-context_menu-h) — Context menus
- [`ne/ui/dock.h`](#ne-ui-dock-h) — Docking (panel splits and tabs)
- [`ne/ui/document.h`](#ne-ui-document-h) — The UI element tree (retained mode)
- [`ne/ui/draw_list.h`](#ne-ui-draw_list-h) — UI draw command list
- [`ne/ui/font.h`](#ne-ui-font-h) — Font assets (.nfont)
- [`ne/ui/font_library.h`](#ne-ui-font_library-h) — Font families and languages
- [`ne/ui/icons.h`](#ne-ui-icons-h) — Line icons (built-in ones and ones added by the app)
- [`ne/ui/immediate.h`](#ne-ui-immediate-h) — Immediate-mode UI (for debugging)
- [`ne/ui/interaction.h`](#ne-ui-interaction-h) — Input to a document and its events
- [`ne/ui/localization.h`](#ne-ui-localization-h) — Translation of text in .nui
- [`ne/ui/markup.h`](#ne-ui-markup-h) — Reads element tree files (.nui)
- [`ne/ui/markup_widgets.h`](#ne-ui-markup_widgets-h) — Connects input widgets written in .nui to variables
- [`ne/ui/menu_bar.h`](#ne-ui-menu_bar-h) — Menu bars
- [`ne/ui/plot.h`](#ne-ui-plot-h) — Precomputed min/max levels for long waveforms (for plotting)
- [`ne/ui/render_feature.h`](#ne-ui-render_feature-h) — The render feature that draws UI (ne.ui)
- [`ne/ui/repeat_timer.h`](#ne-ui-repeat_timer-h) — Repeat timer for held inputs
- [`ne/ui/rich_text.h`](#ne-ui-rich_text-h) — Rich text (tags to styles)
- [`ne/ui/split_view.h`](#ne-ui-split_view-h) — A widget that resizes panes by dragging the divider
- [`ne/ui/string_table.h`](#ne-ui-string_table-h) — The game's UI string table (.ntxt)
- [`ne/ui/style.h`](#ne-ui-style-h) — Styles of UI elements
- [`ne/ui/style_sheet.h`](#ne-ui-style_sheet-h) — Style sheets (rules for classes and states)
- [`ne/ui/text.h`](#ne-ui-text-h) — Text layout (shaping, wrapping)
- [`ne/ui/text_field.h`](#ne-ui-text_field-h) — Text input fields
- [`ne/ui/title_bar.h`](#ne-ui-title_bar-h) — UI for custom-drawn title bars
- [`ne/ui/confirm_dialog.h`](#ne-ui-confirm_dialog-h) — Confirmation dialog that blocks everything else until answered
- [`ne/ui/tooltip.h`](#ne-ui-tooltip-h) — Tooltips that describe an element near it
- [`ne/ui/ui_root.h`](#ne-ui-ui_root-h) — Coordinator for one window's UI
- [`ne/ui/virtual_grid.h`](#ne-ui-virtual_grid-h) — Virtualized long lists of equal-sized cells
- [`ne/ui/virtual_list.h`](#ne-ui-virtual_list-h) — Virtualized long lists of items with varying heights
- [`ne/ui/virtual_slots.h`](#ne-ui-virtual_slots-h) — Element table for virtualized lists
- [`ne/ui/widgets.h`](#ne-ui-widgets-h) — Small input widgets
- [`ne/ui/world_panel.h`](#ne-ui-world_panel-h) — UI panels placed in 3D space
- [`ne/ui/world_ui.h`](#ne-ui-world_ui-h) — System for UI panels in 3D space

<a id="ne-ui-bezier-h"></a>

## `ne/ui/bezier.h`

Bezier curve computation (CPU). The same curves draw_list::add_bezier() / add_quadratic() draw.

- Points, tangents, bounding rectangles and lengths of curves, the nearest point to a given point (selecting the line under the cursor in the editor), and polylines.
- to_quadratics(): splits a cubic curve into a chain of quadratic curves within tolerance (used by draw_list when drawing; distance to a quadratic curve can be computed in closed form in the pixel shader).

### `ne::ui::quadratic_bezier`(struct)

```cpp
struct quadratic_bezier
```

Quadratic Bezier curve (p0 → p2; p1 is the control point)

- `glm::vec2 p0 = glm::vec2( 0.0f )` — Start
- `glm::vec2 p1 = glm::vec2( 0.0f )` — Control point
- `glm::vec2 p2 = glm::vec2( 0.0f )` — End
- `glm::vec2 point( float t ) const noexcept` — Point at t (0–1)
- `glm::vec2 derivative( float t ) const noexcept` — Tangent (derivative) at t
- `float length() const noexcept` — Length (computed with 5-point Gauss–Legendre)

### `ne::ui::cubic_bezier`(struct)

```cpp
struct cubic_bezier
```

Cubic Bezier curve (p0 → p3; p1 and p2 are control points)

- `glm::vec2 p0 = glm::vec2( 0.0f )` — Start
- `glm::vec2 p1 = glm::vec2( 0.0f )` — First control point
- `glm::vec2 p2 = glm::vec2( 0.0f )` — Second control point
- `glm::vec2 p3 = glm::vec2( 0.0f )` — End
- `glm::vec2 point( float t ) const noexcept` — Point at t (0–1)
- `glm::vec2 derivative( float t ) const noexcept` — Tangent (derivative) at t
- `glm::vec2 tangent( float t ) const noexcept` — Unit-length direction at point t (returns the direction toward the next point even if control points coincide)
- `rect bounds() const noexcept` — The smallest rectangle enclosing the curve (encloses the curve itself, not the control points)
- `float length() const noexcept` — Length (approximate)
- `cubic_bezier part( float t0, float t1 ) const noexcept` — The part of the curve in [t0, t1]

### `ne::ui::bezier_hit`(struct)

```cpp
struct bezier_hit
```

Nearest point on a curve from a point

- `float distance = 0.0f` — Distance from the point to the curve
- `float t = 0.0f` — Position on the curve (0–1)
- `glm::vec2 point = glm::vec2( 0.0f )` — Nearest point

### Functions, constants, type aliases and macros

- `bezier_hit closest_point( const cubic_bezier& curve, glm::vec2 p ) noexcept` — Nearest point to a point (split the curve into 32, find the nearest, refine with Newton's method)
- `bezier_hit closest_point( const quadratic_bezier& curve, glm::vec2 p ) noexcept` — Nearest point from a point to a quadratic Bezier curve
- `u32 quadratic_count( const cubic_bezier& curve, float tolerance, u32 max_count = 32 ) noexcept` — Chain of quadratic curves within tolerance (t split evenly; at most max_count). Returns the count
- `void to_quadratics( const cubic_bezier& curve, u32 count, std::span<quadratic_bezier> out ) noexcept` — Approximates a cubic Bezier curve with count quadratic curves
- `void flatten( const cubic_bezier& curve, float tolerance, std::vector<glm::vec2>& out )` — Appends a polyline within tolerance (including start and end) to out
- `cubic_bezier horizontal_wire( glm::vec2 from, glm::vec2 to, float min_reach = 40.0f ) noexcept` — Node editor wire: from from (output) to to (input), with horizontal tangents at both ends (strength half the horizontal distance; min_reach if close)

<a id="ne-ui-context_menu-h"></a>

## `ne/ui/context_menu.h`

ui::context_menu: right-click menu (drawn with the engine's UI). Shown in ui::ui_root's popup layer (the frontmost document). While open, ui_root routes pointer and keyboard to the popup layer, and closes it when you click outside.

```cpp
ui::context_menu menu( root );
if( const auto request = ui.context_requested( card ) )                  // right click, Shift+F10, Application key
{
    menu.open( { menu_item::action( use, "Use" ), menu_item::divider(), menu_item::action( drop, "Discard", "Del" ) }, *request );
}
menu.process();   // after root.begin_frame()
if( const auto id = menu.selected() ) { ... }
// layout and repositioning happen in root.end_frame()
```

- Items: text, shortcut display (dim on the right; display only), disabled, checked (a mark on the left), separators, submenus (nested).
- Placement: below-right of the open position. If it would go off screen, flips to the opposite side (left/up). If it still does not fit, the height shrinks and it scrolls. Submenus appear to the right of the owner row (left if no room), aligned with the row's top.
- Mouse: hovering highlights, releasing selects (either left or right button, as on Windows). Submenus open after hovering submenu_delay seconds (immediately on press). Moving to another row moves the highlight immediately, and the submenu closes after submenu_close_delay seconds. While moving diagonally toward an open submenu (within the triangle formed by the previous frame's cursor and the two corners of the submenu's near edge), touching intermediate rows does not switch (safe triangle). If the cursor stops inside the triangle, it switches after submenu_close_delay seconds.
- Keyboard (innermost menu): ↑↓ cycle, skipping separators and disabled items; Home / End; → opens a submenu and goes to its first item; ← closes the submenu; Enter / Space chooses (opens if a submenu); Esc goes back one level (closes at the outermost). Gamepad: D-pad or left stick (repeats when held), A chooses, B goes back. When opened by keyboard (source is keyboard / gamepad), it appears with the first item selected.
- Closing: choosing, clicking outside (over any UI), Esc. A click outside also reaches the UI below (pressing a button, right-clicking elsewhere to reopen; with context_menu_style::block_outside it only closes). Focus in the UI that opened the menu stays on the original element.
- Access keys: the F in "&F" in the text (as on Windows; "&&" is a literal &). While open, pressing a letter key chooses the item with that letter (if two or more share it, they are selected in turn). Items without access keys cycle through items sharing the first letter (alphanumerics only). Underlines appear only when opened with keyboard or gamepad (or with set_show_access_keys).
- Appearance: the built-in style sheet (builtin_style(); added to the widget layer of the popup layer). Applications change it by adding rules for the same classes with ui_root::add_style_sheet() (the application wins at equal specificity). Classes: menu (panel), menu-item (row; submenu if it has a submenu; states :selected (highlight), :disabled, :checked), menu-separator, menu-mark (check mark; drawn in the text color), menu-label, menu-shortcut, menu-arrow (submenu mark; text color). Only position, the opening animation and the scrollbar are written directly. On opening, it expands over open_time seconds from a faint, slightly smaller state.

### `ne::ui::access_label`(struct)

```cpp
struct access_label
```

Access key in item text ("File(&F)" → text "File(F)", underlined styled "File(<u>F</u>)", key 'F')

- `std::string text` — The string with the & characters removed
- `std::string markup` — Rich text with the access key underlined (ne/ui/rich_text.h; if none, text in style form)
- `u32 key = 0` — Access key (an uppercase letter or digit; 0 if none)

### `ne::ui::menu_item`(struct)

```cpp
struct menu_item
```

One menu item (action, check, submenu, separator)

- `u32 id = 0` — Returned by context_menu::selected() when chosen
- `std::string label` — Displayed text
- `std::string shortcut` — Shortcut text shown faintly on the right (display only; the caller handles the key)
- `bool enabled = true` — Selectable
- `bool checked = false` — Checked (shows a mark on the left)
- `bool separator = false` — Makes it a separator (other values are not used)
- `std::vector<menu_item> children` — Child menu items (opens a child menu if present; id is not used)
- `static menu_item action( u32 item_id, std::string item_label, std::string item_shortcut = {}, bool is_enabled = true )` — Creates an action item
- `static menu_item check( u32 item_id, std::string item_label, bool is_checked, bool is_enabled = true )` — Creates a check item
- `static menu_item submenu( std::string item_label, std::vector<menu_item> child_items, bool is_enabled = true )` — Creates an item that opens a submenu
- `static menu_item divider()` — Creates a separator
- `bool has_submenu() const noexcept` — Has a submenu
- `bool selectable() const noexcept` — Selectable (enabled and not a separator)

### `ne::ui::context_menu_style`(struct)

```cpp
struct context_menu_style
```

Behavior (appearance comes from the built-in style sheet context_menu::builtin_style() and application style sheet rules)

- `float edge_margin = 6.0f` — Margin from the screen edges (logical pixels)
- `float submenu_delay = 0.3f` — Time before a child menu opens (seconds)
- `float submenu_close_delay = 0.15f` — Delay before closing a submenu after moving to another row (seconds; lingers briefly as on Windows)
- `float open_time = 0.12f` — Duration of the opening animation (seconds; 0 is instant)
- `float repeat_delay = 0.35f` — Delay before repeating starts when the gamepad D-pad or left stick is held (seconds)
- `float repeat_interval = 0.1f` — Interval for advancing to the next item while a key is held (seconds)
- `bool block_outside = false` — Clicking outside only closes and does not reach elements below

### `ne::ui::context_menu`(class)

```cpp
class context_menu final : public ui_popup, public document_component, non_copyable
```

Context menu (shown on ui_root's popup layer)

- `explicit context_menu( ui_root& root, const context_menu_style& style = {} )` — Creates it with a ui_root
- `void open( std::vector<menu_item> items, glm::vec2 position, input_source source = input_source::pointer, const rect& avoid = {} )` — position is in physical pixels (origin top-left of the screen). If open, closes and reopens. With avoid, it does not overlap that rectangle (a menu bar item, ...) and goes above it if it does not fit
- `void open( std::vector<menu_item> items, const event& request )` — Opens the menu (request is an event such as a right click; decides the position)
- `void set_active_item( u32 item_id )` — Selects the item with this id in the open menu (so a dropdown opened by keyboard starts at the current value). Does nothing if it is absent or disabled
- `void set_items( std::vector<menu_item> items )` — Replaces contents while open (does nothing if the same; otherwise rebuilds and closes submenus)
- `void close()` — Closes
- `bool is_open() const noexcept` — Open
- `void process()` — One frame: call after ui_root::begin_frame() (selection, keys; input is the popup layer's)
- `std::optional<u32> selected() const noexcept` — ID of the item chosen this frame (none if none)
- `int horizontal_request() const noexcept` — This frame, ← was pressed in the outermost menu (-1) or → on an item without a submenu (+1). The menu bar moves to the neighbor
- `void set_show_access_keys( bool show ) noexcept` — Shows access key underlines (from the next open; shown when opened by keyboard or gamepad)
- `bool dismissed() const noexcept` — Closed without choosing this frame (clicked outside, Esc)
- `bool dismissed_outside() const noexcept` — Closed by clicking outside (ui_root closed it)
- `bool animating() const noexcept` — Opening/closing animation in progress
- `bool contains( glm::vec2 point ) const noexcept` — Point (physical pixels) is over a menu panel (previous layout)
- `const document& doc() const noexcept` — Document the menu is drawn in
- `bool popup_open() const noexcept override` — Open (ui_popup implementation)
- `void popup_dismiss() override` — Closed by clicking outside, etc. (called by ui_root)
- `bool popup_blocks_outside() const noexcept override` — While open, the UI behind cannot be pressed
- `bool popup_animating() const noexcept override` — Animating
- `static const style_sheet& builtin_style()` — Built-in appearance (loaded once on first use; not modified afterwards)
- `node panel( std::size_t level ) const noexcept` — Panel of the level-th submenu
- `node row( std::size_t level, std::size_t index ) const noexcept` — The index-th row at level
- `int active( std::size_t level ) const noexcept` — Selected row at level (-1 if none)
- `node layer() const noexcept` — Element of the layer that holds the menus

### Functions, constants, type aliases and macros

- `access_label parse_access_label( std::string_view label )` — Extracts the access key and the stripped text from a label's "&letter"

<a id="ne-ui-dock-h"></a>

## `ne/ui/dock.h`

Docking: panels are split left/right and top/bottom, and panels in the same place are grouped into tabs.

- ui::dock_layout: the layout tree (data only; no drawing, no input). A node is either a "split" (horizontal or vertical, first ratio, two children) or a "tab group" (list of panel names and the selected tab). Panels are referred to by name (lowercase letters, digits, _ . -). Can be saved to and read from a string.
- ui::dock_space: draws the layout into a ui::document; click tabs to select, drag to move, drag dividers to resize, × to close. Panel contents are built by the application in the element returned by add_panel() (content elements are moved, not destroyed, when the layout changes). Non-element contents such as 3D views are drawn in the content_bounds() rectangle.

```cpp
ui::dock_space dock( doc, input, parent );
const ui::node inspector = dock.add_panel( "inspector", "Inspector" );   // build contents as children of inspector
ui::dock_layout layout;
layout.dock( "scene", ui::dock_layout::none, ui::dock_side::center );
layout.dock( "inspector", ui::dock_layout::none, ui::dock_side::right, 0.25f );
dock.set_layout( std::move( layout ) );
// every frame: after input.process() (input is read from the interaction passed at creation)
dock.process();
if( dock.changed() ) { save( dock.saved_layout().save() ); }
```

Panels added and removed later, like open files, are added with add_panel( id, title, { .confirm_close = true, .saved = false } ) and shown with show_beside(). × goes to close_requests(), so confirm and then remove_panel().

Drop targets while dragging: the edges of a panel's contents (edge_zone fraction) split it on that side; the middle adds it as a tab; the tab strip inserts it as a tab at that position; the edges of the whole space (root_edge) split the whole. A translucent rectangle previews where it will go. Esc cancels. Appearance comes from the built-in style sheet (builtin_style(); backgrounds are painted only on panel contents and tab strips: making contents transparent shows what is behind). Classes: dock-space, dock-split (.horizontal / .vertical), dock-splitter, dock-group, dock-tabs, dock-tab (.active; :hover when hovered), dock-tab-title, dock-tab-close, dock-body, dock-panel, dock-preview.

Threads: used on the game thread.

### `ne::ui::dock_side`(enum)

```cpp
enum class dock_side : u8
```

Side to place a panel

- `left` — Left
- `right` — Right
- `top` — Top
- `bottom` — Bottom
- `center` — Added as a tab (center)

### `ne::ui::dock_layout`(class)

```cpp
class dock_layout
```

Docking layout (split tree and tab groups; can be saved as text)

- `using node_id = u32` — Index of a node
- `static constexpr node_id none = ~0u` — Value meaning there is no node

#### `node_kind`(enum)

```cpp
enum class node_kind : u8
```

Kind of node

- `split` — Split
- `tabs` — Tab group

#### `dock_node`(struct)

```cpp
struct dock_node
```

One tree node

- `node_kind kind = node_kind::tabs` — Kind
- `node_id parent = none` — Parent node
- `bool vertical = false` — Split false: side by side, true: stacked
- `float ratio = 0.5f` — Size ratio of the first child (left / top)
- `node_id first = none` — First child node (for a split)
- `node_id second = none` — Second child node (for a split)
- `std::vector<std::string> panels` — For a tab group: panel names (in tab order)
- `u32 active = 0` — Selected tab

#### `placement`(struct)

```cpp
struct placement
```

Where a closed panel goes back (returned by remove()): on side of the node depth levels above neighbor's group (the subtree that was adjacent), at ratio share (as a tab in that group for center). beside() finds the node

- `std::string neighbor` — Panel that was adjacent
- `dock_side side = dock_side::center` — Side to place it
- `float share = 0.5f` — Split ratio
- `u32 depth = 0` — How many levels up the node is

- `static constexpr float min_ratio = 0.05f` — Minimum split ratio
- `static constexpr float max_ratio = 0.95f` — Maximum split ratio
- `bool empty() const noexcept` — No panel
- `node_id root() const noexcept` — The root node
- `const dock_node& at( node_id id ) const noexcept` — The node id
- `bool alive( node_id id ) const noexcept` — The node is alive
- `node_id group_of( std::string_view panel ) const noexcept` — The tab group the panel is in (none if none)
- `bool contains( std::string_view panel ) const noexcept` — Panel exists
- `std::vector<std::string> panels() const` — Returns the panel names in tree order (from left / top)
- `std::vector<node_id> groups() const` — Returns the tab group nodes in tree order
- `std::string_view active_panel( node_id group ) const noexcept` — Selected panel of a tab group
- `bool is_active( std::string_view panel ) const noexcept` — The panel is selected in its own group (visible)
- `node_id beside( const placement& where ) const noexcept` — Node for placement (none if neighbor is absent)
- `bool dock( std::string_view panel, node_id target, dock_side side, float share = 0.5f )` — Inserts panel on side of target (a node; none means the whole; a tab group for center). share is the ratio of the new side. center adds it as the last tab and selects it. If panel already exists it moves (it cannot move to the edge of a group containing only itself: does nothing). false and nothing happens if the name is not valid
- `bool insert_tab( std::string_view panel, node_id group, std::size_t index )` — Inserts as a tab before index in group and selects it (reorders within the same group)
- `std::optional<placement> remove( std::string_view panel )` — Removes (collapses the split if the group becomes empty). Returns where to restore it (none if it was the last one)
- `void activate( std::string_view panel )` — Selects a panel
- `void set_ratio( node_id split, float ratio )` — Changes the split ratio (clamped to min_ratio–max_ratio)
- `std::string save() const` — Saved form: "(split h 0.2 (tabs 0 hierarchy) (tabs 1 scene game))". "" if empty
- `static result<dock_layout> load( std::string_view text )` — Reads a layout from text
- `static bool valid_name( std::string_view panel ) noexcept` — Usable as a panel name

### `ne::ui::dock_panel_options`(struct)

```cpp
struct dock_panel_options
```

Per-panel handling (add_panel())

- `bool closable = true` — Shows × on the tab
- `bool confirm_close = false` — × does not close immediately but goes to close_requests() (the application confirms and calls remove_panel() / hide())
- `bool saved = true` — Included in saved_layout() (false for things like open files that will not exist at next launch)

### `ne::ui::dock_space_options`(struct)

```cpp
struct dock_space_options
```

Docking settings (tab height, divider width, ...)

- `float tab_height = 28.0f` — Tab strip height (logical pixels)
- `float splitter = 5.0f` — Hit-test width of dividers (logical pixels; drawn 1px wide)
- `float min_size = 80.0f` — Minimum size reachable by dragging a border (logical pixels)
- `float edge_zone = 0.25f` — Range treated as a panel edge while dragging (as a fraction of the panel size)
- `float root_edge = 24.0f` — Width treated as the whole space's edge when dragging (logical pixels)
- `float root_share = 0.25f` — Ratio used to split when dropped on an edge of the whole area

### `ne::ui::dock_space`(class)

```cpp
class dock_space final : non_copyable
```

Docking widget: splits panels side by side and groups them into tabs. Tabs can be dragged to move them

- `dock_space( document& doc, interaction& input, node parent, const dock_space_options& options = {} )` — Creates it with a document, input and parent element
- `node add_panel( std::string_view id, std::string_view title, const dock_panel_options& options = {} )` — Registers a panel and returns its content element (a vertical container; invisible until it is in the layout). The same name is not registered twice
- `void remove_panel( std::string_view id )` — Unregisters (removes from the layout and destroys its content element; forgets its restore location)
- `void set_title( std::string_view id, std::string_view title )` — Changes a panel's tab title
- `node content( std::string_view id ) const noexcept` — Element holding the panel's contents
- `void set_layout( dock_layout next )` — Replaces the layout (unregistered panels are removed)
- `const dock_layout& layout() const noexcept` — Current layout
- `void show( std::string_view id )` — Shows a closed panel at its previous location (right if none) and selects it. If already shown, just selects it
- `void hide( std::string_view id )` — Closes a panel (remembering where to restore it)
- `void show_beside( std::string_view id, std::string_view neighbor )` — Shows as a tab in neighbor's tab group and selects it (same as show() if neighbor is not shown)
- `bool shown( std::string_view id ) const noexcept` — The panel is visible (selected tab)
- `bool visible( std::string_view id ) const noexcept` — The panel is shown and selected in its own group
- `rect content_bounds( std::string_view id ) const noexcept` — Content rectangle (physical pixels; previous layout; empty if not visible)
- `std::string_view panel_at( glm::vec2 point ) const noexcept` — Visible panel content under a point (physical pixels) (empty if none)
- `void process()` — Call after interaction::process() (tab and × presses, divider and tab drags)
- `bool changed() const noexcept` — The user changed the layout this frame (worth saving)
- `std::span<const std::string> close_requests() const noexcept` — confirm_close panels whose × was pressed this frame
- `dock_layout saved_layout() const` — Layout to save (with non-saved panels removed)
- `bool dragging_tab() const noexcept` — Dragging a tab
- `bool animating() const noexcept` — Animating
- `node root() const noexcept` — Root element
- `node splitter( dock_layout::node_id split ) const noexcept` — Divider element
- `node preview() const noexcept` — Element of the mark showing where a tab will be dropped
- `static const style_sheet& builtin_style()` — Built-in style sheet

<a id="ne-ui-document-h"></a>

## `ne/ui/document.h`

ui::document: a tree of UI elements (retained). Computes layout (a subset of CSS Flexbox and Grid), draws into a draw_list, and hit-tests.

- An element (node) is a handle of index and generation. Creating, destroying, moving or restyling marks the element and its ancestors as "changed".
- update() lays out only marked subtrees. Elements without marks whose size constraints from the parent match last time reuse the previous result.
- Text elements are laid out with ui::text_system and re-laid out only when the width changes (two widths are remembered: the one used to measure content size and the last one). Shaping is remembered per element (ui::shaped_text), and when only the width changes, only wrapping is redone.
- When states or classes change, styles are recomputed only within the range the style sheet rules depend on (self, children, descendants; style_dependencies).
- paint() walks the tree in order and adds shapes to the draw_list (element order = draw order; z-index changes the order among siblings; overflow hidden / scroll clips). Commands from the previous paint() are remembered, and subtrees whose content and placement did not change copy those commands (everything is copied if nothing changed). draw_lists inside clips and transforms are drawn fresh, not reused.

Threads: used on the game thread. The painted draw_list is passed to the render thread. Layout is CSS Flexbox (including reverse, wrap and align-content) and Grid (grid_template_columns / rows tracks). Out of scope: order, writing direction.

### `ne::ui::node`(struct)

```cpp
struct node
```

Element handle (invalid if empty)

- `u32 index = ~0u` — Index
- `u32 generation = 0` — Generation
- `constexpr bool valid() const noexcept` — A valid handle (not the invalid value)
- `constexpr explicit operator bool() const noexcept` — A valid handle (not the invalid value)

### `ne::ui::scrollbar_state`(enum)

```cpp
enum class scrollbar_state : u8
```

How a scrollbar is drawn (decided by ui::interaction)

- `normal` — Normal
- `hovered` — Hovered
- `dragging` — Dragging

### `ne::ui::scrollbar_parts`(struct)

```cpp
struct scrollbar_parts
```

Scrollbar track and thumb (physical pixels)

- `rect track` — Track
- `rect thumb` — Thumb

### `ne::ui::scrollbar_hit`(struct)

```cpp
struct scrollbar_hit
```

Scrollbar under a point (none if target is empty)

- `node target` — Element owning the scrollbar
- `int axis = 1` — Direction of the scroll bar (0: horizontal, 1: vertical)
- `bool thumb = false` — On the thumb (false means the track)

### `ne::ui::canvas_context`(struct)

```cpp
struct canvas_context
```

What is passed when drawing into a canvas element

- `rect content` — Inside area (inside padding and border; physical pixels, origin top-left of the screen; includes scrolling)
- `float scale = 1.0f` — Multiplier applied to logical pixels (DPI)
- `float opacity = 1.0f` — Product of ancestors' opacity (multiply into drawn colors; color::with_alpha)
- `color text_color = color::white()` — Text color of the element or an ancestor (color in .nss; white if none; draw marks etc. in this color)

### `ne::ui::layout_statistics`(struct)

```cpp
struct layout_statistics
```

Layout statistics (number of elements re-laid out, ...)

- `u32 nodes = 0` — Number of live elements
- `u32 laid_out = 0` — Elements re-laid out in the last update()
- `u32 measured = 0` — Number of size computations (not reusing previous results)
- `u32 text_layouts = 0` — Number of text re-layouts
- `u32 restyled = 0` — Elements whose style was recomputed in the last update()

### `ne::ui::document_component`(class)

```cpp
class document_component
```

Conventions for widgets (text_field, checkbox, number_field, dropdown, split_view, dock_space, ...):

- Construction: ( document&, interaction& input, [ui_root&,] node parent, const <widget>_options& = {}, const layout_style& = {} ). Elements are created as the last child of parent, and box() returns the root element. document and interaction are held by reference, so keep them alive longer than the widget (ui_root too; when recreating, destroy the widget first). Widgets that copy and paste (text_field, number_field) receive the clipboard through options' board.
- Destruction: the destructor destroys the created elements, and document_components are detached with remove_component() (callers need not destroy the elements).
- Every frame: process() (no arguments) after interaction::process() and before document::update(). Input is read from the held interaction (events and queries, the copy of the latest input frame_input(), elapsed time frame_delta()). Returns void; results are read with changed() and the like.
- Exceptions (and why): menu_bar and context_menu place themselves on ui_root layers, so they take ui_root (and the layer) instead of interaction and read from that layer's interaction (ui_root decides which interaction; process() still takes no arguments). title_bar is a container owning its own document and interaction, so raw input is passed to begin_frame() (inner widgets are created with input()). tooltip is one per document and appears on the root, so it takes no parent. progress_bar only displays, so it has neither an interaction nor process(). virtual_list and virtual_grid read no input and only lay out, so they have no interaction; update( focus ) receives only the focused element.

A widget that participates in document updates (text_field, virtual_list, context_menu, ...). Register with document::add_component() and detach with remove_component() before destroying the widget (keep the document alive longer than the widget)

- `virtual bool after_layout()` — Called after layout in document::update(). true if it read the layout and repositioned elements (re-laid out within the same update(); up to 4 times; time does not advance)
- `virtual void paint_overlay( draw_list& list ) const` — Called in registration order after document::paint() draws the tree (things overlaid on elements, such as an input field's caret and selection)
- `virtual std::optional<rect> text_input_area() const` — If receiving text input, where to show the IME candidate window (physical pixels; for text_field, the caret while focused)
- `virtual bool committed_composition() const` — The composition string was committed this frame (focus left; the caller removes it from the IME with window::cancel_composition())

### `ne::ui::document`(class)

```cpp
class document final : non_copyable
```

A tree of UI elements (retained). Computes layout, draws into a draw_list, and hit-tests

- `explicit document( text_system& typesetter )` — Creates it with a text_system that lays out text
- `void set_fonts( const font_library& library )` — Font families and language used by text elements (font_library.h; must outlive the document). Changing it, or a change in fonts' language or families (font_library::version()), re-lays out all text elements
- `const font_library* fonts() const noexcept` — Font families (nullptr if none)
- `text_system& text_engine() const noexcept` — What was passed at creation (to create another document with the same text)
- `node root() const noexcept` — Whole screen (viewport size of update())
- `bool alive( node n ) const noexcept` — The element is alive
- `bool matches( const selector& s, node n, state_flags extra = 0 ) const noexcept` — Whether a selector matches an element (the editor's inspector lists "matching rules"). Also treats it as having the extra states (to view with :hover etc. forced)
- `node create( node parent_node, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — Creates an element (as the last child of parent). Destroying it destroys all descendants
- `node create( node parent_node, std::string_view classes, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — Creates an element (classes is a space-separated list of classes, e.g. "card big")
- `node create_text( node parent_node, std::string_view utf8, const text_content& content = {}, const layout_style& box_style = {} )` — Creates a text element
- `node create_rich_text( node parent_node, std::string_view markup, const text_content& content = {}, const layout_style& box_style = {} )` — A text element with rich text (the notation of ne/ui/rich_text.h)
- `node create_image( node parent_node, const image_content& content, const layout_style& box_style = {} )` — Creates an image element
- `node create_canvas( node parent_node, canvas_painter painter, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — An element whose contents are drawn directly by painter (graphs, ...). Content size is 0, so size is decided by layout
- `node create_icon( node parent_node, std::string_view name, const layout_style& box_style = {}, const visual_style& paint_style = {} )` — A canvas element that draws a line icon (ne/ui/icons.h). Color is the text color (from ancestors). Size is decided by layout (or a style sheet). No hit testing (the enclosing element is picked)
- `void destroy( node n )` — Destroys an element and its descendants
- `void move( node n, node parent_node, node before = {} )` — Makes it a child of parent. Before before if given, otherwise last
- `node parent( node n ) const noexcept` — Parent
- `node first_child( node n ) const noexcept` — First child
- `node next_sibling( node n ) const noexcept` — Next sibling
- `bool within( node n, node ancestor ) const noexcept` — n is ancestor or its descendant (whether a pressed element is inside a widget, ...; false if either is empty)
- `const layout_style& layout( node n ) const noexcept` — Styles. layout() / visual() are with style sheets applied (as of the last update()). edit_*() / set_*() are styles written in C++: the starting values under the rules (like a browser's CSS defaults): fields written by a rule take the rule's value (skeleton in C++, appearance in classes). Inherited text style fields use this value instead of inheriting from the parent if it differs from the default. Values that move (mark positions, fill widths, ...) are also written in C++, and those fields are not written in class rules (if written, the rule's value wins; set_report_style_conflicts() can find these). Recomputed in update(), re-laid out only when fields affecting layout change (not for color-only changes)
- `layout_style& edit_layout( node n )` — Edits the layout style (marks it as changed)
- `void set_layout( node n, const layout_style& style )` — Replaces the layout style
- `const visual_style& visual( node n ) const noexcept` — Visual style
- `visual_style& edit_visual( node n )` — Edits the visual style
- `void set_visual( node n, const visual_style& style )` — Replaces the visual style
- `color shown_text_color( node n ) const noexcept` — Text color in effect for the element (its own or the nearest ancestor's; the drawn color, including animations). If there is none, the text_content color for text elements and white for others
- `std::optional<color> shown_caret_color( node n ) const noexcept` — Caret color in effect. std::nullopt if there is none or it is auto
- `std::optional<color> shown_selection_color( node n ) const noexcept` — Selection color in effect. std::nullopt if there is none or it is auto
- `void set_inline_style( node n, const style_patch& patch )` — Directly written declarations (markup style=""; like CSS inline styles, stronger than rules and weaker than !important rules; !important declarations in patch are stronger than !important rules). An empty patch clears them
- `void add_style_sheet( const style_sheet& sheet, style_layer layer = style_layer::application )` — Style sheets (ui/style_sheet.h). Owned by the caller (keep alive longer than the document, or remove before destroying). Many can be stacked. Matching rules stack by "layer (component first) → specificity → sheet order → rule order", later ones winning (like CSS @layer, layers beat specificity; !important declarations stack layers in reverse). They stack over C++ styles (edit_*() etc.), followed by set_inline_style(), then !important rules. Keyframes with the same name in a later layer or later sheet win. Adding the same sheet twice keeps one (changing the layer moves it to the later layer)
- `void remove_style_sheet( const style_sheet& sheet )` — Removes a style sheet
- `void set_style_sheet( const style_sheet* sheet )` — Makes the application layer only sheet (empty if nullptr). The widget layer is unchanged
- `std::size_t style_sheet_count() const noexcept` — Number of style sheets
- `void set_classes( node n, std::string_view classes )` — Classes (space-separated names)
- `void add_class( node n, std::string_view name )` — Adds a class
- `void remove_class( node n, std::string_view name )` — Removes a class
- `void toggle_class( node n, std::string_view name, bool on )` — Adds or removes a class
- `bool has_class( node n, std::string_view name ) const` — Has the class
- `void set_state( node n, state_flags flags, bool on )` — States (ui::state_bit). hover / pressed / focus / focus_visible / focus_within are set by ui::interaction
- `bool enabled( node n ) const noexcept` — Whether it can be used (state_bit::disabled, :disabled in .nss, is not set)
- `void set_enabled( node n, bool on )` — Changes whether it can be used (sets or clears state_bit::disabled)
- `void skip_transitions( node n )` — The next style computation does not transition and jumps to the target values (also stops running ones). When reusing an element for something else (ui::virtual_grid cells, ...), so it does not start moving from the previous thing's colors
- `void restart_animations( node n )` — Restarts keyframe animations from the beginning (delays counted again)
- `bool animation_finished( node n ) const noexcept` — All animations with a fixed iteration count have finished (nothing running; check after update()). Exit animation: add a class, update(), and destroy once this is true
- `state_flags state( node n ) const noexcept` — States (hover, focus, disabled, ...)
- `void set_text( node n, std::string_view content )` — Text and image contents. No styles (clears styles for rich text)
- `void set_rich_text( node n, std::string_view markup )` — Rich text (ne/ui/rich_text.h). Range styles stack the element's style, then <span class> rules (spans are matched as children of the text element; states are the text element's), then tag styles. Unreadable tags are logged and left as text
- `void set_markup_text( node n, std::string_view raw, bool rich )` — Text as written between tags in .nui (with its spaces, newlines and &lt; etc.). white-space decides how spaces and newlines are handled (used by markup)
- `const std::string& text( node n ) const noexcept` — Text of the element (with tags removed)
- `void set_inline_image( std::string_view name, u32 texture, glm::vec2 size = glm::vec2( 0.0f ) )` — Registers an image used by name: images in text (<img=name>), .nui <image>, and .nss url( name ) (background and border images). size is in logical pixels (in text, 0 means a square of the font size). Unregistered names leave only the space in text and are not drawn in backgrounds and borders

#### `inline_image`(struct)

```cpp
struct inline_image
```

One image registered by name

- `image_name name` — Name
- `u32 texture = shader::invalid_index` — Texture bindless index
- `glm::vec2 size = glm::vec2( 0.0f )` — Size (logical pixels)

- `const inline_image* find_inline_image( image_name name ) const noexcept` — The image with the name (nullptr if not registered)
- `const inline_image* find_inline_image( std::string_view name ) const noexcept` — The image with the name (nullptr if not registered)
- `void set_text_content( node n, const text_content& content )` — Changes the contents of a text element
- `const text_content* text_settings( node n ) const noexcept` — Style of a text element (after style sheets; result of the last update()). nullptr if not a text element
- `void set_image( node n, const image_content& content )` — Changes the contents of an image element
- `void set_canvas( node n, canvas_painter painter )` — Replaces the drawing function of a canvas element
- `void set_language( node n, std::string_view tag )` — Element language (BCP 47; HTML lang, the .nui lang attribute). Descendant text elements choose fonts by the language of the nearest ancestor (including self) (font_library::fonts( family, language ); chooses CJK glyph forms by language). Empty means the ancestor's; if none, font_library's current language. Changing it re-lays out descendant text elements
- `const std::string& language( node n ) const noexcept` — Language set on the element (not including its ancestors')
- `std::string_view effective_language( node n ) const noexcept` — What is used for text layout (including what is inherited from ancestors)
- `void set_tooltip( node n, std::string_view text )` — Description of an element (the tooltip attribute in .nui). ui::tooltip (ne/ui/tooltip.h) shows it; the document only holds the text. Empty means none. Not shown for elements that are not hit-tested (set visual_style::hit_testable to true for text elements)
- `const std::string& tooltip( node n ) const noexcept` — What was set on the element (not that of ancestors)
- `void set_scroll( node n, glm::vec2 offset )` — Content offset of an overflow::scroll element (logical pixels; clamped to 0..content size − inner size)
- `glm::vec2 scroll( node n ) const noexcept` — Scroll amount
- `glm::vec2 scroll_range( node n ) const noexcept` — Maximum scroll amount (after update())
- `void update( glm::vec2 viewport, float factor = 1.0f, float delta_time = 0.0f )` — Computes layout (only changed subtrees). viewport is in physical pixels, scale is the multiplier applied to logical pixels (DPI). Advances transitions by delta_time (seconds)
- `bool animating() const noexcept` — A transition or keyframe animation is in progress (keep drawing)
- `rect bounds( node n ) const noexcept` — Result of update() (physical pixels, origin top-left of the screen; includes scrolling)
- `rect content_bounds( node n ) const noexcept` — The content rectangle (inside padding and borders)
- `const text_layout* text_layout_of( node n ) const noexcept` — Text layout (nullptr if not a text element)
- `bool displayed( node n ) const noexcept` — Neither the element nor its ancestors are display: none (alive)
- `bool visible( node n ) const noexcept` — displayed() and visibility is visible (visual_style::visible of self or the nearest ancestor)
- `transform_2d screen_transform( node n ) const noexcept` — Combined transform of the element and its ancestors (including animated values). Apply to bounds() etc. to get screen positions
- `void paint( draw_list& list ) const` — Draws (in element order; registered widgets' paint_overlay() afterwards; call after update())
- `void add_component( document_component& component )` — A widget participating in updates (document_component). Adding the same one twice keeps one
- `void remove_component( document_component& component ) noexcept` — Removes a widget
- `std::optional<rect> text_input_area() const` — IME position of the first registered widget receiving text input, and whether any widget committed a composition
- `bool committed_composition() const` — IME composition was committed this frame
- `node hit_test( glm::vec2 point ) const noexcept` — Frontmost element containing the point (nothing outside clips; elements with hit_testable false are skipped)
- `std::optional<scrollbar_parts> scrollbar( node n, int axis ) const noexcept` — Scrollbar (axis 0: horizontal, 1: vertical). Empty if it cannot scroll that way or visual_style::scrollbar.visible is false. Thickness is the hit-test thickness (hover_width)
- `scrollbar_hit hit_test_scrollbar( glm::vec2 point ) const noexcept` — Frontmost scrollbar under a point
- `void set_scrollbar_state( node n, int axis, scrollbar_state bar_state ) noexcept` — Changes only how the scroll bar is drawn (no relayout)
- `scrollbar_state scrollbar_state_of( node n, int axis ) const noexcept` — How a scrollbar is drawn (axis 0 horizontal, 1 vertical)
- `const layout_statistics& statistics() const noexcept` — Statistics
- `float scale() const noexcept` — Scale from the last update() (DPI)

#### `style_conflict`(struct)

```cpp
struct style_conflict
```

If the same field of the same element is written with different values by a C++ style (a non-default value) and a rule, the rule's value wins (the C++ value is unused). When reporting is on, the first time a rule/field pair does this it is logged and kept in style_conflicts() (a development aid to find places decided in two locations; equal values are not reported; checks on every cascade, so it is slower; the editor uses it in debug builds)

- `std::string selector` — Selector of the conflicting rule
- `std::string origin` — Where the rule was written (file name:line; empty for rules added in C++)
- `style_property property` — The field that conflicted

- `void set_report_style_conflicts( bool on ) noexcept` — Records conflicts between C++ styles and rules
- `std::span<const style_conflict> style_conflicts() const noexcept` — Recorded conflicts

### Functions, constants, type aliases and macros

- `using canvas_painter = std::function<void( draw_list&, const canvas_context& )>` — Function that draws a canvas element's contents (called in document::paint() after the background and before children; inside the clip if overflow is hidden / scroll)

<a id="ne-ui-draw_list-h"></a>

## `ne/ui/draw_list.h`

ui::draw_list: list of UI draw commands (one frame's worth). ne.ui (ne/ui/render_feature.h) draws it with one instanced draw (split before shapes that blur what is behind).

- Built on the game thread and passed to the render thread in the frame packet (not modified while drawing). clear() keeps allocated storage, so hold one per packet and reuse it every frame.
- Coordinates are pixels (origin top-left, right and down positive). Later additions are drawn in front.
- Commands are packed into the GPU form (shader::ui_primitive) when added. Shapes outside the clip are dropped here.
- Clips can be nested. Outer clips stack as rectangles; corner rounding applies only from the innermost.
- Transforms (push_transform; transform_2d) apply to subsequent commands. For scale and translation only, they are applied to coordinates, and lengths such as width, radius and blur are multiplied by the geometric mean of the horizontal and vertical scales (approximate for unequal scales). If rotated, a transform table index is attached and the shader moves them.

### `ne::ui::color`(struct)

```cpp
struct color
```

Color (sRGB 8-bit, not premultiplied). Same as CSS #rrggbbaa

- `u8 r = 0` — Red
- `u8 g = 0` — Green
- `u8 b = 0` — Blue
- `u8 a = 255` — Opacity
- `static constexpr color rgb( u32 hex ) noexcept` — Makes a color from hexadecimal 0xRRGGBB (opaque)
- `static constexpr color rgba( u32 hex ) noexcept` — Makes a color from hexadecimal 0xRRGGBBAA
- `static constexpr color white() noexcept` — White
- `static constexpr color transparent() noexcept` — Transparent
- `constexpr color with_alpha( float alpha ) const noexcept` — Multiplies opacity (0–1)
- `constexpr u32 packed() const noexcept` — Form of shader::ui_primitive (r is the lowest byte)
- `constexpr bool visible() const noexcept` — Visible (opacity not 0)

### `ne::ui::rect`(struct)

```cpp
struct rect
```

Rectangle (min..max)

- `glm::vec2 min = glm::vec2( 0.0f )` — Top-left
- `glm::vec2 max = glm::vec2( 0.0f )` — Bottom-right
- `static rect from_size( const glm::vec2& position, const glm::vec2& extent ) noexcept` — Creates from position and size
- `float width() const noexcept` — Width
- `float height() const noexcept` — Height
- `glm::vec2 size() const noexcept` — Size
- `bool empty() const noexcept` — Width or height is 0 or less
- `rect expanded( float amount ) const noexcept` — Expands each side outward by amount (shrinks inward if negative)
- `rect translated( const glm::vec2& offset ) const noexcept` — Offset rectangle
- `bool overlaps( const rect& other ) const noexcept` — Overlaps
- `bool contains( const glm::vec2& point ) const noexcept` — Point is inside (min inclusive, max exclusive)
- `bool contains( const rect& other ) const noexcept` — Contains other
- `rect intersection( const rect& other ) const noexcept` — Intersection

### `ne::ui::corner_radii`(struct)

```cpp
struct corner_radii
```

Corner radii (pixels). If they do not fit the sides, all are scaled down by the same ratio, as in CSS

- `float top_left = 0.0f` — Top-left
- `float top_right = 0.0f` — Top-right
- `float bottom_right = 0.0f` — Bottom-right
- `float bottom_left = 0.0f` — Bottom-left
- `static constexpr corner_radii all( float radius ) noexcept` — Same radius for all corners
- `constexpr corner_radii scaled( float k ) const noexcept` — Multiplies by k
- `constexpr bool any() const noexcept` — Some corner is rounded

### `ne::ui::border_side`(struct)

```cpp
struct border_side
```

One border side (width in pixels; 0 means not drawn)

- `float width = 0.0f` — Width
- `color fill = color::transparent()` — Color
- `constexpr bool visible() const noexcept` — Visible

### `ne::ui::border_style`(struct)

```cpp
struct border_style
```

Border (width and color per side; like CSS border-top etc.). Drawn inside the rectangle

- `border_side top` — Top side
- `border_side right` — Right side
- `border_side bottom` — Bottom side
- `border_side left` — Left side
- `static constexpr border_style all( float width, color c ) noexcept` — Same for all sides
- `constexpr bool uniform() const noexcept` — All four sides are the same
- `constexpr bool visible() const noexcept` — Some side is visible
- `constexpr bool same_widths( const border_style& o ) const noexcept` — Widths are equal (colors not compared; width affects layout)
- `constexpr border_style scaled( float k ) const noexcept` — Multiplies by k
- `constexpr border_style with_alpha( float alpha ) const noexcept` — Multiplies the four sides' colors by opacity (color::with_alpha())

### `ne::ui::offset_length`(struct)

```cpp
struct offset_length
```

Sum of pixels and a percentage (offsets: left etc. and translate). The percentage reference is decided by the user of the value. Kept as a sum so that values between px and % can also be represented (same as CSS calc() interpolation)

- `float pixels = 0.0f` — Pixel part (logical pixels)
- `float ratio = 0.0f` — Percentage part (0–100)
- `constexpr offset_length( float px, float percent = 0.0f ) noexcept` — From pixels and a percentage (a plain number is px)
- `static constexpr offset_length percent( float v ) noexcept` — Percentage only
- `constexpr float resolve( float reference, float scale ) const noexcept` — Value in physical pixels (reference: physical pixels the percentage refers to; scale: logical pixel scale)

### `ne::ui::offset_2d`(struct)

```cpp
struct offset_2d
```

Horizontal and vertical offset_length (translate, object-position, gradient center)

- `offset_length x` — Horizontal
- `offset_length y` — Vertical
- `constexpr offset_2d( glm::vec2 px ) noexcept` — From pixels
- `glm::vec2 resolve( glm::vec2 reference, float scale ) const noexcept` — Value in physical pixels (percentages refer to the width and height of reference)

### `ne::ui::gradient_stop`(struct)

```cpp
struct gradient_stop
```

One gradient color. position is where it sits along the gradient (a percentage 0–100 plus pixels). If absent, the first is 0%, the last is 100%, and the ones between divide the gap evenly (as in CSS). A position before the previous color moves to the same place as the previous color

- `color fill` — Color
- `std::optional<offset_length> position` — Position

### `ne::ui::gradient_style`(struct)

```cpp
struct gradient_style
```

Gradient (CSS linear-gradient, radial-gradient, conic-gradient and their repeating- forms)

- `enum class shape : u8 { linear, radial, conic }` — Along a line / outward from the center / once clockwise around the center
- `enum class extent : u8 { farthest_corner, closest_corner, farthest_side, closest_side, lengths }` — Where radial reaches 100% (farthest corner / closest corner / farthest side / closest side / the lengths in radius)
- `shape kind = shape::linear` — Shape
- `std::vector<gradient_stop> stops` — Colors (two or more; one gives a solid color)
- `float angle = 180.0f` — Degrees. linear: 0 = bottom to top, 90 = left to right, 180 = top to bottom. conic: starting direction (0 = up)
- `glm::vec2 corner = glm::vec2( 0.0f )` — Points linear at a corner (CSS to top right etc.; right and down are 1). The direction follows from the aspect ratio so that the 50% line passes through the two neighboring corners. 0 uses angle
- `offset_2d center` — Center of radial and conic (the middle by default)
- `bool circle = false` — Makes radial a circle (false gives an ellipse with the proportions of the rectangle)
- `extent size = extent::farthest_corner` — Size of radial
- `offset_2d radius` — Horizontal and vertical radii when size is lengths (percentages refer to the width and height; circle uses x only)
- `bool repeating = false` — Repeats from the first color to the last
- `static gradient_style linear( color from, color to, float angle = 180.0f )` — Two-color linear gradient
- `static gradient_style radial( color from, color to )` — Two-color radial gradient
- `bool visible() const noexcept` — Has a visible color
- `gradient_style scaled( float k ) const` — Multiplies pixel values by k
- `gradient_style with_alpha( float alpha ) const` — Multiplies the colors by opacity

### `ne::ui::box_style`(struct)

```cpp
struct box_style
```

Rounded rectangle. Borders are drawn inside (CSS box-sizing: border-box). gradient is used instead of fill if present

- `color fill = color::transparent()` — Fill color
- `std::optional<gradient_style> gradient` — Gradient (instead of fill if present)
- `corner_radii radius` — Corner radii
- `border_style border` — Border
- `box_style scaled( float k ) const` — Multiplies pixel values by k

### `ne::ui::image_style`(struct)

```cpp
struct image_style
```

Image (Texture2D by bindless index; assumes an sRGB format). Multiplied by tint

- `color tint = color::white()` — Multiplied color
- `corner_radii radius` — Corner radii
- `border_style border` — Border
- `rect uv = { glm::vec2( 0.0f ), glm::vec2( 1.0f ) }` — Texture region used (UV)
- `bool repeat_x = false` — Repeats the image when uv goes outside 0–1 horizontally (extends the edge color if false)
- `bool repeat_y = false` — Repeats the image when uv goes outside 0–1 vertically
- `image_style scaled( float k ) const noexcept` — Multiplies pixel values by k

### `ne::ui::nine_slice_style`(struct)

```cpp
struct nine_slice_style
```

Image frame (CSS border-image). Splits the image into 3 × 3: corners as is, edges and middle stretched or tiled (one shape)

- `color tint = color::white()` — Multiplied color
- `glm::vec4 widths = glm::vec4( 0.0f )` — Frame thickness (left, top, right, bottom; pixels; shrunk by one factor if it does not fit)
- `glm::vec4 source = glm::vec4( 0.0f )` — Matching width in the image (left, top, right, bottom; the image size is 1)
- `glm::vec2 tiles = glm::vec2( 0.0f )` — Number of tiles in between (horizontal, vertical; 0 stretches one; tiled from the center if not an integer)
- `bool fill = false` — Also draws the middle
- `nine_slice_style scaled( const glm::vec2& k ) const noexcept` — Multiplies by the horizontal and vertical factors

### `ne::ui::backdrop_style`(struct)

```cpp
struct backdrop_style
```

Changes what is seen behind (blur(), brightness() and saturate() of CSS backdrop-filter), e.g. to blur what is behind a translucent window

- `float blur = 0.0f` — σ of the blur (pixels; same as CSS blur(); corresponds to half the blur of box-shadow)
- `float brightness = 1.0f` — Brightness multiplier
- `float saturation = 1.0f` — Saturation multiplier (0 is grayscale)
- `constexpr bool visible() const noexcept` — Changes anything
- `constexpr backdrop_style scaled( float k ) const noexcept` — Multiplies only the blur by k

### `ne::ui::shadow_style`(struct)

```cpp
struct shadow_style
```

Shadow. Same meaning as CSS box-shadow: offset by offset, expanded by spread, blurred over blur (σ = blur / 2)

- `color shadow = color::rgba( 0x00000066 )` — Shadow color
- `glm::vec2 offset = glm::vec2( 0.0f )` — Offset
- `float blur = 0.0f` — Blur amount
- `float spread = 0.0f` — Spread amount
- `corner_radii radius` — Corner radii of the shadow-casting rectangle
- `bool inset = false` — Makes it a shadow inside the rectangle (from the edge inward; spread grows it inward)
- `shadow_style scaled( float k ) const noexcept` — Multiplies pixel values by k

### `ne::ui::line_cap`(enum)

```cpp
enum class line_cap : u8
```

Line cap shape

- `butt` — Cut at the end
- `round` — Makes the ends semicircles
- `square` — Extended by half the width, then cut

### `ne::ui::line_style`(struct)

```cpp
struct line_style
```

Line. If thinner than 1 pixel, drawn 1 pixel wide with opacity reduced by the width fraction. If gap is greater than 0, dashed: repeats a dash-length line and a gap-length space (cap shape applies; round with dash 0 gives round dots; dash length excludes the cap). dash_offset is the pattern position at the start (animate it to make it flow)

- `color stroke = color::white()` — Color
- `float width = 1.0f` — Width
- `line_cap cap = line_cap::butt` — Cap shape
- `float dash = 0.0f` — Dash length (0 is solid)
- `float gap = 0.0f` — Gap length
- `float dash_offset = 0.0f` — Dash start offset
- `line_style scaled( float k ) const noexcept` — Multiplies pixel values by k

### `ne::ui::bezier_style`(struct)

```cpp
struct bezier_style
```

Bezier curve (ne/ui/bezier.h). Width, caps and dashes as in line_style. With stroke_end, color changes from stroke at the start to stroke_end at the end along the curve parameter (output and input type colors of node editor wires, ...). Cubics are drawn as a chain of quadratics within tolerance (pixels) (one quadratic per shape). The dash pattern continues by each quadratic's length (within one it advances by parameter, so dash lengths are slightly uneven)

- `color stroke = color::white()` — Color
- `std::optional<color> stroke_end` — End color (varies along the line if present)
- `float width = 1.0f` — Width
- `line_cap cap = line_cap::butt` — Cap shape
- `float dash = 0.0f` — Dash length (0 is solid)
- `float gap = 0.0f` — Gap length
- `float dash_offset = 0.0f` — Dash start offset
- `float tolerance = 0.1f` — Maximum error when splitting curves (pixels)
- `bezier_style scaled( float k ) const noexcept` — Multiplies pixel values by k

### `ne::ui::plot_mode`(enum)

```cpp
enum class plot_mode : u8
```

How a graph is drawn (polyline, min/max band, auto)

- `automatic` — lines if points are fewer than 1/4 of the columns (pixels) and there is no fill; otherwise columns
- `columns` — One shape from a table of per-column min/max (one shape regardless of point count)
- `lines` — Connects points with line segments (one shape per segment; no fill)

### `ne::ui::plot_style`(struct)

```cpp
struct plot_style
```

Graph (polyline, waveform). Sample i's position: x from first at the left edge to first + count - 1 at the right edge; y from min_value at the bottom to max_value at the top

- `color line = color::white()` — Line color
- `float line_width = 1.0f` — 0 draws no line (columns width up to 2 × shader::ui_plot_max_reach)
- `color fill = color::transparent()` — Fill color between baseline and the line (columns only)
- `float baseline = 0.0f` — Fill baseline value
- `float min_value = -1.0f` — Value at the bottom
- `float max_value = 1.0f` — Value at the top
- `double first = 0.0` — Index of the sample placed at the left edge (fractional values start partway)
- `double count = 0.0` — Number of samples from left to right edge (0 means all)
- `plot_mode mode = plot_mode::automatic` — Drawing mode
- `plot_style scaled( float k ) const noexcept` — Multiplies only the line width by k

### `ne::ui::transform_2d`(struct)

```cpp
struct transform_2d
```

Transform (affine): p' = x_axis × p.x + y_axis × p.y + offset. Axis-aligned transforms (scale and translation) are applied to coordinates by draw_list. Rotated ones add shapes in their own coordinates with a transform table index (the vertex shader moves them; the pixel shader computes the shape in its own coordinates)

- `glm::vec2 x_axis = glm::vec2( 1.0f, 0.0f )` — Where ( 1, 0 ) maps to (the x axis)
- `glm::vec2 y_axis = glm::vec2( 0.0f, 1.0f )` — Where ( 0, 1 ) maps to (the y axis)
- `glm::vec2 offset = glm::vec2( 0.0f )` — Offset
- `static transform_2d scaling( const glm::vec2& factor, const glm::vec2& translation = glm::vec2( 0.0f ) ) noexcept` — Scale and translation
- `static transform_2d around( const glm::vec2& center, const glm::vec2& factor, const glm::vec2& translate, float degrees = 0.0f ) noexcept` — Scales by scale and rotates degrees (clockwise; y is down) around center, then moves by translate
- `glm::vec2 linear( const glm::vec2& v ) const noexcept` — Transforms only direction and length (no translation)
- `glm::vec2 apply( const glm::vec2& p ) const noexcept` — Transforms a point
- `rect apply( const rect& r ) const noexcept` — Rectangle enclosing the four transformed corners (as is if axis-aligned)
- `float determinant() const noexcept` — Determinant
- `float length_scale() const noexcept` — Multiplier applied to lengths (square root of the area ratio)
- `glm::vec2 scale() const noexcept` — Horizontal and vertical scale when axis-aligned
- `bool axis_aligned() const noexcept` — Not rotated (scale and translation only)
- `bool identity() const noexcept` — No transform
- `transform_2d then( const transform_2d& inner ) const noexcept` — Applies inner after this (inner is applied first)
- `transform_2d inverse() const noexcept` — Inverse

### `ne::ui::draw_table`(enum)

```cpp
enum class draw_table : u8
```

Tables of a draw_list. draw_table_count is their number

- `primitives` — Primitives
- `clips` — Clips (number 0 means "no clip")
- `transforms` — Rotated transforms (number 0 means "no transform")
- `borders` — Borders that differ per side (number 0 is unused)
- `gradient_stops` — Gradient colors
- `plot_columns` — Graph columns

### `ne::ui::draw_list`(class)

```cpp
class draw_list
```

List of UI draw commands (one frame's worth)

- `draw_list()` — Creates an empty owner
- `void clear() noexcept` — Clears commands (keeps allocated storage)
- `void reserve( std::size_t primitive_count )` — Reserves capacity for commands
- `void add_box( const rect& bounds, const box_style& style )` — Adds a rectangle
- `void add_image( const rect& bounds, u32 texture, const image_style& style = {} )` — Adds an image
- `void add_nine_slice( const rect& bounds, u32 texture, const nine_slice_style& style )` — Adds an image frame
- `void add_backdrop( const rect& bounds, const backdrop_style& style, const corner_radii& radius = {}, float opacity = 1.0f )` — Replaces what was drawn before (the game and the UI so far) inside bounds with a blurred version etc. Put a translucent background on top. Colors outside bounds do not mix in (mirrored at the edges, as in CSS). Screen UI only; draws nothing on panels in 3D space
- `void add_shadow( const rect& box, const shadow_style& style )` — box: the shadow-casting rectangle. Outer shadows are drawn only outside the box (they do not show through a translucent box); they go under it, so add them first; add inset ones after the background (box is then the inside of the border)
- `void add_text( const glm::vec2& position, const text_layout& text, const text_style& style )` — Draws laid-out text (ne/ui/text.h) at position (top-left of the text_layout). One shape per glyph. Text in one draw_list must come from the same glyph_atlas (same text_system)
- `void add_text( const glm::vec2& position, const text_layout& text, std::span<const text_style> styles )` — Draws with per-range styles (text_span::style). A glyph's style is styles[ text_glyph::style ] (styles[ 0 ] if out of range). Underlines and strikethroughs are drawn from text_layout::runs()
- `void add_line( const glm::vec2& from, const glm::vec2& to, const line_style& style )` — Line segment (one shape; the pixel shader computes the shape from the distance to the segment)
- `void add_polyline( std::span<const glm::vec2> points, const line_style& style )` — Polyline (one shape per segment; joins filled with semicircles; style.cap applies only to the two ends; dash pattern continues across joins). With translucency, overlapping joins are slightly darker
- `void add_bezier( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3, const bezier_style& style )` — Cubic and quadratic Bezier curves (p0 → p3 / p0 → p2). The pixel shader computes the shape from the distance to quadratic curves (smooth at any width or zoom). Joins between split quadratics divide pixels by planes along the end tangents, so translucent curves neither overlap nor darken
- `void add_quadratic( const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const bezier_style& style )` — Adds a quadratic Bezier curve
- `void add_plot( const rect& bounds, std::span<const float> samples, const plot_style& style )` — Graph (inside bounds, a polyline of samples and a fill below it). In columns mode, for each visible column a table of "min and max of the polyline within the column, and values at both column edges" is drawn as one shape (columns outside the clip are not built). Lines are smoothed by distance to the shape (the segments themselves when points are few; with many points, per-column vertical ranges and envelopes connecting adjacent columns)
- `void add_plot( const rect& bounds, const waveform_summary& samples, const plot_style& style )` — Adds a graph
- `void push_clip( const rect& bounds, const corner_radii& radius = {} )` — Clip (until pop_clip(), subsequent commands draw only inside this rounded rectangle)
- `void pop_clip()` — Pops one clip
- `void push_transform( const transform_2d& t )` — Transform (until pop_transform(), applied to subsequent commands; combined with outer ones when nested)
- `void pop_transform()` — Pops one transform
- `const transform_2d& current_transform() const noexcept` — Current transform
- `std::span<const shader::ui_primitive> primitives() const noexcept` — Commands (form sent to the GPU)
- `std::span<const shader::ui_clip> clips() const noexcept` — Clips (number 0 means "no clip")
- `std::span<const shader::ui_transform> transforms() const noexcept` — Rotated transforms (number 0 means "no transform")
- `std::span<const glm::vec4> plot_columns() const noexcept` — Graph columns (y of top, bottom, left edge, right edge)
- `std::span<const shader::ui_border> borders() const noexcept` — Borders that differ per side (number 0 is unused)
- `rect bounds_of( const shader::ui_primitive& primitive ) const noexcept` — Area a primitive draws (after transform and clip; without the 1-pixel antialiasing margin)
- `std::span<const shader::ui_gradient_stop> gradient_stops() const noexcept` — Gradient colors
- `std::array<std::span<const std::byte>, draw_table_count> tables() const noexcept` — Bytes of every table (in draw_table order; written to the GPU)
- `bool empty() const noexcept` — No commands
- `u64 content_hash() const noexcept` — Hash of what is drawn (commands, clips, transforms, graph columns). If the same as the previous frame, the screen need not be redrawn (editor, launcher)
- `u32 culled_count() const noexcept` — Number of commands dropped for being outside the clip
- `u32 clip_depth() const noexcept` — Clip depth
- `const glyph_atlas* atlas() const noexcept` — Glyph outline data (nullptr if there is no text)

#### `marker`(struct)

```cpp
struct marker
```

Command copying (ui::document reuses the previous frame's commands for unchanged subtrees). mark() records the start and end of a range, and replay() appends the commands added in that range to another draw_list. Copying is allowed only when the clip state (replay_state) matches the one when the range was added, and neither is inside a transform

- `std::array<u32, draw_table_count> sizes` — Size of each table (primitives, clips and so on)
- `u32 culled = 0` — Number of dropped commands
- `u32 entry_clip = 0` — Clip index when recorded (0 if not inside a clip)
- `u32 operator[]( draw_table t ) const noexcept` — Size of table t

#### `replay_state`(struct)

```cpp
struct replay_state
```

Current clip (range combined with outer clips, and the inner area that needs no clipping). Determines how range commands are dropped and their clip index

- `bool clipped = false` — Clipping
- `rect bounds` — Clip range
- `rect inner` — Inner area that needs no clipping

- `marker mark() const noexcept` — Records the current position
- `replay_state current_replay_state() const noexcept` — Current clip state
- `bool can_replay() const noexcept` — Commands can be replayed (not inside a transform)
- `void replay( const draw_list& source, const marker& from, const marker& to )` — Appends source's commands [from, to) (and clips, transforms, borders and graph columns added in between). Indices are renumbered

### Functions, constants, type aliases and macros

- `inline color mix( color a, color b, float t ) noexcept` — Mixes two colors by t (0–1). Mixed premultiplied (going from transparent to a color does not darken midway; with equal opacity it matches ordinary mixing)
- `corner_radii fit_radii( const corner_radii& radius, const glm::vec2& size ) noexcept` — Corner radii scaled to fit the side lengths (as in CSS, all scaled by the ratio of the overflowing side)

<a id="ne-ui-font-h"></a>

## `ne/ui/font.h`

Font assets (loaded .nfont) and their storage.

Contents are the original font file and a HarfBuzz font opened on it (src/ui/harfbuzz.h). Loading (load) happens on workers, and loaded fonts may be read from any thread (they are not modified). Glyph layout and outline data are handled by ui::text_system (ne/ui/text.h).

### `ne::ui::font_metrics`(struct)

```cpp
struct font_metrics
```

Vertical metrics (font units; 1 em = units_per_em). y is up

- `u32 units_per_em = 1000` — Font units per em
- `float ascender = 0.0f` — From the baseline to the top (positive; font units)
- `float descender = 0.0f` — From the baseline to the bottom (negative; font units)
- `float line_gap = 0.0f` — Amount added between lines (font units)
- `float underline_offset = 0.0f` — From baseline to the top of the underline (negative is down; -0.1em if the font lacks it)
- `float underline_thickness = 0.0f` — Underline thickness (font units; 0.05em if the font has none)
- `float strikeout_offset = 0.0f` — From baseline to the top of the strikethrough (0.3em if the font lacks it)
- `float strikeout_thickness = 0.0f` — Strikeout thickness (font units; the same as the underline if the font has none)

### `ne::ui::font_weight_range`(struct)

```cpp
struct font_weight_range
```

Weight range (wght axis; values 100–900). Fonts without the axis have min = base = max (synthetic bold when bolder)

- `float min = 400.0f` — Thinnest weight
- `float base = 400.0f` — Weight when loaded (weight of .nfont / font_file_options; 0 means 400, or the axis default if outside the axis range)
- `float max = 400.0f` — Heaviest weight
- `bool variable = false` — A variable font (has a wght axis)

### `ne::ui::font_file_options`(struct)

```cpp
struct font_file_options
```

Settings for font::from_font_file()

- `u32 face_index = 0` — Index of the face to use in a TTC (a file bundling several fonts)
- `float weight = 0.0f` — Variable font weight (wght axis). 0 means 400 (CSS normal; the axis default if outside the axis range)
- `guid id` — Creates a new one if empty (the glyph cache is keyed by font id, so do not give different fonts the same id)

### `ne::ui::font`(class)

```cpp
class font
```

Font (a loaded .nfont)

- `static constexpr std::string_view asset_type = "font"` — Name of the asset type in the list (asset_manifest.txt) (asset::file_assets uses it to check the type)
- `static constexpr std::string_view label = "フォント"` — Name of the asset type shown in logs
- `static result<font> load( std::vector<std::byte> file, const guid& font_id )` — Validates and loads a cooked file (.nfont)
- `static result<font> from_font_file( std::vector<std::byte> font_file, const font_file_options& options = {} )` — Creates directly from an original font file (TTF / OTF / TTC) (for tests and tools)
- `const guid& id() const noexcept` — Asset GUID
- `const font_metrics& metrics() const noexcept` — Vertical metrics
- `const font_weight_range& weight_range() const noexcept` — Weight range
- `u32 glyph_count() const noexcept` — Number of glyphs
- `bool has_glyph( char32_t codepoint ) const noexcept` — Has a glyph for that character (used to decide fallback)

#### `impl`(struct)

```cpp
struct impl
```

Implementation (only inside engine/src/ui)

- `const impl& internal() const noexcept` — Implementation (only inside engine/src/ui)

### Functions, constants, type aliases and macros

- `using font_asset = asset::asset<font>` — Font asset reference
- `using font_assets = asset::file_assets<font>` — Font asset storage (asynchronous loading; asset/file_assets.h)

<a id="ne-ui-font_library-h"></a>

## `ne/ui/font_library.h`

Font families and languages. Decide which font UI text elements use.

```cpp
ui::font_library fonts;
fonts.add( "body", noto_jp, { "ja" } );                             // with a language, used first for that language
fonts.add( "body", noto_sc, { "zh-Hans", "zh-CN", "zh-SG", "zh" } );
fonts.add( "body", noto );                                          // without a language (any language)
fonts.add( "title", my_title_font );                                // a font family of your own choosing
fonts.set_language( "ja-JP" );                                      // changing it makes UIs in use re-lay out text
doc.set_fonts( fonts );   // document / immediate / ui_root / title_bar; fonts must outlive them
```

- Family order (glyphs are searched from the front; text_system::layout() fallback): fonts matching the current language (more specific tags first; language_fallbacks() in ne/core/language.h) → fonts without a language → remaining fonts. Within each group, in order added. CJK characters have different glyph forms per language (Japanese vs. Chinese, ...), so language fonts go first to choose among them. Non-default families are followed by the default family's fonts (glyphs missing from a title font come from the body font)
- Text elements choose a family with text_content::family (style sheet font-family, rich text <font=…>, immediate's push_font()). Empty or unknown families use the default family (the first one added)
- If an element has its own language (document::set_language(), the .nui lang attribute; like HTML lang), it is laid out with that language instead of the current one (fonts( family, language )). So lists of language names ("简体中文", "한국어") show each in its own glyph forms
- Fonts are owned by whoever added them (must outlive font_library). Used on the game thread

### `ne::ui::font_library`(class)

```cpp
class font_library final : non_copyable
```

Table of font families and languages (decides the fonts used by text elements)

- `font_library() = default` — Creates an empty owner
- `void add( std::string_view family, const font& f, std::initializer_list<std::string_view> languages = {} )` — Appends font to family. With languages (BCP 47), it is used before language-less ones for those languages
- `void add( std::string_view family, const font& f, std::span<const std::string_view> languages )` — Adds a font to a family (with its languages)
- `void add_from( const font_library& other )` — Copies and adds other's families, fonts and languages (other's fonts are owned by whoever added them to other). clear() empties it
- `void clear()` — Clears
- `void set_language( std::string_view tag )` — Current language (BCP 47). Changing it rebuilds family orders and increments version()
- `const std::string& language() const noexcept` — Current language
- `std::span<const font* const> fonts( std::string_view family = {} ) const noexcept` — Order for family. Empty or unknown families use the default family (the first added; empty if none)
- `std::span<const font* const> fonts( std::string_view family, std::string_view tag ) const` — Order treating language (BCP 47) as the current language (same as fonts( family ) if empty). Remembered per language (rebuilt by add())
- `bool contains( std::string_view family ) const noexcept` — The family exists
- `const std::string& default_family() const noexcept` — Default family
- `u64 version() const noexcept` — Increments whenever orders change (add(), set_language()). Users detect re-layout through it

<a id="ne-ui-icons-h"></a>

## `ne/ui/icons.h`

ui::icons: line icons (built-in ones and ones the app adds with add_icons()). Thin line icons drawn on a 24×24 grid with 2-wide strokes (round caps and joins). Drawn with draw_list lines and circles, using neither images nor fonts, so they stay crisp at any size or scale.

```cpp
.nui:  <box class="button"><icon name="play" class="icon"/><text class="button-label">@card.run</text></box>
C++:   doc.create_icon( parent, "play" );
.nss:  .icon { width: 16px; height: 16px; }   size is the element's size (fitted to the inner square). Color is the text color (color; inherited from ancestors)
```

Shapes are written in a small path notation: M x y (start), L x y (line), Q cx cy x y (quadratic), Z (close to start), O cx cy r (circle).

### `ne::ui::icon_shape`(struct)

```cpp
struct icon_shape
```

Parsed shape (grid coordinates)

#### `segment`(struct)

```cpp
struct segment
```

One segment of a shape

##### `kind`(enum)

```cpp
enum class kind : u8
```

Segment kind (line, curve, circle)

- `line` — Straight line (points[ 0 ] → points[ 1 ])
- `quadratic` — points[ 0 ] → points[ 2 ] (control point points[ 1 ])
- `circle` — Center points[ 0 ], radius points[ 1 ].x

- `kind type = kind::line` — Kind
- `glm::vec2 points[ 3 ] = {}` — Points

- `std::vector<segment> segments` — Segments

### `ne::ui::icon_source`(struct)

```cpp
struct icon_source
```

Name and shape of an icon to add

- `std::string_view name` — Name
- `std::string_view path` — Shape (path notation)

### Functions, constants, type aliases and macros

- `inline constexpr float icon_grid = 24.0f` — Size of the icon grid (24 × 24)
- `inline constexpr float icon_stroke_width = 2.0f` — Stroke width on the grid
- `void add_icons( std::span<const icon_source> icons )` — Adds icons of the app (names and shapes are copied). They work with <icon name> and create_icon() like the built-in ones. Call it before creating the screens that use them. To show them in the editor's UI preview too, call it where both the game and the editor pass at startup (such as the function that makes app::runtime_desc). Passing an added name again replaces its shape; a name of a built-in icon is logged and not added
- `std::span<const std::string_view> icon_names() noexcept` — List of icon names (valid until add_icons() is called)
- `const icon_shape* find_icon( std::string_view name ) noexcept` — Finds the icon with the name (nullptr if none)
- `icon_shape parse_icon_path( std::string_view path )` — Parses the path notation (on errors, up to what was parsed)
- `void paint_icon( draw_list& list, const icon_shape& icon, const rect& box, color stroke )` — Draws in the inner (centered) square of box (physical pixels)
- `canvas_painter icon_painter( std::string_view name )` — Drawing function of a canvas element (used by document::create_icon()). Unknown names are logged and nothing is drawn

<a id="ne-ui-immediate-h"></a>

## `ne/ui/immediate.h`

ui::immediate: immediate-mode UI (for debugging; a replacement for Dear ImGui).

```cpp
gui.begin_frame( input, dt );
if( gui.begin_window( "Stats" ) )
{
    gui.text( std::format( "FPS {:.0f}", fps ) );
    if( gui.button( "Reset" ) ) { ... }
    gui.checkbox( "Shadows", shadows );
    gui.slider( "Exposure", exposure, -4.0f, 4.0f );
}
gui.end_window();                     // call even if begin_window() returned false
gui.end_frame( viewport, dpi_scale );   // removes widgets not called and computes layout
gui.paint( draw_list );
```

- Internally a retained ui::document. Calls are mapped to elements by ID, and the same elements as the previous frame are reused (not rebuilt). Text is re-laid out only when it changes. Elements of widgets not called in a frame are removed in end_frame(). If the call order changes, element order is rearranged too.
- IDs are built from the label string and the ID stack (window, push_id). The part after ## in "Save##2" is not shown and only distinguishes. Widgets without labels (text, begin_row, ...) are identified by their order within the container. Using the same ID twice in one frame is logged.
- Appearance comes from the built-in style sheet (style() can add rules). Classes: window, window-title, window-content, button, checkbox, check-box, slider, slider-track, slider-fill, slider-input, separator, header, field, t (text), muted.
- Input is judged against the previous frame's layout (as with ui::interaction). Games do not use input while wants_pointer() / wants_keyboard() is true. Keyboard and gamepad focus navigation is off by default (it would clash with game controls).
- Windows: drag the title bar to move, ▾ to collapse, drag the bottom-right corner to resize, click to bring to front. Position, size and collapse state are remembered for the process lifetime even after the window disappears.
- Sliders: click or drag to change the value. Ctrl+click allows typing a number (Enter confirms, Esc cancels).
- Graphs (plot_lines / plot_histogram), progress (progress_bar), text input fields (input_text; for IME pass text_input_area() to window::set_text_input()), choices (combo; clicking shows the list on ui_root's popup layer; clicking outside, clicking the combo box again or Esc closes it), tables (begin_table / table_row; column widths are set by ratio), and color swatches (color_swatch).
- Right-click menus (ui::context_menu):

```cpp
    gui.plot_lines( "Frame", values );
    if( gui.begin_context_menu() )            // opens when the previous widget is right-clicked (Shift+F10). true while open
    {
        if( gui.menu_item( "Reset" ) ) { ... }
        gui.menu_item( "Pause", paused );   // check item (toggles when chosen)
        if( gui.begin_menu( "View" ) ) { gui.menu_item( "Lines" ); gui.end_menu(); }
        gui.menu_separator();
        gui.end_context_menu();
    }
Menus appear in ui_root's popup layer, and while open ui_root routes pointer and keys there (other widgets do not receive them).
While open, wants_pointer() / wants_keyboard() are also true. In the frame an item is chosen, that item's
menu_item() returns true (item IDs stack the menu ID with the labels of the item and its submenus).
```

Threads: used on the game thread. The painted draw_list is passed to the render thread.

### `ne::ui::tree_node_options`(struct)

```cpp
struct tree_node_options
```

Tree item (immediate::begin_tree_node())

- `bool leaf = false` — Has no children (no expand mark)
- `bool selected = false` — Shown as selected
- `bool default_open = false` — Open the first time it is shown

### `ne::ui::tree_node_result`(struct)

```cpp
struct tree_node_result
```

Result of tree_node() (open, clicked)

- `bool open = false` — Open (write children and call end_tree_node())
- `bool clicked = false` — The name was clicked (clicking the expand mark only toggles)

### `ne::ui::window_options`(struct)

```cpp
struct window_options
```

Window settings (position, size, ...)

- `glm::vec2 position = glm::vec2( 20.0f )` — Position when first shown (logical pixels)
- `glm::vec2 size = glm::vec2( 300.0f, 0.0f )` — Width and height (logical pixels; height 0 fits the contents)
- `bool collapsed = false` — Starts collapsed
- `bool resizable = true` — Resizable
- `bool docked = false` — Placed in a fixed location (inside a docking panel, ...): position and size are used as is every frame, no title bar or resize grip is shown, and it cannot be moved or collapsed. Height 0 cannot be used (clipped at size's height). Class docked

### `ne::ui::plot_options`(struct)

```cpp
struct plot_options
```

Graph (plot_lines / plot_histogram)

- `float min = 0.0f` — Bottom value of the vertical range (if min and max are equal, derived from the values)
- `float max = 0.0f` — Top value (0 is automatic)
- `float height = 60.0f` — Height of the graph (logical pixels)
- `color line = color::rgb( 0x7CF2B0 )` — Line color
- `color fill = color::rgba( 0x7CF2B030 )` — Fill under plot_lines' line (histogram uses line for bar color)
- `std::span<const float> guides` — Tick values (drawn as horizontal dotted lines; copied at call time)

### `ne::ui::input_text_options`(struct)

```cpp
struct input_text_options
```

input_text settings

- `u32 max_length = 0` — Maximum number of characters (0 is unlimited)
- `std::string_view placeholder` — Faint text shown when empty

### `ne::ui::immediate_settings`(struct)

```cpp
struct immediate_settings
```

immediate settings

- `interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false }` — Input settings
- `ui::clipboard* text_clipboard = nullptr` — Used for copy and paste in number input (nullptr disables)
- `ui_root* root = nullptr` — ui_root shared with other UI (pointer/keyboard routing and the popup layer). If nullptr, it owns one itself (when this is the only UI; raw input is passed to begin_frame( input, dt ), and paint() also draws the popup layer)
- `int order = 100` — Stacking order when registering with ui_root (larger is in front)

### `ne::ui::immediate`(class)

```cpp
class immediate final : non_copyable
```

Immediate-mode UI (for debugging; built by calling functions every frame)

- `explicit immediate( text_system& text_engine, const immediate_settings& settings = {} )` — Creates it with a text_system
- `void set_fonts( const font_library& fonts )` — Families and language (font_library.h; must outlive immediate)
- `style_sheet& style() noexcept` — Application-layer style sheet (stacked after the built-in appearance; wins at equal specificity). Call style_changed() after adding rules
- `void style_changed() noexcept` — Notifies that styles changed
- `void begin_frame( const platform::input_state& frame_input, float delta_time )` — --- One frame --- With its own ui_root: pass raw input (keep it alive until end_frame())
- `void begin_frame( float delta_time )` — With a shared ui_root: call after root.begin_frame() (input is root.input( layer() ))
- `void end_frame( glm::vec2 viewport, float scale )` — viewport is in physical pixels, scale is the DPI multiplier
- `void paint( draw_list& list ) const` — Draws
- `bool wants_pointer() const noexcept` — Usable right after begin_frame() (to decide whether to pass input to the game UI). The pointer is over a window, or a button is held (capturing)
- `bool capturing() const noexcept` — Held down (an element or scrollbar; interaction::capturing)
- `bool wants_keyboard() const noexcept` — Typing text or numbers (focus is in an input field), or a right-click menu is open
- `bool took_press() const noexcept` — A window was clicked this frame. The game UI drops focus (so text does not go into both input fields)
- `std::optional<rect> text_input_area() const noexcept` — IME candidate window position (caret; physical pixels). None if not typing. Use after end_frame()
- `bool wants_text_input() const noexcept` — Whether to use the IME (window::set_text_input)
- `bool committed_composition() const noexcept` — An input field lost focus mid-composition and committed the composition into that field (call window::cancel_composition())
- `platform::cursor_shape cursor() const noexcept` — Cursor shape suited to the hovered widget
- `bool animating() const noexcept` — Animating
- `void push_id( std::string_view id )` — Pushes a string onto the ID stack (to tell apart widgets with the same label)
- `void push_id( i64 id )` — Pushes onto the ID stack
- `void pop_id()` — Pops from the ID stack
- `void push_font( std::string_view family )` — --- Font family --- Uses family from the font_library passed to set_fonts() for the text of subsequent widgets (until pop_font(); nestable). Remembered per widget and re-laid out only when the family changes
- `void pop_font()` — Pops the font
- `bool begin_window( std::string_view title, const window_options& options = {}, bool* open = nullptr )` — --- Windows and layout --- true if contents should be drawn (false if collapsed). Call end_window() either way. With open, shows × and sets *open to false when pressed
- `void end_window()` — Ends a window
- `void begin_row()` — Starts placing widgets side by side (until end_row())
- `void end_row()` — Ends a row
- `void separator()` — Separator line
- `bool collapsing_header( std::string_view label, bool default_open = false )` — Collapsible header. true if open (call contents next; not nested)
- `tree_node_result begin_tree_node( std::string_view label, const tree_node_options& options = {} )` — Tree item. If open, write children (widgets or further tree items) and call end_tree_node(). Children are indented
- `void end_tree_node()` — Ends a tree node
- `void text( std::string_view content )` — Shows text
- `template <class... Args> void text( std::format_string<Args...> format, Args&&... args )` — Shows text (std::format style)
- `void text_muted( std::string_view content )` — Shows text in a faint color
- `void label_value( std::string_view label, std::string_view value )` — Shows a name on the left and a value on the right
- `bool button( std::string_view label )` — Button (true when pressed)
- `bool checkbox( std::string_view label, bool& value )` — Checkbox (true when changed)
- `bool slider( std::string_view label, float& value, float min, float max, int decimals = 3 )` — true if the value changed. decimals is the number of decimal places shown
- `bool slider( std::string_view label, int& value, int min, int max )` — Integer slider (true if changed)
- `bool drag_float( std::string_view label, float& value, float speed = 0.01f, int decimals = 3 )` — Unbounded number: dragging left/right changes it by speed per pixel. Ctrl+click to type a number. true if changed
- `bool drag_int( std::string_view label, int& value, float speed = 0.1f )` — Integer changed by dragging (true if changed)
- `void plot_lines( std::string_view label, std::span<const float> values, const plot_options& options = {} )` — Line graph (values are copied at call time). The samples version shows part with first / count (keep alive until paint())
- `void plot_lines( std::string_view label, const waveform_summary& samples, double first, double count, const plot_options& options = {} )` — Line graph
- `void plot_histogram( std::string_view label, std::span<const float> values, const plot_options& options = {} )` — Bar graph
- `void progress_bar( float fraction, std::string_view overlay = {} )` — Progress bar (fraction is 0–1)
- `bool input_text( std::string_view label, std::string& value, const input_text_options& options = {} )` — Text input field (true when changed)
- `bool combo( std::string_view label, int& index, std::span<const std::string_view> items )` — Combo box (true when a choice is made)
- `void begin_table( std::string_view id, std::span<const float> weights = {} )` — Table: after begin_table(), call table_row() once per row. Column widths are in the ratio of weights (equal if empty)
- `void table_row( std::span<const std::string_view> cells, bool header = false )` — Table row
- `void end_table()` — Ends a table
- `void color_swatch( std::string_view label, color value )` — Color swatch
- `bool begin_context_menu( std::string_view id = {} )` — --- Right-click menu --- Opens when the previous widget (last_node()) is requested by right click, Shift+F10 or the Application key; true while open. If true, write contents and call end_context_menu(). id distinguishes two menus on the same widget
- `void end_context_menu()` — Ends a right-click menu
- `bool menu_item( std::string_view label, std::string_view shortcut = {}, bool enabled = true )` — Menu item (true when chosen)
- `bool menu_item( std::string_view label, bool& checked, bool enabled = true )` — A menu item with a check (when chosen, flips checked and returns true)
- `bool begin_menu( std::string_view label, bool enabled = true )` — Submenu: write contents regardless of whether it is open (so it can appear immediately on hover). If true, call end_menu()
- `void end_menu()` — Ends a menu
- `void menu_separator()` — Menu separator
- `bool context_menu_open() const noexcept` — A right-click menu is open
- `const document& doc() const noexcept` — Element tree
- `interaction& input() noexcept` — Input
- `ui::context_menu& menu() noexcept` — Right-click menu
- `node combo_list() const noexcept` — Open choice list (an element in the popup layer; invalid if none) and rows
- `node combo_row( std::size_t index ) const noexcept` — Row of a combo box list
- `ui_layer layer() const noexcept` — The layer registered with ui_root
- `ui_root& root() noexcept` — The ui_root that manages the popup layer
- `node last_node() const noexcept` — Outermost element of the previously called widget
- `u32 id_conflicts() const noexcept` — Number of times the same ID was used twice in one frame
- `u32 created_count() const noexcept` — Number of elements created (outermost elements of widgets; cumulative)
- `std::size_t widget_count() const noexcept` — Number of widgets
- `node place( widget_id id, const std::function<node( node parent )>& make )` — Places an element reused by ID in the current container (created with make if absent). Used when adding widgets
- `widget_id make_id( std::string_view label ) const noexcept` — Builds an ID from a label

### Functions, constants, type aliases and macros

- `using widget_id = u64` — Widget ID

<a id="ne-ui-interaction-h"></a>

## `ne/ui/interaction.h`

ui::interaction: input to ui::document (pointer, keyboard, gamepad).

- Passing one frame of input to process() builds that frame's list of events (ui::event). The game reads the list or queries with clicked( node ) / hovered( node ) / pressed( node ) etc. (no callbacks are registered, to make it easy to use from ECS systems and immediate-mode APIs).
- Queries also receive events that happened in descendants (bubbling; as with CSS :hover, ancestors of the hovered element are hovered too).
- Hit testing uses the layout of the last document::update() (what is visible on screen). Order within a frame: read input → process() → the game changes styles → document::update() → paint().

Pointer: enter/leave, press/release, click (released within the pressed element),

```cpp
drag (pressed on a visual_style::draggable element or its descendant and moved a certain distance; once a drag starts it is not a click),
capture (while held, the pressed element receives events even outside), wheel (scrolls the nearest scrollable element).
Scrollbars: drag the thumb to scroll; pressing the track scrolls by one page (held, it repeats until the thumb reaches the cursor). Drawn thicker while hovered or dragged
(pressing a scrollbar does not deliver press / click to the element below).
```

States: state_bit::hover on the hovered element and its ancestors, state_bit::pressed on the pressed element and its ancestors, state_bit::focus on the focused element

```cpp
(plus state_bit::focus_visible if moved by keyboard or gamepad), and state_bit::focus_within to the focused element and its ancestors (used by style sheet :hover etc.).
```

Focus: visual_style::focusable elements. Tab / Shift+Tab move in element order; arrow keys, D-pad and left stick

```cpp
move to the nearest element in that direction (repeats when held). Enter / Space / A confirm (delivered as a click),
Esc / B go back (cancelled()). If the destination is inside a scroll area, it scrolls into view.
```

Scrolling: the right stick and PageUp / PageDown scroll the scrollable element around the focused element (or, if there is none, the largest one on screen, so long text with nothing to select can be read). At its end, the scrollable element outside it scrolls.

Right-click menu: releasing the right button over the pressed element, or Shift+F10 / the Application key (on the focused element),

```cpp
delivers event_type::context_menu (context_requested()). The menu is ui::context_menu (shown in ui::ui_root's popup layer).
```

Routing between multiple UIs (which UI receives pointer and keyboard, popups) is ui::ui_root.

### `ne::ui::input_source`(enum)

```cpp
enum class input_source : u8
```

Input source

- `pointer` — Pointer
- `keyboard` — Keyboard
- `gamepad` — Gamepad

### `ne::ui::event_type`(enum)

```cpp
enum class event_type : u8
```

Event kind

- `pointer_enter` — The pointer entered (target is the element entered; not delivered to ancestors)
- `pointer_leave` — Pointer left
- `press` — Pressed a button (left, right, middle)
- `release` — Released
- `click` — Pressed and released with the left button, or the confirm button. target is the pressed element (if it moved more than the slop distance from the press, the common ancestor of the pressed and released elements)
- `double_click` — The same element was pressed twice in a row (on the second press, as on Windows; delivered after press; a third press is a new first). Interval and position tolerance are input_state::double_click_time / double_click_distance (OS settings)
- `drag_start` — A drag started (moved more than the slop distance from the press)
- `drag` — Dragging (delta is the movement since the previous frame, physical pixels)
- `drag_end` — The drag ended
- `focus` — Focus arrived
- `blur` — Focus left
- `cancel` — A back action (Esc, B button; target is the element with focus, empty if none)
- `adjust` — Change a value (left/right directions while a visual_style::adjustable element has focus; repeats while held; delta.x is 1 for right, -1 for left)
- `context_menu` — Show a right-click menu (the element where the right button was pressed and released with little movement, or the common ancestor of the pressed and released elements; for Shift+F10 / the Application key, the focused element, with source keyboard and position its bottom-left)

### `ne::ui::event`(struct)

```cpp
struct event
```

One event for an element

- `event_type type = event_type::click` — Kind
- `node target` — Element of the event
- `input_source source = input_source::pointer` — Input source
- `platform::mouse_button button = platform::mouse_button::left` — Mouse buttons
- `glm::vec2 position = glm::vec2( 0.0f )` — Pointer position (physical pixels)
- `glm::vec2 delta = glm::vec2( 0.0f )` — Amount moved (drag, wheel)
- `u32 index = 0` — Index within this frame's event list (pass to interaction::handle() to mark it handled)

### `ne::ui::interaction_settings`(struct)

```cpp
struct interaction_settings
```

Input settings

- `float drag_threshold = 4.0f` — Movement treated as a drag (logical pixels). Releasing within this counts as a click on the pressed element even outside it
- `float wheel_step = 48.0f` — Amount scrolled per wheel notch (logical pixels)
- `float smooth_scroll_time = 0.08f` — Time constant smoothing wheel and focus-driven scrolling (seconds; 0 scrolls immediately)
- `float repeat_delay = 0.35f` — Delay before repeating when a direction or scrollbar track is held (seconds)
- `float repeat_interval = 0.1f` — Repeat interval while a key is held (seconds)
- `float stick_threshold = 0.5f` — How far the left stick must be tilted to count as directional input (0–1)
- `float stick_scroll_speed = 1000.0f` — Scroll speed with the right stick fully tilted (logical pixels per second)
- `bool keyboard_navigation = true` — Use arrow keys, Tab, Enter, Space, Esc, PageUp, PageDown (false if the game uses them)
- `bool gamepad_navigation = true` — Move focus and scroll with the gamepad
- `bool context_menu_keys = true` — Show right-click menus with Shift+F10 / the Application key

### `ne::ui::interaction`(class)

```cpp
class interaction final : non_copyable
```

The class that handles input. The work is split into implementations by role (pointer, focus, scrolling, scroll bars; engine/src/ui/interaction_parts.h)

- `explicit interaction( document& doc, const interaction_settings& options = {} )` — Creates it with a document and settings
- `void set_navigation( bool keyboard, bool gamepad ) noexcept` — Whether keyboard and gamepad move focus (interaction_settings' keyboard_navigation and gamepad_navigation; game screen UI might enable it only while a menu is open, etc.)
- `const interaction_settings& settings() const noexcept` — Settings
- `void process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time )` — Processes one frame of input (previous frame's events are cleared)
- `const platform::input_state& frame_input() const noexcept` — Input passed to the last process() (a copy) and elapsed time (seconds). Read by widgets holding this interaction (text_field, ...) for text input and caret blinking
- `float frame_delta() const noexcept` — Time since the previous frame (seconds)
- `std::span<const event> events() const noexcept` — This frame's events
- `void handle( const event& e ) noexcept` — Marks an event handled (a copy is fine). Queries (clicked, double_clicked, context_requested) ignore handled events. Among nested widgets, whichever processes first takes it (right-click menu requests, ...). Cleared by the next process()
- `bool handled( const event& e ) const noexcept` — The event was marked handled
- `bool hovered( node n ) const noexcept` — Queries (including those that happened in n or its descendants). The pointer is over it
- `bool pressed( node n ) const noexcept` — Being pressed (pointer left button, or the confirm button with focus)
- `bool clicked( node n ) const noexcept` — Clicked (confirmed) this frame
- `bool double_clicked( node n ) const noexcept` — Double-clicked this frame
- `bool dragging( node n ) const noexcept` — n (or a descendant) is pressed and being dragged (draggable elements only)
- `std::optional<event> context_requested( node n ) const noexcept` — A right-click menu was requested on n (or a descendant) this frame (the event; show the menu at position)
- `glm::vec2 drag_delta() const noexcept` — Drag movement this frame (physical pixels)
- `bool cancelled() const noexcept` — A back operation happened this frame (Esc, B button; false once event_type::cancel is passed to handle())
- `node hover_target() const noexcept` — Element under the pointer
- `node press_target() const noexcept` — Pressed element
- `bool capturing() const noexcept` — The pointer is held and grabbing an element or a scrollbar thumb/track (capture). Until released, this interaction keeps receiving the pointer even if the cursor moves over other UIs (they do not receive it)
- `node focus() const noexcept` — Focused element
- `bool focused( node n ) const noexcept` — The element has focus
- `bool focus_within( node n ) const noexcept` — n or a descendant has focus
- `bool focus_visible() const noexcept` — Focus was moved with the keyboard or a gamepad (show the outline)
- `void set_focus( node n, input_source source = input_source::pointer )` — Moves focus
- `void set_focus_scope( node n ) noexcept` — Moves focus only within n and its descendants (for windows that block everything else until closed; used by ui::confirm_dialog). Empty removes the limit. While limited, keyboard and gamepad operation is on regardless of the settings (interaction_settings, set_navigation()), and pressing outside n or on nothing does not clear focus. The limit goes away when n is destroyed. The pointer is not blocked (stretch n over the screen to catch it)
- `node focus_scope() const noexcept` — The range focus moves in (empty if none)
- `void blur() noexcept` — Drops focus in the next process() (emits a blur event). ui_root calls it when another UI or empty space is clicked
- `bool blur_pending() const noexcept` — Dropping focus is pending
- `bool animating() const noexcept` — Smooth scrolling is in progress (tools that wait for messages keep drawing while true)
- `void shift_scroll( node n, glm::vec2 delta )` — Shifts the scroll amount by delta (logical pixels). During smooth scrolling, the target shifts by the same amount and continues (document::set_scroll() would be treated as a game-driven move and stop it). Used to keep the viewed spot at the same screen position when the height above it changes (ui::virtual_list)
- `platform::cursor_shape cursor() const noexcept` — visual_style::cursor of the hovered element (or ancestor). Pass to window::set_cursor()
- `bool wants_pointer() const noexcept`

  The layer form passed to app::input_focus (app::input_layer). Screen UI passes it with frame.focus.add( interaction ):

  ```cpp
  wants_pointer(): the pointer is over a non-root element or a scrollbar, or held (capturing). The root (whole screen) is "empty space"
  wants_keyboard(): focus is on an element that accepts text input (visual_style::text_input; text_field), or a focus scope is set (set_focus_scope)
  text_input_area() / committed_composition(): answered by widgets registered with the document (text_field)
  ```

- `bool wants_keyboard() const noexcept` — Uses the keyboard (a text input field has focus, or a focus scope is set)
- `std::optional<rect> text_input_area() const` — Text input area (IME position; nullopt if none)
- `bool committed_composition() const` — IME composition was committed this frame

<a id="ne-ui-localization-h"></a>

## `ne/ui/localization.h`

UI text translation: text elements and tooltips (the tooltip attribute) written as "@key" in .nui become the current language's text from a table (text_lookup).

```cpp
ui::string_table strings;   // or editor::text_catalog (tool text)
ui::document_localizer localizer( doc, strings );
localizer.apply( instance.root() );   // remembers and translates text and tooltips starting with "@"
localizer.refresh();                  // every frame: rewrites when the table's version() changes
```

- Text starting with "@@" drops one leading "@" and is shown as is (to show a literal "@")
- Keys not in the table are shown as written ("@key") and can be found with missing() (the editor marks them)
- Translations are inserted as unstyled text (parts inside rich text <rich> are not translated)

### `ne::ui::text_lookup`(class)

```cpp
class text_lookup
```

Table that looks up current-language text by key

- `virtual std::optional<std::string_view> find( std::string_view key ) const = 0` — Looks up the text for a key (none if missing)
- `virtual u64 version() const noexcept = 0` — Number that increases whenever the language or contents change

### `ne::ui::document_localizer`(class)

```cpp
class document_localizer final : non_copyable
```

Turns "@key" text elements of a document into current-language text

- `document_localizer( document& doc, const text_lookup& texts )` — Creates it with a document and a text table
- `void apply( node root )` — Remembers and translates text elements and tooltips under root (including root) that start with "@" (as written in .nui). Forgets destroyed elements
- `void refresh()` — If the table changed (text_lookup::version()), rewrites remembered elements. May be called every frame
- `void clear() noexcept` — Clears remembered elements
- `std::size_t size() const noexcept` — Number of remembered elements
- `std::vector<std::pair<node, std::string>> missing() const` — Keys not in the table (element and key; as of apply() / refresh())
- `std::optional<std::string_view> key_of( node n ) const noexcept` — Key of a remembered text element (none if none; tooltip keys are not included)

### Functions, constants, type aliases and macros

- `std::optional<std::string_view> localized_key( std::string_view text ) noexcept` — The key if a text element's text is translatable ("@key" with no spaces or newlines, not starting with "@@"). Also used when the editor collects project keys
- `std::string localized_text( const text_lookup& texts, std::string_view written )` — Turns written text ("@key", "@@…", plain text) into the text to show (keys not in the table stay as written)

<a id="ne-ui-markup-h"></a>

## `ne/ui/markup.h`

ui::markup: reads a file describing an element tree (.nui) and creates elements in a document. Appearance goes in .nss (classes); .nui holds structure and names.

```cpp
<!-- comment -->
<panel id="inventory" class="inventory">          tags with unknown names act as box (the name becomes the first class)
  <box class="header">
    <text class="title">Inventory</text>              text (spaces and newlines collapse to one space unless white-space is pre-line etc.; &lt; &gt; &amp; &quot; &#10; (newline))
    <box id="close" class="control close">×</box>  text written directly inside a box becomes a classless text element
  </box>
  <slot id="search" class="search-slot"/>          container where the app places C++ widgets (virtual_grid, canvas, ...)
  <rich id="description"><b>Description</b></rich>   rich text (ne/ui/rich_text.h; contents passed as is; &#10; is a newline)
  <image id="coin" image="coin"/>                   image (a name registered with document::set_inline_image)
  <image src="textures/coin.png"/>                  image (path from assets/; loaded by app::ui_images)
  <icon name="play" class="icon"/>                  line icon (ne/ui/icons.h; size in .nss, color is the text color)
  <box style="padding: 8px; gap: 4px"/>           style for that element only (same notation as .nss declarations; like CSS inline style,
                                                    stronger than rules: document::set_inline_style; transition and animation cannot be written)
  <box lang="zh-Hans"><text>简体中文</text></box>   language (document::set_language; descendant text uses fonts with that language's glyph forms)
  <box id="new" tooltip="@hud.new_hint"/>          tooltip (document::set_tooltip; shown on hover by ui::tooltip; on a text element it also
                                                    enables hit testing; "@key" is translated by document_localizer)
</panel>

<!-- input widgets (the same as ne/ui/widgets.h; created and connected by ui::markup_widgets, or app::ui_screen::edit() for a game's screen UI) -->
<checkbox id="shadow" value="true">Cast shadows</checkbox>
<slider id="volume" min="0" max="100" step="5"/>              key-step can also be written (meanings in slider_options; number-field takes the same four)
<number-field id="speed" min="0" decimals="1" label="Speed"/>  integer (integers only) can also be written
<text-field id="name" placeholder="Name" max-length="16"/>    multiline can also be written
<progress-bar id="loading" value="0.5"/>
<dropdown id="mode"><option value="window">Window</option><option value="full">Full screen</option></dropdown>
<radio-group id="quality"><option>Low</option><option>High</option></radio-group>
<tabs id="pages"><page label="Screen">…</page><page label="Sound">…</page></tabs>

<stylesheet src="inventory.nss"/>                  style sheet to use (top level only; path relative to this .nui; markup::stylesheets();
                                                    the caller reads it and adds it to the document; the editor preview applies the same)
<template name="card">                             template (top level only; instantiate_template creates any number)
  <image id="icon"/><text id="name" class="card-name"/>
</template>
```

Conventions for widgets:

- value is the initial value (also shown in the editor preview). For option and page, value is the value when selected; if omitted, it is the index (starting from "0")
- class, style and so on apply to the widget's outermost element (.ne-slider and so on). They can also be written on option and page (no effect on a dropdown's option)
- text-field has no built-in box look, so write it in a class or style (the others have one)
- option works only inside dropdown and radio-group, and page only inside tabs (elsewhere they are tags with unknown names)

Attributes are id, class, style, lang, tooltip, image and src (image only), name (template and icon only), src (stylesheet too), and the widget attributes above. Values are "…", '…', or text up to whitespace. Errors log "file:line: reason" and skip only that element (or that attribute). ids are looked up within the unit created (one instantiate / instantiate_template); writing the same id twice in one unit is an error.

### `ne::ui::markup_kind`(enum)

```cpp
enum class markup_kind : u8
```

Element kind (box, text, image, ...)

- `box` — Ordinary element (also tags with unknown names)
- `text` — Text element
- `rich` — A rich text element
- `image` — An image element
- `slot` — Container where the app places widgets (same element as box)
- `icon` — Line icon (document::create_icon)
- `widget` — Input widget (markup_element::widget)
- `option` — Choice of a dropdown or radio-group
- `page` — Page of tabs

### `ne::ui::widget_type`(enum)

```cpp
enum class widget_type : u8
```

Widget kind

- `checkbox`, `slider`, `number_field`, `text_field`, `progress_bar`, `dropdown`, `radio_group`, `tabs`

### `ne::ui::markup_widget`(struct)

```cpp
struct markup_widget
```

Widget settings (anything not written keeps the default of the widget's options)

- `widget_type type = widget_type::checkbox` — Kind
- `std::optional<double> min` — Minimum
- `std::optional<double> max` — Maximum
- `std::optional<double> step` — Step
- `std::optional<double> key_step` — Amount per keyboard or gamepad press
- `std::optional<int> decimals` — Number of decimal places shown
- `bool integer = false` — Integers only
- `bool multiline = false` — Multiple lines
- `u32 max_length = 0` — Maximum number of characters (0 for none)
- `std::string placeholder` — Text shown faintly while empty

### `ne::ui::markup_content`(enum)

```cpp
enum class markup_content : u8
```

What a tag may contain (the same name can differ by parent: option holds text only inside dropdown and radio-group)

- `elements` — Any elements
- `text` — Text up to the closing tag
- `parts` — Only a certain tag (a dropdown's option, and so on)
- `none` — Nothing

- `markup_content markup_content_of( std::string_view tag, std::string_view parent_tag ) noexcept` — What tag may contain when written inside parent_tag (empty at the top level)

### `ne::ui::markup_element`(struct)

```cpp
struct markup_element
```

One .nui element

- `markup_kind kind = markup_kind::box` — Kind
- `std::string tag` — Tag name as written
- `std::string id` — id
- `std::string classes` — Space-separated classes (for unknown tag names, the name comes first)
- `style_patch style` — style attribute (applied with document::set_inline_style)
- `std::string text` — Contents for text / rich / checkbox / option (runs of spaces and newlines collapsed to one space)
- `std::string raw_text` — Contents for text / rich as written (used when white-space keeps spaces or newlines)
- `std::string image` — image name (a name registered with document::set_inline_image)
- `std::string source` — image src (path from assets/; the loader set_inline_image()s it under the same name)
- `const std::string& image_name() const noexcept` — Image name
- `std::string icon` — Icon name (icon attribute)
- `std::string language` — Language (lang attribute; BCP 47)
- `std::string tooltip` — Tooltip text (tooltip attribute)
- `markup_widget widget` — Settings when kind is widget
- `std::string label` — Heading of number-field and page (label attribute)
- `std::optional<std::string> value` — Initial value of a widget, value of option and page (value attribute)
- `u32 line = 0` — Line in the file
- `std::vector<u32> children` — Child elements (indices into markup::elements())

### `ne::ui::markup_instance`(class)

```cpp
class markup_instance
```

Created elements (one instantiate's worth). The document owns the elements; this holds only the id lookup table

- `node find( std::string_view id ) const noexcept` — The element with id (an invalid handle if none)
- `node node_of( u32 element ) const noexcept` — Created element from an element index (markup::elements()), and index from a created element (links the editor's element tree and preview). For a dropdown's option, returns the dropdown's element
- `std::optional<u32> element_of( node n ) const noexcept` — Element index (nullopt if not a created element)
- `std::span<const node> roots() const noexcept` — Root element
- `node root() const noexcept` — First root element
- `bool empty() const noexcept` — Empty
- `void destroy( document& doc )` — Destroys the created elements (outermost elements and their descendants)

### `ne::ui::markup`(class)

```cpp
class markup
```

A parsed .nui (element tree definition)

- `markup_instance instantiate( document& doc, node parent, markup_widgets* widgets = nullptr ) const` — Creates the top-level elements (excluding templates) as children of parent. Widgets are created in widgets (without it, they are logged and become empty elements)
- `markup_instance instantiate_template( std::string_view name, document& doc, node parent, markup_widgets* widgets = nullptr ) const` — Creates a template's contents as children of parent (logs and returns empty for unknown names)
- `bool has_template( std::string_view name ) const noexcept` — The template exists
- `std::span<const markup_element> elements() const noexcept` — Elements
- `std::span<const u32> roots() const noexcept` — Root element indices
- `std::span<const std::string> stylesheets() const noexcept` — The style sheets written with <stylesheet src>
- `bool empty() const noexcept` — Empty

### `ne::ui::markup_stylesheet_link`(struct)

```cpp
struct markup_stylesheet_link
```

Where a <stylesheet src> is written (position and length in the source text, inside the quotes; the editor rewrites it)

- `std::string src` — The value written in src (with &amp; and similar decoded)
- `std::size_t offset = 0` — Position (bytes)
- `std::size_t length = 0` — Length (bytes)

### `ne::ui::markup_parse_result`(struct)

```cpp
struct markup_parse_result
```

Result of parse_markup()

- `ui::markup markup` — What was parsed
- `std::vector<markup_stylesheet_link> stylesheet_links` — Style sheet references (in the same order as markup.stylesheets())
- `u32 elements = 0` — Number of elements
- `u32 errors = 0` — Number of errors
- `std::vector<std::string> messages` — Mistake messages (the same as those logged)

### `ne::ui::markup_log`(enum)

```cpp
enum class markup_log : u8
```

Whether errors are also logged (always put in messages; not logged when the editor merely scans a project)

- `warnings` — Also log
- `quiet` — Do not log

### Functions, constants, type aliases and macros

- `markup_parse_result parse_markup( std::string_view text, std::string_view file_name = "<markup>", markup_log log = markup_log::warnings )` — Reads .nui text
- `std::string resolve_stylesheet( std::string_view markup_name, std::string_view src )` — File name a <stylesheet src> points to: resolved relative to the .nui name (asset source file name, ...; '/' separators). "ui/main.nui" and "main.nss" give "ui/main.nss"; "../style/a.nss" gives "style/a.nss"

<a id="ne-ui-markup_widgets-h"></a>

## `ne/ui/markup_widgets.h`

ui::markup_widgets: creates and owns the input widgets written in .nui (<slider> and so on; see ne/ui/markup.h for the notation) and connects them to the app's variables.

```cpp
ui::markup_widgets widgets( doc, input, popups, { .board = &clipboard, .texts = &strings } );
ui::markup_instance view = file.instantiate( doc, parent, &widgets );
// every frame (app::ui_screen does this for a game's screen UI)
input.process( … );
widgets.process();
if( widgets.edit( view.find( "volume" ), settings.volume ) ) { … }   // writes the variable and returns true if a person changed it; otherwise shows the variable's value
doc.update( … );
```

- Call edit() every frame. A value changed by a person is kept until edit() reads it (it is not lost even if edit() is not called in the frame it changed)
- Variable types: checkbox takes bool; slider, number-field and progress-bar take numbers (progress-bar only shows it, 0–1); text-field takes std::string; dropdown, radio-group and tabs take the value of option / page (std::string, or a number or enum if the values are numbers; an omitted value is the index). If no choice has the variable's value, none looks selected (tabs stay as they are)
- To connect an integer variable, write an integer step on slider and integer on number-field (otherwise fractional steps are rounded away in the variable and the value does not advance)
- If the element is missing or the widget and the variable type do not match, it logs once and returns false
- Destroying the elements (markup_instance::destroy() and so on) also removes the widgets in the next process()
- With texts, "@key" in choices is translated and rewritten in process() when the table changes (document_localizer translates text elements)

### `ne::ui::widget_option`(struct)

```cpp
struct widget_option
```

A dropdown choice

- `std::string value` — Value when selected
- `std::string label` — Text shown ("@key" is allowed)

### `ne::ui::markup_widgets_options`(struct)

```cpp
struct markup_widgets_options
```

Settings of markup_widgets

- `clipboard* board = nullptr` — Copy and paste for input fields (disabled if nullptr)
- `const text_lookup* texts = nullptr` — Table that translates "@key" in choices (left as written if nullptr)

### `ne::ui::markup_widgets`(class)

```cpp
class markup_widgets final : non_copyable
```

Owns the widgets written in .nui

- `markup_widgets( document& doc, interaction& input, ui_root& popups, const markup_widgets_options& options = {} )` — Everything passed must outlive this
- `void process()` — Reads input (after interaction::process())
- `void clear()` — Removes everything (including the created elements)
- `template <widget_variable T> bool edit( node n, T& variable, std::string_view name = {} )` — Connects a widget and a variable (name is used in the log)
- `template <class Widget> Widget* find( node n ) const noexcept` — The element's widget (ui::slider and so on; nullptr if there is none or the type differs)
- `void set_enabled( node n, bool on )` — Whether it can be used (:disabled)
- `void set_options( node n, std::vector<widget_option> options )` — Replaces a dropdown's choices (for lists only known at run time, such as screen resolutions). Reloading the .nui restores the choices written in it

<a id="ne-ui-menu_bar-h"></a>

## `ne/ui/menu_bar.h`

ui::menu_bar: menu bar ("File", "View", ... laid out horizontally; pressing one shows a ui::context_menu below it). Drawn with the engine's UI.

```cpp
ui::menu_bar bar( root, layer, parent );   // creates a horizontal row as a child of parent in layer's document (layer is a UI registered with ui_root)
                                           // (title_bar::content() for a custom title bar). Menus appear in root's popup layer
bar.set_items( { { "&File", { menu_item::action( quit, "Exit", "Alt+F4" ) } }, ... } );
// every frame: root.begin_frame() → the bar UI's interaction::process( root.input( layer ) ) → bar.process()
if( const auto id = bar.selected() ) { ... }
```

- Mouse: pressing an item opens it, pressing again closes it. While open, merely hovering another item switches to its menu.
- Keyboard: pressing and releasing Alt or F10 selects the menu bar (access keys underlined). ← → move between items, ↓ ↑ Enter Space open, Esc exits, a letter key opens that item. Alt+letter opens that item anytime. ← → at the outermost level of an open menu (→ on an item without a submenu) go to the adjacent menu. Closing a menu with Esc returns to the selected menu bar state. While selected, ui_root::capture_keyboard() is used (keys go to no other UI; clicking another UI exits, and the click reaches that UI). Alt, F10 and Alt+letter are read whichever UI has the keyboard (ui_root::raw_input()). Not read while another popup is open.
- Item text uses "&F" for access keys (as in context_menu). While open or selected, wants_keyboard().
- Appearance: the built-in style sheet (builtin_style(); added to the widget layer of the document holding the bar). Classes menu-bar, menu-bar-item (states :selected (hovered or keyboard-selected), :disabled; class open while open), menu-bar-label. Applications change it by writing rules for the same classes in their own style sheet. Menus look the same as context_menu.

Threads: used on the game thread.

### `ne::ui::menu_bar_item`(struct)

```cpp
struct menu_bar_item
```

One menu bar item (title and contents)

- `std::string label` — Title (the character after & is the access key, e.g. "File(&F)")
- `std::vector<menu_item> items` — Contents of the menu it opens
- `bool enabled = true` — Selectable

### `ne::ui::menu_bar_style`(struct)

```cpp
struct menu_bar_style
```

Behavior (appearance comes from the built-in style sheet menu_bar::builtin_style() and application style sheet rules)

- `context_menu_style menu` — Menu behavior

### `ne::ui::menu_bar`(class)

```cpp
class menu_bar final : non_copyable
```

Menu bar (items laid out horizontally; pressing shows a menu below)

- `menu_bar( ui_root& host, ui_layer layer, node parent, const menu_bar_style& style = {} )` — Constructs from a ui_root, a layer and a parent element
- `void set_items( std::vector<menu_bar_item> entries )` — Replaces the items (not rebuilt if unchanged)
- `const std::vector<menu_bar_item>& items() const noexcept` — Field
- `void process()` — Call after the bar UI's interaction::process() (menus are laid out in ui_root::end_frame())
- `std::optional<u32> selected() const noexcept` — ID of the item chosen this frame (none if none)
- `bool is_open() const noexcept` — A menu is open
- `bool active() const noexcept` — A menu is open or it is being selected with a key (Alt)
- `bool wants_keyboard() const noexcept` — Using the keyboard (selected via keys)
- `bool animating() const noexcept` — Animating
- `bool contains( glm::vec2 point ) const noexcept` — The point (physical pixels) is over the menu bar or an open menu
- `void close()` — Closes the menu and also leaves the selection state
- `node item( std::size_t index ) const noexcept` — Element of item index
- `int open_index() const noexcept` — Index of the open item (-1 if none)
- `int hot() const noexcept` — Index of the highlighted item (-1 if none)
- `bool showing_access_keys() const noexcept` — Showing access key underlines
- `context_menu& menu() noexcept` — Menu
- `static const style_sheet& builtin_style()` — The built-in style sheet (read only once, on first use)

<a id="ne-ui-plot-h"></a>

## `ne/ui/plot.h`

ui::waveform_summary: min/max of a waveform with many points (unchanging data such as audio), precomputed in levels.

- Level k holds min and max of every 2^k samples (level 0 is the samples themselves). A range's min/max is computed by taking the largest blocks that fit, from left to right (O(log n)). Passed to draw_list::add_plot(), per-column computation costs columns × levels.
- append() adds to the end (waveforms while recording, ...). Only the levels for the added part are computed.
- Memory: 4 bytes per sample + 8 bytes total across levels (12 bytes per sample).

### `ne::ui::value_range`(struct)

```cpp
struct value_range
```

Value range

- `float min = 0.0f` — Minimum
- `float max = 0.0f` — Maximum

### `ne::ui::waveform_summary`(class)

```cpp
class waveform_summary
```

Min/max of a waveform with many points, precomputed in levels

- `waveform_summary() = default` — Creates an empty owner
- `explicit waveform_summary( std::span<const float> values )` — Creates from values
- `void assign( std::span<const float> values )` — Replaces the values
- `void append( std::span<const float> values )` — Appends values
- `void clear() noexcept` — Clears
- `std::size_t size() const noexcept` — Number of samples
- `bool empty() const noexcept` — Empty
- `float operator[]( std::size_t i ) const noexcept` — The i-th sample
- `std::span<const float> samples() const noexcept` — Samples
- `std::size_t level_count() const noexcept` — Number of levels (counting from level 1)
- `value_range range( std::size_t begin, std::size_t end ) const noexcept` — Min and max of [begin, end) (begin < end <= size())

<a id="ne-ui-render_feature-h"></a>

## `ne/ui/render_feature.h`

The render feature that draws UI (ne.ui) and its parameters. render does not know UI: the UI side creates and registers the render feature.

```cpp
registry.add( ui::feature );                                    // registers "ne.ui" (app::register_standard_features() also registers it)
view.parameters.set( ui::ui_overlay{ &list } );                 // UI overlaid on the screen
view.parameters.set( ui::world_ui_panels{ frame.panels() } );   // UI panels placed in 3D space (ne/ui/world_ui.h)
```

ne.ui goes in the after_output phase (how it draws is at the top of engine/src/ui/ui_feature.cpp). With HDR10 it draws into slot ui_overlay (render/slots.h), and ne.compose in the compose phase combines it with the scene.

### `ne::ui::ui_overlay`(struct)

```cpp
struct ui_overlay
```

UI overlaid on the screen (not modified until drawing finishes). Put in render_view::parameters

- `const draw_list* list = nullptr` — Draw commands

### `ne::ui::world_ui_depth`(enum)

```cpp
enum class world_ui_depth : u8
```

How a UI panel in 3D space is treated behind objects

- `test` — Not drawn behind objects
- `fade` — Drawn faintly behind objects, multiplied by occluded_opacity (name tags, ...)
- `always` — No depth comparison (always in front)

### `ne::ui::world_ui_panel`(struct)

```cpp
struct world_ui_panel
```

One UI panel in 3D space (ne.ui draws them before screen UI, farthest first). Draws list (coordinates in pixels; origin top-left, right and down positive) on the plane moved to world by world. Colors are composited as post-tone-mapping sRGB values, like screen UI (unaffected by exposure or bloom). Depth is not written

- `const draw_list* list = nullptr` — Drawing commands (do not change them until drawing is done)
- `glm::mat4 world = glm::mat4( 1.0f )` — Transform from list coordinates to the world (placed on the z = 0 plane)
- `glm::vec2 size = glm::vec2( 0.0f )` — Panel size in list coordinates (used for frustum checks, sort order, and smoothing width)
- `world_ui_depth depth = world_ui_depth::test` — Depth handling
- `float occluded_opacity = 0.3f` — Opacity behind objects when fade is used

### `ne::ui::world_ui_panels`(struct)

```cpp
struct world_ui_panels
```

UI panels placed in 3D space (not modified until drawing finishes). Put in render_view::parameters

- `std::span<const world_ui_panel> panels` — Panels

### Functions, constants, type aliases and macros

- `extern const render::feature_type feature` — The UI render feature type ("ne.ui"). Register with feature_registry::add()

<a id="ne-ui-repeat_timer-h"></a>

## `ne/ui/repeat_timer.h`

Repeat timer while held (keys, D-pad, scrollbar tracks, ...). The caller handles the initial press, and start() begins the first wait. While held, call advance() every frame and repeat the returned number of times (after the initial delay, every interval).

```cpp
if( pressed ) { act(); m_repeat.start( settings.repeat_delay ); }
else if( held ) { for( u32 i = m_repeat.advance( delta_time, settings.repeat_interval ); i > 0; --i ) act(); }
```

Used by: ui::interaction focus movement and scrollbar tracks, ui::context_menu D-pad

### `ne::ui::repeat_timer`(class)

```cpp
class repeat_timer
```

Repeat timer while held

- `static constexpr float min_interval = 0.01f` — Minimum interval (seconds), so it does not spin every frame even if interval is 0 or less
- `constexpr void start( float delay ) noexcept` — Started pressing (waits delay seconds until the first repeat)
- `constexpr u32 advance( float delta_time, float interval ) noexcept` — Still held: advances delta_time seconds and returns how many times to repeat this frame

<a id="ne-ui-rich_text-h"></a>

## `ne/ui/rich_text.h`

Rich text: splits a string with embedded tags into text and per-range styles (used by document::set_rich_text).

```cpp
<b>bold</b>           weight 700 (<w=600> sets a value; 1–1000)
<i>italic</i>         italic (glyphs are slanted if the font has no italic)
<color=#f80>color</color> text color (same notation as .nss)
<size=1.5>large</size>    multiplies the font size (multiplied together when nested)
<font=title>…</font>   font family (a font_library name; the element's family if unknown)
<u>underline</u> <s>strikethrough</s>
<span class=fire>…</span>   style decided by .nss rules (multiple with class="a b")
<img=coin>             inline image (a name registered with document::set_inline_image; not closed; <img=coin/> also works)
```

A closing tag closes the nearest tag with the same name (also closing unclosed tags in between). Tags left open are closed at the end of the string. Write << for a literal <. Unreadable tags are logged and left as text.

### `ne::ui::rich_text_format`(struct)

```cpp
struct rich_text_format
```

Range style (only written fields have values)

- `float scale = 1.0f` — Text size scale set by <size> (nested values multiply)
- `std::optional<float> weight` — Weight set by <b> / <w>
- `std::optional<bool> italic` — Italic set by <i>
- `std::optional<color> fill` — Color set by <color>
- `std::optional<bool> underline` — Underline set by <u>
- `std::optional<bool> strikeout` — Strikeout set by <s>
- `std::vector<u32> classes` — Classes set by <span class> (class_id)
- `std::string image` — Image name for <img> (the range is the single character U+FFFC)
- `std::string family` — Font family set by <font>
- `bool empty() const noexcept` — No style written

### `ne::ui::rich_text_span`(struct)

```cpp
struct rich_text_span
```

One range

- `u32 first = 0` — Byte range of text (ranges do not overlap and are in order)
- `u32 end = 0` — End of range (bytes)
- `rich_text_format format` — Style

### `ne::ui::rich_text`(struct)

```cpp
struct rich_text
```

Text without tags and per-range styles

- `std::string text` — Text without tags
- `std::vector<rich_text_span> spans` — Style per range (unstyled parts have no range)
- `u32 errors = 0` — Number of unreadable tags (logged)

### Functions, constants, type aliases and macros

- `rich_text parse_rich_text( std::string_view markup, std::string_view name = "<rich text>" )` — Parses rich text tags (name is the name shown in logs)
- `inline constexpr std::string_view object_replacement_character = "\xEF\xBF\xBC"` — The inline image character (U+FFFC)

<a id="ne-ui-split_view-h"></a>

## `ne/ui/split_view.h`

A widget that lays out sections horizontally or vertically, with draggable dividers to resize them (columns inside editor tabs, ...; a general-purpose widget distinct from docking dividers).

```cpp
ui::split_view view( doc, input, parent, { .panes = { { .size = 220.0f, .min = 140.0f }, { .grow = true }, { .size = 280.0f } } } );
doc.create( view.pane( 0 ), … );   // pane contents
// every frame (after interaction::process(); divider drags are read from the interaction passed at creation)
view.process();   if( view.changed() ) …
```

- Sizes are logical pixels (laid out multiplied by the document's scale). grow panes split the remainder (they hold no size)
- Dragging a divider moves size between the two adjacent panes (neither goes below min). grow panes adjust to the remainder
- When the outer size changes, grow panes stretch or shrink, and if space runs out, sized panes also shrink down to min
- Divider appearance uses class ne-split-bar (:hover / :pressed)
- set_direction() can change the direction (stack vertically when narrow, ...). Pane size values carry over to the new direction

### `ne::ui::split_pane`(struct)

```cpp
struct split_pane
```

Settings for one pane (size, grow, minimum)

- `float size = 200.0f` — Initial size (logical pixels; not used with grow)
- `float min = 60.0f` — Minimum size (logical pixels)
- `bool grow = false` — Receives a share of the remaining size

### `ne::ui::split_view_options`(struct)

```cpp
struct split_view_options
```

split_view settings

- `flex_direction direction = flex_direction::row` — Direction of placement (row places them horizontally with vertical bars)
- `std::vector<split_pane> panes` — Panes
- `float bar = 4.0f` — Thickness of the bars between panes (logical pixels)

### `ne::ui::split_view`(class)

```cpp
class split_view final : non_copyable
```

A widget that places panes side by side and resizes them by dragging the bars between them

- `split_view( document& doc, interaction& input, node parent, split_view_options options, const layout_style& layout = {} )` — Creates it with a document, input, parent element and settings
- `node box() const noexcept` — Whole element
- `std::size_t count() const noexcept` — Number of panes
- `node pane( std::size_t index ) const noexcept` — Element holding a pane's contents
- `node bar( std::size_t index ) const noexcept` — Element of the bar between pane index and index + 1
- `float size( std::size_t index ) const noexcept` — Pane size (logical pixels)
- `void set_size( std::size_t index, float logical )` — Changes a pane's size
- `bool row() const noexcept` — Lay out horizontally
- `void set_direction( flex_direction direction )` — Changes the direction of placement (row or column; _reverse is treated as the same direction)
- `void process()` — Handles dragging of the bars
- `bool changed() const noexcept` — The size was changed by dragging the bar this frame

<a id="ne-ui-string_table-h"></a>

## `ne/ui/string_table.h`

ui::string_table: the game's UI text table (.ntxt per language). ui::document_localizer looks up "@key".

```cpp
ui::string_table strings;
strings.load( "ja", text, "strings/ja.ntxt" );   // .ntxt text (the same language is replaced)
strings.set_fallback( "en" );                    // keys missing in the current language come from this language
strings.set_language( "ja-JP" );                 // the best match among table languages (most specific tag first; ne/core/language.h)
strings.find( "menu.start" );                    // current language → fallback language → none
```

.ntxt notation (UTF-8):

```cpp
# comment (# at line start)
menu.start = Start             key = text (surrounding spaces trimmed; keys are alphanumerics and . _ -)
dialog.hello = Hello, {name}\nnext line   \n is a newline, \\ is \, {name} is filled by the game (format_string())
```

Bad lines (no =, empty key, duplicate key) return "file:line: reason" and are skipped (later wins for duplicate keys)

### `ne::ui::string_table`(class)

```cpp
class string_table final : public text_lookup
```

Game UI text table (.ntxt per language)

- `std::vector<std::string> load( std::string_view language_name, std::string_view text, std::string_view file_name = "<strings>" )` — Reads a language's .ntxt (returns errors)
- `void remove( std::string_view tag )` — Removes a language
- `void clear()` — Clears
- `void set_fallback( std::string_view tag )` — Language used to look up keys missing from the current language's table (fallback)
- `void set_language( std::string_view tag )` — Changes the language
- `const std::string& language() const noexcept` — The current language (the fallback language if none, empty if that is missing too)
- `std::vector<std::string> languages() const` — Languages with tables (in load order; spelled as loaded)
- `std::optional<std::string_view> find( std::string_view key ) const override` — Text for the key (nullopt if absent)
- `std::optional<std::string_view> find_in( std::string_view tag, std::string_view key ) const` — Looks up the text for a key only in that language's table
- `u64 version() const noexcept override` — Number of times tables or the language changed

### `ne::ui::string_arg`(struct)

```cpp
struct string_arg
```

Placeholders: replaces {name} in text with values. {{ and }} are literal { and }. {name} without a value and unclosed { are left as is (so omissions show on screen). Names use the same characters as keys (alphanumerics and . _ -)

- `std::string_view name` — Name
- `std::string value` — Values

### `ne::ui::placeholder_error`(struct)

```cpp
struct placeholder_error
```

One placeholder error

#### `kind`(enum)

```cpp
enum class kind : u8
```

Error kind

- `unclosed` — { is not closed
- `empty` — The name is empty ({})
- `bad_name` — The name has characters that cannot be used ({a b} and so on; name holds the contents)
- `stray_close` — } without a matching {

- `kind what = kind::unclosed` — Kind
- `std::string name` — Placeholder name

### `ne::ui::placeholder_scan`(struct)

```cpp
struct placeholder_scan
```

Result of placeholders_of()

- `std::vector<std::string> names` — Names that appear (in order, no duplicates)
- `std::vector<placeholder_error> errors` — Errors

### Functions, constants, type aliases and macros

- `std::vector<std::pair<std::string, std::string>> parse_strings( std::string_view text, std::string_view file_name, std::vector<std::string>& messages )` — Reads .ntxt (keys and texts; errors added to messages)
- `std::string format_string( std::string_view text, std::span<const string_arg> args )` — Replaces {name} in text with values
- `std::string describe( const placeholder_error& e )` — Description for logs (ne_cook). The editor writes its own wording from the kind
- `placeholder_scan placeholders_of( std::string_view text )` — Examines placeholders in text
- `bool is_string_key( std::string_view key ) noexcept` — .ntxt notation helpers (also used when the editor writes back). Non-empty and only alphanumerics and . _ -
- `std::string escape_string( std::string_view text )` — Escapes text so it can be written to an .ntxt file (newlines become \n, \ becomes \; \r is dropped)
- `std::string unescape_string( std::string_view text )` — Inverse of escape_string() (other \ left as is)

<a id="ne-ui-style-h"></a>

## `ne/ui/style.h`

Styles of UI elements (ui::document nodes): layout (a subset of CSS Flexbox and Grid) and appearance.

Lengths are in logical pixels, laid out and drawn multiplied by document::update()'s scale (DPI multiplier). Names and meanings follow CSS (width / min_width / flex_grow / justify_content / align_items / gap / padding ...).

### `ne::ui::length`(struct)

```cpp
struct length
```

Length: auto / pixels / fraction of the parent's inner (content box) size / content size (width and height only). A percentage can carry pixels to add and lower and upper limits in pixels (CSS calc( 100% - 20px ), min( 100%, 320px ), clamp( … ))

#### `unit`(enum)

```cpp
enum class unit : u8
```

Length unit

- `automatic` — Auto
- `pixels` — Pixels
- `percent` — Percent
- `fit_content` — Content size (up to the available size). Unlike auto, not stretched
- `min_content` — Smallest content size (for text, the width when wrapped at every possible point)
- `max_content` — Content size without wrapping

- `static constexpr float no_limit` — Value meaning no limit (infinity)
- `float value = 0.0f` — Values
- `unit kind = unit::automatic` — Unit
- `float offset = 0.0f` — For percent: pixels added to the percentage
- `float low = -no_limit` — For percent: lower limit (pixels; wins if larger than the upper limit)
- `float high = no_limit` — For percent: upper limit (pixels)
- `static constexpr length automatic() noexcept` — Auto
- `static constexpr length px( float v ) noexcept` — Length in pixels
- `static constexpr length percent( float v, float px = 0.0f ) noexcept` — A percentage length (0–100) plus pixels
- `static constexpr length fit_content() noexcept` / `min_content()` / `max_content()` — Content sizes
- `constexpr length limited( float lo, float hi ) const noexcept` — The percentage length limited to lo..hi (pixels)
- `constexpr bool is_auto() const noexcept` — Auto
- `constexpr bool sized_by_content() const noexcept` — One of fit_content, min_content, max_content
- `constexpr float resolve( float reference, float scale ) const noexcept` — Value of pixels / percent in physical pixels (reference: physical pixels the percentage refers to; scale: logical pixel scale)

### `ne::ui::offset_edges`(struct)

```cpp
struct offset_edges
```

offset_length for the four sides (CSS left / top / right / bottom)

- `offset_length left` — Distance from the left side
- `offset_length top` — Distance from the top side
- `offset_length right` — Distance from the right side
- `offset_length bottom` — Distance from the bottom side

### `ne::ui::edges`(struct)

```cpp
struct edges
```

Widths on four sides (pixels)

- `float left = 0.0f` — Left
- `float top = 0.0f` — Top
- `float right = 0.0f` — Right
- `float bottom = 0.0f` — Bottom
- `static constexpr edges all( float v ) noexcept` — Same width on all sides
- `static constexpr edges symmetric( float x, float y ) noexcept` — Separate horizontal and vertical widths
- `constexpr float horizontal() const noexcept` — Horizontal total
- `constexpr float vertical() const noexcept` — Vertical total

### `ne::ui::edge_flags`(struct)

```cpp
struct edge_flags
```

Per-side flags (margin auto, ...)

- `bool left = false` — Left
- `bool top = false` — Top
- `bool right = false` — Right
- `bool bottom = false` — Bottom
- `static constexpr edge_flags all( bool v = true ) noexcept` — Same for all sides
- `static constexpr edge_flags horizontal( bool v = true ) noexcept` — Left and right only
- `static constexpr edge_flags vertical( bool v = true ) noexcept` — Top and bottom only
- `constexpr bool any() const noexcept` — Some flag is set

### `ne::ui::display`(enum)

```cpp
enum class display : u8
```

Display (flex, grid, none)

- `flex` — Flexbox
- `none` — Not laid out or drawn (children too)
- `grid` — Places children in cells of column and row tracks (grid_template_columns / rows)

### `ne::ui::position`(enum)

```cpp
enum class position : u8
```

Positioning (CSS position; no fixed or sticky)

- `normal` — Placed by the parent's layout (CSS static; static is a C++ keyword). inset is unused
- `relative` — Offset by inset from the laid-out position (does not change layout; as in CSS)
- `absolute` — Placed with inset inside the parent (padding box). Not part of layout (unlike CSS, the reference is always the direct parent)

### `ne::ui::flex_direction`(enum)

```cpp
enum class flex_direction : u8
```

Main axis direction

- `row` — Main axis horizontal (left to right)
- `column` — Main axis vertical (top to bottom)
- `row_reverse` — Right to left (tree order unchanged; draw order, Tab order and hit testing unchanged)
- `column_reverse` — Main axis is vertical (bottom to top)

### `ne::ui::flex_wrap`(enum)

```cpp
enum class flex_wrap : u8
```

Wrapping

- `no_wrap` — No wrapping
- `wrap` — Moves to the next line if it does not fit the main axis
- `wrap_reverse` — Lines stack from the cross axis end

### `ne::ui::justify`(enum)

```cpp
enum class justify : u8
```

Distribution of free space: justify_content (Flexbox main axis, Grid column tracks) and align_content (Flexbox wrapped lines, Grid row tracks)

- `normal` — start for Flexbox justify_content, stretch otherwise
- `start` — Pack to start
- `center` — Center
- `end` — Pack to end
- `space_between` — Distribute evenly between
- `space_around` — Distribute evenly around
- `space_evenly` — Distribute evenly at both ends and between
- `stretch` — Stretches lines (Flexbox) or auto tracks (Grid) to fill free space. start on the Flexbox main axis

### `ne::ui::align`(enum)

```cpp
enum class align : u8
```

Cross axis alignment (align_items, align_self)

- `automatic` — align_self only: follows the parent's align_items
- `start` — Pack to start
- `center` — Center
- `end` — Pack to end
- `stretch` — If the cross axis size is auto, stretches to the full line height (width)
- `baseline` — Aligns the baselines (text bottoms) of the first lines of children in a row. Children without text align at their bottom edge. Only for Flexbox rows (same as start for columns and Grid)

### `ne::ui::grid_size`(struct)

```cpp
struct grid_size
```

Grid track size (one side of minmax)

#### `unit`(enum)

```cpp
enum class unit : u8
```

Track size unit

- `automatic` — Fits contents (min-content as minimum, max-content as maximum; stretched if there is free space)
- `pixels` — Pixels
- `percent` — Fraction of the grid's inner size (auto if undetermined)
- `fraction` — fr: splits the remainder by ratio (maximum side only; minimum is auto)
- `min_content` — Smallest content size (for text, the width with every possible break taken)
- `max_content` — Size when the content is not wrapped

- `float value = 0.0f` — Values
- `unit kind = unit::automatic` — Unit
- `static constexpr grid_size automatic() noexcept` — Auto
- `static constexpr grid_size px( float v ) noexcept` — Pixels
- `static constexpr grid_size percent( float v ) noexcept` — Percent
- `static constexpr grid_size fr( float v ) noexcept` — fr (share of the remainder)
- `static constexpr grid_size min_content() noexcept` — Smallest content size
- `static constexpr grid_size max_content() noexcept` — Largest content size

### `ne::ui::grid_track`(struct)

```cpp
struct grid_track
```

One track (CSS minmax( min, max ))

- `grid_size min` — Minimum
- `grid_size max` — Maximum
- `static constexpr grid_track of( grid_size size ) noexcept` — A single size (minmax( auto, fr ) for fr)
- `static constexpr grid_track minmax( grid_size low, grid_size high ) noexcept` — Track of minmax( low, high )

### `ne::ui::grid_repeat`(enum)

```cpp
enum class grid_repeat : u8
```

Repetition with an automatic count (CSS repeat( auto-fill / auto-fit, … ))

- `none` — No repetition
- `fill` — Repeats as many as fit
- `fit` — Like fill, but repeated tracks without elements become 0 (remaining elements expand)

### `ne::ui::grid_template`(class)

```cpp
class grid_template
```

Track list (grid_template_columns / rows and grid_auto_columns / rows). tracks [repeat_first, repeat_first + repeat_count) is the auto-repeated group (none if repeat is none). Contents are shared, compared by content (copying a style does not copy the list)

- `grid_template() = default` — Creates an empty owner
- `grid_template( std::vector<grid_track> track_list )` — Makes it from tracks without repetition
- `grid_template( std::vector<grid_track> before, grid_repeat repeat_mode, std::vector<grid_track> repeated, std::vector<grid_track> after )` — Creates from tracks before, repeated, and after
- `std::span<const grid_track> tracks() const noexcept` — Tracks
- `grid_repeat repeat() const noexcept` — Repetition kind
- `std::size_t repeat_first() const noexcept` — Index of the first repeated track
- `std::size_t repeat_count() const noexcept` — Number of repeated tracks
- `bool empty() const noexcept` — No tracks

### `ne::ui::grid_flow`(enum)

```cpp
enum class grid_flow : u8
```

Auto-placement order (CSS grid-auto-flow; no dense)

- `row` — Placed in row order (left to right, top to bottom)
- `column` — Placed in column order (top to bottom, left to right)

### `ne::ui::grid_placement`(struct)

```cpp
struct grid_placement
```

Lines an element is placed on (CSS grid-column / grid-row). Line numbers start at 1; negative counts from the end (-1 is the last line). 0 is auto. If both start and end are auto, placed automatically (spanning span tracks)

- `i16 start = 0` — Start line
- `i16 end = 0` — End line
- `u16 span = 1` — Number of tracks spanned
- `static constexpr grid_placement automatic( u16 count = 1 ) noexcept` — Placed automatically (spanning count)
- `static constexpr grid_placement at( i16 line, u16 count = 1 ) noexcept` — Spans count from line line
- `static constexpr grid_placement between( i16 first, i16 last ) noexcept` — From line first to last

### `ne::ui::overflow`(enum)

```cpp
enum class overflow : u8
```

Handling of content overflowing the inner area

- `visible` — Overflows visibly
- `hidden` — Clips overflowing content to the element's rounded rectangle
- `scroll` — Clipped, with contents offset by document::set_scroll()

### `ne::ui::overflow_axes`(struct)

```cpp
struct overflow_axes
```

Horizontal and vertical overflow (CSS overflow-x and overflow-y). If only one is visible, that direction is treated as scroll, as in CSS (clipping applies to both directions, so it cannot stay visible)

- `overflow x = overflow::visible` — Horizontal
- `overflow y = overflow::visible` — Vertical
- `constexpr overflow_axes( overflow both ) noexcept` — Same for both (overflow::hidden etc. can be assigned directly)
- `constexpr overflow_axes( overflow horizontal, overflow vertical ) noexcept` — Horizontal and vertical
- `constexpr bool clips() const noexcept` — Clips overflowing content
- `constexpr bool scrolls( int axis ) const noexcept` — Whether contents can be offset along axis (0: horizontal, 1: vertical)
- `constexpr bool scrolls() const noexcept` — Whether contents can be offset in either direction

### `ne::ui::layout_style`(struct)

```cpp
struct layout_style
```

Layout style (a subset of CSS Flexbox and Grid)

- `ui::display display = ui::display::flex` — Display
- `ui::position position = ui::position::normal` — Positioning (normal or absolute)
- `flex_direction direction = flex_direction::row` — Main axis direction
- `flex_wrap wrap = flex_wrap::no_wrap` — Wrapping
- `justify justify_content = justify::normal` — Distribution of main axis free space
- `justify align_content = justify::normal` — Distribution of cross axis free space to wrapped lines (Flexbox) or row tracks (Grid)
- `align align_items = align::stretch` — How children are aligned on the cross axis (in Grid, the vertical alignment within the cell)
- `align align_self = align::automatic` — Own cross axis alignment
- `align justify_items = align::stretch` — Horizontal alignment within Grid cells
- `align justify_self = align::automatic` — Own alignment within a grid row
- `overflow_axes overflow` — Overflow handling (horizontal and vertical; assigning overflow::hidden etc. sets both)
- `bool scrollbar_gutter = false` — With overflow::scroll, reserves space to the right of the contents for a vertical scrollbar (visual_style::scrollbar hover_width + margin × 2) (CSS scrollbar-gutter: stable; reserved even when not scrollable). Selected row backgrounds do not overlap the scrollbar
- `float flex_grow = 0.0f` — Share of free space received
- `float flex_shrink = 1.0f` — Share of shrinking when space is short
- `length flex_basis` — If auto, width / height; if that is also auto, content size
- `length width` — Width
- `length height` — Height
- `length min_width` — Minimum width
- `length min_height` — Minimum height
- `length max_width` — Maximum width (auto means no limit)
- `length max_height` — Maximum height
- `float aspect_ratio = 0.0f` — Width ÷ height (CSS aspect-ratio; 0 is auto). When one of width and height is determined and the other is auto, the other comes from the ratio (of sizes including border and padding). Images keep their own ratio even when this is 0. If the content does not fit, an element that does not clip grows to its content. As in CSS, the ratio is not used when Flexbox stretch determines both sizes (use align-self: start etc. to keep it). In Grid the width fills the cell and the height comes from the ratio
- `edges padding` — Inner padding
- `edges margin` — Outer margin
- `edge_flags margin_auto` — Sides that are auto (CSS margin: auto; splits free space to push or center)
- `glm::vec2 gap = glm::vec2( 0.0f )` — Gap between children (x: between columns, y: between rows)
- `offset_edges inset` — CSS left / top / right / bottom (inset_specified marks the sides that are not auto). Percentages refer to the inside of the parent's border for absolute, and to the parent's content size (the cell in Grid) for relative

  CSS left / top / right / bottom. inset_specified marks non-auto sides. absolute: distance from the parent's inside. If only one of left/right (top/bottom) is given, it is placed relative to that side; if both and width (height) is auto,

  ```cpp
  it stretches to fill between them (if the size is set, left / top win). If neither, the left / top values (default 0).
  ```

  relative: offset from the laid-out position (left moves right, right moves left; left / top win if both). Unused for normal

- `edge_flags inset_specified` — Sides with positions written (for absolute)
- `grid_template grid_columns` — Grid (for display::grid; gap is between columns and rows). Explicit tracks (if none, grid_auto_columns for as many as placed elements)
- `grid_template grid_rows` — Grid row tracks
- `grid_template grid_auto_columns` — Sizes of tracks added beyond the explicit ones (repeated in order; auto if none)
- `grid_template grid_auto_rows` — Grid auto row tracks
- `grid_flow grid_auto_flow = grid_flow::row` — Grid auto-placement direction
- `grid_placement grid_column` — Column position in the grid
- `grid_placement grid_row` — Grid row position

### `ne::ui::scrollbar_style`(struct)

```cpp
struct scrollbar_style
```

Scrollbar (in the scrollable directions of an overflow::scroll element). Drawn over the contents and takes no layout space (layout_style::scrollbar_gutter reserves room for the vertical one). Vertical on the right edge, horizontal on the bottom edge. Thicker with the track drawn while hovered or dragged (ui::interaction decides the state)

- `bool visible = true` — Show
- `float width = 6.0f` — Thumb thickness (logical pixels)
- `float hover_width = 10.0f` — Thickness while hovered or dragged (also the hit-test thickness)
- `float margin = 3.0f` — Gap from the inside of the frame (logical pixels)
- `float min_length = 24.0f` — Minimum length of the thumb (logical pixels)
- `color track = color::rgba( 0xFFFFFF14 )` — Track color
- `color thumb = color::rgba( 0xFFFFFF4D )` — Thumb color
- `color thumb_hover = color::rgba( 0xFFFFFF80 )` — Thumb color when hovered
- `color thumb_active = color::rgba( 0xFFFFFFB3 )` — Thumb color while dragging

### `ne::ui::transform_style`(struct)

```cpp
struct transform_style
```

Appearance. Border width is added to the inner padding of layout even if the color is transparent (as in CSS border). Transform (CSS transform translate and scale): used only for drawing and hit testing, not re-layout. Also applies to descendants. Scales by scale around origin (transform_origin; fraction 0–1) of the element's rectangle and moves by translate (logical pixels)

- `offset_2d translate` — Offset (logical pixels plus a percentage of the element's own size)
- `glm::vec2 scale = glm::vec2( 1.0f )` — Scale
- `float rotate = 0.0f` — Degrees (clockwise; transitions and keyframes interpolate the angle as is, so 0 → 360 is one full turn)
- `bool identity() const noexcept` — No transform
- `transform_style combined( const transform_style& other ) const noexcept` — Combines two (translations add, scales multiply, angles add; same as combining a transform list)

### `ne::ui::image_name`(struct)

```cpp
struct image_name
```

An image name (registered with document::set_inline_image; for .nss url( … ), a path from assets/) turned into a number so styles hold no strings (process-wide; the same name has the same number; callable from any thread)

- `u32 id = 0` — Number (0 is none)
- `explicit image_name( std::string_view name )` — From a name (none if empty)
- `std::string text() const` — The name
- `explicit operator bool() const noexcept` — Has an image

### `ne::ui::background_size`(struct)

```cpp
struct background_size
```

Size of the background image (CSS background-size)

- `mode kind = mode::lengths` — How it is decided: lengths (width and height), contain (keeps the ratio; largest size showing the whole image), cover (keeps the ratio; smallest size covering the element)
- `length width` — Width (percentages refer to the inside of the border; original size if both are auto, original ratio if one is)
- `length height` — Height

### `ne::ui::background_repeat`(struct)

```cpp
struct background_repeat
```

Directions in which the background image repeats (CSS background-repeat)

- `bool x = true` — Repeats horizontally
- `bool y = true` — Repeats vertically

### `ne::ui::background_image_style`(struct)

```cpp
struct background_image_style
```

Background image (CSS background-image etc.). Drawn over the background color and under the border. Placed relative to the inside of the border; repetition continues under the border

- `image_name image` — Image
- `background_size size` — Size
- `offset_2d position` — Position (percentages refer to the free space: inside of the border minus the image; top left by default)
- `background_repeat repeat` — Repetition

### `ne::ui::slice_repeat`(enum)

```cpp
enum class slice_repeat : u8
```

How the edges and middle of a border image are filled (CSS border-image-repeat)

- `stretch` — Stretches
- `repeat` — Tiles from the center (cut at both ends)
- `round` — Tiles, scaled slightly so that a whole number fits

### `ne::ui::border_image_repeat`(struct)

```cpp
struct border_image_repeat
```

Horizontal and vertical filling of a border image

- `slice_repeat x = slice_repeat::stretch` — Horizontal
- `slice_repeat y = slice_repeat::stretch` — Vertical

### `ne::ui::border_image_style`(struct)

```cpp
struct border_image_style
```

Border image (nine-slice; CSS border-image). Drawn instead of the border color when the image is registered. Does not change layout (reserve space with border-width)

- `static constexpr offset_edges whole() noexcept` — 100% on all four sides (default of slice and width)
- `image_name image` — Image
- `offset_edges slice = whole()` — Where to cut the image (image pixels from each side, or a percentage of the image size)
- `bool fill = false` — Also draws the middle
- `offset_edges width = whole()` — Drawn thickness (percentages refer to border-width; 100% is the border width)
- `border_image_repeat repeat` — How the edges and middle are filled

### `ne::ui::object_fit`(enum)

```cpp
enum class object_fit : u8
```

How an image fits its box (CSS object-fit) when their aspect ratios differ

- `fill` — Stretches to the box (changes the ratio)
- `contain` — Keeps the ratio; the largest size showing the whole image (leaves empty space)
- `cover` — Keeps the ratio; the smallest size covering the box (the overflow is not drawn)
- `none` — Original size
- `scale_down` — The smaller of none and contain

### `ne::ui::auto_color`(struct)

```cpp
struct auto_color
```

A color or auto (the value of caret-color and selection-color)

- `std::optional<color> fixed` — The color (auto if none)

### `ne::ui::visual_style`(struct)

```cpp
struct visual_style
```

Visual style (background, shadow, transform, opacity, cursor, ...)

- `box_style background` — Background and border
- `background_image_style background_image` — Background image
- `border_image_style border_image` — Border image (nine-slice)
- `std::vector<shadow_style> shadows` — Shadows (earlier ones in front). Outer shadows are drawn under the background, inset ones over the background and its image
- `backdrop_style backdrop` — Blurs what is seen behind or changes its brightness or saturation (CSS backdrop-filter; use with a translucent background)
- `int z_index = 0` — Draw order (CSS z-index; larger is in front; element order if equal). Compared only among children of the same parent, and hit testing uses the same order. Unlike CSS, every element is a stacking context and position is not required: children never go past their parent's siblings
- `float opacity = 1.0f` — Also applies to children (multiplied into color opacity per element; overlaps are not composited as a group). An element at 0 is still hit-tested, as in CSS (use visible or hit_testable to exclude it)
- `std::optional<color> text_color` — Text color. Inherited by descendant text elements (from the nearest ancestor; the text_content color if none)
- `std::optional<auto_color> caret_color` — Caret color of text fields (CSS caret-color). If none, from the nearest ancestor. The text color if none is found or it is auto
- `std::optional<auto_color> selection_color` — Selection color of text fields. If none, from the nearest ancestor. The text_field default if none is found or it is auto
- `bool hit_testable = true` — Can be picked by hit testing (children are still picked even if false)
- `bool focusable = false` — Selectable with keyboard and gamepad (ui::interaction; pressing moves focus)
- `bool text_input = false` — Text input field (while focused, arrow keys, Enter and Space are not used for focus movement or confirmation)
- `bool adjustable = false` — Left/right directions change a value (sliders; while focused, left/right become event_type::adjust instead of moving focus)
- `bool draggable = false` — Pressing and moving starts a drag (ui::interaction; if false, small movements still count as a click)
- `std::optional<platform::cursor_shape> cursor` — Cursor shape when hovered (the ancestor's if none; an arrow if none anywhere)
- `scrollbar_style scrollbar` — Appearance of the scroll bar (used for overflow::scroll)
- `transform_style transform` — Transform
- `transform_style individual_transform` — CSS individual translate / scale / rotate (drawn combined with transform: shown_transform())
- `glm::vec2 transform_origin = glm::vec2( 0.5f )` — Origin of the transform (as a fraction of the element's rectangle; 0,0 is the top left)
- `std::optional<bool> visible` — Visible or not (CSS visibility; the ancestor's if none; visible if none anywhere). Invisible elements take space but are not drawn and are not picked by hit testing or focus. Children are visible by their own visibility (as in CSS)
- `ui::object_fit object_fit = ui::object_fit::fill` — Size of an image element inside its box
- `offset_2d object_position` — Position of an image element inside its box (centered by default). Percentages refer to the free space (box - image); 100% aligns to the right / bottom
- `transform_style shown_transform() const noexcept` — Transform used for drawing (transform combined with individual translate / scale / rotate)

### `ne::ui::white_space_collapse`(enum)

```cpp
enum class white_space_collapse : u8
```

How spaces and newlines of text written in .nui are handled (the part of CSS white-space other than wrapping). Text passed from C++ with set_text() etc. is always shown as is

- `collapse` — Runs of spaces and newlines become one space (normal, nowrap)
- `preserve_breaks` — Keeps newlines; runs of spaces within a line become one (pre-line)
- `preserve` — Keeps both (pre, pre-wrap). Tabs advance to every 8th character

### `ne::ui::text_content`(struct)

```cpp
struct text_content
```

Text style (contents of text elements). Non-text elements also hold computed styles and pass inherited fields (font size, line height, alignment, wrapping, white space handling, weight, italic, letter spacing, family, outline, glow) to descendants (as in CSS; is_inherited in ui/style_sheet.h)

- `float size = 16.0f` — Font size (logical pixels)
- `float line_height = 1.3f` — Line height (multiple of font size)
- `text_align align = text_align::start` — Alignment
- `bool wrap = true` — Wraps at the parent's width
- `bool ellipsis = false` — Ends an unwrapped line that does not fit with "…" (CSS text-overflow: ellipsis). Written on the text element; as in CSS it works only when overflow is not visible and the text does not wrap. Not inherited
- `u32 line_clamp = 0` — If not 0, shows up to this many lines and ends the last one with "…" if there is more (CSS line-clamp). Not inherited
- `white_space_collapse collapse = white_space_collapse::collapse` — How spaces and newlines of text written in .nui are handled
- `bool italic = false` — Italic (text_options::italic)
- `float letter_spacing = 0.0f` — Width added between glyphs (logical pixels; text_options::letter_spacing)
- `float weight = 0.0f` — Weight (100–900; 0 means the font's weight; text_options::weight)
- `std::string family` — Font family (font_library; default family if empty or unknown)
- `text_style style` — Color and decoration

### `ne::ui::image_content`(struct)

```cpp
struct image_content
```

Contents of an image element

- `u32 texture = shader::invalid_index` — Texture bindless index
- `glm::vec2 size = glm::vec2( 0.0f )` — Intrinsic size (logical pixels; used when width / height are auto)
- `image_style style` — Appearance

<a id="ne-ui-style_sheet-h"></a>

## `ne/ui/style_sheet.h`

ui::style_sheet: named style rules (a subset of CSS classes and states).

- Elements get class names (document::add_class(), ...) and states (hovered, pressed, focused, selected, ...). hover / pressed / focus / focus-visible / focus-within are set by ui::interaction; selected / disabled / checked etc. are set by the game.
- A rule is a "selector" plus a "style patch" (style_patch; overrides only written fields). Selectors: `.card`, `.card.big:hover`, `.panel:focus-visible`, `:disabled`, `.button:hover .label` (ancestor condition; space-separated), `.list > .row` (direct parent condition; separated by >), `.row:not( .selected )` / `:not( :hover, .a )` (one .class or :state each), `:enabled` (= :not( :disabled )), position among the parent's children (`:first-child`, `:last-child`, `:only-child`, `:nth-child( 2n + 1 )`, `:nth-last-child( odd )`; as in CSS, hidden elements are counted too). Types, #id, attributes, siblings (+ ~), pseudo-elements etc. are not supported (reported).
- Element style (same cascade order as CSS): starts from the style written in C++ (document::create / edit_layout / edit_visual / set_text_content; like browser defaults), with inherited text fields taken from the parent (except fields set in C++ to non-default values). Matching rules stack by "layer (style_layer; widget < application) → specificity (count of classes and states) → sheet order → rule order" (later wins), then inline style (markup style="" = document::set_inline_style), then !important declarations with layers reversed (inline !important last).
- Inherited are the text fields (font-size, line-height, text-align, white-space, font-weight, font-style, letter-spacing, font-family, text-outline, text-glow), text color, caret and selection colors, cursor and visibility. Text fields can be written on non-text elements and are inherited by descendant text elements. text-decoration is not inherited.

Files (.nss; parse_style_sheet()). Notation CSS allows is read with CSS meaning wherever possible. Things CSS allows but nss does not support are reported separately from errors as "valid CSS but not supported by nss: …" (unsupported_prefix).

```cpp
/* comments */ and // comments (nss only). $name: value; defines variables (replaces $name in later values; nss only).
.card, .chip:hover { background: #ffffff10; border-radius: 10px; transition: background 0.12s ease-out; }
If any selector in a list cannot be read, the whole rule is dropped (as in CSS). Property names and keywords are case-insensitive.
Every property accepts initial (default value), inherit (parent's value), and unset (inherit for inherited properties, initial otherwise). A trailing !important is also allowed.
Lengths: px (unitless numbers are px too; nss only), em (for font-size, multiples of the parent's font size; for other properties, of the element's own font size),
rem (multiples of the root element's font size; rem_pixels if none), vw / vh / vmin / vmax (1/100 of the screen size; logical pixels),
percentages (size properties, font-size, line-height). Wherever a number or length is accepted, the expressions calc() / min() / max() / clamp()
are too (put spaces around + and -). Percentages can be used in them for width and height with their minimums and maximums, flex-basis, left etc.
and translate. min / max between two values with percentages, and min / max with percentages in left etc. or translate, cannot be read.
Properties:
Layout: display (flex / grid / none), position (static / relative / absolute), flex-direction, flex-wrap, flex-flow, flex
(none / auto / grow [shrink] [basis]; with one number, basis is 0), flex-grow, flex-shrink, flex-basis, justify-content, align-items,
align-self (these two also take baseline: aligns the text bottoms of children in a row), align-content, justify-items, justify-self, place-items / place-content / place-self (vertical [horizontal]), overflow, overflow-x, overflow-y
(visible / hidden / scroll / auto; auto is the same as scroll: scrollbars are drawn only when overflowing; overflow takes 1–2 values: horizontal vertical), scrollbar-gutter (auto / stable),
width, height (auto / 12px / 50% / fit-content / min-content / max-content), min-width, min-height (auto / 12px / 50%), max-width, max-height (none / auto / length),
aspect-ratio (auto / 16 / 9 / 1.5; width ÷ height; see layout_style::aspect_ratio in style.h),
box-sizing (border-box only; sizes always include border and padding), padding, margin, inset (1–4 values in CSS order; margin and inset also accept auto),
padding-left etc. and margin-left etc. (1 value), left / top / right / bottom (auto and percentages too, also in inset; for absolute, distance from the parent's inside, stretching
if both sides are given and size is auto; for relative, offset from the laid-out position; unused for static; layout_style::inset in style.h),
gap (1–2 values: row column), row-gap, column-gap, grid-* (grid-template-columns, ...).
Appearance: background (none / color / gradient / [url( path )] [position [/ size]] [repeat] [color]),
background-color, background-image (none / url( path ) / gradient), background-size (auto / cover / contain / 1–2 lengths or percentages),
gradients are linear-gradient( [angle or to side [side],] color [position [position]], color, … ), radial-gradient( [circle / ellipse] [1–2 radii / closest-side etc.] [at position], … ),
conic-gradient( [from angle] [at position], … ), and the repeating- forms that repeat from the first color to the last (positions are lengths or percentages; angles or percentages for conic),
background-position (same syntax as object-position; top left by default), background-repeat (repeat / repeat-x / repeat-y / no-repeat; 1–2 values),
border-image (url( path ) slice [fill] [/ width] [repeat]), border-image-source, border-image-slice (1–4 image pixel counts or percentages, and fill),
border-image-width (1–4 lengths or multiples of border-width), border-image-repeat (stretch / repeat / round; 1–2 values),
url( path ) is a path from assets/ (loaded by the caller: app::ui_images; names registered in C++ also work), border-radius (1–4 values; for image elements, also rounds the image),
border, border-top etc. (width, style and color in any order; any may be omitted; width is a length or thin / medium / thick; style solid,
none / hidden give width 0, dashed etc. draw as solid; writing a width without a style gives solid (nss only; CSS draws nothing),
omitting color leaves the color unchanged), border-width, border-color, border-style (1–4 values), border-top-width etc. (per side),
box-shadow (none / [inset] x y [blur [spread]] color; color may come first or last; list several with commas, earlier ones in front; inset draws inside the border),
backdrop-filter (none / blur( length ) brightness( factor ) saturate( factor ) grayscale( 0–1 ) separated by spaces; changes what is seen behind; screen UI only; see visual_style::backdrop in style.h),
opacity (number or percentage), z-index (auto / integer; draw order among siblings; see visual_style::z_index in style.h), visibility (visible / hidden / collapse), color,
caret-color (auto / color; caret of text fields; auto is the text color), selection-color (auto / color; selection of text fields; nss only), cursor (default / auto / pointer / text / move / *-resize /
not-allowed / none), pointer-events (auto / none), focusable, draggable (true / false; nss only),
object-fit (fill / contain / cover / none / scale-down), object-position (length, percentage or left / center / right and top / center / bottom;
1–2 values), transform (none / translate( x[, y] ) translateX( x ) translateY( y ) scale( s[, sy] ) scaleX( s ) scaleY( s ) rotate( angle ), space-separated;
order does not matter: translations add, scales multiply, angles add; translation percentages refer to the element's own size), translate / scale / rotate (CSS individual properties; combined the same way as transform),
transform-origin (percentages or left / center / right and top / center / bottom; 1–2 values).
Text (inherited by descendant text elements): font ([italic] [weight] size[/line-height] family), font-size, font-weight (1–1000 / normal / bold),
font-style (normal / italic / oblique), letter-spacing (normal / length; not added at line ends),
font-family (a font_library family name; only the first in a list), line-height (multiplier / normal / percentage / em / length; all inherited as a multiplier),
text-align(start / center / end / left / right)、
white-space (normal / nowrap / pre / pre-wrap / pre-line; space and newline handling applies only to text written in .nui, text passed from C++ is shown as is), line-clamp (none / number of lines; not inherited; ends the last line with "…" if there is more, and the height is that many lines),
text-overflow (clip / ellipsis; not inherited; write it on the text element together with white-space: nowrap; overflow: hidden), text-outline / text-glow (none / width or radius plus color; outline and glow; nss only),
text-decoration (none / underline / line-through / both), text-decoration-color.
transition (none / [property] [duration] [curve] [delay], …; order does not matter; the first time is the duration and the second the delay; omitting the property means all.
Properties are all, background, border-color, border-width, color, opacity, border-radius, box-shadow, backdrop-filter, transform, translate, scale, rotate, and
per-side borders, width and height (also to and from auto and content sizes), min-width etc., padding, margin, inset, left etc., gap, flex, flex-grow, flex-basis
(between numbers only). Groups with non-animatable or unknown properties are dropped individually. Curves are linear / ease / ease-in / ease-out / ease-in-out / cubic-bezier()),
animation (none / name duration [curve] [delay] [count / infinite] [normal / alternate] [none / forwards / backwards / both], …).
@keyframes name { from { … } 50% { … } to { … } } (0%–100%; lists like "0%, 100% { … }" are allowed; writing the same name
again replaces the earlier one; only animatable properties; !important declarations are not used).
@font-face { font-family: family; src: "fonts/Title.ttf"; } (src may also be url( … ); only the first in a list; src is a path from assets/;
the caller loads it: app::ui_font_faces; style_sheet::font_faces()).
Colors: #rgb, #rgba, #rrggbb, #rrggbbaa, rgb() / rgba() (comma or space separated, / opacity, percentages too), hsl() / hsla(), transparent, named colors (148).
```

- Transitions: writing transition( property, seconds, curve ) in a rule animates that property over time when it changes (advanced by document::update()'s delta_time). Animatable: colors (background, border, text), opacity, corner radius, border width, shadow, backdrop blur, transform, sizes, padding, margins and positions (re-laid out every frame while moving). The transition of the most specific rule is used (as in CSS, overridden as a whole). Reversing midway goes back from the current value. Not animated for an element's first style after creation.
- Keyframe animations: writing animation in a rule starts it when that name applies (including when the element is created), and when the name no longer applies it stops and returns to the base style. Animatable properties are the same as transitions (except border width, sizes, padding, margins and positions). Animated values stack on top of styles and transitions and are used for drawing and hit testing (document::visual() is the style before stacking; no re-layout).

### `ne::ui::easing`(struct)

```cpp
struct easing
```

Transition timing curve (CSS cubic-bezier)

- `float x1 = 0.25f` — x of the first control point
- `float y1 = 0.1f` — y of the first control point
- `float x2 = 0.25f` — x of the second control point
- `float y2 = 1.0f` — y of the second control point
- `static constexpr easing linear() noexcept` — Linear
- `static constexpr easing ease() noexcept` — ease
- `static constexpr easing ease_in() noexcept` — ease-in
- `static constexpr easing ease_out() noexcept` — ease-out
- `static constexpr easing ease_in_out() noexcept` — ease-in-out
- `static constexpr easing cubic_bezier( float p1x, float p1y, float p2x, float p2y ) noexcept` — cubic-bezier( p1x, p1y, p2x, p2y )
- `float operator()( float t ) const noexcept` — Value at progress t (0–1)

### `ne::ui::style_property`(enum)

```cpp
enum class style_property : u8
```

Style property (properties rules can write)

- `display` — display
- `position` — position
- `direction` — flex-direction
- `wrap` — flex-wrap
- `justify_content` — justify-content
- `align_items` — align-items
- `align_self` — align-self
- `overflow_x` — overflow-x
- `overflow_y` — overflow-y
- `scrollbar_gutter` — scrollbar-gutter
- `flex_grow` — flex-grow
- `flex_shrink` — flex-shrink
- `flex_basis` — flex-basis
- `width` — width
- `height` — height
- `min_width` — min-width
- `min_height` — min-height
- `max_width` — max-width
- `max_height` — max-height
- `aspect_ratio` — aspect-ratio
- `padding_left` — padding-left
- `padding_top` — padding-top
- `padding_right` — padding-right
- `padding_bottom` — padding-bottom
- `margin_left` — margin-left
- `margin_top` — margin-top
- `margin_right` — margin-right
- `margin_bottom` — margin-bottom
- `margin_left_auto` — margin-left: auto
- `margin_top_auto` — margin-top: auto
- `margin_right_auto` — margin-right: auto
- `margin_bottom_auto` — margin-bottom: auto
- `column_gap` — column-gap
- `row_gap` — row-gap
- `left` — left
- `top` — top
- `right` — right
- `bottom` — bottom
- `left_specified` — left was written (a mark for sides with a position; used when merging styles)
- `top_specified` — top was written (a mark for sides with a position; used when merging styles)
- `right_specified` — right was written (a mark for sides with a position; used when merging styles)
- `bottom_specified` — bottom was written (a mark for sides with a position; used when merging styles)
- `align_content` — align-content
- `justify_items` — justify-items
- `justify_self` — justify-self
- `grid_template_columns` — grid-template-columns
- `grid_template_rows` — grid-template-rows
- `grid_auto_columns` — grid-auto-columns
- `grid_auto_rows` — grid-auto-rows
- `grid_auto_flow` — grid-auto-flow
- `grid_column` — grid-column
- `grid_row` — grid-row
- `background` — background
- `gradient` — Gradient (linear-gradient() and the like in background)
- `radius` — border-radius
- `background_image` — background-image
- `background_size` — background-size
- `background_position` — background-position
- `background_repeat` — background-repeat
- `border_image_source` — border-image-source
- `border_image_slice` — border-image-slice
- `border_image_fill` — fill of border-image-slice
- `border_image_width` — border-image-width
- `border_image_repeat` — border-image-repeat
- `border_top_width` — border-top-width
- `border_right_width` — border-right-width
- `border_bottom_width` — border-bottom-width
- `border_left_width` — border-left-width
- `border_top_color` — border-top-color
- `border_right_color` — border-right-color
- `border_bottom_color` — border-bottom-color
- `border_left_color` — border-left-color
- `shadow` — box-shadow
- `backdrop_filter` — backdrop-filter
- `opacity` — opacity
- `z_index` — z-index
- `text_color` — color
- `caret_color` — caret-color
- `selection_color` — selection-color
- `hit_testable` — Hit testing (hit-testable)
- `focusable` — Focusable (focusable)
- `draggable` — Draggable (draggable)
- `cursor` — cursor
- `scrollbar` — Appearance of the scroll bar (scrollbar-*)
- `transform` — transform
- `translate` — translate
- `scale` — scale
- `rotate` — rotate
- `transform_origin` — transform-origin
- `visible` — visibility
- `object_fit` — object-fit
- `object_position` — object-position
- `font_size` — font-size
- `line_height` — line-height
- `text_align` — text-align
- `text_wrap` — text-wrap
- `text_overflow` — text-overflow
- `white_space_collapse` — space and newline handling of white-space
- `line_clamp` — line-clamp
- `font_style` — font-style
- `letter_spacing` — letter-spacing
- `font_weight` — font-weight
- `font_family` — font-family
- `text_outline` — text-outline color
- `text_outline_width` — text-outline width
- `text_glow` — text-glow color
- `text_glow_radius` — text-glow radius
- `text_underline` — Underline (text-decoration: underline)
- `text_strikeout` — Strikeout (text-decoration: line-through)
- `text_decoration_color` — Color of underlines and strikeouts (text-decoration-color)
- `count` — Number of properties (sentinel; not used as a property)

### `ne::ui::style_property_set`(class)

```cpp
class style_property_set
```

Set of style_property (properties written by a style patch). for_each() visits only present properties in index order

- `void insert( style_property p ) noexcept` — Adds a property
- `bool contains( style_property p ) const noexcept` — Contains the property
- `bool empty() const noexcept` — Empty
- `style_property_set& operator|=( const style_property_set& other ) noexcept` — Union
- `style_property_set& operator&=( const style_property_set& other ) noexcept` — Intersection
- `style_property_set& operator-=( const style_property_set& other ) noexcept` — Removes other's properties
- `template <class F> void for_each( F&& f ) const` — Calls f for each present property

### `ne::ui::animation_fill`(enum)

```cpp
enum class animation_fill : u8
```

Whether keyframe animation values are kept before start and after end (CSS animation-fill-mode)

- `none` — Keep no values
- `forwards` — Keeps the last keyframe's value after it ends
- `backwards` — Uses the first keyframe's value during the delay before starting too
- `both` — Keep values both before and after

### `ne::ui::animation_spec`(struct)

```cpp
struct animation_spec
```

Keyframe animation (CSS animation). name is a style_sheet::keyframes name

- `std::string name` — Keyframes name
- `float duration = 0.0f` — Length of one iteration (seconds)
- `float delay = 0.0f` — Time before starting (seconds)
- `ui::easing curve = ui::easing::ease()` — Speed curve (applied between each pair of keyframes, as in CSS)
- `float iterations = 1.0f` — Iteration count (fractions allowed; std::numeric_limits<float>::infinity() continues forever)
- `bool alternate = false` — Ping-pong (every even iteration runs backwards)
- `animation_fill fill = animation_fill::none` — Whether values are kept before and after

### `ne::ui::transition_spec`(struct)

```cpp
struct transition_spec
```

One transition (property, duration, curve)

- `style_property property = style_property::count` — Property changed over time (count means every property that can change)
- `float duration = 0.0f` — Length (seconds)
- `float delay = 0.0f` — Time before starting (seconds)
- `ui::easing curve = ui::easing::ease()` — Timing curve

### `ne::ui::style_context`(struct)

```cpp
struct style_context
```

Parent style and font sizes when stacking rules (bases for inherit and em/rem; passed by the document during style computation)

- `const layout_style* parent_layout = nullptr` — Parent's computed style (absent for the root; inherit gives the default)
- `const visual_style* parent_visual = nullptr` — Parent's visual style
- `const text_content* parent_text = nullptr` — Parent's text style
- `float parent_font_size = rem_pixels` — Base for em and % in font-size (parent's font size)
- `float font_size = rem_pixels` — Base for em (the element's own text size; pixels)
- `float root_font_size = rem_pixels` — Base for rem (the root element's text size; pixels)
- `glm::vec2 viewport` — Base for vw and vh (screen size; logical pixels)

### `ne::ui::style_patch`(class)

```cpp
class style_patch
```

Style patch (overrides only written fields). Written as a chain like sheet.rule( ".card:hover" ).background( c ).radius( r )

- `NE_UI_LAYOUT_PROPERTIES( NE_UI_LAYOUT_SETTER )` — Functions that write layout properties (generated per property by macro)
- `NE_UI_VISUAL_PROPERTIES( NE_UI_VISUAL_SETTER )` — Functions that write visual properties (generated per property by macro)
- `NE_UI_TEXT_PROPERTIES( NE_UI_TEXT_SETTER )` — Functions that write text properties (generated per property by macro)
- `style_patch& padding( const edges& e )` — All four paddings (CSS padding)
- `style_patch& margin( const edges& e )` — All four margins (CSS margin)
- `style_patch& margin_auto( const edge_flags& e )` — Marks sides with margin: auto
- `style_patch& inset( const offset_edges& e )` — All four offsets (CSS inset)
- `style_patch& inset_specified( const edge_flags& e )` — Marks sides whose offset is specified
- `style_patch& border_width( float w )` — All four border sides together (CSS border-width / border-color / border)
- `style_patch& overflow( overflow_axes o )` — Horizontal and vertical together (CSS overflow)
- `style_patch& gap( glm::vec2 g )` — Gap between children (x: between columns, y: between rows; CSS column-gap and row-gap)
- `style_patch& border_color( const color& c )` — Writes the border color on all sides
- `style_patch& border( float w, const color& c )` — Writes border width and color on all sides
- `style_patch& transition( style_property property, float duration, easing curve = easing::ease(), float delay = 0.0f )` — Transitions (successive calls add). transition_all covers all animatable properties. no_transition clears them (no animation)
- `style_patch& transition_all( float duration, easing curve = easing::ease(), float delay = 0.0f )` — Adds transitions to all animatable properties
- `style_patch& no_transition()` — Clears transitions (transition: none)
- `bool has_transitions() const noexcept` — Has transitions
- `std::span<const transition_spec> transitions() const noexcept` — Transitions
- `style_patch& animation( animation_spec spec )` — Keyframe animations (successive calls add; for the same property the later wins). no_animation clears them (stops). As with transitions, those of the most specific rule are used as a whole
- `style_patch& no_animation()` — Clears animations (animation: none)
- `bool has_animations() const noexcept` — Has animations
- `std::span<const animation_spec> animations() const noexcept` — Animations
- `bool has( style_property p ) const noexcept` — The property was written
- `const style_property_set& properties() const noexcept` — The set of written properties
- `bool empty() const noexcept` — Nothing written
- `style_patch& reset( const style_property_set& which )` — Sets which properties to their defaults (the values when layout_style, visual_style and text_content are constructed) (CSS initial)
- `style_patch& inherit( const style_property_set& which )` — Sets which properties to the parent's computed value (CSS inherit; copied from style_context's parent when stacking; the default if there is no parent). Text color, caret and selection colors, cursor and visibility become "none" (use the ancestor's)
- `const style_property_set& inherited_properties() const noexcept` — Properties written as inherit
- `bool inherits_from_parent() const noexcept` — A non-inherited property was written as inherit (recomputed when the parent's style changes)
- `void append_images( std::vector<image_name>& out ) const` — Appends the image names written (background-image and border-image-source) to out
- `void add_context_relative( std::string_view name, std::string_view value, bool viewport )` — Declarations depending on font size or screen size (em, rem, % in font-size, length line-height, vw, vh; added when reading .nss). Re-read with the current sizes and overwritten when stacking (when there is a style_context). viewport: whether vw or vh was used
- `bool has_context_relative() const noexcept` — Has em, rem, vw, vh, ... values
- `bool uses_viewport() const noexcept` — Has declarations using vw or vh (recomputed when the screen size changes)
- `style_patch& make_important()` — !important (CSS): moves the currently written properties, transitions and animations to the later (important) stage of stacking. merge() does not overwrite important properties with non-important ones (they win even within the same rule, as in CSS)
- `const style_property_set& important_properties() const noexcept` — !important properties
- `bool has_important() const noexcept` — Has !important properties
- `bool transitions_important() const noexcept` — Transitions are !important
- `bool animations_important() const noexcept` — Animations are !important
- `void apply( layout_style& layout, visual_style& visual, text_content* text, const style_context* context = nullptr ) const` — Overwrites the style with the written properties (text properties are not written to a null text). Without context, inherit gives defaults and font-size-dependent values use rem_pixels as the base, and vw and vh are 0
- `void apply( layout_style& layout, visual_style& visual, text_content* text, bool important, const style_context* context = nullptr ) const` — Overwrites only one stage of stacking (only !important properties if important, otherwise only the others)
- `void merge( const style_patch& other )` — Overwrites with other's written properties

### `ne::ui::keyframes`(class)

```cpp
class keyframes
```

Named list of keyframes (CSS @keyframes). Each keyframe is a patch of animatable properties (is_keyframe_animatable); other properties are unused. Without keyframes at 0 and 1, those points use the element's style values

#### `frame`(struct)

```cpp
struct frame
```

One keyframe (position and style)

- `float offset = 0.0f` — Position of the keyframe (0–1)
- `style_patch patch` — Style patch

- `explicit keyframes( std::string keyframes_name )` — Creates it with a name
- `style_patch& at( float offset )` — Keyframe at offset (0–1) (the same position gives the same one; the reference stays valid while keyframes lives)
- `void clear()` — Clears
- `const std::string& name() const noexcept` — Name
- `std::size_t size() const noexcept` — Number of keyframes
- `const frame& operator[]( std::size_t i ) const noexcept` — The i-th keyframe (in offset order)

### `ne::ui::child_order`(struct)

```cpp
struct child_order
```

Condition on the position among the parent's children (:first-child, :nth-child(), ...): the step × n + offset th child (n is 0 or more; numbers start at 1)

#### `origin`(enum)

```cpp
enum class origin : u8
```

Where counting starts

- `first` — Counts from the first child
- `last` — Counts from the last child
- `only` — The only child (step and offset are not used)

- `origin from = origin::first` — The end counting starts from
- `int step = 0` — Interval
- `int offset = 1` — Starting number
- `bool matches( u32 number, u32 count ) const noexcept` — Whether the position matches. number is 1 for the first child, count is the number of children

### `ne::ui::selector`(struct)

```cpp
struct selector
```

Selector: ancestor conditions on the left, conditions on the target element on the right

#### `part`(struct)

```cpp
struct part
```

One part of a selector (classes and states)

- `std::vector<u32> classes` — Class indices
- `state_flags states = 0` — State
- `std::vector<u32> excluded_classes` — Classes written as :not( .a ) (none of them may be present)
- `state_flags excluded_states = 0` — States in :not( :hover ) and :enabled (none of them present)
- `std::vector<child_order> orders` — Position conditions (all must match)
- `std::vector<child_order> excluded_orders` — Position conditions in :not( :first-child ) etc. (none may match)
- `bool ordered() const noexcept` — Has position conditions
- `bool direct = false` — Is the direct parent of the element of the part to the right (separated by >). If false, any ancestor

- `std::vector<part> parts` — Parts (ancestors on the left)
- `u32 specificity = 0` — Total count of classes, states and position conditions (:not() counts the one inside, :enabled counts 1)

### `ne::ui::style_dependencies`(struct)

```cpp
struct style_dependencies
```

Which states and classes of elements the rule selectors depend on. When states or classes change, the document decides how far to recompute styles (only the changed element, through children, or all descendants). Updated each time the style_sheet adds a rule

- `state_flags target_states = 0` — States in the target element's conditions (the changed element's style changes)
- `state_flags parent_states = 0` — States in the > condition immediately to the left of the target (children's styles change)
- `state_flags ancestor_states = 0` — States in ancestor conditions further left (descendants' styles change)
- `std::vector<u32> ancestor_classes` — Classes in ancestor conditions (in index order; descendants' styles change when they change)
- `bool ancestor_conditions = false` — There are rules with ancestor conditions (matches change when the parent changes)
- `bool target_orders = false` — The target's conditions include positions (when the order of children changes, the styles of that parent's children change)
- `bool ancestor_orders = false` — Ancestor conditions include positions (when the order of children changes, the styles of that parent's descendants change)
- `void add( const selector& s )` — Adds a selector
- `bool has_ancestor_class( u32 id ) const noexcept` — The class appears in ancestor conditions

### `ne::ui::style_parse_result`(struct)

```cpp
struct style_parse_result
```

Reads style sheet text (a subset of CSS; see the notes in ne/ui/style_sheet.h) and adds rules to sheet. Errors log "file:line: reason" and skip only that declaration (or that rule if its selector is unreadable)

- `u32 rules = 0` — Number of rules read
- `u32 errors = 0` — Number of messages (count of messages, including unsupported ones)
- `u32 unsupported = 0` — Of those, "valid CSS but not supported by nss"
- `std::vector<std::string> messages` — Mistake messages (the same as those logged)

### `ne::ui::style_value_kind`(enum)

```cpp
enum class style_value_kind : u8
```

Writable properties and their value kinds (editor input aids: choices, drag to adjust, color swatches)

- `keyword` — One of a fixed set of words (keywords; also true / false)
- `length` — Length (12px, 50%; also lists and auto; the first number is adjusted)
- `number` — Unitless number (flex-grow, opacity, ...)
- `color` — Color
- `other` — Shorthands (border, transition, ...)

### `ne::ui::style_property_info`(struct)

```cpp
struct style_property_info
```

Information about a style property (name and value kind)

- `std::string_view name` — CSS name
- `style_value_kind kind = style_value_kind::other` — Value kind
- `std::span<const std::string_view> keywords` — When kind is keyword (synonyms included)

### `ne::ui::style_layer`(enum)

```cpp
enum class style_layer : u8
```

Style sheet layers stacked on a document (widget defaults → application). Compared before specificity; later layers win (as in CSS @layer; for !important declarations, earlier layers win instead)

- `component` — Built-in appearance of widgets (context_menu, menu_bar, title_bar, immediate)
- `application` — Application rules (.nss files and similar)

### `ne::ui::font_face`(struct)

```cpp
struct font_face
```

@font-face (font family and its font file)

- `std::string family` — Font family
- `std::string source` — Path of the font file (from assets/)
- `u32 line = 0` — Line number

### `ne::ui::style_sheet`(class)

```cpp
class style_sheet final : non_copyable
```

A collection of named style rules (a parsed .nss)

#### `rule_entry`(struct)

```cpp
struct rule_entry
```

One rule

- `ui::selector selector` — Selector
- `style_patch patch` — Style patch
- `u32 order = 0` — Order added (with equal specificity, the later one wins)
- `std::string text` — Selector text (used in messages)
- `std::string origin` — Where the rule was written ("file name:line"; empty for rules added in C++)

- `style_patch& rule( std::string_view selector, std::string_view origin = {} )` — Adds a rule and returns its style patch (the reference stays valid while the style_sheet lives). If the selector cannot be read, logs it and returns a rule that matches no element. origin is where it was written (used in messages)
- `void clear()` — Removes all rules, keyframes and @font-face entries
- `ui::keyframes& keyframes( std::string_view name )` — Keyframes list by name (created if absent; the reference stays valid while the style_sheet lives)
- `const ui::keyframes* find_keyframes( std::string_view name ) const noexcept` — Keyframes by name (nullptr if absent)
- `void add_font_face( font_face face )` — Adds an @font-face
- `std::span<const font_face> font_faces() const noexcept` — @font-face
- `u64 version() const noexcept` — Increments on every change (the document recomputes styles; call touch() after modifying a returned style_patch later)
- `void touch() noexcept` — Notifies a change (bumps the version)
- `std::span<const u32> rules_with_class( u32 class_id ) const noexcept` — Used by document: rules keyed by the first class in the target element's conditions, and classless rules
- `std::span<const u32> rules_without_class() const noexcept` — Rules without class conditions
- `const rule_entry& at( u32 index ) const noexcept` — Rules
- `u32 size() const noexcept` — Number of rules
- `const style_dependencies& dependencies() const noexcept` — States and classes the rules depend on

### `ne::ui::builtin_style_sheet`(struct)

```cpp
struct builtin_style_sheet
```

Style sheet parsed from a string (widgets keep their built-in appearance in a function-local static; not modified after parsing)

- `style_sheet sheet` — Style sheet
- `builtin_style_sheet( std::string_view text, std::string_view file_name )` — Creates it by parsing text

### Functions, constants, type aliases and macros

- `using state_flags = u32` — States (bits)
- `inline constexpr state_flags hover = 1u << 0` — The pointer is over it (also set when it is over a descendant)
- `inline constexpr state_flags pressed = 1u << 1` — Being pressed (also set when a descendant is pressed; CSS :active)
- `inline constexpr state_flags focus = 1u << 2` — Has focus
- `inline constexpr state_flags focus_visible = 1u << 3` — Focus moved by keyboard or gamepad (show the outline)
- `inline constexpr state_flags selected = 1u << 4` — Selected
- `inline constexpr state_flags checked = 1u << 5` — Checked
- `inline constexpr state_flags disabled = 1u << 6` — Paused
- `inline constexpr state_flags invalid = 1u << 7` — The value is invalid
- `constexpr state_flags custom( u32 index ) noexcept` — States free for the game to use (:state0 – :state7 in selectors)
- `inline constexpr state_flags focus_within = 1u << 16` — It or a descendant has focus
- `std::optional<state_flags> state_from_name( std::string_view name ) noexcept` — Selector state names (hover, pressed / active, focus, focus-visible, focus-within, selected, checked, disabled, invalid, state0–7)
- `u32 class_id( std::string_view name )` — Turns a class name into an index (process-wide; the same name gets the same index; any thread)
- `std::string class_name( u32 id )` — Looks up a class name from its index
- `inline constexpr std::size_t style_property_count = static_cast<std::size_t>( style_property::count )` — Number of properties
- `std::string_view style_property_name( style_property p ) noexcept` — C++ property name (flex_shrink, ...; used in messages)
- `constexpr bool is_border_width( style_property p ) noexcept` — Border width properties
- `constexpr bool is_border_color( style_property p ) noexcept` — Border color properties
- `constexpr bool is_transform( style_property p ) noexcept` — Transform properties (transform and individual translate / scale / rotate)
- `constexpr bool is_animatable_layout( style_property p ) noexcept` — Layout properties transitions can animate (re-laid out every frame while moving)
- `constexpr bool is_animatable( style_property p ) noexcept` — Whether the property can be animated by transitions. width and height also move to and from auto, content sizes and percentages: the target layout is computed once at the start, the size moves to the size measured there (px), and on arrival becomes the written value (changes to the contents or screen size on the way are caught up on arrival). Other sizes, padding, margins and positions move only between numbers (px and percentages); to and from auto, none, min() etc. they change at once
- `constexpr bool is_keyframe_animatable( style_property p ) noexcept` — Properties keyframe animations can animate (same as transitions, except those that affect layout, such as border width and sizes)
- `constexpr bool is_inherited( style_property p ) noexcept` — Properties inherited in CSS (the parent's value if not written). Text properties are copied from the parent's text_content during style computation. For text color, caret and selection colors, cursor and visibility, "none" (std::nullopt) uses the ancestor's (ancestors are walked when drawing and hit testing)
- `inline constexpr float rem_pixels = 16.0f` — Default size of one rem (logical pixels). The CSS root font size when the root element has no font-size (default of text_content::size)
- `void inherit_text( const text_content& parent, text_content& text ) noexcept` — Copies inherited text properties (is_inherited) from parent to text (the start of an element's style computation)
- `bool same_inherited_text( const text_content& a, const text_content& b ) noexcept` — Whether all inherited text properties are equal (if not, children's styles are recomputed)
- `style_property_set differing_properties( const layout_style& layout_a, const visual_style& visual_a, const text_content* text_a, const layout_style& layout_b, const visual_style& visual_b, const text_content* text_b )` — Properties whose values differ between two styles (text properties are not compared if either text is nullptr)
- `const style_property_set& inherited_text_properties() noexcept` — Inherited text properties (is_inherited)
- `style_property_set written_text_properties( const text_content& base_text )` — Inherited properties in the C++ text style that differ from the default (they use this value instead of inheriting, as browser CSS defaults beat inheritance)
- `void apply_text_properties( const style_property_set& properties, const text_content& base_text, text_content& text )` — Copies the text properties in properties from base_text to text
- `std::optional<selector> parse_selector( std::string_view text, std::string* error = nullptr )` — Parses a selector string (empty if it cannot be parsed; the reason goes into error)
- `inline constexpr std::string_view unsupported_prefix = "CSS では書けるが nss では対応していない: "` — Marker for messages about notation valid in CSS but unsupported by nss (distinguishes them from error messages; appears in the message text)
- `inline bool is_unsupported_message( std::string_view message ) noexcept` — "Valid CSS but not supported by nss" message
- `style_parse_result parse_style_sheet( std::string_view text, style_sheet& sheet, std::string_view file_name = "<style>" )` — Reads style sheet text and adds rules to sheet
- `std::vector<std::string> parse_style_declarations( std::string_view text, style_patch& patch )` — Writes "property: value; …" (the same notation as inside .nss { }; no variables) into patch. transition and animation cannot be written. Returns the reasons for unreadable declarations (readable ones are written)
- `std::optional<color> parse_style_color( std::string_view text ) noexcept` — Reads color notation (same as .nss: #rgb, #rrggbbaa, rgb(), rgba(), transparent, white, black)
- `std::span<const style_property_info> style_properties() noexcept` — List of style property information (in the order of the parsing table)
- `const style_property_info* find_style_property( std::string_view name ) noexcept` — Information for the property with the given CSS name (nullptr if none)
- `NE_UI_LAYOUT_PROPERTIES( X )` — List of layout properties (macro)
- `NE_UI_VISUAL_PROPERTIES( X )` — List of visual properties (macro)
- `NE_UI_TEXT_PROPERTIES( X )` — List of text properties (macro)
- `NE_UI_PROPERTY_ENUM( name, path )` — Macro generating property enumerators
- `NE_UI_PATCH_SETTER( group, type, name, path )` — Macro generating patch setter functions
- `NE_UI_LAYOUT_SETTER( name, path )` — Macro generating layout property setters
- `NE_UI_VISUAL_SETTER( name, path )` — Macro generating visual property setters
- `NE_UI_TEXT_SETTER( name, path )` — Macro generating text property setters

<a id="ne-ui-text-h"></a>

## `ne/ui/text.h`

Laying out text (shaping, fallback, wrapping) and GPU data for glyph outlines.

- ui::text_system::layout() turns a UTF-8 string into a sequence of glyphs (ui::text_layout). HarfBuzz chooses glyphs and positions, and for each character the font used is the first in the given order that has the glyph (fallback).
- Glyph shapes are drawn from "outline GPU data" (HarfBuzz's harfbuzz-gpu; the Slug method). Only glyphs used for the first time are built inside layout() and appended to ui::glyph_atlas. No baked images are made, so outlines stay crisp at any size, and new glyphs do not wait.
- Passing a text_layout to draw_list::add_text() makes one shape per glyph (ui_kind_glyph).

Threads: text_system is used on the game thread (layout() is not called concurrently). glyph_atlas may be read concurrently from the render thread (ne.ui).

Per-range styles (text_options::spans): change size and weight (re-laid out), attach a draw style index (color, underline, ...), and reserve space in the text for objects (images, ...). Line height is per line, fitted to the largest thing on that line.

Out of scope: reordering right-to-left text (bidirectional), vertical text.

### `ne::ui::glyph_atlas`(class)

```cpp
class glyph_atlas final : non_copyable
```

Region holding glyph outline data (append only). On the GPU, ne.ui copies it into a buffer with the same layout. Writes (text_system) come from one thread; reads from any thread (written ranges do not change)

- `static constexpr u32 texel_size = 8` — Size in bytes of the glyph data unit (16-bit integer × 4)
- `glyph_atlas()` — Creates an empty owner
- `u64 size() const noexcept` — Written size (bytes). Everything before this may be read
- `void copy( u64 offset, std::span<std::byte> out ) const noexcept` — Copies [offset, offset + out.size()) (only before size())
- `u64 instance_id() const noexcept` — Number distinguishing it from other glyph_atlases (ne.ui decides whether to rebuild its GPU copy)
- `static constexpr u32 full = 0xFFFFFFFFu` — Writing (used only by text_system). Returns the appended position as an index in data units (texels). full if over the limit
- `u32 append( std::span<const std::byte> data )` — Appends data and returns its position

### `ne::ui::text_align`(enum)

```cpp
enum class text_align : u8
```

Line alignment

- `start` — Left-aligned (right for right-to-left text)
- `center` — Center
- `end` — Right-aligned (left for right-to-left text)

### `ne::ui::text_span`(struct)

```cpp
struct text_span
```

Per-range style (text_options::spans). Ranges are byte positions in the original string. If they overlap, the later one is used (non-overlapping use is assumed)

- `u32 first = 0` — Range start (bytes)
- `u32 end = 0` — End of range (bytes)
- `float scale = 1.0f` — Multiplies the font size (text_options::size × scale)
- `float weight = 0.0f` — Weight (same as text_options::weight). 0 means text_options::weight
- `std::optional<bool> italic` — Italic (text_options::italic if absent)
- `std::optional<float> letter_spacing` — Width added between glyphs (pixels; text_options::letter_spacing if absent)
- `u32 style = 0` — Draw style index (styles of draw_list::add_text; 0 is the overall style). Does not affect layout
- `std::span<const font* const> fonts` — If not empty, glyphs for the range are looked up in this font list (a different family; read only during layout()). Line height and baseline stay those of the fonts passed to layout()
- `glm::vec2 object = glm::vec2( 0.0f )` — If not 0, the range's text is not drawn and space of this size (pixels) is reserved (inline images, ...; text_layout::objects()). Vertically centered on the glyphs; breaks are allowed on both sides

### `ne::ui::text_options`(struct)

```cpp
struct text_options
```

Layout settings (width, wrapping, alignment, per-range styles)

- `float size = 16.0f` — Text size (pixels; the size of 1 em)
- `float line_height = 1.3f` — Line height (a factor multiplied with size)
- `float max_width = 0.0f` — Wrap width (pixels). 0 means no wrapping (only newlines break lines)
- `text_align align = text_align::start` — Alignment within max_width
- `bool wrap = true` — If false, max_width is used only for alignment (and ellipsis), not wrapping
- `bool ellipsis = false` — When wrap is false, ends a line that does not fit in max_width with "…"
- `float weight = 0.0f` — Weight (wght; 100–900). 0 means the font's weight (font_weight_range::base). Variable fonts are clamped to the axis range; fonts without the axis use synthetic bold only when bolder. Glyph data is built per weight (rounded to an integer), so avoid animating it in small steps
- `bool italic = false` — Italic. Uses the font's italic axis (ital, slnt) if present; otherwise slants the outlines by 14 degrees (advances do not change)
- `float letter_spacing = 0.0f` — Width added between glyph clusters (pixels; negative tightens). Not added at line ends. If not 0, ligatures (fi etc.) are not used
- `u32 max_lines = 0` — If not 0, lays out up to this many lines and ends the last one with "…" if there is more
- `bool distance_field = false` — Builds a distance-from-outline table per glyph (for drawing outlines and glows; built only for new glyphs)
- `std::span<const text_span> spans` — Per-range styles (read only during layout())

### `ne::ui::text_glyph`(struct)

```cpp
struct text_glyph
```

One laid-out glyph

- `rect bounds` — Rectangle enclosing the glyph outline (pixels; origin at the text_layout's top-left)
- `glm::vec4 em` — Font-unit coordinates corresponding to bounds' top-left and bottom-right (x0, y_top, x1, y_bottom; y is up)
- `u32 data = 0` — Position of the outline data (texel index in glyph_atlas)
- `u32 cluster = 0` — Position within the original string (bytes)
- `u32 font = 0` — Index of the font used: index in the list passed to layout(). Range fonts (text_span::fonts) follow after it
- `u32 style = 0` — Draw style index (text_span::style)
- `rect field_bounds` — Distance-from-outline table (only with text_options::distance_field; used for outlines and glows). Table range (pixels; wider than bounds by distance_field_spread)
- `u32 field = shader::invalid_index` — Table position (texel index in glyph_atlas; 1 byte per point, row order)
- `u32 field_size = 0` — Size of the distance field (width | height << 16; number of points)

### `ne::ui::text_line`(struct)

```cpp
struct text_line
```

One laid-out line

- `u32 first_glyph = 0` — Index of the first glyph
- `u32 glyph_count = 0` — Number of glyphs
- `float baseline = 0.0f` — Baseline y (pixels)
- `float top = 0.0f` — Top y of the line (pixels; used for the caret and selection ranges)
- `float height = 0.0f` — Line height
- `float width = 0.0f` — Width of the line (excluding trailing spaces; pixels)
- `u32 first_byte = 0` — Range in the original string (a wrapped line's end_byte is the next line's first_byte; '\n' not included)
- `u32 end_byte = 0` — End of line (bytes)
- `u32 first_stop = 0` — Caret positions (text_layout::stops())
- `u32 stop_count = 0` — Number of caret positions

### `ne::ui::text_object`(struct)

```cpp
struct text_object
```

An object in the text (text_span::object). Only space is reserved; the caller draws it

- `rect bounds` — Rectangle of the embedded object (pixels; the top left of text_layout is the origin)
- `u32 span = 0` — Index of the range (index into text_options::spans)
- `u32 cluster = 0` — Position within the original string (bytes; start of the range)

### `ne::ui::text_run`(struct)

```cpp
struct text_run
```

A run of glyphs on a line with the same style index and size (used to draw underlines and strikethroughs; excludes objects)

- `float x0 = 0.0f` — Left edge (pixels; the advance position of the glyph; trailing spaces are not included)
- `float x1 = 0.0f` — Right edge
- `u32 style = 0` — Style index
- `float underline = 0.0f` — Center y of the underline (pixels; the value of the first font)
- `float underline_thickness = 0.0f` — Underline thickness
- `float strikeout = 0.0f` — Center y of the strikeout (pixels)
- `float strikeout_thickness = 0.0f` — Strikethrough thickness

### `ne::ui::text_caret_stop`(struct)

```cpp
struct text_caret_stop
```

Caret position (grapheme cluster boundary; includes line ends)

- `u32 byte = 0` — Position within the original string (bytes)
- `float x = 0.0f` — x of that position (pixels; glyph advance position)

### `ne::ui::text_layout`(class)

```cpp
class text_layout
```

Layout result. Drawn with draw_list::add_text(). It refers to glyph_atlas, so destroy it first

- `std::span<const text_glyph> glyphs() const noexcept` — Glyphs
- `std::span<const text_line> lines() const noexcept` — Line
- `std::span<const text_caret_stop> stops() const noexcept` — Caret positions
- `std::span<const text_object> objects() const noexcept` — Embedded objects (images, ...)
- `std::span<const text_run> runs() const noexcept` — Runs of glyphs with the same style
- `u32 line_of( u32 byte ) const noexcept` — Line containing a string position (wrap boundaries belong to the next line; 0 if no lines)
- `float caret_x( u32 byte, u32 line ) const noexcept` — Caret x at a string position (the nearest boundary at or before byte on that line)
- `u32 position_at( glm::vec2 point ) const noexcept` — String position of the boundary nearest a point (origin at the text_layout's top-left)
- `u32 position_in_line( u32 line, float x ) const noexcept` — Boundary nearest x within the line
- `glm::vec2 size() const noexcept` — Size (the width is the longest line, the height is line height × line count)
- `float min_content_width() const noexcept` — Longest width between break opportunities (CSS min-content; wrapping at this width never splits words)
- `const glyph_atlas* atlas() const noexcept` — Glyph outline data region
- `void clear() noexcept` — Clears

### `ne::ui::shaped_text`(class)

```cpp
class shaped_text final
```

Shaping result (an intermediate stage of text_system::layout(): character classification, fallback, HarfBuzz glyph runs; before wrapping). When passed to layout(), shaping is reused if the string, fonts, size, weight and range styles are unchanged, and only wrapping and glyph placement are redone (when only the width changed). It remembers and compares the conditions itself, so stale results are never used whatever is passed. Each ui::document text element holds one

- `shaped_text()` — Creates an empty owner
- `void clear() noexcept` — Reshapes in the next layout() (when the same font's contents were replaced, ...)

### `ne::ui::text_statistics`(struct)

```cpp
struct text_statistics
```

Text statistics

- `u32 cached_glyphs = 0` — Number of glyphs with outline data built
- `u64 atlas_bytes = 0` — Size of the glyph_atlas (bytes)
- `u32 distance_fields = 0` — Number of glyphs with distance tables built
- `u64 distance_field_bytes = 0` — Bytes of distance tables
- `u64 shapings = 0` — Number of shaping runs (layout() calls that reused shaped_text are not counted)

### `ne::ui::text_system`(class)

```cpp
class text_system final : non_copyable
```

Lays out text (shaping, fallback, wrapping)

- `text_system()` — Creates an empty owner
- `void layout( text_layout& out, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — Lays out a string into out (out's storage is reused). fonts are searched from the front (fallback). Characters without glyphs are drawn with the first font's "missing glyph". '\n' breaks lines
- `text_layout layout( std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — Lays out a string
- `void layout( text_layout& out, shaped_text& shaping, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )` — Reuses shaping (shaped_text) if the shaping conditions match. The result is the same as the layout() above
- `void layout( text_layout& out, std::string_view utf8, std::span<const font_asset> fonts, const text_options& options )` — Uses only loaded assets (fonts still loading are skipped)
- `const glyph_atlas& atlas() const noexcept` — Glyph outline data region
- `text_statistics statistics() const noexcept` — Statistics

### `ne::ui::text_style`(struct)

```cpp
struct text_style
```

Text style (draw_list::add_text)

- `color fill = color::white()` — Color
- `color shadow = color::transparent()` — Shadow color (drawn offset beneath; not drawn if transparent)
- `glm::vec2 shadow_offset = glm::vec2( 0.0f, 1.0f )` — Shadow offset
- `color outline = color::transparent()` — Outline and glow (drawn only when laid out with text_options::distance_field; width and radius in pixels; combined up to 0.25 × the font size; outline under the glyph body, glow outside it)
- `float outline_width = 0.0f` — Outline width
- `color glow = color::transparent()` — Glow color
- `float glow_radius = 0.0f` — Glow radius
- `bool underline = false` — Underline and strikethrough (in the glyph fill color, or decoration's color if not transparent)
- `bool strikeout = false` — Strikethrough
- `color decoration = color::transparent()` — Decoration line color (text color if transparent)
- `bool has_effects() const noexcept` — Has shadow, outline or glow

### Functions, constants, type aliases and macros

- `inline constexpr u32 distance_field_resolution = 48` — How distance-from-outline tables are built (outlines, glows). Points per em and the outward distance kept (in points). Outline width + glow radius may be up to font size × distance_field_spread / distance_field_resolution (0.25em)
- `inline constexpr u32 distance_field_spread = shader::ui_distance_field_spread` — Spread of the distance table (pixels)
- `std::vector<u8> build_distance_field( std::span<const glm::vec4> segments, glm::vec2 origin, float step, u32 width, u32 height )` — Builds a signed distance table from an outline (segments; font units, y up) (negative inside; for tests and tools; used by text_system). origin is the table's top-left, step is the size of one point. 1 byte per point: 128 is the outline, 0 / 255 are distance_field_spread points inside / outside

<a id="ne-ui-text_field-h"></a>

## `ne/ui/text_field.h`

ui::text_field: text input field (a widget built on ui::document elements).

- Creates a frame element (focusable; I-beam cursor on hover) and, inside it, a text element and a placeholder element shown faintly when empty. Overflow scrolls within the frame (horizontally for single-line, vertically for multi-line; scrolled to keep the caret visible).
- The caret, selection and composition underline are drawn over the tree after document::paint() (document_component; the selection overlays the text translucently). Scrolling to keep the caret visible also happens after document::update() lays out.
- Input: characters (including strings committed by the IME), ← → ↑ ↓ Home End (Shift selects, Ctrl by word or whole), Backspace / Delete (Ctrl by word), Enter (newline for multi-line, submitted() for single-line), Ctrl+A / C / X / V / Z / Y (Ctrl+Shift+Z also redoes). Pointer: press to place the caret, drag to select, Shift+press to extend the selection, double-click to select a word.
- IME: the composition string is shown provisionally with an underline at the caret and inserted into the text when committed. For the candidate window position, pass caret_rect() to window::set_text_input().
- Appearance: the frame is .ne-text-field (plus .empty while empty), the text is .ne-text-field-text and the placeholder is .ne-text-field-placeholder. Text color and size are inherited from the frame or an ancestor. The caret uses caret-color (the text color if none) and the selection uses selection-color. Colors written in text_field_options (*_color, caret, ...) win over styles.

```css
.form { color: #202020; selection-color: #4c8dff66; }
.form .ne-text-field-placeholder { color: #00000060; }
```

Order within a frame: interaction::process() → process() → document::update() → document::paint(). Keep document and interaction alive longer than the text_field (it registers itself with the document on creation and detaches on destruction; input is read from interaction). All positions are UTF-8 bytes (at character boundaries).

### `ne::ui::clipboard`(class)

```cpp
class clipboard
```

Clipboard (tests pass a fake; games use the OS one: app::system_clipboard)

- `virtual std::string text() = 0` — Clipboard text
- `virtual void set_text( std::string_view utf8 ) = 0` — Writes text to the clipboard

### `ne::ui::text_field_options`(struct)

```cpp
struct text_field_options
```

Settings of a text input field

- `bool multiline = false` — Multi-line
- `u32 max_length = 0` — Maximum number of characters (0 is unlimited)
- `std::string placeholder` — Faint text shown when empty
- `text_content text` — Size, line height and so on (wrap is used only for multiline). Fields left at their defaults are inherited from ancestors. Write the color in text_color (text.style.fill is used only when neither the style nor an ancestor has a color)
- `std::optional<color> text_color` — Text color (color from the style if none)
- `std::optional<color> placeholder_color` — Placeholder color (the .ne-text-field-placeholder style if none)
- `std::optional<color> caret` — Caret color (caret-color from the style if none, then the text color)
- `std::optional<color> selection` — Selection color (selection-color from the style if none, then a translucent purple)
- `std::optional<color> composition` — Underline color of the composition string (a slightly fainter text color if none)
- `float caret_width = 1.5f` — Width of the caret (logical pixels)
- `float blink_interval = 0.53f` — Blink interval of the caret (seconds; 0 means no blinking)
- `clipboard* board = nullptr` — Copy and paste (disabled if nullptr; must outlive the text_field)

### `ne::ui::text_field`(class)

```cpp
class text_field final : public document_component, non_copyable
```

Text input field (a widget built on top of a document element)

- `text_field( document& doc, interaction& input, node parent, const text_field_options& options = {}, const layout_style& box_style = {}, const visual_style& look = {} )` — box / look are the frame element's styles (size, padding, background, ...). focusable etc. are added by text_field
- `node box() const noexcept` — Whole element
- `node text_node() const noexcept` — Text element
- `const std::string& text() const noexcept` — Entered text
- `bool enabled() const noexcept` — Not disabled
- `void set_enabled( bool on )` — Changes whether it is enabled (nothing can be typed while disabled; text being composed is committed)
- `void set_text( std::string_view content )` — Replaces the text (the caret moves to the end; the undo history is cleared)
- `void set_placeholder( std::string_view placeholder )` — Replaces the faint text shown when empty (when the UI language changes)
- `u32 caret() const noexcept` — Caret position (bytes)
- `u32 anchor() const noexcept` — The end of the selection opposite the caret (bytes)
- `bool has_selection() const noexcept` — Has a selection
- `std::string_view selected_text() const noexcept` — Selected text
- `void select( u32 anchor_index, u32 caret_index )` — Sets the selection
- `void select_all()` — Selects all
- `bool focused() const noexcept` — Has focus
- `bool composing() const noexcept` — IME composition in progress
- `bool committed_composition() const noexcept override` — This frame, focus left mid-composition, so the composition string was committed into the text. The IME still holds the composition, so the caller removes it with window::cancel_composition() (otherwise the same string goes into the next focused field; also reported to the document as a document_component)
- `bool changed() const noexcept` — The text changed this frame
- `bool submitted() const noexcept` — Enter was pressed this frame (single-line)
- `void process()` — Processes input (after interaction::process(), before document::update(); input and elapsed time are read from interaction)
- `rect caret_rect() const noexcept` — Caret rectangle (physical pixels; after document::update()). Used for the IME candidate window position
- `std::optional<rect> text_input_area() const noexcept override` — document_component: the caret rectangle while focused (IME candidate window position)

<a id="ne-ui-title_bar-h"></a>

## `ne/ui/title_bar.h`

ui::title_bar: UI for a custom-drawn title bar (platform::window_desc::custom_title_bar).

```cpp
bar.begin_frame( input, dt );
switch( bar.action() ) { case title_bar_action::minimize: window.minimize(); break; ... }
bar.end_frame( viewport, scale, { .maximized = window.maximized(), .active = window.active() } );
window.set_title_bar_layout( bar.layout() );
bar.paint( draw_list );   // draw after other UI (frontmost)
```

- The bar runs along the top of the screen with the title, a place where the app can put widgets (content(); tabs, menus), and minimize, maximize (restore while maximized) and close buttons in a row. Each direct child of content() goes into layout() as "a place that acts as UI". The remaining empty space becomes the Windows title bar (drag, double-click to maximize, right-click menu).
- Internally it has its own ui::document and ui::interaction (a tree separate from the game UI). Appearance comes from the built-in style sheet (style() can add rules). Classes: title-bar (.inactive / .maximized), title-bar-text, title-bar-content, title-bar-button, title-bar-minimize, title-bar-maximize, title-bar-close. Button marks are drawn in the bar's text color (color).
- Does not hold a platform::window directly (the app connects them, so it can be tested on Linux).

Threads: used on the game thread.

### `ne::ui::title_bar_options`(struct)

```cpp
struct title_bar_options
```

Title bar settings

- `float height = 32.0f` — Bar height (logical pixels)
- `std::string_view title` — Title
- `interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false }` — Input settings

### `ne::ui::title_bar_action`(enum)

```cpp
enum class title_bar_action : u8
```

Button pressed this frame

- `none` — None
- `minimize` — Minimize
- `toggle_maximize` — Toggle between maximize and restore
- `close` — Closes

### `ne::ui::title_bar_state`(struct)

```cpp
struct title_bar_state
```

Window state (maximized, active)

- `bool maximized = false` — Maximized (the maximize button shows the "restore" mark)
- `bool active = true` — The window is active (false applies .inactive and dims it)

### `ne::ui::title_bar`(class)

```cpp
class title_bar final : non_copyable
```

UI of a custom-drawn title bar

- `explicit title_bar( text_system& text, const title_bar_options& options = {} )` — Creates it with a text_system and settings
- `void set_fonts( const font_library& fonts )` — Sets the font family (font_library) used for the title text
- `style_sheet& style() noexcept` — Application-layer style sheet (stacked after the built-in appearance; wins at equal specificity). Call style_changed() after adding rules
- `void style_changed() noexcept` — Notifies that styles changed
- `void set_title( std::string_view title )` — Changes the title
- `document& doc() noexcept` — Where the app places widgets (from right of the title to left of the buttons). Rectangles of direct children become "places that act as UI"
- `const ui::interaction& input() const noexcept` — Input
- `ui::interaction& input() noexcept` — Passed to widgets placed in content() (ui::menu_bar, ...)
- `node content() const noexcept` — Element for contents added next to the title
- `node bar() const noexcept` — Bar element
- `void begin_frame( const platform::input_state& pointer, float delta_time )` — Starts a frame (reads input)
- `title_bar_action action() const noexcept` — The button pressed this frame (read after begin_frame())
- `void end_frame( glm::vec2 viewport, float scale, const title_bar_state& state )` — Lays out
- `void paint( draw_list& list ) const` — Draws
- `const platform::title_bar_layout& layout() const noexcept` — Hit-test layout (after end_frame(); pass to window::set_title_bar_layout())
- `float height() const noexcept` — Bar height (physical pixels; after end_frame()). Place other UI below it
- `bool wants_pointer() const noexcept` — Using the pointer
- `bool capturing() const noexcept` — Holding the pointer (dragging, ...)
- `platform::cursor_shape cursor() const noexcept` — Cursor shape suited to the hovered place
- `bool animating() const noexcept` — Animating

<a id="ne-ui-confirm_dialog-h"></a>

## `ne/ui/confirm_dialog.h`

Confirmation dialog: shows a title, a message and buttons in the middle of the screen and blocks the rest of the UI until one is pressed (modal).

```cpp
ui::confirm_dialog confirm( doc, input );   // with app::ui_screen: screen->doc(), screen->input()
confirm.open( { .title = "Restore default settings?", .message = "Your changes will be lost.", .buttons = { "Restore", "Cancel" }, .accept = 0, .cancel = 1 } );
confirm.process();                          // every frame, after interaction::process() and before document::update()
if( confirm.chosen() == 0u ) { … }          // index of the pressed button (only in that frame; pressing closes it)
```

- Opening selects the accept button (change it with focus; for operations that cannot be undone, selecting the cancel side is safer). Move with ← →, Tab and the d-pad; press with Enter, Space or A. Esc and B count as pressing the cancel button
- While open, a dark sheet covers what is behind and catches the pointer, and focus moves only inside the window (interaction::set_focus_scope()). Closing returns to the element selected before opening
- Stacking: in front of all other children of the root except tooltips (z-index). Another confirm_dialog can be opened on top of an open one
- Appearance comes from the built-in style sheet (.ne-dialog-back.open > .ne-dialog > .ne-dialog-title, .ne-dialog-message, .ne-dialog-error.shown, .ne-dialog-buttons > .ne-dialog-button (accept is .primary) > .ne-dialog-button-label). Application style sheets can override it
- document and interaction must outlive this

### `ne::ui::confirm_dialog_desc`(struct)

```cpp
struct confirm_dialog_desc
```

Contents of the window

- `std::string title` — Title (not shown if empty)
- `std::string message` — Message (may contain newlines; not shown if empty)
- `std::vector<std::string> buttons` — Buttons (left to right in the written order)
- `u32 accept = 0` — Highlighted button
- `u32 cancel = 0` — Button pressed by Esc and B
- `std::optional<u32> focus` — Button selected when opening (accept if absent)

### `ne::ui::confirm_dialog`(class)

```cpp
class confirm_dialog final : non_copyable
```

One confirmation dialog

- `confirm_dialog( document& doc, interaction& input )` — Creates it with a document and input (closed)
- `void open( const confirm_dialog_desc& desc )` — Opens it (replaces the contents if already open)
- `void close()` — Closes without choosing
- `bool is_open() const noexcept` — Open
- `void set_error( std::string_view message )` — Shows red text under the message (empty hides it), e.g. to reopen with the reason something failed
- `void process()` — Reads input (every frame)
- `std::optional<u32> chosen() const noexcept` — Index of the pressed button (only in that frame)
- `node box() const noexcept` — The sheet covering what is behind (the window is its child)
- `node button( u32 index ) const noexcept` — Element of a button

<a id="ne-ui-tooltip-h"></a>

## `ne/ui/tooltip.h`

Tooltips: shows an element's description near it after the pointer rests on it for a moment.

```cpp
doc.set_tooltip( button, "Create new terrain" );   // in .nui: <box id="new" tooltip="@hud.new_terrain_hint"/>
ui::tooltip tip( doc, input );                      // one per document (app::ui_screen has its own)
tip.process();                                      // every frame, after interaction::process() and before document::update()
```

- Shows the tooltip of the nearest ancestor (including itself) of the hovered element. The element selected with keyboard or gamepad also shows its own (whichever moved last). Disabled elements (:disabled) show theirs too (so you can write why it cannot be pressed)
- Moving to a neighboring element while one is shown switches without waiting. Pressing a button or confirming hides it until another element is reached
- Placement: below the pointer (below the element when selected). Shown above when it does not fit at the bottom, and kept inside the screen horizontally
- Stacking: in front of all other children of the root (z-index)
- Appearance comes from the built-in style sheet (.ne-tooltip > .ne-tooltip-text; wraps at max-width). Application style sheets can override it
- document and interaction must outlive this

### `ne::ui::tooltip_options`(struct)

```cpp
struct tooltip_options
```

Settings of tooltips

- `float delay = 0.5f` — From hovering to showing (seconds)
- `float linger = 0.2f` — Reaching the next element within this time after hiding shows it without waiting (seconds; for crossing gaps between buttons)

### `ne::ui::tooltip`(class)

```cpp
class tooltip final : public document_component, non_copyable
```

Shows the tooltips of a document's elements

- `tooltip( document& doc, interaction& input, const tooltip_options& options = {} )` — Creates it with a document and input
- `void process()` — Decides what to show or hide (every frame)
- `bool shown() const noexcept` — Shown
- `node box() const noexcept` — Element of the shown tooltip (empty if not shown)
- `node target() const noexcept` — Element being described (or waited on)
- `bool after_layout() override` — Places it from its laid-out size (called by the document)

<a id="ne-ui-ui_root-h"></a>

## `ne/ui/ui_root.h`

ui::ui_root: coordinator for one window's screen UI. Decides in one place which UI receives pointer and keyboard, the frontmost layer for popups (right-click menus, menu bar menus), cursor shape, and IME position.

```cpp
ui::ui_root root( text );
const ui::ui_layer game = root.add_layer( inventory_doc, inventory_ui, { .order = 0, .default_focus = true } );
const ui::ui_layer debug = root.add_layer( gui.doc(), gui.input(), { .order = 10 } );
// every frame
root.begin_frame( raw_input, gamepads, dt );           // decides routing; closes popups on clicks outside
inventory_ui.process( root.input( game ), root.gamepads( game ), dt );
...
if( root.keyboard_free() ) { game control keys }
root.end_frame( viewport, scale );                     // lays out the popup layer
... after each UI's paint(), root.paint( list );       // popups are frontmost
```

Routing rules:

- Pointer: if a UI is held (interaction::capturing()), that UI until release. If a popup is open, the popup layer (UI behind does not get hover, and the wheel does nothing). Otherwise the frontmost UI with an element under the cursor (hit-tested on the previous layout; a document's root counts as "nothing"; custom tests via ui_layer_options::hit). If none, no UI receives it.
- Clicking outside a popup closes it, and the click reaches the UI below normally (with ui_popup::popup_blocks_outside() it only closes).
- Keyboard and gamepad: the popup layer if a popup is open; the UI that called capture_keyboard() if any; otherwise the last clicked UI (clicking empty space gives the default_focus UI). Other UIs receive no keys. Clicking another UI releases capture_keyboard().
- UIs without keyboard/gamepad input do not receive key state (keys_down) either.

Threads: used on the game thread.

### `ne::ui::ui_layer_options`(struct)

```cpp
struct ui_layer_options
```

Layer settings (stacking order, default focus, custom hit testing)

- `int order = 0` — Stacking order (larger is in front; if equal, the one registered later is in front)
- `std::function<bool( glm::vec2 )> hit` — Custom hit test (physical pixels; previous layout). If absent, the document's hit test (non-root elements or scrollbars)
- `bool takes_focus = true` — Becomes keyboard owner when clicked (false: like the title bar, clicking does not steal focus)
- `bool default_focus = false` — Keyboard owner when nothing has been clicked yet or empty space was clicked

### `ne::ui::popup_axis`(struct)

```cpp
struct popup_axis
```

Places a popup along one axis (physical pixels): at wanted; if it does not fit within margin of [view_min, view_max] but the opposite flipped position does, there (flipped = true). If it still overflows, shifts it inward (used by context_menu and editor popups)

- `float position = 0.0f` — Placed position
- `bool flipped = false` — Placed on the opposite side

### `ne::ui::ui_popup`(class)

```cpp
class ui_popup
```

Implemented by widgets shown in the popup layer (context_menu, ...). Register with ui_root::add_popup() (to reposition from the layout result, register as a document_component with the popup layer's document)

- `virtual bool popup_open() const noexcept = 0` — A popup is open
- `virtual void popup_dismiss() = 0` — Closes because the user clicked outside
- `virtual bool popup_blocks_outside() const noexcept` — Does not deliver a click outside to the layers below
- `virtual bool popup_animating() const noexcept` — Animating

### `ne::ui::ui_root`(class)

```cpp
class ui_root final : non_copyable
```

Manages the on-screen UI of one window (input routing, the popup layer, the cursor, IME)

- `explicit ui_root( text_system& text )` — Creates it with a text_system
- `void set_fonts( const font_library& fonts )` — Fonts of the popup layer (font_library.h)
- `ui_layer add_layer( document& doc, interaction& interactor, ui_layer_options options = {} )` — Registers a UI (document and interaction are owned by the caller; keep them alive until removed)
- `void remove_layer( ui_layer layer )` — Removes a layer
- `document& document_of( ui_layer layer ) noexcept` — The layer's document
- `interaction& interaction_of( ui_layer layer ) noexcept` — The layer's input
- `void begin_frame( const platform::input_state& raw, std::span<const platform::gamepad_state> pads, float dt )` — Starts a frame (routes input to the layers)
- `const platform::input_state& input( ui_layer layer ) const noexcept` — Input passed to that UI (with pointer/keyboard stripped if it does not own them). Valid from begin_frame() to the next begin_frame()
- `std::span<const platform::gamepad_state> gamepads( ui_layer layer ) const noexcept` — Gamepad state passed to the layer
- `const platform::input_state& raw_input() const noexcept` — Input before routing (for looking at global keys such as Alt)
- `float delta_time() const noexcept` — Time since the previous frame (seconds)
- `void handle_key( std::size_t index ) noexcept` — Marks a key handled (index into raw_input().text_events; the same index in the keyboard owner's input()). Widgets reading pre-routing input (menu bar Alt+letter, ...) ignore handled keys. Cleared by the next begin_frame()
- `bool key_handled( std::size_t index ) const noexcept` — The key was marked handled
- `void end_frame( glm::vec2 viewport, float scale )` — Lays out the popup layer
- `void paint( draw_list& list ) const` — Draws the popup layer (frontmost)
- `ui_layer pointer_owner() const noexcept` — The layer that got the pointer (the routing result)
- `ui_layer keyboard_owner() const noexcept` — The layer that has the keyboard
- `bool has_keyboard( ui_layer layer ) const noexcept` — The layer has the keyboard
- `bool pointer_free() const noexcept` — No UI is using the pointer (the game may use it)
- `bool keyboard_free() const noexcept` — No UI is using keys (the game may use control keys): no popup is open, no UI has captured the keyboard, and the keyboard owner UI has no focus in a text input field
- `platform::cursor_shape cursor() const noexcept` — Cursor shape of the UI that got the pointer
- `bool animating() const noexcept` — Animating
- `void capture_keyboard( ui_layer layer ) noexcept` — Captures the keyboard (menu bar selected via keys, ...). Released when another UI is clicked
- `void release_keyboard( ui_layer layer ) noexcept` — Releases the layer's keyboard
- `bool keyboard_captured( ui_layer layer ) const noexcept` — The layer has captured the keyboard
- `void report_text_input( ui_layer layer, const rect& caret )` — IME: the UI with focus in a text input field reports this frame's caret rectangle (physical pixels). text_input() is the keyboard owner's (empty if none; pass to window::set_text_input())
- `std::optional<rect> text_input() const noexcept` — Text input area (IME position; nullopt if none)
- `void add_style_sheet( const style_sheet& sheet )` — --- Popup layer (frontmost document; root not hit-tested) --- Also stacks an application style sheet on the popup layer (to match menus to the app theme; after widget defaults)
- `void remove_style_sheet( const style_sheet& sheet )` — Removes a style sheet from the popup layer
- `document& popup_document() noexcept` — The popup layer's document
- `interaction& popup_interaction() noexcept` — The popup layer's input
- `ui_layer popup_layer() const noexcept` — Index of the popup layer
- `void add_popup( ui_popup& popup )` — Registers a popup
- `void remove_popup( ui_popup& popup ) noexcept` — Removes a popup
- `bool popup_open() const noexcept` — Some popup is open
- `void close_popups()` — Closes all open popups (same as clicking outside)

### Functions, constants, type aliases and macros

- `using ui_layer = u32` — Index of a UI layer
- `inline constexpr ui_layer no_layer = ~0u` — Value meaning there is no layer
- `popup_axis fit_popup_axis( float wanted, float flipped, float length, float view_min, float view_max, float margin ) noexcept` — Places a popup along one axis so it fits on screen

<a id="ne-ui-virtual_grid-h"></a>

## `ne/ui/virtual_grid.h`

ui::virtual_grid: virtualization of long lists. Lays out same-sized cells inside a scrolling element (overflow::scroll) and creates elements only for cells in visible rows (plus a few rows before and after). Cells scrolled out of range are not destroyed but reused for newly visible indices.

```cpp
ui::virtual_grid grid( doc, scroll, { .item_size = { 70, 88 }, .gap = { 8, 8 }, .padding = edges::all( 8 ) },
                       []( document& d, node slot ) { /* build the cell's contents (on first creation) */ },
                       [ & ]( document& d, node slot, u32 index ) { /* make the contents item index */ } );
grid.set_count( items.size() );
// every frame: interaction::process() → grid.update( ui.focus() ) → document::update()
```

- The column count is decided from the container width (result of the previous document::update()). With one column it is an ordinary list.
- The total height becomes the height of the content element (content()), so scroll range and scrollbar behave as for ordinary elements.
- Cells are children of content(), placed at row/column positions with position::absolute (size fixed at item_size).
- bind is called only when a cell's index changes and when requested by refresh() / refresh_all(). The app owns item data. Call refresh_all() when data changes from sorting or filtering.
- The focused cell (the element passed to update() or its ancestor) is not reused even when out of range (so an item selected with keyboard or gamepad does not turn into another item).
- The visible range is decided from the previous layout and scroll amount (one frame behind, like other hit tests).

- Element reuse is ui::virtual_slots (same as virtual_list). This handles only column count and cell positions.

Out of scope: lists with items of varying sizes.

### `ne::ui::virtual_grid_options`(struct)

```cpp
struct virtual_grid_options
```

virtual_grid settings (cell size, gaps)

- `glm::vec2 item_size = glm::vec2( 64.0f )` — Cell size (logical pixels)
- `glm::vec2 gap = glm::vec2( 0.0f )` — Spacing between cells (x: between columns, y: between rows; logical pixels)
- `edges padding` — Inner padding of the content element
- `u32 overscan_rows = 2` — Extra rows created before and after the visible rows
- `std::string_view item_classes` — Classes given to cell elements
- `bool focusable_items = true` — Makes cells focusable elements

### `ne::ui::virtual_grid_statistics`(struct)

```cpp
struct virtual_grid_statistics
```

virtual_grid statistics

- `u32 slots = 0` — Number of cell elements created (including unused)
- `u32 visible = 0` — Number of cells assigned to items
- `u32 binds = 0` — bind calls in the last update()
- `u32 first = 0` — Start of the range of assigned items (index)
- `u32 end = 0` — End of items being built

### `ne::ui::virtual_grid`(class)

```cpp
class virtual_grid final : non_copyable
```

Virtualization of long lists of same-sized cells (elements only for what is visible)

- `using create_function = virtual_slots::create_function` — Function that creates a cell element (arguments: document and cell)
- `using bind_function = virtual_slots::bind_function` — Function that fills a cell element (arguments: document, cell, item index)
- `virtual_grid( document& doc, node scroll, const virtual_grid_options& options, create_function create, bind_function bind )` — scroll: element that scrolls the contents (overflow::scroll). The content element is created as its last child
- `void set_count( u32 item_count )` — Changes the item count
- `u32 count() const noexcept` — Number of properties
- `void refresh( u32 index )` — If a cell for that index exists, rebinds it in the next update()
- `void refresh_all()` — Rebinds all assigned cells (after sorting or filtering)
- `void update( node focus = {} )` — Decides the visible range, assigns cells and repositions them (before document::update()). focus is the focused element
- `u32 index_of( node n ) const noexcept` — Item index of an element (a cell or an element inside one). no_item if not a cell
- `node node_of( u32 index ) const noexcept` — Cell of the item at the index (empty if not assigned)
- `void scroll_to( u32 index )` — Scrolls so the item at the index is visible (if the row overflows top or bottom, aligns to that edge)
- `u32 columns() const noexcept` — Number of columns
- `node content() const noexcept` — Content element
- `const virtual_grid_statistics& statistics() const noexcept` — Statistics

<a id="ne-ui-virtual_list-h"></a>

## `ne/ui/virtual_list.h`

ui::virtual_list: virtualization of long lists with varying item heights (chat, logs). Laid out in one column inside a scrolling element (overflow::scroll), creating elements only for items in the visible range (plus overscan above and below). Elements leaving the range are reused for newly visible items.

```cpp
ui::virtual_list list( doc, scroll, { .estimated_height = 40, .gap = 6, .stick_to_bottom = true },
                       create, bind, &ui );
list.append( 1 );
// every frame: interaction::process() → list.update( ui.focus() ) → document::update()
//   (measures heights after document::update() lays out; if repositioned, lays out again within the same update(); document_component)
```

- Heights: items not yet laid out use estimated_height; laid-out items use measured heights (read in after_layout()). Sums of heights and "which index is at pixel y" use a Fenwick tree (double) (both O(log n)).
- Measuring: after document::update() lays out, reads visible item heights and repositions later items only by the change. If repositioned, update() is redone with the last focus, and the document re-lays out within the same update() (only repositioned items). Items differing from their estimate are never drawn overlapping or with gaps. Keep the document alive longer than the virtual_list.
- Keeping the view: when the height above the topmost visible item changes (an estimate replaced by a measurement, remove_front, ...), the scroll amount shifts by that much. The shift happens in the next update() (after content height is laid out and the scroll range is updated). With an interaction, it shifts via interaction::shift_scroll() (smooth wheel scrolling is not interrupted).
- stick_to_bottom: while viewing the bottom, if items are added or heights change, scrolls to the bottom.
- When the width changes (wrapping changes), measured heights are treated as estimates and visible items are re-measured.
- bind happens only when an item's index changes and when requested by refresh() / refresh_all(). If contents change height, the next after_layout() re-measures.
- The focused item (the element passed to update() or its ancestor) is not reused even when out of range.
- Element reuse is ui::virtual_slots (same as virtual_grid). This handles height sums, measuring, and keeping the view.

### `ne::ui::virtual_list_options`(struct)

```cpp
struct virtual_list_options
```

virtual_list settings (estimated height, factory functions, ...)

- `float estimated_height = 32.0f` — Estimated item height before layout (logical pixels)
- `float gap = 0.0f` — Spacing between items (logical pixels)
- `edges padding` — Inner padding of the content element
- `float overscan = 160.0f` — Extra length created above and below the visible range (logical pixels)
- `std::string_view item_classes` — Classes given to item elements
- `bool focusable_items = false` — Items are focusable
- `bool stick_to_bottom = false` — Scrolls to the bottom when items are added while the bottom is in view

### `ne::ui::virtual_list_statistics`(struct)

```cpp
struct virtual_list_statistics
```

virtual_list statistics

- `u32 slots = 0` — Number of item elements created (including unused)
- `u32 visible = 0` — Number of elements assigned to items
- `u32 binds = 0` — bind calls this frame (since update())
- `u32 measured = 0` — Items whose height changed this frame (since update())
- `u32 first = 0` — Start of the range of assigned items (index)
- `u32 end = 0` — End of items being built
- `double height = 0.0` — Content height (logical pixels)

### `ne::ui::virtual_list`(class)

```cpp
class virtual_list final : public document_component, non_copyable
```

Virtualization of long lists with varying item heights (elements only for what is visible)

- `using create_function = virtual_slots::create_function` — Function that creates item elements
- `using bind_function = virtual_slots::bind_function` — Function that fills item elements
- `virtual_list( document& doc, node scroll, const virtual_list_options& options, create_function create, bind_function bind, interaction* input = nullptr )` — scroll: element that scrolls the contents (overflow::scroll). The content element is created as its last child. ui is used to shift scrolling (optional)
- `void set_count( u32 item_count )` — Matches the count (adds at the end when growing, drops from the end when shrinking)
- `void append( u32 item_count = 1 )` — Appends items
- `void remove_front( u32 item_count )` — Drops count items from the front (indices shift forward by count; logs with a limit; the view is kept)
- `u32 count() const noexcept` — Number of properties
- `void refresh( u32 index )` — If an element for that index exists, rebinds it in the next update() (height re-measured in after_layout())
- `void refresh_all()` — Refills all items
- `void update( node focus = {} )` — Decides the visible range, assigns elements and repositions them (before document::update()). focus is the focused element (remembered and also used when re-laying out)
- `u32 index_of( node n ) const noexcept` — Index of an element (an item or an element inside one). no_item if none
- `node node_of( u32 index ) const noexcept` — Item element (invalid if not created)

#### `scroll_align`(enum)

```cpp
enum class scroll_align : u8
```

Where scrolling places an item (top, center, bottom, nearest)

- `nearest` — If it overflows, aligns to the nearer edge
- `start` — Aligns to the top
- `end` — Aligns to the bottom

- `void scroll_to( u32 index, scroll_align where = scroll_align::nearest )` — Scrolls so the item at the index is visible (items with estimated heights may shift after measurement)
- `void scroll_to_bottom()` — Scrolls to the bottom
- `bool at_bottom() const noexcept` — Viewing the bottom (per the previous layout)
- `double offset_of( u32 index ) const noexcept` — Item top (from the inner top of the content element; logical pixels)
- `double height_of( u32 index ) const noexcept` — Height of an item (estimated or measured; logical pixels)
- `node content() const noexcept` — Content element
- `const virtual_list_statistics& statistics() const noexcept` — Statistics

<a id="ne-ui-virtual_slots-h"></a>

## `ne/ui/virtual_slots.h`

ui::virtual_slots: element table of a virtualized list (held by ui::virtual_list and ui::virtual_grid). Creates a "content element" as the last child of the scrolling element, and creates and reuses item elements as its children.

- assign( first, end, focus ): releases elements outside [first, end) (kept with display: none; the focused element stays), and assigns released or newly created elements to indices in range that lack one.
- bind( place ): places assigned elements with place( slot& ), and calls bind only for elements whose index changed or that refresh() requested.
- The owner decides the arrangement (1D rows of varying height, or 2D same-sized cells). This handles only the top of the visible range and reuse.

### `ne::ui::virtual_slots`(class)

```cpp
class virtual_slots final : non_copyable
```

Element table of a virtualized list (held by virtual_list and virtual_grid)

- `using create_function = std::function<void( document&, node item )>` — Function that creates item elements
- `using bind_function = std::function<void( document&, node item, u32 index )>` — Function that fills item elements

#### `slot`(struct)

```cpp
struct slot
```

Assignment of one element

- `node n` — Elements
- `u32 index = no_item` — Assigned item index
- `bool dirty = false` — The contents are stale (bind is called on the next bind())
- `bool reassigned = false` — Assigned to a different item (no transition)
- `glm::dvec2 position = glm::dvec2( -1.0 )` — Placed position (logical pixels; rewritten only when the owner changes it)

#### `view_span`(struct)

```cpp
struct view_span
```

Visible range (from the inner top of the content element; logical pixels; from the previous layout and scroll amount)

- `float top = 0.0f` — Top position
- `float height = 0.0f` — Height

- `virtual_slots( document& doc, node scroll, edges padding, std::string_view item_classes, bool focusable_items, create_function create, bind_function binder )` — scroll: element that scrolls the contents (overflow::scroll). The content element (full width) is created as its last child
- `~virtual_slots()` — Destroys the content element (item elements are destroyed too)
- `node content() const noexcept` — Content element
- `view_span view( float scale ) const noexcept` — Visible range
- `void set_content_height( float height )` — Height of the content element (logical pixels; padding added; rewritten only when changed)
- `void assign( u32 first, u32 end, node focus, const layout_style& item_layout )` — Assigns elements to [first, end) (the element containing focus is kept even out of range). Newly created elements get item_layout style

#### `bind_counts`(struct)

```cpp
struct bind_counts
```

Places assigned elements with place( slot& ), calling bind if dirty

- `u32 visible = 0` — Number of elements assigned to items
- `u32 binds = 0` — Number of bind calls

- `template <class Place> bind_counts bind( Place&& place )` — Assigns elements to the visible range
- `void release( slot& s )` — Releases an element (sets display: none and keeps it)
- `void release_from( u32 count )` — Releases elements with index count or more
- `void refresh( u32 index )` — If an element for that index exists, rebinds it in the next bind()
- `void refresh_all()` — Refills all elements
- `void invalidate_positions()` — Repositions all elements on the next bind() (when the layout changed)
- `u32 index_of( node n ) const noexcept` — Index of an element (an item or an element inside one). no_item if none
- `node node_of( u32 index ) const noexcept` — Item element (invalid if not assigned)
- `std::span<slot> slots() noexcept` — Element assignments
- `std::span<const slot> slots() const noexcept` — Element assignments

### Functions, constants, type aliases and macros

- `inline constexpr u32 no_item = std::numeric_limits<u32>::max()` — Index meaning no item
- `template <class Place> virtual_slots::bind_counts virtual_slots::bind( Place&& place )` — Assigns elements to the visible range (definition)

<a id="ne-ui-widgets-h"></a>

## `ne/ui/widgets.h`

Small input widgets (document UI; the editor's inspector, game settings screens).

```cpp
ui::checkbox flag( doc, input, parent, "Cast shadows" );
ui::number_field speed( doc, input, parent, { .min = 0, .max = 100, .step = 0.1, .decimals = 2, .board = &clipboard } );
ui::dropdown mode( doc, input, root, parent, { "Off", "On" } );
ui::radio_group quality( doc, input, parent, { "Low", "Medium", "High" } );
ui::tabs pages( doc, input, parent, { "Screen", "Sound" } );   // create the contents under pages.page( 0 )
ui::slider volume( doc, input, parent, { .min = 0, .max = 100, .step = 5 } );
ui::progress_bar loading( doc, parent );   // display only (no process()): loading.set_value( 0.4f );
// every frame, after interaction::process() and before document::update() (input is read from the interaction passed at creation)
flag.process();    if( flag.changed() ) …flag.checked()…
speed.process();   if( speed.changed() ) …speed.value()…
mode.process();    if( mode.changed() ) …mode.selected()…
quality.process(); if( quality.changed() ) …quality.selected()…
pages.process();   if( pages.changed() ) …pages.selected()…   // tabs shows and hides the pages
volume.process();  if( volume.changed() ) …volume.value()…
```

- Appearance comes from the built-in style sheet (widget layer). Application style sheets can override it (classes are described per widget)
- changed() is true only in frames a person changed it. Writing with set_…() does not trigger changed() (used to copy values back)
- set_enabled( false ) disables it (:disabled; drawn dimmed, cursor unchanged, no input; process() can still be called)
- Confirmation dialogs are in ne/ui/confirm_dialog.h, element descriptions in ne/ui/tooltip.h
- document and interaction must outlive this (destroying the widget destroys its elements). dropdown menus appear in ui_root's popup layer

### `ne::ui::checkbox`(class)

```cpp
class checkbox final : non_copyable
```

Checkbox (.ne-checkbox > .ne-checkbox-box > .ne-checkbox-mark, .ne-checkbox-label; .checked when checked). Toggled by clicking, or by the confirm button with focus

- `checkbox( document& doc, interaction& input, node parent, std::string_view label = {}, const layout_style& layout = {} )` — Creates it with a document, input and parent element
- `node box() const noexcept` — Whole element
- `bool checked() const noexcept` — Checked
- `void set_checked( bool on )` — Writes the check state (does not trigger changed())
- `bool enabled() const noexcept` — Not disabled
- `void set_enabled( bool on )` — Disables / re-enables
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame

### `ne::ui::radio_group`(class)

```cpp
class radio_group final : non_copyable
```

Group of radio buttons: picks exactly one of the listed choices (.ne-radio-group > .ne-radio > .ne-radio-circle > .ne-radio-dot, .ne-radio-label; the chosen one is .checked). Chosen by clicking, or by the confirm button with focus. To lay them out horizontally, write flex-direction: row on .ne-radio-group

- `radio_group( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — Creates it with a document, input and parent element
- `radio_group( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — Same (allows { "a", "b" })
- `node box() const noexcept` — Whole element
- `node item( u32 index ) const noexcept` — Element of a choice
- `u32 item_count() const noexcept` — Number of choices
- `u32 selected() const noexcept` — Chosen index
- `void set_selected( u32 index )` — Chooses (does not trigger changed()). Out of range shows none as chosen
- `bool enabled() const noexcept` — The whole is not disabled
- `void set_enabled( bool on )` — Disables / re-enables the whole
- `void set_item_enabled( u32 index, bool on )` — Disables / re-enables one choice (the chosen one stays chosen)
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame

### `ne::ui::tabs`(class)

```cpp
class tabs final : non_copyable
```

Tabs: pressing a heading shows only its page (.ne-tabs > .ne-tab-bar > .ne-tab > .ne-tab-label, and .ne-tab-page; the chosen heading and page are .selected). Create the contents under page( index ) (elements remain while hidden). Headings can also be chosen with the confirm button. Call step() to switch in order, e.g. with LB and RB on a gamepad

- `tabs( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — Creates it with a document, input and parent element
- `tabs( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} )` — Same (allows { "a", "b" })
- `node box() const noexcept` — Whole element
- `node tab( u32 index ) const noexcept` — Element of a heading
- `node page( u32 index ) const noexcept` — Element of a page (parent of its contents)
- `u32 page_count() const noexcept` — Number of pages
- `u32 selected() const noexcept` — Index of the shown page
- `void set_selected( u32 index )` — Switches the shown page (does not trigger changed(); ignored if out of range)
- `void set_label( u32 index, std::string_view label )` — Changes the text of a heading
- `bool enabled() const noexcept` — The whole widget is not disabled
- `void set_enabled( bool on )` — Whether all headings can be used (page contents stay usable)
- `bool tab_enabled( u32 index ) const noexcept` — The heading is not disabled
- `void set_tab_enabled( u32 index, bool on )` — Disables / re-enables a heading (disabled ones cannot be pressed and are skipped by step())
- `void step( int direction )` — Next page if positive, previous if negative (wraps around). Call after process(). Counts as a person's action and triggers changed()
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame

### `ne::ui::number_field_options`(struct)

```cpp
struct number_field_options
```

Settings of a number field

- `double min = -std::numeric_limits<double>::infinity()` — Minimum
- `double max = std::numeric_limits<double>::infinity()` — Maximum
- `double step = 0.01` — Amount per logical pixel dragged left/right (×10 with Shift, ×1/10 with Ctrl)
- `int decimals = 3` — Number of decimal places shown (typed values are not rounded)
- `double key_step = 0.0` — Amount per left/right press on keyboard or gamepad (0 uses the larger of step and one unit of the last digit shown; ×10 with Shift)
- `bool integer = false` — Integers only (rounded)
- `std::string label` — Short text shown on the left (X, Y, Z, ...; .ne-number-label)
- `clipboard* board = nullptr` — Copy and paste for the typing field (disabled if nullptr; must outlive the number_field)

### `ne::ui::number_field`(class)

```cpp
class number_field final : non_copyable
```

Number field (.ne-number, .ne-number-label, .ne-number-value; .editing while typing). Drag left/right to change (cursor is a left-right arrow), click to type (Enter or clicking outside confirms; Esc cancels). With focus, left/right on the arrow keys, D-pad or stick change the value, and Enter or Space starts typing (focus returns afterwards; the gamepad's confirm button does not start typing). Values are clamped to min..max. Write the text color and size on .ne-number (they also apply to the text while typing)

- `number_field( document& doc, interaction& input, node parent, const number_field_options& options = {}, const layout_style& layout = {} )` — Creates it with a document, input and parent element
- `node box() const noexcept` — Whole element
- `double value() const noexcept` — Values
- `void set_value( double number )` — Sets the value (the displayed text does not change while typing)
- `bool enabled() const noexcept` — Not disabled
- `void set_enabled( bool on )` — Changes whether it is enabled (disabling also stops typing and dragging)
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame
- `bool editing() const noexcept` — Text is being typed
- `bool dragging() const noexcept` — Changing the value by dragging
- `std::string format( double number ) const` — Turns a number into display text

### `ne::ui::dropdown`(class)

```cpp
class dropdown final : non_copyable
```

Dropdown (.ne-dropdown > .ne-dropdown-label, .ne-dropdown-arrow). Clicking shows choices in a menu (context_menu). Opened by keyboard or gamepad, it starts with the current value selected. For a game's screen UI, root is app::ui_screen::popups()

- `dropdown( document& doc, interaction& input, ui_root& root, node parent, std::vector<std::string> entries, const layout_style& layout = {} )` — Creates it with a document, input, ui_root, parent element and choices
- `node box() const noexcept` — Whole element
- `u32 selected() const noexcept` — Selected index
- `void set_selected( u32 index )` — Writes the selected index (does not trigger changed())
- `void set_items( std::vector<std::string> entries )` — Changes the choices
- `const std::vector<std::string>& items() const noexcept` — Choices
- `bool enabled() const noexcept` — Not disabled
- `void set_enabled( bool on )` — Changes whether it is enabled (disabling also closes an open menu)
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame

### `ne::ui::slider_options`(struct)

```cpp
struct slider_options
```

Settings of a slider

- `double min = 0.0` — Minimum
- `double max = 1.0` — Maximum
- `double step = 0.0` — Value step (counted from min; continuous if 0)
- `double key_step = 0.0` — Amount moved per left/right press on keyboard or gamepad (step if 0; 1/20 of the range if that is 0 too)

### `ne::ui::slider`(class)

```cpp
class slider final : non_copyable
```

Slider (.ne-slider > .ne-slider-track > .ne-slider-fill, .ne-slider-thumb; .dragging while held). Pressing sets the value at that position, and moving while held keeps changing it. With focus, the left/right keys, D-pad and stick change it. Values are clamped to min..max. Write the text color and size on .ne-number (they also apply to the text while typing)

- `slider( document& doc, interaction& input, node parent, const slider_options& options = {}, const layout_style& layout = {} )` — Creates it with a document, input and parent element
- `node box() const noexcept` — Whole element
- `double value() const noexcept` — Value
- `void set_value( double number )` — Sets the value (ignored while held; the person's value wins)
- `void set_range( double min, double max )` — Replaces the range (the value is clamped again; changed() is not set)
- `bool enabled() const noexcept` — Not disabled
- `void set_enabled( bool on )` — Changes whether it is enabled (disabling also lets go of it)
- `void process()` — Reads input (every frame)
- `bool changed() const noexcept` — A person changed it this frame
- `bool dragging() const noexcept` — Held and changing the value

### `ne::ui::progress_bar`(class)

```cpp
class progress_bar final : non_copyable
```

Progress bar (.ne-progress > .ne-progress-fill)

- `progress_bar( document& doc, node parent, const layout_style& layout = {} )` — Creates it with a document and parent element (display only, so no input)
- `node box() const noexcept` — Whole element
- `node fill() const noexcept` — The filled part (width in %)
- `float value() const noexcept` — Progress (0–1)
- `void set_value( float fraction )` — 0–1 (clamped)

### Functions, constants, type aliases and macros

- `const style_sheet& widgets_style()` — Built-in appearance of widgets (loaded once on first use)

<a id="ne-ui-world_panel-h"></a>

## `ne/ui/world_panel.h`

UI panels placed in 3D space (ECS components), and computations to place them and hit them with rays.

- A panel places one ui::document as a plane at the entity's scene::transform position (the world position if it has a parent). It is drawn by ne.ui (world_ui_panel; the same shapes as screen UI, moved onto the panel's plane; not rendered to a texture).
- Panel coordinates are the document's physical pixels (logical pixels × scale; origin top-left, right and down positive).
- Placement: facing  fixed: transform's orientation (panel front is +Z, right is +X, up is +Y) / billboard: camera orientation (parallel to the screen). sizing  world: 1 logical pixel is pixel_size meters / screen: the same size as 1 logical pixel on screen (name tags, ...;

```cpp
          the size does not change with distance)
The panel's pivot (a fraction; the center by default) is placed at transform's position. transform's scale is not used.
```

- The app owns document and interaction (the component only points to them). ui::world_ui (ne/ui/world_ui.h) passes ray input every frame, lays out and draws into draw_lists.

### `ne::ui::panel_facing`(enum)

```cpp
enum class panel_facing : u8
```

Panel orientation (fixed or facing the camera)

- `fixed` — Keeps the orientation of transform
- `billboard` — Faces the camera (parallel to the screen; up is the camera's up)

### `ne::ui::panel_sizing`(enum)

```cpp
enum class panel_sizing : u8
```

How panel size is decided (world size or screen size)

- `world` — World size (1 logical pixel = pixel_size meters)
- `screen` — Screen size (the same as 1 logical pixel on screen, regardless of distance)

### `ne::ui::ray`(struct)

```cpp
struct ray
```

Ray (direction has length 1)

- `glm::vec3 origin = glm::vec3( 0.0f )` — Start
- `glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f )` — Direction (length 1)

### `ne::ui::world_camera`(struct)

```cpp
struct world_camera
```

Camera for placing panels and building rays (matrices without jitter; the projection is assumed reversed-Z, infinite far)

- `glm::mat4 view = glm::mat4( 1.0f )` — View matrix
- `glm::mat4 projection = glm::mat4( 1.0f )` — Projection matrix
- `glm::mat4 view_projection = glm::mat4( 1.0f )` — View × projection
- `glm::mat4 inverse_view_projection = glm::mat4( 1.0f )` — Inverse of view × projection
- `glm::vec3 position = glm::vec3( 0.0f )` — Camera position
- `glm::vec3 right = glm::vec3( 1.0f, 0.0f, 0.0f )` — Camera right
- `glm::vec3 up = glm::vec3( 0.0f, 1.0f, 0.0f )` — Camera up
- `glm::vec3 forward = glm::vec3( 0.0f, 0.0f, -1.0f )` — View direction (the camera's forward)
- `glm::vec2 viewport = glm::vec2( 1.0f )` — Screen size (physical pixels)
- `float scale = 1.0f` — DPI scale (same as screen UI)
- `static world_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix, glm::vec2 viewport_size, float pixel_scale = 1.0f )` — Creates from matrices and screen size
- `ray ray_at( glm::vec2 pixel ) const noexcept` — Ray through a screen point (physical pixels; origin top-left)
- `float pixel_size_at( float depth ) const noexcept` — Size of one physical pixel at distance depth along the view direction (meters)
- `std::optional<glm::vec2> to_screen( glm::vec3 point ) const noexcept` — World point → screen point (physical pixels). None if behind the camera (in front of the near plane)

### `ne::ui::world_panel`(struct)

```cpp
struct world_panel
```

Component: UI panel placed in 3D space

- `document* doc = nullptr` — Document to draw (owned by the app)
- `interaction* input = nullptr` — The interaction that receives ray input (no input is passed if none)
- `std::vector<text_field*> text_fields` — Text input fields in doc (owned by the app; created with input). world_ui calls process() after the panel's input (post-layout processing and drawing are the document's)
- `glm::vec2 size = glm::vec2( 400.0f, 300.0f )` — Size of the panel (logical pixels; becomes the document's viewport)
- `glm::vec2 pivot = glm::vec2( 0.5f )` — Point of the panel placed at the transform position (as a fraction of the panel size; 0,0 is the top left)
- `float pixel_size = 0.002f` — Meters per logical pixel when sizing is world
- `float resolution = 1.0f` — Document scale when sizing is world (screen uses the camera's scale)
- `panel_facing facing = panel_facing::fixed` — Panel orientation
- `panel_sizing sizing = panel_sizing::world` — Sizing
- `world_ui_depth depth = world_ui_depth::test` — Depth handling
- `float occluded_opacity = 0.3f` — Opacity applied behind objects when depth is fade
- `float max_distance = 0.0f` — Not drawn and no input beyond this distance from the camera (0 is unlimited)
- `bool visible = true` — Show

### `ne::ui::panel_placement`(struct)

```cpp
struct panel_placement
```

Result of deciding panel placement (computed every frame by ui::world_ui)

- `glm::mat4 world = glm::mat4( 1.0f )` — Transform from panel coordinates (physical pixels of the document) to the world
- `glm::vec2 size = glm::vec2( 0.0f )` — Panel size (document physical pixels)
- `float scale = 1.0f` — Scale of the document (DPI)
- `float distance = 0.0f` — Distance from the camera to the transform position (meters)

### `ne::ui::panel_hit`(struct)

```cpp
struct panel_hit
```

Intersection of a ray and the panel plane

- `glm::vec2 point = glm::vec2( 0.0f )` — Panel coordinates of the intersection point (physical pixels of the document)
- `float distance = 0.0f` — Distance from the ray origin (meters)
- `bool inside = false` — The intersection point is inside the panel rectangle

### Functions, constants, type aliases and macros

- `panel_placement place_panel( const world_panel& panel, const scene::transform& transform, const world_camera& camera )` — Computes panel placement (corners and size)
- `bool panel_in_view( const panel_placement& placement, const world_camera& camera ) noexcept` — Whether the panel may overlap the frustum (false if all four corners are outside the same plane)
- `std::optional<panel_hit> intersect_panel( const panel_placement& placement, const ray& r ) noexcept` — Intersection in front of the ray (nullopt if parallel to the plane or behind)

<a id="ne-ui-world_ui-h"></a>

## `ne/ui/world_ui.h`

ui::world_ui: the system for UI panels placed in 3D space (entities with ui::world_panel).

Order within a frame (game thread):

```cpp
world.process( registry, camera, { .input = input, .gamepads = gamepads, .delta_time = dt } );   // passes ray input to panel interactions
(the game reads interaction events and changes document styles and text)
world.update( registry, camera, dt, packet.world_ui );   // places panels, lays out documents and draws into draw_lists
view.parameters.set( ui::world_ui_panels{ packet.world_ui.panels() } );   // passed to render_view on the render thread (ne.ui draws them)
```

Input:

- The pointer goes to the panel the cursor ray hits nearest (inside the rectangle, within max_distance, closer than blocking_distance). That panel's interaction receives pointer input with the hit point converted to panel coordinates (document physical pixels). Other panels receive "outside" input (hover is cleared).
- A held panel (interaction::capturing()) keeps receiving the ray/plane intersection until release (even outside).
- Keyboard, text and gamepad input go only to the last clicked panel (focused()). Clicking empty space gives them to no panel.
- Text input fields (world_panel::text_fields; created with the panel's interaction): text_field::process() is called after the panel's interaction, and update() runs document::update() → document::paint() (input field caret and selection overlay as document_components). For the IME candidate window, pass text_input_area() (the caret rectangle copied to the screen) to window::set_text_input(). A field losing focus mid-composition commits into that field, so call window::cancel_composition() if committed_composition().
- While screen UI uses the pointer (pointer_available = false), no panel receives the pointer. To avoid hitting panels hidden behind objects, the app passes the distance to what the ray hits (physics raycast, ...) as blocking_distance.

### `ne::ui::world_ui_frame`(class)

```cpp
class world_ui_frame final : non_copyable
```

One frame of panel drawing (one per frame packet, reused; not modified until the render thread finishes reading)

- `void clear()` — Clears
- `std::span<const world_ui_panel> panels() const noexcept` — Panels
- `draw_list& add( const world_ui_panel& panel )` — Adds one panel and returns its draw_list (allocated draw_lists are reused)

### `ne::ui::world_ui_input`(struct)

```cpp
struct world_ui_input
```

One frame of input passed to world_ui::process()

- `const platform::input_state& input` — Input
- `std::span<const platform::gamepad_state> gamepads = {}` — Gamepad state (passed to the panel that gets the keyboard)
- `float delta_time = 0.0f` — Time since the previous frame (seconds)
- `bool pointer_available = true` — The pointer is available (false: the on-screen UI is using the pointer)
- `float blocking_distance = std::numeric_limits<float>::infinity()` — Distance to the object the ray hits (meters; panels farther than this are not hit)

### `ne::ui::world_ui`(class)

```cpp
class world_ui final : non_copyable
```

System for UI panels placed in 3D space (builds panel UI, passes input by ray, collects what to draw)

- `void process( entt::registry& registry, const world_camera& camera, const world_ui_input& in )` — Lays out panels and passes input (game thread; every frame)
- `void update( entt::registry& registry, const world_camera& camera, float delta_time, world_ui_frame& frame )` — Places panels, lays out visible panels' documents (update), and draws into frame. frame is cleared first
- `bool wants_text_input() const noexcept` — An input field in the panel receiving the keyboard has focus (enable the IME)
- `std::optional<rect> text_input_area() const noexcept` — Rectangle enclosing that input field's caret copied to the screen (physical pixels; after update()). Used for the IME candidate window position
- `bool committed_composition() const noexcept` — In this frame's process(), an input field lost focus mid-composition and committed
- `entt::entity hovered() const noexcept` — Panel receiving the pointer (including a held panel)
- `entt::entity focused() const noexcept` — Panel receiving keyboard input
- `bool wants_pointer() const noexcept` — A panel is using the pointer (the game does not use the pointer meanwhile)
- `bool wants_keyboard() const noexcept` — An input field in the panel receiving the keyboard has focus
- `platform::cursor_shape cursor() const noexcept` — Cursor shape of the panel that has the pointer
- `void clear_focus( entt::registry& registry )` — Gives keyboard input to no panel (also drops focus inside panels)
