#pragma once

// 点光源・スポットライトの影の計画(CPU 側。GPU に依存しない)。描くのは ne.local_shadows(features/local_shadows.cpp)。
//
// 重くしないための3つ:
// 1. 選ぶ: 影を落とすマーク(cast_shadows)のある光から、カメラの視錐台に範囲が入るものを、画面の上の大きさの順に
//    max_lights 個まで。選ばれなかった光は影なしで照らす。
// 2. 1 枚のアトラス: 面ごとに 2 の累乗の区画を、四分木(バディ)で貸し出す。区画の大きさは画面の上の大きさで決める
//    (遠い光ほど小さい)。点光源は 6 面(キューブ)、スポットは 1 面(半角が 60 度を超えれば 6 面)。
// 3. 使い回す: 区画の中身は残し、描き直すのは「光が動いた・区画が変わった・面の視錐台の中で影を落とす物が変わった」
//    ときだけ(gpu_scene::changes())。static_cache なら静的な物(instance_flag_static)だけの深度を別のアトラスに残し、
//    動く物が変わっただけなら、それをコピーしてから動く物だけを描く。カメラの視錐台と重ならない面は描かない。
//    1 フレームに描き直す面は max_updates まで(残りは次のフレーム。まだ一度も描いていない面は影なし)。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/local_lights.h"

#include <memory>
#include <span>
#include <vector>

namespace ne::render
{
    struct local_shadow_settings
    {
        u32 atlas_size = 4096;           // アトラスの一辺(テクセル。2 の累乗)
        u32 max_resolution = 1024;       // 1 面に割り当てる区画の一辺の最大(テクセル。2 の累乗)
        u32 min_resolution = 64;         // 1 面に割り当てる区画の一辺の最小(テクセル。2 の累乗)
        float resolution_scale = 1.0f;   // 画面の上の大きさ(範囲の球の半径 ÷ 画面の高さの半分)が 1 で max_resolution
        u32 max_lights = 16;             // 影を描く光源の数の上限
        u32 max_updates = 12;            // 1 フレームに描き直す面の数の上限
        bool static_cache = true;        // 静的な物だけの深度を別に持つ(動く物だけが変わったときに描き直しを減らす。アトラスがもう 1 枚要る)
        float normal_offset = 1.5f;      // 影を読む位置を法線の向きにずらす量(テクセル単位)
        i32 depth_bias = -4;             // ラスタライザーの深度バイアス(reversed-Z なので負)
        float slope_scaled_depth_bias = -2.0f;
    };

    // アトラスの区画(テクセル)
    struct shadow_tile
    {
        u32 x = 0;
        u32 y = 0;
        u32 size = 0;   // 区画の一辺(テクセル。0 なら区画が無い)
        explicit operator bool() const noexcept { return size > 0; }
        friend bool operator==( const shadow_tile&, const shadow_tile& ) = default;
    };

    // 正方形のアトラスを 2 の累乗の区画に分けて貸し出す(四分木のバディ。返した区画は隣と合わせて大きな区画に戻す)
    class shadow_atlas
    {
    public:
        void reset( u32 tile_size, u32 min_tile );   // すべて空きにする(size と min_size は 2 の累乗)
        shadow_tile allocate( u32 tile_size );       // size を min_size〜size() に丸める。空きが無ければ空の区画
        void release( shadow_tile tile );
        u32 size() const noexcept { return m_size; }
        u32 min_size() const noexcept { return m_min_size; }
        u64 free_area() const noexcept;         // 空いているテクセルの数

    private:
        u32 level_of( u32 tile_size ) const noexcept;   // 0 が全体
        u32 m_size = 0;
        u32 m_min_size = 0;
        std::vector<std::vector<glm::uvec2>> m_free;   // 段ごとの空き(左上)
    };

    // 計画に使うカメラ(ジッターなし)
    struct local_shadow_camera
    {
        glm::vec3 position = glm::vec3( 0.0f );
        glm::mat4 view_projection = glm::mat4( 1.0f );
        float projection_y = 1.0f;   // 射影の行列の [1][1](画面の高さの半分に対する倍率。画面での大きさを求めるのに使う)
    };

    // GPU に渡すアトラスの状態(render_graph::persistent_texture() の valid と writes)
    struct local_shadow_targets
    {
        bool atlas_valid = false;
        u64 atlas_writes = 0;
        bool cache_valid = false;   // 静的な物のアトラスの中身がまだ使える(static_cache のときだけ見る)
    };

    // このフレームに使う面(並びは GPU のバッファの面の並び)
    struct local_shadow_face
    {
        glm::mat4 view_projection = glm::mat4( 1.0f );   // ワールド → 面のクリップ空間(reversed-Z、遠い面は range)
        shadow_tile tile;
        float texel_size = 0.0f;   // 光から距離 1 の所での、1 テクセルの大きさ
        bool ready = false;        // 中身がある(このフレームに描くものも含む)
        u32 light = 0;             // 光源の番号(gpu_lights() の番号)
        glm::vec3 light_position = glm::vec3( 0.0f );   // 静的な物の LOD を選ぶ基準の位置(光源の位置。カメラによらない)
    };

    // このフレームに描く面
    struct local_shadow_update
    {
        u32 face = 0;                // 描く面の番号(faces() の番号)
        bool static_layer = false;   // 静的な物の深度(static_cache)も描き直す
    };

    struct local_shadow_statistics
    {
        u32 candidates = 0;   // 影を落とすマークがあり、範囲が視錐台に入る光源の数
        u32 lights = 0;       // 影を描く光源の数(区画を持つもの)
        u32 faces = 0;
        u32 updates = 0;      // このフレームに描く面の数
        u32 pending = 0;      // 描き直したいが max_updates を超えたので次に回した面
        u32 dropped = 0;      // 区画が足りず、影を描けなかった光源の数
    };

    class local_shadow_planner final : non_copyable
    {
    public:
        static constexpr u32 guard_texels = 2;   // 面の外側に余分に描く幅(PCF が隣の区画を読まないように)

        local_shadow_planner();
        ~local_shadow_planner();

        // 1 フレームの計画を作る。使うのは lights.gpu_lights()(その番号が、light_entries() と light_clusters の光の番号)
        void plan( const local_lights& lights, const local_shadow_camera& camera, std::span<const gpu_scene::instance_change> changes,
                   const local_shadow_targets& targets, const local_shadow_settings& settings );

        // 光ごとの項目(バッファの shader::local_shadow_lights_offset からの並び): 影が無ければ invalid_index、あれば最初の面の番号
        // (6 面なら shader::local_shadow_cube を立てる)
        std::span<const u32> light_entries() const noexcept;
        std::span<const local_shadow_face> faces() const noexcept;
        std::span<const local_shadow_update> updates() const noexcept;
        const local_shadow_statistics& statistics() const noexcept;

        // 面の行列(テスト・デバッグ表示用)。cube なら face は 0〜5(+X, −X, +Y, −Y, +Z, −Z)
        static glm::mat4 face_view_projection( const local_light& light, bool cube, u32 face, u32 resolution, float* texel_size = nullptr );
        static bool uses_cube( const local_light& light ) noexcept;

    private:
        struct impl;   // engine/src/render/local_shadows.cpp(光ごとの区画と描いたかの記録、このフレームの結果)
        std::unique_ptr<impl> m_impl;
    };
}
