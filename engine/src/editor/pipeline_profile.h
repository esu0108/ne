#pragma once

// GPU プロファイラに出すものを、パイプラインのレポートと測った時間からまとめる(pipeline_timeline が使う。画面とは別に確認できる)。
//
// - パス: グラフの順。エディタのツールの機能(editor_ で始まる id)のパスと、グラフから除いたパスは入れない(除いた数は数える)
// - 時間: 測った時間を (機能, 名前) で引く(同じ組が続けばその順に)。キューは実際に動いたもの。測っていなければ、動く順に
//   1 ms ずつ並べる(measured が false)
// - 数字: フレームのトータル(最初の始まりから最後の終わりまで)、キューごとの合計、Compute の並走(compute の区間と graphics の
//   区間の和の重なり)、機能ごとの合計(出てきた順)

#include "ne/app/application.h"

#include <string>
#include <vector>

namespace ne::editor
{
    struct profile_pass
    {
        std::string name;
        std::string scope;
        render::queue_type queue = render::queue_type::graphics;
        float start_ms = 0.0f;
        float ms = 0.0f;
        std::vector<u32> reads;    // リソースの番号(pipeline_profile::resources)
        std::vector<u32> writes;
    };

    struct profile_feature
    {
        std::string scope;
        float ms = 0.0f;
    };

    struct pipeline_profile
    {
        std::vector<profile_pass> passes;
        std::vector<std::string> resources;   // 名前
        std::vector<profile_feature> features;
        bool measured = false;
        std::size_t culled = 0;
        float begin_ms = 0.0f;
        float end_ms = 0.0f;
        float graphics_ms = 0.0f;
        float compute_ms = 0.0f;
        float overlap_ms = 0.0f;
        u64 signature = 0;   // パスの名前と機能の並び、測ったか(変われば全体を見せ直す)

        float total_ms() const noexcept { return end_ms - begin_ms; }
    };

    pipeline_profile make_pipeline_profile( const app::pipeline_report& report, const std::vector<render::rg_pass_timing>* timings );
}
