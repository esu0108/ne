// ne.light_probes の射影(DDGI): プローブの周りの区画(light_probe_blocks.hlsli)から、照度と距離のマップを作って
// プローブのバッファへ書く。1 グループが 1 つのプローブ(SV_GroupID.x がこのフレームの更新の番号)。並びは ne/interop/light_probes.h。
//
// 1. 区画を集める。light_probe_project_cs: キャプチャしたキューブの 6 面(アトラスの 1 行)の画素を区画にまとめる
//    (何も描かれていない所(深度 0)は空、色のアルファ 0 は裏面)。light_probe_project_rays_cs: レイのベイク
//    (light_probe_trace.hlsl)がまとめた区画を読む。
// 2. 照度のマップ: テクセルの向き n に対して、区画を max( 0, n·d ) × 立体角 × 表面の割合で重み付けした平均(= 照度 ÷ π)。
//    距離のマップ: max( 0, n·d )^50 × 立体角で重み付けした平均。
// 3. 裏面の割合が light_probe_inside_ratio を超えれば状態 -1(物の中)、そうでなければ 1。値が有限でなければ 0(まだ値が無い)。
//    再配置のマークがあれば、ずれを light_probe_relocate() で動かす(次のベイクはその位置から描く)。
// 新しい値の割合(cells[ 更新 ].w)が 1 より小さく、前の値が使えるなら(状態 1)、マップは前の値と混ぜる(dynamic の撮り直し)。

#include "light_probe_blocks.hlsli"

ConstantBuffer<ne::shader::light_probe_project_constants> g_project : register( b0, space0 );
ConstantBuffer<ne::shader::light_probe_project_frame> g_frame : register( b1, space0 );

RWByteAddressBuffer g_probes : register( u0, space0 );

static const uint group_size = ne::shader::light_probe_project_group_size;
static const uint irradiance_texels = ne::shader::light_probe_irradiance_size * ne::shader::light_probe_irradiance_size;
static const uint distance_texels = ne::shader::light_probe_distance_size * ne::shader::light_probe_distance_size;

groupshared uint2 gs_radiance[ block_count ];   // half4: rgb、a は表面の割合
groupshared uint gs_distance[ block_count ];    // half2: 距離の平均、2 乗の平均
groupshared ne::shader::light_probe_hits gs_hits[ group_size ];
groupshared float gs_all[ group_size ];
groupshared uint gs_bad[ group_size ];

// 1. キャプチャのアトラスの画素を区画にまとめる
void reduce_blocks( uint update, uint thread, float max_distance, inout ne::shader::light_probe_hits hits, inout float covered )
{
    const uint face_size = g_project.face_size;
    const uint k = face_size / reduced;
    Texture2D color_atlas = g_textures[ g_project.color_atlas ];
    Texture2D depth_atlas = g_textures[ g_project.depth_atlas ];
    [loop] for( uint b = thread; b < block_count; b += group_size )
    {
        const uint face = b / ( reduced * reduced );
        const uint r = b % ( reduced * reduced );
        const uint bx = r % reduced;
        const uint by = r / reduced;
        block_sum block = empty_block();
        [loop] for( uint t = 0; t < k * k; ++t )
        {
            const uint x = bx * k + t % k;
            const uint y = by * k + t / k;
            const float3 d = cube_direction( face, x, y, face_size );
            const float scale = length( d );
            const float3 direction = d / scale;
            const int3 pixel = int3( face * face_size + x, update * face_size + y, 0 );
            const float depth = depth_atlas.Load( pixel ).r;
            float distance = max_distance;
            bool back = false;
            float3 texel;
            if( depth > 0.0f )
            {
                const float4 surface = color_atlas.Load( pixel );
                texel = surface.rgb;
                back = surface.a < 0.5f;
                distance = ne::shader::light_probe_capture_near / depth * scale;   // 前の向きの深さ × 長さ
            }
            else
            {
                texel = ne_sky_radiance( g_frame.environment, direction );
            }
            add_sample( block, hits, direction, cube_solid_angle( d, float( face_size ) ), texel, distance, back, max_distance );
        }
        covered += block.total;
        gs_radiance[ b ] = block_radiance( block );
        gs_distance[ b ] = block_distance( block );
    }
}

// 1. レイのベイクがまとめた区画を読む(近い面・遠い面と立体角はグループの先頭のスレッドが持つ)
void load_traced_blocks( uint update, uint thread, inout ne::shader::light_probe_hits hits, inout float covered )
{
    ByteAddressBuffer traced = g_buffers[ g_project.traced ];
    const uint base = update * ne::shader::light_probe_traced_stride;
    [loop] for( uint b = thread; b < block_count; b += group_size )
    {
        gs_radiance[ b ] = traced.Load2( base + ne::shader::light_probe_traced_radiance_offset + b * 8 );
        gs_distance[ b ] = traced.Load( base + ne::shader::light_probe_traced_distance_offset + b * 4 );
    }
    if( thread == 0 )
    {
        const ne::shader::light_probe_traced_summary summary = traced.Load<ne::shader::light_probe_traced_summary>( base );
        hits = summary.hits;
        covered = summary.covered;
    }
}

