// スロット light_clusters のバッファ(点光源・スポットライトと、視錐台のクラスタごとの光の一覧)。
// C++ は ne.light_clusters(features/light_clusters.cpp)が作り、シェーダーは ne/light_clusters.hlsli で読む。
//
// クラスタ: 画面を light_cluster_tiles_x × light_cluster_tiles_y のタイルに分け、カメラの前方向の距離を
// light_cluster_slices 段に指数で分ける(段 = log( 距離 ) × slice_scale + slice_bias)。
//
// バッファの並び(バイト):
//   [ 0, 16 )                              light_cluster_header
//   [ light_clusters_lights_offset, … )    local_light × max_local_lights(使うのは header.light_count 個)
//   [ light_clusters_counts_offset, … )    uint × light_cluster_count(クラスタごとの光の数)
//   [ light_clusters_indices_offset, … )   uint × light_cluster_count × max_lights_per_cluster(光の番号)
#ifndef NE_INTEROP_LIGHT_CLUSTERS_H
#define NE_INTEROP_LIGHT_CLUSTERS_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_LIGHT_CLUSTER_FN
#else
#include <cmath>
#define NE_LIGHT_CLUSTER_FN inline
#endif

namespace ne
{
    namespace shader
    {
#ifndef __HLSL_VERSION
        using std::log;
#endif
        static const uint light_cluster_tiles_x = 16;
        static const uint light_cluster_tiles_y = 9;
        static const uint light_cluster_slices = 24;
        static const uint light_cluster_count = light_cluster_tiles_x * light_cluster_tiles_y * light_cluster_slices;
        static const uint max_lights_per_cluster = 128;   // 超えた分はそのクラスタでは捨てる
        static const uint max_local_lights = 4096;        // 1 フレームに使う光の数(超えた分は無視する)
        static const uint light_cluster_group_size = 64;  // クラスタ分けの compute(1スレッド = 1クラスタ)

        struct light_cluster_header
        {
            uint  light_count;
            float near_plane;    // カメラの近い面(メートル)。深度(reversed-Z、遠方無限)から距離 = near_plane / depth
            float slice_scale;
            float slice_bias;
        };
        NE_SHADER_SIZE( light_cluster_header, 16 );

        // 点光源とスポットライト(スポットでなければ spot_scale = 0、spot_offset = 1)
        struct local_light
        {
            float3 position;      // ワールド
            float  range;         // ここで光が 0 になる
            float3 intensity;     // 光度(線形 RGB。距離 d での照度 = intensity / d²)
            float  spot_scale;    // スポットの角度の減衰: saturate( cos × spot_scale + spot_offset )²
            float3 direction;     // スポットの光が進む向き(ワールド。正規化済み)
            float  spot_offset;
            float3 view_center;   // クラスタ分けに使う境界球(ビュー空間)
            float  cull_radius;
        };
        NE_SHADER_SIZE( local_light, 64 );

        static const uint light_clusters_lights_offset = 16;
        static const uint light_clusters_counts_offset = light_clusters_lights_offset + max_local_lights * 64;
        static const uint light_clusters_indices_offset = light_clusters_counts_offset + light_cluster_count * 4;
        static const uint light_clusters_size = light_clusters_indices_offset + light_cluster_count * max_lights_per_cluster * 4;

        // 近い面と遠い面(段の範囲。遠い面より先は最後の段)から、段の式の係数を求める
        NE_LIGHT_CLUSTER_FN float2 light_cluster_slice_params( float near_plane, float far_plane )
        {
            const float scale = float( light_cluster_slices ) / log( far_plane / near_plane );
            return float2( scale, -log( near_plane ) * scale );
        }

        // カメラの前方向の距離 → 段(0 〜 light_cluster_slices - 1)
        NE_LIGHT_CLUSTER_FN uint light_cluster_slice( float view_depth, float slice_scale, float slice_bias )
        {
            const float s = log( view_depth > 1e-6f ? view_depth : 1e-6f ) * slice_scale + slice_bias;
            const float last = float( light_cluster_slices - 1 );
            return uint( s < 0.0f ? 0.0f : ( s > last ? last : s ) );
        }

        // ピクセル → クラスタの番号(width × height は出力の大きさ)
        NE_LIGHT_CLUSTER_FN uint light_cluster_index( uint x, uint y, uint width, uint height, uint slice )
        {
            uint tx = x * light_cluster_tiles_x / width;
            uint ty = y * light_cluster_tiles_y / height;
            tx = tx < light_cluster_tiles_x ? tx : light_cluster_tiles_x - 1;
            ty = ty < light_cluster_tiles_y ? ty : light_cluster_tiles_y - 1;
            return ( slice * light_cluster_tiles_y + ty ) * light_cluster_tiles_x + tx;
        }
    }
}

#undef NE_LIGHT_CLUSTER_FN

#endif
