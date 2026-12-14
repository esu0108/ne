// ライトプローブ(スロット light_probes / light_probe_index)の並びと、DDGI の共通の計算。C++(ne.light_probes、テスト)と
// シェーダー(ne/light_probes.hlsli、ne.lighting、ne.light_probes のキャプチャと射影)が共有する。
//
// light_probes: プローブごとに light_probe_stride バイト。brick_probes 個ずつのスロット(ブリックの格納先)に分かれる。
//   プローブの番号 = スロット × light_probe_brick_probes + ブリックの中の番号(.nprobes の LPRB と同じ並び):
//   [   0,   16)  float3 ずれ(再配置。ワールド)+ float 状態(1 なら使える、0 ならまだ値が無い、-1 なら物の中で使わない)
//   [  16,  304)  照度 ÷ π のオクタヘドラルのマップ 6 × 6(テクセルごとに half4。rgb、a は 0)
//   [ 304, 1088)  距離のマップ 14 × 14(テクセルごとに half2。距離の平均と、距離の 2 乗の平均)
//   向きはワールド(環境の回転と強さを含む)。マップは x が速い。
//
// light_probe_index(索引。ne.light_probes が持ち、変わった所だけ書き直す):
//   [ 0, 64 )                         light_probe_header
//   [ 64, 64 + 128 × volume_count )   light_probe_volume
//   slots_offset                      light_probe_slot × slot_count(スロットに入っているブリックと、読み込んだ後のフェード)
//   grid_offset                       uint × grid_counts の積(ワールドの格子。セルに重なるボリュームの番号を 4 つまで。8 ビットずつ、0xFF は無し)
//   ボリュームごとの table_offset             uint × ブリックの数(スロットの番号 | light_probe_ambient_bit。読み込んでいなければ light_probe_no_slot)
//   ボリュームごとの ambient_offset           light_probe_ambient × ブリックの数(読み込んでいない間の粗い代わり)
//
// ボリュームの中の位置は 0〜1 の単位の座標(unit)で表す。プローブは各軸 counts 個のセルの中心 ( i + 0.5 ) / counts に並び
// (そこから「ずれ」だけ動く)、セル c はブリック c / brick_size の、ブリックの中の c % brick_size(番号は x が速い)。
// キューブの 6 面(+X, −X, +Y, −Y, +Z, −Z)の向きは light_probe_face_forward() / light_probe_face_up()(右 = cross( 前, 上 ))。
#ifndef NE_INTEROP_LIGHT_PROBES_H
#define NE_INTEROP_LIGHT_PROBES_H

#include "ne/interop/octahedral.h"
#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_PROBE_FN
#else
#define NE_PROBE_FN inline
#endif

namespace ne
{
    namespace shader
    {
#ifndef __HLSL_VERSION
        using glm::abs;
        using glm::dot;
        using glm::length;
        using glm::max;
        using glm::min;
        using glm::normalize;
#endif

        static const uint max_light_probe_volumes = 64;
        static const uint light_probe_irradiance_size = 6;    // 照度のマップの一辺
        static const uint light_probe_distance_size = 14;     // 距離のマップの一辺
        static const uint light_probe_irradiance_offset = 16;
        static const uint light_probe_distance_offset = 16 + 8 * 6 * 6;
        static const uint light_probe_stride = 16 + 8 * 6 * 6 + 4 * 14 * 14;   // 1088
        static const float light_probe_inside_ratio = 0.25f;  // 裏面がこの割合を超えたら「物の中にある」(DDGI と同じ)
        static const float light_probe_capture_near = 0.05f;  // キャプチャの射影の近い面
        static const float light_probe_max_offset = 0.45f;    // 再配置のずれの上限(セルの短い辺に対して)
        static const uint light_probe_brick_size = 4;         // ブリックの一辺のプローブの数
        static const uint light_probe_brick_probes = 64;      // 1 つのブリック(スロット)のプローブの数
        static const uint light_probe_no_slot = 0x7FFFFFFFu;  // 索引の表: ブリックを読み込んでいない
        static const uint light_probe_ambient_bit = 0x80000000u;   // 索引の表: 粗い代わり(light_probe_ambient)がある
        static const uint light_probe_empty_slot = 0xFFFFFFFFu;    // light_probe_slot::volume: 空いている
        static const uint light_probe_grid_entries = 4;       // 格子の 1 つのセルに入るボリュームの数

