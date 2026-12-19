// instance_cull.hlsl と indirect_renderer(render/indirect_renderer.cpp)が共有する定義
#ifndef NE_INTEROP_INSTANCE_CULL_H
#define NE_INTEROP_INSTANCE_CULL_H

#include "ne/interop/gpu_scene.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint cull_group_size = 64;   // 1スレッドが1つ(reset・compact は描画グループ、cull はインスタンス)
        static const uint max_cull_views = 256;   // 1 回のカリングで扱う視点(dispatch の y が視点の番号)

        // ルート定数(b0)。バッファは視点ごとに並ぶ: コマンドは group_count 個ずつ、可視リストは visible_stride 個ずつ、
        // 範囲ごとの数は cull_range_count 個ずつ
        struct cull_constants
        {
            uint4 class_first;         // 普通の組の中の、マテリアルの種類ごとの範囲の先頭(x は 0。フェード中の組も同じ並び。compact が使う)
            uint instance_count;
            uint group_count;          // 1 つの視点のコマンドの数(普通の組 + フェード中の組。フェードを使わないリストは普通の組だけ)
            uint normal_group_count;   // 普通の組の数(compact: これより後ろはフェード中の組の範囲)
            uint instances;         // バインドレス番号: instance
            uint instance_meshes;   // バインドレス番号: インスタンスごとのメッシュ番号(u32)
            uint mesh_draws;        // バインドレス番号: mesh_draws
            uint groups;            // バインドレス番号: draw_group
            uint visible_stride;    // 1 つの視点の可視リストの要素数
            uint lod_states;        // バインドレス番号: 前のフレームの LOD(u32 × インスタンス数)。invalid_index なら幅なし
            uint instance_list;     // バインドレス番号: カリングするインスタンスの番号(u32 × instance_count)。invalid_index なら全部
        };
        NE_SHADER_SIZE( cull_constants, 56 );

        static const uint cull_no_forced_lod = 0xFFFFFFFFu;

        // 1 つの視点の視錐台・条件・LOD の選び方(b1 の cull_views の要素)
        struct cull_view
        {
            float4 planes[ 6 ];   // 内側が dot( n, p ) + d >= 0(ne::math::extract_frustum)
            // LOD l は「誤差(メッシュ空間)× インスタンスの倍率 × lod_factor ≤ 境界球までの距離」なら使える(画面上の誤差が
            // 許す画素数以下)。使える中で一番粗い LOD を選ぶ。前のフレームより粗くするときは距離に 0.8 を掛ける(行き来しない幅)
            float3 lod_camera;    // 選ぶ基準の位置(メインのカメラ。影のパスも同じにする)
            float  lod_factor;    // 画面の高さの半分 × 投影の倍率 ÷ 許す画素数
            uint   required_flags;   // このフラグをすべて持つインスタンスだけを描く(instance_flag_*)
            uint   lod_forced;    // cull_no_forced_lod でなければ、この LOD に固定する
            uint   lod_offset;    // 選んだ LOD に足す(影は粗くてよい)
            uint   lod_write;     // 1 なら LOD の状態を u2 に書く(視点が1つのメインのパスだけ)。切り替えのフェードもこのパスだけ
            float  lod_fade_step; // 1 フレームに進めるフェードの割合(delta_time ÷ フェードの時間)。0 ならすぐ切り替える
            uint   excluded_flags;   // このフラグをどれか持つインスタンスは描かない
            uint   padding0;
            uint   padding1;
        };
        NE_SHADER_SIZE( cull_view, 144 );

        // b1(使うのは先頭の視点の数だけ。C++ はその分だけ送る)
        struct cull_views
        {
            cull_view views[ max_cull_views ];
        };

        // 間接描画の引数バッファの1コマンド(reset が書き、cull がインスタンス数を数える)。
        // 並びは command_signature の引数の順: D3D12_INDEX_BUFFER_VIEW、ルート定数 draw_id、D3D12_DRAW_INDEXED_ARGUMENTS
        struct draw_command
        {
            uint4 index_buffer;   // draw_group::index_buffer
            uint  draw_id;
            uint  index_count;
            uint  instance_count;
            uint  first_index;
            int   base_vertex;
            uint  first_instance;
        };
        NE_SHADER_SIZE( draw_command, 40 );
        static const uint draw_command_instance_count_offset = 24;   // HLSL には offsetof が無いので値で持つ

        // compact が詰めたコマンドの範囲(普通 / フェード中 × マテリアルの種類)と、範囲ごとの数(ExecuteIndirect のカウントバッファ)。
        // 範囲の番号は (フェード中 ? material_class_count : 0) + 種類。1 つの視点のコマンドは普通の組、フェード中の組の順に、
        // それぞれ種類の順に並ぶ(範囲の大きさは、その種類の組の数)
        static const uint cull_range_fade_first = material_class_count;
        static const uint cull_range_count = material_class_count * 2u;

        inline uint cull_range_of( bool fade, uint material_class ) { return ( fade ? cull_range_fade_first : 0u ) + material_class; }

        // 範囲の先頭(1 つの視点のコマンドの中の番号)。class_first は cull_constants::class_first
        inline uint cull_range_first( uint range, uint normal_group_count, uint4 class_first )
        {
            return ( range >= cull_range_fade_first ? normal_group_count : 0u ) + class_first[ range % cull_range_fade_first ];
        }
    }
}

#endif
