#pragma once

// シーンの静的な物の一覧。ワールドの格子で、範囲の近くのものだけを引ける(変化 1 回の比べ直しを、周りのブリックの数ほどにする)

#include "render/light_probes/common.h"

#include <map>
#include <unordered_map>

namespace ne::render::light_probe_detail
{
    class static_index
    {
    public:
        static constexpr float cell_size = 16.0f;      // 格子のセルの一辺(メートル)
        static constexpr float large_radius = 32.0f;   // これより大きな物は格子に入れず、いつも引く

        void clear();
        void add( const lpf::static_signature& s );
        // 同じ値のものを 1 つ消す(無ければ何もしない)
        void remove( const lpf::static_signature& s );
        // box を reach 広げた範囲にかかる静的な物(小さい順)
        std::vector<lpf::static_signature> query( const light_probe_bounds& box, float reach ) const;

    private:
        template <class F>
        static void for_cells( glm::vec3 lo, glm::vec3 hi, F&& f );

        std::vector<lpf::static_signature> m_entries;
        std::vector<u32> m_free;
        std::map<lpf::static_signature, std::vector<u32>, signature_order> m_by_value;
        std::unordered_map<u64, std::vector<u32>> m_cells;
        std::vector<u32> m_large;
    };
}
