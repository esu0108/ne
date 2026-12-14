// 環境マップのベイクのシェーダー(environment_*.hlsl、brdf_lut.hlsl)と ne_cook(gpu_environment_baker.cpp)が共有する定義。
//
// 向きは ne の向き(右手系・Y が上・-Z が前)。
// - パノラマ(正距円筒): u = 0.5 + atan2( x, -z ) ÷ 2π(画像の中央が -Z、右へ行くと +X)、v = acos( y ) ÷ π(上端が +Y)
// - キューブマップの面は Direct3D の TextureCube の決まり(左手系)で、面の向き c は ne の向き ( c.x, c.y, -c.z )
//   (エンジンは shaders/ne/environment.hlsli の ne_cube_direction() で読む)
//
// パノラマ: half4 の mip(mip 0 から順に、行を詰める。mip m の大きさは max( 幅 >> m, 1 ) × max( 高さ >> m, 1 ))のバッファ。
// mip 0 は CPU が書き、残りは environment_downsample_cs が作る。読む側は自分で双線形・mip 間の補間をする(u は繰り返し、v は端で止める)
//
// 出力(RWByteAddressBuffer):
// - 画素: half4。mip ごとに、面ごとに行を詰める(texel_offset はその mip の先頭の画素の番号)
// - ブロック: BC6H の 16 バイト。mip ごとに、面ごとにブロックの行を詰める(block_offset はその mip の先頭のブロックの番号)
#ifndef NE_COOK_ENVIRONMENT_BAKE_INTEROP_H
#define NE_COOK_ENVIRONMENT_BAKE_INTEROP_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint environment_bake_group_size = 8;   // 8 × 8 スレッド(面の画素、ブロック、格子の点)
        static const uint environment_sh_group_threads = environment_bake_group_size * environment_bake_group_size;
        static const uint environment_sh_floats = 28;        // SH の 1 グループの和: 9 係数 × rgb(と詰め物 1 つ)

        // パノラマ(g_buffers。上の並び)
        struct environment_panorama
        {
            uint buffer;
            uint width;    // mip 0 の大きさ
            uint height;
            uint mips;
        };

        // パノラマの mip を 1 つ作る(mip − 1 の 2 × 2 の平均。奇数の大きさは端を繰り返す。u0 のパノラマ)
        struct environment_downsample_constants
        {
            environment_panorama panorama;
            uint mip;
            uint padding0;
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( environment_downsample_constants, 32 );

        // プリフィルタ: キューブマップの 1 つの mip の全部の面の画素(ルート定数 b0)
        struct environment_prefilter_constants
        {
            environment_panorama panorama;
            uint face_size;      // この mip の面の一辺
            uint mip;            // 0 はぼかさない
            uint mip_count;      // 粗さ = mip ÷ ( mip_count − 1 )
            uint sample_count;   // 1 画素の GGX の見本の数
            uint texel_offset;
            uint padding0;   // 配列にしない(cbuffer では要素ごとに 16 バイトになる)
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( environment_prefilter_constants, 48 );

        // BC6H: 1 つの mip の全部の面の画素 → ブロック
        struct environment_bc6h_constants
        {
            uint face_size;      // この mip の面の一辺(画素)
            uint texel_offset;
            uint block_offset;
            uint quality;        // 1 なら 2 つの区画のモードも試す(遅いが良い)
        };
        NE_SHADER_SIZE( environment_bc6h_constants, 16 );

        // SH: パノラマの格子の点の放射輝度を SH に射影し、グループごとの和を書く
        struct environment_sh_constants
        {
            environment_panorama panorama;
            uint grid_width;
            uint grid_height;
            uint grid_mip;       // 格子に合わせて読むパノラマの mip
            uint padding;
        };
        NE_SHADER_SIZE( environment_sh_constants, 32 );

        // BRDF の表(x = n·v、y = 粗さ。float2)
        struct brdf_lut_constants
        {
            uint size;
            uint sample_count;
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( brdf_lut_constants, 16 );
    }
}

#endif
