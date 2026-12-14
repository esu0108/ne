#pragma once

// 組み込みの render_feature の実装ファイルが共有するもの。種類(名前と作り方)は ne/render/builtin_features.h で、
// 定義はそれぞれの機能の実装ファイルの最後にある(登録しない機能のコードは実行ファイルに入らない)。
// 組み込みの機能も、ユーザーの機能と同じ公開 API だけで作る(エンジン専用の近道を使わない)。

#include "ne/render/render_feature.h"

#include <memory>

namespace ne::render::features
{
    using feature_result = result<std::unique_ptr<render_feature>>;
}
