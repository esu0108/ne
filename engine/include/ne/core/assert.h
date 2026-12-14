#pragma once

// 前提条件の確認(NE_ASSERT など。Debug でだけ有効)と、続けられない誤り(fatal_error())。

namespace ne::detail
{
    // [[noreturn]] にしない: NE_ASSERT_FAIL の後に Release 用の後始末(return など)を書くので、Debug でそこが
    // 「制御が渡らないコード」(MSVC C4702)にならないように
    void assert_failed( const char* expression, const char* file, int line );
    // 続けられない誤り(ビルドの種類によらない): message をログに出して止める(デバッガがあれば止まる)
    [[noreturn]] void fatal_error( const char* message );
}

// 前提条件の違反を検出する。NE_ENABLE_ASSERT が定義されたビルド(Debug)でだけ有効
#if defined( NE_ENABLE_ASSERT )
#define NE_ASSERT( expression )                                              \
    do                                                                       \
    {                                                                        \
        if( !( expression ) )                                                \
        {                                                                    \
            ::ne::detail::assert_failed( #expression, __FILE__, __LINE__ );  \
        }                                                                    \
    } while( false )
// 到達してはいけない場所(無効なハンドルなど)
#define NE_ASSERT_FAIL( message ) ::ne::detail::assert_failed( message, __FILE__, __LINE__ )
#else
#define NE_ASSERT( expression ) ( (void)0 )
#define NE_ASSERT_FAIL( message ) ( (void)0 )
#endif
