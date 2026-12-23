// 地形の高さをたどる上向きのレイ(水面の反射)。C++ とシェーダーが同じ定義を使う。
//
// LOD の木(terrain::lod_tree)のノードごとの一番高い所を使い、レイがそれより上にある間はノードごと飛ばす。飛ばせたら 1 つ粗い LOD、
// 飛ばせなければ 1 つ細かい LOD で確かめ、一番細かい LOD(タイル)でも飛ばせない所だけ、サンプルの間隔ほどの歩幅で高さと比べる。
// レイは上向きなので、ノードに入る所で一番高い所より上なら、出るまでずっと上にいる。
// march() に渡す型 Field が持つもの:
//   int layer_at( float2 xz ): xz を受け持つ層(内側の層が先)。無ければ -1
//   area layer( int id ): 層の範囲
//   float top( int id, uint level, uint2 node ): ノードの中の一番高い所(height() はこれを越えない)
//   float height( int id, float2 xz ): 当たる面の高さ
#ifndef NE_INTEROP_HEIGHT_TRACE_H
#define NE_INTEROP_HEIGHT_TRACE_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_HEIGHT_TRACE_FN
#else
#define NE_HEIGHT_TRACE_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        namespace height_trace
        {
#ifndef __HLSL_VERSION
            using glm::abs;
            using glm::floor;
            using glm::length;
            using glm::max;
            using glm::min;
#endif

            static const uint tile_cells = 32u;    // LOD 0 のノードの一辺(サンプルの間隔の数。terrain::tile_cells)
            static const uint max_levels = 16u;    // terrain::max_lod_levels
            static const float start = 0.5f;       // 調べ始める所(メートル。出た面に当たらない)
            static const float growth = 0.04f;     // 高さと比べる歩幅: 進んだ距離のこの割合(と、サンプルの間隔の大きいほう)
            static const uint refine_steps = 6u;   // 当たった所を二分法で詰める回数

            // 層の範囲(ワールドの x, z)
            struct area
            {
                float2 low;
                float2 high;
                float2 hole_min;   // 穴(内側の層が受け持つ)。hole_min >= hole_max なら無い
                float2 hole_max;
                float spacing;     // サンプルの間隔
                uint levels;       // LOD の数(1〜)
            };

            struct height_hit
            {
                bool  hit;
                int   layer;
                float t;   // 当たった所までの距離(メートル)
            };

            // LOD level のノードの数(LOD 0 が full 個。1 つ粗くなるごとに半分、端数は切り上げ)
            NE_HEIGHT_TRACE_FN uint node_count( uint full, uint level ) { return ( full + ( 1u << level ) - 1u ) >> level; }

            // p から向き d(どの成分も 0 でない)へ進んで、長方形 low〜high から出るまでの t(p は中)
            NE_HEIGHT_TRACE_FN float exit_t( float2 p, float2 d, float2 low, float2 high )
            {
                const float tx = ( ( d.x > 0.0f ? high.x : low.x ) - p.x ) / d.x;
                const float tz = ( ( d.y > 0.0f ? high.y : low.y ) - p.y ) / d.y;
                return max( min( tx, tz ), 0.0f );
            }

            // p(外)から向き d へ進んで、長方形 low〜high に入るまでの t。入らなければ miss
            NE_HEIGHT_TRACE_FN float entry_t( float2 p, float2 d, float2 low, float2 high, float miss )
            {
                const float2 a = ( low - p ) / d;
                const float2 b = ( high - p ) / d;
                const float2 first = min( a, b );
                const float2 last = max( a, b );
                const float enter = max( first.x, first.y );
                return enter >= 0.0f && enter < min( last.x, last.y ) ? enter : miss;
            }

            // origin から direction(単位、y > 0)へ distance まで。top より上へ出るか、層の外へ出るか、max_steps 回で見つからなければ外れ
            template <typename Field>
            NE_HEIGHT_TRACE_FN height_hit march( Field field, float3 origin, float3 direction, float distance, float top, uint max_steps )
            {
                height_hit result;
                result.hit = false;
                result.layer = -1;
                result.t = distance;
                // 真上へのレイも、向きの成分を 0 にしない(割るため)
                const float2 d = float2( abs( direction.x ) > 1.0e-5f ? direction.x : 1.0e-5f, abs( direction.z ) > 1.0e-5f ? direction.z : 1.0e-5f );
                const float nudge = 0.01f / max( length( d ), 1.0e-3f );   // 境目のちょうど上で止まらないよう、少し先へ(間隔に対する割合)
                float t = start;
                float above = 0.0f;   // 面より上だと分かっている一番先
                uint level = 0u;
                uint steps = 0u;
                while( steps < max_steps && t < distance )
                {
                    const float3 p = origin + direction * t;
                    const float2 xz = float2( p.x, p.z );
                    const int id = p.y > top ? -1 : field.layer_at( xz );
                    if( id < 0 )
                    {
                        break;
                    }
                    ++steps;
                    const area a = field.layer( id );
                    level = min( level, a.levels - 1u );
                    const float size = a.spacing * float( tile_cells << level );
                    const float2 last = max( floor( ( a.high - a.low ) / size - 1.0e-4f ), float2( 0.0f, 0.0f ) );   // 端の上の点は端のノードへ
                    const float2 node = min( max( floor( ( xz - a.low ) / size ), float2( 0.0f, 0.0f ) ), last );
                    const float2 low = a.low + node * size;
                    float leave = exit_t( xz, d, low, min( low + float2( size, size ), a.high ) );   // 粗いノードは層の外へはみ出す
                    if( a.hole_min.x < a.hole_max.x && a.hole_min.y < a.hole_max.y )
                    {
                        leave = min( leave, entry_t( xz, d, a.hole_min, a.hole_max, leave ) );
                    }
                    const float end = t + leave;
                    if( p.y > field.top( id, level, uint2( uint( node.x ), uint( node.y ) ) ) )
                    {
                        above = end;
                        t = end + a.spacing * nudge;
                        ++level;
                        continue;
                    }
                    if( level > 0u )
                    {
                        --level;
                        continue;
                    }
                    while( t < end && steps < max_steps )
                    {
                        const float3 q = origin + direction * t;
                        if( q.y < field.height( id, float2( q.x, q.z ) ) )
                        {
                            float below = t;
                            for( uint k = 0u; k < refine_steps; ++k )
                            {
                                const float middle = 0.5f * ( above + below );
                                const float3 m = origin + direction * middle;
                                if( m.y < field.height( id, float2( m.x, m.z ) ) )
                                {
                                    below = middle;
                                }
                                else
                                {
                                    above = middle;
                                }
                            }
                            result.hit = true;
                            result.layer = id;
                            result.t = below;
                            return result;
                        }
                        above = t;
                        t += max( a.spacing, t * growth );
                        ++steps;
                    }
                    t = max( t, end + a.spacing * nudge );
                }
                return result;
            }
        }
    }
}

#undef NE_HEIGHT_TRACE_FN

#endif
