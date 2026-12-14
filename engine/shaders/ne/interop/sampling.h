// 向きの割り付けと見本の選び方。C++ とシェーダーが同じ定義を使う
// (環境のベイク: ne_cook の GPU と render::bake_environment() の CPU。ライトマップのベイク。BRDF の表)。
//
//   キューブマップ: 面は Direct3D の TextureCube の決まり(+X、−X、+Y、−Y、+Z、−Z。左手系)。ne の向き (x, y, z) は (x, y, −z) で読む
//   パノラマ: u = 0.5 + atan2( x, −z ) ÷ 2π、v = acos( y ) ÷ π(ne の向き。上の行が真上、u = 0.5 が −Z)
#ifndef NE_INTEROP_SAMPLING_H
#define NE_INTEROP_SAMPLING_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_SAMPLING_FN
#else
#define NE_SAMPLING_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        namespace sampling
        {
#ifndef __HLSL_VERSION
            // HLSL の組み込みと同じ名前で書けるように(C++ だけ。この名前空間の中だけに置く)
            using glm::abs;
            using glm::acos;
            using glm::clamp;
            using glm::cos;
            using glm::cross;
            using glm::dot;
            using glm::floor;
            using glm::max;
            using glm::normalize;
            using glm::sin;
            using glm::sqrt;
            inline float atan2( float y, float x ) { return std::atan2( y, x ); }
            inline float saturate( float x ) { return glm::clamp( x, 0.0f, 1.0f ); }
            inline uint reversebits( uint bits )
            {
                bits = ( bits << 16u ) | ( bits >> 16u );
                bits = ( ( bits & 0x55555555u ) << 1u ) | ( ( bits & 0xAAAAAAAAu ) >> 1u );
                bits = ( ( bits & 0x33333333u ) << 2u ) | ( ( bits & 0xCCCCCCCCu ) >> 2u );
                bits = ( ( bits & 0x0F0F0F0Fu ) << 4u ) | ( ( bits & 0xF0F0F0F0u ) >> 4u );
                return ( ( bits & 0x00FF00FFu ) << 8u ) | ( ( bits & 0xFF00FF00u ) >> 8u );
            }
#endif

            static const float pi = 3.14159265358979f;

            // --- キューブマップ ---

            // 面 face の位置 (s, t)(−1〜1。s は右、t は下)の向き(Direct3D の左手系。正規化していない)
            NE_SAMPLING_FN float3 cube_face_direction( uint face, float s, float t )
            {
                switch( face )
                {
                case 0: return float3( 1.0f, -t, -s );
                case 1: return float3( -1.0f, -t, s );
                case 2: return float3( s, 1.0f, t );
                case 3: return float3( s, -1.0f, -t );
                case 4: return float3( s, -t, 1.0f );
                default: return float3( -s, -t, -1.0f );
                }
            }

            // 面の画素の中心の ne の向き(単位)と、その画素の立体角
            struct cube_texel
            {
                float3 direction;
                float  solid_angle;
            };

            NE_SAMPLING_FN cube_texel cube_texel_at( uint face, uint x, uint y, uint size )
            {
                const float s = ( float( x ) + 0.5f ) / float( size ) * 2.0f - 1.0f;
                const float t = ( float( y ) + 0.5f ) / float( size ) * 2.0f - 1.0f;
                const float3 c = cube_face_direction( face, s, t );
                const float r2 = dot( c, c );
                cube_texel texel;
                texel.direction = normalize( float3( c.x, c.y, -c.z ) );   // TextureCube の向き → ne の向き
                texel.solid_angle = 4.0f / ( float( size ) * float( size ) * r2 * sqrt( r2 ) );
                return texel;
            }

            // ne の向き d(単位でなくてよい)が通る面と、その面の位置 (s, t)(−1〜1。cube_face_direction() の逆)
            struct cube_coordinate
            {
                uint  face;
                float s;
                float t;
            };

            NE_SAMPLING_FN cube_coordinate cube_coordinate_of( float3 d )
            {
                const float3 c = float3( d.x, d.y, -d.z );   // ne の向き → TextureCube の向き
                const float3 a = abs( c );
                cube_coordinate coordinate;
                if( a.x >= a.y && a.x >= a.z )
                {
                    coordinate.face = c.x > 0.0f ? 0u : 1u;
                    coordinate.s = ( c.x > 0.0f ? -c.z : c.z ) / a.x;
                    coordinate.t = -c.y / a.x;
                }
                else if( a.y >= a.z )
                {
                    coordinate.face = c.y > 0.0f ? 2u : 3u;
                    coordinate.s = c.x / a.y;
                    coordinate.t = ( c.y > 0.0f ? c.z : -c.z ) / a.y;
                }
                else
                {
                    coordinate.face = c.z > 0.0f ? 4u : 5u;
                    coordinate.s = ( c.z > 0.0f ? c.x : -c.x ) / a.z;
                    coordinate.t = -c.y / a.z;
                }
                return coordinate;
            }

            // --- パノラマ ---

            NE_SAMPLING_FN float2 panorama_uv( float3 d )
            {
                return float2( 0.5f + atan2( d.x, -d.z ) * ( 0.5f / pi ), acos( clamp( d.y, -1.0f, 1.0f ) ) / pi );
            }

            NE_SAMPLING_FN float3 panorama_direction( float2 uv )
            {
                const float theta = uv.y * pi;
                const float phi = ( uv.x - 0.5f ) * 2.0f * pi;
                const float s = sin( theta );
                return float3( s * sin( phi ), cos( theta ), -s * cos( phi ) );
            }

            // --- 見本 ---

            // R2 列(Roberts 2018)の i 番目([0, 1)²)。フレームや見本の番号で進める低食い違い点列
            NE_SAMPLING_FN float2 r2( uint i )
            {
                const float2 a = float2( 0.7548776662f, 0.5698402910f );
                const float2 p = float2( 0.5f + a.x * float( i ), 0.5f + a.y * float( i ) );
                return float2( p.x - floor( p.x ), p.y - floor( p.y ) );
            }

            // 見本 i / count の 2 次元の低食い違い点列(1 つ目はレイヤーの中心)
            NE_SAMPLING_FN float2 hammersley( uint i, uint count )
            {
                return float2( ( float( i ) + 0.5f ) / float( count ), float( reversebits( i ) ) * 2.3283064365386963e-10f );
            }

            // 法線 n の正規直交の基底(Duff et al. 2017)
            struct tangent_basis
            {
                float3 t;
                float3 b;
            };

            NE_SAMPLING_FN tangent_basis tangent_frame( float3 n )
            {
                const float sign_z = n.z >= 0.0f ? 1.0f : -1.0f;
                const float a = -1.0f / ( sign_z + n.z );
                const float c = n.x * n.y * a;
                tangent_basis basis;
                basis.t = float3( 1.0f + sign_z * n.x * n.x * a, sign_z * c, -sign_z * n.x );
                basis.b = float3( c, sign_z + n.y * n.y * a, -n.y );
                return basis;
            }

            // 法線 n の空間の向き local(z が n)をワールドへ
            NE_SAMPLING_FN float3 from_tangent( tangent_basis basis, float3 n, float3 local )
            {
                return basis.t * local.x + basis.b * local.y + n * local.z;
            }

            // 法線 +Z の空間の、余弦で重み付けした向き(u は [0, 1)²)
            NE_SAMPLING_FN float3 sample_cosine( float2 u )
            {
                const float r = sqrt( u.x );
                const float phi = 2.0f * pi * u.y;
                return float3( r * cos( phi ), r * sin( phi ), sqrt( max( 1.0f - u.x, 0.0f ) ) );
            }

            // 法線 n の周りの、余弦で重み付けした向き
            NE_SAMPLING_FN float3 cosine_direction( float3 n, float2 u )
            {
                return normalize( from_tangent( tangent_frame( n ), n, sample_cosine( u ) ) );
            }

            // GGX の分布 D(α = roughness²)
            NE_SAMPLING_FN float ggx_distribution( float n_dot_h, float alpha )
            {
                const float a2 = alpha * alpha;
                const float f = ( n_dot_h * a2 - n_dot_h ) * n_dot_h + 1.0f;
                return a2 / ( pi * f * f );
            }

            // 法線 +Z の空間の、GGX(α)に従うハーフベクトル
            NE_SAMPLING_FN float3 sample_ggx( float2 xi, float alpha )
            {
                const float a2 = alpha * alpha;
                const float phi = 2.0f * pi * xi.x;
                const float cos_theta = sqrt( ( 1.0f - xi.y ) / ( 1.0f + ( a2 - 1.0f ) * xi.y ) );
                const float sin_theta = sqrt( saturate( 1.0f - cos_theta * cos_theta ) );
                return float3( sin_theta * cos( phi ), sin_theta * sin( phi ), cos_theta );
            }

            // 法線 +Z の空間で、視線の向き v(面から目へ、単位、v.z > 0)から見える GGX(α)の微小面の法線
            // (見える法線の分布。球の帽子で選ぶ Dupuy & Benyoub 2023)。反射の向きは reflect( −v, h )。u は [0, 1)²
            NE_SAMPLING_FN float3 sample_ggx_visible( float3 v, float alpha, float2 u )
            {
                const float3 stretched = normalize( float3( v.x * alpha, v.y * alpha, v.z ) );
                const float phi = 2.0f * pi * u.x;
                const float z = ( 1.0f - u.y ) * ( 1.0f + stretched.z ) - stretched.z;
                const float sin_theta = sqrt( saturate( 1.0f - z * z ) );
                const float3 h = float3( sin_theta * cos( phi ), sin_theta * sin( phi ), z ) + stretched;
                return normalize( float3( h.x * alpha, h.y * alpha, max( h.z, 0.0f ) ) );
            }
        }
    }
}

#undef NE_SAMPLING_FN

#endif