// 2. 照度と距離のマップのテクセルを書く(blend < 1 なら前の値と混ぜる)。値が有限でなければ true
bool write_maps( uint address, uint thread, float max_distance, float blend )
{
    bool bad = false;
    [loop] for( uint o = thread; o < irradiance_texels + distance_texels; o += group_size )
    {
        const bool irradiance = o < irradiance_texels;
        const uint size = irradiance ? ne::shader::light_probe_irradiance_size : ne::shader::light_probe_distance_size;
        const uint texel = irradiance ? o : o - irradiance_texels;
        const float3 n = ne::shader::light_probe_texel_direction( texel % size, texel / size, size );
        float4 sum = float4( 0.0f, 0.0f, 0.0f, 0.0f );
        [loop] for( uint b = 0; b < block_count; ++b )
        {
            const float4 block = block_direction( b );
            const float cosine = max( dot( n, block.xyz ), 0.0f );
            if( irradiance )
            {
                const uint2 packed = gs_radiance[ b ];
                const float w = cosine * block.w * f16tof32( packed.y >> 16 );
                sum += float4( f16tof32( packed.x ), f16tof32( packed.x >> 16 ), f16tof32( packed.y ), 1.0f ) * w;
            }
            else
            {
                const uint packed = gs_distance[ b ];
                const float w = pow( cosine, 50.0f ) * block.w;
                sum += float4( f16tof32( packed ), f16tof32( packed >> 16 ), 0.0f, 1.0f ) * w;
            }
        }
        if( irradiance )
        {
            const uint at = address + ne::shader::light_probe_irradiance_offset + texel * 8;
            float3 value = sum.w > 0.0f ? sum.rgb / sum.w : float3( 0.0f, 0.0f, 0.0f );
            if( blend < 1.0f )
            {
                const uint2 old = g_probes.Load2( at );
                value = lerp( float3( f16tof32( old.x ), f16tof32( old.x >> 16 ), f16tof32( old.y ) ), value, blend );
            }
            bad = bad || any( !isfinite( value ) );
            g_probes.Store2( at, uint2( pack_half2( value.rg ), pack_half2( float2( value.b, 0.0f ) ) ) );
        }
        else
        {
            const uint at = address + ne::shader::light_probe_distance_offset + texel * 4;
            float2 value = sum.w > 0.0f ? sum.xy / sum.w : float2( max_distance, max_distance * max_distance );
            if( blend < 1.0f )
            {
                const uint old = g_probes.Load( at );
                value = lerp( float2( f16tof32( old ), f16tof32( old >> 16 ) ), value, blend );
            }
            bad = bad || any( !isfinite( value ) );
            g_probes.Store( at, pack_half2( value ) );
        }
    }
    return bad;
}

// 2. と 3.: マップを書き、状態と再配置を決める(区画は groupshared、hits と covered はスレッドごと)
void finish_probe( uint update, uint thread, ne::shader::light_probe_hits hits, float covered )
{
    const uint packed_probe = probe_entry( g_frame.probes, update );
    const uint probe = packed_probe & ~ne::shader::light_probe_relocate_bit;
    const float4 cell = g_frame.cells[ update ];   // x 表面からの最小の距離、y ずれの上限、z 距離の上限、w 新しい値の割合
    const uint address = probe * ne::shader::light_probe_stride;
    gs_hits[ thread ] = hits;
    gs_all[ thread ] = covered;
    GroupMemoryBarrierWithGroupSync();

    // 前の値が使えなければ(まだ値が無い・物の中)置き換える
    const float blend = asfloat( g_probes.Load( address + 12 ) ) > 0.0f ? cell.w : 1.0f;
    gs_bad[ thread ] = write_maps( address, thread, cell.z, blend ) ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    if( thread != 0 )
    {
        return;
    }

    ne::shader::light_probe_hits total = empty_hits();
    float total_all = 0.0f;
    uint bad = 0;
    for( uint i = 0; i < group_size; ++i )
    {
        merge_hits( total, gs_hits[ i ] );
        total_all += gs_all[ i ];
        bad |= gs_bad[ i ];
    }
    total.back_ratio /= max( total_all, 1e-6f );
    float3 offset = asfloat( g_probes.Load3( address ) );
    if( ( packed_probe & ne::shader::light_probe_relocate_bit ) != 0 && all( isfinite( offset ) ) )
    {
        offset = ne::shader::light_probe_relocate( offset, total, cell.x, cell.y );
    }
    if( !all( isfinite( offset ) ) )
    {
        offset = float3( 0.0f, 0.0f, 0.0f );
    }
    const float state = bad != 0 ? 0.0f : ( total.back_ratio > ne::shader::light_probe_inside_ratio ? -1.0f : 1.0f );
    g_probes.Store4( address, asuint( float4( offset, state ) ) );
}

[numthreads( group_size, 1, 1 )]
void light_probe_project_cs( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    ne::shader::light_probe_hits hits = empty_hits();
    float covered = 0.0f;   // 立体角の合計
    reduce_blocks( group.x, thread, g_frame.cells[ group.x ].z, hits, covered );
    finish_probe( group.x, thread, hits, covered );
}

[numthreads( group_size, 1, 1 )]
void light_probe_project_rays_cs( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    ne::shader::light_probe_hits hits = empty_hits();
    float covered = 0.0f;
    load_traced_blocks( group.x, thread, hits, covered );
    finish_probe( group.x, thread, hits, covered );
}
