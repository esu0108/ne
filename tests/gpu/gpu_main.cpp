// ne_gpu_tests の main。GPU を使えなければ、GPU の組(gpu_device.h の gpu_suite)を飛ばす。
// 飛ばしたものは doctest の要約の skipped に数え、終わりのコードを skipped_exit_code にする(ctest の SKIP_RETURN_CODE。CI では Skipped と出る)
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "gpu_device.h"

#include <iostream>

namespace
{
    constexpr int skipped_exit_code = 77;
}

int main( int argc, char** argv )
{
    doctest::Context context( argc, argv );
    const bool available = ne::test::gpu() != nullptr;
    if( !available )
    {
        std::cout << "[ne_gpu_tests] GPU を使えないので、組 \"" << ne::test::gpu_suite << "\" のテストを飛ばす: " << ne::test::gpu_error() << "\n";
        context.addFilter( "test-suite-exclude", ne::test::gpu_suite );
    }
    const int status = context.run();
    if( context.shouldExit() || status != 0 || available )
    {
        return status;
    }
    return skipped_exit_code;
}
