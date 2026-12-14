add_executable( ne_cook_cli main.cpp )
target_link_libraries( ne_cook_cli PRIVATE ne_cook )
ne_engine_code( ne_cook_cli )
set_target_properties( ne_cook_cli PROPERTIES
    OUTPUT_NAME "ne_cook"
    FOLDER "tools" )

# Windows: 環境(HDR のパノラマ)を GPU でベイクする(D3D12。シェーダーは隣の shaders/ne_cook.*.cso)
if( NE_FULL_BUILD )
    target_link_libraries( ne_cook_cli PRIVATE ne_cook_gpu ne )
    target_compile_definitions( ne_cook_cli PRIVATE NE_COOK_GPU=1 )
    ne_deploy_runtime( ne_cook_cli )
endif()