        struct light_probe_header
        {
            uint   volume_count;
            uint   slot_count;
            uint   slots_offset;      // バイト
            uint   grid_offset;       // バイト
            float3 grid_origin;       // 格子のワールドの角
            float  grid_inverse_cell; // 1 ÷ セルの一辺(メートル)
            uint3  grid_counts;
            uint   padding0;
            uint4  padding1;
        };
        NE_SHADER_SIZE( light_probe_header, 64 );

        struct light_probe_volume
        {
            affine_rows world_to_unit;   // ワールド → ボリュームの単位の座標(0〜1)
            affine_rows unit_to_world;
            uint3 counts;
            uint  table_offset;          // バイト(ブリックごとに uint)
            float normal_bias;           // 読む位置を法線の向きにずらす距離(メートル)
            float view_bias;             // 読む位置をカメラの向きへずらす距離(メートル)
            uint  ambient_offset;        // バイト(ブリックごとに light_probe_ambient)
            uint  padding0;
        };
        NE_SHADER_SIZE( light_probe_volume, 128 );

        // スロット(GPU のバッファの brick_probes 個の格納先)に入っているブリック
        struct light_probe_slot
        {
            uint  volume;   // ボリュームの番号(light_probe_empty_slot なら空き)
            uint  brick;    // ボリュームの中のブリックの番号
            float fade;     // 0〜1(読み込んだ直後は粗い代わりから徐々に移る)
            uint  padding0;
        };
        NE_SHADER_SIZE( light_probe_slot, 16 );

        // 粗い代わり: 6 軸(+X, −X, +Y, −Y, +Z, −Z)の照度 ÷ π(half4。rgb、a は 0)
        struct light_probe_ambient
        {
            uint2 axes[ 6 ];
        };
        NE_SHADER_SIZE( light_probe_ambient, 48 );

        NE_PROBE_FN uint3 light_probe_brick_counts( uint3 counts )
        {
            return uint3( ( counts.x + light_probe_brick_size - 1u ) / light_probe_brick_size, ( counts.y + light_probe_brick_size - 1u ) / light_probe_brick_size,
                          ( counts.z + light_probe_brick_size - 1u ) / light_probe_brick_size );
        }

        // セル cell のブリックの番号(ボリュームの中)
        NE_PROBE_FN uint light_probe_brick_of( uint3 cell, uint3 counts )
        {
            const uint3 bricks = light_probe_brick_counts( counts );
            const uint3 b = uint3( cell.x / light_probe_brick_size, cell.y / light_probe_brick_size, cell.z / light_probe_brick_size );
            return b.x + bricks.x * ( b.y + bricks.y * b.z );
        }

        // セル cell のブリックの中の番号
        NE_PROBE_FN uint light_probe_local_of( uint3 cell )
        {
            const uint3 l = uint3( cell.x % light_probe_brick_size, cell.y % light_probe_brick_size, cell.z % light_probe_brick_size );
            return l.x + light_probe_brick_size * ( l.y + light_probe_brick_size * l.z );
        }

        // ブリック brick の、中の番号 local のセル
        NE_PROBE_FN uint3 light_probe_cell_of( uint brick, uint local, uint3 counts )
        {
            const uint3 bricks = light_probe_brick_counts( counts );
            const uint3 b = uint3( brick % bricks.x, ( brick / bricks.x ) % bricks.y, brick / ( bricks.x * bricks.y ) );
            const uint3 l = uint3( local % light_probe_brick_size, ( local / light_probe_brick_size ) % light_probe_brick_size,
                                   local / ( light_probe_brick_size * light_probe_brick_size ) );
            return uint3( b.x * light_probe_brick_size + l.x, b.y * light_probe_brick_size + l.y, b.z * light_probe_brick_size + l.z );
        }

