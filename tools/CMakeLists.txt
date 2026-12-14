add_subdirectory( cook )
add_subdirectory( cook_cli )
add_subdirectory( project )
# ランチャーは ne を直接ビルドするときだけ(ゲームのプロジェクトが ne をライブラリとして入れるときは作らない)
if( NE_FULL_BUILD AND ne_IS_TOP_LEVEL )
    add_subdirectory( launcher )   # D3D12 と Win32 を使う
endif()
