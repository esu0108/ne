#pragma once

// 同じ document の中で、アプリの要素より必ず手前に出すウィジェットの z-index(src/ui だけが読む)。
// アプリの z-index がいくつでも手前になるように、int の大きい方から順に使う

#include <limits>

namespace ne::ui
{
    inline constexpr int tooltip_z_index = std::numeric_limits<int>::max();   // 一番手前(ダイアログの中のウィジェットにも出るので)
    inline constexpr int dialog_z_index = tooltip_z_index - 1;
}
