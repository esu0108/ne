# ne_collect_assets()(ne_add_assets( … DIRECTORY ) が使う)のテスト。cmake -DNE_SOURCE_DIR=<ne> -P で動かす
include( "${NE_SOURCE_DIR}/cmake/ne_assets.cmake" )

set( root "${CMAKE_CURRENT_BINARY_DIR}/collect_assets_test" )
file( REMOVE_RECURSE "${root}" )
foreach( file
         models/cube.gltf models/cube.gltf.nmeta models/cube.bin models/textures/wood.png
         sounds/hit.WAV.txt sounds/hit.wav fonts/ui.ttf ui/hud.nui ui/hud.nss
         drafts/old.gltf readme.md sky.hdr )
    file( WRITE "${root}/${file}" "" )
endforeach()

function( expect actual expected )
    if( NOT "${actual}" STREQUAL "${expected}" )
        message( FATAL_ERROR "ne_collect_assets:\n  期待: ${expected}\n  結果: ${actual}" )
    endif()
endfunction()

ne_collect_assets( all "${root}" )
# 画像も集める(.gltf が使う画像かどうかは ne_cook が見て、子アセットになるものは飛ばす)
expect( "${all}" "drafts/old.gltf;fonts/ui.ttf;models/cube.gltf;models/textures/wood.png;sky.hdr;sounds/hit.wav;ui/hud.nss;ui/hud.nui" )

ne_collect_assets( kept "${root}" EXCLUDE "^drafts/" "\\.hdr$" )
expect( "${kept}" "fonts/ui.ttf;models/cube.gltf;models/textures/wood.png;sounds/hit.wav;ui/hud.nss;ui/hud.nui" )

file( REMOVE_RECURSE "${root}" )
message( STATUS "ne_collect_assets: ok" )
