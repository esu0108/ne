#pragma once

// 索引のバッファ(スロット light_probe_index。並びは ne/interop/light_probes.h)の中身と、このフレームに書き直す範囲。
// 先頭から: ヘッダー、ボリューム、スロット、ワールドの格子、ボリュームごとのブリックの表(スロット | 粗い代わりのマーク)と粗い代わり

#include "render/light_probes/volume_state.h"

namespace ne::render::light_probe_detail
{
    class index_layout
    {
    public:
        static constexpr u32 grid_cells = 32;   // ワールドの格子の各軸のセルの数の上限

        // フレームの初め: 書き直す範囲を空にする。バイアスが変わっていれば並べ直す
        void begin_frame( const light_probe_settings& settings );
        // 次の build() まで、部分の書き込みをやめる(ボリュームが増えた・減った・並びが変わった・バッファを作り直した)
        void invalidate() noexcept { m_dirty = true; }
        bool dirty() const noexcept { return m_dirty; }

        // ボリューム・スロット・格子・表・粗い代わりを並べ直して、すべてを書く(volumes の table_offset と ambient_offset を決める)
        void build( std::span<volume_state> volumes, u32 slot_count, const light_probe_settings& settings );

        void write_slot( u32 slot, u32 volume, u32 brick, float fade );
        void clear_slot( u32 slot );
        void write_table( const volume_state& v, u32 brick );
        // ブリックの粗い代わり(と、表のマーク)を書く
        void write_ambient( const volume_state& v, u32 brick, const shader::light_probe_ambient& ambient );

        // 書き直す範囲を並べ、つながるものをまとめる
        void finish();

        std::span<const std::byte> bytes() const noexcept { return m_bytes; }
        std::span<const light_probe_index_write> writes() const noexcept { return m_writes; }
        bool rewrite() const noexcept { return m_rewrite; }

    private:
        template <class T>
        void put( u32 offset, const T& value );
        static u32 table_entry( const volume_state& v, u32 brick ) noexcept;

        std::vector<std::byte> m_bytes;
        std::vector<light_probe_index_write> m_writes;
        bool m_rewrite = true;         // このフレームにすべてを書いた
        bool m_dirty = true;
        u32 m_slots_offset = 0;
        float m_normal_bias = -1.0f;
        float m_view_bias = -1.0f;
        bool m_overflow_warned = false;
    };
}
