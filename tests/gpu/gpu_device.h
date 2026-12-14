#pragma once

// GPU のテストで分け合うデバイス(プロセスに 1 つ)。作れなければ nullptr で、理由は gpu_error()。
// GPU が要るテストは組 gpu_suite に入れる(TEST_CASE( "…" * doctest::test_suite( test::gpu_suite ) ))。GPU を使えなければ
// main(gpu_main.cpp)がその組を飛ばす(doctest の skipped に数え、ctest では Skipped)。だから組の中では gpu() は必ずある

#include "ne/rhi/device.h"

#include <string>

namespace ne::test
{
    inline constexpr const char* gpu_suite = "gpu";

    rhi::device* gpu();
    const std::string& gpu_error();
}
