# ---------------------------------------------------------------------------
# ne_core: OS や GPU に依存しない基盤(エンジンと ne_cook の両方が使う)
# ---------------------------------------------------------------------------
add_library( ne_core STATIC
    src/asset/asset_database.cpp
    src/asset/asset_references.cpp
    src/asset/gltf_references.cpp
    src/asset/material_file.cpp
    src/asset/mesh_data.cpp
    src/asset/shading_models.cpp
    src/asset/meta_file.cpp
    src/asset/radiance_hdr.cpp
    src/asset/runtime_settings_file.cpp
    src/asset/source_types.cpp
    src/core/file.cpp
    src/core/guid.cpp
    src/core/image.cpp
    src/core/language.cpp
    src/core/language_catalog.cpp
    src/core/log.cpp
    src/core/reflect.cpp
    src/core/result.cpp
    src/core/utf8.cpp
)
target_sources( ne_core
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/asset/animation_file.h
        include/ne/asset/animation_format.h
        include/ne/asset/asset.h
        include/ne/asset/asset_database.h
        include/ne/asset/asset_references.h
        include/ne/asset/ddgi_file.h
        include/ne/asset/ddgi_format.h
        include/ne/asset/extensions.h
        include/ne/asset/irradiance_volume_file.h
        include/ne/asset/irradiance_volume_format.h
        include/ne/asset/gltf_references.h
        include/ne/asset/material_file.h
        include/ne/asset/shading_models.h
        include/ne/asset/memory_assets.h
        include/ne/asset/meta_file.h
        include/ne/asset/runtime_settings_file.h
        include/ne/asset/radiance_hdr.h
        include/ne/asset/source_types.h
        include/ne/asset/chunk_file.h
        include/ne/asset/environment_file.h
        include/ne/asset/brdf_lut_format.h
        include/ne/asset/environment_format.h
        include/ne/asset/lightmap_file.h
        include/ne/asset/lightmap_format.h
        include/ne/asset/font_format.h
        include/ne/asset/mesh_data.h
        include/ne/asset/mesh_file.h
        include/ne/asset/mesh_format.h
        include/ne/asset/skeleton_file.h
        include/ne/asset/skeleton_format.h
        include/ne/asset/sound_file.h
        include/ne/asset/sound_format.h
        include/ne/asset/texture_file.h
        include/ne/asset/texture_format.h
        include/ne/core/ascii.h
        include/ne/core/assert.h
        include/ne/core/engine_component.h
        include/ne/core/file.h
        include/ne/core/frame_arena.h
        include/ne/core/function_ref.h
        include/ne/core/guid.h
        include/ne/core/handle.h
        include/ne/core/hash.h
        include/ne/core/image.h
        include/ne/core/key_value.h
        include/ne/core/language.h
        include/ne/core/language_catalog.h
        include/ne/core/log.h
        include/ne/core/math.h
        include/ne/core/overloaded.h
        include/ne/core/pool.h
        include/ne/core/reflect.h
        include/ne/core/result.h
        include/ne/core/string_map.h
        include/ne/core/types.h
        include/ne/core/utf8.h )

