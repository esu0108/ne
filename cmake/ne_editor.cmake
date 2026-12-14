# エディタとランチャー(ne のツールの実行ファイル)の配置。ゲームの実行ファイルには使わない
# (ゲームは ne_project_executable() と ne_add_icon()。cmake/ne_project.cmake)

# editor_project.txt の中身(1 行に「キー=値」。相対のフォルダは CMAKE_CURRENT_SOURCE_DIR から)。テストが cmake -P で呼ぶ
#   ne_editor_project_text( <出力の変数> <元のアセットのフォルダ(空なら無し)> <コードのフォルダのリスト> )
# (空になりうる値を位置で渡す: キーワードの後ろが空だと cmake_parse_arguments が警告する。CMP0174)
function( ne_editor_project_text out_var source_assets code_folders )
    set( text "" )
    if( source_assets )
        cmake_path( ABSOLUTE_PATH source_assets BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE folder )
        string( APPEND text "source_assets=${folder}\n" )
    endif()
    foreach( code IN LISTS code_folders )
        cmake_path( ABSOLUTE_PATH code BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE folder )
        string( APPEND text "code=${folder}\n" )
    endforeach()
    set( ${out_var} "${text}" PARENT_SCOPE )
endfunction()

# エディタの実行ファイル(ランチャーも)の隣の editor/fonts/ に、UI のフォント(表のフォントを全部。cmake/ne_languages.cmake)とライセンスを置く
# (ne/editor/editor_fonts.h)。エディタは自分のテキストと、ユーザーが書いた名前(どの言語でも)を出すので、言語で絞らない。
# 並べる順は OS の UI の言語で決める。アイコンは ne の既定のもの(ne_add_icon())。ゲームの実行ファイルには呼ばない
#   ne_deploy_editor( <target> [SOURCE_ASSETS <元のアセットのフォルダ>] [CODE <コードのフォルダ>...] )
# SOURCE_ASSETS を渡すと、エディタがシーンをそこに保存する(隣の editor_project.txt。ne/editor/editor_app.h)
# CODE を渡すと、エディタでアセットの名前を変えた・動かしたとき、そのフォルダのコードの中の古い名前を知らせる
function( ne_deploy_editor target )
    cmake_parse_arguments( PARSE_ARGV 1 arg "" "SOURCE_ASSETS" "CODE" )
    if( arg_UNPARSED_ARGUMENTS )
        message( FATAL_ERROR "ne_deploy_editor: 知らない引数 ${arg_UNPARSED_ARGUMENTS}(SOURCE_ASSETS <フォルダ> と CODE <フォルダ>... だけ)" )
    endif()
    ne_add_icon( ${target} )
    add_custom_command( TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/editor/fonts"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${NE_FONT_FILES} "$<TARGET_FILE_DIR:${target}>/editor/fonts/"
        VERBATIM )
    # 元のアセットのフォルダ(エディタがシーンを保存する所)とコードのフォルダ。エディタの隣の editor_project.txt に書く
    ne_editor_project_text( text "${arg_SOURCE_ASSETS}" "${arg_CODE}" )
    if( text )
        file( GENERATE OUTPUT "$<TARGET_FILE_DIR:${target}>/editor_project.txt" CONTENT "${text}" )
    endif()
endfunction()
