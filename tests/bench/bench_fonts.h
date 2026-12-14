#pragma once

// ne_bench の UI とエディタの計測が使うフォント(tests/assets の Noto Sans JP を、既定の系統として 1 つ持つ)。
// 文字を並べる重さも測るため、本物のフォントで並べる。初めて呼んだときに読む(読めなければ止める)

#include "ne/ui/font_library.h"

namespace ne::bench
{
    const ui::font_library& bench_fonts();
}
