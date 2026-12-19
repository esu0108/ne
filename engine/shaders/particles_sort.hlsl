// アルファのパーティクルの並べ替え(ne.particles。ビューごと)。並べ替えの順とステージは interop/particles.h の「並べ替え」。
// - particles_sort_init_cs        : 列の番号ごと。空き(キー 0)で埋め、スレッド 0 が描画コマンド(生きている数 0)を書く
// - particles_sort_keys_cs        : アルファの区間の番号ごと。表の行を二分探索で見つけ、生きていればカメラからの距離をキーに書く。
//                                   区間の先頭のスレッドが生きている数をコマンドのインスタンスの数に足す
// - particles_sort_local_cs       : particle_sort_block 個ずつ、k = 2 から particle_sort_block までを groupshared で並べる
// - particles_sort_merge_cs       : 1 つのステージ(k、j ≥ particle_sort_block)。組ごと
// - particles_sort_local_merge_cs : k の残りのステージ(j = particle_sort_block / 2 から 1)を groupshared で
#include "ne/view.hlsli"

#include "particles_common.hlsli"

ConstantBuffer<ne::shader::particle_sort_constants> g_sort : register( b0, space0 );

RWByteAddressBuffer g_entries : register( u0, space0 );
RWByteAddressBuffer g_command : register( u1, space0 );

groupshared uint2 g_block[ ne::shader::particle_sort_block ];

ne::shader::particle_emitter load_emitter( uint row )
{
    return load_particle_emitter( g_sort.emitters, row );
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_sort_init_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_sort.length )
    {
        return;
    }
    g_entries.Store2( id.x * sizeof( ne::shader::particle_sort_entry ), uint2( 0u, 0u ) );
    if( id.x == 0u )
    {
        g_command.Store( 0u, ne::shader::particle_sorted_emitter );
        g_command.Store( 4u, 4u );
        g_command.Store( 8u, 0u );
        g_command.Store( 12u, 0u );
        g_command.Store( 16u, 0u );
    }
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_sort_keys_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_sort.used )
    {
        return;
    }
    // sort_offset が id.x 以下の最後の行(アルファの行は sort_offset の順)
    uint low = g_sort.first_row;
    uint high = g_sort.row_count - 1u;
    [loop] while( low < high )
    {
        const uint middle = ( low + high + 1u ) / 2u;
        if( load_emitter( middle ).sort_offset <= id.x )
        {
            low = middle;
        }
        else
        {
            high = middle - 1u;
        }
    }
    const ne::shader::particle_emitter e = load_emitter( low );
    const uint slot = id.x - e.sort_offset;
    if( slot >= e.capacity )
    {
        return;
    }
    const uint alive = g_buffers[ g_sort.counters ].Load( particle_counter_address( e, particle_counter_alive ) );
    if( slot == 0u && alive > 0u )
    {
        g_command.InterlockedAdd( 8u, alive );
    }
    if( slot >= alive )
    {
        return;
    }
    const uint index = e.first + g_buffers[ g_sort.alive ].Load( ( e.first + slot ) * 4u );
    const ne::shader::particle p = g_buffers[ g_sort.particles ].Load<ne::shader::particle>( index * sizeof( ne::shader::particle ) );
    const uint key = max( asuint( length( particle_world_position( e, p.position ) - ne_view.camera_position ) ), 1u );   // 0 は空き
    g_entries.Store2( id.x * sizeof( ne::shader::particle_sort_entry ), uint2( key, ne::shader::particles::sort_payload( low, index ) ) );
}

// groupshared の塊の中で、k のステージ j = start から 1 まで(base は塊の先頭の列の番号)
void sort_block( uint t, uint base, uint k, uint start )
{
    [loop] for( uint j = start; j > 0u; j /= 2u )
    {
        const uint first = ne::shader::particles::bitonic_first( t, j );
        const uint2 a = g_block[ first ];
        const uint2 b = g_block[ first + j ];
        if( ne::shader::particles::bitonic_swap( a.x, b.x, base + first, k ) )
        {
            g_block[ first ] = b;
            g_block[ first + j ] = a;
        }
        GroupMemoryBarrierWithGroupSync();
    }
}

void load_block( uint t, uint base )
{
    g_block[ t ] = g_entries.Load2( ( base + t ) * sizeof( ne::shader::particle_sort_entry ) );
    g_block[ t + ne::shader::particle_sort_group_size ] =
        g_entries.Load2( ( base + t + ne::shader::particle_sort_group_size ) * sizeof( ne::shader::particle_sort_entry ) );
    GroupMemoryBarrierWithGroupSync();
}

void store_block( uint t, uint base )
{
    g_entries.Store2( ( base + t ) * sizeof( ne::shader::particle_sort_entry ), g_block[ t ] );
    g_entries.Store2( ( base + t + ne::shader::particle_sort_group_size ) * sizeof( ne::shader::particle_sort_entry ),
                      g_block[ t + ne::shader::particle_sort_group_size ] );
}

[numthreads( ne::shader::particle_sort_group_size, 1, 1 )]
void particles_sort_local_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const uint base = group.x * ne::shader::particle_sort_block;
    load_block( thread.x, base );
    [loop] for( uint k = 2u; k <= ne::shader::particle_sort_block; k *= 2u )
    {
        sort_block( thread.x, base, k, k / 2u );
    }
    store_block( thread.x, base );
}

[numthreads( ne::shader::particle_sort_group_size, 1, 1 )]
void particles_sort_merge_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_sort.length / 2u )
    {
        return;
    }
    const uint first = ne::shader::particles::bitonic_first( id.x, g_sort.j );
    const uint second = first + g_sort.j;
    const uint2 a = g_entries.Load2( first * sizeof( ne::shader::particle_sort_entry ) );
    const uint2 b = g_entries.Load2( second * sizeof( ne::shader::particle_sort_entry ) );
    if( ne::shader::particles::bitonic_swap( a.x, b.x, first, g_sort.k ) )
    {
        g_entries.Store2( first * sizeof( ne::shader::particle_sort_entry ), b );
        g_entries.Store2( second * sizeof( ne::shader::particle_sort_entry ), a );
    }
}

[numthreads( ne::shader::particle_sort_group_size, 1, 1 )]
void particles_sort_local_merge_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const uint base = group.x * ne::shader::particle_sort_block;
    load_block( thread.x, base );
    sort_block( thread.x, base, g_sort.k, ne::shader::particle_sort_block / 2u );
    store_block( thread.x, base );
}
