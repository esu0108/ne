#pragma once

// OS のクリップボード(文字だけ。UTF-8)。メインスレッド以外からも呼べる(短い間だけクリップボードを開く)

#include <string>
#include <string_view>

namespace ne::platform
{
    // クリップボードの文字列(UTF-8。文字が無ければ空)
    std::string clipboard_text();

    // クリップボードに文字列を書く(失敗したら false。ほかのアプリが開いている、など)
    bool set_clipboard_text( std::string_view utf8 );
}
