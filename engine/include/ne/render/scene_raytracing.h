#pragma once

// シーンのレイトレーシングの加速構造(DXR 1.1 のインライン。device_caps::inline_raytracing())。
//
// - TLAS には静的なインスタンス(shader::instance_flag_static。マスク raytracing_mask_static)と、settings の dynamic_objects なら
//   静的でないインスタンス(マスク raytracing_mask_dynamic)を入れる。ベイク(ライトプローブ・ライトマップ)は静的な物のマスクだけで
//   レイを飛ばす。番号(InstanceID())は常駐描画シーンのインスタンスの番号(gpu_scene::instances() の番号)、行列は instance_data() の
//   ワールド行列。すべて不透明(force_opaque)。
// - BLAS はメッシュ(gpu_scene::meshes() の番号)ごとに 1 つ。1 段目(LOD 0)の位置(float3)とインデックスで、
//   三角形の組はサブメッシュの順(GeometryIndex() がサブメッシュの番号)。
// - 変形するインスタンス(スキン・ブレンドシェイプ。deformed_objects)は、変形済みの頂点の領域からインスタンスごとに BLAS を作り
//   (allow_update)、変形したフレームは合わせ直し(refit)、deformed_rebuild_frames ごとと変形済みの頂点の場所が変わったときに
//   作り直す。マスクは静的でない物と同じ(ベイクは当てない)。当たった面は ne_hit_surface() が変形済みの頂点を読む。
// - 入れるインスタンスを集め直すのは、入れる物が替わったときだけ: gpu_scene::changes() に、TLAS に入れる物が増えた・
//   TLAS に入っている物のメッシュか静的かどうかが変わった・入れられなくなった、インスタンスの数が変わった(消すと番号が動く)、
//   apply() を読まなかったフレームがあった、dynamic_objects が変わった。動いただけの物は集め直さない。
//   TLAS は、入れる物が替わったとき・BLAS ができたときと、動く物を入れているあいだは毎フレーム、すべて作り直す。
//   BLAS は 1 フレームに settings の数まで少しずつ作る。
// - 作る・作り直すことにしたのは、パスが実際に動いたとき(compile() に失敗したフレームは次のフレームにもう一度)。

#include "ne/render/render_graph.h"
#include "ne/rhi/device.h"

#include "ne/interop/raytracing.h"

#include <memory>

namespace ne::render
{
    class gpu_scene;

    struct scene_raytracing_settings
    {
        u32 max_blas_builds = 16;              // 1 フレームに作る BLAS の数の上限
        u32 max_blas_triangles = 1u << 20;     // 1 フレームに作る BLAS の三角形の数(1 つ目はこれを超えても作る)
        bool dynamic_objects = true;           // 静的でない(変形しない)物も入れる(TLAS を毎フレーム作り直す)
        bool deformed_objects = true;          // 変形する物(スキン・ブレンドシェイプ)も入れる(インスタンスごとの BLAS)
        u32 deformed_rebuild_frames = 60;      // 変形する物の BLAS は合わせ直し(refit)を続け、このフレーム数ごとに作り直す(0 なら作り直さない)
    };

    struct scene_raytracing_statistics
    {
        u32 meshes = 0;            // BLAS を作り終えたメッシュの数
        u32 pending_meshes = 0;    // BLAS を作るのを待っているメッシュの数
        u32 instances = 0;         // TLAS のインスタンスの数(最後に作った分)
        u32 dynamic_instances = 0; // そのうち静的でない物の数(変形する物を含む)
        u32 deformed_instances = 0;// BLAS のある、変形する物の数
        u32 blas_builds = 0;       // このフレームに作った BLAS(変形する物の作り直しを含む)
        u32 blas_updates = 0;      // このフレームに合わせ直した(refit)、変形する物の BLAS の数
        bool tlas_build = false;   // このフレームに TLAS を作り直した
        u64 memory = 0;            // 加速構造と、作るときの入力・作業用のバッファのメモリ(バイト)
    };

    // レイを飛ばすパスが読むシーンの表: TLAS(スロット scene_tlas)と、当たった面を読む常駐描画シーンのバッファ。
    // パスの setup で read() し、記録で bind() したものをルート定数に入れる(シェーダーは ne/raytracing.hlsli)。
    // メッシュの頂点・インデックス・マテリアルはバインドレスで読む(描画のパスと同じく、グラフでは宣言しない)
    struct rg_raytracing_scene
    {
        rg_acceleration_structure tlas;
        rg_buffer instances;
        rg_buffer instance_meshes;
        rg_buffer mesh_draws;
        rg_buffer groups;
        rg_buffer instance_deforms;
        rg_buffer deformed_positions;    // 変形済みの頂点の位置のバッファ(変形するインスタンスがあるときだけ。読むと宣言する)
        rg_buffer deformed_attributes;

        static rg_raytracing_scene read( rg_builder& builder, render_graph& graph, const gpu_scene& gpu, rg_acceleration_structure graph_tlas );
        shader::raytracing_scene bind( const rg_context& context ) const noexcept;
    };

    // add_passes() の結果
    struct rg_scene_tlas
    {
        rg_acceleration_structure tlas;   // シーンの TLAS(無効なら TLAS が無い)
        bool complete = false;            // 静的な物の BLAS がすべてそろっている(BLAS を作るのを待っているメッシュが無い)
    };

    class scene_raytracing final : non_copyable
    {
    public:
        explicit scene_raytracing( rhi::device& device, const scene_raytracing_settings& options = {} );
        ~scene_raytracing();

        // 変わった所の BLAS と TLAS を作るパスを足し、TLAS を返す。DXR 1.1 に対応していない、まだ一度も作っていない、
        // 静的なインスタンスが無いときは無効なハンドル。BLAS を作っている途中なら、作り終えた物だけの TLAS(complete = false)。
        // フレームに 1 回、gpu_scene::apply() の後(描画スレッド)
        rg_scene_tlas add_passes( render_graph& graph, const gpu_scene& gpu );

        // 次の add_passes() から使う
        scene_raytracing_settings& settings() noexcept;
        const scene_raytracing_statistics& statistics() const noexcept;

    private:
        struct impl;   // engine/src/render/scene_raytracing.cpp
        std::unique_ptr<impl> m_impl;
    };
}
