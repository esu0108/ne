# シェーダーの事前コンパイル
#
# ne_add_shaders( <ターゲット>
#     SHADERS <hlsl>:<エントリ>:<プロファイル>:<出力名> ...
#     [INCLUDE_DIRECTORIES <フォルダ> ...] )   # 追加の include パス
#
# 例: ne_add_shaders( triangle SHADERS "shaders/triangle.hlsl:main_vs:vs_6_0:triangle.vs" )
# 出力: <NE_OUTPUT_DIRECTORY>/shaders/<出力名>.cso(実行ファイルのフォルダ。ne_deploy_runtime() が実行ファイルをそこに置く)
#
# エンジン共通のシェーダーヘッダーは #include "ne/xxx.hlsli"、C++ と共有する定義は #include "ne/interop/xxx.h" で読み込める。
# 読み込んだヘッダーは DXC の依存ファイル(-MD)で追い、変わったらコンパイルし直す。

set( ne_shader_include_dir "${CMAKE_CURRENT_LIST_DIR}/../engine/shaders" )
cmake_path( NORMAL_PATH ne_shader_include_dir )
set( NE_SHADER_INCLUDE_DIR "${ne_shader_include_dir}" CACHE INTERNAL "" )   # 使う側のフォルダから呼ぶ ne_add_shaders() も読む

function( ne_add_shaders target )
    cmake_parse_arguments( PARSE_ARGV 1 arg "" "" "SHADERS;INCLUDE_DIRECTORIES" )
    set( extra_includes "" )
    foreach( directory IN LISTS arg_INCLUDE_DIRECTORIES )
        list( APPEND extra_includes -I "${directory}" )
    endforeach()

    set( output_dir "${NE_OUTPUT_DIRECTORY}/shaders" )
    set( outputs "" )

    foreach( entry IN LISTS arg_SHADERS )
        string( REPLACE ":" ";" parts "${entry}" )
        list( LENGTH parts part_count )
        if( NOT part_count EQUAL 4 )
            message( FATAL_ERROR "ne_add_shaders: 形式は <hlsl>:<エントリ>:<プロファイル>:<出力名> です: ${entry}" )
        endif()
        list( GET parts 0 source )
        list( GET parts 1 entry_point )
        list( GET parts 2 profile )
        list( GET parts 3 output_name )

        cmake_path( ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE )
        set( output "${output_dir}/${output_name}.cso" )
        set( depfile "${CMAKE_CURRENT_BINARY_DIR}/shaders/$<CONFIG>/${output_name}.d" )
        set( dxc_options -T ${profile} -E ${entry_point} -HV 2021 -WX -I "${NE_SHADER_INCLUDE_DIR}" ${extra_includes} )

        add_custom_command(
            OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}" "${CMAKE_CURRENT_BINARY_DIR}/shaders/$<CONFIG>"
            # 依存ファイルだけを書く(-MD はコンパイルしない)
            COMMAND "${NE_DXC_EXECUTABLE}" ${dxc_options} -MD -MF "${depfile}" -Fo "${output}" "${source}"
            COMMAND "${NE_DXC_EXECUTABLE}" ${dxc_options}
                "$<IF:$<CONFIG:Debug>,-Od;-Zi;-Qembed_debug,-O3>"
                -Fo "${output}"
                "${source}"
            DEPENDS "${source}"
            DEPFILE "${depfile}"
            COMMENT "[ne] シェーダー: ${output_name} (${profile})"
            COMMAND_EXPAND_LISTS
            VERBATIM )

        list( APPEND outputs "${output}" )
    endforeach()

    add_custom_target( ${target}_shaders DEPENDS ${outputs} )
    set_target_properties( ${target}_shaders PROPERTIES FOLDER "shaders" )
    add_dependencies( ${target} ${target}_shaders )
endfunction()

# 実行ファイルを NE_OUTPUT_DIRECTORY(エンジンのシェーダーとアセットのあるフォルダ)に置き、
# Agility SDK のランタイム(D3D12Core.dll など)をその隣の D3D12/ に配置する
function( ne_deploy_runtime target )
    set_target_properties( ${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${NE_OUTPUT_DIRECTORY}" )
    add_custom_command( TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/D3D12"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${NE_AGILITY_SDK_BIN_DIR}/D3D12Core.dll"
            "${NE_AGILITY_SDK_BIN_DIR}/d3d12SDKLayers.dll"
            "$<TARGET_FILE_DIR:${target}>/D3D12/"
        VERBATIM )
endfunction()
