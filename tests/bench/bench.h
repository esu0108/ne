#pragma once

// 速さの計測の小さな仕組み(ne_bench が使う。doctest のテストとは別の実行ファイルで、ctest には入れない)。
//
// 計測は名前と関数の組で登録する(ファイルごとに registrar の配列を置く)。関数は準備をしてから state::measure() に
// 1 回分の処理を渡す。measure() はウォームアップの後に決まった回数だけ繰り返し、1 回ごとの時間と、その間の
// メモリ確保(operator new の回数とバイト数。全スレッドの合計)を数える。
//
//     void hover_move( bench::state& s )
//     {
//         ui_scene ui;                                        // 準備(数えない)
//         s.measure( [ & ] { ui.toggle(); ui.update(); } );   // 1 回分
//     }
//     const bench::registrar registered[] = { { "ui/hover_move", hover_move } };
//
// 結果は中央値・最小の時間と、1 回あたりの確保の回数・バイト数(平均)。count() で 1 回あたりの量(送ったバイト数など)も足せる

#include "ne/core/types.h"

#include <chrono>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::bench
{
    // プロセスが始まってからの operator new の回数とバイト数(全スレッド。bench_allocations.cpp が数える)
    struct allocation_counts
    {
        u64 count = 0;
        u64 bytes = 0;
    };
    allocation_counts allocations() noexcept;

    // 1 回分の値(繰り返しの回数だけ並ぶ)
    struct sample
    {
        double microseconds = 0.0;
        u64 allocations = 0;
        u64 bytes = 0;
    };

    // 計測の関数に渡すもの
    class state final
    {
    public:
        state( u32 warmup, u32 iteration_count ) : m_warmup( warmup ), m_iterations( iteration_count ) {}

        // body を warmup + iterations 回呼び、後の iterations 回を数える。prepare は毎回 body の前に呼ぶ(時間と確保に数えない)
        template <class Prepare, class Body>
        void measure( Prepare&& prepare, Body&& body )
        {
            for( m_index = 0; m_index < m_warmup + m_iterations; ++m_index )
            {
                prepare();
                begin_sample();
                body();
                end_sample();
            }
        }
        template <class Body>
        void measure( Body&& body )
        {
            measure( [] {}, std::forward<Body>( body ) );
        }

        // 今の回の番号(ウォームアップを含めて 0 から。交互に動かす計測が使う)
        u32 index() const noexcept { return m_index; }
        // 1 回あたりの量を足す(数える回の分の平均を結果に出す。名前は空白を含まない短い英語)
        void count( std::string_view name, double value );

        // 結果(run() が読む)
        const std::vector<sample>& samples() const noexcept { return m_samples; }
        const std::vector<std::pair<std::string, double>>& counters() const noexcept { return m_counters; }
        u32 iterations() const noexcept { return m_iterations; }

    private:
        void begin_sample() noexcept;
        void end_sample();
        bool counting() const noexcept { return m_index >= m_warmup; }

        u32 m_warmup = 0;
        u32 m_iterations = 0;
        u32 m_index = 0;
        std::chrono::steady_clock::time_point m_start;
        allocation_counts m_start_allocations;
        std::vector<sample> m_samples;
        std::vector<std::pair<std::string, double>> m_counters;   // 合計(出すときに回数で割る)
    };

    using bench_function = void ( * )( state& s );

    // 登録(名前空間のスコープに置く。名前は「分野/内容」)
    struct registrar
    {
        registrar( std::string_view name, bench_function function ) noexcept;
    };
}
