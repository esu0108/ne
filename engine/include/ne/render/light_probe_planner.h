#pragma once

// ライトプローブ(ne/render/light_probes.h)の計画: どのブリックを GPU のどのスロットに置き、どのプローブをいつベイクするか。
// CPU だけで動き、GPU に依存しない(ne.light_probes がフレームごとに plan() を呼び、結果をパスにする)。
// 実装は engine/src/render/light_probes/(planner.cpp がフレームの順に呼ぶ)

#include "ne/render/light_probes.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::render
{
    // このフレームに GPU にあるボリューム(並びはインデックスのボリュームの並び)
    struct light_probe_record
    {
        u64 key = 0;
        glm::uvec3 counts = glm::uvec3( 1u );
        glm::mat4 world = glm::mat4( 1.0f );
        glm::vec3 size = glm::vec3( 1.0f );
        float spacing = 1.0f;
    };

    // GPU に置いているブリック(読み戻しに使う)
    struct light_probe_resident_brick
    {
        u32 index = 0;      // ボリュームの中のブリックの番号
        u32 slot = 0;       // ブリックを置いた GPU のバッファのスロット
        bool complete = false;   // ベイクを待つプローブが無い(このフレームの分を GPU が終えれば)
        std::span<const asset::light_probe_format::static_signature> accepted;   // プローブに写っている静的な物(小さい順)
        std::optional<light_probe_lighting> lighting;                         // ベイクしたときの光(太陽と環境)
    };

    // ワールドの軸に沿ったボックス
    struct light_probe_bounds
    {
        glm::vec3 min = glm::vec3( 0.0f );
        glm::vec3 max = glm::vec3( 0.0f );
    };

    // ベイク専用の影のマップの射影(太陽から見た正射影。reversed-Z で光源の側が深度 1)
    struct light_probe_shadow_view
    {
        glm::mat4 view_projection = glm::mat4( 1.0f );   // ワールド → 影のマップのクリップ空間の行列
        float texel_size = 0.0f;                         // 影のマップの 1 テクセルのワールドの大きさ(メートル)
    };

    // bounds を margin 広げて囲む影のマップの射影。sun_direction は光が進む向き
    light_probe_shadow_view light_probe_shadow_projection( const light_probe_bounds& bounds, glm::vec3 sun_direction, float margin, u32 resolution ) noexcept;

    // GPU のプローブのバッファへ直接書く値(ブリックの初めの値。まだ値が無ければ 0)
    struct light_probe_upload
    {
        u32 first_probe = 0;
        std::vector<std::byte> bytes;
    };

    // インデックスのバッファ(スロット light_probe_index)の書き直す範囲
    struct light_probe_index_write
    {
        u32 offset = 0;   // 書き直す範囲の始まり(バイト)
        u32 size = 0;
    };

    // このフレームにベイクするプローブ
    struct light_probe_update
    {
        u32 probe = 0;                           // GPU のバッファの中の番号(スロット × 64 + ブリックの中の番号)
        glm::vec3 position = glm::vec3( 0.0f );  // プローブの格子の点(ワールド。再配置のずれは GPU が足す)
        bool relocate = false;                   // このベイクで、プローブを壁などから離れた所へ動かす
        float blend = 1.0f;                      // 新しい値の割合(1 なら置き換える。dynamic の撮り直しは 1 − hysteresis)
        float min_front = 0.0f;                  // 表面からの最小の距離(セルの短い辺 × 0.3)
        float max_offset = 0.0f;                 // 動かす量の上限(セルの短い辺 × 0.45)
        float max_distance = 0.0f;               // 距離のマップに書く距離の上限(セルの対角 × 1.5)
    };

    // 全体のベイクで、このフレームに読み戻すブリック
    struct light_probe_bake_brick
    {
        u32 index = 0;
        u32 slot = 0;
        bool final = false;   // 最後の値(false なら 1 巡目の値で、light_probe_full_bake::deliver() で返す)
        std::vector<asset::light_probe_format::static_signature> accepted;
        std::optional<light_probe_lighting> lighting;
    };

    struct light_probe_bake_status
    {
        u64 request = 0;
        u64 key = 0;
        u32 total = 0;
        u32 done = 0;
        bool finished = false;
        bool failed = false;   // 失敗した(ボリュームが無くなった・形が変わった)
    };

    struct light_probe_statistics
    {
        float spacing = 0.0f;   // このフレームのプローブの間隔(メートル)
        u32 volumes = 0;        // 使っているボリュームの数
        u32 bricks = 0;         // GPU に置いて使っているブリックの数
        u32 probes = 0;         // 置いているブリックのプローブの数(ボリュームの中のもの)
        u32 updates = 0;        // このフレームにベイクするプローブの数
        u32 pending = 0;        // ベイクを待っているプローブの数(このフレームの分を除く)
        u32 dropped = 0;        // 配置の行列が壊れていて使えないボリュームの数
        u32 loading = 0;        // インデックス・ブリックを読み込み中か、GPU へ送っている途中のもの
        u32 waiting = 0;        // 置きたいがスロットに入らないブリックの数
        u32 refreshing = 0;     // dynamic で撮り直しを続けているブリックの数
        u32 parked = 0;         // 外したが、スロットに値を残しているブリックの数
        u32 cached = 0;         // 外して、値を CPU に残しているブリックの数
    };

    // 外したブリックの値を読み戻す(このフレームに。読んだら light_probe_planner::store_evicted() で返す)
    struct light_probe_eviction
    {
        u64 key = 0;      // ボリュームの識別子
        u32 brick = 0;
        u32 slot = 0;
    };

    class light_probe_planner;

    // ボリュームの全体のベイク(light_probe_planner::full_bake())。カメラによらずボリュームのすべてのブリックを置いてベイクし、終わったブリックから読み戻しに出す。
    // ボリュームがスロットの bake_slot_ratio に入れば全部を同時に置き、入らなければ組に分ける(1 巡目の値を deliver() で返してもらう)
    class light_probe_full_bake final : non_copyable
    {
    public:
        // ボリューム key のベイクを始める(前のものは捨てる)。次の plan() から進む
        void start( u64 request, u64 key );
        // 進み具合(ベイクしていなければ nullopt)と、このフレームに読み戻すブリック
        std::optional<light_probe_bake_status> status() const noexcept;
        std::span<const light_probe_bake_brick> bricks() const noexcept;
        // 組に分けたベイクの 1 巡目の値(読み戻したもの)を返す
        void deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes );

    private:
        friend class light_probe_planner;
        explicit light_probe_full_bake( light_probe_planner& planner ) noexcept : m_planner( planner ) {}
        light_probe_planner& m_planner;
    };

    // どのブリックをどこに置き、どのプローブをいつベイクするかを決める(CPU 側。GPU に依存しない)
    class light_probe_planner final : non_copyable
    {
    public:
        light_probe_planner();
        ~light_probe_planner();

        // 静的な物(static_signature_of() したもの)は差分で渡す: statics_removed は消えた・変わる前のもの、statics_added は
        // 足された・変わった後のもの。変化の近くのブリックだけを比べ直す。statics_reset なら planner の一覧を空にしてから
        // statics_added を足し、すべてのブリックを比べ直す(初めと、変化を読めなかったとき)。
        // statics_settled: シーンの静的な物がそろった(読み込み中のものが無い)。そろった後は、ファイルにあって今は無い静的な物を
        // 消えたとして近くをベイクし直す(そろう前は、まだ現れていないだけとみなす)。そろう前に置いたブリックは、そろったときに比べ直す。
        // lighting: 今の光。nullopt なら光がまだ決まっていない(環境マップの読み込み中)ので、ベイクしない。
        // camera: ブリックを選ぶ位置。bricks: ブリックを読み込む(無ければファイルのブリックも使わずにベイクする)
        struct scene_state
        {
            bool statics_reset = false;
            std::span<const asset::light_probe_format::static_signature> statics_removed;
            std::span<const asset::light_probe_format::static_signature> statics_added;
            bool statics_settled = false;
            std::optional<light_probe_lighting> lighting;
            glm::vec3 camera = glm::vec3( 0.0f );
            float delta_time = 0.0f;
            light_probe_brick_assets* bricks = nullptr;
        };
        void plan( std::span<const light_probe_volume> volumes, const scene_state& scene_info, const light_probe_settings& settings );

        // GPU のバッファの中身が無くなった(作り直した)。次の plan() で、すべてを初めから始める
        void invalidate() noexcept;

        // 範囲の近く(+ influence_distance)のプローブをベイクし直す。次の plan() で、置いているブリックは範囲の近くを、
        // 置いていないブリックはマークを付けておき、後でファイルから置くときにブリックごとベイクする(範囲そのものは覚えない)
        void invalidate_region( glm::vec3 center, float radius );

        // ボリュームの全体のベイク
        light_probe_full_bake& full_bake() noexcept { return m_full_bake; }
        const light_probe_full_bake& full_bake() const noexcept { return m_full_bake; }

        // このフレームに外し、読み戻す値(ファイルと値が違い、ベイクの終わったもの)と、その読み戻した値を返す(読めなければ空)
        std::span<const light_probe_eviction> evictions() const noexcept;
        void store_evicted( u64 key, u32 brick, std::span<const std::byte> probes );

        std::span<const light_probe_record> records() const noexcept;
        std::span<const light_probe_upload> uploads() const noexcept;
        std::span<const light_probe_update> updates() const noexcept;
        const light_probe_statistics& statistics() const noexcept;

        // インデックスのバッファの中身(GPU と同じ並び)と、このフレームに書き直す範囲(index_rewrite() ならすべて)
        std::span<const std::byte> index() const noexcept;
        std::span<const light_probe_index_write> index_writes() const noexcept;
        bool index_rewrite() const noexcept;

        // 置いているブリックを囲むボックス(無ければ nullopt。ベイク専用の影のマップの範囲)
        std::optional<light_probe_bounds> resident_bounds() const noexcept;
        // ボリュームの置いているブリック(番号の小さい順)
        std::vector<light_probe_resident_brick> resident( u64 key ) const;
        // ボリュームの置いているブリックのベイクがすべて終わり、置きたいブリックがすべて置けている
        bool complete( u64 key ) const noexcept;

    private:
        friend class light_probe_full_bake;
        struct impl;   // engine/src/render/light_probes/planner.cpp
        std::unique_ptr<impl> m_impl;
        light_probe_full_bake m_full_bake{ *this };
    };
}
