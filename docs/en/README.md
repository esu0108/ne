# ne reference

[日本語](../ja/README.md)

Reference for the classes and functions in the public headers of ne (a C++20 / Direct3D 12 game engine). It covers these public headers:

- `engine/include/ne`
- `tools/cook/include/ne/cook`
- `tools/project/include/ne/project`

The Japanese reference is the original. This English version is translated from it; when the two differ, the Japanese one is correct.

## Modules

The table is ordered from fewest dependencies to most.

| Module | Contents | Header library |
| --- | --- | --- |
| [core](core.md) | Basic types, `result<T>`, handles and pools, UTF-8, files, logging | ne_core |
| [job](job.md) | Job system (enkiTS) | ne_base |
| [platform](platform.md) | Windows, input, clipboard, file dialogs (Win32) | ne_base |
| [rhi](rhi.md) | GPU (Direct3D 12) | ne_render |
| [render](render.md) | Render graph, render features, render pipelines, GPU scene | ne_render |
| [scene](scene.md) | Scene (EnTT), standard components, frame stages, scene files, prefabs | ne_scene |
| [anim](anim.md) | Skeletal animation, spring bones, joint attachments | ne_anim |
| [physics](physics.md) | Physics (Jolt Physics) | ne_physics |
| [nav](nav.md) | Navigation (Recast / Detour), crowds | ne_nav |
| [terrain](terrain.md) | Terrain (heightmap, CDLOD) | ne_terrain |
| [audio](audio.md) | Sound, BGM, positional audio | ne_audio |
| [ui](ui.md) | Retained-mode UI (document, .nui, .nss), widgets, text, UI in 3D | ne_ui |
| [asset](asset.md) | Asset formats, meta files, loading foundation | ne_core (`asset_loader.h` and `file_assets.h` are ne_base) |
| [app](app.md) | runtime, modules, frame pipeline, game screen UI | ne_app |
| [editor](editor.md) | The parts of the editor used from games | ne_editor |
| [cook](cook.md) | Asset conversion (ne_cook) | ne_cook / ne_cook_gpu |
| [project](project.md) | Creating, building and launching projects (launcher) | ne_project |

Games link `ne::ne` (the D3D12, Win32 and XAudio2 implementations and shaders; includes ne_app). When using the anim, physics, nav, audio or terrain headers, also add `ne::anim`, `ne::physics`, `ne::nav`, `ne::audio` and `ne::terrain`. The editor executable links `ne::editor` (as in the launcher template `tools/project/templates/game/CMakeLists.txt`).

For game tests, set `NE_TEST_FRAMEWORK` to `ON` before `FetchContent_MakeAvailable( ne )` and link `ne::doctest` (the same doctest header ne's tests use).

## Suggested reading order

1. **Overall flow**: `runtime` and `app::run()` in [app](app.md).
2. **Game logic**: components and frame stages in [scene](scene.md).
3. **Assets**: `asset<T>` and `asset_loader` in [asset](asset.md).
4. **Adding rendering**: `render_feature` and `render_graph` in [render](render.md).
5. **Screen UI**: `document`, `.nui` and `.nss` in [ui](ui.md).

## Conventions

- **Names**: types, functions and variables are snake_case; member variables start with `m_`. Namespaces are `ne::<module>` (`ne` for core).
- **Failure**: no exceptions. Functions that can fail return `result<T>`, with the details in `error::message` (in Japanese). Broken preconditions stop at `NE_ASSERT` (Debug only).
- **Strings**: UTF-8 `std::string` / `std::string_view`. Convert to and from paths with `path_to_utf8()` / `utf8_to_path()`.
- **Handles**: GPU resources and UI elements are referred to by generational handles (index and generation). A handle becomes invalid once its object is destroyed and never refers to something else.
- **Threads**: an application has a main thread, a game thread and a render thread. Which types may be used from which thread is written at the top of each header (the overall table is in [app](app.md#ne-app-runtime-h)).
- **Widgets (UI)**: take a `document` and an `interaction` when created, have `process()` called every frame, and destroy the elements they created in their destructor.

## File extensions

All ne files use lowercase extensions starting with `.n` (`ne/asset/extensions.h`).

| Extension | Contents | Extension | Contents |
| --- | --- | --- | --- |
| `.nmeta` | Meta file (GUID and conversion settings) | `.nmesh` | Mesh (converted) |
| `.nscene` | Scene, prefab (JSON) | `.nskel` | Skeleton (converted) |
| `.nmat` | Material | `.nanim` | Animation clip (converted) |
| `.nui` | UI element tree | `.ntex` | Texture (converted) |
| `.nss` | UI style sheet | `.nsound` | Sound (converted) |
| `.ntxt` | UI text table | `.nfont` | Font (converted) |
| `.ninput` | Input bindings | `.nibl` | Ambient lighting (converted) |
| `.nrp` | Render pipeline | `.nddgi` / `.nddgibrick` | DDGI index / brick |
| `.nrs` | Runtime settings | `.nlmap` | Lightmap |
| `.nirvol` | Irradiance volume | `.nnav` | NavMesh |

## How this reference is organized

Each page goes "overview → list of headers → one section per header". The descriptions in header sections match the header comments.
