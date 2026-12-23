// ddgi_capture.hlsl / ddgi_trace.hlsl / ddgi_project.hlsl / ddgi_debug.hlsl と
// ne.ddgi / ne.debug.ddgi(features/ddgi.cpp、ddgi_bake_passes.cpp)が共有する定義
#ifndef NE_INTEROP_DDGI_PASSES_H
#define NE_INTEROP_DDGI_PASSES_H

#include "interop/bake_lighting.h"
#include "ne/interop/environment.h"
#include "ne/interop/ddgi.h"   // ddgi_hits
#include "ne/interop/raytracing.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint ddgi_project_group_size = 64;
        static const uint ddgi_reduced_size = 16;   // 射影でまとめたキューブの 1 面(face_size はこれの倍数)
        static const uint max_ddgi_updates = 42;   // 1 フレームにベイクするプローブ(6 面ずつまとめてカリングできる数)

        // キャプチャのフレームの定数(b1、面ごと)。ルート定数(b0)は draw_constants(ne/interop/draw.h)
        struct ddgi_capture_frame
        {
            float4x4 view_projection;          // 面の向きの射影(90 度、reversed-Z、遠方無限)。位置はプローブからの相対(ワールド − プローブ)
            float4x4 shadow_view_projection;   // ベイク専用の影のマップ(ワールド → クリップ。reversed-Z で光源の側が 1)
            float3   probe_position;           // プローブの元の位置(格子の点。再配置のずれはプローブのバッファから足す)
            uint     shadow_map;               // Texture2D(D32)。invalid_index なら影なし
            float    shadow_normal_offset;     // 影を読む位置を法線の向きにずらす距離(メートル。テクセルの大きさから)
            uint     probe;                    // プローブのバッファの中の番号
            float    shadow_texel;             // 影のマップの 1 テクセル(UV)
            float    padding;
            bake_lighting lighting;
        };
        NE_SHADER_SIZE( ddgi_capture_frame, 384 );

        // レイのベイク(ddgi_trace.hlsl、cs_6_5)のルート定数(b0)。グループ(SV_GroupID.x)がこのフレームの更新の番号で、
        // 射影と同じ区画(6 × ddgi_reduced_size²)ごとに rays_per_block 本のレイを飛ばし、区画にまとめた値を u0 に書く
        // (ddgi_traced_*。射影の ddgi_project_rays_cs が読む)
        struct ddgi_trace_constants
        {
            raytracing_scene scene;
            uint rays_per_block;     // 1〜ddgi_max_rays_per_block
            uint frame;              // 区画の中の向きを散らす(フレームごとに変える)
        };
        NE_SHADER_SIZE( ddgi_trace_constants, 32 );

        static const uint ddgi_max_rays_per_block = 16;

        // レイのベイクのフレームの定数(b1)
        struct ddgi_trace_frame
        {
            bake_lighting lighting;
            uint4  probes[ ( max_ddgi_updates + 3 ) / 4 ];   // 更新ごとのプローブの番号(4 つずつ詰める)
            float4 positions[ max_ddgi_updates ];             // 更新ごと: xyz 格子の点(ずれはプローブのバッファから足す)、w 距離の上限
        };
        NE_SHADER_SIZE( ddgi_trace_frame, 1072 );

        // レイのベイクの結果(1 更新ぶん。ddgi_traced_stride バイト): 先頭に ddgi_traced_summary、続いて区画ごとの
        // 放射輝度と表面の割合(half4 = uint2)、距離の平均と 2 乗の平均(half2 = uint)
        struct ddgi_traced_summary
        {
            ddgi_hits hits;          // back_ratio は裏面の立体角の合計(射影が covered で割って割合にする)
            float  covered;          // 立体角の合計
            float2 padding;
        };
        NE_SHADER_SIZE( ddgi_traced_summary, 64 );

        static const uint ddgi_traced_radiance_offset = 64;
        static const uint ddgi_traced_distance_offset = ddgi_traced_radiance_offset + 6 * ddgi_reduced_size * ddgi_reduced_size * 8;
        static const uint ddgi_traced_stride = ddgi_traced_distance_offset + 6 * ddgi_reduced_size * ddgi_reduced_size * 4;

        static const uint ddgi_relocate_bit = 0x80000000u;   // ddgi_project_frame::probes のマーク: 再配置する

        // DDGI のマップへの射影のルート定数(b0)。グループ(SV_GroupID.x)がこのフレームの更新の番号。
        // ddgi_project_cs はキャプチャのアトラス(color_atlas / depth_atlas)から、
        // ddgi_project_rays_cs はレイのベイクの結果(traced)から区画を読む
        struct ddgi_project_constants
        {
            uint color_atlas;       // RGBA16F(幅 6 × face_size、高さ 更新の数 × face_size)
            uint depth_atlas;       // D32F(0 なら何も描かれていない)
            uint face_size;
            uint traced;            // ByteAddressBuffer(ddgi_traced_stride × 更新の数)
        };
        NE_SHADER_SIZE( ddgi_project_constants, 16 );

        // 射影のフレームの定数(b1)
        struct ddgi_project_frame
        {
            environment_light environment;   // 何も描かれていない所の空(キャプチャの射影だけが読む)
            uint4  probes[ ( max_ddgi_updates + 3 ) / 4 ];   // 更新ごとのプローブの番号(4 つずつ詰める。ddgi_relocate_bit)
            float4 cells[ max_ddgi_updates ];                 // 更新ごと: x 表面からの最小の距離、y ずれの上限、z 距離の上限、w 新しい値の割合(1 なら置き換える)
        };
        NE_SHADER_SIZE( ddgi_project_frame, 1040 );

        // デバッグ表示(ne.debug.ddgi)のルート定数(b0)
        struct ddgi_debug_constants
        {
            uint  ddgi;
            uint  ddgi_index;
            float radius;          // 球の半径(メートル)
            float exposure;        // 色に掛ける
        };
        NE_SHADER_SIZE( ddgi_debug_constants, 16 );
    }
}

#endif
