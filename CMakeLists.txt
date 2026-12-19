cmake_minimum_required( VERSION 3.25 )

# ne を直接ビルドするときと、ほかのプロジェクトが FetchContent / add_subdirectory で入れるときの両方に使う。
# 入れられたときは、使う側の設定(構成の一覧、コンパイラの全体の設定)を書き換えず、ライブラリと ne_cook だけをビルドする。

# ビルド構成は Debug / Release / Profile の3つ(ne を直接ビルドするときだけ)
if( CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR )
    set( CMAKE_CONFIGURATION_TYPES "Debug;Release;Profile" CACHE STRING "" FORCE )
endif()

project( ne VERSION 0.1.0 LANGUAGES CXX )

option( NE_BUILD_TOOLS "ne_cook などのツールをビルドする(アセットの変換 ne_add_assets() に要る)" ON )
option( NE_BUILD_TESTS "テストをビルドする(tests/)" ${PROJECT_IS_TOP_LEVEL} )
option( NE_TEST_FRAMEWORK "ゲームのテストに使う doctest を入れる(ne::doctest。ne のテストをビルドしないときも)" OFF )

# 本来の対象は Windows + MSVC。それ以外(Linux の GCC / Clang)では、テストとそれに要るものだけをビルドする
# (rhi と Win32 の部分はテスト用の偽物に置き換わる。並行処理を ThreadSanitizer で確かめるため)
if( WIN32 AND MSVC )
    set( NE_FULL_BUILD ON )
else()
    set( NE_FULL_BUILD OFF )
    if( NOT NE_BUILD_TESTS )
        message( FATAL_ERROR "ne は Windows + MSVC 専用です(MSVC 以外ではテストだけをビルドできます。NE_BUILD_TESTS=ON)" )
    endif()
    message( STATUS "[ne] MSVC 以外のコンパイラ: テストだけをビルドします" )
endif()

set( CMAKE_CXX_STANDARD 20 )
set( CMAKE_CXX_STANDARD_REQUIRED ON )
set( CMAKE_CXX_EXTENSIONS OFF )

if( MSVC )
    # ne の中のコードは例外を使わない(このフォルダより下の /EHsc を外し、ne_compiler_options で /EHs-c- と _HAS_EXCEPTIONS=0。
    # 使う側には伝えない)
    string( REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" )

    # Profile 構成は Release と同じ最適化 + デバッグ情報(ne を直接ビルドするときだけ)
    if( PROJECT_IS_TOP_LEVEL )
        set( CMAKE_CXX_FLAGS_PROFILE "${CMAKE_CXX_FLAGS_RELEASE} /Zi" CACHE STRING "" FORCE )
        set( CMAKE_EXE_LINKER_FLAGS_PROFILE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF" CACHE STRING "" FORCE )
        set( CMAKE_STATIC_LINKER_xFLAGS_PROFILE "${CMAKE_STATIC_LINKER_FLAGS_RELEASE}" CACHE STRING "" FORCE )
        set( CMAKE_MAP_IMPORTED_CONFIG_PROFILE Release )
    endif()
endif()

# 実行ファイル・シェーダー・アセットを置くフォルダ(実行ファイルは、シェーダーとアセットを自分の隣から読む)。
# 使う側は FetchContent_MakeAvailable() の前に決めてよい。ne_deploy_runtime() が実行ファイルもここに置く
if( NOT NE_OUTPUT_DIRECTORY )
    if( CMAKE_RUNTIME_OUTPUT_DIRECTORY )
        set( NE_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" CACHE STRING "実行ファイル・シェーダー・アセットを置くフォルダ" )
    else()
        set( NE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>" CACHE STRING "実行ファイル・シェーダー・アセットを置くフォルダ" )
    endif()
endif()
set( CMAKE_RUNTIME_OUTPUT_DIRECTORY "${NE_OUTPUT_DIRECTORY}" )   # ne の中の実行ファイル(このフォルダより下だけ)

set_property( GLOBAL PROPERTY USE_FOLDERS ON )

list( APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake" )
include( ne_compiler )
include( ne_dependencies )
if( NE_FULL_BUILD )
    include( ne_shaders )
    include( ne_assets )
    include( ne_project )
    include( ne_editor )
endif()

add_subdirectory( engine )
if( NE_BUILD_TOOLS )
    add_subdirectory( tools )
endif()
if( NE_BUILD_TESTS )
    enable_testing()
    add_subdirectory( tests )
endif()
