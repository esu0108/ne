#pragma once

// レンダーパイプラインのファイル(.nrp。render_pipeline_desc の定義をそのまま書いたもの。ne_cook が種類 render_pipeline として
// 文字のままコピーする)。ゲームはランタイム設定が指すものを読んで runtime_desc::pipeline に入れ(ne/app/runtime_settings.h)、
// エディタは元ファイルを読み書きする。

#include "ne/core/result.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace ne::app
{
    inline constexpr std::string_view pipeline_asset_type = "render_pipeline";

    // 元ファイルを読み、書き方を確認して文字を返す
    result<std::string> read_pipeline_file( const std::filesystem::path& file );
    // 書く(一度別の名前に書いてから置き換える。フォルダが無ければ作る)
    result<void> write_pipeline_file( const std::filesystem::path& file, std::string_view text );
}
