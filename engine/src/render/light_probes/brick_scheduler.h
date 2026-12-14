#pragma once

// 置いたブリックの、どのプローブをいつベイクするか: 静的な物と光の変化からマークを付け、近いブリックから max_updates 個ずつ選ぶ

#include "render/light_probes/static_index.h"
#include "render/light_probes/volume_state.h"

namespace ne::render::light_probe_detail
{
    // ブリックの近くの静的な物を比べ直し、足された物と消えた物の近くにマークを付ける。
    // settled: シーンの静的な物がそろった(写っていて今は無い物を消えたとみなす。そろう前は、前に見えていて今は無い物だけ)
    void track_statics( const static_index& statics, const volume_state& v, brick_state& b, bool settled, const light_probe_settings& settings );

    // 光が変わったブリック: baked はすべてをベイクし直し、dynamic は撮り直しを(続けて)始める。
    // まだ光を決めていないブリック(ファイルに光が無い・未ベイク)は今の光にする
    void track_lighting( std::span<const brick_ref> bricks, const light_probe_lighting& lighting, const light_probe_settings& settings );

    // 近いブリックから順に、ベイクするプローブを max_updates 個まで選ぶ(送り終えたブリックだけ)。待っている数を返す
    u32 select_updates( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_update>& out );

    // dynamic: ベイクの残りの無いブリックのプローブを近い順に撮り直す(max_updates の残りで)。撮り直しを続けているブリックの数を返す
    u32 refresh_updates( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_update>& out );

    // dynamic の撮り直しを続ける巡回の数: 前の値の残り hysteresis^n が 5% を下回るまで
    u32 refresh_cycles_of( const light_probe_settings& settings ) noexcept;
}
