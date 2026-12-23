// ビューごとの共通の定数(b2。ne/view.hlsli の ne_view)。renderer がビューごとに 1 回だけ
// render::make_view_constants() で作って送り、描画・compute のどの機能のシェーダーも読む。
// 視点・投影とその逆・前のフレームの行列・ジッター・時間・解像度・フレーム番号など、機能によらない値だけを持つ
// (機能に固有の値は各機能の構造体に置く)
#ifndef NE_INTEROP_VIEW_H
#define NE_INTEROP_VIEW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        struct view_constants
        {
            float4x4 view;                                 // ワールド → ビュー
            float4x4 view_projection;                      // ワールド → クリップ(ジッターあり。ラスタライズに使う)
            float4x4 inverse_view_projection;              // NDC → ワールド(ジッターあり)
            float4x4 unjittered_view_projection;           // ワールド → クリップ(ジッターなし。モーションベクトル・線の描画など)
            float4x4 inverse_unjittered_view_projection;   // NDC → ワールド(ジッターなし)
            float4x4 previous_view_projection;             // 前のフレームの ワールド → クリップ(ジッターなし)
            float4x4 reproject;                            // このフレームの NDC(x, y, 深度, 1。ジッターあり)→ 前のフレームのクリップ(ジッターなし)
            float4x4 unjittered_reproject;                 // reproject のジッターなしの NDC から
            float3   camera_position;                      // ワールド
            float    near_plane;                           // 近い面(深度 d の距離は near_plane / d。逆Z・遠方無限)
            float3   camera_forward;                       // 視線の向き(ワールド。ビュー空間の -Z)
            uint     frame_index;                          // このビューで描いたフレームの数(下位 32bit。ノイズをずらす)
            float3   camera_right;                         // ワールドでの画面の右(ビュー空間の +X)
            float    pixel_spread;                         // 距離 1 での 1 ピクセルの高さ(2 tan( 縦の画角 / 2 ) / 高さ)
            float3   camera_up;                            // ワールドでの画面の上(ビュー空間の +Y)
            float    time;                                 // 秒
            float2   viewport_size;                        // 出力の大きさ(ピクセル)
            float2   jitter;                               // ピクセル(右・下が正。-0.5〜0.5)
            float2   projection_scale;                     // 射影の [0][0] と [1][1](ビュー空間の xy / 距離 → NDC の xy)
            float    delta_time;                           // 前のフレームからの時間(秒)
            float    padding;
            // ピクセルへの向き(ジッターあり): NDC(x, y)の向き = ray_center + x·ray_right + y·ray_up。camera_forward の成分が 1 なので、
            // 位置 = camera_position + 向き × カメラの前方向の距離(行列を使わずに深度から位置を戻す。view_ray())。
            // 向きが要るときは必ずこれを使う(逆行列で戻した点からカメラの位置を引くと、原点から遠い所で float の刻みの分ずれる)
            float3   ray_center;
            float    padding1;
            float3   ray_right;
            float    padding2;
            float3   ray_up;
            float    padding3;
        };
        NE_SHADER_SIZE( view_constants, 656 );

#ifdef __HLSL_VERSION
#define NE_VIEW_FN
#else
#define NE_VIEW_FN inline
#endif

        // NDC(x, y)のピクセルへの向き(camera_forward の成分が 1)
        NE_VIEW_FN float3 view_ray( view_constants v, float2 ndc )
        {
            return v.ray_center + v.ray_right * ndc.x + v.ray_up * ndc.y;
        }

        // ジッターなしの NDC(x, y)のピクセルへの向き(camera_forward の成分が 1)
        NE_VIEW_FN float3 unjittered_view_ray( view_constants v, float2 ndc )
        {
            return view_ray( v, ndc + float2( 2.0f, -2.0f ) * v.jitter / v.viewport_size );   // NDC の y は上向き
        }

#undef NE_VIEW_FN
    }
}

#endif
