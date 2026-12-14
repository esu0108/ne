#pragma once

// 外したブリックの値の CPU のキャッシュ(スロットを取り上げられた後に使う)。ファイルと値が違うブリック(読み込んでからベイクしたもの)を、
// 外したときに読み戻して入れておき、また置くときに初めの値にする。上限(バイト)を超えたら、一番長く使っていないものから捨てる。
// ボリュームごとに形と mode を覚え、違う形で作り直されたボリュームの分は捨てる

#include "render/light_probes/volume_state.h"

#include <list>
#include <unordered_map>

namespace ne::render::light_probe_detail
{
    class brick_cache
    {
    public:
        struct entry
        {
            std::vector<std::byte> probes;                 // brick_bytes
            std::vector<lpf::static_signature> accepted;   // 写っている静的な物(小さい順)
            std::optional<light_probe_lighting> lighting;  // ベイクした光
        };

        void set_budget( u64 byte_count );
        // ボリューム key が shape・mode で作られた。違う形のときの分は捨てる
        void keep_if_same( u64 key, const volume_shape& shape, light_probe_mode mode );
        void put( u64 key, const volume_shape& shape, light_probe_mode mode, u32 brick, entry value );
        // 取り出す(キャッシュからは消す)
        std::optional<entry> take( u64 key, u32 brick );
        void erase( u64 key, u32 brick );

        u32 size() const noexcept { return static_cast<u32>( m_order.size() ); }
        u64 bytes() const noexcept { return m_bytes; }

    private:
        struct node
        {
            u64 key = 0;
            u32 brick = 0;
            entry value;
            u64 size = 0;   // 入れたときの大きさ(バイト)
        };
        using order = std::list<node>;   // 先頭が一番新しい

        struct volume_entries
        {
            volume_shape shape;
            light_probe_mode mode = light_probe_mode::baked;
            std::unordered_map<u32, order::iterator> bricks;
        };

        static u64 bytes_of( const entry& e ) noexcept;
        void erase( order::iterator it );
        void trim();

        order m_order;
        std::unordered_map<u64, volume_entries> m_volumes;
        u64 m_bytes = 0;
        u64 m_budget = 0;
    };
}
