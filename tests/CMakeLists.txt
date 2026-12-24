# テスト(doctest)。エンジンのコードを、偽の rhi と platform(support/)の上で動かす。GPU と Win32 は使わない。
#
#   ne_render_tests   レンダーグラフ、レンダーパイプラインとパラメータ、カスケードシャドウ、視錐台
#   ne_runtime_tests  ジョブシステム、3 段パイプライン、アプリの骨組み(app::run)、アセットの非同期読み込み、常駐描画シーン、既定のパイプラインの描画、
#                     シミュレーションの時間、UI の描画命令
#   ne_editor_tests   エディタ(パネル、ドキュメント、アセットの取り込みと変換。NE_BUILD_TOOLS のとき)
#   ne_physics_tests  物理(Jolt。物体の作成と削除、落下と補間、kinematic、多数の物体をジョブシステムで)
#   ne_nav_tests      ナビゲーション(NavMesh を作る、道を探す、エリア、タイルの差し替え、.nnav、シーンからの入力)
#   ne_cook_tests     アセットの変換(NE_BUILD_TOOLS のとき)
#   ne_project_tests  ゲームのプロジェクトの雛形とコマンドライン(NE_BUILD_TOOLS のとき)
#   ne_launcher_tests ランチャーのページ(NE_BUILD_TOOLS のとき)
#   ne_bench          速さの計測(bench/。NE_BUILD_BENCHES のとき。doctest ではない実行ファイルで、ctest には入れない。偽の rhi と platform の上で UI・エディタ・描画の CPU 側を測る)
#   ne_gpu_tests      GPU の結果(環境のベイク、device を 2 つのスレッドから使う、外部のコンピュートキューと並行して使う、浅水方程式の水を CPU 版と比べる。Windows だけ。本物の GPU を使い、無ければ Skipped)
#
# Windows: ctest -C Debug、または Visual Studio のテストエクスプローラー
# Linux:   CMakePresets.json の linux-asan / linux-tsan(cmake --workflow --preset linux-tsan)

# テストのアセット。tests/assets(ne のファイルと、取ってくるアセットのメタファイル)と、取ってくるアセット(ほかの人のモデル・音・フォント。
# リポジトリには入れない)を、ビルドのたびに NE_TEST_ASSETS_DIR に揃える(ne_test_assets)。テストの NE_TEST_ASSETS はここを指す
set( NE_TEST_ASSETS_DIR "${CMAKE_CURRENT_BINARY_DIR}/assets" )
set( ne_test_downloads "${NE_DEPS_DIR}/test_assets" )
set( ne_khronos_models "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea/Models" )
set( ne_adafruit_sounds "https://raw.githubusercontent.com/adafruit/Adafruit-Sound-Samples/7675c60a47c025ab62f77b699d6460d22bb963b1" )
# 置く場所(NE_TEST_ASSETS_DIR から)|URL|SHA256。ライセンスは THIRD_PARTY_NOTICES.md
set( ne_test_downloaded_files
    "models/water_bottle/WaterBottle.gltf|${ne_khronos_models}/WaterBottle/glTF/WaterBottle.gltf|0596f4e61dc781439d254fdfb5e3462daf1762c18715e3e3ac13001aa8f3f547"
    "models/water_bottle/WaterBottle.bin|${ne_khronos_models}/WaterBottle/glTF/WaterBottle.bin|e4921f2d0c0a03cf65286bd195f3688d4f99d7b6a58f25935e70d516d744156e"
    "models/water_bottle/WaterBottle_baseColor.png|${ne_khronos_models}/WaterBottle/glTF/WaterBottle_baseColor.png|62d0ad9b4e2c75e9bc7d67644a50d697563000ffa586d2e185ea38f5000e0a63"
    "models/water_bottle/WaterBottle_normal.png|${ne_khronos_models}/WaterBottle/glTF/WaterBottle_normal.png|284883ce27cc22351557616bad247ef88de4ad42c7a74b493205c92dbd23e536"
    "models/water_bottle/WaterBottle_occlusionRoughnessMetallic.png|${ne_khronos_models}/WaterBottle/glTF/WaterBottle_occlusionRoughnessMetallic.png|10cc809d9762e8c671f1ae73618dd5fdd07792d2c6ec9c4691cdb991617c9369"
    "models/water_bottle/WaterBottle_emissive.png|${ne_khronos_models}/WaterBottle/glTF/WaterBottle_emissive.png|e9b03ea395b0182917f876befda2d31639ce46058c832dd64e5ad02cde5bddb9"
    "models/fox/Fox.gltf|${ne_khronos_models}/Fox/glTF/Fox.gltf|6ddcabf511c0257b87dedf6ac51f1bdb6f21e570eee5fa7c4fa6162d055cb002"
    "models/fox/Fox.bin|${ne_khronos_models}/Fox/glTF/Fox.bin|c7d0d8de28a84d5b25623037f88e063e1502495a2ee6c55f182c61161ad12f80"
    "models/fox/Texture.png|${ne_khronos_models}/Fox/glTF/Texture.png|61c8b109ee7f8bf262791933380fafb1465f7b51cbe6472c2d21eff0b31f83a1"
    "sounds/elec_wood.wav|${ne_adafruit_sounds}/sonic-pi/elec_wood.wav|fd3d36f8a245f1ac1e40d4fc3485d571e75be932025ecbd80b6dae093da78bd5" )
