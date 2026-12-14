#pragma once

// 変形(GPU スキニングとブレンドシェイプ)。engine/src/render の中だけで読む。
//
// 変形するインスタンス(メッシュにスキンがあるもの、または既定と違うブレンドシェイプの重みがあるもの)は、
// 変形済みの頂点の領域にそのインスタンスの範囲(頂点の数)を持つ。範囲はエンティティごとに続く限り同じ場所に置く。
// 領域は位置が 2 組(このフレームと前のフレームを交互に使う。モーションベクトル用)と属性が 1 組。
// フレームごとに、メッシュごとのバッチ・ジョブ・スキンの行列・重み − 既定の重み を並べる。
// インスタンスの並び(スロット)は知らない。どこに置いたか(placed)と、変形しなくなったもの(released)を gpu_scene が反映する

#include "ne/core/function_ref.h"
#include "ne/render/gpu_scene.h"

#include "ne/interop/deform.h"

#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace ne::render::detail
{
    class deformer
    {
    public:
        // 変形の対象になりうるインスタンス(読み込みが終わったメッシュを持つもの)
        struct instance_ref
        {
            u32 slot;
            u32 mesh_index;   // バッチをまとめる順
            const gpu_mesh* mesh;
            const shader::affine_rows* world;
        };

        // このフレームに変形するインスタンス: 変形済みの頂点の場所と、境界球
        struct placed_instance
        {
            u32 slot;
            shader::instance_deform location;
            std::optional<glm::vec4> skinned_bounds;   // スキン: ワールド空間の境界球(xyz: 中心、w: 半径。ジョイントの球が無ければ無し)
            bool skinned = false;
            float morph_extent = 0.0f;                 // ブレンドシェイプだけ: メッシュ空間で動く距離の上限(境界球を広げる)
        };

        explicit deformer( rhi::device& device );
        ~deformer();
        deformer( const deformer& ) = delete;
        deformer& operator=( const deformer& ) = delete;

        // このフレームの変形を決める。find は差分のエンティティから対象を探す(無ければ nullopt)
        void apply( const scene::scene_delta& delta, function_ref<std::optional<instance_ref>( entt::entity )> find );

        std::span<const placed_instance> placed() const noexcept { return m_placed; }
        std::span<const entt::entity> released() const noexcept { return m_released; }   // 変形しなくなった(メッシュの頂点に戻す)

        // --- 描画へ ---
        std::span<const gpu_scene::deform_batch> batches() const noexcept;
        rhi::buffer_handle palettes() const noexcept { return m_palette_buffer.get(); }
        rhi::buffer_handle jobs() const noexcept { return m_job_buffer.get(); }
        rhi::buffer_handle morph_weights() const noexcept { return m_morph_weight_buffer.get(); }
        u32 instance_count() const noexcept { return static_cast<u32>( m_jobs.size() ); }
        u32 vertex_capacity() const noexcept { return m_capacity; }
        // 変形済みの頂点の領域(無ければ無効)
        rhi::buffer_handle positions() const noexcept;
        rhi::buffer_handle previous_positions() const noexcept;
        rhi::buffer_handle attributes() const noexcept;

        void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const;
        void upload( rhi::command_context& context );

    private:
        struct range
        {
            u32 base = 0;
            u32 count = 0;
        };
        struct allocation
        {
            entt::entity entity = entt::null;
            range vertices;
            u64 last_frame = 0;
        };
        struct request;

        void collect( const scene::scene_delta& delta, function_ref<std::optional<instance_ref>( entt::entity )> find );
        void add( const instance_ref& target, entt::entity entity, const scene::skin_update* skin, const scene::morph_update* morph, const scene::scene_delta& delta );
        void release_unused();
        void write_jobs( const scene::scene_delta& delta, bool recreated );
        u32 add_morph_weights( const gpu_mesh& mesh, std::span<const std::optional<float>> weights, float& extent );
        std::optional<glm::vec4> skinned_bounds( const request& r, const glm::mat4* palette );
        range allocate( u32 count );
        void release( range r );
        bool ensure_capacity();

        rhi::device& m_device;

        // 変形済みの頂点の領域: 位置 2 組(m_parity の組がこのフレーム)と属性
        rhi::unique_buffer m_positions[ 2 ];
        rhi::unique_buffer m_attributes;
        u64 m_position_sizes[ 2 ] = {};
        u64 m_attribute_size = 0;
        u32 m_capacity = 0;   // 頂点
        u32 m_end = 0;        // 使った範囲の終わり(この先は空き)
        std::vector<range> m_free_ranges;
        std::unordered_map<u32, allocation> m_allocations;   // エンティティの番号 → 範囲
        u32 m_parity = 0;
        u64 m_frame = 0;

        // このフレーム
        std::vector<request> m_requests;
        std::unordered_map<u32, const scene::morph_update*> m_morph_of;   // エンティティの番号 → 重み
        std::vector<placed_instance> m_placed;
        std::vector<entt::entity> m_released;
        std::vector<shader::affine_rows> m_palettes;
        std::vector<shader::deform_job> m_jobs;
        std::vector<float> m_morph_weights;   // インスタンスごとに、ターゲットの数だけ(重み − 既定の重み)
        std::vector<glm::vec4> m_spheres;     // skinned_bounds() の作業領域
        std::vector<gpu_scene::deform_batch> m_batches;
        rhi::unique_buffer m_palette_buffer;
        rhi::unique_buffer m_job_buffer;
        rhi::unique_buffer m_morph_weight_buffer;
        u64 m_palette_size = 0;
        u64 m_job_size = 0;
        u64 m_morph_weight_size = 0;
    };
}
