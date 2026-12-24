# 依存ライブラリの取得
#
# すべて「URL + SHA256」で固定する。Git が無くてもビルドできる。
# 取得したものは build/_deps/<名前>/ に展開され、URL が変わらない限り再取得しない。

set( NE_DEPS_DIR "${PROJECT_BINARY_DIR}/_deps" )   # ne の中(使う側の _deps と混ざらない)

# ne_fetch_archive( <名前> <URL> <SHA256(空なら検証しない)> <展開先を受け取る変数> )
function( ne_fetch_archive name url sha256 out_var )
    set( extract_dir "${NE_DEPS_DIR}/${name}" )
    set( archive "${NE_DEPS_DIR}/${name}.zip" )
    set( stamp "${extract_dir}/.ne_stamp" )
    set( stamp_content "${url}|${sha256}" )

    if( EXISTS "${stamp}" )
        file( READ "${stamp}" current )
        if( current STREQUAL stamp_content )
            set( ${out_var} "${extract_dir}" PARENT_SCOPE )
            return()
        endif()
    endif()

    message( STATUS "[ne] ${name} を取得中: ${url}" )
    if( sha256 )
        file( DOWNLOAD "${url}" "${archive}" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS status )
    else()
        file( DOWNLOAD "${url}" "${archive}" TLS_VERIFY ON STATUS status )
    endif()

    list( GET status 0 status_code )
    if( NOT status_code EQUAL 0 )
        list( GET status 1 status_message )
        message( FATAL_ERROR "[ne] ${name} の取得に失敗しました: ${status_message}" )
    endif()

    if( NOT sha256 )
        file( SHA256 "${archive}" actual )
        message( WARNING "[ne] ${name} は SHA256 が未設定のため検証していません。固定するには次を設定してください:\n    ${actual}" )
    endif()

    file( REMOVE_RECURSE "${extract_dir}" )
    file( ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${extract_dir}" )
    file( WRITE "${stamp}" "${stamp_content}" )
    set( ${out_var} "${extract_dir}" PARENT_SCOPE )
endfunction()

# ne_fetch_file( <名前> <URL> <SHA256> <保存先のフォルダ> <ファイル名> )
# 1 つのファイルを取得する(SHA256 は必須)。同じものがあれば取得しない
function( ne_fetch_file name url sha256 directory file_name )
    set( path "${directory}/${file_name}" )
    if( EXISTS "${path}" )
        file( SHA256 "${path}" current )
        if( current STREQUAL sha256 )
            return()
        endif()
    endif()
    message( STATUS "[ne] ${name} を取得中: ${url}" )
    file( DOWNLOAD "${url}" "${path}" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS status )
    list( GET status 0 status_code )
    if( NOT status_code EQUAL 0 )
        list( GET status 1 status_message )
        message( FATAL_ERROR "[ne] ${name} の取得に失敗しました: ${status_message}" )
    endif()
endfunction()

# ---------------------------------------------------------------------------
# 言語とフォントの表(Noto Sans の系統。エディタの UI と、ne_project が作るプロジェクトの assets/fonts が使う)
# ---------------------------------------------------------------------------
include( ne_languages )

# ---------------------------------------------------------------------------
# Windows だけで使うもの(D3D12 とシェーダーのコンパイル)
# ---------------------------------------------------------------------------
if( NE_FULL_BUILD )
    # ---------------------------------------------------------------------------
    # DirectX Agility SDK
    # ---------------------------------------------------------------------------
    set( NE_AGILITY_SDK_VERSION "1.620.1" )
    set( NE_D3D12_SDK_VERSION 620 )   # D3D12SDKVersion。パッケージのバージョンと一致させる

    ne_fetch_archive( agility_sdk
        "https://www.nuget.org/api/v2/package/Microsoft.Direct3D.D3D12/${NE_AGILITY_SDK_VERSION}"
        "a8a494c3e5f687d9be0a465ec8248da70781ab689d888db8806b600422722be6"
        NE_AGILITY_SDK_DIR )

    set( NE_AGILITY_SDK_INCLUDE_DIR "${NE_AGILITY_SDK_DIR}/build/native/include" )
    set( NE_AGILITY_SDK_BIN_DIR "${NE_AGILITY_SDK_DIR}/build/native/bin/x64" CACHE INTERNAL "" )   # 使う側のフォルダから呼ぶ関数も読む

    if( NOT EXISTS "${NE_AGILITY_SDK_INCLUDE_DIR}/d3d12.h" )
        message( FATAL_ERROR "[ne] Agility SDK のヘッダーが見つかりません: ${NE_AGILITY_SDK_INCLUDE_DIR}" )
    endif()

    # ---------------------------------------------------------------------------
    # DirectXShaderCompiler (DXC) v1.9.2607
    # ---------------------------------------------------------------------------
    ne_fetch_archive( dxc
        "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2607/dxc_2026_07_29.zip"
        "a1dfb116ba3eeae6a1582291b53a8e7bf65ad760676bd3194685c8f7367cd241"
        NE_DXC_DIR )

    set( NE_DXC_EXECUTABLE "${NE_DXC_DIR}/bin/x64/dxc.exe" CACHE INTERNAL "" )   # 使う側のフォルダから呼ぶ関数も読む
    if( NOT EXISTS "${NE_DXC_EXECUTABLE}" )
        message( FATAL_ERROR "[ne] dxc.exe が見つかりません: ${NE_DXC_EXECUTABLE}" )
    endif()

    # ---------------------------------------------------------------------------
    # D3D12 Memory Allocator v3.1.0
    # ---------------------------------------------------------------------------
    set( NE_D3D12MA_COMMIT "0fa62ed3a0a69b73230a8ec1faa752d4061c8dc8" )
    ne_fetch_archive( d3d12ma
        "https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator/archive/${NE_D3D12MA_COMMIT}.zip"
        "7239d656e16d0dfa0d52ced03be2044c7ba07c04b86cd4d64021a8744fa94bbb"
        NE_D3D12MA_ROOT )

    set( NE_D3D12MA_DIR "${NE_D3D12MA_ROOT}/D3D12MemoryAllocator-${NE_D3D12MA_COMMIT}" )

    # D3D12MA 付属の CMake は使わず、必要なソースだけをビルドする
    add_library( ne_d3d12ma STATIC "${NE_D3D12MA_DIR}/src/D3D12MemAlloc.cpp" )
    target_include_directories( ne_d3d12ma SYSTEM
        PUBLIC "${NE_D3D12MA_DIR}/include"
        PRIVATE "${NE_AGILITY_SDK_INCLUDE_DIR}" )   # Windows SDK より先に Agility SDK のヘッダーを使う
    ne_third_party( ne_d3d12ma )

    # ---------------------------------------------------------------------------
    # 表のフォント(cmake/ne_languages.cmake)を全部取る。ne_deploy_editor() がエディタの隣の editor/fonts/ に置き、
    # プロジェクトを作るとき(ne/project/project.h)、assets/fonts に選んだ言語の分をコピーする
    # ---------------------------------------------------------------------------
    ne_fetch_catalog_fonts( ne_font_files )
    # ne_deploy_editor() は使う側のフォルダから呼ばれるのでキャッシュに置く
    set( NE_FONT_FILES "${ne_font_files}" CACHE INTERNAL "表のフォントとライセンス" )
endif()

# ---------------------------------------------------------------------------
# GLM 1.0.3(ヘッダーのみ)
# ---------------------------------------------------------------------------
set( NE_GLM_COMMIT "8d1fd52e5ab5590e2c81768ace50c72bae28f2ed" )
ne_fetch_archive( glm
    "https://github.com/g-truc/glm/archive/${NE_GLM_COMMIT}.zip"
    "3685779c341ed1c09a57ac038d119a735a63afb14f2365a24fbc3ffd31afe0db"
    NE_GLM_ROOT )

add_library( ne_glm INTERFACE )
target_include_directories( ne_glm SYSTEM INTERFACE "${NE_GLM_ROOT}/glm-${NE_GLM_COMMIT}" )
# 深度は 0〜1(D3D の規約)。右手系は GLM の初期設定のまま使う
target_compile_definitions( ne_glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_SILENT_WARNINGS )

# ---------------------------------------------------------------------------
# stb(Sean Barrett、MIT / パブリックドメイン)。stb_vorbis は実行時の音のストリーミングと ne_cook の .ogg の読み込みが使う
# (実装は ne_stb_vorbis の 1 つの翻訳単位だけ。使う側は ne/audio の vorbis_api.h か STB_VORBIS_HEADER_ONLY で宣言だけを読む)
# ---------------------------------------------------------------------------
set( NE_STB_COMMIT "6b5799bae8a1fe3792691ef4b72ae26434c3e799" )
set( NE_STB_DIR "${NE_DEPS_DIR}/stb" )
ne_fetch_file( "stb/stb_vorbis.c" "https://raw.githubusercontent.com/nothings/stb/${NE_STB_COMMIT}/stb_vorbis.c"
               "97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764" "${NE_STB_DIR}" "stb_vorbis.c" )
set( NE_STB_VORBIS_IMPL "${NE_DEPS_DIR}/stb_vorbis_impl.cpp" )
file( CONFIGURE OUTPUT "${NE_STB_VORBIS_IMPL}" CONTENT "// stb_vorbis の実装(ne_dependencies.cmake が作る)\n#include <stb_vorbis.c>\n" )
add_library( ne_stb_vorbis STATIC "${NE_STB_VORBIS_IMPL}" )
target_include_directories( ne_stb_vorbis SYSTEM PUBLIC "${NE_STB_DIR}" )
target_compile_definitions( ne_stb_vorbis PUBLIC STB_VORBIS_NO_STDIO STB_VORBIS_NO_PUSHDATA_API )   # 宣言と実装で同じにする
ne_third_party( ne_stb_vorbis )

# ---------------------------------------------------------------------------
# ツール(ne_cook)だけが使うライブラリ
# ---------------------------------------------------------------------------
if( NE_BUILD_TOOLS )
    # meshoptimizer v1.3
    set( NE_MESHOPTIMIZER_COMMIT "9e1f07b159d3cb777f1c67ed31fc11fd117986f4" )
    ne_fetch_archive( meshoptimizer
        "https://github.com/zeux/meshoptimizer/archive/${NE_MESHOPTIMIZER_COMMIT}.zip"
        "0a26e578edbe4c392fdc7c41033d50cde2abbf8f598888b1abef6a6333418f49"
        NE_MESHOPTIMIZER_ROOT )

    # 使う側がすでに meshoptimizer を持っていれば、それを使う(同じ名前のターゲットは 2 つ作れない)
    if( TARGET meshoptimizer )
        message( STATUS "[ne] meshoptimizer は使う側のものを使います(ne が確認したバージョンは ${NE_MESHOPTIMIZER_COMMIT})" )
    else()
        set( MESHOPT_INSTALL OFF CACHE BOOL "" FORCE )
        set( MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE )
        add_subdirectory( "${NE_MESHOPTIMIZER_ROOT}/meshoptimizer-${NE_MESHOPTIMIZER_COMMIT}"
                          "${PROJECT_BINARY_DIR}/_deps/meshoptimizer-build" EXCLUDE_FROM_ALL SYSTEM )
        set_target_properties( meshoptimizer PROPERTIES FOLDER "third_party" )
    endif()

    # fastgltf v1.0.0(simdjson / simdutf は fastgltf 自身が SHA256 を検証して取得する)
    set( NE_FASTGLTF_COMMIT "0b800b4a584704f9e9add67c79c4c8732e552787" )
    ne_fetch_archive( fastgltf
        "https://github.com/spnda/fastgltf/archive/${NE_FASTGLTF_COMMIT}.zip"
        "fed420b5053564891e225a9ed2f18ef20c3f49b18eb218b2e7b3fca5fba7f008"
        NE_FASTGLTF_ROOT )

    if( TARGET fastgltf )
        message( STATUS "[ne] fastgltf は使う側のものを使います(ne が確認したバージョンは ${NE_FASTGLTF_COMMIT})" )
    else()
        set( FASTGLTF_ENABLE_INSTALL OFF CACHE BOOL "" FORCE )
        set( FASTGLTF_ENABLE_TESTS OFF CACHE BOOL "" FORCE )
        set( FASTGLTF_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE )
        set( FASTGLTF_ENABLE_DOCS OFF CACHE BOOL "" FORCE )
        add_subdirectory( "${NE_FASTGLTF_ROOT}/fastgltf-${NE_FASTGLTF_COMMIT}"
                          "${PROJECT_BINARY_DIR}/_deps/fastgltf-build" EXCLUDE_FROM_ALL SYSTEM )
    endif()
    foreach( t fastgltf fastgltf_simdjson fastgltf_simdutf )
        if( TARGET ${t} )
            set_target_properties( ${t} PROPERTIES FOLDER "third_party" )
            # fastgltf は自分の警告(/W4、-Wall)を付ける。ほかのライブラリと同じく出さない(後から /W0 を足すと D9025 の警告になるので置き換える)。
            # Release では /Ob3 も付けるが、CMake の既定の /Ob2 とぶつかって D9025 の警告になるので /Ob2 にそろえる
            # (fastgltf は $<$<CONFIG:RELEASE>:/O2 /Ob3 /Ot> と書くので、/Ob3 は生成式の中の 1 つの項目)。
            # Debug で足す /Ob2 も、CMake の既定の /Ob0 とぶつかって D9025 の警告になるので外す
            get_target_property( options ${t} COMPILE_OPTIONS )
            if( options )
                list( TRANSFORM options REPLACE "^/W4$" "/W0" )
                list( TRANSFORM options REPLACE "^/Ob3$" "/Ob2" )
                list( REMOVE_ITEM options "$<$<CONFIG:DEBUG>:/Ob2>" )
                list( TRANSFORM options REPLACE "^-Wall$" "-w" )
                list( REMOVE_ITEM options "-Wno-unknown-pragmas" )
                set_target_properties( ${t} PROPERTIES COMPILE_OPTIONS "${options}" )
            endif()
        endif()
    endforeach()

    # テクスチャの圧縮: bc7enc_rdo(Rich Geldreich、MIT / パブリックドメイン)の BC7 と BC1〜5 のエンコーダー。
    # リポジトリには大きな実行ファイル(ispc.exe)が含まれるので、必要なファイルだけを取得する
    set( NE_BC7ENC_COMMIT "b9438627eef73a1157e84201b6fa6eb2ffd6d9f0" )
    set( NE_BC7ENC_DIR "${NE_DEPS_DIR}/bc7enc_rdo" )
    set( NE_BC7ENC_URL "https://raw.githubusercontent.com/richgel999/bc7enc_rdo/${NE_BC7ENC_COMMIT}" )
    foreach( entry
             "bc7enc.cpp|b90444a091530a13c61fa6375583fcc9bc9ca47e474fd71f818876de68c1b581"
             "bc7enc.h|f40f4a956ed6a8845b7909e83831de09512424408b32ca29551bf49aee2fecf6"
             "bc7decomp.cpp|cfbe156926ebd96443b4407a9da1b5b7a424fdf989fedca3cf2fd0515e0c368a"
             "bc7decomp.h|cbba8778640e0021f55ca686b6bc19e6960032539084c70af698922b05c5b242"
             "rgbcx.cpp|059243ce8e8e3ec634bc1e3da3996115aaf36196a8d75a24d3dbb3c8bfe0ca98"
             "rgbcx.h|111bd4c0211eca172bec9d757e2e597a47c4e4731bb122c9e8761dca85711bba"
             "rgbcx_table4.h|5051cf4ce17cb1f9d011ef788b7c8d174f2270532da0514c9f394830bab72f36"
             "rgbcx_table4_small.h|d484802656fb7f2249674263bbb14399ab9ccb2a997ac0030e51b17a4bf8595f"
             "LICENSE|b3e843763e8d3bdeb0f469ecd4107fc32b5fa27ebee1af10d2066bc339292800" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 file_name )
        list( GET parts 1 hash )
        ne_fetch_file( "bc7enc_rdo/${file_name}" "${NE_BC7ENC_URL}/${file_name}" "${hash}" "${NE_BC7ENC_DIR}" "${file_name}" )
    endforeach()

    # bc7decomp(BC7 の展開)はテストが圧縮の品質を確認するのに使う
    add_library( ne_texture_codecs STATIC "${NE_BC7ENC_DIR}/bc7enc.cpp" "${NE_BC7ENC_DIR}/bc7decomp.cpp" "${NE_BC7ENC_DIR}/rgbcx.cpp" )
    target_include_directories( ne_texture_codecs SYSTEM PUBLIC "${NE_BC7ENC_DIR}" )
    ne_third_party( ne_texture_codecs )

    # stb_image(Sean Barrett、MIT / パブリックドメイン)。画像の読み込み(実装は ne_cook の stb_image_impl.cpp)
    ne_fetch_file( "stb/stb_image.h" "https://raw.githubusercontent.com/nothings/stb/${NE_STB_COMMIT}/stb_image.h"
                   "dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020" "${NE_STB_DIR}" "stb_image.h" )
    # stb_image_write は tinyexr の zlib の圧縮(stbi_zlib_compress)のためだけに使う
    ne_fetch_file( "stb/stb_image_write.h" "https://raw.githubusercontent.com/nothings/stb/${NE_STB_COMMIT}/stb_image_write.h"
                   "5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b" "${NE_STB_DIR}" "stb_image_write.h" )
    add_library( ne_stb INTERFACE )
    target_include_directories( ne_stb SYSTEM INTERFACE "${NE_STB_DIR}" )

    # OpenEXR の読み込み: tinyexr v3.4.0(Syoyo Fujita、BSD-3-Clause)。zlib は stb のものを使う(実装は ne_cook の stb_image_impl.cpp)
    set( NE_TINYEXR_COMMIT "9b565f64599fe25accf6ba41245c07587c4fa7f4" )
    set( NE_TINYEXR_DIR "${NE_DEPS_DIR}/tinyexr" )
    foreach( entry
             "tinyexr.h|b1d33ca1350d64e2b9a199614991cffd45d7982ff3d68f107020a1230bde38ec"
             "exr_reader.hh|9e0bfef0487b9c3082165b2a637c75ef91d9fcc4aa55a5f32eb97f77db19f99b"
             "streamreader.hh|81f2d1502930ca9ca9957e7607c2a7924d3ef2fe4b08b1a4001245dc6d3fefb6"
             "LICENSE|de05ca4e0ae280559f372298eb2c0c2c0e0a8ec64e64e590859cd1b5b613d893" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 file_name )
        list( GET parts 1 hash )
        ne_fetch_file( "tinyexr/${file_name}" "https://raw.githubusercontent.com/syoyo/tinyexr/${NE_TINYEXR_COMMIT}/${file_name}" "${hash}"
                       "${NE_TINYEXR_DIR}" "${file_name}" )
    endforeach()
    add_library( ne_tinyexr INTERFACE )
    target_include_directories( ne_tinyexr SYSTEM INTERFACE "${NE_TINYEXR_DIR}" )

    # 音のデコーダー(ne_cook だけが使う): dr_libs(David Reid、パブリックドメイン / MIT-0)の dr_wav 0.14.7、dr_flac 0.13.5、
    # dr_mp3 0.7.5 と、stb_vorbis(上の stb と同じコミット)。実装は ne_cook の audio_decoders.cpp
    set( NE_DR_LIBS_COMMIT "e381981afa52800b9a3864df548353ff67252fbc" )
    set( NE_DR_LIBS_DIR "${NE_DEPS_DIR}/dr_libs" )
    foreach( entry
             "dr_wav.h|b36c32661cfbbfb1cc0beb19f7a9d2567065e5a297f64172dcebfff59885f37b"
             "dr_flac.h|bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546"
             "dr_mp3.h|bd539c0cafee96a73b6075607aa3caae375ca1eda7eeb8479b87b33b16212570"
             "LICENSE|dd1c647e6f767f8ff4b2dfae0fed314726600a01e0cf1ef556afddd5fa96ff15" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 file_name )
        list( GET parts 1 hash )
        ne_fetch_file( "dr_libs/${file_name}" "https://raw.githubusercontent.com/mackron/dr_libs/${NE_DR_LIBS_COMMIT}/${file_name}" "${hash}"
                       "${NE_DR_LIBS_DIR}" "${file_name}" )
    endforeach()
    add_library( ne_audio_decoders INTERFACE )
    target_include_directories( ne_audio_decoders SYSTEM INTERFACE "${NE_DR_LIBS_DIR}" )
    target_link_libraries( ne_audio_decoders INTERFACE ne_stb_vorbis )

    # 音のストリーミング用の Ogg Vorbis のエンコーダー(ne_cook だけが使う): libogg 1.3.6 と libvorbis 1.3.7(Xiph.Org、BSD-3-Clause)。
    # C のコードなので C を有効にする(Profile 構成の C の設定は C++ と同じにする)
    enable_language( C )
    if( DEFINED CMAKE_CXX_FLAGS_PROFILE AND NOT DEFINED CACHE{CMAKE_C_FLAGS_PROFILE} )
        set( CMAKE_C_FLAGS_PROFILE "${CMAKE_CXX_FLAGS_PROFILE}" CACHE STRING "" FORCE )
    endif()
    ne_fetch_archive( "ogg" "https://github.com/xiph/ogg/archive/refs/tags/v1.3.6.zip"
                      "71899c3d546e466d969794c93b6fa439cf1b19b9c6d80526b2a54bdf0e0cbedc" NE_OGG_ROOT )
    ne_fetch_archive( "vorbis" "https://github.com/xiph/vorbis/archive/refs/tags/v1.3.7.zip"
                      "0580e02b3a3e566fb2178c5536d7e47e04ea2e90ac47c742d152afc32324bef4" NE_VORBIS_ROOT )
    set( NE_OGG_DIR "${NE_OGG_ROOT}/ogg-1.3.6" )
    set( NE_VORBIS_DIR "${NE_VORBIS_ROOT}/vorbis-1.3.7" )
    set( NE_OGG_CONFIG_DIR "${NE_DEPS_DIR}/ogg_config" )   # configure が作る config_types.h の代わり
    file( CONFIGURE OUTPUT "${NE_OGG_CONFIG_DIR}/ogg/config_types.h" CONTENT [=[
#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__
#include <stdint.h>
typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;
#endif
]=] )
    set( ne_vorbis_sources )
    foreach( file_name mdct smallft block envelope window lsp lpc analysis synthesis psy info floor1 floor0 res0 mapping0 registry codebook
                       sharedbook lookup bitrate vorbisenc )
        list( APPEND ne_vorbis_sources "${NE_VORBIS_DIR}/lib/${file_name}.c" )
    endforeach()
    add_library( ne_vorbis_encoder STATIC "${NE_OGG_DIR}/src/bitwise.c" "${NE_OGG_DIR}/src/framing.c" ${ne_vorbis_sources} )
    target_include_directories( ne_vorbis_encoder SYSTEM PUBLIC "${NE_OGG_DIR}/include" "${NE_OGG_CONFIG_DIR}" "${NE_VORBIS_DIR}/include"
                                                         PRIVATE "${NE_VORBIS_DIR}/lib" )
    ne_third_party( ne_vorbis_encoder )
    if( NOT MSVC )
        target_link_libraries( ne_vorbis_encoder PUBLIC m )
        # libvorbis は負の数のシフトなどを含む(結果は正しい)。UBSan の検査から外す
        target_compile_options( ne_vorbis_encoder PRIVATE -fno-sanitize=undefined )
    endif()

    # FBX の読み込み: ufbx v0.23.1(Samuli Raivio、MIT / パブリックドメイン)。C の1ファイルを C++ としてコンパイルする
    # (C を有効にしなくてよい。Profile 構成の設定も C++ のものだけで済む)
    set( NE_UFBX_COMMIT "26a482ae66871d7de36eb722aa060bce95bce274" )
    set( NE_UFBX_DIR "${NE_DEPS_DIR}/ufbx" )
    foreach( entry
             "ufbx.c|4a956c26a708e40d82ecb0aeaee54da709d5ba7c144c9642174970059bda7e1d"
             "ufbx.h|f787be529af577efc04f3e3e735844a08556718dbb613d1211c2b313d72895dc"
             "LICENSE|0dd48ebadf52273c736256325c8f078c03c8bb4facee22a4122de0ad3f615391" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 file_name )
        list( GET parts 1 hash )
        ne_fetch_file( "ufbx/${file_name}" "https://raw.githubusercontent.com/ufbx/ufbx/${NE_UFBX_COMMIT}/${file_name}" "${hash}"
                       "${NE_UFBX_DIR}" "${file_name}" )
    endforeach()
    add_library( ne_ufbx STATIC "${NE_UFBX_DIR}/ufbx.c" )
    set_source_files_properties( "${NE_UFBX_DIR}/ufbx.c" PROPERTIES LANGUAGE CXX )
    target_include_directories( ne_ufbx SYSTEM PUBLIC "${NE_UFBX_DIR}" )
    ne_third_party( ne_ufbx )

    # ライトマップ用の UV の自動展開: xatlas(Jonathan Young、MIT)。ne_cook だけが使う
    set( NE_XATLAS_COMMIT "f700c7790aaa030e794b52ba7791a05c085faf0c" )
    set( NE_XATLAS_DIR "${NE_DEPS_DIR}/xatlas" )
    foreach( entry
             "source/xatlas/xatlas.cpp|0ed0283aad005c94738cb0cc4612dba264379d29dea5b3c9b242f2d4752d5df4"
             "source/xatlas/xatlas.h|e7675335ad8ab1c1cc9060ad153cf6b8ba2ee914282044eb5f02c49590218fbd"
             "LICENSE|2c16d5b1c2808277fe975b4f70f0fd9afc9b3bcf04e6c676665a82cb2d5579e3" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 source_path )
        list( GET parts 1 hash )
        get_filename_component( file_name "${source_path}" NAME )
        ne_fetch_file( "xatlas/${file_name}" "https://raw.githubusercontent.com/jpcy/xatlas/${NE_XATLAS_COMMIT}/${source_path}" "${hash}"
                       "${NE_XATLAS_DIR}" "${file_name}" )
    endforeach()
    add_library( ne_xatlas STATIC "${NE_XATLAS_DIR}/xatlas.cpp" )
    target_include_directories( ne_xatlas SYSTEM PUBLIC "${NE_XATLAS_DIR}" )
    ne_third_party( ne_xatlas )
endif()

# ---------------------------------------------------------------------------
# EnTT v3.16.0(ヘッダーのみ)
# ---------------------------------------------------------------------------
set( NE_ENTT_COMMIT "b4e58bdd364ad72246c123a0c28538eab3252672" )
ne_fetch_archive( entt
    "https://github.com/skypjack/entt/archive/${NE_ENTT_COMMIT}.zip"
    "c1b61133ca13398e1b7acef06c5e4a645181023b5bddf701194115dca72d5b6f"
    NE_ENTT_ROOT )

add_library( ne_entt INTERFACE )
target_include_directories( ne_entt SYSTEM INTERFACE "${NE_ENTT_ROOT}/entt-${NE_ENTT_COMMIT}/src" )
# EnTT は例外の設定で中身が変わり、MSVC では翻訳単位どうしで違うとリンクのエラーにする(#pragma detect_mismatch "entt.noexcept")。
# ne の中は例外なし、使う側は例外ありのこともあるので、EnTT はどちらでも例外を使わない形にそろえる(使う側にも伝える)
target_compile_definitions( ne_entt INTERFACE ENTT_NOEXCEPTION )

# ---------------------------------------------------------------------------
# enkiTS v1.12(ジョブシステム)
# ---------------------------------------------------------------------------
set( NE_ENKITS_COMMIT "0289cf6ffce86697e1f46cb4eeca1c946bffec71" )
ne_fetch_archive( enkits
    "https://github.com/dougbinks/enkiTS/archive/${NE_ENKITS_COMMIT}.zip"
    "3ebbade8fe6e110a0812ab3e9af73f01263aefc0c38e85647b27804412f897a5"
    NE_ENKITS_ROOT )

set( NE_ENKITS_DIR "${NE_ENKITS_ROOT}/enkiTS-${NE_ENKITS_COMMIT}" )

# enkiTS 付属の CMake は使わず、C++ のインターフェースだけをビルドする。
# ヘッダーは ne の実装(src/job)だけが読む(ne::job が enkiTS を隠す)
add_library( ne_enkits STATIC "${NE_ENKITS_DIR}/src/TaskScheduler.cpp" )
target_include_directories( ne_enkits SYSTEM PUBLIC "${NE_ENKITS_DIR}/src" )
ne_third_party( ne_enkits )
if( NOT WIN32 )
    find_package( Threads REQUIRED )
    target_link_libraries( ne_enkits PUBLIC Threads::Threads )
endif()

# ---------------------------------------------------------------------------
# yyjson 0.13.0(JSON の読み込み。シーンのファイル。MIT)
# ---------------------------------------------------------------------------
set( NE_YYJSON_COMMIT "6447536015f3d600f3d65323b10976103b337ca7" )
ne_fetch_archive( yyjson
    "https://github.com/ibireme/yyjson/archive/${NE_YYJSON_COMMIT}.zip"
    "66eefdb270c7dbb2d608f90f70c3ea08da70f6b2a3f4c9c4b0f1b5df6c0883a8"
    NE_YYJSON_ROOT )

set( NE_YYJSON_DIR "${NE_YYJSON_ROOT}/yyjson-${NE_YYJSON_COMMIT}" )

# C のライブラリだが、C++ としてもコンパイルできるので、C を有効にせずに C++ でビルドする。
# 書き出しは .gltf の画像の uri の書き換え(モデルの取り込み)だけが使う(シーンのファイルは小さな配列を1行に書きたいので、自前で書く)
set_source_files_properties( "${NE_YYJSON_DIR}/src/yyjson.c" PROPERTIES LANGUAGE CXX )
add_library( ne_yyjson STATIC "${NE_YYJSON_DIR}/src/yyjson.c" )
target_include_directories( ne_yyjson SYSTEM PUBLIC "${NE_YYJSON_DIR}/src" )
target_compile_definitions( ne_yyjson PUBLIC YYJSON_DISABLE_UTILS=1 )
ne_third_party( ne_yyjson )

# ---------------------------------------------------------------------------
# Jolt Physics v5.7.0(物理。MIT)
# ---------------------------------------------------------------------------
set( NE_JOLT_COMMIT "cf16769bb0ede9c45d57d06068ff0689e9702f5c" )
ne_fetch_archive( jolt
    "https://github.com/jrouwe/JoltPhysics/archive/${NE_JOLT_COMMIT}.zip"
    "f612cdaca369a5ba75bb08819486d2f62703f224a17e0c10d4846e4f4105a549"
    NE_JOLT_ROOT )

set( NE_JOLT_DIR "${NE_JOLT_ROOT}/JoltPhysics-${NE_JOLT_COMMIT}" )

# 付属の CMake(Build/)は使わず、Jolt/ のソースだけをビルドする。使わないもの:
#   GPU の計算(Compute/ の DX12・Vulkan・Metal・CPU の実装と Shaders/)、ObjectStream(JPH_OBJECT_STREAM)、
#   デバッグ描画(JPH_DEBUG_RENDERER)、プロファイラー(JPH_PROFILE_ENABLED)
# ヘッダーは ne の実装(engine/src/physics)だけが読む(ne::physics が Jolt を隠す)。
# 下の定義と命令セットは、Jolt のヘッダーを読むすべての翻訳単位で一致させる必要がある(PUBLIC)。
# Jolt を PRIVATE でリンクするのは ne_physics だけなので、命令セットの指定はエンジンの他の部分には広がらない
file( GLOB_RECURSE NE_JOLT_SOURCES CONFIGURE_DEPENDS "${NE_JOLT_DIR}/Jolt/*.cpp" )
list( FILTER NE_JOLT_SOURCES EXCLUDE REGEX "/Jolt/(Compute/(DX12|VK|MTL|CPU)|Shaders)/" )
list( FILTER NE_JOLT_SOURCES EXCLUDE REGEX "/Jolt/ObjectStream/(ObjectStream|TypeDeclarations)[^/]*\\.cpp$" )

add_library( ne_jolt STATIC ${NE_JOLT_SOURCES} )
target_include_directories( ne_jolt SYSTEM PUBLIC "${NE_JOLT_DIR}" )
target_compile_definitions( ne_jolt PUBLIC
    JPH_OBJECT_LAYER_BITS=16
    $<$<CONFIG:Debug>:JPH_DEBUG>   # Debug では Jolt の assert も有効になる
    # 命令セット: AVX2 世代(Haswell / Zen 以降。GTX 1060 と組み合わせる CPU を含む)
    JPH_USE_SSE4_1 JPH_USE_SSE4_2 JPH_USE_AVX JPH_USE_AVX2 JPH_USE_LZCNT JPH_USE_TZCNT JPH_USE_F16C JPH_USE_FMADD )
if( MSVC )
    target_compile_options( ne_jolt PUBLIC /arch:AVX2 )
else()
    target_compile_options( ne_jolt PUBLIC -mavx2 -mbmi -mpopcnt -mlzcnt -mf16c -mfma -mfpmath=sse )
    find_package( Threads REQUIRED )
    target_link_libraries( ne_jolt PUBLIC Threads::Threads )
endif()
ne_third_party( ne_jolt )

# ---------------------------------------------------------------------------
# HarfBuzz 14.3.1(文字の並べ方と、字の輪郭を GPU で直接描く harfbuzz-gpu。MIT 系の "Old MIT")
# ---------------------------------------------------------------------------
set( NE_HARFBUZZ_COMMIT "ab5ecbb83985034a76214ac0b2b833dcd590d774" )
ne_fetch_archive( harfbuzz
    "https://github.com/harfbuzz/harfbuzz/archive/${NE_HARFBUZZ_COMMIT}.zip"
    "f23a9b635f4bf5bf575be0affb36dd3eb341afb44e04d8a197435ad97b28611d"
    NE_HARFBUZZ_ROOT )

set( NE_HARFBUZZ_DIR "${NE_HARFBUZZ_ROOT}/harfbuzz-${NE_HARFBUZZ_COMMIT}" )

# 付属の CMake / meson は使わず、まとめ版のソース(harfbuzz-world.cc)を本体と GPU のライブラリだけでビルドする。
# フォントの読み込みも HarfBuzz の OpenType の実装で行う(FreeType は使わない)。
# ヘッダーは ne の実装(engine/src/ui)だけが読む。シェーダー(hb-gpu-fragment.hlsl)は ui.hlsl が取り込む
add_library( ne_harfbuzz STATIC "${NE_HARFBUZZ_DIR}/src/harfbuzz-world.cc" )
target_include_directories( ne_harfbuzz SYSTEM PUBLIC "${NE_HARFBUZZ_DIR}/src" )
target_compile_definitions( ne_harfbuzz PRIVATE HB_HAS_GPU )
if( MSVC )
    target_compile_options( ne_harfbuzz PRIVATE /bigobj )
endif()
ne_third_party( ne_harfbuzz )
set( NE_HARFBUZZ_SHADER_DIR "${NE_HARFBUZZ_DIR}/src" CACHE INTERNAL "" )

# ---------------------------------------------------------------------------
# Recast Navigation v1.6.0(NavMesh を作る Recast と、問い合わせる Detour。zlib)
# ---------------------------------------------------------------------------
set( NE_RECAST_COMMIT "6dc1667f580357e8a2154c28b7867bea7e8ad3a7" )
ne_fetch_archive( recast
    "https://github.com/recastnavigation/recastnavigation/archive/${NE_RECAST_COMMIT}.zip"
    "4562724394ae89f3e36f85c02f8d6df869994dc135f735e1d13a59ffc9c75b7e"
    NE_RECAST_ROOT )

set( NE_RECAST_DIR "${NE_RECAST_ROOT}/recastnavigation-${NE_RECAST_COMMIT}" )

# 付属の CMake は使わず、Recast/・Detour/・DetourTileCache/ のソースだけをビルドする(DetourCrowd・DebugUtils・RecastDemo は使わない。
# 群衆の動きは ne が ECS の上に作る)。ヘッダーは ne の実装(engine/src/nav)だけが読む(ne::nav が Recast を隠す)。
# dtPolyRef は 32 bit(既定。タイル + 多角形の番号で 22 bit)
# DetourTileCache: 動く障害物で NavMesh のタイルを作り直す(タイルの中間データは FastLZ(MIT。RecastDemo/Contrib)で縮める)
file( GLOB NE_RECAST_SOURCES CONFIGURE_DEPENDS "${NE_RECAST_DIR}/Recast/Source/*.cpp" "${NE_RECAST_DIR}/Detour/Source/*.cpp"
      "${NE_RECAST_DIR}/DetourTileCache/Source/*.cpp" )
# fastlz.c は自分のヘッダーを読まないので、C の名前で作るように extern "C" で包んだ C++ のファイルから読む
set( NE_FASTLZ_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/ne_fastlz.cpp" )
file( CONFIGURE OUTPUT "${NE_FASTLZ_SOURCE}" CONTENT "extern \"C\"\n{\n#include \"fastlz.c\"\n}\n" )
add_library( ne_recast STATIC ${NE_RECAST_SOURCES} "${NE_FASTLZ_SOURCE}" )
target_include_directories( ne_recast SYSTEM PUBLIC "${NE_RECAST_DIR}/Recast/Include" "${NE_RECAST_DIR}/Detour/Include"
                            "${NE_RECAST_DIR}/DetourTileCache/Include" "${NE_RECAST_DIR}/RecastDemo/Contrib/fastlz" )
ne_third_party( ne_recast )
# nav_query の area_filter が passFilter を上書きする(dtQueryFilter を仮想にする)
target_compile_definitions( ne_recast PUBLIC DT_VIRTUAL_QUERYFILTER )

# ---------------------------------------------------------------------------
# doctest v2.5.3(テストのフレームワーク。ヘッダーのみ、MIT)。ne のテストと、NE_TEST_FRAMEWORK のときゲームのテスト(ne::doctest)が使う
# ---------------------------------------------------------------------------
if( NE_BUILD_TESTS OR NE_TEST_FRAMEWORK )
    set( NE_DOCTEST_COMMIT "2d0a9359a60c51affe2a9bebb1be1dca47868151" )
    set( NE_DOCTEST_DIR "${NE_DEPS_DIR}/doctest" )
    set( NE_DOCTEST_URL "https://raw.githubusercontent.com/doctest/doctest/${NE_DOCTEST_COMMIT}" )
    ne_fetch_file( "doctest/doctest.h" "${NE_DOCTEST_URL}/doctest/doctest.h"
                   "cfd518a3ef90f67e1f3ba514df23fb3627437de1a2feeba78cf5062a40021421" "${NE_DOCTEST_DIR}/doctest" "doctest.h" )
    ne_fetch_file( "doctest/LICENSE.txt" "${NE_DOCTEST_URL}/LICENSE.txt"
                   "0fe0b331fa1513dcce8604ff1fa925f32d1cea17d8aeb1c2471fad40d291adc5" "${NE_DOCTEST_DIR}" "LICENSE.txt" )
    add_library( ne_doctest INTERFACE )
    target_include_directories( ne_doctest SYSTEM INTERFACE "${NE_DOCTEST_DIR}" )
    # 例外なしで使う(REQUIRE が失敗しても、テストは止まらずに続きが動く)。
    # 標準のヘッダーを読む(std を自前で前方宣言させない。MSVC の string_view の << は ostream の定義が要る)
    target_compile_definitions( ne_doctest INTERFACE DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS DOCTEST_CONFIG_USE_STD_HEADERS )
    add_library( ne::doctest ALIAS ne_doctest )
endif()

if( NE_BUILD_TESTS )
    # BC6H の展開: bcdec(Sergii Kudlai、MIT / Unlicense)。テストが環境マップの圧縮を確認するのに使う
    set( NE_BCDEC_COMMIT "80859ed3b7afb1c527a2a99d70c61457bea72d0c" )
    set( NE_BCDEC_DIR "${NE_DEPS_DIR}/bcdec" )
    foreach( entry
             "bcdec.h|134520764d96f70a27db814173616c89ad85db95fbd3328417c7a8c77e7ca189"
             "LICENSE|2414c782587f6e96661cb0d19d752432ddecfcc1a221b4cb12bc2253a54dc5ac" )
        string( REPLACE "|" ";" parts "${entry}" )
        list( GET parts 0 file_name )
        list( GET parts 1 hash )
        ne_fetch_file( "bcdec/${file_name}" "https://raw.githubusercontent.com/iOrange/bcdec/${NE_BCDEC_COMMIT}/${file_name}" "${hash}"
                       "${NE_BCDEC_DIR}" "${file_name}" )
    endforeach()
    add_library( ne_bcdec INTERFACE )
    target_include_directories( ne_bcdec SYSTEM INTERFACE "${NE_BCDEC_DIR}" )
endif()
