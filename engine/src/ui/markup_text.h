#pragma once

// .nui の要素の間に書いた文字を、表示する文字にする(src/ui だけが読む)。空白と改行の扱いは要素の white-space で決まるので、
// markup が作ったときの文字に加えて、書いたままの文字も document が持ち、スタイルが変わったら作り直す

#include "ne/ui/style.h"

#include <string>
#include <string_view>

namespace ne::ui
{
    // &lt; &gt; &amp; &quot; &apos; &#10; を文字に直す(only_newline なら &#10; だけ)
    std::string decode_markup_entities( std::string_view s, bool only_newline );

    // raw: タグの間の文字(&lt; などのまま)。rich なら &lt; などはリッチテキストの側が読むので、&#10; だけを直す
    std::string markup_text( std::string_view raw, white_space_collapse collapse, bool rich );
}
