#pragma once

// 木などの植物を大量に描く(foliage)。1 本ごとのエンティティは作らない。
//
// - ゲームスレッド: foliage_set に全部の木を並べる(位置・向き・倍率・種類)。塊(chunk。地図のタイルなど)ごとに書き換えると、
//   その塊だけを GPU へ送る。数は assign() で決まり、消すのは倍率 0(描かない)にする
// - 描画スレッド: gpu_foliage が GPU のバッファ(1 本 16 バイト)を持つ。app::foliage_module が作り、変更を受け取って反映する
// - 描画の機能 ne.foliage(GBuffer)・ne.foliage_shadows(カスケード)が毎フレーム、塊ごとにふるってから残りを GPU で 1 本ずつカリングし(距離・視錐台・LOD)、
//   種類・LOD・サブメッシュごとに 1 つの間接描画で描く。LOD の切り替えと遠くで消える所はディザで混ぜる(ポッピングしない)。
//   説明は ne/terrain/render_features.h

#include "ne/core/types.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/unique_handle.h"

#include <glm/glm.hpp>

#include <deque>
#include <span>
#include <vector>

namespace ne::rhi
{
    class device;
}

namespace ne::terrain
{
    // 1 本
    struct foliage_instance
    {
        glm::vec3 position = glm::vec3( 0.0f );   // 根元(ワールド。メッシュの原点を置く)
        float yaw = 0.0f;                         // y 軸の回転(ラジアン)
        float scale = 1.0f;                       // 一様な倍率(1/32 刻み、8 まで。0 なら描かない)
        u32 kind = 0;                             // 種類(foliage_kind の番号。255 まで)
    };

    // GPU の形(shader::foliage_instance と同じ並び)
    struct gpu_foliage_instance
    {
        glm::vec3 position = glm::vec3( 0.0f );
        u32 packed = 0;   // 下位 16 ビットが向き、16〜23 が倍率、24〜31 が種類
    };
    static_assert( sizeof( gpu_foliage_instance ) == 16 );

    gpu_foliage_instance pack_foliage( const foliage_instance& instance ) noexcept;
    inline constexpr u32 max_foliage_instances = 1u << 23;

    // 前に take_changes() してから変わったもの
    struct foliage_changes
    {
        bool reset = false;          // 全部を入れ替えた(chunks は空)
        std::vector<u32> chunks;     // 書き換えた塊
    };

    // ゲームスレッドで持つ全部の木(塊ごとに続けて並ぶ)
    class foliage_set
    {
    public:
        // 全部を入れ替える。chunk_starts は塊ごとの先頭(塊の数 + 1 個。最後は new_instances の数。昇順)。
        // 数は max_foliage_instances まで(越えた分は捨てる)
        void assign( std::vector<foliage_instance> new_instances, std::vector<u32> chunk_starts );
        void clear();

        bool empty() const noexcept { return m_instances.empty(); }
        std::span<const foliage_instance> instances() const noexcept { return m_instances; }
        u32 chunk_count() const noexcept { return m_chunk_starts.empty() ? 0u : static_cast<u32>( m_chunk_starts.size() - 1 ); }
        u32 chunk_first( u32 index ) const noexcept { return m_chunk_starts[ index ]; }
        std::span<const foliage_instance> chunk( u32 index ) const noexcept;
        std::span<const u32> chunk_starts() const noexcept { return m_chunk_starts; }

        // 塊を書き換える(fn に塊の span を渡す。数は変えられない。消すのは scale = 0)
        template <typename Fn>
        void modify_chunk( u32 index, Fn&& fn )
        {
            if( index >= chunk_count() )
            {
                return;
            }
            fn( std::span<foliage_instance>( m_instances.data() + m_chunk_starts[ index ], m_chunk_starts[ index + 1 ] - m_chunk_starts[ index ] ) );
            mark( index );
        }

        foliage_changes take_changes();

    private:
        void mark( u32 index );

        std::vector<foliage_instance> m_instances;
        std::vector<u32> m_chunk_starts;
        std::vector<u8> m_dirty;   // 塊ごと(take_changes() まで)
        std::vector<u32> m_dirty_chunks;
        bool m_reset = false;
    };

    // 種類の LOD(別のメッシュ。遠くは葉の板を減らしたもの・板だけのものなど)
    struct foliage_lod
    {
        render::mesh_asset mesh;
        float distance = 0.0f;   // 倍率 1 のとき、この LOD を使い始める距離(メートル。LOD 0 は 0。倍率に比例させる)
        // メッシュのスロットごとのマテリアル。空なら app::foliage_module がメッシュの既定を読んで入れる(空・失敗したスロットはエンジンの既定)
        std::vector<render::material_asset> materials;
    };

