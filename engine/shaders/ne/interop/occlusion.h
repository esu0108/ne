// 物体が、先に描いた深度に隠れているか(遮蔽カリング)の判定。C++ とシェーダーが同じ定義を使う(シェーダーは ne/occlusion.hlsli から)。
//
// 深度のピラミッド(render::depth_pyramid::keep::farthest。reversed-Z): mip m のセルは、画面の 2^( m + 1 ) ピクセル四方の一番奥の深度を持つ。
// 大きさは screen_trace::level_size( 画面, m + 1 )(切り上げで半分にしていく)。
// occluded() に渡す型 Pyramid が持つもの:
//   float4 clip( float3 world ): カメラのクリップ空間の位置
//   float2 viewport(): 画面の大きさ(ピクセル)
//   uint3 size( uint mip ): xy = mip の大きさ(mip が無ければ何でもよい)、z = mip の数
//   float farthest( uint2 cell, uint mip ): セルの深度
#ifndef NE_INTEROP_OCCLUSION_H
#define NE_INTEROP_OCCLUSION_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_OCCLUSION_FN
#else
#define NE_OCCLUSION_FN inline
#endif

namespace ne
{
    namespace shader
    {
        namespace occlusion
        {
#ifndef __HLSL_VERSION
            using glm::ceil;
            using glm::clamp;
            using glm::log2;
            using glm::max;
            using glm::min;
#endif

            // sphere(xyz が中心、w が半径。ワールド)を囲む箱を画面へ写し、箱の一番手前の深度が、箱が覆う所の一番奥の深度より奥なら隠れている。
            // 迷う所は「隠れていない」にする
            template <typename Pyramid>
            NE_OCCLUSION_FN bool occluded( Pyramid pyramid, float4 sphere )
            {
                const float2 viewport = pyramid.viewport();
                float2 low = float2( 1.0f, 1.0f );
                float2 high = float2( 0.0f, 0.0f );
                float nearest = 0.0f;
                for( uint c = 0u; c < 8u; ++c )
                {
                    const float3 side = float3( ( c & 1u ) != 0u ? 1.0f : -1.0f, ( c & 2u ) != 0u ? 1.0f : -1.0f, ( c & 4u ) != 0u ? 1.0f : -1.0f );
                    const float4 clip = pyramid.clip( float3( sphere.x, sphere.y, sphere.z ) + side * sphere.w );
                    if( clip.w <= 1e-4f )
                    {
                        return false;   // カメラの後ろへ回る箱(近い)は調べない
                    }
                    const float2 uv = float2( clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f );
                    low = min( low, uv );
                    high = max( high, uv );
                    nearest = max( nearest, clip.z / clip.w );
                }
                low = clamp( low, float2( 0.0f, 0.0f ), float2( 1.0f, 1.0f ) );
                high = clamp( high, float2( 0.0f, 0.0f ), float2( 1.0f, 1.0f ) );
                // 箱が 2x2 セルに収まる mip
                const float2 pixels = ( high - low ) * viewport;
                const uint mip = uint( max( ceil( log2( max( max( pixels.x, pixels.y ), 1.0f ) ) ) - 1.0f, 0.0f ) );
                const uint3 size = pyramid.size( mip );
                if( mip >= size.z )
                {
                    return false;   // 画面のほとんどを覆う箱(近い)は調べない(一番粗い mip でも 2x2 セルに収まらない)
                }
                const uint2 last = uint2( size.x - 1u, size.y - 1u );
                const uint shift = mip + 1u;
                const uint2 a = min( uint2( uint( low.x * viewport.x ) >> shift, uint( low.y * viewport.y ) >> shift ), last );
                const uint2 b = min( uint2( uint( high.x * viewport.x ) >> shift, uint( high.y * viewport.y ) >> shift ), last );
                const float farthest = min( min( pyramid.farthest( a, mip ), pyramid.farthest( uint2( b.x, a.y ), mip ) ),
                                            min( pyramid.farthest( uint2( a.x, b.y ), mip ), pyramid.farthest( b, mip ) ) );
                return nearest < farthest;
            }
        }
    }
}

#endif