target_link_libraries( ne_core PUBLIC ne_public_options ne_glm $<$<PLATFORM_ID:Windows>:ole32> PRIVATE ne_yyjson )   # yyjson: .gltf の参照(gltf_references)
# 言語とフォントの表(cmake/ne_languages.cmake から生成。language_catalog.cpp だけが読む)
ne_write_language_catalog( "${CMAKE_CURRENT_BINARY_DIR}/generated/ne/core/language_catalog_data.inc" )
target_include_directories( ne_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" )
ne_engine_code( ne_core )
set_target_properties( ne_core PROPERTIES FOLDER "engine" )

# ---------------------------------------------------------------------------
# エンジン本体のうち、rhi・platform の実装と OS(Win32)に依存しない部分は、モジュールごとのライブラリに分ける。
# ゲームは使うものだけをリンクする(リンクしないモジュールのヘッダーは読めないので、使えばビルドのエラーになる)。
#   ne_base ← ne_scene ← ne_render ← ne_ui ← ne_app
#                     ↖ ne_anim、ne_audio、ne_physics、ne_nav(アプリを知らない。モジュールの形でつなぐのは ne_app。ne_app は ne_anim・ne_audio・ne_nav・ne_physics・ne_terrain を PRIVATE でリンクする)
#                     ↖ ne_terrain(ne_render の上。描画の機能も持つ)
# ne はこれに rhi と platform(と音のデバイス)の実装を加えたもの。テストは代わりに偽の rhi と platform を加える(tests/support)
# ---------------------------------------------------------------------------
# ne_base: OS とスレッドを抽象にした土台。ここに置くのは、上のレイヤーが使う宣言と、OS に依存しない小さな実装だけ:
#   ジョブ(job.h。enkiTS)、platform の宣言(platform.h・window.h・gamepad.h・clipboard.h・title_bar.h と、入力の型 input.h)、
#   アセットの読み込みの土台(asset_loader.h。ジョブでファイルを読むので ne_core には置かない)と、ファイルから読むアセットの
#   置き場(file_assets.h)。platform の実装は ne(Win32)か、テストの偽物(tests/support)
add_library( ne_base STATIC
    src/job/job.cpp
    src/platform/input.cpp
    src/platform/input_map.cpp
)
target_sources( ne_base
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/asset/asset_loader.h
        include/ne/asset/file_assets.h
        include/ne/job/job.h
        include/ne/platform/clipboard.h
        include/ne/platform/file_dialog.h
        include/ne/platform/gamepad.h
        include/ne/platform/input.h
        include/ne/platform/input_map.h
        include/ne/platform/platform.h
        include/ne/platform/title_bar.h
        include/ne/platform/window.h )
target_link_libraries( ne_base
    PUBLIC  ne_core
    PRIVATE ne_enkits )
ne_engine_code( ne_base )
set_target_properties( ne_base PROPERTIES FOLDER "engine" )

# ne_scene: シーン(ECS のコンポーネント、親子、差分、シーンのファイル、プレハブ、フレームのステージ、デバッグ描画の線)
add_library( ne_scene STATIC
    src/scene/camera.cpp
    src/scene/component_registry.cpp
    src/scene/debug_draw.cpp
    src/scene/frame_schedule.cpp
    src/scene/hierarchy.cpp
    src/scene/prefab.cpp
    src/scene/prefab_diff.cpp
    src/scene/scene.cpp
    src/scene/scene_file_load.cpp
    src/scene/entity_state.cpp
    src/scene/scene_file_save.cpp
    src/scene/scene_json.cpp
    src/scene/simulation.cpp
)
target_sources( ne_scene
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/scene/camera.h
        include/ne/scene/component_changes.h
        include/ne/scene/component_key.h
        include/ne/scene/component_registry.h
        include/ne/scene/components.h
        include/ne/scene/debug_draw.h
        include/ne/scene/entity_set.h
        include/ne/scene/frame_schedule.h
        include/ne/scene/hierarchy.h
        include/ne/scene/prefab.h
        include/ne/scene/scene.h
        include/ne/scene/entity_state.h
        include/ne/scene/scene_file.h
        include/ne/scene/simulation.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/scene/component_access.h
        src/scene/prefab_tree.h
        src/scene/scene_json.h )
target_link_libraries( ne_scene
    PUBLIC  ne_base ne_entt
    PRIVATE ne_yyjson )
ne_engine_code( ne_scene )
set_target_properties( ne_scene PROPERTIES FOLDER "engine" )

# ne_render: 描画(rhi の公開の型、レンダーグラフ、レンダーパイプライン、組み込みの描画の機能、常駐描画シーン、アセット)。
# rhi の実装は ne(D3D12)か、テストの偽物
add_library( ne_render STATIC
    src/render/blackboard.cpp
    src/render/builtin_features.cpp
    src/render/ddgi.cpp
    src/render/ddgi/bake_job.cpp
    src/render/ddgi/brick_cache.cpp
    src/render/ddgi/brick_scheduler.cpp
    src/render/ddgi/brick_stream.cpp
    src/render/ddgi/index_layout.cpp
    src/render/ddgi/planner.cpp
    src/render/ddgi/static_index.cpp
    src/render/ddgi/volume_state.cpp
    src/render/deformer.cpp
    src/render/depth_of_field.cpp
    src/render/atmosphere.cpp
    src/render/environment.cpp
    src/render/environment_bake.cpp
    src/render/environment_capture.cpp
    src/render/features/atmosphere.cpp
    src/render/features/bake_lighting.cpp
    src/render/features/background.cpp
    src/render/features/ddgi_bake_passes.cpp
    src/render/features/ddgi_buffers.cpp
    src/render/features/ddgi_readback.cpp
    src/render/features/ddgi_shadow.cpp
    src/render/features/ddgi_statics.cpp
    src/render/features/ddgi.cpp
    src/render/features/environment_background.cpp
    src/render/features/environment_capture.cpp
    src/render/features/bloom.cpp
    src/render/features/class_pipelines.cpp
    src/render/features/compose.cpp
    src/render/features/debug_draw.cpp
    src/render/features/debug_view.cpp
    src/render/features/depth_of_field.cpp
    src/render/features/exposure.cpp
    src/render/features/gbuffer.cpp
    src/render/features/gtao.cpp
    src/render/features/irradiance_volume.cpp
    src/render/features/light_clusters.cpp
    src/render/features/lighting.cpp
    src/render/features/lighting_common.cpp
    src/render/features/lightmaps.cpp
    src/render/features/particles.cpp
    src/render/features/reflections.cpp
    src/render/features/forward.cpp
    src/render/features/material_preview.cpp
    src/render/features/mesh_preview.cpp
    src/render/features/local_shadows.cpp
    src/render/features/motion_blur.cpp
    src/render/features/outline.cpp
    src/render/features/output.cpp
    src/render/features/pick.cpp
    src/render/features/scene_raytracing.cpp
    src/render/features/scene_upload.cpp
    src/render/features/shadow_casters.cpp
    src/render/features/shadows.cpp
    src/render/features/sky_environment.cpp
    src/render/features/taa.cpp
    src/render/features/tonemap.cpp
    src/render/gpu_mesh.cpp
    src/render/gpu_scene.cpp
    src/render/gpu_texture.cpp
    src/render/indirect_renderer.cpp
    src/render/irradiance_volume.cpp
    src/render/lightmap_atlas.cpp
    src/render/lightmaps.cpp
    src/render/lightmaps/bake_job.cpp
    src/render/local_shadows.cpp
    src/render/lod_states.cpp
    src/render/material_assets.cpp
    src/render/mesh_assets.cpp
    src/render/mesh_table.cpp
    src/render/parameter.cpp
    src/render/render_feature.cpp
    src/render/depth_pyramid.cpp
    src/render/render_graph.cpp
    src/render/render_graph_builder.cpp
    src/render/render_graph_compile.cpp
    src/render/render_graph_executor.cpp
    src/render/render_graph_plan.cpp
    src/render/render_graph_pool.cpp
    src/render/render_pipeline.cpp
    src/render/render_pipeline_desc.cpp
    src/render/renderer.cpp
    src/render/particle_system.cpp
    src/render/scene_raytracing.cpp
    src/render/shadow_cascades.cpp
    src/render/shared_resources.cpp
    src/render/view_constants.cpp
)
target_sources( ne_render
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/render/blackboard.h
        include/ne/render/builtin_features.h
        include/ne/render/ddgi_planner.h
        include/ne/render/ddgi.h
        include/ne/render/depth_of_field.h
        include/ne/render/depth_pyramid.h
        include/ne/render/atmosphere.h
        include/ne/render/environment.h
        include/ne/render/environment_bake.h
        include/ne/render/environment_capture.h
        include/ne/render/environment_light.h
        include/ne/render/gpu_mesh.h
        include/ne/render/gpu_scene.h
        include/ne/render/gpu_texture.h
        include/ne/render/indirect_renderer.h
        include/ne/render/irradiance_volume.h
        include/ne/render/lightmap_atlas.h
        include/ne/render/lightmaps.h
        include/ne/render/local_lights.h
        include/ne/render/local_shadows.h
        include/ne/render/material_assets.h
        include/ne/render/material_preview.h
        include/ne/render/mesh_preview.h
        include/ne/render/mesh_assets.h
        include/ne/render/outline.h
        include/ne/render/parameter.h
        include/ne/render/picking.h
        include/ne/render/render_feature.h
        include/ne/render/render_graph.h
        include/ne/render/render_pipeline.h
        include/ne/render/render_target.h
        include/ne/render/renderer.h
        include/ne/render/particles.h
        include/ne/render/scene_raytracing.h
        include/ne/render/shadow_cascades.h
        include/ne/render/shared_resources.h
        include/ne/render/slots.h
        include/ne/render/view_constants.h
        include/ne/rhi/command_context.h
        include/ne/rhi/device.h
        include/ne/rhi/swap_chain.h
        include/ne/rhi/types.h
        include/ne/rhi/unique_handle.h
    # C++ とシェーダーが共有する定義(.h は両方が読む。ユーザーのシェーダーと C++ の共有にも使う)
    PUBLIC FILE_SET interop TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/shaders" FILES
        shaders/interop/atmosphere_passes.h
        shaders/interop/bake_lighting.h
        shaders/interop/bloom.h
        shaders/interop/ddgi.h
        shaders/interop/ui_backdrop.h
        shaders/interop/compose.h
        shaders/interop/debug_draw.h
        shaders/interop/debug_view.h
        shaders/interop/depth_of_field.h
        shaders/interop/depth_pyramid.h
        shaders/interop/environment_background.h
        shaders/interop/environment_capture.h
        shaders/interop/exposure.h
        shaders/interop/gbuffer.h
        shaders/interop/gtao.h
        shaders/interop/instance_cull.h
        shaders/interop/light_clusters.h
        shaders/interop/lightmaps.h
        shaders/interop/lighting.h
        shaders/interop/forward.h
        shaders/interop/material_preview.h
        shaders/interop/mesh_preview.h
        shaders/interop/local_shadow.h
        shaders/interop/motion_blur.h
        shaders/interop/outline.h
        shaders/interop/output.h
        shaders/interop/pick.h
        shaders/interop/raytrace_debug.h
        shaders/interop/particles.h
        shaders/interop/reflections.h
        shaders/interop/shadow.h
        shaders/interop/taa.h
        shaders/interop/tonemap.h
        shaders/ne/interop/atmosphere.h
        shaders/ne/interop/ddgi.h
        shaders/ne/interop/deform.h
        shaders/ne/interop/bc6h.h
        shaders/ne/interop/draw.h
        shaders/ne/interop/environment.h
        shaders/ne/interop/exposure_state.h
        shaders/ne/interop/gpu_scene.h
        shaders/ne/interop/irradiance_volume.h
        shaders/ne/interop/light_clusters.h
        shaders/ne/interop/local_shadows.h
        shaders/ne/interop/material.h
        shaders/ne/interop/mesh.h
        shaders/ne/interop/occlusion.h
        shaders/ne/interop/octahedral.h
        shaders/ne/interop/raytracing.h
        shaders/ne/interop/sampling.h
        shaders/ne/interop/screen_trace.h
        shaders/ne/interop/sh.h
        shaders/ne/interop/shadow_cascades.h
        shaders/ne/interop/types.h
        shaders/ne/interop/nine_slice.h
        shaders/ne/interop/ui.h
        shaders/ne/interop/ui_gradient.h
        shaders/ne/interop/ui_shapes.h
        shaders/ne/interop/view.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/render/ddgi/bake_job.h
        src/render/ddgi/bake_schedule.h
        src/render/ddgi/brick_cache.h
        src/render/ddgi/brick_scheduler.h
        src/render/ddgi/brick_stream.h
        src/render/ddgi/common.h
        src/render/ddgi/index_layout.h
        src/render/ddgi/slot_allocator.h
        src/render/ddgi/static_index.h
        src/render/ddgi/volume_state.h
        src/render/deformer.h
        src/render/features/builtin.h
        src/render/features/class_pipelines.h
        src/render/features/common.h
        src/render/features/bake_lighting.h
        src/render/features/ddgi_bake_passes.h
        src/render/features/ddgi_buffers.h
        src/render/features/ddgi_readback.h
        src/render/features/ddgi_shadow.h
        src/render/features/ddgi_statics.h
        src/render/features/shadow_casters.h
        src/render/features/sky_environment.h
        src/render/gpu_buffers.h
        src/render/lod_states.h
        src/render/mesh_table.h
        src/render/lightmaps/bake_job.h
        src/render/render_graph_impl.h )
target_link_libraries( ne_render
    PUBLIC  ne_scene )
ne_engine_code( ne_render )
set_target_properties( ne_render PROPERTIES FOLDER "engine" )

# ne_ui: UI(描画リスト、文字、immediate UI、ドキュメント UI、3D 空間の UI、描画の機能 ne.ui)
add_library( ne_ui STATIC
    src/ui/animated_value.cpp
    src/ui/bezier.cpp
    src/ui/context_menu.cpp
    src/ui/document.cpp
    src/ui/document_motion.cpp
    src/ui/document_paint.cpp
    src/ui/dock_layout.cpp
    src/ui/dock_space.cpp
    src/ui/document_style.cpp
    src/ui/draw_list.cpp
    src/ui/font.cpp
    src/ui/font_library.cpp
    src/ui/icons.cpp
    src/ui/immediate.cpp
    src/ui/immediate_menus.cpp
    src/ui/immediate_plots.cpp
    src/ui/immediate_widgets.cpp
    src/ui/interaction.cpp
    src/ui/interaction_focus.cpp
    src/ui/interaction_pointer.cpp
    src/ui/interaction_scroll.cpp
    src/ui/layout.cpp
    src/ui/layout_flex.cpp
    src/ui/layout_grid.cpp
    src/ui/markup.cpp
    src/ui/markup_text.cpp
    src/ui/markup_widgets.cpp
    src/ui/menu_bar.cpp
    src/ui/plot.cpp
    src/ui/rich_text.cpp
    src/ui/style_background_declarations.cpp
    src/ui/style_box_declarations.cpp
    src/ui/style_declarations.cpp
    src/ui/style_diagnosis.cpp
    src/ui/style_layout_declarations.cpp
    src/ui/style_motion_declarations.cpp
    src/ui/style_text_declarations.cpp
    src/ui/style_sheet.cpp
    src/ui/string_table.cpp
    src/ui/localization.cpp
    src/ui/style_sheet_parser.cpp
    src/ui/style_values.cpp
    src/ui/split_view.cpp
    src/ui/text_field.cpp
    src/ui/confirm_dialog.cpp
    src/ui/tooltip.cpp
    src/ui/widgets.cpp
    src/ui/text_layout.cpp
    src/ui/text_system.cpp
    src/ui/title_bar.cpp
    src/ui/ui_backdrop.cpp
    src/ui/ui_feature.cpp
    src/ui/ui_root.cpp
    src/ui/virtual_grid.cpp
    src/ui/virtual_list.cpp
    src/ui/virtual_slots.cpp
    src/ui/world_panel.cpp
    src/ui/world_ui.cpp
)
target_sources( ne_ui
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/ui/bezier.h
        include/ne/ui/context_menu.h
        include/ne/ui/dock.h
        include/ne/ui/document.h
        include/ne/ui/draw_list.h
        include/ne/ui/font.h
        include/ne/ui/font_library.h
        include/ne/ui/icons.h
        include/ne/ui/immediate.h
        include/ne/ui/interaction.h
        include/ne/ui/menu_bar.h
        include/ne/ui/plot.h
        include/ne/ui/render_feature.h
        include/ne/ui/repeat_timer.h
        include/ne/ui/style.h
        include/ne/ui/style_sheet.h
        include/ne/ui/string_table.h
        include/ne/ui/localization.h
        include/ne/ui/text.h
        include/ne/ui/split_view.h
        include/ne/ui/text_field.h
        include/ne/ui/confirm_dialog.h
        include/ne/ui/tooltip.h
        include/ne/ui/widgets.h
        include/ne/ui/ui_root.h
        include/ne/ui/world_panel.h
        include/ne/ui/virtual_slots.h
        include/ne/ui/world_ui.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/ui/document_nodes.h
        src/ui/harfbuzz.h
        src/ui/immediate_parts.h
        src/ui/interaction_parts.h
        src/ui/layout_engine.h
        src/ui/style_parsing.h )
target_link_libraries( ne_ui
    PUBLIC  ne_render
    PRIVATE ne_harfbuzz )
ne_engine_code( ne_ui )
set_target_properties( ne_ui PROPERTIES FOLDER "engine" )

# ne_app: アプリの骨組み(runtime、app::run()、モジュール(環境光・DDGI・アニメーション・音・物理・ナビゲーション)、入力の振り分け、標準のパイプライン)
add_library( ne_app STATIC
    src/app/animation_module.cpp
    src/app/application.cpp
    src/app/audio_module.cpp
    src/app/camera_input.cpp
    src/app/ddgi_module.cpp
    src/app/irradiance_volume_module.cpp
    src/app/environment_module.cpp
    src/app/particle_module.cpp
    src/app/frame_pipeline.cpp
    src/app/game_input.cpp
    src/app/gpu_measurement.cpp
    src/app/gpu_work.cpp
    src/app/gpu_work_frames.h
    src/app/gpu_measurement.h
    src/app/pipeline_control.cpp
    src/app/pipeline_control.h
    src/app/input_focus.cpp
    src/app/lightmap_module.cpp
    src/app/nav_module.cpp
    src/app/physics_module.cpp
    src/app/pipeline_file.cpp
    src/app/lighting.cpp
    src/app/runtime.cpp
    src/app/runtime_settings.cpp
    src/app/standard_pipeline.cpp
    src/app/sub_windows.cpp
    src/app/scene_loading.cpp
    src/app/terrain_module.cpp
    src/app/foliage_module.cpp
    src/app/ui_font_faces.cpp
    src/app/ui_fonts.cpp
    src/app/ui_images.cpp
    src/app/ui_screen.cpp
    src/app/ui_strings.cpp
    src/app/view_target.cpp
)
target_sources( ne_app
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/app/animation_module.h
        include/ne/app/application.h
        include/ne/app/asset_reloader.h
        include/ne/app/audio_module.h
        include/ne/app/camera_input.h
        include/ne/app/ddgi_module.h
        include/ne/app/irradiance_volume_module.h
        include/ne/app/environment_module.h
        include/ne/app/particle_module.h
        include/ne/app/frame_pipeline.h
        include/ne/app/game_input.h
        include/ne/app/gpu_work.h
        include/ne/app/input_focus.h
        include/ne/app/lightmap_module.h
        include/ne/app/nav_module.h
        include/ne/app/physics_module.h
        include/ne/app/pipeline_file.h
        include/ne/app/lighting.h
        include/ne/app/runtime.h
        include/ne/app/runtime_settings.h
        include/ne/app/runtime_module.h
        include/ne/app/scene_loading.h
        include/ne/app/standard_pipeline.h
        include/ne/app/sub_windows.h
        include/ne/app/terrain_module.h
        include/ne/app/foliage_module.h
        include/ne/app/ui_font_faces.h
        include/ne/app/ui_fonts.h
        include/ne/app/ui_images.h
        include/ne/app/ui_screen.h
        include/ne/app/ui_strings.h
        include/ne/app/view_target.h )
target_link_libraries( ne_app
    PUBLIC  ne_ui
    PRIVATE ne_anim ne_audio ne_nav ne_physics ne_terrain )   # app::animation_module・audio_module・nav_module・physics_module・terrain_module だけが使う(anim・audio・nav・physics・terrain のヘッダーは、それをリンクしたゲームだけが読める)
ne_engine_code( ne_app )
set_target_properties( ne_app PROPERTIES FOLDER "engine" )

# ne_anim: アニメーション(スケルトンとクリップ、animator、揺れもの、ジョイントアタッチメント)。アプリを知らない(モジュールは ne_app の app::animation_module)
add_library( ne_anim STATIC
    src/anim/animation_world.cpp
    src/anim/clip.cpp
    src/anim/components.cpp
    src/anim/deformations.cpp
    src/anim/joint_attachments.cpp
    src/anim/skeleton.cpp
    src/anim/spring_bones.cpp
)
target_sources( ne_anim
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/anim/animation_world.h
        include/ne/anim/clip.h
        include/ne/anim/components.h
        include/ne/anim/deformations.h
        include/ne/anim/joint_attachments.h
        include/ne/anim/skeleton.h
        include/ne/anim/spring_bones.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/anim/component_registration.h
        src/anim/pose_access.h )
target_link_libraries( ne_anim
    PUBLIC  ne_scene )
ne_engine_code( ne_anim )
set_target_properties( ne_anim PROPERTIES FOLDER "engine" )

# ne_audio: 音(音のアセット、audio_world、3D の音)。アプリを知らない(モジュールは ne_app の app::audio_module)。デバイスの実装(XAudio2)は ne
add_library( ne_audio STATIC
    src/audio/audio_world.cpp
    src/audio/components.cpp
    src/audio/music_player.cpp
    src/audio/null_audio_device.cpp
    src/audio/sound.cpp
    src/audio/sound_stream.cpp
    src/audio/spatial.cpp
)
target_sources( ne_audio
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/audio/audio_device.h
        include/ne/audio/audio_world.h
        include/ne/audio/components.h
        include/ne/audio/music_player.h
        include/ne/audio/sound.h
        include/ne/audio/sound_stream.h
        include/ne/audio/spatial.h )
target_link_libraries( ne_audio
    PUBLIC  ne_scene
    PRIVATE ne_stb_vorbis )
ne_engine_code( ne_audio )
set_target_properties( ne_audio PROPERTIES FOLDER "engine" )

# ---------------------------------------------------------------------------
# ne_physics: 物理(Jolt Physics)。OS と GPU に依存しないので、テストは Linux でも動く。
# Jolt は PRIVATE でリンクし、ヘッダーは src/physics だけが読む(Jolt の命令セットの指定 /arch:AVX2 などは、
# このライブラリの翻訳単位だけに付く)
# ---------------------------------------------------------------------------
add_library( ne_physics STATIC
    src/physics/body_motion.cpp
    src/physics/body_store.cpp
    src/physics/characters.cpp
    src/physics/components.cpp
    src/physics/contacts.cpp
    src/physics/debug_draw.cpp
    src/physics/context.cpp
    src/physics/jolt_system.cpp
    src/physics/parent_links.cpp
    src/physics/physics_world.cpp
    src/physics/sensors.cpp
    src/physics/world_step.cpp
)
target_sources( ne_physics
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/physics/collision.h
        include/ne/physics/components.h
        include/ne/physics/context.h
        include/ne/physics/debug_draw.h
        include/ne/physics/physics_world.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/physics/body_motion.h
        src/physics/body_store.h
        src/physics/characters.h
        src/physics/contacts.h
        src/physics/context_impl.h
        src/physics/jolt.h
        src/physics/jolt_system.h
        src/physics/layers.h
        src/physics/parent_links.h
        src/physics/sensors.h
        src/physics/states.h
        src/physics/world_impl.h )
target_link_libraries( ne_physics
    PUBLIC  ne_scene
    PRIVATE ne_jolt )
ne_engine_code( ne_physics )
# Jolt の参照カウント(Reference.h)は atomic_thread_fence を使う。GCC は ThreadSanitizer のビルドでこれを警告する
target_compile_options( ne_physics PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-tsan> )
set_target_properties( ne_physics PROPERTIES FOLDER "engine" )

# ne_nav: ナビゲーション(Recast で NavMesh のタイルを作り、Detour で道を探す)。OS と GPU に依存しない。
# - 群衆(nav::crowd。ORCA)、動く障害物(DetourTileCache で穴を開ける。nav::nav_world)。ストリーミングは後の段。シーンからの入力は静的なコライダー(ne_physics のコンポーネント)
add_library( ne_nav STATIC
    src/nav/baked_tiles.cpp
    src/nav/components.cpp
    src/nav/crowd.cpp
    src/nav/debug_draw.cpp
    src/nav/nav_builder.cpp
    src/nav/nav_mesh.cpp
    src/nav/nav_query.cpp
    src/nav/nav_world.cpp
    src/nav/obstacle_tiles.cpp
    src/nav/orca.cpp
    src/nav/scene_input.cpp
)
target_sources( ne_nav
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/nav/components.h
        include/ne/nav/crowd.h
        include/ne/nav/debug_draw.h
        include/ne/nav/nav_builder.h
        include/ne/nav/nav_format.h
        include/ne/nav/nav_mesh.h
        include/ne/nav/nav_query.h
        include/ne/nav/nav_types.h
        include/ne/nav/nav_world.h
        include/ne/nav/scene_input.h
    PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
        src/nav/detour.h
        src/nav/detour_links.h
        src/nav/nnav_tiles.h
        src/nav/orca.h
        src/nav/tile_cache.h )
target_link_libraries( ne_nav
    PUBLIC  ne_scene
    PRIVATE ne_physics ne_recast )
ne_engine_code( ne_nav )
set_target_properties( ne_nav PROPERTIES FOLDER "engine" )

# ne_terrain: 地形(ハイトマップ、CDLOD の LOD、描画の機能 ne.terrain・ne.terrain_shadows など)と植物(foliage。ne.foliage)。アプリを知らない(モジュールは ne_app の
# app::terrain_module)。描画の機能はゲームが terrain::register_features() で登録したときだけ入る
add_library( ne_terrain STATIC
    src/terrain/brush.cpp
    src/terrain/cell_paint.cpp
    src/terrain/far_layer.cpp
    src/terrain/foliage.cpp
    src/terrain/foliage_features.cpp
    src/terrain/gbuffer_targets.h
    src/terrain/overlay_constants.h
    src/terrain/gpu_terrain.cpp
    src/terrain/height_field.cpp
    src/terrain/lod_tree.cpp
    src/terrain/raycast.cpp
    src/terrain/render_features.cpp
    src/terrain/terrain_canopy_feature.cpp
    src/terrain/terrain_draw.cpp
    src/terrain/terrain_draw.h
    src/terrain/terrain_feature.cpp
    src/terrain/grass_rings.cpp
    src/terrain/grass_rings.h
    src/terrain/terrain_grass_feature.cpp
    src/terrain/terrain_water_feature.cpp
    src/terrain/terrain_waterfalls_feature.cpp
    src/terrain/gpu_shallow_water.cpp
    src/terrain/water_falls.cpp
    src/terrain/shallow_water.cpp
    src/terrain/water_simulation_feature.cpp
    src/terrain/water_tiles.cpp
    src/terrain/water_caustics.cpp
    src/terrain/water_caustics.h
    src/terrain/water_reflections.cpp
    src/terrain/virtual_texture.cpp
    src/terrain/water_reflections.h
    src/terrain/water_waves.cpp
    src/terrain/water_waves.h
    src/terrain/water_snapshot.cpp
    src/terrain/water_snapshot_reader.cpp
    src/terrain/water_snapshot_reader.h
)
target_sources( ne_terrain
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/terrain/brush.h
        include/ne/terrain/cell_paint.h
        include/ne/terrain/far_layer.h
        include/ne/terrain/foliage.h
        include/ne/terrain/gpu_terrain.h
        include/ne/terrain/height_field.h
        include/ne/terrain/lod_tree.h
        include/ne/terrain/material.h
        include/ne/terrain/raycast.h
        include/ne/terrain/render_features.h
        include/ne/terrain/gpu_shallow_water.h
        include/ne/terrain/shallow_water.h
        include/ne/terrain/water_tiles.h
    PUBLIC FILE_SET terrain_interop TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/shaders" FILES
        shaders/interop/shallow_water.h
        shaders/interop/terrain.h
        shaders/interop/height_trace.h
        shaders/interop/wave_range.h
        shaders/interop/water_reflections.h
        shaders/interop/foliage.h )
target_link_libraries( ne_terrain
    PUBLIC  ne_render )
ne_engine_code( ne_terrain )
set_target_properties( ne_terrain PROPERTIES FOLDER "engine" )

# ---------------------------------------------------------------------------
# ne_editor: ゲームを作るときだけ使うツール(エディタの画面 run_editor()、インスペクタ、ギズモ、クリックで選ぶ)。ランタイムに依存し、ランタイムからは依存されない。
# 出荷するゲームはリンクしない。OS と GPU に依存しないので、テストは Linux でも動く。
# 取り込んだアセットをその場で変換する(ne_cook。tools/cook)ので、NE_BUILD_TOOLS のときだけ作る
# ---------------------------------------------------------------------------
if( NE_BUILD_TOOLS )
    add_library( ne_editor STATIC
        src/editor/confirm_dialog.cpp
        src/editor/confirm_dialog.h
        src/editor/ddgi.cpp
        src/editor/shared_style_sheet.cpp
        src/editor/shared_style_sheet.h
        src/editor/document_kinds.cpp
        src/editor/document_kinds.h
        src/editor/document_support.cpp
        src/editor/document_support.h
        src/editor/document_manager.cpp
        src/editor/document_manager.h
        src/editor/edit_history.cpp
        src/editor/edit_history.h
        src/editor/editor_runtime_settings.cpp
        src/editor/editor_runtime_settings.h
        src/editor/editor_document.h
        src/editor/text_file_document.cpp
        src/editor/text_file_document.h
        src/editor/meta_settings_document.h
        src/editor/watched_file.cpp
        src/editor/watched_file.h
        src/editor/field_commit.h
        src/editor/editor_pipeline.cpp
        src/editor/editor_pipeline.h
        src/editor/editor_app.cpp
        src/editor/editor_assets.cpp
        src/editor/editor_assets.h
        src/editor/editor_command_table.cpp
        src/editor/editor_command_table.h
        src/editor/editor_documents.cpp
        src/editor/editor_documents.h
        src/editor/editor_ui.cpp
        src/editor/editor_ui.h
        src/editor/play_controller.cpp
        src/editor/play_controller.h
        src/editor/status_display.cpp
        src/editor/status_display.h
        src/editor/editor_command.h
        src/editor/editor_commands.cpp
        src/editor/editor_commands.h
        src/editor/editor_frame.h
        src/editor/editor_menu.cpp
        src/editor/editor_menu.h
        src/editor/status_bar.cpp
        src/editor/status_bar.h
        src/editor/feature_catalog.cpp
        src/editor/feature_catalog.h
        src/editor/feature_picker.cpp
        src/editor/feature_picker.h
        src/editor/game_viewport.cpp
        src/editor/game_viewport.h
        src/editor/scene_session.cpp
        src/editor/scene_session.h
        src/editor/pipeline_document.cpp
        src/editor/pipeline_document.h
        src/editor/pipeline_model.cpp
        src/editor/pipeline_model.h
        src/editor/pipeline_outline.cpp
        src/editor/pipeline_outline.h
        src/editor/outline_drag.cpp
        src/editor/outline_drag.h
        src/editor/pipeline_preview.cpp
        src/editor/pipeline_preview.h
        src/editor/pipeline_properties.cpp
        src/editor/pipeline_properties.h
        src/editor/pipeline_profile.cpp
        src/editor/pipeline_profile.h
        src/editor/pipeline_timeline.cpp
        src/editor/pipeline_timeline.h
        src/editor/timeline_view.cpp
        src/editor/timeline_view.h
        src/editor/input_document.cpp
        src/editor/input_document.h
        src/editor/audio_preview.cpp
        src/editor/audio_preview.h
        src/editor/sound_document.cpp
        src/editor/sound_document.h
        src/editor/sound_waveform.cpp
        src/editor/sound_waveform.h
        src/editor/new_asset.cpp
        src/editor/new_asset.h
        src/editor/ninput_source.cpp
        src/editor/ninput_source.h
        src/editor/nss_document.cpp
        src/editor/nss_document.h
        src/editor/ntxt_source.cpp
        src/editor/ntxt_source.h
        src/editor/strings_cell_editor.cpp
        src/editor/strings_cell_editor.h
        src/editor/strings_document.cpp
        src/editor/strings_document.h
        src/editor/strings_drafts.cpp
        src/editor/strings_drafts.h
        src/editor/strings_table.cpp
        src/editor/strings_table.h
        src/editor/strings_table_view.cpp
        src/editor/strings_table_view.h
        src/editor/strings_usage.cpp
        src/editor/strings_usage.h
        src/editor/nui_source.cpp
        src/editor/nui_source.h
        src/editor/nui_inspector.cpp
        src/editor/nui_inspector.h
        src/editor/nui_tree_view.cpp
        src/editor/nui_tree_view.h
        src/editor/ui_resize_handles.cpp
        src/editor/ui_resize_handles.h
        src/editor/ui_resize_session.cpp
        src/editor/ui_resize_session.h
        src/editor/nss_rule_view.cpp
        src/editor/nss_rule_view.h
        src/editor/nss_source.cpp
        src/editor/nss_source.h
        src/editor/source_reloader.cpp
        src/editor/source_reloader.h
        src/editor/style_cascade.cpp
        src/editor/style_cascade.h
        src/editor/ui_layout_document.cpp
        src/editor/ui_layout_document.h
        src/editor/ui_preview.cpp
        src/editor/ui_preview.h
        src/editor/pipeline_workspace.cpp
        src/editor/pipeline_workspace.h
        src/editor/profile_source.h
        src/editor/scene_tab.cpp
        src/editor/scene_tab.h
        src/editor/marquee_select.cpp
        src/editor/marquee_select.h
        src/editor/scene_viewport.cpp
        src/editor/scene_viewport.h
        src/editor/editor_fonts.cpp
        src/editor/gizmo.cpp
        src/editor/inspector_fields.cpp
        src/editor/inspector_fields.h
        src/editor/inspector_field_parts.h
        src/editor/inspector_value_fields.cpp
        src/editor/color_picker.cpp
        src/editor/color_picker.h
        src/editor/inspector_panel.cpp
        src/editor/asset_placement.cpp
        src/editor/panel_helpers.h
        src/editor/entity_label.h
        src/editor/prefab_marks.cpp
        src/editor/environment_capture_tool.cpp
        src/editor/environment_capture_tool.h
        src/editor/lightmap_tool.cpp
        src/editor/lightmap_tool.h
        src/editor/nav_tool.cpp
        src/editor/nav_tool.h
        src/editor/selection.cpp
        src/editor/selection_picker.cpp
        src/editor/editor_shell.cpp
        src/editor/editor_theme.h
        src/editor/editor_shell.h
        src/editor/editor_workspaces.cpp
        src/editor/editor_workspaces.h
        src/editor/asset_files.cpp
        src/editor/asset_cooker.cpp
        src/editor/asset_cooker.h
        src/editor/asset_import.cpp
        src/editor/asset_import.h
        src/editor/material_document.cpp
        src/editor/material_document.h
        src/editor/material_preview_view.cpp
        src/editor/material_preview_view.h
        src/editor/foldable_section.h
        src/editor/mesh_document.cpp
        src/editor/mesh_document.h
        src/editor/mesh_edges.h
        src/editor/mesh_info_panel.cpp
        src/editor/mesh_info_panel.h
        src/editor/mesh_inspection.cpp
        src/editor/mesh_inspection.h
        src/editor/mesh_panel_style.h
        src/editor/mesh_preview_view.cpp
        src/editor/mesh_preview_view.h
        src/editor/mesh_settings_panel.cpp
        src/editor/mesh_settings_panel.h
        src/editor/mesh_toolbar.cpp
        src/editor/mesh_toolbar.h
        src/editor/mesh_uv_view.cpp
        src/editor/mesh_uv_view.h
        src/editor/view_target_pool.cpp
        src/editor/view_target_pool.h
        src/editor/asset_icons.cpp
        src/editor/asset_icons.h
        src/editor/asset_catalog.cpp
        src/editor/asset_history.cpp
        src/editor/asset_services.h
        src/editor/asset_slot.cpp
        src/editor/asset_slot.h
        src/editor/runtime_settings_document.cpp
        src/editor/runtime_settings_document.h
        src/editor/editor_workspace.cpp
        src/editor/editor_project.cpp
        src/editor/asset_reference_index.cpp
        src/editor/asset_reference_index.h
        src/editor/editor_project.h
        src/editor/stylesheet_index.cpp
        src/editor/asset_list_view.cpp
        src/editor/asset_operations.cpp
        src/editor/asset_files.h
        src/editor/assets_panel.cpp
        src/editor/assets_panel.h
        src/editor/console_panel.cpp
        src/editor/console_panel.h
        src/editor/cook_failure.h
        src/editor/hierarchy_panel.cpp
        src/editor/hierarchy_input.cpp
        src/editor/hierarchy_rows.h
        src/editor/hierarchy_panel.h
        src/editor/log_buffer.cpp
        src/editor/log_buffer.h
        src/editor/play_session.cpp
        src/editor/play_session.h
        src/editor/scene_document.cpp
        src/editor/scene_document.h
        src/editor/scene_overlay.cpp
        src/editor/scene_overlay.h
        src/editor/editor_camera.cpp
        src/editor/editor_camera.h
        src/editor/entity_duplicate.cpp
        src/editor/entity_duplicate.h
        src/editor/view_focus.cpp
        src/editor/view_focus.h
        src/editor/undo_history.cpp
        src/editor/undo_history.h
        src/editor/editor_texts.cpp
        src/editor/text_catalog.cpp
        src/editor/user_settings.cpp
    )
    target_sources( ne_editor
        PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
            include/ne/editor/ddgi.h
            include/ne/editor/editor_app.h
            include/ne/editor/editor_fonts.h
            include/ne/editor/gizmo.h
            include/ne/editor/asset_placement.h
            include/ne/editor/prefab_marks.h
            include/ne/editor/selection.h
            include/ne/editor/selection_picker.h
            include/ne/editor/editor_texts.h
            include/ne/editor/text_catalog.h
            include/ne/editor/user_settings.h )
    target_link_libraries( ne_editor PUBLIC ne_app PRIVATE ne_cook ne_nav ne_audio )   # ne_cook は後で作る(tools/cook)
    if( NE_FULL_BUILD )
        # 環境(.hdr)をエディタの中で GPU でベイクする(「環境マップを作る」・取り込んだ .hdr。ne_cook_gpu も後で作る)
        target_link_libraries( ne_editor PRIVATE ne_cook_gpu )
        target_compile_definitions( ne_editor PRIVATE NE_EDITOR_COOK_GPU=1 )
    endif()
    ne_engine_code( ne_editor )
    set_target_properties( ne_editor PROPERTIES FOLDER "engine" )
endif()

if( NE_FULL_BUILD )
    # ---------------------------------------------------------------------------
    # ne: rhi(D3D12)・platform(Win32)・音のデバイス(XAudio2)の実装と、エンジンのシェーダー。ne_app を PUBLIC でリンクする。
    #     ほかのモジュール(ne_anim、ne_audio、ne_physics、ne_nav、ne_terrain、ne_editor)は、使うゲームがリンクする
    # ---------------------------------------------------------------------------
    add_library( ne STATIC
        src/audio/xaudio2_device.cpp
        src/platform/clipboard.cpp
        src/platform/file_dialog.cpp
        src/platform/gamepad.cpp
        src/platform/platform.cpp
        src/platform/window.cpp
        src/platform/window_title_bar.cpp
        src/rhi/buffers.cpp
        src/rhi/command_context.cpp
        src/rhi/d3d12_common.cpp
        src/rhi/descriptor_heap.cpp
        src/rhi/device.cpp
        src/rhi/device_init.cpp
        src/rhi/device_pipelines.cpp
        src/rhi/device_timers.cpp
        src/rhi/memory.cpp
        src/rhi/queue.cpp
        src/rhi/raytracing.cpp
        src/rhi/swap_chain.cpp
        src/rhi/textures.cpp
        src/rhi/upload.cpp
    )
    target_sources( ne
        PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
            include/ne/rhi/agility_sdk.h
        PRIVATE FILE_SET internal TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES
            src/rhi/com_ptr.h
            src/rhi/d3d12_common.h
            src/rhi/descriptor_heap.h
            src/rhi/device_impl.h
            src/rhi/queue.h
            src/rhi/swap_chain_impl.h )

    # Windows SDK より先に Agility SDK のヘッダーを使う。外部ヘッダーなので警告の対象外にする
    target_include_directories( ne SYSTEM PRIVATE "${NE_AGILITY_SDK_INCLUDE_DIR}" )

    target_compile_definitions( ne PUBLIC NE_D3D12_SDK_VERSION=${NE_D3D12_SDK_VERSION} )
    ne_engine_code( ne )

    target_link_libraries( ne
        PUBLIC  ne_app d3d12 dxgi dxguid xaudio2 xinput
        PRIVATE ne_audio ne_d3d12ma imm32 ole32 shell32 uuid )

    set_target_properties( ne PROPERTIES FOLDER "engine" )

    # エンジンのシェーダー(<実行ファイルのフォルダ>/shaders/ne.*.cso)
    ne_add_shaders( ne
        SHADERS
            "shaders/instance_cull.hlsl:reset_cs:cs_6_0:ne.instance_reset.cs"
            "shaders/instance_cull.hlsl:cull_cs:cs_6_0:ne.instance_cull.cs"
            "shaders/instance_cull.hlsl:compact_cs:cs_6_0:ne.instance_compact.cs"
            "shaders/output.hlsl:fullscreen_vs:vs_6_0:ne.output.vs"
            "shaders/output.hlsl:output_ps:ps_6_0:ne.output.ps"
            "shaders/compose.hlsl:compose_ps:ps_6_0:ne.compose.ps"
            "shaders/gbuffer.hlsl:gbuffer_vs:vs_6_0:ne.gbuffer.vs"
            "shaders/gbuffer.hlsl:gbuffer_ps:ps_6_0:ne.gbuffer.ps"
            "shaders/gbuffer_depth.hlsl:gbuffer_depth_vs:vs_6_0:ne.gbuffer_depth.vs"
            "shaders/gbuffer_depth.hlsl:gbuffer_depth_mask_ps:ps_6_0:ne.gbuffer_depth_mask.ps"
            "shaders/gbuffer_depth.hlsl:gbuffer_depth_fade_ps:ps_6_0:ne.gbuffer_depth_fade.ps"
            "shaders/lighting.hlsl:lighting_cs:cs_6_0:ne.lighting.cs"
            "shaders/forward.hlsl:forward_vs:vs_6_0:ne.forward.vs"
            "shaders/forward.hlsl:forward_ps:ps_6_0:ne.forward.ps"
            "shaders/forward.hlsl:forward_clip_ps:ps_6_0:ne.forward_clip.ps"
            "shaders/forward_resolve.hlsl:forward_resolve_vs:vs_6_0:ne.forward_resolve.vs"
            "shaders/forward_resolve.hlsl:forward_resolve_ps:ps_6_0:ne.forward_resolve.ps"
            "shaders/material_preview.hlsl:material_preview_vs:vs_6_0:ne.material_preview.vs"
            "shaders/material_preview.hlsl:material_preview_ps:ps_6_0:ne.material_preview.ps"
            "shaders/mesh_preview.hlsl:mesh_preview_vs:vs_6_0:ne.mesh_preview.vs"
            "shaders/mesh_preview.hlsl:mesh_preview_ps:ps_6_0:ne.mesh_preview.ps"
            "shaders/ddgi_capture.hlsl:ddgi_capture_vs:vs_6_0:ne.ddgi_capture.vs"
            "shaders/ddgi_capture.hlsl:ddgi_capture_ps:ps_6_0:ne.ddgi_capture.ps"
            "shaders/ddgi_project.hlsl:ddgi_project_cs:cs_6_0:ne.ddgi_project.cs"
            "shaders/ddgi_project.hlsl:ddgi_project_rays_cs:cs_6_0:ne.ddgi_project_rays.cs"
            "shaders/ddgi_debug.hlsl:ddgi_debug_vs:vs_6_0:ne.ddgi_debug.vs"
            "shaders/ddgi_debug.hlsl:ddgi_debug_ps:ps_6_0:ne.ddgi_debug.ps"
            "shaders/light_clusters.hlsl:light_cull_cs:cs_6_0:ne.light_cull.cs"
            "shaders/light_cluster_debug.hlsl:debug_light_clusters_cs:cs_6_0:ne.debug_light_clusters.cs"
            "shaders/shadow.hlsl:shadow_vs:vs_6_0:ne.shadow.vs"
            "shaders/shadow.hlsl:shadow_mask_vs:vs_6_0:ne.shadow_mask.vs"
            "shaders/shadow.hlsl:shadow_mask_ps:ps_6_0:ne.shadow_mask.ps"
            "shaders/local_shadow.hlsl:local_shadow_fill_vs:vs_6_0:ne.local_shadow_fill.vs"
            "shaders/local_shadow.hlsl:local_shadow_copy_ps:ps_6_0:ne.local_shadow_copy.ps"
            "shaders/deform.hlsl:deform_cs:cs_6_0:ne.deform.cs"
            "shaders/gtao.hlsl:gtao_prefilter_cs:cs_6_0:ne.gtao_prefilter.cs"
            "shaders/gtao.hlsl:gtao_main_cs:cs_6_0:ne.gtao_main.cs"
            "shaders/gtao.hlsl:gtao_denoise_cs:cs_6_0:ne.gtao_denoise.cs"
            "shaders/taa.hlsl:taa_cs:cs_6_0:ne.taa.cs"
            "shaders/environment_background.hlsl:environment_background_cs:cs_6_0:ne.environment_background.cs"
            "shaders/atmosphere.hlsl:atmosphere_transmittance_cs:cs_6_0:ne.atmosphere_transmittance.cs"
            "shaders/atmosphere.hlsl:atmosphere_multiple_scattering_cs:cs_6_0:ne.atmosphere_multiple_scattering.cs"
            "shaders/atmosphere.hlsl:atmosphere_sky_view_cs:cs_6_0:ne.atmosphere_sky_view.cs"
            "shaders/atmosphere.hlsl:atmosphere_aerial_cs:cs_6_0:ne.atmosphere_aerial.cs"
            "shaders/atmosphere.hlsl:atmosphere_apply_cs:cs_6_0:ne.atmosphere_apply.cs"
            "shaders/depth_of_field.hlsl:dof_setup_cs:cs_6_0:ne.dof_setup.cs"
            "shaders/depth_of_field.hlsl:dof_neighbors_cs:cs_6_0:ne.dof_neighbors.cs"
            "shaders/depth_of_field.hlsl:dof_gather_cs:cs_6_0:ne.dof_gather.cs"
            "shaders/depth_of_field.hlsl:dof_postfilter_cs:cs_6_0:ne.dof_postfilter.cs"
            "shaders/depth_of_field.hlsl:dof_composite_cs:cs_6_0:ne.dof_composite.cs"
            "shaders/depth_of_field.hlsl:debug_circle_of_confusion_cs:cs_6_0:ne.debug_circle_of_confusion.cs"
            "shaders/motion_blur.hlsl:motion_blur_tiles_cs:cs_6_0:ne.motion_blur_tiles.cs"
            "shaders/motion_blur.hlsl:motion_blur_neighbors_cs:cs_6_0:ne.motion_blur_neighbors.cs"
            "shaders/motion_blur.hlsl:motion_blur_gather_cs:cs_6_0:ne.motion_blur_gather.cs"
            "shaders/debug_view.hlsl:debug_ambient_occlusion_cs:cs_6_0:ne.debug_ambient_occlusion.cs"
            "shaders/debug_view.hlsl:debug_motion_vectors_cs:cs_6_0:ne.debug_motion_vectors.cs"
            "shaders/debug_view.hlsl:debug_reflections_cs:cs_6_0:ne.debug_reflections.cs"
            "shaders/depth_pyramid.hlsl:depth_pyramid_cs:cs_6_0:ne.depth_pyramid.cs"
            "shaders/reflections_screen.hlsl:reflections_screen_cs:cs_6_0:ne.reflections_screen.cs"
            "shaders/reflections_denoise.hlsl:reflections_temporal_cs:cs_6_0:ne.reflections_temporal.cs"
            "shaders/reflections_denoise.hlsl:reflections_spatial_cs:cs_6_0:ne.reflections_spatial.cs"
            "shaders/reflections_denoise.hlsl:reflections_upsample_cs:cs_6_0:ne.reflections_upsample.cs"
            "shaders/environment_capture.hlsl:environment_capture_cs:cs_6_0:ne.environment_capture.cs"
            "shaders/exposure.hlsl:exposure_clear_cs:cs_6_0:ne.exposure_clear.cs"
            "shaders/exposure.hlsl:exposure_histogram_cs:cs_6_0:ne.exposure_histogram.cs"
            "shaders/exposure.hlsl:exposure_adapt_cs:cs_6_0:ne.exposure_adapt.cs"
            "shaders/bloom.hlsl:bloom_downsample_cs:cs_6_0:ne.bloom_downsample.cs"
            "shaders/bloom.hlsl:bloom_upsample_cs:cs_6_0:ne.bloom_upsample.cs"
            "shaders/tonemap.hlsl:tonemap_cs:cs_6_0:ne.tonemap.cs"
            "shaders/ui.hlsl:ui_vs:vs_6_0:ne.ui.vs"
            "shaders/ui.hlsl:ui_ps:ps_6_0:ne.ui.ps"
            "shaders/ui_backdrop.hlsl:ui_backdrop_down_cs:cs_6_0:ne.ui_backdrop_down.cs"
            "shaders/ui_backdrop.hlsl:ui_backdrop_blur_cs:cs_6_0:ne.ui_backdrop_blur.cs"
            "shaders/debug_draw.hlsl:debug_draw_vs:vs_6_0:ne.debug_draw.vs"
            "shaders/debug_draw.hlsl:debug_draw_ps:ps_6_0:ne.debug_draw.ps"
            "shaders/terrain.hlsl:terrain_gbuffer_vs:vs_6_0:ne.terrain_gbuffer.vs"
            "shaders/terrain.hlsl:terrain_gbuffer_ps:ps_6_0:ne.terrain_gbuffer.ps"
            "shaders/terrain.hlsl:terrain_depth_ps:ps_6_0:ne.terrain_depth.ps"
            "shaders/terrain.hlsl:terrain_gbuffer_vt_ps:ps_6_0:ne.terrain_gbuffer_vt.ps"
            "shaders/terrain.hlsl:terrain_vt_bake_cs:cs_6_0:ne.terrain_vt_bake.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_clear_cs:cs_6_0:ne.terrain_vt_clear.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_begin_cs:cs_6_0:ne.terrain_vt_begin.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_parents_cs:cs_6_0:ne.terrain_vt_parents.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_mark_cs:cs_6_0:ne.terrain_vt_mark.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_invalidate_cs:cs_6_0:ne.terrain_vt_invalidate.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_victims_cs:cs_6_0:ne.terrain_vt_victims.cs"
            "shaders/terrain_virtual_texture.hlsl:terrain_vt_assign_cs:cs_6_0:ne.terrain_vt_assign.cs"
            "shaders/terrain.hlsl:terrain_shadow_vs:vs_6_0:ne.terrain_shadow.vs"
            "shaders/terrain_overlay.hlsl:terrain_overlay_vs:vs_6_0:ne.terrain_overlay.vs"
            "shaders/terrain_overlay.hlsl:terrain_overlay_ps:ps_6_0:ne.terrain_overlay.ps"
            "shaders/terrain_grass.hlsl:terrain_grass_vs:vs_6_0:ne.terrain_grass.vs"
            "shaders/terrain_grass.hlsl:terrain_grass_ps:ps_6_0:ne.terrain_grass.ps"
            "shaders/terrain_grass.hlsl:terrain_grass_cull_cs:cs_6_0:ne.terrain_grass_cull.cs"
            "shaders/terrain_water.hlsl:terrain_water_vs:vs_6_0:ne.terrain_water.vs"
            "shaders/terrain_water.hlsl:terrain_water_ps:ps_6_0:ne.terrain_water.ps"
            "shaders/terrain_water.hlsl:terrain_water_guide_ps:ps_6_0:ne.terrain_water_guide.ps"
            "shaders/terrain_water_reflections.hlsl:terrain_water_reflection_trace_cs:cs_6_0:ne.terrain_water_reflection_trace.cs"
            "shaders/terrain_water_reflections.hlsl:terrain_water_reflection_temporal_cs:cs_6_0:ne.terrain_water_reflection_temporal.cs"
            "shaders/terrain_water_copy.hlsl:terrain_water_copy_cs:cs_6_0:ne.terrain_water_copy.cs"
            "shaders/terrain_caustics.hlsl:terrain_caustics_vs:vs_6_0:ne.terrain_caustics.vs"
            "shaders/terrain_caustics.hlsl:terrain_caustics_ps:ps_6_0:ne.terrain_caustics.ps"
            "shaders/terrain_caustics.hlsl:terrain_caustics_use_cs:cs_6_0:ne.terrain_caustics_use.cs"
            "shaders/terrain_caustics.hlsl:terrain_caustics_shifts_cs:cs_6_0:ne.terrain_caustics_shifts.cs"
            "shaders/terrain_caustics.hlsl:terrain_caustics_mips_cs:cs_6_0:ne.terrain_caustics_mips.cs"
            "shaders/terrain_waterfall.hlsl:terrain_waterfall_vs:vs_6_0:ne.terrain_waterfall.vs"
            "shaders/terrain_waterfall.hlsl:terrain_waterfall_ps:ps_6_0:ne.terrain_waterfall.ps"
            "shaders/shallow_water.hlsl:shallow_water_reset_cs:cs_6_0:ne.shallow_water_reset.cs"
            "shaders/shallow_water.hlsl:shallow_water_copy_cs:cs_6_0:ne.shallow_water_copy.cs"
            "shaders/shallow_water.hlsl:shallow_water_faces_cs:cs_6_0:ne.shallow_water_faces.cs"
            "shaders/shallow_water.hlsl:shallow_water_limit_cs:cs_6_0:ne.shallow_water_limit.cs"
            "shaders/shallow_water.hlsl:shallow_water_apply_cs:cs_6_0:ne.shallow_water_apply.cs"
            "shaders/shallow_water.hlsl:shallow_water_depth_cs:cs_6_0:ne.shallow_water_depth.cs"
            "shaders/shallow_water.hlsl:shallow_water_falls_cs:cs_6_0:ne.shallow_water_falls.cs"
            "shaders/shallow_water.hlsl:shallow_water_wet_cs:cs_6_0:ne.shallow_water_wet.cs"
            "shaders/shallow_water.hlsl:shallow_water_shore_cs:cs_6_0:ne.shallow_water_shore.cs"
            "shaders/terrain_canopy.hlsl:terrain_canopy_cs:cs_6_0:ne.terrain_canopy.cs"
            "shaders/foliage_cull.hlsl:foliage_count_cs:cs_6_0:ne.foliage_count.cs"
            "shaders/foliage_cull.hlsl:foliage_prefix_cs:cs_6_0:ne.foliage_prefix.cs"
            "shaders/foliage_cull.hlsl:foliage_write_cs:cs_6_0:ne.foliage_write.cs"
            "shaders/foliage.hlsl:foliage_vs:vs_6_0:ne.foliage.vs"
            "shaders/foliage.hlsl:foliage_ps:ps_6_0:ne.foliage.ps"
            "shaders/foliage.hlsl:foliage_mask_ps:ps_6_0:ne.foliage_mask.ps"
            "shaders/foliage.hlsl:foliage_depth_ps:ps_6_0:ne.foliage_depth.ps"
            "shaders/foliage.hlsl:foliage_depth_mask_ps:ps_6_0:ne.foliage_depth_mask.ps"
            "shaders/foliage.hlsl:foliage_shadow_vs:vs_6_0:ne.foliage_shadow.vs"
            "shaders/foliage.hlsl:foliage_shadow_mask_vs:vs_6_0:ne.foliage_shadow_mask.vs"
            "shaders/foliage.hlsl:foliage_shadow_mask_ps:ps_6_0:ne.foliage_shadow_mask.ps"
            "shaders/outline_mask.hlsl:outline_mask_vs:vs_6_0:ne.outline_mask.vs"
            "shaders/outline_mask.hlsl:outline_mask_ps:ps_6_0:ne.outline_mask.ps"
            "shaders/outline_flood.hlsl:outline_seed_cs:cs_6_0:ne.outline_seed.cs"
            "shaders/outline_flood.hlsl:outline_flood_cs:cs_6_0:ne.outline_flood.cs"
            "shaders/outline_composite.hlsl:outline_composite_vs:vs_6_0:ne.outline_composite.vs"
            "shaders/outline_composite.hlsl:outline_composite_ps:ps_6_0:ne.outline_composite.ps"
            "shaders/pick.hlsl:pick_vs:vs_6_0:ne.pick.vs"
            "shaders/pick.hlsl:pick_ps:ps_6_0:ne.pick.ps"
            "shaders/pick_resolve.hlsl:pick_resolve_cs:cs_6_0:ne.pick_resolve.cs"
            "shaders/raytrace_debug.hlsl:debug_raytrace_cs:cs_6_5:ne.debug_raytrace.cs"
            "shaders/reflections_trace.hlsl:reflections_trace_cs:cs_6_5:ne.reflections_trace.cs"
            "shaders/reflections_rays.hlsl:reflections_rays_cs:cs_6_5:ne.reflections_rays.cs"
            "shaders/particles_simulate.hlsl:particles_begin_cs:cs_6_0:ne.particles_begin.cs"
            "shaders/particles_simulate.hlsl:particles_simulate_cs:cs_6_0:ne.particles_simulate.cs"
            "shaders/particles_simulate.hlsl:particles_emit_cs:cs_6_0:ne.particles_emit.cs"
            "shaders/particles_simulate.hlsl:particles_args_cs:cs_6_0:ne.particles_args.cs"
            "shaders/particles_draw.hlsl:particles_vs:vs_6_0:ne.particles.vs"
            "shaders/particles_draw.hlsl:particles_ps:ps_6_0:ne.particles.ps"
            "shaders/particles_draw.hlsl:particles_compose_cs:cs_6_0:ne.particles_compose.cs"
            "shaders/particles_sort.hlsl:particles_sort_init_cs:cs_6_0:ne.particles_sort_init.cs"
            "shaders/particles_sort.hlsl:particles_sort_keys_cs:cs_6_0:ne.particles_sort_keys.cs"
            "shaders/particles_sort.hlsl:particles_sort_local_cs:cs_6_0:ne.particles_sort_local.cs"
            "shaders/particles_sort.hlsl:particles_sort_merge_cs:cs_6_0:ne.particles_sort_merge.cs"
            "shaders/particles_sort.hlsl:particles_sort_local_merge_cs:cs_6_0:ne.particles_sort_local_merge.cs"
            "shaders/ddgi_trace.hlsl:ddgi_trace_cs:cs_6_5:ne.ddgi_trace.cs"
            "shaders/lightmap_bake.hlsl:lightmap_clear_cs:cs_6_5:ne.lightmap_clear.cs"
            "shaders/lightmap_bake.hlsl:irradiance_probe_clear_cs:cs_6_5:ne.irradiance_probe_clear.cs"
            "shaders/lightmap_bake.hlsl:irradiance_probe_trace_cs:cs_6_5:ne.irradiance_probe_trace.cs"
            "shaders/lightmap_bake.hlsl:lightmap_raster_cs:cs_6_5:ne.lightmap_raster.cs"
            "shaders/lightmap_bake.hlsl:lightmap_relocate_cs:cs_6_5:ne.lightmap_relocate.cs"
            "shaders/lightmap_bake.hlsl:lightmap_trace_cs:cs_6_5:ne.lightmap_trace.cs"
            "shaders/lightmap_bake.hlsl:lightmap_resolve_cs:cs_6_5:ne.lightmap_resolve.cs"
            "shaders/lightmap_bake.hlsl:lightmap_denoise_cs:cs_6_5:ne.lightmap_denoise.cs"
            "shaders/lightmap_bake.hlsl:lightmap_dilate_cs:cs_6_5:ne.lightmap_dilate.cs"
            "shaders/lightmap_bake.hlsl:lightmap_pack_cs:cs_6_5:ne.lightmap_pack.cs"
            "shaders/lightmap_bake.hlsl:lightmap_encode_cs:cs_6_5:ne.lightmap_encode.cs"
        INCLUDE_DIRECTORIES "${NE_HARFBUZZ_SHADER_DIR}" )   # hb-gpu-fragment.hlsl(字の輪郭を塗る Slug の方法)
    set( ne_shader_sources
        shaders/ne/bindless.hlsli shaders/ne/common.hlsli shaders/ne/fullscreen.hlsli shaders/ne/brdf.hlsli shaders/ne/hair.hlsli shaders/ne/gbuffer.hlsli shaders/ne/gpu_scene.hlsli shaders/ne/material.hlsli
        shaders/ne/shadow.hlsli shaders/ne/shadow_pcf.hlsli shaders/ne/light_clusters.hlsli shaders/ne/local_shadows.hlsli shaders/ne/scene_depth.hlsli shaders/ne/environment.hlsli shaders/ne/atmosphere.hlsli shaders/atmosphere.hlsl shaders/environment_background.hlsl shaders/ne/ddgi.hlsli shaders/ne/irradiance_volume.hlsli shaders/ne/lighting.hlsli shaders/forward.hlsl shaders/ddgi_capture.hlsl shaders/ddgi_project.hlsl shaders/ddgi_debug.hlsl shaders/local_shadow.hlsl shaders/light_clusters.hlsl shaders/light_cluster_debug.hlsl shaders/gbuffer.hlsl shaders/gbuffer_depth.hlsl shaders/gbuffer_position.hlsli shaders/instance_cull.hlsl shaders/lighting.hlsl shaders/output.hlsl shaders/compose.hlsl
        shaders/shadow.hlsl shaders/gtao.hlsl shaders/debug_view.hlsl shaders/taa.hlsl shaders/depth_of_field.hlsl shaders/motion_blur.hlsl shaders/environment_capture.hlsl shaders/exposure.hlsl shaders/bloom.hlsl
        shaders/tonemap.hlsl shaders/deform.hlsl shaders/ui.hlsl shaders/ui_backdrop.hlsl shaders/debug_draw.hlsl shaders/pick.hlsl shaders/pick_resolve.hlsl shaders/forward_resolve.hlsl shaders/material_preview.hlsl shaders/mesh_preview.hlsl shaders/outline_mask.hlsl shaders/outline_flood.hlsl shaders/outline_composite.hlsl shaders/outline_coverage.hlsli
        shaders/ne/raytracing.hlsli shaders/ne/view.hlsli shaders/ne/occlusion.hlsli shaders/raytrace_debug.hlsl shaders/ddgi_blocks.hlsli shaders/bake_shading.hlsli shaders/ddgi_shading.hlsli shaders/ddgi_trace.hlsl shaders/lightmap_bake.hlsl shaders/ne/bc6h_encode.hlsli shaders/ne/texture_untile.hlsli shaders/ne/triplanar.hlsli
        shaders/bake_ray_shading.hlsli shaders/reflections.hlsli shaders/reflections_trace.hlsli shaders/reflections_trace.hlsl shaders/reflections_rays.hlsl shaders/reflections_screen.hlsl
        shaders/reflections_denoise.hlsl shaders/depth_pyramid.hlsl
        shaders/particles_common.hlsli shaders/particles_simulate.hlsl shaders/particles_draw.hlsl shaders/particles_sort.hlsl
        shaders/terrain.hlsl shaders/terrain_common.hlsli shaders/terrain_ground.hlsli shaders/terrain_rock.hlsli shaders/terrain_ground_texel.hlsli shaders/terrain_virtual_texture.hlsli shaders/terrain_virtual_texture.hlsl shaders/terrain_overlay.hlsli shaders/terrain_overlay.hlsl shaders/terrain_material.hlsli shaders/terrain_layer_rules.hlsli shaders/terrain_grass.hlsl shaders/terrain_water.hlsl shaders/terrain_water_reflections.hlsl shaders/terrain_water_copy.hlsl shaders/terrain_caustics.hlsl shaders/terrain_waves.hlsli shaders/terrain_waterfall.hlsl shaders/shallow_water.hlsl shaders/terrain_canopy.hlsl shaders/foliage.hlsl shaders/foliage_cull.hlsl )
    target_sources( ne PRIVATE ${ne_shader_sources} )
    set_source_files_properties( ${ne_shader_sources} PROPERTIES HEADER_FILE_ONLY TRUE )

    # シェーダーと一緒に使う共通のデータ(<実行ファイルのフォルダ>/shaders/)。BRDF の表は ne/asset/brdf_lut_format.h
    set( ne_brdf_lut "${NE_OUTPUT_DIRECTORY}/shaders/ne.brdf_lut.bin" )
    add_custom_command(
        OUTPUT "${ne_brdf_lut}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NE_OUTPUT_DIRECTORY}/shaders"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/brdf_lut.bin" "${ne_brdf_lut}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/brdf_lut.bin"
        COMMENT "[ne] BRDF の表"
        VERBATIM )
    add_custom_target( ne_data DEPENDS "${ne_brdf_lut}" )
    set_target_properties( ne_data PROPERTIES FOLDER "shaders" )
    add_dependencies( ne ne_data )
    target_sources( ne PRIVATE data/brdf_lut.bin )
    set_source_files_properties( data/brdf_lut.bin PROPERTIES HEADER_FILE_ONLY TRUE )
endif()

# 使う側の名前(FetchContent で入れたプロジェクトは ne::app などをリンクする)
foreach( name core base scene render ui app anim audio physics nav terrain editor )
    if( TARGET ne_${name} )
        add_library( ne::${name} ALIAS ne_${name} )
    endif()
endforeach()
if( TARGET ne )
    add_library( ne::ne ALIAS ne )   # D3D12・Win32・XAudio2 の実装とシェーダー(ne_app を含む)
endif()

# IDE の表示: ソースとヘッダーのセットを、フォルダの木のとおりに並べる
foreach( target ne_core ne_base ne_scene ne_render ne_ui ne_app ne_anim ne_audio ne_physics ne_nav ne_terrain ne_editor ne )
    if( TARGET ${target} )
        get_target_property( sources ${target} SOURCES )
        get_target_property( header_sets ${target} HEADER_SETS )
        foreach( header_set IN LISTS header_sets )
            get_target_property( headers ${target} HEADER_SET_${header_set} )
            list( APPEND sources ${headers} )
        endforeach()
        list( TRANSFORM sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" )
        source_group( TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${sources} )

        # 公開ヘッダーが単体でコンパイルできるかを確認するターゲット(<target>_verify_interface_header_sets)。ALL には入らない:
        #   cmake --build <ビルドのフォルダ> --target all_verify_interface_header_sets
        set_target_properties( ${target} PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON )
    endif()
endforeach()
