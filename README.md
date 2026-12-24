[English](README.md) | [日本語](README.ja.md)

# ne

**A C++20 game engine for Windows and Direct3D 12, with an editor, a launcher and a render pipeline you can rearrange.**

[Reference](docs/en/README.md)

![The ne editor](docs/images/editor.png)

ne is a game engine built around three ideas:

- **A render pipeline made of features.** Rendering is split into features (GBuffer, lighting, GTAO, TAA, bloom, ...) that exchange resources through named slots. The pipeline is a text file (`.nrp`) that lists which features run in which phase, so you can reorder, tune or replace them, or add your own, without touching the engine.
- **A scene driven by ECS.** Scenes are an [EnTT](https://github.com/skypjack/entt) registry with plain components. Game logic, animation, physics, audio and navigation all work on the same entities.
- **An editor built with the engine's own UI.** The editor does not use Dear ImGui or another UI library. Its docking panels, inspector and every tab are built with the same retained UI that games use, with Flexbox and Grid layout and `.nss` style sheets. The same UI that is enough to build a full editor is there for your game.

> ne is at an early version (v0.3.0). APIs and file formats may still change between versions.

## Features

### Rendering (Direct3D 12)

- **Render graph**: passes declare what they read and write; the graph removes unused passes, allocates temporary resources and inserts barriers. Work can run on the compute queue alongside the graphics queue.
- **GPU-driven drawing**: a persistent GPU scene that only uploads what changed, frustum culling and `ExecuteIndirect`, with LODs generated when assets are cooked.
- **Lighting**: deferred shading with clustered point and spot lights, cascaded shadow maps for the sun, and a shadow atlas for point and spot lights that only redraws what changed.
- **Global illumination**: image-based lighting, DDGI, and lightmaps baked with DXR in the editor.
- **Reflections**: DXR 1.1 inline ray tracing, optionally combined with screen-space tracing, with temporal and spatial denoising.
- **Sky**: a physically based sky and atmosphere (Hillaire 2020).
- **Post-processing**: GTAO, TAA, motion blur, depth of field, bloom, automatic exposure and tone mapping, with SDR and HDR10 output.
- **GPU particles**: spawning, simulation and drawing all on the GPU.
- **Terrain, water and plants**: heightmap terrain with continuous level of detail (CDLOD), material layers painted by rules (height, slope and shoreline) and a runtime virtual texture. Shallow-water simulation on the GPU for rivers, lakes and waterfalls, with refraction, reflections and caustics. Grass and trees are culled on the GPU. The game builds the terrain in code; it is not stored in scene files.

### Engine

- **Animation**: skinning, blend shapes, layered clip blending, joint attachments, and spring bones that use the same model and parameters as VRM 1.0.
- **Physics**: [Jolt Physics](https://github.com/jrouwe/JoltPhysics) rigid bodies, character controllers, sensors, raycasts and shape queries, stepped at a fixed rate and interpolated for drawing.
- **Navigation**: [Recast & Detour](https://github.com/recastnavigation/recastnavigation) NavMeshes baked from the scene, crowds with local avoidance, and dynamic obstacles that cut the NavMesh.
- **Audio**: XAudio2 with 3D positional sound, streaming Ogg Vorbis music and crossfades.
- **UI**: a retained UI with Flexbox and Grid layout, written in markup (`.nui`) and style sheets (`.nss`), with input widgets (sliders, dropdowns, tabs, text fields and more), keyboard and gamepad navigation, transitions, HarfBuzz text shaping, localization, and UI panels placed in the 3D world. An immediate-mode UI is included for debugging.
- **Jobs**: a job system built on [enkiTS](https://github.com/dougbinks/enkiTS).
- **Scenes and prefabs**: scenes are saved as JSON; prefab instances keep a link to their prefab and store only their overrides.

### Editor

- Dockable panels: hierarchy, inspector, console, assets, and scene and game views.
- Move, rotate and scale with a gizmo; click to select in the 3D view; undo and redo.
- Play the game inside the editor, with hot reloading of edited files.
- Dedicated tabs for render pipelines, UI layouts, localization tables, sounds, models, materials, input bindings and runtime settings.
- Tools for baking lightmaps, DDGI probes, NavMeshes and environment maps.
- The editor UI is available in English and Japanese.

The game and the editor are separate executables built from the same game library, so the shipped game contains no editor code.

### Assets

- Import glTF and FBX models (meshes, materials, skeletons, animations), images (compressed to BC7, BC5 and BC6H), HDR panoramas (baked on the GPU into environment lighting), WAV, FLAC, MP3 and Ogg Vorbis sounds, and fonts.
- Each source file gets a meta file (`.nmeta`) with a GUID and its cook settings, so references survive renaming and moving.
- Assets are cooked at build time by `ne_cook`, and only changed files are cooked again.

### Launcher

`ne_launcher` creates a new game project (name, folder, icon and supported languages), builds it, and opens the game or the editor. A new project pulls in ne with CMake's FetchContent, so you never copy the engine into your project.

## Requirements

- Windows 10 1909 or later
- Visual Studio 2022 or later with "Desktop development with C++"
- CMake 3.25 or later (the one bundled with Visual Studio is fine)
- A GPU with Feature Level 12_0, Shader Model 6.0 and Resource Binding Tier 2 or higher. Ray-traced features (reflections, lightmap baking) need a GPU with DXR 1.1.

All third-party libraries are downloaded automatically the first time CMake configures, pinned by URL and SHA256. Git is not required.

## Getting started

### Build ne and open the launcher

Open the folder in Visual Studio, pick a configuration such as "Windows: Debug" and build. From a developer command prompt:

```bat
cmake --preset windows-debug
cmake --build --preset windows-debug
out\build\windows-debug\bin\Debug\ne_launcher.exe
```

In the launcher, create a project and build it. The first build downloads ne's dependencies and takes a few minutes. The new project contains a small scene, `src/game.cpp` for your game code and `editor/main.cpp` for the editor.

### Use ne from your own CMake project

```cmake
include( FetchContent )
FetchContent_Declare( ne GIT_REPOSITORY https://github.com/esu0108/ne.git GIT_TAG v0.3.0 GIT_SHALLOW TRUE )
FetchContent_MakeAvailable( ne )

ne_add_assets( my_game_assets SOURCE_ROOT assets DIRECTORY )   # cook everything under assets/
add_executable( my_game main.cpp )
target_link_libraries( my_game PRIVATE ne::ne ne::anim )        # link only the modules you use
ne_deploy_runtime( my_game )                                    # place the executable, shaders and Agility SDK together
add_dependencies( my_game my_game_assets )
```

- Libraries: `ne::ne` (rendering, UI, the application framework, and the D3D12, Win32 and XAudio2 implementations), `ne::anim`, `ne::audio`, `ne::physics`, `ne::nav`, `ne::terrain` and `ne::editor`. Modules you do not link are not built into your executable.
- Game tests: set `NE_TEST_FRAMEWORK` to `ON` before `FetchContent_MakeAvailable( ne )` and link `ne::doctest` (the doctest header ne's own tests use).
- ne itself is compiled without exceptions, but your code may use them. Do not throw exceptions through ne (for example, from callbacks you pass to ne).
- When added with FetchContent, ne does not change your project's configurations or compiler settings, and it only builds the libraries and the asset cooker.
- Configurations: `Debug`, `Release` and `Profile`.

The template the launcher uses, `tools/project/templates/game/`, is a complete example.

### Visual Studio in a language other than English

Install the English language pack for Visual Studio (Visual Studio Installer → Modify → Language packs → English); the Visual Studio interface can stay in your language. Ninja reads the compiler's include notes to track header dependencies and cannot read them in other languages, so changing only a header would not rebuild the files that include it. The `windows-*` presets switch the compiler to English with `VSLANG=1033`, which needs the language pack. CMake warns at configure time when this happens.

## Documentation

- [Reference](docs/en/README.md): every public header, with an overview of each module ([日本語](docs/ja/README.md)).
- Each header starts with a description and an example, and says which threads may use it.

## Repository layout

```
cmake/            Dependency downloads, shader builds and asset cooking
docs/             Reference (en/ English, ja/ Japanese)
engine/include/   Public headers (ne/<module>/...)
engine/src/       Implementation (D3D12 headers are only included here)
engine/shaders/   Engine shaders (ne/*.hlsli can be included from your own shaders)
tools/cook/       Asset cooking library (also used by the editor) and its shaders
tools/cook_cli/   ne_cook.exe
tools/project/    Project creation and building (ne_project) and the game template
tools/launcher/   ne_launcher.exe
tests/            Tests (doctest)
```

## Tests

In the tests, the engine runs on a fake GPU device and platform, so most of it is also tested on Linux, including with AddressSanitizer and ThreadSanitizer (`cmake --workflow --preset linux-asan` / `linux-tsan`). Tests that need a real GPU run on Windows and are skipped when no GPU is available.

```bat
ctest --test-dir out\build\windows-debug -C Debug
```

Test models and sounds are downloaded when the tests are configured and are not stored in this repository.

## License

ne is released under the [MIT License](LICENSE). Third-party libraries and assets keep their own licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
