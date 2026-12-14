#pragma once

// 偽の rhi。ne/rhi の公開 API を、GPU を使わずに実装する(テストは src/rhi の代わりにこれとリンクする)。
//
// - バッファは中身を CPU のメモリに持つ(初期データと update_buffer() の結果を読める)。
// - テクスチャ・パイプライン・メモリは、定義と数だけを持つ。
// - コマンドは文字列の記録(fake_device::log)として残す。テストはこれを期待値と比べる。
//     リソース:  "T<番号>"(テクスチャ)、"B<番号>"(バッファ)、"BB"(バックバッファ)
//     状態:      common / copy_dest / copy_src / srv / csr / index / uav / indirect / rt / dw / dr / rs / rd(組み合わせは "|")
//     コマンド:  "barrier T3 rt->srv"、"resolve T5 <- T4"、"uav B5"、"alias T7"、"begin T3(clear) depth T4 slice 1"、"begin BB(load)(raw)"(sRGB の変換をしないビュー)、"end"、
//               "draw 3"(インスタンスが2つ以上なら "draw 4 x 100")、"viewport 0 0 256 256"、"copy B2 <- B3 1024"、"dispatch 8 8 1"、"update B5"、"create T3 @0"、"destroy T3"、"memory 2 65536"、
//               "open C"(compute のリストを開く)、"submit G" / "submit C"、"wait C<-G 2"(compute が graphics の 2 を待つ)、
//               "build_blas <名前> <三角形の組の数>"、"build_tlas <名前> <インスタンスの数>"、"uav AS<番号>"
//     加速構造は caps.raytracing_tier と caps.shader_model をテストが設定したときだけ作れる。大きさは簡単な式
//     (BLAS は 64 × 三角形 + 256、TLAS は 64 × インスタンス + 256。作業用は半分)。アドレスはハンドルの値 << 32
//     compute キューのコマンドは先頭に "C " が付く(例: "C barrier B5 common->uav")。
// - rhi を使うのは1つのスレッドだけ、という前提は本物と同じ。作成と破棄だけはロックで守る
//   (アセットの読み込みのテストで、描画スレッドとテストのスレッドが入れ替わるため)。

