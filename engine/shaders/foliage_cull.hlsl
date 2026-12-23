// ne.foliage・ne.foliage_shadows のカリング。count・write の 1 グループは仕事 1 つ(視点と、続いた 64 本まで。塊ごとのふるいは C++)。
// 1. count_cs  : 1 本ずつ距離・視錐台と、先に描いた深度に隠れているか(メインのカメラだけ)を見て LOD を選び、種類と LOD の組ごとに数える(LOD の切り替えの幅では 2 つの LOD に数える)
// 2. prefix_cs : 視点ごとに組の可視リストの先頭を決め(数を順に足す)、描くもの(種類・LOD・サブメッシュ)ごとの間接描画の引数を書く
// 3. write_cs  : 同じ選び方で、可視リストに番号を書く(組の書く位置を足して取る)
//
// u0: 組の表(視点 × 組ごとに u32 が 3 つ: 数、可視リストの先頭、書く位置。C++ が 0 にしておく)
// u1: 可視リスト(視点ごとに visible_stride 個)
// u2: 間接描画の引数(視点ごとに draw_count 個の foliage_arguments)

#include "ne/bindless.hlsli"
#include "ne/occlusion.hlsli"

#include "interop/foliage.h"

ConstantBuffer<ne::shader::foliage_cull_constants> g_cull : register( b0, space0 );
ConstantBuffer<ne::shader::foliage_cull_frame> g_frame : register( b1, space0 );

RWByteAddressBuffer g_buckets : register( u0, space0 );
RWByteAddressBuffer g_visible : register( u1, space0 );
RWByteAddressBuffer g_arguments : register( u2, space0 );

// 1 本が出す可視リストの要素(LOD の切り替え中は 2 つ)
struct foliage_selection
{
    uint count;
    uint lod[ 2 ];
    uint entry[ 2 ];   // 可視リストに書く値(番号は後で足す)
};

float lod_distance( ne::shader::foliage_kind kind, uint lod )
{
    const float4 d = kind.lod_distance[ lod >> 2 ];
    const uint i = lod & 3u;
    return i == 0 ? d.x : i == 1 ? d.y : i == 2 ? d.z : d.w;
}

uint fade_entry( float amount, bool fade_in )
{
    const uint q = uint( saturate( amount ) * 127.0f + 0.5f );
    return ne::shader::foliage_has_fade | ( q << ne::shader::foliage_fade_shift ) | ( fade_in ? ne::shader::foliage_fade_in : 0u );
}

foliage_selection select_foliage( uint index, uint view_index )
{
    foliage_selection s;
    s.count = 0;
    s.lod[ 0 ] = 0;
    s.lod[ 1 ] = 0;
    s.entry[ 0 ] = 0;
    s.entry[ 1 ] = 0;
    const ne::shader::foliage_instance instance =
        g_buffers[ g_cull.instances ].Load<ne::shader::foliage_instance>( index * sizeof( ne::shader::foliage_instance ) );
    const uint kind_index = instance.packed >> 24;
    const float scale = float( ( instance.packed >> 16 ) & 0xFFu ) * ne::shader::foliage_scale_unit;
    if( scale <= 0.0f || kind_index >= g_cull.kind_count )
    {
        return s;
    }
    const ne::shader::foliage_kind kind = g_buffers[ g_cull.kinds ].Load<ne::shader::foliage_kind>( kind_index * sizeof( ne::shader::foliage_kind ) );
    const ne::shader::foliage_cull_view view = g_frame.views[ view_index ];
    if( kind.lod_count == 0 || ( view.shadow != 0 && kind.shadows == 0 ) )   // lod_count 0: 読み込み中
    {
        return s;
    }

    // 境界球(向きで回らないよう、中心の横のずれは半径に入れる)
    const float grown = scale * ne::shader::foliage_far_scale( length( instance.position - g_frame.lod_camera ), g_frame.far_grow, g_frame.grow_start, g_frame.grow_end );
    const float3 center = instance.position + float3( 0.0f, kind.bounds_center.y * grown, 0.0f );
    const float still = ( kind.bounds_radius + length( kind.bounds_center.xz ) ) * grown;   // 遠くで大きくした分も(foliage.hlsl と同じ)
    const float radius = still + ne::shader::foliage_wind::reach( kind.bounds_center.y * grown + still, g_frame.wind );   // 風で揺れる分も
    const float reach = length( center - g_frame.lod_camera );   // カメラからの距離(distance は組み込みの関数の名前)
    if( reach > kind.max_distance || ( view.max_distance > 0.0f && reach - radius > view.max_distance ) )
    {
        return s;
    }
    [unroll]
    for( uint i = 0; i < 6; ++i )
    {
        const float4 plane = view.planes[ i ];
        if( dot( plane.xyz, center ) + plane.w < -radius )
        {
            return s;
        }
    }
    if( view.shadow != 0 )
    {
        // 影が、カメラに見えている所へ届かない
        [unroll]
        for( uint r = 0; r < 6; ++r )
        {
            const float4 plane = view.receivers[ r ];
            if( dot( plane.xyz, center ) + plane.w < -radius )
            {
                return s;
            }
        }
    }

    if( ne_occluded( float4( center, radius ), g_cull.pyramid ) )
    {
        return s;
    }

    // LOD: 使い始める距離を越えた中で一番粗い LOD
    uint lod = 0;
    for( uint l = 1; l < kind.lod_count; ++l )
    {
        if( reach >= lod_distance( kind, l ) * scale )
        {
            lod = l;
        }
    }
    const float far_fade = kind.fade_start < kind.max_distance ? saturate( ( reach - kind.fade_start ) / ( kind.max_distance - kind.fade_start ) ) : 0.0f;
    float blend = 0.0f;   // 次の LOD へ移る割合
    if( lod + 1 < kind.lod_count )
    {
        const float next = lod_distance( kind, lod + 1 ) * scale;
        const float start = next * ( 1.0f - g_frame.lod_band );
        blend = saturate( ( reach - start ) / max( next - start, 1e-3f ) );
    }

    if( view.shadow != 0 )
    {
        if( far_fade > 0.5f )
        {
            return s;
        }
        s.count = 1;
        s.lod[ 0 ] = min( ( blend > 0.5f ? lod + 1 : lod ) + view.lod_offset, kind.lod_count - 1 );
        return s;
    }
    if( far_fade > 0.0f )
    {
        // 遠くで消える(LOD は混ぜない)
        s.count = 1;
        s.lod[ 0 ] = lod;
        s.entry[ 0 ] = fade_entry( far_fade, false );
        return s;
    }
    if( blend > 0.0f )
    {
        // 出ていく LOD は残り、入ってくる LOD は「ノイズ < 割合」のピクセル(互いに補う)
        s.count = 2;
        s.lod[ 0 ] = lod;
        s.entry[ 0 ] = fade_entry( blend, false );
        s.lod[ 1 ] = lod + 1;
        s.entry[ 1 ] = fade_entry( blend, true );
        return s;
    }
    s.count = 1;
    s.lod[ 0 ] = lod;
    return s;
}

