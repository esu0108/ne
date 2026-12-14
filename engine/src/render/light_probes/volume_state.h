#pragma once

// planner がボリュームごと・ブリックごとに持つ状態と、ボリュームの格子の形(セル・ブリックの位置、ベイクのマークの付け方)

#include "render/light_probes/bake_schedule.h"
#include "render/light_probes/common.h"

#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace ne::render::light_probe_detail
{
    // ボリュームの格子の形(ボリュームを作ったら変わらない。変わればボリュームを作り直す)
    struct volume_shape
    {
        glm::mat4 world = glm::mat4( 1.0f );
        glm::vec3 size = glm::vec3( 1.0f );
        glm::uvec3 counts = glm::uvec3( 1u );
        glm::uvec3 bricks = glm::uvec3( 1u );
        float spacing = 1.0f;

        static volume_shape of( const glm::mat4& to_world, glm::vec3 extent, glm::uvec3 probe_counts, float probe_spacing ) noexcept;
        bool matches( const glm::mat4& w, glm::vec3 s, glm::uvec3 c ) const noexcept
        {
            return counts == c && nearly_equal( size, s ) && nearly_equal( world, w );
        }

        u32 brick_count() const noexcept { return static_cast<u32>( product( bricks ) ); }
        u32 brick_at( glm::uvec3 b ) const noexcept { return b.x + bricks.x * ( b.y + bricks.y * b.z ); }
        glm::uvec3 cell_of( u32 brick, u32 local ) const noexcept { return shader::light_probe_cell_of( brick, local, counts ); }
        bool inside( glm::uvec3 cell ) const noexcept { return glm::all( glm::lessThan( cell, counts ) ); }
        bool inside( u32 brick, u32 local ) const noexcept { return inside( cell_of( brick, local ) ); }
        probe_mask inside_mask( u32 brick ) const noexcept;   // ボリュームの中にあるプローブ
        glm::vec3 cell_size() const noexcept;                 // ワールドの長さ
        glm::vec3 position( u32 brick, u32 local ) const noexcept { return light_probe_position( world, size, counts, cell_of( brick, local ) ); }
        light_probe_bounds bounds() const noexcept { return world_bounds( world, -size * 0.5f, size * 0.5f ); }
        light_probe_bounds brick_bounds( u32 brick ) const noexcept;

        // ワールドの球にかかりうるブリックを f( brick ) に渡す(ボリュームのローカルで囲む範囲。端がちょうど届くものも)
        template <class F>
        void for_each_brick_near( glm::vec3 center, float radius, F&& f ) const
        {
            const auto range = brick_range( center, radius );
            if( !range )
            {
                return;
            }
            const auto [ lo, hi ] = *range;
            for( u32 z = lo.z; z <= hi.z; ++z )
            {
                for( u32 y = lo.y; y <= hi.y; ++y )
                {
                    for( u32 x = lo.x; x <= hi.x; ++x )
                    {
                        f( brick_at( { x, y, z } ) );
                    }
                }
            }
        }

        // スロット slot に置いたブリックのプローブ local のベイク(セルの大きさから、表面からの最小の距離・ずれの上限・距離のマップの上限を決める)
        light_probe_update update_of( u32 slot, u32 brick, u32 local, bool relocate ) const noexcept;

    private:
        std::optional<std::pair<glm::uvec3, glm::uvec3>> brick_range( glm::vec3 center, float radius ) const noexcept;
    };

    // GPU に置くこと(brick_stream が書く)
    struct brick_residency
    {
        u32 slot = no_slot;
        float distance = 0.0f;           // カメラから(このフレーム)
        light_probe_brick_asset asset;   // ファイルを読み込み中(読み終わったら初めの値にコピーして手放す)
        bool placed = false;             // 初めの値が決まった
        std::vector<std::byte> initial;  // 初めの値(GPU へ送る)
        u32 uploaded = 0;                // 送り終えたプローブの数
        float fade = 0.0f;               // 粗い代わりからプローブへ移る割合

        bool ready() const noexcept { return placed && uploaded == brick_probes; }
        // ファイルを読まない(読み込み中なら手放す)
        void skip_file() noexcept { asset = {}; }
    };

    // ベイクの段取り(brick_scheduler が進める)
    struct brick_bake
    {
        bake_schedule schedule;
        bool selected = false;           // このフレームにベイクのプローブを選んだ(同じフレームに撮り直さない)
        u32 refresh_cycles = 0;          // dynamic: 撮り直しを続ける残りの巡回の数(光が変わると数え直す)
        u32 refresh_cursor = 0;          // dynamic: 次に撮り直すプローブ

        // 今待っているベイクで終える(ブリック全体をもう一度照らす回数を捨てる)
        void drop_repeats() noexcept { schedule.set_repeats( 0 ); }
    };

    // プローブに写っているもの(brick_scheduler が比べる)
    struct brick_contents
    {
        std::vector<lpf::static_signature> accepted;   // 写っている静的な物(小さい順)
        std::vector<lpf::static_signature> observed;   // 前に比べたときにブリックの近くにあった静的な物(小さい順)
        bool tracked = false;            // 静的な物を一度は比べた
        bool settled_checked = false;    // シーンの静的な物がそろってから比べた
        bool modified = false;           // ファイルの値から変わった(置いてからベイクした・キャッシュから戻した)
        std::optional<light_probe_lighting> lighting;   // ベイクした光(nullopt なら次に決まった光とみなす)
    };

    // 全体のベイクのマーク(bake_job が書く)
    struct brick_job_marks
    {
        bool active = false;             // 全体のベイクが置いている
        bool baked = false;              // 全体のベイクの間にベイクした(false なら置いたときの値が最後の値)
        std::optional<std::vector<std::byte>> preset;   // 2 巡目: 1 巡目の値から始める
    };

    // GPU に置く(置こうとしている)ブリック
    struct brick_state
    {
        u32 index = 0;
        probe_mask inside = 0;           // ボリュームの中にあるプローブ(volume_shape::inside_mask())
        brick_residency residency;
        brick_bake bake;
        brick_contents contents;
        brick_job_marks job;

        bool ready() const noexcept { return residency.ready(); }
        bool clean() const noexcept { return bake.schedule.empty(); }
        bool finished() const noexcept { return ready() && clean(); }
        light_probe_update update_of( const volume_shape& shape, u32 local, bool relocate ) const noexcept
        {
            return shape.update_of( residency.slot, index, local, relocate );
        }
    };

    // すべてをベイクし直す(bounces 回。relocate なら先にプローブを動かすベイクを relocation_passes 回)
    void rebake( brick_state& b, const light_probe_settings& settings, bool relocate );
    // 球の近く(+ influence_distance)のプローブをベイクし直す(形が変わったので、動かすところから)
    void mark_near( const volume_shape& shape, brick_state& b, glm::vec3 center, float radius, const light_probe_settings& settings );
    inline void mark_near( const volume_shape& shape, brick_state& b, const lpf::static_signature& s, const light_probe_settings& settings )
    {
        mark_near( shape, b, center_of( s ), radius_of( s ), settings );
    }

    struct volume_state
    {
        u64 key = 0;
        guid source;                 // インデックスのアセット
        light_probe_mode mode = light_probe_mode::baked;
        volume_shape shape;
        light_probe_asset index;     // 形が同じインデックス(違えば空)
        u64 generation = 0;          // 作り直すたびに変わる(全体のベイクが形の変化を見分ける)

        // フレームごとに変わるもの
        std::map<u32, brick_state> active;
        std::map<u32, brick_state> parked;   // 外したが、スロットに値を残しているブリック(slot_allocator の待機)
        u32 table_offset = 0;        // 索引の中の表(index_layout が決める)
        u32 ambient_offset = 0;      // 索引の中の粗い代わり
        u32 waiting = 0;             // 置きたいが置けないブリック
        std::map<u32, shader::light_probe_ambient> ambient_override;   // 読み戻した値から作り直した粗い代わり(全体のベイクの 1 巡目、外したブリック)

        // v のボリュームを間隔 spacing(数 counts)で作る。インデックスが同じ形なら index に持つ
        static volume_state create( const light_probe_volume& v, glm::vec3 box, glm::uvec3 counts, float spacing, u64 new_generation );

        bool same_shape( const light_probe_volume& v, glm::vec3 box, glm::uvec3 c ) const noexcept
        {
            return source == v.probes.id() && mode == v.mode && shape.matches( v.world, box, c );
        }
        const lpf::brick_entry* entry( u32 brick ) const noexcept;
        bool has_ambient( u32 brick ) const noexcept;
        // ブリック brick を置く(まだ置いていなければ作る)。added: 新しく作った
        brick_state& place( u32 brick, bool& added );
    };

    // ブリックを近い順に扱うための参照
    struct brick_ref
    {
        volume_state* volume = nullptr;
        brick_state* brick = nullptr;
    };

    // ファイルの値が古いブリック(invalidate_region。ボリュームの key ごと。ボリュームを作り直しても残し、ファイルから置くときにブリックごとベイクする)
    class stale_bricks
    {
    public:
        void mark( u64 key, u32 brick ) { m_bricks[ key ].insert( brick ); }
        bool contains( u64 key, u32 brick ) const
        {
            const auto it = m_bricks.find( key );
            return it != m_bricks.end() && it->second.contains( brick );
        }
        void forget( u64 key ) { m_bricks.erase( key ); }

    private:
        std::unordered_map<u64, std::set<u32>> m_bricks;
    };
}