foreach( record IN LISTS ne_test_downloaded_files )
    string( REPLACE "|" ";" fields "${record}" )
    list( GET fields 0 relative )
    list( GET fields 1 url )
    list( GET fields 2 hash )
    cmake_path( GET relative PARENT_PATH folder )
    cmake_path( GET relative FILENAME file_name )
    ne_fetch_file( "test_assets/${relative}" "${url}" "${hash}" "${ne_test_downloads}/${folder}" "${file_name}" )
endforeach()
# フォントは言語の表(cmake/ne_languages.cmake)の Noto Sans JP と同じものを、同じ場所に取る(エディタのために取ってあれば取らない)
foreach( record IN LISTS NE_CATALOG_FONTS )
    string( REPLACE "|" ";" fields "${record}" )
    list( GET fields 0 key )
    if( key STREQUAL "ja" )
        list( GET fields 2 folder )
        list( GET fields 3 source )
        list( GET fields 4 file_name )
        list( GET fields 5 hash )
        ne_fetch_file( "noto/${file_name}" "https://raw.githubusercontent.com/google/fonts/${NE_NOTO_COMMIT}/ofl/${folder}/${source}" "${hash}"
                       "${NE_NOTO_DIR}" "${file_name}" )
        set( ne_test_font "${NE_NOTO_DIR}/${file_name}" )
    endif()
endforeach()
add_custom_target( ne_test_assets
    COMMAND "${CMAKE_COMMAND}" "-DASSETS=${CMAKE_CURRENT_SOURCE_DIR}/assets" "-DDOWNLOADS=${ne_test_downloads}" "-DFONT=${ne_test_font}"
            "-DDESTINATION=${NE_TEST_ASSETS_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_test_assets.cmake"
    VERBATIM )
set_target_properties( ne_test_assets PROPERTIES FOLDER "tests" )

# 偽の rhi・platform と、テスト用のアセットの作り方。OBJECT にして、テストと計測の実行ファイルに直接入れる
# (エンジンのライブラリが参照する rhi・platform の関数を、リンクの順に関係なく解決するため)。
# doctest の main(support/doctest_main.cpp)はテストの実行ファイルにだけ入れる(ne_add_test)
add_library( ne_test_support OBJECT
    support/embedded_style_sheets.cpp
    support/fake_audio.cpp
    support/fake_gamepad.cpp
    support/fake_platform.cpp
    support/fake_rhi.cpp
    support/fake_window.cpp
    support/gpu_assets_fixture.cpp
    support/prefab_library.cpp
    support/temp_folder.cpp
    support/test_assets.cpp
    support/ui_fixture.cpp
)
target_sources( ne_test_support
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES
        support/embedded_style_sheets.h
        support/fake_audio.h
        support/fake_platform.h
        support/fake_rhi.h
        support/fake_window.h
        support/gpu_assets_fixture.h
        support/offscreen_frames.h
        support/prefab_library.h
        support/temp_folder.h
        support/test_assets.h
        support/pointer_input.h
        support/read_file.h
        support/ui_fixture.h
        support/ui_input.h
        support/wait.h )
target_link_libraries( ne_test_support PUBLIC ne_app ne_anim ne_audio ne_doctest )   # 偽の音のデバイスが ne_audio を使う
ne_engine_code( ne_test_support )
set_target_properties( ne_test_support PROPERTIES FOLDER "tests" )

