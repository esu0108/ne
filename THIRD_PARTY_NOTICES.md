# Third-party notices

ne itself is licensed under the MIT License (`LICENSE`). The software and assets below are not part of that license;
each keeps its own license.

## Libraries downloaded at configure time

These are not stored in this repository. CMake downloads them into `build/_deps/` (pinned by URL and SHA256,
see `cmake/ne_dependencies.cmake`). Their license files are included in the downloaded archives.

| Name | Version | Source | License |
|---|---|---|---|
| DirectX 12 Agility SDK | 1.620.1 | https://www.nuget.org/packages/Microsoft.Direct3D.D3D12 | Microsoft (binaries, `LICENSE.txt`), MIT (headers, `LICENSE-CODE.txt`) |
| DirectX Shader Compiler (DXC) | v1.9.2607 | https://github.com/microsoft/DirectXShaderCompiler | University of Illinois/NCSA; `dxil.dll` under Microsoft license |
| D3D12 Memory Allocator | 0fa62ed3 | https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator | MIT |
| GLM | 8d1fd52e | https://github.com/g-truc/glm | MIT (or The Happy Bunny License) |
| stb (stb_image, stb_image_write, stb_vorbis) | 6b5799ba | https://github.com/nothings/stb | MIT or Public Domain |
| meshoptimizer | 9e1f07b1 | https://github.com/zeux/meshoptimizer | MIT |
| fastgltf | 0b800b4a | https://github.com/spnda/fastgltf | MIT |
| simdjson (via fastgltf) | | https://github.com/simdjson/simdjson | Apache-2.0 or MIT |
| bc7enc_rdo | b9438627 | https://github.com/richgel999/bc7enc_rdo | MIT or Public Domain |
| tinyexr | 9b565f64 | https://github.com/syoyo/tinyexr | BSD-3-Clause |
| dr_libs | e381981a | https://github.com/mackron/dr_libs | MIT-0 or Public Domain |
| libogg | 1.3.6 | https://github.com/xiph/ogg | BSD-3-Clause |
| libvorbis | 1.3.7 | https://github.com/xiph/vorbis | BSD-3-Clause |
| ufbx | 26a482ae | https://github.com/ufbx/ufbx | MIT or Public Domain |
| xatlas | f700c779 | https://github.com/jpcy/xatlas | MIT |
| EnTT | b4e58bdd | https://github.com/skypjack/entt | MIT |
| enkiTS | 0289cf6f | https://github.com/dougbinks/enkiTS | zlib |
| yyjson | 64475360 | https://github.com/ibireme/yyjson | MIT |
| Jolt Physics | cf16769b | https://github.com/jrouwe/JoltPhysics | MIT |
| HarfBuzz | ab5ecbb8 | https://github.com/harfbuzz/harfbuzz | Old MIT |
| Recast & Detour | 6dc1667f | https://github.com/recastnavigation/recastnavigation | zlib |
| FastLZ (from Recast's RecastDemo/Contrib) | | https://github.com/ariya/FastLZ | MIT |
| Noto fonts | see `cmake/ne_languages.cmake` | https://github.com/notofonts | SIL Open Font License 1.1 |
| doctest (tests only) | 2d0a9359 | https://github.com/doctest/doctest | MIT |
| bcdec (tests only) | 80859ed3 | https://github.com/iOrange/bcdec | MIT or Unlicense |

## Code included in this repository

- `engine/shaders/ne/bc6h_encode.hlsli`: ported from GPURealTimeBC6H by Krzysztof Narkowicz
  (https://github.com/knarkowicz/GPURealTimeBC6H). MIT License, Copyright (c) 2015 Krzysztof Narkowicz.
  The full license text is in the file header.
- `engine/shaders/gtao.hlsl`: written with reference to XeGTAO by Intel (https://github.com/GameTechDev/XeGTAO, MIT).

## Assets downloaded for the tests

These are not stored in this repository. When the tests are built, CMake downloads them into `build/_deps/test_assets/`
(pinned by URL and SHA256, see `tests/CMakeLists.txt`). They are used only by the tests and are not shipped in games.

| Name | Source | License |
|---|---|---|
| Water Bottle | https://github.com/KhronosGroup/glTF-Sample-Assets (`Models/WaterBottle`, e124e8d8) | CC0 1.0 (Microsoft) |
| Fox | https://github.com/KhronosGroup/glTF-Sample-Assets (`Models/Fox`, e124e8d8) | Model by PixelMannen (CC0 1.0); rigging and animation by tomkranis (CC BY 4.0); glTF conversion by @AsoboStudio and @scurest (CC BY 4.0) |
| elec_wood.wav | https://github.com/adafruit/Adafruit-Sound-Samples (`sonic-pi/elec_wood.wav`, 7675c60a; originally from freesound.org via Sonic Pi) | CC0 1.0 |
| Noto Sans JP | https://github.com/google/fonts (same file as in `cmake/ne_languages.cmake`) | SIL Open Font License 1.1 |
