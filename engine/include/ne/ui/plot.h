#pragma once

// ui::waveform_summary: 点の多い波形(音声など変わらないデータ)の最小・最大を、前もって段に分けて求めたもの。
//
// - k 段目は 2^k 個ごとのサンプルの最小と最大(0 段目はサンプルそのもの)。範囲の最小・最大は、範囲に収まる一番大きな
//   区切りを左から順に使って求める(O(log n))。draw_list::add_plot() に渡すと、列ごとの計算が列の数 × 段の数で済む。
// - append() で後ろに足せる(録音中の波形など)。足した分の段だけ求める。
// - メモリ: サンプル 4 バイト + 段の合計 8 バイト(サンプル1つあたり 12 バイト)。

#include "ne/core/math.h"
#include "ne/core/types.h"

#include <cstddef>
#include <span>
#include <vector>

namespace ne::ui
{
    struct value_range
    {
        float min = 0.0f;
        float max = 0.0f;
    };

    class waveform_summary
    {
    public:
        waveform_summary() = default;
        explicit waveform_summary( std::span<const float> values ) { assign( values ); }

        void assign( std::span<const float> values );
        void append( std::span<const float> values );
        void clear() noexcept;

        std::size_t size() const noexcept { return m_samples.size(); }
        bool empty() const noexcept { return m_samples.empty(); }
        float operator[]( std::size_t i ) const noexcept { return m_samples[ i ]; }
        std::span<const float> samples() const noexcept { return m_samples; }
        std::size_t level_count() const noexcept { return m_levels.size(); }   // 1 段目から

        // [begin, end) の最小と最大(begin < end <= size())
        value_range range( std::size_t begin, std::size_t end ) const noexcept;

    private:
        void build_levels( std::size_t from );

        std::vector<float> m_samples;
        std::vector<std::vector<glm::vec2>> m_levels;   // m_levels[ k - 1 ][ i ] = サンプル [ i·2^k, (i+1)·2^k ) の (最小, 最大)
    };
}
