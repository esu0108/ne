#pragma once

// 常駐描画シーン(gpu_scene): シーンの差分だけを受け取り、GPU 上のインスタンスのバッファの変わった所だけ書き換える。

#include "ne/core/function_ref.h"
#include "ne/core/math.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"
#include "ne/scene/scene.h"

#include "ne/interop/gpu_scene.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::render
{
    namespace detail
    {
        class deformer;
        class lod_states;
        class mesh_table;
    }

    // GPU 上のデータの並び(shader::instance / mesh_draws / draw_group、インスタンスのフラグ shader::instance_flag_*)は
    // ne/interop/gpu_scene.h(シェーダーと共有する)。

    // 常駐描画シーン(GPU Scene)。シーンの差分(scene_delta)だけを受け取り、
    // GPU 上の常駐バッファの変化した部分だけを書き換える。
    //
    // GPU 上のデータ(すべて ByteAddressBuffer としてバインドレスで読む):
    //   instances       : shader::instance × インスタンス数(詰めて並べる)
    //   previous_worlds : shader::affine_rows × インスタンス数(前のフレームのワールド行列。モーションベクトル用)
    //   instance_meshes : u32 × インスタンス数(下位 24bit がメッシュ番号、上位 8bit がフラグ shader::instance_flag_*)
    //   instance_deforms  : shader::instance_deform × インスタンス数(変形済みの頂点の場所。スキンが無ければ base が無効)
    //   instance_lightmaps: shader::instance_lightmap × インスタンス数(ライトマップの割り当てと、メッシュのライトマップの UV)
    //   mesh_draws      : shader::mesh_draws × メッシュ数
    //   groups          : shader::draw_group × 描画グループ数((メッシュ, LOD, サブメッシュ) ごと。[0, normal_group_count())
    //                     が普通の組、その後ろに同じ並びの LOD の切り替え中の組(fade_group)。group_count() は両方の合計)
    //   lod_states      : u32 × インスタンス数 × 2 組 × LOD の状態の枠(前のフレームの LOD。カリングが読み、メインのパスが
    //                     次の組に書く。apply() ごとに組を入れ替える)。枠はビューごと(lod_slot_for( ビューの番号 ) が返す番号を
    //                     scene_source::lod_slot に入れる。カメラの違うビューが同じ状態を取り合わない)。しばらく使わない枠は捨てる
    //                     (0 番はビューの番号 0 のもので残す)
    //
    // 変形(GPU スキニングとブレンドシェイプ): 差分の skins / morphs(anim::extract_deformations())から、変形するインスタンスと
    // 変形済みの頂点の場所を決める(engine/src/render/deformer.h。範囲の取り方、境界球もそこに書いてある)。
    // ne.scene_upload が deform_batches() を変形の compute shader で処理し、描くパスは instance_deforms から読む。
    //
    // apply() はフレームに1回呼ぶ。前のフレームのワールド行列は、前の apply() で動いたインスタンスだけ書き換える
    // (動いたフレームは動く前の行列、止まった次のフレームで今の行列になる。新しいインスタンスは今の行列)。
    // インスタンスの削除は、末尾の要素を空いた位置へ移す(移した要素も書き換え対象になる)。
    // 描画グループの表は、メッシュの種類やメッシュごとのインスタンス数が変わったとき、
    // またはメッシュの読み込みが終わったときだけ作り直す。
    // 描画グループ g の可視リストは [ visible_base, visible_base + そのメッシュのインスタンス数 ) を使う。
    //
    // メッシュが読み込み中のインスタンスも登録はするが、描画グループを持たない(mesh_draws が空)ので描かれない。
    // 読み込みが終わると、そのメッシュのインスタンスの境界球を計算し直して描画対象になる。
    // メッシュへの強参照はメッシュごとに1つ持ち、インスタンスが無くなったら手放す。
    //
    // マテリアル(mesh_renderer::materials): meshes() の 1 つは「メッシュとマテリアルのスロットごとのマテリアルの組」
    // (同じ組のインスタンスはまとめて描く)。使っているマテリアルを materials バッファ(shader::material の並び。0 番は既定の
    // マテリアル)に並べ、サブメッシュの描画グループはそのスロット(gpu_submesh::material_index)のマテリアルを指す。
    // 描き分けの種類(両面・アルファで抜く)もマテリアルで決める。マテリアルのどれかが読み込み中の組は描かない。
    // 空のスロット・失敗したマテリアルは既定のマテリアル。マテリアルを読み直す(content_hash が変わる)と表を作り直す。
    class gpu_scene final : non_copyable
    {
    public:
        struct instance
        {
            entt::entity entity = entt::null;
            u32 mesh_index = 0;   // メッシュの番号(meshes() の番号)
            u32 flags = 0;        // インスタンスのフラグ(shader::instance_flag_*)
        };

        struct mesh_record
        {
            mesh_asset mesh;          // メッシュ(空ならこの番号は使っていない)
            std::vector<material_asset> materials;   // マテリアルのスロットごと(空の参照はメッシュの既定。後ろの空は詰める)
            std::vector<material_asset> defaults;    // 空のフィールドのメッシュの既定のマテリアル(gpu_mesh::default_materials。読めたメッシュの分)
            std::optional<u64> defaults_for;         // defaults を求めたメッシュの content_hash(求めていなければ無し)
            u32 instance_count = 0;
            u32 first_group = 0;      // 描画グループの番号(LOD ごとに、サブメッシュの順に並ぶ。LOD 0 が先頭)。ready のときだけ有効
            bool ready = false;       // 描画グループの表に入っている(読み終わり、描ける)
            u64 material_hash = 0;    // 表を作ったときのマテリアルの中身(静的な物の変化を見分ける)
            u64 material_version = 0; // 同じく、テクスチャの番号の入れ直しも加えたもの(変われば表を作り直す)
        };

        // apply() で形・場所が変わったインスタンスの境界球(ワールド)。動いたもの・メッシュを変えたものは前と後の2つ、
        // 足したもの・読み込みが終わったものは後、消したものは前、変形(スキン・ブレンドシェイプ)するものは毎フレームの前と後。
        // 影を使い回す機能(ne.local_shadows)が、描き直す所を決めるのに使う
        struct instance_change
        {
            glm::vec3 center = glm::vec3( 0.0f );
            float radius = 0.0f;
            u32 flags = 0;   // インスタンスのフラグ(shader::instance_flag_*)
            entt::entity entity = entt::null;
        };

        // GPU 駆動描画に渡すもの
        struct draw_tables
        {
            rhi::buffer_handle instances;
            rhi::buffer_handle previous_worlds;
            rhi::buffer_handle instance_meshes;
            rhi::buffer_handle mesh_draws;
            rhi::buffer_handle groups;
            rhi::buffer_handle instance_deforms;
            rhi::buffer_handle instance_lightmaps;
            rhi::buffer_handle lod_states;                // 前のフレームに選んだ LOD のバッファ(読む)
            rhi::buffer_handle next_lod_states;           // このフレームに選ぶ LOD のバッファ(メインのパスが書く)
            rhi::buffer_handle deformed_positions;            // 変形済みの頂点の位置のバッファ(変形するものが無ければ無効)
            rhi::buffer_handle deformed_previous_positions;
            rhi::buffer_handle deformed_attributes;
            u32 instance_count = 0;
            u32 group_count = 0;               // 描画グループの数(普通の組とフェード中の組の合計)
            u32 normal_group_count = 0;        // 普通の組の数(LOD のフェード中の組は、その後ろに同じ数だけ並ぶ)
            u32 normal_visible_capacity = 0;   // 普通の組の可視リストに必要な要素数(フェード中の組も同じ数だけ。その後ろ)
            std::array<u32, shader::material_class_count> class_group_counts = {};   // 普通の組のうち、マテリアルの種類ごとの組の数
                                                                                             // (shader::material_class_*。フェード中の組も同じ数)
        };

        // 変形(ブレンドシェイプとスキニング)の compute shader の1回の dispatch(変形するメッシュごと)
        struct deform_batch
        {
            rhi::buffer_handle positions;    // メッシュの頂点の位置のバッファ
            rhi::buffer_handle attributes;
            rhi::buffer_handle skin;         // スキンのバッファ(スキンの無いメッシュは無効)
            rhi::buffer_handle morph_ranges; // 頂点ごとのブレンドシェイプの差分の範囲のバッファ(ブレンドシェイプの無いメッシュは無効)
            rhi::buffer_handle morph_deltas;
            u32 vertex_count = 0;
            u32 first_job = 0;               // このメッシュのジョブの、deform_jobs() の中の先頭
            u32 job_count = 0;               // このメッシュのジョブの数(変形するインスタンスの数)
        };

        // load_material: メッシュの既定のマテリアル(gpu_mesh::default_materials)を読む関数(runtime は material_assets::load)。
        // 空の関数なら、空のフィールドはエンジンの既定のマテリアル。読んだマテリアルはメッシュの組が持つ(material_assets はこのオブジェクトより長く生きる)
        using material_loader = std::function<material_asset( const guid& id )>;
        gpu_scene( rhi::device& device, material_loader load_material );
        ~gpu_scene();

        // フレーム境界で差分を適用する(CPU 側の更新のみ)。読み込みが終わったメッシュもここで反映する。
        // mesh_assets::update() の後に呼ぶ
        void apply( const scene::scene_delta& delta );

        // 変化した部分を GPU へ書き込む(update_buffer によるコピー)。書き込み先のバッファは copy_dest の状態にしておく
        // (レンダーグラフでは ne.scene_upload のパスが upload_targets() のバッファを copy_dest で宣言する)
        void upload( rhi::command_context& context );

        // 次の upload() で書き込むバッファ
        void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const;

        // lod_slot の LOD の状態で(無ければ 0 番)
        draw_tables tables( u32 lod_slot = 0 ) const noexcept;
        // ビュー(view_key。0 はスワップチェーンなど既定のビュー)の LOD の状態の枠の番号。無ければ作る(次の upload() で 0 にする)。
        // 描画スレッドがビューを描く前に呼び、scene_source::lod_slot に入れる
        u32 lod_slot_for( u64 view_key );
        u32 lod_slot_count() const noexcept;   // 作ってある枠(テスト・調べる用)

        // このフレームの変形(apply() が作る。upload() がパレット、ジョブ、ブレンドシェイプの重みを書き込む)
        std::span<const deform_batch> deform_batches() const noexcept;
        rhi::buffer_handle skin_palettes() const noexcept;   // このフレームのスキンの行列のバッファ(shader::affine_rows の並び)
        rhi::buffer_handle deform_jobs() const noexcept;       // このフレームの変形のジョブのバッファ(shader::deform_job の並び)
        rhi::buffer_handle morph_weights() const noexcept;   // float(ジョブの weights_offset から、重み − 既定の重み)
        u32 deformed_instance_count() const noexcept;
        u32 deformed_vertex_capacity() const noexcept;           // 変形済みの頂点の領域の大きさ(頂点の数)

        const std::vector<shader::affine_rows>& previous_worlds() const noexcept { return m_previous_worlds; }
        std::span<const instance_change> changes() const noexcept { return m_changes; }   // 最後の apply() で、形か場所が変わったインスタンス
        // apply() の回数。changes() を毎フレーム読む機能が、読まなかったフレーム(描かなかったフレーム)があったことを見分ける
        u64 revision() const noexcept { return m_revision; }
        const std::vector<instance>& instances() const noexcept { return m_instances; }
        std::optional<u32> find_instance( entt::entity entity ) const noexcept;   // エンティティのインスタンスの番号(instances() の番号)
        const std::vector<shader::instance>& instance_data() const noexcept { return m_data; }   // GPU 上の instances と同じ値の、CPU 側のコピー
        const std::vector<shader::instance_deform>& instance_deforms() const noexcept { return m_deforms; }
        const std::vector<shader::instance_lightmap>& instance_lightmaps() const noexcept { return m_lightmaps; }
        const std::vector<mesh_record>& meshes() const noexcept;
        const std::vector<shader::draw_group>& groups() const noexcept;
        const std::vector<shader::material>& materials() const noexcept;   // マテリアルの並び(groups() の material_index。0 番は既定)
        rhi::buffer_handle material_buffer() const noexcept;
        u32 instance_count() const noexcept { return static_cast<u32>( m_instances.size() ); }
        u32 group_count() const noexcept { return static_cast<u32>( groups().size() ); }
        u32 normal_group_count() const noexcept;

    private:
        // apply() の段
        void carry_previous_worlds();
        void remove_instance( entt::entity entity );
        void update_instance( const scene::render_instance_update& update );
        void drop_removed_dirty_slots();
        void set_instance( u32 slot, const glm::mat4& world, u32 mesh_index, u32 flags, bool added );
        void set_lightmap( u32 slot, const std::optional<scene::lightmap_instance>& lightmap );
        void refresh_lightmap_uvs( u32 slot );   // メッシュのライトマップの UV(読み込みが終わったら)
        void update_bounds( u32 slot );
        void refresh_meshes();   // 読み込みが終わったメッシュのインスタンスの境界球を求め直す
        // インスタンスのバッファのどれを書き換えるか(スロットごとのマーク。upload() はマークの付いたバッファの、その範囲だけ送る)
        enum dirty_buffer : u8
        {
            dirty_instance = 1 << 0,    // instances(行列と境界球)
            dirty_previous = 1 << 1,    // previous_worlds
            dirty_mesh = 1 << 2,        // instance_meshes
            dirty_deform = 1 << 3,      // instance_deforms
            dirty_lightmap = 1 << 4,    // instance_lightmaps
            dirty_all = 0x1F,
        };
        void mark_dirty( u32 slot, u8 buffers );
        void ensure_instance_capacity( u32 count );
        void apply_deformations( const scene::scene_delta& delta );
        void widen_bounds( u32 slot, float extent );
        u32 find_slot( entt::entity entity ) const noexcept;   // 無ければ invalid_slot
        void record_change( u32 slot );   // 今の境界球を changes() に足す

        rhi::device& m_device;

        // インスタンス
        rhi::unique_buffer m_instance_buffer;
        rhi::unique_buffer m_previous_world_buffer;
        rhi::unique_buffer m_instance_mesh_buffer;
        rhi::unique_buffer m_instance_deform_buffer;
        rhi::unique_buffer m_instance_lightmap_buffer;
        u32 m_instance_capacity = 0;

        std::vector<instance> m_instances;
        std::vector<shader::instance> m_data;     // GPU 上の instances のコピー
        std::vector<shader::affine_rows> m_previous_worlds;   // GPU 上の previous_worlds のコピー
        std::vector<u32> m_moved_slots;       // 前の apply() でワールド行列が変わったスロット
        std::vector<instance_change> m_changes;   // このフレームの apply() で変わったものの境界球
        u64 m_revision = 0;
        std::vector<u32> m_mesh_indices;      // GPU 上の instance_meshes のコピー
        std::vector<shader::instance_deform> m_deforms;   // GPU 上の instance_deforms のコピー
        std::vector<shader::instance_lightmap> m_lightmaps;   // GPU 上の instance_lightmaps のコピー
        std::vector<u32> m_slot_of;           // エンティティ番号 → スロット(無ければ invalid_slot)
        std::vector<u8> m_dirty_flags;        // スロットごとの書き換え要求(dirty_buffer の組)
        std::vector<u32> m_dirty_slots;       // マークの付いたスロット(順不同)
        u8 m_dirty_buffers = 0;               // マークの和(このフレームに書くバッファ)
        bool m_full_upload = false;           // バッファを作り直したので全体を書き込む

        // メッシュの組と描画グループの表(engine/src/render/mesh_table.h)・LOD の状態の枠(lod_states.h)
        std::unique_ptr<detail::mesh_table> m_meshes;
        std::unique_ptr<detail::lod_states> m_lod;

        // 変形(engine/src/render/deformer.h)
        std::unique_ptr<detail::deformer> m_deformer;

        static constexpr u32 invalid_slot = 0xFFFFFFFFu;
    };
}