    // 種類。LOD が 1 つならメッシュの LOD(誤差と lod_settings::pixel_error で選ぶ)、2 つ以上なら LOD ごとのメッシュ(その LOD 0)を距離で選ぶ。
    // LOD は合わせて shader::foliage_max_lods(8)まで。マテリアルがアルファで抜くか両面のサブメッシュ(葉の板)は、裏も描いて風で震わせる。
    // メッシュかマテリアルが読み込み中の種類は描かない
    struct foliage_kind
    {
        std::vector<foliage_lod> lods;
        float max_distance = 2000.0f;   // これより遠くは描かない(メートル)
        float fade = 0.15f;             // max_distance の手前のこの割合の幅で、ディザで薄くして消す
        bool shadows = true;            // 影を落とす
        // 地面に沿わせる高さ(メッシュ空間のメートル。0 なら沿わせない)。根・倒木・岩など地面をはうものに使う。
        // 頂点を、その真下の地面と根元の地面の高さの差だけ上下させる(根元から 0 m で全部、この高さで 0 へ減らす)。
        // 法線と接線も斜面に合わせて曲げる。地形(terrain_view)が無ければ沿わせない。
        // 境界球の半径は min( 半径, 3 × ground_follow ) × ground_slope だけ大きくする
        // (沿わせる部分が根元から横に 3 × ground_follow くらいまで、斜面の傾きが ground_slope までなら収まる)
        float ground_follow = 0.0f;
        float ground_slope = 1.0f;   // 沿わせる斜面の傾きの最大(高さ / 横の距離。崖に置くものは大きく)
        // テクスチャを繰り返す大きさ(メートル)。正なら、メッシュの UV でなくワールドの位置を 3 方向(x・y・z の軸)から投影して読み、
        // 法線の向きで混ぜる(地形の triplanar のレイヤーと同じ読み方。同じテクスチャなら地形とつながって見える。
        // 斜面に沿わせて伸びた面もテクスチャが伸びない)。0 ならメッシュの UV
        float triplanar = 0.0f;
        // 地形の重ねて描くもの(terrain_view::overlay のグリッドと強調)も描く。地面のように斜面を覆うもの(崖の岩など)に使う
        // (地形が隠れてもグリッドが見える)
        bool terrain_overlay = false;
    };

    // 全体の見た目
    struct foliage_look
    {
        float lod_band = 0.15f;   // 次の LOD の距離の手前のこの割合の幅で、2 つの LOD をディザで混ぜる
        float color_variation = 0.5f;   // 1 本ごとの色のばらつき(0 で同じ色、1 で明るさ −25%〜+15% と黄み・青みの差が最大)
        bool shadows = true;      // ne.foliage_shadows で影を落とす
        float wind = 0.3f;        // 風の強さ(0〜1。木のしなりと葉の震え。0 なら揺らさない)
        glm::vec2 wind_direction = { 0.8f, 0.6f };   // 風下の向き(x, z)
        // 地形の覆い(app::terrain_module::cover( i ))との関係。番号が -1 なら使わない。覆いの格子は地形の塗りと同じ
        i32 shade_cover = -1;     // 森の中の暗さ: この覆いが 1 の所では、木の根元ほど空の光(AO)を shade の割合だけ減らす(樹冠の上は減らさない)
        float shade = 0.6f;
        i32 moss_cover = -1;      // 苔: この覆いの重みで、不透明の面(幹・岩など。葉の板は除く)の根元から moss_height まで、上向きの面ほど苔の色にする
        glm::vec3 moss_color = { 0.06f, 0.10f, 0.025f };   // 苔の基本色(線形)
        float moss_height = 5.0f;   // 倍率 1 のときのメートル
        // 遠くの木を大きくする(遠景の板どうしが重なり、間から地面が見えない。森が森に見える)。カメラからの距離 grow_start から
        // grow_end までで 1 + far_grow 倍まで(なめらかに)。影も同じ大きさ。0 なら変えない
        float far_grow = 0.0f;
        float grow_start = 300.0f;
        float grow_end = 1500.0f;
    };

    // GPU に送る塊の書き換え
    struct foliage_patch
    {
        u32 first = 0;
        std::vector<gpu_foliage_instance> instances;
    };

    // 描画スレッドで持つ GPU のバッファ
    class gpu_foliage final : non_copyable
    {
    public:
        explicit gpu_foliage( rhi::device& device );
        ~gpu_foliage();

        // 全部を入れ替える(空なら消す)。chunk_starts は塊ごとの先頭(foliage_set::assign() と同じ。空なら全部で 1 つの塊)
        void reset( std::span<const foliage_instance> instances, std::span<const u32> chunk_starts = {} );
        void update( foliage_patch patch );                          // 一部を書き換える(次の import() で送る)
        void clear();

        bool empty() const noexcept { return !m_buffer; }
        u32 count() const noexcept { return m_count; }
        std::size_t pending_patches() const noexcept { return m_pending.size(); }

        // 塊(番号の続いた植物)を囲む球。カリングは、塊ごとにふるってから、残った塊の植物だけを GPU で 1 本ずつ調べる
        struct chunk
        {
            glm::vec3 center = glm::vec3( 0.0f );   // 根元の位置を囲む球(モデルの大きさは入れない。読む側が max_scale 倍して足す)
            float radius = 0.0f;
            float max_scale = 0.0f;                 // 0 なら描くものが無い
            u32 first = 0;
            u32 count = 0;
        };
        std::span<const chunk> chunks() const noexcept { return m_chunks; }

        // バッファをグラフに取り込む(残っている書き換えがあれば先に送るパスを足す)
        render::rg_buffer import( render::render_graph& graph );

    private:
        rhi::device& m_device;
        rhi::unique_buffer m_buffer;
        u32 m_count = 0;
        std::vector<chunk> m_chunks;   // 空でない塊(番号の順)
        std::deque<foliage_patch> m_pending;
    };

    // ビューの parameters に入れる(app::foliage_module が入れる)。無ければ ne.foliage・ne.foliage_shadows は何もしない
    struct foliage_view
    {
        gpu_foliage* foliage = nullptr;
        std::span<const foliage_kind> kinds;
        u64 kinds_revision = 0;   // 種類か、そのメッシュ・マテリアルの読み込みが変わるたびに進む(描画の機能が種類の表を作り直す)
        foliage_look look;
    };
}
