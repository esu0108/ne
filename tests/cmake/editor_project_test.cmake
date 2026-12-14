# ne_editor_project_text()(ne_deploy_editor() が editor_project.txt に書く中身)のテスト。cmake -DNE_SOURCE_DIR=<ne> -P で動かす
include( "${NE_SOURCE_DIR}/cmake/ne_editor.cmake" )

function( expect actual expected )
    if( NOT "${actual}" STREQUAL "${expected}" )
        message( FATAL_ERROR "ne_editor_project_text:\n  期待: ${expected}\n  結果: ${actual}" )
    endif()
endfunction()

set( CMAKE_CURRENT_SOURCE_DIR "/game" )

ne_editor_project_text( none "" "" )
expect( "${none}" "" )

ne_editor_project_text( assets assets "" )
expect( "${assets}" "source_assets=/game/assets\n" )

ne_editor_project_text( both assets/ "src;tools/../editor;/abs/code" )

ne_editor_project_text( code_only "" src )
expect( "${code_only}" "code=/game/src\n" )
expect( "${both}" "source_assets=/game/assets/\ncode=/game/src\ncode=/game/editor\ncode=/abs/code\n" )
