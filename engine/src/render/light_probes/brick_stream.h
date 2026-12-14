#pragma once

// どのブリックを GPU に置くか(カメラの近くから)と、置いたブリックの初めの値(ファイルの値か、ベイクを待つマーク)を GPU へ送ること

#include "render/light_probes/brick_cache.h"
#include "render/light_probes/index_layout.h"
#include "render/light_probes/slot_allocator.h"
#include "render/light_probes/volume_state.h"

namespace ne::render::light_probe_detail
{
    // このフレームに置きたいもの
    struct stream_request
    {
        glm::vec3 camera = glm::vec3( 0.0f );
        light_probe_brick_assets* loader = nullptr;      // ブリックのファイルを読み込む(無ければファイルを使わない)
        std::span<const std::pair<u32, u32>> forced;     // カメラによらず一番先に置くブリック(ボリュームの番号、ブリック。小さい順。全体のベイク)
        bool read_back = false;                          // 外したブリックのうち、ファイルと値が違いベイクの終わったものを読み戻す
    };

    struct stream_result
    {
        std::vector<std::pair<u32, u32>> read_back;   // このフレームに外して待機させ、値を読み戻すブリック(ボリュームの番号、ブリック)
    };

    // 置くブリックを選ぶ: カメラから stream_distance まで(置いているものは × unload_ratio まで)を近い順にスロットの数だけ。
    // 外したブリックは索引から消し、送り終えていればスロットに値を残して待機させる(volume_state::parked)。待機しているブリックは
    // 送り直さずに戻し、新しいブリックは空きか、取り上げた待機のスロットに置いて、ファイルがあれば読み込み始める
    stream_result stream_bricks( std::span<volume_state> volumes, slot_allocator& allocator, index_layout& index, const stream_request& request,
                                 const light_probe_settings& settings );

    // 読み込みの終わったブリックの初めの値を決める: 全体のベイクの 2 巡目なら 1 巡目の値、CPU に残した値があればそれ、ファイルの値が
    // 読めればそれ(stale ならブリックごとベイクし直す)、無ければ値の無いマークにしてベイクする。読み込み中のものの数を返す
    u32 place_bricks( std::span<volume_state> volumes, const stale_bricks& stale, brick_cache& cache, const light_probe_settings& settings );

    // 初めの値が決まったブリック(カメラに近い順)
    std::vector<brick_ref> placed_bricks( std::span<volume_state> volumes );

    // 送り終えていない初めの値を、1 フレームに max_upload_bytes まで送る(プローブ単位。近いブリックから)
    void upload_bricks( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_upload>& out );
}