# テストはエンジンの中のヘッダー(engine/src)も読める。エンジンが持つコンポーネント(ne/core/engine_component.h)を
# 決まった状態で作るのに、中のエントリポイント(scene/component_access.h、anim/pose_access.h)を使う
function( ne_add_test name )
    add_executable( ${name} support/doctest_main.cpp ${ARGN} )
    target_link_libraries( ${name} PRIVATE ne_test_support )
    target_include_directories( ${name} PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" )
    ne_engine_code( ${name} )
    set_target_properties( ${name} PROPERTIES FOLDER "tests" )
    add_dependencies( ${name} ne_test_assets )
    add_test( NAME ${name} COMMAND ${name} )
    # Jolt を使うテスト(物理・ナビ・ランタイム・エディタ)が増えても TSan の抑制が漏れないよう、全部に付ける
    set_tests_properties( ${name} PROPERTIES ENVIRONMENT "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tsan_suppressions.txt" )
endfunction()

ne_add_test( ne_render_tests
    render/bc6h_input_tests.cpp
    render/blackboard_tests.cpp
    render/depth_of_field_tests.cpp
    render/frustum_tests.cpp
    render/light_cluster_tests.cpp
    render/lightmap_bake_job_tests.cpp
    render/local_shadow_tests.cpp
    render/render_graph_tests.cpp
    render/render_pipeline_tests.cpp
    render/raytracing_tests.cpp
    render/rhi_types_tests.cpp
    render/shadow_cascades_tests.cpp )

ne_add_test( ne_runtime_tests
    runtime/app_tests.cpp
    runtime/asset_loader_tests.cpp
    runtime/asset_database_tests.cpp
    runtime/asset_meta_tests.cpp
    runtime/material_assets_tests.cpp
    runtime/asset_references_tests.cpp
    runtime/atmosphere_tests.cpp
    runtime/environment_bake_tests.cpp
    runtime/environment_capture_tests.cpp
    runtime/asset_loading_tests.cpp
    runtime/animation_tests.cpp
    runtime/audio_tests.cpp
    runtime/camera_tests.cpp
    runtime/frame_pipeline_tests.cpp
    runtime/gpu_work_tests.cpp
    runtime/hierarchy_tests.cpp
    runtime/immediate_tests.cpp
    runtime/lighting_tests.cpp
    runtime/lightmap_tests.cpp
    runtime/renderer/ddgi_bake_tests.cpp
    runtime/renderer/ddgi_cache_tests.cpp
    runtime/renderer/ddgi_feature_tests.cpp
    runtime/renderer/ddgi_planner_tests.cpp
    runtime/renderer/ddgi_tests.cpp
    runtime/renderer/ddgi_trace_tests.cpp
    runtime/renderer/irradiance_volume_feature_tests.cpp
    runtime/renderer/irradiance_volume_tests.cpp
    runtime/title_bar_tests.cpp
    runtime/virtual_grid_tests.cpp
    runtime/virtual_list_tests.cpp
    runtime/ui_parts_tests.cpp
    runtime/world_ui_tests.cpp
    runtime/grid_layout_tests.cpp
    runtime/bezier_tests.cpp
    runtime/input_tests.cpp
    runtime/input_focus_tests.cpp
    runtime/input_map_tests.cpp
    runtime/interaction_tests.cpp
    runtime/context_menu_tests.cpp
    runtime/core_tests.cpp
    runtime/debug_draw_tests.cpp
    runtime/dock_tests.cpp
    runtime/menu_bar_tests.cpp
    runtime/ui_root_tests.cpp
    runtime/split_view_tests.cpp
    runtime/style_tests.cpp
    runtime/style_css_tests.cpp
    runtime/style_inherit_tests.cpp
    runtime/builtin_style_sheets_tests.cpp
    runtime/text_field_tests.cpp
    runtime/job_tests.cpp
    runtime/keyframe_tests.cpp
    runtime/layout_tests.cpp
    runtime/markup_tests.cpp
    runtime/markup_widgets_tests.cpp
    runtime/ui_screen_tests.cpp
    runtime/ui_choice_widgets_tests.cpp
    runtime/ui_slider_tooltip_tests.cpp
    runtime/plot_tests.cpp
    runtime/renderer/debug_draw_feature_tests.cpp
    runtime/renderer/deform_tests.cpp
    runtime/renderer/depth_of_field_tests.cpp
    runtime/renderer/atmosphere_feature_tests.cpp
    runtime/renderer/environment_capture_feature_tests.cpp
    runtime/renderer/environment_tests.cpp
    runtime/renderer/forward_tests.cpp
    runtime/renderer/material_preview_tests.cpp
    runtime/renderer/mesh_preview_tests.cpp
    runtime/renderer/light_tests.cpp
    runtime/renderer/lightmap_bake_tests.cpp
    runtime/renderer/lod_tests.cpp
    runtime/renderer/occlusion_tests.cpp
    runtime/renderer/outline_tests.cpp
    runtime/renderer/pick_tests.cpp
    runtime/renderer/renderer_tests.cpp
    runtime/renderer/particles_tests.cpp
    runtime/renderer/reflections_tests.cpp
    runtime/renderer/scene_raytracing_tests.cpp
    runtime/renderer/temporal_tests.cpp
    runtime/renderer/terrain_tests.cpp
    runtime/renderer/grass_rings_tests.cpp
    runtime/renderer/water_waves_tests.cpp
    runtime/renderer/terrain_virtual_texture_tests.cpp
    runtime/renderer/gpu_shallow_water_tests.cpp
    runtime/renderer/shallow_water_tests.cpp
    runtime/renderer/foliage_tests.cpp
    runtime/renderer/ui_feature_tests.cpp
    runtime/renderer/view_constants_tests.cpp
    runtime/file_tests.cpp
    runtime/font_library_tests.cpp
    runtime/icons_tests.cpp
    runtime/image_tests.cpp
    runtime/language_catalog_tests.cpp
    runtime/rich_text_tests.cpp
    runtime/prefab_tests.cpp
    runtime/scene_file_tests.cpp
    runtime/secondary_animation_tests.cpp
    runtime/simulation_tests.cpp
    runtime/temp_folder_tests.cpp
    runtime/text_tests.cpp
    runtime/ui_background_tests.cpp
    runtime/ui_paint_cache_tests.cpp
    runtime/ui_layout_transition_tests.cpp
    runtime/ui_length_tests.cpp
    runtime/ui_text_style_tests.cpp
    runtime/ui_backdrop_tests.cpp
    runtime/ui_gradient_shadow_tests.cpp
    runtime/ui_sizing_tests.cpp
    runtime/ui_tests.cpp
    runtime/utf8_tests.cpp )
target_link_libraries( ne_runtime_tests PRIVATE ne_physics ne_terrain )   # app::physics_module のテスト(物理のコンポーネント)、地形
target_sources( ne_runtime_tests PRIVATE FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/runtime" FILES runtime/renderer/renderer_fixture.h )
# 文字のテストはテストのアセットのフォント(Noto Sans JP)と、HarfBuzz に付いているテスト用の小さなフォントを使う
# プロジェクトの雛形のシーン(tools/project/templates/game)が読めることも確認する
target_compile_definitions( ne_runtime_tests PRIVATE NE_TEST_ASSETS="${NE_TEST_ASSETS_DIR}"
                                                     NE_TEST_HARFBUZZ_FONTS="${NE_HARFBUZZ_DIR}/test/api/fonts"
                                                     NE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}" )

if( NE_BUILD_TOOLS )   # エディタは ne_cook を使う
    ne_add_test( ne_editor_tests
        editor/assets_panel_tests.cpp
        editor/build_log_tests.cpp
        editor/confirm_dialog_tests.cpp
        editor/console_panel_tests.cpp
        editor/ddgi_save_tests.cpp
        editor/document_manager_tests.cpp
        editor/edit_history_tests.cpp
        editor/editor_app_tests.cpp
        editor/editor_camera_tests.cpp
        editor/editor_shell_tests.cpp
        editor/hierarchy_panel_tests.cpp
        editor/input_document_tests.cpp
        editor/runtime_settings_document_tests.cpp
        editor/sound_document_tests.cpp
        editor/strings_document_tests.cpp
        editor/inspector_panel_tests.cpp
        editor/material_slots_tests.cpp
        editor/editor_commands_tests.cpp
        editor/editor_style_sheets_tests.cpp
        editor/editor_project_tests.cpp
        editor/asset_reference_index_tests.cpp
        editor/marquee_select_tests.cpp
        editor/new_asset_tests.cpp
        editor/asset_catalog_tests.cpp
        editor/asset_history_tests.cpp
        editor/asset_cooker_tests.cpp
        editor/asset_import_tests.cpp
        editor/material_document_tests.cpp
        editor/material_preview_view_tests.cpp
        editor/mesh_document_tests.cpp
        editor/nss_source_tests.cpp
        editor/text_file_document_tests.cpp
        editor/meta_settings_document_tests.cpp
        editor/editor_parts_tests.cpp
        editor/nui_source_tests.cpp
        editor/pipeline_document_tests.cpp
        editor/pipeline_outline_tests.cpp
        editor/pipeline_timeline_tests.cpp
        editor/timeline_view_tests.cpp
        editor/ui_layout_document_tests.cpp
        editor/redraw_tests.cpp
        editor/source_reloader_tests.cpp
        editor/play_session_tests.cpp
        editor/scene_document_tests.cpp
        editor/scene_modules_tests.cpp
        editor/scene_overlay_tests.cpp
        editor/gizmo_tests.cpp
        editor/environment_capture_tool_tests.cpp
        editor/lightmap_tool_tests.cpp
        editor/nav_tool_tests.cpp
        editor/selection_picker_tests.cpp
        editor/text_catalog_tests.cpp
        editor/undo_history_tests.cpp
        editor/user_settings_tests.cpp
        editor/view_focus_tests.cpp
        support/editor_host_fixture.cpp )   # エディタのタブのテストの土台(ne_editor を使うので、ne_test_support には入れない)
    target_sources( ne_editor_tests PRIVATE FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES support/editor_host_fixture.h editor/pipeline_fixture.h )
    target_link_libraries( ne_editor_tests PRIVATE ne_editor ne_nav ne_physics ne_cook )   # ne_cook: エディタのヘッダーが読む cook のヘッダー(mesh_settings.h、sound_import.h)
    # ランチャーのテキストの表と出力の行(ランチャーは Windows でだけビルドするので、UI を使わない部分だけをここで確認する)
    target_sources( ne_editor_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/launcher/launcher_texts.cpp" "${PROJECT_SOURCE_DIR}/tools/launcher/build_log.cpp" )
    target_include_directories( ne_editor_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/launcher" )
    target_compile_definitions( ne_editor_tests PRIVATE NE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}" )
endif()

ne_add_test( ne_physics_tests
    physics/physics_world_tests.cpp )
target_link_libraries( ne_physics_tests PRIVATE ne_physics )

ne_add_test( ne_nav_tests
    nav/nav_tests.cpp
    nav/orca_tests.cpp )
target_link_libraries( ne_nav_tests PRIVATE ne_nav ne_physics )

if( NE_BUILD_TOOLS )
    ne_add_test( ne_cook_tests
        cook/cook_tests.cpp
        cook/source_types_tests.cpp
        cook/environment_tests.cpp
        cook/fbx_tests.cpp
        cook/gpu_environment_baker_tests.cpp
        cook/mesh_builder_tests.cpp
        cook/mesh_settings_tests.cpp
        cook/model_folder_tests.cpp
        cook/model_mesh_tests.cpp
        cook/runtime_settings_tests.cpp
        cook/texture_builder_tests.cpp )
    target_link_libraries( ne_cook_tests PRIVATE ne_cook ne_cook_gpu ne_nav ne_texture_codecs ne_stb ne_tinyexr )
    target_include_directories( ne_cook_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/cook/src" )
    target_compile_definitions( ne_cook_tests PRIVATE NE_TEST_ASSETS="${NE_TEST_ASSETS_DIR}"
                                                      NE_TEST_COOK_DATA="${CMAKE_CURRENT_SOURCE_DIR}/cook/data"
                                                      NE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}" )

    ne_add_test( ne_project_tests project/project_tests.cpp )
    target_link_libraries( ne_project_tests PRIVATE ne_project )
    target_compile_definitions( ne_project_tests PRIVATE NE_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}" )

    # ランチャーのページ(ランチャーは Windows でだけビルドするので、外枠を使わない部分をここで確認する)
    set( NE_LAUNCHER_DIR "${PROJECT_SOURCE_DIR}/tools/launcher" )
    ne_add_test( ne_launcher_tests
        launcher/launcher_pages_tests.cpp
        "${NE_LAUNCHER_DIR}/build_log.cpp"
        "${NE_LAUNCHER_DIR}/build_output.cpp"
        "${NE_LAUNCHER_DIR}/create_page.cpp"
        "${NE_LAUNCHER_DIR}/language_picker.cpp"
        "${NE_LAUNCHER_DIR}/launcher_style.cpp"
        "${NE_LAUNCHER_DIR}/launcher_texts.cpp"
        "${NE_LAUNCHER_DIR}/launcher_view.cpp"
        "${NE_LAUNCHER_DIR}/projects_page.cpp"
        "${NE_LAUNCHER_DIR}/settings_page.cpp" )
    target_link_libraries( ne_launcher_tests PRIVATE ne_editor ne_project )
    target_compile_definitions( ne_launcher_tests PRIVATE NE_TEST_ASSETS="${NE_TEST_ASSETS_DIR}" )   # 字の幅を測るフォント
    target_include_directories( ne_launcher_tests PRIVATE "${NE_LAUNCHER_DIR}" )
endif()

# 速さの計測(bench/bench.h)。直す前と後を数字で比べるときだけビルドする(-DNE_BUILD_BENCHES=ON)。遅いので ctest には入れない:
#   ne_bench [名前の一部 ...] [--iterations N] [--warmup N] [--save file] [--compare file] [--list]
# 基準の数字は bench/baseline.txt(Release)。描画は tests/runtime/renderer/renderer_fixture.h を使う
option( NE_BUILD_BENCHES "速さの計測 ne_bench をビルドする(tests/bench/)" OFF )
if( NE_BUILD_BENCHES )
    add_executable( ne_bench
        bench/bench.cpp
        bench/bench.h
        bench/bench_allocations.cpp
        bench/bench_fonts.cpp
        bench/bench_fonts.h
        bench/render_benches.cpp
        bench/ui_benches.cpp )
    target_link_libraries( ne_bench PRIVATE ne_test_support )
    add_dependencies( ne_bench ne_test_assets )
    target_include_directories( ne_bench PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" "${CMAKE_CURRENT_SOURCE_DIR}/runtime" )
    target_compile_definitions( ne_bench PRIVATE NE_TEST_ASSETS="${NE_TEST_ASSETS_DIR}" )   # フォント
    if( NE_BUILD_TOOLS )   # エディタの計測(ne_editor は ne_cook を使う)
        target_sources( ne_bench PRIVATE bench/editor_benches.cpp support/editor_host_fixture.cpp )
        target_link_libraries( ne_bench PRIVATE ne_editor ne_cook )
    endif()
    ne_engine_code( ne_bench )
    set_target_properties( ne_bench PROPERTIES FOLDER "tests" )
endif()

# CMake の関数のテスト(cmake -P)
add_test( NAME ne_cmake_collect_assets
          COMMAND "${CMAKE_COMMAND}" -DNE_SOURCE_DIR=${PROJECT_SOURCE_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/collect_assets_test.cmake" )
add_test( NAME ne_cmake_editor_project
          COMMAND "${CMAKE_COMMAND}" -DNE_SOURCE_DIR=${PROJECT_SOURCE_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/editor_project_test.cmake" )
add_test( NAME ne_cmake_path_encoding
          COMMAND "${CMAKE_COMMAND}" -DNE_SOURCE_DIR=${PROJECT_SOURCE_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/path_encoding_test.cmake" )

# GPU の結果を確認するテスト(Windows・D3D12。偽の rhi ではなく ne をリンクする)。
# GPU を使えなければ main(gpu/gpu_main.cpp)が GPU の組を飛ばし、終わりのコード 77 で ctest に Skipped と出す
if( NE_FULL_BUILD AND NE_BUILD_TOOLS )
    add_executable( ne_gpu_tests gpu/gpu_main.cpp gpu/gpu_device.cpp gpu/environment_bake_tests.cpp gpu/device_thread_tests.cpp gpu/native_device_tests.cpp gpu/shallow_water_gpu_tests.cpp )
    target_link_libraries( ne_gpu_tests PRIVATE ne ne_terrain ne_cook_gpu ne_doctest ne_bcdec ne_glm )
    target_include_directories( ne_gpu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" )   # support/read_file.h
    target_compile_definitions( ne_gpu_tests PRIVATE NE_TEST_BRDF_LUT="${PROJECT_SOURCE_DIR}/engine/data/brdf_lut.bin" )
    ne_engine_code( ne_gpu_tests )
    ne_deploy_runtime( ne_gpu_tests )
    set_target_properties( ne_gpu_tests PROPERTIES FOLDER "tests" )
    add_test( NAME ne_gpu_tests COMMAND ne_gpu_tests WORKING_DIRECTORY "$<TARGET_FILE_DIR:ne_gpu_tests>" )
    set_tests_properties( ne_gpu_tests PROPERTIES SKIP_RETURN_CODE 77 )
endif()
