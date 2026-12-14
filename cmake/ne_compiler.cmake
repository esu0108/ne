# コンパイラごとの設定。
#
# 本来の対象は Windows + MSVC。MSVC 以外(Linux の GCC / Clang)は、テストを ThreadSanitizer などで動かすためだけに使う。
#
#   ne_public_options          ne を使うコードにも伝える設定(ne_core が PUBLIC で伝える)。C++20、ソースは UTF-8、
#                              構成ごとの定義(NE_DEBUG・NE_ENABLE_ASSERT・NE_PROFILE。公開ヘッダーの inline の中身が変わるので、
#                              ne とそれを使うコードで揃える)
#   ne_compiler_options        ne の中だけの設定(例外なし、Windows のヘッダーの定義など)。使う側には伝えない。
#                              ne の公開ヘッダーは、例外ありでもなしでもコンパイルできるように書く
#   ne_engine_code( t )        ne の中のコード(エンジン・ツール・テスト): ne_compiler_options と ne_enable_warnings
#   ne_enable_warnings( t )    警告を最大にし、警告をエラーにする
#   ne_third_party( t )        外部ライブラリの設定(例外なし。警告は出さない)

add_library( ne_public_options INTERFACE )
target_compile_features( ne_public_options INTERFACE cxx_std_20 )
if( MSVC )
    target_compile_options( ne_public_options INTERFACE /utf-8 )   # 公開ヘッダーのコメントは UTF-8(日本語)
endif()

add_library( ne_compiler_options INTERFACE )
target_link_libraries( ne_compiler_options INTERFACE ne_public_options )
if( MSVC )
    target_compile_options( ne_compiler_options INTERFACE /permissive- /Zc:__cplusplus /EHs-c- /MP )
    target_compile_definitions( ne_compiler_options INTERFACE
        _HAS_EXCEPTIONS=0
        UNICODE _UNICODE
        NOMINMAX WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0A00 )
else()
    target_compile_options( ne_compiler_options INTERFACE -fno-exceptions )
endif()

# Ninja は cl の /showIncludes の行を rules.ninja の接頭辞とバイトで比べて、ヘッダーの依存を記録する。
# 日本語などの cl では接頭辞に英数字以外の字が入り、cl はその行をコンソールの出力のコードページで書くので、
# configure のときと Visual Studio の中のビルドのときでバイトが違って一致せず、依存が記録されない
# (ヘッダーだけを変えても .cpp がコンパイルし直されない。ビルドは成功するので気づきにくい)。
if( MSVC AND CMAKE_GENERATOR MATCHES "Ninja" )
    set( ne_show_includes_prefix "${CMAKE_CXX_CL_SHOWINCLUDES_PREFIX}" )
    string( REGEX MATCH "^[ -~]*$" ne_prefix_is_ascii "${ne_show_includes_prefix}" )
    if( NOT ne_show_includes_prefix STREQUAL "" AND ne_prefix_is_ascii STREQUAL "" )
        message( WARNING
            "[ne] cl の /showIncludes の接頭辞が英数字だけではありません(\"${ne_show_includes_prefix}\")。"
            "Visual Studio の中から Ninja でビルドすると、ヘッダーの依存が記録されず、ヘッダーを変えても .cpp がコンパイルし直されません。"
            "Visual Studio Installer で英語の言語パックを入れてから、CMake のキャッシュを削除して再構成してください"
            "(CMakePresets.json の windows-debug などは VSLANG=1033 で cl を英語にします)。README の「日本語などの Visual Studio」を参照。" )
    endif()
endif()

target_compile_definitions( ne_public_options INTERFACE
    $<$<CONFIG:Debug>:NE_DEBUG;NE_ENABLE_ASSERT>
    $<$<CONFIG:Profile>:NE_PROFILE> )

function( ne_enable_warnings target )
    if( MSVC )
        target_compile_options( ${target} PRIVATE /W4 /WX )
    else()
        target_compile_options( ${target} PRIVATE -Wall -Wextra -Wshadow -Wno-missing-field-initializers -Werror )
    endif()
endfunction()

function( ne_engine_code target )
    target_link_libraries( ${target} PRIVATE ne_compiler_options )
    ne_enable_warnings( ${target} )
endfunction()

function( ne_third_party target )
    if( MSVC )
        target_compile_definitions( ${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _HAS_EXCEPTIONS=0 _CRT_SECURE_NO_WARNINGS )
        target_compile_options( ${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/EHs-c-> /utf-8 /W0 )
    else()
        # 圧縮器などは -O0 だとテストが数分かかるので、Debug でも最適化する
        target_compile_options( ${target} PRIVATE -fno-exceptions -w $<$<CONFIG:Debug>:-O2> )
    endif()
    set_target_properties( ${target} PROPERTIES FOLDER "third_party" )
endfunction()
