// ne.light_probes のベイクの区画: プローブの周りの全方向を、キューブの 6 面 × light_probe_reduced_size² の区画に分けて、
// 区画ごとに表面の放射輝度の平均・表面の割合・距離の平均と 2 乗の平均を持つ(射影が照度と距離のマップにする)。
// キャプチャ(light_probe_project.hlsl の reduce_blocks)とレイ(light_probe_trace.hlsl)が、同じ add_sample() で区画にまとめる:
//   何にも当たらない向きは空(環境マップか半球の色)で、距離は上限。
//   裏面は放射輝度に入れず、距離は 0.2 倍にする(見え方の判定で近い遮るものになる。DDGI と同じ)。
// 再配置のための近い面・遠い面と裏面の立体角も集める(light_probe_hits)
#ifndef NE_LIGHT_PROBE_BLOCKS_HLSLI
#define NE_LIGHT_PROBE_BLOCKS_HLSLI

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/environment.hlsli"
#include "ne/interop/light_probes.h"

#include "interop/light_probes.h"

static const uint reduced = ne::shader::light_probe_reduced_size;
static const uint block_count = 6 * reduced * reduced;
static const float far_away = 1e30f;

// キューブの面 face の、一辺 size に分けたときの位置 xy([0, size)²)の向き(正規化していない。前の成分は 1)
float3 cube_direction_at( uint face, float2 xy, float size )
{
    const float2 ndc = ne_uv_to_ndc( xy / size );
    const float3 forward = ne::shader::light_probe_face_forward( face );
    const float3 up = ne::shader::light_probe_face_up( face );
    return forward + ndc.x * cross( forward, up ) + ndc.y * up;
}

// ( x, y ) の画素の中心の向き
float3 cube_direction( uint face, uint x, uint y, uint size )
{
    return cube_direction_at( face, float2( x, y ) + 0.5f, float( size ) );
}

// cube_direction_at() の向き d の、一辺 size に分けた 1 画素の立体角
float cube_solid_angle( float3 d, float size )
{
    const float length_squared = dot( d, d );
    return 4.0f / ( size * size * length_squared * sqrt( length_squared ) );
}

// 区画 b の向き(xyz、正規化)と立体角(w)
float4 block_direction( uint b )
{
    const uint face = b / ( reduced * reduced );
    const uint r = b % ( reduced * reduced );
    const float3 d = cube_direction( face, r % reduced, r / reduced, reduced );
    return float4( normalize( d ), cube_solid_angle( d, float( reduced ) ) );
}

// 更新 update の、4 つずつ詰めた番号(C++ の pack_probes())
uint probe_entry( uint4 entries[ ( ne::shader::max_light_probe_updates + 3 ) / 4 ], uint update )
{
    const uint4 packed = entries[ update / 4 ];
    const uint lane = update % 4;
    return lane == 0 ? packed.x : lane == 1 ? packed.y : lane == 2 ? packed.z : packed.w;
}

uint pack_half2( float2 v )
{
    return f32tof16( v.x ) | ( f32tof16( v.y ) << 16 );
}

ne::shader::light_probe_hits empty_hits()
{
    ne::shader::light_probe_hits h;
    h.closest_back_direction = float3( 0.0f, 0.0f, 1.0f );
    h.closest_back = far_away;
    h.closest_front_direction = float3( 0.0f, 0.0f, 1.0f );
    h.closest_front = far_away;
    h.farthest_front_direction = float3( 0.0f, 0.0f, 1.0f );
    h.farthest_front = -1.0f;
    h.back_ratio = 0.0f;   // 集めている間は裏面の立体角の合計(射影の最後に割合にする)
    return h;
}

// h を total に合わせる(近い面・遠い面と、裏面の立体角)
void merge_hits( inout ne::shader::light_probe_hits total, ne::shader::light_probe_hits h )
{
    total.back_ratio += h.back_ratio;
    if( h.closest_back < total.closest_back )
    {
        total.closest_back = h.closest_back;
        total.closest_back_direction = h.closest_back_direction;
    }
    if( h.closest_front < total.closest_front )
    {
        total.closest_front = h.closest_front;
        total.closest_front_direction = h.closest_front_direction;
    }
    if( h.farthest_front > total.farthest_front )
    {
        total.farthest_front = h.farthest_front;
        total.farthest_front_direction = h.farthest_front_direction;
    }
}

// 1 つの区画に集めているもの
struct block_sum
{
    float3 radiance;   // 表面の放射輝度 × 立体角
    float  front;      // 表面(空を含む)の立体角
    float  total;      // 立体角
    float2 moments;    // 距離と 2 乗 × 立体角
};

block_sum empty_block()
{
    return ( block_sum )0;
}

// 向き direction(正規化)の 1 つの見本(立体角 solid_angle)を区画に足す。distance は向きの長さ 1 の距離
void add_sample( inout block_sum block, inout ne::shader::light_probe_hits hits, float3 direction, float solid_angle, float3 radiance, float distance,
                 bool back, float max_distance )
{
    if( back )
    {
        hits.back_ratio += solid_angle;
        if( distance < hits.closest_back )
        {
            hits.closest_back = distance;
            hits.closest_back_direction = direction;
        }
        distance *= 0.2f;
    }
    else
    {
        block.radiance += radiance * solid_angle;
        block.front += solid_angle;
        if( distance < hits.closest_front )
        {
            hits.closest_front = distance;
            hits.closest_front_direction = direction;
        }
        if( min( distance, max_distance ) > hits.farthest_front )
        {
            hits.farthest_front = min( distance, max_distance );
            hits.farthest_front_direction = direction;
        }
    }
    const float clamped = min( distance, max_distance );
    block.moments += float2( clamped, clamped * clamped ) * solid_angle;
    block.total += solid_angle;
}

// 区画の値(放射輝度の平均と表面の割合 = half4、距離の平均と 2 乗の平均 = half2)
uint2 block_radiance( block_sum block )
{
    const float3 mean = block.front > 0.0f ? block.radiance / block.front : float3( 0.0f, 0.0f, 0.0f );
    return uint2( pack_half2( mean.rg ), pack_half2( float2( mean.b, block.front / max( block.total, 1e-12f ) ) ) );
}

uint block_distance( block_sum block )
{
    return pack_half2( block.moments / max( block.total, 1e-12f ) );
}

#endif
