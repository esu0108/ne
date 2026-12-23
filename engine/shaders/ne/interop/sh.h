// 球面調和関数(SH)。C++ とシェーダーが同じ定義を使う。
//
// 実数の基底(単位の向き (x, y, z))。並びは
//   Y00, Y1-1, Y10, Y11, Y2-2, Y2-1, Y20, Y21, Y22
// - 3 バンド(9 係数。sh9_*): 値 = Σ 係数[ i ] × Y_i( 向き )。環境光は 照度 ÷ π の係数を持つ
//   (ディフューズ = albedo × max( 0, 値( N ) ))
// - 2 バンド(L1。4 係数を色ごと。sh_l1): 照度のボリューム(ne/render/irradiance_volume.h)が使う。放射輝度を射影した係数を持ち、
//   sh_l1::irradiance() でランバートの拡散で畳み込んだ照度 ÷ π にする
#ifndef NE_INTEROP_SH_H
#define NE_INTEROP_SH_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_SH_FN
#else
#define NE_SH_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        static const uint sh9_count = 9;

        struct sh9_basis
        {
            float value[ sh9_count ];
        };

        // 単位の向き n での 9 個の基底の値
        NE_SH_FN sh9_basis sh9_basis_at( float3 n )
        {
            sh9_basis b;
            b.value[ 0 ] = 0.282095f;
            b.value[ 1 ] = 0.488603f * n.y;
            b.value[ 2 ] = 0.488603f * n.z;
            b.value[ 3 ] = 0.488603f * n.x;
            b.value[ 4 ] = 1.092548f * n.x * n.y;
            b.value[ 5 ] = 1.092548f * n.y * n.z;
            b.value[ 6 ] = 0.315392f * ( 3.0f * n.z * n.z - 1.0f );
            b.value[ 7 ] = 1.092548f * n.x * n.z;
            b.value[ 8 ] = 0.546274f * ( n.x * n.x - n.y * n.y );
            return b;
        }

        // L1 を色ごとに持つ SH。1 次が 0 次に比べて強いと、線形の式は反対側で負になり、輪の模様も出る。そこで照度は
        // Geomerics の非線形の復元で求める(平均と一番明るい向きは線形の式と同じで、負にならない)
        namespace sh_l1
        {
#ifndef __HLSL_VERSION
            // HLSL の組み込みと同じ名前で書けるように(C++ だけ。この名前空間の中だけに置く)
            using glm::dot;
            using glm::length;
            using glm::max;
            using glm::min;
            inline float pow( float x, float y ) { return std::pow( x, y ); }
#endif

            static const float basis0 = 0.282095f;           // Y00
            static const float basis1 = 0.488603f;           // 1 次の基底 = basis1 × 向きの成分
            static const float cosine_band1 = 2.0f / 3.0f;   // ランバートの畳み込みの 1 次の倍率 ÷ π(0 次は 1)

            struct rgb
            {
                float4 r;   // 赤の ( Y00, Y1-1, Y10, Y11 ) の係数
                float4 g;
                float4 b;
            };

            NE_SH_FN rgb zero()
            {
                rgb sh;
                sh.r = float4( 0.0f, 0.0f, 0.0f, 0.0f );
                sh.g = sh.r;
                sh.b = sh.r;
                return sh;
            }

            // 単位の向き n での 4 個の基底の値
            NE_SH_FN float4 basis_at( float3 n )
            {
                return float4( basis0, basis1 * n.y, basis1 * n.z, basis1 * n.x );
            }

            // 単位の向き direction から来る放射輝度 radiance を、立体角 weight の分だけ足す
            NE_SH_FN rgb add( rgb sh, float3 direction, float3 radiance, float weight )
            {
                const float4 b = basis_at( direction ) * weight;
                sh.r += b * radiance.x;
                sh.g += b * radiance.y;
                sh.b += b * radiance.z;
                return sh;
            }

            // sh に other × weight を足す(補間に使う)
            NE_SH_FN rgb add_scaled( rgb sh, rgb other, float weight )
            {
                sh.r += other.r * weight;
                sh.g += other.g * weight;
                sh.b += other.b * weight;
                return sh;
            }

            // 1 つの色の係数 c から、単位の法線 n の照度 ÷ π
            NE_SH_FN float irradiance_channel( float4 c, float3 n )
            {
                const float mean = c.x * basis0;                                        // 全方向の平均
                const float3 slope = float3( c.w, c.y, c.z ) * ( basis1 * cosine_band1 );   // 向きによる増え方(線形の式の 1 次)
                const float strength = length( slope );
                if( mean <= 0.0f )
                {
                    return 0.0f;
                }
                if( strength <= mean * 1e-4f )
                {
                    return mean;
                }
                const float ratio = min( strength / mean, 1.0f );
                const float q = 0.5f * ( 1.0f + dot( slope / strength, n ) );
                const float p = 1.0f + 2.0f * ratio;
                const float a = ( 1.0f - ratio ) / ( 1.0f + ratio );
                return mean * ( a + ( 1.0f - a ) * ( p + 1.0f ) * pow( max( q, 0.0f ), p ) );
            }

            NE_SH_FN float3 irradiance( rgb sh, float3 n )
            {
                return float3( irradiance_channel( sh.r, n ), irradiance_channel( sh.g, n ), irradiance_channel( sh.b, n ) );
            }
        }
    }
}

#undef NE_SH_FN

#endif
