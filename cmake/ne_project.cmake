# ne_project(とランチャー)と合わせて使う関数と、ゲームの実行ファイルの設定

# ランチャーが起動する実行ファイルとして target を記録する。ゲーム(ゲームを実行)とエディタ(EDITOR。エディタを開く)に 1 つずつ。
# 構成のときに <ビルドのフォルダ>/ne_project/<構成>/executable.txt(EDITOR なら editor_executable.txt)へ実行ファイルのパスを書き出す
function( ne_project_executable target )
    cmake_parse_arguments( PARSE_ARGV 1 arg "EDITOR" "" "" )
    if( arg_UNPARSED_ARGUMENTS )
        message( FATAL_ERROR "ne_project_executable: 知らない引数 ${arg_UNPARSED_ARGUMENTS}(EDITOR だけ)" )
    endif()
    set( file_name "executable.txt" )
    if( arg_EDITOR )
        set( file_name "editor_executable.txt" )
    endif()
    file( GENERATE
        OUTPUT "${CMAKE_BINARY_DIR}/ne_project/$<CONFIG>/${file_name}"
        CONTENT "$<TARGET_FILE:${target}>" )
endfunction()

# 実行ファイルにアイコンを埋め込む(リソースの ID 1。エクスプローラーとタスクバー、ウィンドウ: platform::window が使う)。
#   ne_add_icon( <target> [<.ico>] )
# .ico を省くか、そのファイルが無ければ ne の既定のアイコン(tools/icons/ne.ico)。相対パスは呼んだ CMakeLists.txt のフォルダから
function( ne_add_icon target )
    set( icon "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/icons/ne.ico" )
    if( ARGC GREATER 1 )
        cmake_path( ABSOLUTE_PATH ARGV1 BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE chosen )
        if( EXISTS "${chosen}" )
            set( icon "${chosen}" )
        else()
            message( STATUS "[ne] ${target}: アイコン ${chosen} がありません。ne の既定のアイコンを使います" )
        endif()
    endif()
    cmake_path( NORMAL_PATH icon )
    set( rc "${CMAKE_CURRENT_BINARY_DIR}/ne_icons/${target}.rc" )
    file( CONFIGURE OUTPUT "${rc}" CONTENT "#pragma code_page(65001)\n1 ICON \"${icon}\"\n" )
    set_source_files_properties( "${rc}" PROPERTIES OBJECT_DEPENDS "${icon}" )
    target_sources( ${target} PRIVATE "${rc}" )
endfunction()

# 起動してもコンソールを出さない(WIN32 のサブシステム)。入口は WinMain ではなく main() のまま。
# ログは OutputDebugString にも出るので、Visual Studio でデバッグすれば出力ウィンドウで読める
#   ne_hide_console( <target> )
function( ne_hide_console target )
    set_target_properties( ${target} PROPERTIES WIN32_EXECUTABLE TRUE )
    target_link_options( ${target} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/ENTRY:mainCRTStartup> )
endfunction()
