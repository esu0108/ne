#pragma once

// 言語のタグ(BCP 47。"ja-JP"、"zh-Hant-TW" など)。言語ごとに違うもの(フォントの並び、テキスト)を引くときに使う。

#include <string>
#include <string_view>
#include <vector>

namespace ne
{
    // tag を詳しいものから順に短くした並び(小文字、区切りは -)。"zh_Hant_TW" → { "zh-hant-tw", "zh-hant", "zh" }。空なら空
    std::vector<std::string> language_fallbacks( std::string_view tag );
}
