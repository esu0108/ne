# ne_project: ゲームのプロジェクトを作り、ビルドし、実行するライブラリ(ne/project/project.h)。雛形(templates/game)を埋め込む。
# 画面はランチャー(tools/launcher)。テスト(tests/project)は画面なしでここを確認する

# 公開した ne の場所。空なら、作るプロジェクトはこの ne のフォルダを FetchContent の SOURCE_DIR で使う。
# リリースで配るランチャーは、プリセット windows-distribution(GitHub の URL を入れる)でビルドする
set( NE_PROJECT_GIT_REPOSITORY "" CACHE STRING "プロジェクトを作るときに既定で使う ne の Git の URL(空ならこの ne のフォルダ)" )
set( NE_PROJECT_GIT_TAG "" CACHE STRING "プロジェクトを作るときに既定で使う ne のタグ(空なら v<バージョン>)" )
set( ne_project_git_tag "${NE_PROJECT_GIT_TAG}" )
if( NOT ne_project_git_tag )
    set( ne_project_git_tag "v${PROJECT_VERSION}" )   # キャッシュに入れない(入れると、バージョンを上げても前のタグが残る)
endif()
if( NE_PROJECT_GIT_REPOSITORY )
    message( STATUS "[ne] ランチャーが作るプロジェクトの ne: ${NE_PROJECT_GIT_REPOSITORY}(タグ ${ne_project_git_tag})" )
else()
    message( STATUS "[ne] ランチャーが作るプロジェクトの ne: このフォルダ(${PROJECT_SOURCE_DIR})" )
endif()

# 雛形を埋め込む .cpp(雛形のファイルが変わったら作り直す)
file( GLOB_RECURSE ne_project_template_files CONFIGURE_DEPENDS LIST_DIRECTORIES false "${CMAKE_CURRENT_SOURCE_DIR}/templates/game/*" )
set( ne_project_templates_cpp "${CMAKE_CURRENT_BINARY_DIR}/templates.cpp" )
add_custom_command(
    OUTPUT "${ne_project_templates_cpp}"
    COMMAND "${CMAKE_COMMAND}" -DTEMPLATE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/templates/game -DOUTPUT=${ne_project_templates_cpp}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_templates.cmake"
    DEPENDS ${ne_project_template_files} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_templates.cmake"
    COMMENT "[ne] プロジェクトの雛形を埋め込む"
    VERBATIM )

# 既定のアイコン(tools/icons/ne.ico。ランチャーとエディタの実行ファイルにも埋め込む: ne_add_icon())を埋め込む .cpp
set( ne_project_icon "${PROJECT_SOURCE_DIR}/tools/icons/ne.ico" )
set( ne_project_icon_cpp "${CMAKE_CURRENT_BINARY_DIR}/default_icon.cpp" )
add_custom_command(
    OUTPUT "${ne_project_icon_cpp}"
    COMMAND "${CMAKE_COMMAND}" -DINPUT=${ne_project_icon} -DOUTPUT=${ne_project_icon_cpp}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_icon.cmake"
    DEPENDS "${ne_project_icon}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_icon.cmake"
    COMMENT "[ne] 既定のアイコンを埋め込む"
    VERBATIM )

add_library( ne_project STATIC
    src/build.cpp
    src/icon.cpp
    src/icon_codecs.cpp
    src/icon_codecs.h
    src/ide.cpp
    src/installation.cpp
    src/messages.cpp
    src/project.cpp
    src/recent_projects.cpp
    src/visual_studio.cpp
    src/visual_studio.h
    "${ne_project_templates_cpp}"
    "${ne_project_icon_cpp}" )
target_sources( ne_project
    PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include" FILES
        include/ne/project/build.h
        include/ne/project/icon.h
        include/ne/project/ide.h
        include/ne/project/messages.h
        include/ne/project/project.h
        include/ne/project/recent.h )
target_link_libraries( ne_project PUBLIC ne_core PRIVATE ne_stb )
# stb の実装(static)を含む翻訳単位は警告を出さない
set_source_files_properties( src/icon_codecs.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>" )
# この ne の値(project::default_engine()・engine_version()。installation.cpp だけが読む)
file( CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/installation_values.h" CONTENT [[
// 生成したファイル(tools/project/CMakeLists.txt)。手で直さない
#pragma once
#include <string_view>
namespace ne::project::installation_values
{
    inline constexpr std::string_view git_repository = R"ne(@NE_PROJECT_GIT_REPOSITORY@)ne";
    inline constexpr std::string_view git_tag = R"ne(@ne_project_git_tag@)ne";
    inline constexpr std::string_view engine_folder = R"ne(@PROJECT_SOURCE_DIR@)ne";
    inline constexpr std::string_view engine_version = R"ne(@PROJECT_VERSION@)ne";
}
]] @ONLY )
target_include_directories( ne_project PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" )
ne_engine_code( ne_project )
set_target_properties( ne_project PROPERTIES FOLDER "tools" )
