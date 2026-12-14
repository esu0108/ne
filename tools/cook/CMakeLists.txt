# ne_cook: アセット変換ライブラリ(コマンドラインツールとエディタが使う)
add_library( ne_cook STATIC
    src/animation_builder.cpp
    src/audio_decoders.cpp
    src/cook.cpp
    src/cook_environment.cpp
    src/cook_files.cpp
    src/cook_model.cpp
    src/fbx_animation.cpp
    src/fbx_importer.cpp
    src/fbx_mesh_reader.cpp
    src/gltf_animation.cpp
    src/gltf_importer.cpp
    src/gltf_mesh_reader.cpp
    src/lightmap_unwrap.cpp
    src/mesh_builder.cpp
    src/mesh_settings.cpp
    src/meta_store.cpp
    src/model_import_util.cpp
    src/model_importer.cpp
    src/model_folder.cpp
    src/panorama_reader.cpp
    src/sound_builder.cpp
    src/vorbis_encoder.cpp
    src/stb_image_impl.cpp
    src/texture_builder.cpp
)
target_sources( ne_cook
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/cook/cook.h
        include/ne/cook/environment_baker.h
        include/ne/cook/mesh_settings.h
        include/ne/cook/model_folder.h
        include/ne/cook/sound_import.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/animation_builder.h
        src/asset_cookers.h
        src/fbx_animation.h
        src/fbx_importer.h
        src/fbx_mesh_reader.h
        src/fbx_util.h
        src/gltf_animation.h
        src/gltf_importer.h
        src/gltf_mesh_reader.h
        src/lightmap_unwrap.h
        src/mesh_builder.h
        src/vorbis_encoder.h
        src/mesh_data.h
        src/meta_store.h
        src/model_data.h
        src/model_import_util.h
        src/model_importer.h
        src/panorama_reader.h
        src/sound_builder.h
        src/texture_builder.h
        src/uv_transform.h )

target_link_libraries( ne_cook
    PUBLIC  ne_core
    PRIVATE ne_ui ne_nav ne_glm fastgltf::fastgltf fastgltf_simdjson meshoptimizer ne_ufbx ne_texture_codecs ne_stb ne_tinyexr ne_audio_decoders ne_vorbis_encoder ne_xatlas )   # ne_ui: スタイルシートの検査(シーンのファイルの検査も)。ne_nav: .nnav の検査。simdjson: glTF の extras

# デコーダーの実装(dr_libs、stb_vorbis、stb_image、tinyexr)を含む翻訳単位は警告を出さない
set_source_files_properties( src/audio_decoders.cpp src/stb_image_impl.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>" )

ne_engine_code( ne_cook )   # ne の中の設定(例外なし。使う側には伝えない)と、警告をエラーにする(engine と同じ)
set_target_properties( ne_cook PROPERTIES FOLDER "tools" VERIFY_INTERFACE_HEADER_SETS ON )   # 公開ヘッダーの単体のコンパイル(engine/CMakeLists.txt)

# ---------------------------------------------------------------------------
# ne_cook_gpu: GPU で環境をベイクする environment_baker(ne/cook/gpu_environment_baker.h)。
# rhi の実装はリンクしない(使う側が ne(D3D12)か、テストの偽の rhi をリンクする)。
# シェーダーは <実行ファイルのフォルダ>/shaders/ne_cook.*.cso(Windows のビルドだけ。tools/cook/shaders/)
# ---------------------------------------------------------------------------
add_library( ne_cook_gpu STATIC src/gpu_environment_baker.cpp )
target_sources( ne_cook_gpu
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/cook/gpu_environment_baker.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/shaders" FILES
        shaders/environment_bake_interop.h )
target_link_libraries( ne_cook_gpu
    PUBLIC  ne_cook
    PRIVATE ne_render ne_glm )
ne_engine_code( ne_cook_gpu )
set_target_properties( ne_cook_gpu PROPERTIES FOLDER "tools" VERIFY_INTERFACE_HEADER_SETS ON )

set( ne_cook_shader_sources shaders/environment_bake.hlsli shaders/environment_downsample.hlsl shaders/environment_prefilter.hlsl shaders/environment_bc6h.hlsl
                            shaders/environment_sh.hlsl shaders/brdf_lut.hlsl )
target_sources( ne_cook_gpu PRIVATE ${ne_cook_shader_sources} )
set_source_files_properties( ${ne_cook_shader_sources} PROPERTIES HEADER_FILE_ONLY TRUE )
if( NE_FULL_BUILD )
    ne_add_shaders( ne_cook_gpu
        SHADERS
            "shaders/environment_downsample.hlsl:environment_downsample_cs:cs_6_0:ne_cook.environment_downsample.cs"
            "shaders/environment_prefilter.hlsl:environment_prefilter_cs:cs_6_0:ne_cook.environment_prefilter.cs"
            "shaders/environment_bc6h.hlsl:environment_bc6h_cs:cs_6_0:ne_cook.environment_bc6h.cs"
            "shaders/environment_sh.hlsl:environment_sh_cs:cs_6_0:ne_cook.environment_sh.cs"
            "shaders/brdf_lut.hlsl:brdf_lut_cs:cs_6_0:ne_cook.brdf_lut.cs" )
endif()
