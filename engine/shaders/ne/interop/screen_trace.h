// 画面空間のレイ(Hi-Z の階層のマーチ。FidelityFX SSSR の形を reversed-Z にしたもの)。C++ とシェーダーが同じ定義を使う。
//
// 深度の階層: level 0 = scene_depth(元の大きさ W × H)。level k(1〜)は ceil( W / 2^k ) × ceil( H / 2^k ) で、セル p は level 0 の
//   [ p·2^k, ( p + 1 )·2^k ) を受け持ち、その中で一番手前の深度(reversed-Z なので最大)を持つ(端の外は端の値を繰り返したものとみなす)。
//   level 1〜 は深度のピラミッド(shaders/depth_pyramid.hlsl。mip m が level m + 1)。
// 画面の位置は (u, v, 深度): UV は 0〜1(y 下向き)、深度は reversed-Z の NDC(近い 1 → 無限遠 0)。透視の写像なので、ワールドの直線は
//   この空間でも直線になる(向きは 2 点の差で作る)。
// march() に渡す型 Depth が持つもの:
//   float load( int level, float2 cell ): 段 level のセル cell(番号。範囲の外は渡さない)の深度
//   bool give_up(): 毎回の前に呼ぶ。true なら打ち切って hit = false(シェーダーは wave の残りが少ないとき。C++ のテストは false)
#ifndef NE_INTEROP_SCREEN_TRACE_H
#define NE_INTEROP_SCREEN_TRACE_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_SCREEN_TRACE_FN
#else
#define NE_SCREEN_TRACE_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        namespace screen_trace
        {
#ifndef __HLSL_VERSION
            using glm::floor;
            inline float exp2( float x ) { return std::exp2( x ); }
#endif

            static const uint max_pyramid_levels = 8;   // ピラミッドの段の数の上限(UAV の mip の上限)
            static const float no_plane = 3.0e38f;      // 届かない境界

            // level の大きさ(元の大きさ full の ceil( full / 2^level ))
            NE_SCREEN_TRACE_FN uint level_size( uint full, uint level )
            {
                return ( full + ( 1u << level ) - 1u ) >> level;
            }

            // 元の大きさ width × height のピラミッドの段の数(level 1〜。1 × 1 になるか max_pyramid_levels まで)
            NE_SCREEN_TRACE_FN uint pyramid_levels( uint width, uint height )
            {
                uint size = width > height ? width : height;
                uint levels = 0u;
                while( size > 1u && levels < max_pyramid_levels )
                {
                    size = ( size + 1u ) >> 1u;
                    ++levels;
                }
                return levels;
            }

            // march() の結果
            struct march_hit
            {
                float3 position;   // 止まった所(u, v, 深度)
                bool   hit;        // level 0 の面の後ろに入った(厚みなどの確認は呼ぶ側)
            };

            // 1 次元の境界: 向き d へ進むとき、位置 p(セルの単位)の次のセルの境界までの t
            NE_SCREEN_TRACE_FN float boundary_t( float p, float d, float origin, float inverse, float resolution )
            {
                const float offset = 0.005f / resolution;   // 境界のちょうど上で止まらないよう、少し先のセルへ
                const float plane = d < 0.0f ? floor( p ) / resolution - offset : ( floor( p ) + 1.0f ) / resolution + offset;
                return ( plane - origin ) * inverse;
            }

            // origin(画面の位置)から direction(画面の位置の差)へ、size(level 0 の大きさ)の画面を top_level までの段で進む。
            // 画面の外・無限遠へ出るか、max_steps 回で見つからないか、depth.give_up() なら hit = false
            template <typename Depth>
            NE_SCREEN_TRACE_FN march_hit march( Depth depth, float3 origin, float3 direction, float2 size, int top_level, uint max_steps )
            {
                const float3 inverse = float3( direction.x != 0.0f ? 1.0f / direction.x : no_plane,
                                               direction.y != 0.0f ? 1.0f / direction.y : no_plane,
                                               direction.z != 0.0f ? 1.0f / direction.z : no_plane );
                // 始めの点のセル(level 0)の境界まで進める(自分のピクセルで止まらない)
                float t = boundary_t( origin.x * size.x, direction.x, origin.x, inverse.x, size.x );
                {
                    const float ty = boundary_t( origin.y * size.y, direction.y, origin.y, inverse.y, size.y );
                    t = ty < t ? ty : t;
                }
                float3 position = origin + direction * t;

                march_hit found;
                found.hit = false;
                found.position = position;
                int level = 0;
                uint steps = 0u;
                while( steps < max_steps )
                {
                    if( position.x < 0.0f || position.x >= 1.0f || position.y < 0.0f || position.y >= 1.0f || position.z <= 0.0f )
                    {
                        break;   // 画面の外か、無限遠より先
                    }
                    if( depth.give_up() )
                    {
                        break;
                    }
                    const float scale = exp2( -float( level ) );
                    const float2 resolution = size * scale;
                    const float2 cell_position = float2( position.x * resolution.x, position.y * resolution.y );
                    const float surface = depth.load( level, floor( cell_position ) );

                    // セルの境界・面の深度の平面のうち近い方まで。reversed-Z: 面より手前(position.z が大きい)にいる間だけ進む。
                    // 面の平面は遠ざかる(深度が減る)ときだけ届く
                    const float tx = boundary_t( cell_position.x, direction.x, origin.x, inverse.x, resolution.x );
                    const float ty = boundary_t( cell_position.y, direction.y, origin.y, inverse.y, resolution.y );
                    const float tz = direction.z < 0.0f ? ( surface - origin.z ) * inverse.z : no_plane;
                    const float t_cell = tx < ty ? tx : ty;
                    const float t_next = t_cell < tz ? t_cell : tz;
                    const bool in_front = surface < position.z;
                    const bool skipped = in_front && t_cell < tz;   // 面に届かずにセルを抜けた: 粗い段へ
                    if( in_front )
                    {
                        t = t_next;
                        position = origin + direction * t;
                    }
                    if( skipped )
                    {
                        level = level < top_level ? level + 1 : level;
                    }
                    else if( level == 0 )
                    {
                        found.hit = true;   // 一番細かい段で面の平面に届いたか、面の後ろにいる
                        break;
                    }
                    else
                    {
                        --level;   // 細かい段で確認直す
                    }
                    ++steps;
                }
                found.position = position;
                return found;
            }

            // 当たりの確からしさ(0〜1): 面と止まった所の距離 gap(m)が thickness までは 1 から下がり(2 乗)、画面の端 edge(UV)の
            // 幅で 0 へ。uv は止まった所
            NE_SCREEN_TRACE_FN float hit_confidence( float gap, float thickness, float2 uv, float edge )
            {
                const float g = thickness > 0.0f ? gap / thickness : 1.0f;
                const float close = g >= 1.0f ? 0.0f : ( 1.0f - g ) * ( 1.0f - g );
                const float low_side = uv.x < uv.y ? uv.x : uv.y;            // 左・上の端までの距離
                const float high_side = 1.0f - ( uv.x > uv.y ? uv.x : uv.y );   // 右・下の端までの距離
                const float border = ( low_side < high_side ? low_side : high_side ) / edge;
                const float b = border < 0.0f ? 0.0f : ( border > 1.0f ? 1.0f : border );
                return close * b * b * ( 3.0f - 2.0f * b );
            }
        }
    }
}

#undef NE_SCREEN_TRACE_FN

#endif