        // キューブの面の前と上(右 = cross( 前, 上 )。90 度の透視投影の NDC (x, y) の向きは 前 + x × 右 + y × 上)
        NE_PROBE_FN float3 light_probe_face_forward( uint face )
        {
            const float s = ( face & 1u ) != 0u ? -1.0f : 1.0f;
            const uint axis = face >> 1;
            return float3( axis == 0u ? s : 0.0f, axis == 1u ? s : 0.0f, axis == 2u ? s : 0.0f );
        }

        NE_PROBE_FN float3 light_probe_face_up( uint face )
        {
            if( face == 2u )
            {
                return float3( 0.0f, 0.0f, -1.0f );
            }
            if( face == 3u )
            {
                return float3( 0.0f, 0.0f, 1.0f );
            }
            return float3( 0.0f, 1.0f, 0.0f );
        }

        // 一辺 size のマップのテクセル ( x, y ) の中心の向き
        NE_PROBE_FN float3 light_probe_texel_direction( uint x, uint y, uint size )
        {
            const float2 p = float2( ( float( x ) + 0.5f ) / float( size ) * 2.0f - 1.0f, ( float( y ) + 0.5f ) / float( size ) * 2.0f - 1.0f );
            return oct_decode( p );
        }

        // マップの外のテクセル(-1 か size)を、オクタヘドラルの縁で折り返した中のテクセルにする(双一次補間の隣)
        NE_PROBE_FN uint2 light_probe_fold_texel( int x, int y, int size )
        {
            const bool out_x = x < 0 || x >= size;
            const bool out_y = y < 0 || y >= size;
            if( out_x && out_y )
            {
                return uint2( x < 0 ? uint( size - 1 ) : 0u, y < 0 ? uint( size - 1 ) : 0u );
            }
            if( out_x )
            {
                return uint2( x < 0 ? 0u : uint( size - 1 ), uint( size - 1 - y ) );
            }
            if( out_y )
            {
                return uint2( uint( size - 1 - x ), y < 0 ? 0u : uint( size - 1 ) );
            }
            return uint2( uint( x ), uint( y ) );
        }

        // 距離のマップによる見え方(チェビシェフの不等式)。distance はプローブから読む位置まで
        NE_PROBE_FN float light_probe_visibility( float distance, float mean, float mean_squared )
        {
            if( distance <= mean )
            {
                return 1.0f;
            }
            const float variance = abs( mean * mean - mean_squared );
            const float d = distance - mean;
            const float chebyshev = variance / max( variance + d * d, 1e-6f );
            return max( chebyshev * chebyshev * chebyshev, 0.0f );
        }

        // ベイク(キャプチャかレイ)で求めた、プローブの周りの面までの距離(再配置に使う。向きは正規化)
        struct light_probe_hits
        {
            float3 closest_back_direction;
            float  closest_back;           // 一番近い裏面(無ければ大きな値)
            float3 closest_front_direction;
            float  closest_front;          // 一番近い表面(空も含む)
            float3 farthest_front_direction;
            float  farthest_front;         // 一番遠い表面(空も含む)
            float  back_ratio;             // 裏面の割合
        };
        NE_SHADER_SIZE( light_probe_hits, 52 );

        // 再配置(DDGI): 物の中なら一番近い裏面の向こうへ、表面に近すぎれば開けた向きへ動かし、離れていれば元の位置へ戻す。
        // ずれが max_offset を超える動きはしない(前のずれのまま)
        NE_PROBE_FN float3 light_probe_relocate( float3 offset, light_probe_hits hits, float min_front, float max_offset )
        {
            float3 next = offset;
            if( hits.back_ratio > light_probe_inside_ratio )
            {
                next = offset + hits.closest_back_direction * ( hits.closest_back + min_front * 0.5f );
            }
            else if( hits.closest_front < min_front )
            {
                if( dot( hits.closest_front_direction, hits.farthest_front_direction ) <= 0.0f )
                {
                    next = offset + hits.farthest_front_direction * min( hits.farthest_front, min_front );
                }
            }
            else if( length( offset ) > 0.0f )
            {
                const float back = min( hits.closest_front - min_front, length( offset ) );
                next = offset - normalize( offset ) * back;
            }
            return length( next ) <= max_offset ? next : offset;
        }
    }
}

#undef NE_PROBE_FN

#endif