uint bucket_address( uint view, uint bucket )
{
    return ( view * g_cull.bucket_count + bucket ) * 12;
}

uint first_bucket_of( uint index )
{
    const ne::shader::foliage_instance instance =
        g_buffers[ g_cull.instances ].Load<ne::shader::foliage_instance>( index * sizeof( ne::shader::foliage_instance ) );
    const uint kind_index = instance.packed >> 24;
    return g_buffers[ g_cull.kinds ].Load<ne::shader::foliage_kind>( kind_index * sizeof( ne::shader::foliage_kind ) ).first_bucket;
}

// このスレッドが調べる 1 本(無ければ false)
bool job_instance( uint3 group, uint thread, out uint index, out uint view )
{
    index = 0u;
    view = 0u;
    const uint j = group.y * ne::shader::foliage_max_groups_x + group.x;
    if( j >= g_cull.job_count )
    {
        return false;
    }
    const ne::shader::foliage_job job = g_buffers[ g_cull.jobs ].Load<ne::shader::foliage_job>( j * sizeof( ne::shader::foliage_job ) );
    index = job.first + thread;
    view = job.view;
    return thread < job.count;
}

[numthreads( ne::shader::foliage_group_size, 1, 1 )]
void foliage_count_cs( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    uint index;
    uint view;
    if( !job_instance( group, thread, index, view ) )
    {
        return;
    }
    const foliage_selection s = select_foliage( index, view );
    if( s.count == 0 )
    {
        return;
    }
    const uint first = first_bucket_of( index );
    for( uint i = 0; i < s.count; ++i )
    {
        g_buckets.InterlockedAdd( bucket_address( view, first + s.lod[ i ] ), 1u );
    }
}

[numthreads( ne::shader::foliage_max_views, 1, 1 )]
void foliage_prefix_cs( uint3 thread : SV_DispatchThreadID )
{
    const uint view = thread.x;
    if( view >= g_cull.view_count )
    {
        return;
    }
    uint base = view * g_cull.visible_stride;
    for( uint b = 0; b < g_cull.bucket_count; ++b )
    {
        const uint address = bucket_address( view, b );
        const uint count = g_buckets.Load( address );
        g_buckets.Store( address + 4, base );
        g_buckets.Store( address + 8, base );
        base += count;
    }
    for( uint d = 0; d < g_cull.draw_count; ++d )
    {
        const ne::shader::foliage_draw draw = g_buffers[ g_cull.draws ].Load<ne::shader::foliage_draw>( d * sizeof( ne::shader::foliage_draw ) );
        ne::shader::foliage_arguments arguments;
        arguments.draw_id = d;
        arguments.index_count = draw.index_count;
        arguments.instance_count = g_buckets.Load( bucket_address( view, draw.bucket ) );
        arguments.first_index = draw.first_index;
        arguments.base_vertex = 0;
        arguments.first_instance = 0;
        g_arguments.Store( ( view * g_cull.draw_count + d ) * sizeof( ne::shader::foliage_arguments ), arguments );
    }
}

[numthreads( ne::shader::foliage_group_size, 1, 1 )]
void foliage_write_cs( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    uint index;
    uint view;
    if( !job_instance( group, thread, index, view ) )
    {
        return;
    }
    const foliage_selection s = select_foliage( index, view );
    if( s.count == 0 )
    {
        return;
    }
    const uint first = first_bucket_of( index );
    for( uint i = 0; i < s.count; ++i )
    {
        uint slot;
        g_buckets.InterlockedAdd( bucket_address( view, first + s.lod[ i ] ) + 8, 1u, slot );
        g_visible.Store( slot * 4, index | s.entry[ i ] );
    }
}
