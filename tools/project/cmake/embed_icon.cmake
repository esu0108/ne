# 既定のアイコン(tools/icons/ne.ico)を、C++ のバイトの配列にして .cpp に書く(ne::project::default_icon())。
#   cmake -DINPUT=<.ico> -DOUTPUT=<出力の .cpp> -P embed_icon.cmake
file( READ "${INPUT}" hex HEX )
string( LENGTH "${hex}" hex_length )
math( EXPR size "${hex_length} / 2" )
string( REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}" )
string( REGEX REPLACE "((0x[0-9a-f][0-9a-f],){32})" "\\1\n            " bytes "${bytes}" )
set( body "// 生成したファイル(tools/project/cmake/embed_icon.cmake)。手で直さない
#include \"ne/project/icon.h\"

namespace ne::project
{
    namespace
    {
        constexpr unsigned char icon_bytes[] = {
            ${bytes}
        };
    }

    std::span<const std::byte> default_icon() noexcept
    {
        return std::as_bytes( std::span( icon_bytes, ${size} ) );
    }
}
" )
if( EXISTS "${OUTPUT}" )
    file( READ "${OUTPUT}" current )
    if( current STREQUAL body )
        return()
    endif()
endif()
file( WRITE "${OUTPUT}" "${body}" )
