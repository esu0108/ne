#include "ne/core/result.h"

#include <format>

namespace ne::detail
{
    void bad_result_access( const ne::error* failure )
    {
        if( failure != nullptr )
        {
            fatal_error( std::format( "失敗した result の値を読みました(失敗の内容: {})", failure->message ).c_str() );
        }
        fatal_error( "成功した result のエラーを読みました" );
    }
}