#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace ne::rhi
{
    struct command_context::impl
    {
        device::impl* owner = nullptr;
        bool compute = false;   // compute キューのリスト(記録に "C " を付ける)
        u32 pipeline = 0;       // 最後に set_pipeline() したパイプライン(ハンドルの値)
        u32 pass_samples = 0;   // 今のレンダーパスの描く先の見本の数(レンダーパスの外は 0)
        // 置いてある定数バッファ(b1。[ 0 ] は描画、[ 1 ] は compute のパイプライン用。D3D12 と同じく set_pipeline() をまたいで残り、
        // リストを始める・送ると消える)
        std::array<std::vector<std::byte>, 2> bound_constant_buffers;
        // set_view_constants() で置いたビューの定数(b2。描画と compute の両方の側)。device::impl::uploaded_constants の番号 + 1
        // (0 なら無し)。set_pipeline() と submit() をまたいで残り、begin_frame() で消える
        u32 view_constants = 0;
    };

    struct swap_chain::impl
    {
        u32 width = 0;
        u32 height = 0;
        format view_format = format::r8g8b8a8_unorm_srgb;
        bool vsync = true;
        std::vector<bool> vsync_changes;   // set_vsync() で入れた値の順(描画スレッドが書く。テストは終わってから読む)
        bool hdr_requested = false;
        bool hdr = false;            // テストが HDR10 で出しているとみなすときに true にする(view_format も替える)
        display_info display;
        bool fail_resize = false;    // resize() を失敗させる(メッセージのループも終えてよいことにする。fake_platform.h)
        resource_state state = resource_state::common;   // バックバッファの今の状態(present = common)
    };

    // テストから device.internal() で触る
    struct device::impl
    {
        struct buffer_record
        {
            u64 size = 0;
            buffer_usage usage = buffer_usage::none;
            memory_type memory = memory_type::gpu;
            std::string name;
            std::vector<std::byte> data;
            resource_state state = resource_state::common;   // バリアから求めた今の状態
            bool compute = false;                            // 最後に状態を変えたのが compute キューか
        };
        struct acceleration_structure_record
        {
            acceleration_structure_kind kind = acceleration_structure_kind::bottom_level;
            u64 size = 0;
            std::string name;
            bool built = false;   // build_blas() / build_tlas() を記録した
            u32 geometries = 0;   // BLAS: 最後に作ったときの三角形の組の数
            u32 non_opaque = 0;   // BLAS: そのうち不透明でない組の数
            u32 instances = 0;    // TLAS: 最後に作ったときのインスタンスの数
        };
        struct texture_record
        {
            texture_desc desc;
            std::string name;
            u32 initial_data_count = 0;   // create_texture() に渡した初期データの数(スライス × mip の数)
            resource_state state = resource_state::common;
        };

        // 記録
        std::vector<std::string> log;
        u64 uploaded_bytes = 0;   // update_buffer() で書いたバイト数の合計(ne_bench が送った量を数える)
        // パイプラインの名前(debug_name)ごとの、最後に置いたルート定数(先頭の offset 個は 0)と定数バッファの中身
        // (定数バッファはパイプラインを替えても残るので、set_pipeline() のときに置いてあるものもそのパイプラインの分にする)
        std::map<std::string, std::vector<u32>, std::less<>> last_constants;
        std::map<std::string, std::vector<std::byte>, std::less<>> last_constant_buffers;
        u64 constant_buffer_bytes = 0;   // set_constant_buffer() で送ったバイト数の合計(ne_bench が数える)
        u64 constant_buffer_sets = 0;    // set_constant_buffer() の回数
        u64 root_constant_bytes = 0;     // set_constants() で送ったバイト数の合計(ne_bench が数える)
        u64 view_constant_bytes = 0;     // upload_constants() でコピーしたバイト数の合計(ne_bench が数える)
        u64 view_constant_sets = 0;      // set_view_constants() の回数
        std::vector<std::vector<std::byte>> uploaded_constants;   // このフレームの upload_constants()(address = 添字 + 1。begin_frame() で消える)
        // パイプラインのハンドルの値 → このフレームで set_pipeline() のときに置いてあったビューの定数(uploaded_constants の番号 + 1。
        // 0 は無し)。記録を軽くするために番号だけを持つ(ne_bench が毎フレーム通る)
        std::vector<u32> pipeline_view_constants;
        // パイプラインの名前ごとの、このフレームで set_pipeline() のときに置いてあったビューの定数(b2)の中身(次の begin_frame() まで)
        std::map<std::string, std::vector<std::byte>, std::less<>> view_constants_by_pipeline() const;
        void record( const command_context::impl& context, std::string line );
        bool has( std::string_view line ) const;               // log にこの行があるか
        int count( std::string_view prefix ) const;            // log でこれで始まる行の数
        std::size_t find( std::string_view line ) const;       // 最初の位置(無ければ npos)
        std::size_t find_prefix( std::string_view prefix ) const;
        std::string dump() const;                              // 失敗したときの表示用

        // 使い方の誤り(デバッグレイヤーの代わり): バリアの遷移前の状態が今の状態と違う、copy_dest でないバッファへの
        // update_buffer()、など。テストは空であることを確認する
        std::vector<std::string> errors;

        // リソース(ハンドルの値で引く)
        std::mutex mutex;
        std::map<u32, buffer_record> buffers;
        std::map<u32, texture_record> textures;
        std::map<u32, acceleration_structure_record> acceleration_structures;
        std::map<u32, u32> command_signatures;   // ハンドル → 1コマンドのバイト数
        u32 next_handle = 1;
        int live_pipelines = 0;
        std::map<u32, std::string> pipeline_names;   // ハンドルの値 → debug_name
        std::map<u32, u32> pipeline_samples;         // グラフィックスパイプラインのハンドルの値 → sample_count(描く先と合うかを draw で確認する)
        int live_memories = 0;
        u32 new_handle();

        // フレームと2つのキュー
        u64 frame_number = 0;
        bool in_frame = false;
        u64 signals[ 2 ] = { 0, 0 };   // graphics / compute の最後のシグナル
        command_context::impl graphics_impl;
        command_context::impl compute_impl;
        command_context graphics{ graphics_impl };
        command_context compute{ compute_impl };

        // GPU の時間: timer_results() が返す値(テストが決める)と、このフレームで使ったタイマーの数
        std::vector<float> timer_milliseconds;
        // 開始の時刻(timer_milliseconds と同じ数ならそれ。違えば、タイマー 0 をフレーム全体とみなし、1 番からを順に並べた時刻)
        std::vector<float> timer_begin_ms;
        std::vector<float> computed_begin_ms;
        u32 timers_used = 0;

        device_caps caps;
        std::atomic<bool> lost = false;   // device::lost() が返す(テストが立てる。ゲームスレッドから立ててよい)
        u32 max_sample_count = 8;   // supports_sample_count() が true を返す見本の数の上限(テストが 1 にすると MSAA が使えない)
    };

    // 記録の名前("T3" / "B5")と状態の名前("rt|srv")
    std::string fake_name( texture_handle texture );
    std::string fake_name( buffer_handle buffer );
    std::string fake_name( acceleration_structure_handle structure );
    std::string fake_name( resource_state state );
}

namespace ne::test
{
    using fake_device = rhi::device::impl;

    // 偽のデバイスを作る(rhi::device::create() と同じ)
    std::unique_ptr<rhi::device> create_fake_device();

    inline fake_device& fake( rhi::device& device ) noexcept { return device.internal(); }
}
