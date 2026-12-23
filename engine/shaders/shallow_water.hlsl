// 浅水方程式の水の 1 ステップ(terrain::gpu_shallow_water)。パスと格子の決まりは interop/shallow_water.h。
// どのパスも 1 グループ = タイル 1 つ(スレッドはタイルのサンプル)。グループの番号から constants.list の何番目かを求める
// - shallow_water_reset_cs : list の枠を水の無い状態に
// - shallow_water_copy_cs  : east・south を east_old・south_old へ
// - shallow_water_faces_cs : 面の流量
// - shallow_water_limit_cs : 出ていく流量に掛ける割合
// - shallow_water_apply_cs : 割合を掛ける
// - shallow_water_depth_cs : 水深とタイルの状態
// - shallow_water_falls_cs   : 滝の面を並べる(list は持っているタイルの番号)
// - shallow_water_wet_cs   : 描く側のための、サンプルの水面と水際までの距離(list は水が変わったタイルとその隣の番号)
// - shallow_water_shore_cs : 描く側のための、水際までの距離と近くの水面(wet の後。list は同じ)
#include "ne/bindless.hlsli"

#include "interop/shallow_water.h"

ConstantBuffer<ne::shader::shallow_water_constants> g_water : register( b1, space0 );

RWByteAddressBuffer g_depth : register( u0, space0 );
RWByteAddressBuffer g_east : register( u1, space0 );
RWByteAddressBuffer g_south : register( u2, space0 );
RWByteAddressBuffer g_east_old : register( u3, space0 );
RWByteAddressBuffer g_south_old : register( u4, space0 );
RWByteAddressBuffer g_limit : register( u5, space0 );
RWByteAddressBuffer g_west : register( u6, space0 );
RWByteAddressBuffer g_north : register( u7, space0 );
RWByteAddressBuffer g_status : register( u8, space0 );
RWByteAddressBuffer g_wet : register( u9, space0 );
RWByteAddressBuffer g_shore : register( u10, space0 );
RWByteAddressBuffer g_falls : register( u11, space0 );   // falls だけ
RWByteAddressBuffer g_fall_count : register( u12, space0 );

static const uint tile = ne::shader::shallow_water_tile;
static const uint no_slot = ne::shader::shallow_water_no_slot;

// ---- タイルとサンプル ----

// グループが受け持つ list の番号(数を超えれば count 以上)
uint list_index( uint3 group )
{
    return group.y * ne::shader::shallow_water_max_groups_x + group.x;
}

// タイルの表の値(枠の番号 | 眠っているフラグ。持っていなければ no_slot)
uint entry_at( uint x, uint z )
{
    return g_buffers[ g_water.tiles ].Load( ( ( z / tile ) * g_water.tiles_x + x / tile ) * 4u );
}

uint slot_of( uint entry )
{
    return entry & ~ne::shader::shallow_water_asleep;
}

bool asleep( uint entry )
{
    return entry != no_slot && ( entry & ne::shader::shallow_water_asleep ) != 0u;
}

uint local_of( uint x, uint z )
{
    return ( z % tile ) * tile + ( x % tile );
}

// 枠 slot のサンプル local の、枠ごとの float の並びのアドレス
uint cell_address( uint slot, uint local )
{
    return ( slot * ne::shader::shallow_water_tile_cells + local ) * 4u;
}

uint edge_address( uint slot, uint i )
{
    return ( slot * tile + i ) * 4u;
}

float ground( uint x, uint z )
{
    return asfloat( g_buffers[ g_water.heights ].Load( ( z * g_water.samples_x + x ) * 8u ) );
}

// 縁のサンプルの外の水(無ければ level が shallow_water_no_edge_level。角は両方の縁の水面の低いほう)
ne::shader::shallow_water_edge edge_at( uint x, uint z )
{
    ne::shader::shallow_water_edge edge;
    edge.level = ne::shader::shallow_water_no_edge_level;
    edge.standing = 0u;
    if( g_water.edges == ne::shader::invalid_index )
    {
        return edge;
    }
    const uint a = ne::shader::shallow_water::edge_index_z( x, z, g_water.samples_x, g_water.samples_z );
    const uint b = ne::shader::shallow_water::edge_index_x( x, z, g_water.samples_x, g_water.samples_z );
    if( a != ne::shader::invalid_index )
    {
        edge = g_buffers[ g_water.edges ].Load<ne::shader::shallow_water_edge>( a * sizeof( ne::shader::shallow_water_edge ) );
    }
    if( b != ne::shader::invalid_index )
    {
        const ne::shader::shallow_water_edge other = g_buffers[ g_water.edges ].Load<ne::shader::shallow_water_edge>( b * sizeof( ne::shader::shallow_water_edge ) );
        if( a == ne::shader::invalid_index || other.level < edge.level )
        {
            edge = other;
        }
    }
    return edge;
}

bool is_fixed( uint x, uint z )
{
    if( g_water.fixed == ne::shader::invalid_index )
    {
        return false;
    }
    const uint i = z * g_water.samples_x + x;
    return ( ( g_buffers[ g_water.fixed ].Load( ( i / 32u ) * 4u ) >> ( i % 32u ) ) & 1u ) != 0u;
}

float load_float( RWByteAddressBuffer buffer, uint address )
{
    return asfloat( buffer.Load( address ) );
}

void store_float( RWByteAddressBuffer buffer, uint address, float value )
{
    buffer.Store( address, asuint( value ) );
}

// サンプルの水深(海は水面を保つ高さまで。持っていないタイルは水が無い)
float depth_at( uint x, uint z )
{
    if( is_fixed( x, z ) )
    {
        return max( g_water.fixed_level - ground( x, z ), 0.0f );
    }
    const uint entry = entry_at( x, z );
    return entry == no_slot ? 0.0f : load_float( g_depth, cell_address( slot_of( entry ), local_of( x, z ) ) );
}

// 面 (x0, z0)→(x1, z1) の流量。両側が海なら流れない
ne::shader::shallow_water::face_result face( float q, float around, uint x0, uint z0, uint x1, uint z1 )
{
    ne::shader::shallow_water::face_result none;
    none.flux = 0.0f;
    none.depth = 0.0f;
    if( is_fixed( x0, z0 ) && is_fixed( x1, z1 ) )
    {
        return none;
    }
    const float b0 = ground( x0, z0 );
    const float b1 = ground( x1, z1 );
    return ne::shader::shallow_water::face_flux( q, around, b0, b1, b0 + depth_at( x0, z0 ), b1 + depth_at( x1, z1 ), g_water.dt, g_water.spacing,
                                                 g_water.gravity, g_water.manning * g_water.manning, g_water.theta, g_water.max_froude );
}

// ステップの始めの東・南の面の流量(持っていないタイルなら fallback。眠っているタイルは変わらないので今の値)
float old_east( uint x, uint z, float fallback )
{
    const uint entry = entry_at( x, z );
    if( entry == no_slot )
    {
        return fallback;
    }
    const uint address = cell_address( slot_of( entry ), local_of( x, z ) );
    return asleep( entry ) ? load_float( g_east, address ) : load_float( g_east_old, address );
}

float old_south( uint x, uint z, float fallback )
{
    const uint entry = entry_at( x, z );
    if( entry == no_slot )
    {
        return fallback;
    }
    const uint address = cell_address( slot_of( entry ), local_of( x, z ) );
    return asleep( entry ) ? load_float( g_south, address ) : load_float( g_south_old, address );
}

// セル (x, z)(枠 slot)の西と北の面の流量(西・北のタイルを持っていればその東・南の面、無ければこのタイルの縁の面。地図の縁は 0)
float west_flux( uint x, uint z, uint slot )
{
    if( x == 0u )
    {
        return 0.0f;
    }
    const uint entry = entry_at( x - 1u, z );
    if( entry != no_slot )
    {
        return load_float( g_east, cell_address( slot_of( entry ), local_of( x - 1u, z ) ) );
    }
    return x % tile == 0u ? load_float( g_west, edge_address( slot, z % tile ) ) : 0.0f;
}

float north_flux( uint x, uint z, uint slot )
{
    if( z == 0u )
    {
        return 0.0f;
    }
    const uint entry = entry_at( x, z - 1u );
    if( entry != no_slot )
    {
        return load_float( g_south, cell_address( slot_of( entry ), local_of( x, z - 1u ) ) );
    }
    return z % tile == 0u ? load_float( g_north, edge_address( slot, x % tile ) ) : 0.0f;
}

// 西・北のタイルを持っていない(海)縁のセルか
bool owns_west_edge( uint x, uint z )
{
    return x % tile == 0u && x > 0u && entry_at( x - 1u, z ) == no_slot;
}

bool owns_north_edge( uint x, uint z )
{
    return z % tile == 0u && z > 0u && entry_at( x, z - 1u ) == no_slot;
}

// 出ていく流量に掛ける割合(持っていない・眠っているタイルと海は 1)
float limit_at( uint x, uint z )
{
    const uint entry = entry_at( x, z );
    if( entry == no_slot || asleep( entry ) || is_fixed( x, z ) )
    {
        return 1.0f;
    }
    return load_float( g_limit, cell_address( slot_of( entry ), local_of( x, z ) ) );
}

// タイルの中のサンプルの湧く流量(m³/s)
float source_at( uint t, uint local )
{
    if( g_water.sources == ne::shader::invalid_index )
    {
        return 0.0f;
    }
    const uint2 range = g_buffers[ g_water.source_ranges ].Load2( t * 8u );
    float flow = 0.0f;
    for( uint i = 0u; i < range.y; ++i )
    {
        const uint2 source = g_buffers[ g_water.sources ].Load2( ( range.x + i ) * 8u );
        flow += source.x == local ? asfloat( source.y ) : 0.0f;
    }
    return flow * g_water.source_scale;
}

// グループのタイルとスレッドのサンプル
struct tile_sample
{
    uint t;        // タイルの番号
    uint slot;
    uint x;
    uint z;
    uint local;
    bool valid;    // タイルを受け持ち、サンプルが地図の中
    bool active;   // タイルを受け持つ(グループの全スレッドで同じ)
};

tile_sample sample_of( uint3 group, uint3 thread )
{
    tile_sample s;
    const uint i = list_index( group );
    s.active = i < g_water.count;
    s.t = s.active ? g_buffers[ g_water.list ].Load( i * 4u ) : 0u;
    s.slot = s.active ? slot_of( g_buffers[ g_water.tiles ].Load( s.t * 4u ) ) : 0u;
    s.x = ( s.t % g_water.tiles_x ) * tile + thread.x;
    s.z = ( s.t / g_water.tiles_x ) * tile + thread.y;
    s.local = thread.y * tile + thread.x;
    s.valid = s.active && s.x < g_water.samples_x && s.z < g_water.samples_z;
    return s;
}

// ---- 描く側のための値 ----

void store_shore( uint slot, uint local, float distance, float level )
{
    ne::shader::shallow_water_shore shore;
    shore.distance = distance;
    shore.level = level;
    g_shore.Store<ne::shader::shallow_water_shore>( ( slot * ne::shader::shallow_water_tile_cells + local ) * sizeof( ne::shader::shallow_water_shore ), shore );
}

// 海(水面を保つサンプル)の水面(地面のほうが高ければ水の外)
float fixed_wet_level( uint x, uint z )
{
    return g_water.fixed_level > ground( x, z ) ? g_water.fixed_level : ne::shader::shallow_water_no_level;
}

// サンプルの単位幅の流量(m²/s。両側の面の平均。x, z)
float2 cell_flow( uint x, uint z, uint slot )
{
    const uint address = cell_address( slot, local_of( x, z ) );
    return 0.5f * float2( load_float( g_east, address ) + west_flux( x, z, slot ), load_float( g_south, address ) + north_flux( x, z, slot ) );
}

// 枠 slot のサンプル (x, z) の水面(wet が書く値。水の外は shallow_water_no_level)
float wet_level_of( uint x, uint z, uint slot )
{
    if( is_fixed( x, z ) )
    {
        return fixed_wet_level( x, z );
    }
    const float d = load_float( g_depth, cell_address( slot, local_of( x, z ) ) );
    if( d >= g_water.wet_depth )
    {
        return ground( x, z ) + d;
    }
    if( d > 0.0f && g_water.thin_flow > 0.0f && length( cell_flow( x, z, slot ) ) >= g_water.thin_flow )
    {
        return ground( x, z ) + max( d, g_water.film_depth );
    }
    return ne::shader::shallow_water_no_level;
}

// サンプルの今の水面(wet が書く値と同じ。持っていないタイルは、海だけが水の中)
float wet_level_now( uint x, uint z )
{
    const uint entry = entry_at( x, z );
    if( entry == no_slot )
    {
        return is_fixed( x, z ) ? fixed_wet_level( x, z ) : ne::shader::shallow_water_no_level;
    }
    return wet_level_of( x, z, slot_of( entry ) );
}

// 水の中のサンプル (x, z)(水面 level)から水際までの距離(m): 乾いた隣(周り 8 サンプル)へ向かう線の上で、水面が地面(サンプルの間は線形)と
// 交わる所までの、一番短いもの。隣の地面が水面より低ければ(薄い水の先など)隣まで。乾いた隣が無ければサンプルの間隔
float wet_inset( uint x, uint z, float level )
{
    const float depth = max( level - ground( x, z ), 0.0f );
    float inset = ne::shader::shallow_water_no_shore;
    for( int dz = -1; dz <= 1; ++dz )
    {
        for( int dx = -1; dx <= 1; ++dx )
        {
            const int2 q = int2( x, z ) + int2( dx, dz );
            if( ( dx == 0 && dz == 0 ) || q.x < 0 || q.y < 0 || q.x >= int( g_water.samples_x ) || q.y >= int( g_water.samples_z ) ||
                wet_level_now( uint( q.x ), uint( q.y ) ) != ne::shader::shallow_water_no_level )
            {
                continue;
            }
            const float rise = ground( uint( q.x ), uint( q.y ) ) - level;
            const float step = length( float2( dx, dz ) ) * g_water.spacing;
            inset = min( inset, rise > 0.0f ? step * depth / ( depth + rise ) : step );
        }
    }
    return inset != ne::shader::shallow_water_no_shore ? inset : g_water.spacing;
}

uint wet_address( uint slot, uint local )
{
    return ( slot * ne::shader::shallow_water_tile_cells + local ) * sizeof( ne::shader::shallow_water_wet );
}

void store_wet( uint slot, uint local, float level, float inset )
{
    ne::shader::shallow_water_wet wet;
    wet.level = level;
    wet.inset = inset;
    g_wet.Store<ne::shader::shallow_water_wet>( wet_address( slot, local ), wet );
}

// wet が書いた値(持っていないタイルは、海だけが水の中。水際までの距離はサンプルの間隔)
ne::shader::shallow_water_wet wet_at( uint x, uint z )
{
    const uint entry = entry_at( x, z );
    if( entry == no_slot )
    {
        ne::shader::shallow_water_wet wet;
        wet.level = is_fixed( x, z ) ? fixed_wet_level( x, z ) : ne::shader::shallow_water_no_level;
        wet.inset = g_water.spacing;
        return wet;
    }
    return g_wet.Load<ne::shader::shallow_water_wet>( wet_address( slot_of( entry ), local_of( x, z ) ) );
}

// ---- パス ----

[numthreads( 32, 32, 1 )] void shallow_water_reset_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const uint i = list_index( group );
    if( i >= g_water.count )
    {
        return;
    }
    const uint slot = g_buffers[ g_water.list ].Load( i * 4u );
    const uint address = cell_address( slot, thread.y * tile + thread.x );
    g_depth.Store( address, 0u );
    g_east.Store( address, 0u );
    g_south.Store( address, 0u );
    g_east_old.Store( address, 0u );
    g_south_old.Store( address, 0u );
    store_float( g_limit, address, 1.0f );
    store_wet( slot, thread.y * tile + thread.x, ne::shader::shallow_water_no_level, 0.0f );
    store_shore( slot, thread.y * tile + thread.x, ne::shader::shallow_water_no_shore, ne::shader::shallow_water_no_level );
    if( thread.y == 0u )
    {
        g_west.Store( edge_address( slot, thread.x ), 0u );
        g_north.Store( edge_address( slot, thread.x ), 0u );
    }
    if( thread.x < 8u && thread.y == 0u )
    {
        g_status.Store( slot * 32u + thread.x * 4u, 0u );
    }
}

[numthreads( 32, 32, 1 )] void shallow_water_copy_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.active )
    {
        return;
    }
    const uint address = cell_address( s.slot, s.local );
    g_east_old.Store( address, g_east.Load( address ) );
    g_south_old.Store( address, g_south.Load( address ) );
}

groupshared uint gs_face_depth;

[numthreads( 32, 32, 1 )] void shallow_water_faces_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.active )
    {
        return;   // グループ全体が同じ
    }
    if( index == 0u )
    {
        gs_face_depth = 0u;
    }
    GroupMemoryBarrierWithGroupSync();

    float face_depth = 0.0f;
    if( s.valid )
    {
        const uint x = s.x;
        const uint z = s.z;
        const uint address = cell_address( s.slot, s.local );
        float east = 0.0f;
        if( x + 1u < g_water.samples_x )
        {
            const float q = load_float( g_east_old, address );
            const float around = 0.5f * ( ( x > 0u ? old_east( x - 1u, z, q ) : q ) + ( x + 2u < g_water.samples_x ? old_east( x + 1u, z, q ) : q ) );
            const ne::shader::shallow_water::face_result r = face( q, around, x, z, x + 1u, z );
            east = r.flux;
            face_depth = max( face_depth, r.depth );
        }
        store_float( g_east, address, east );
        float south = 0.0f;
        if( z + 1u < g_water.samples_z )
        {
            const float q = load_float( g_south_old, address );
            const float around = 0.5f * ( ( z > 0u ? old_south( x, z - 1u, q ) : q ) + ( z + 2u < g_water.samples_z ? old_south( x, z + 1u, q ) : q ) );
            const ne::shader::shallow_water::face_result r = face( q, around, x, z, x, z + 1u );
            south = r.flux;
            face_depth = max( face_depth, r.depth );
        }
        store_float( g_south, address, south );
        // 海との縁の面は前後と混ぜない
        if( owns_west_edge( x, z ) )
        {
            const uint edge = edge_address( s.slot, z % tile );
            const float q = load_float( g_west, edge );
            const ne::shader::shallow_water::face_result r = face( q, q, x - 1u, z, x, z );
            store_float( g_west, edge, r.flux );
            face_depth = max( face_depth, r.depth );
        }
        if( owns_north_edge( x, z ) )
        {
            const uint edge = edge_address( s.slot, x % tile );
            const float q = load_float( g_north, edge );
            const ne::shader::shallow_water::face_result r = face( q, q, x, z - 1u, x, z );
            store_float( g_north, edge, r.flux );
            face_depth = max( face_depth, r.depth );
        }
    }
    InterlockedMax( gs_face_depth, asuint( face_depth ) );   // 0 以上の float はビット列の順が値の順
    GroupMemoryBarrierWithGroupSync();
    if( index == 0u )
    {
        g_status.Store( s.slot * 32u + 8u, gs_face_depth );
    }
}

[numthreads( 32, 32, 1 )] void shallow_water_limit_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.valid )
    {
        return;
    }
    const uint address = cell_address( s.slot, s.local );
    if( is_fixed( s.x, s.z ) )
    {
        store_float( g_limit, address, 1.0f );   // 海はいくらでも出せる
        return;
    }
    const float l = g_water.spacing;
    const float outgoing = ( max( load_float( g_east, address ), 0.0f ) + max( load_float( g_south, address ), 0.0f ) + max( -west_flux( s.x, s.z, s.slot ), 0.0f ) +
                        max( -north_flux( s.x, s.z, s.slot ), 0.0f ) ) *
                      l * g_water.dt;
    const float have = load_float( g_depth, address ) * l * l + source_at( s.t, s.local ) * g_water.dt;
    store_float( g_limit, address, outgoing > have && outgoing > 0.0f ? have / outgoing : 1.0f );
}

[numthreads( 32, 32, 1 )] void shallow_water_apply_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.valid )
    {
        return;
    }
    const uint address = cell_address( s.slot, s.local );
    const float limit = load_float( g_limit, address );
    const float east = load_float( g_east, address );
    if( east != 0.0f )
    {
        store_float( g_east, address, east * ( east > 0.0f ? limit : limit_at( s.x + 1u, s.z ) ) );
    }
    const float south = load_float( g_south, address );
    if( south != 0.0f )
    {
        store_float( g_south, address, south * ( south > 0.0f ? limit : limit_at( s.x, s.z + 1u ) ) );
    }
    if( owns_west_edge( s.x, s.z ) )
    {
        const uint edge = edge_address( s.slot, s.z % tile );
        const float q = load_float( g_west, edge );
        store_float( g_west, edge, q * ( q > 0.0f ? limit_at( s.x - 1u, s.z ) : limit ) );
    }
    if( owns_north_edge( s.x, s.z ) )
    {
        const uint edge = edge_address( s.slot, s.x % tile );
        const float q = load_float( g_north, edge );
        store_float( g_north, edge, q * ( q > 0.0f ? limit_at( s.x, s.z - 1u ) : limit ) );
    }
}

groupshared uint gs_wet;
groupshared uint gs_change;
groupshared uint gs_max_depth;
groupshared float gs_drain[ ne::shader::shallow_water_tile_cells ];

[numthreads( 32, 32, 1 )] void shallow_water_depth_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.active )
    {
        return;   // グループ全体が同じ
    }
    if( index == 0u )
    {
        gs_wet = 0u;
        gs_change = 0u;
        gs_max_depth = 0u;
    }
    GroupMemoryBarrierWithGroupSync();

    float drained = 0.0f;
    if( s.valid )
    {
        const uint x = s.x;
        const uint z = s.z;
        const uint address = cell_address( s.slot, s.local );
        if( is_fixed( x, z ) )
        {
            g_depth.Store( address, 0u );
        }
        else
        {
            const float l = g_water.spacing;
            const float dt = g_water.dt;
            const float before = load_float( g_depth, address );
            const float inflow = west_flux( x, z, s.slot ) - load_float( g_east, address ) + north_flux( x, z, s.slot ) - load_float( g_south, address );
            float d = max( before + dt * ( inflow / l + source_at( s.t, s.local ) / ( l * l ) ), 0.0f );
            if( g_water.open_edges != 0u && ( x == 0u || z == 0u || x + 1u == g_water.samples_x || z + 1u == g_water.samples_z ) )
            {
                // 縁の外との出入り(外の水があればその水面との差、無ければ内側の隣からの地面の傾きで流れ出る)
                const uint ix = x == 0u ? 1u : ( x + 1u == g_water.samples_x ? x - 1u : x );
                const uint iz = z == 0u ? 1u : ( z + 1u == g_water.samples_z ? z - 1u : z );
                const float b0 = ground( x, z );
                const ne::shader::shallow_water_edge edge = edge_at( x, z );
                const float drop = ne::shader::shallow_water::edge_outflow( d, b0, edge.level, edge.standing != 0u, g_water.edge_distance, ( ground( ix, iz ) - b0 ) / l,
                                                                            g_water.manning, dt, l );
                drained = drop * l * l;
                d -= drop;
            }
            if( max( d, before ) >= g_water.wet_depth )   // 斜面の薄い膜の揺れは数えない
            {
                InterlockedMax( gs_change, asuint( abs( d - before ) ) );
            }
            if( d > 0.0f )
            {
                InterlockedOr( gs_wet, 1u );
                InterlockedMax( gs_max_depth, asuint( d ) );
            }
            store_float( g_depth, address, d );
        }
    }
    gs_drain[ index ] = drained;
    GroupMemoryBarrierWithGroupSync();
    for( uint stride = ne::shader::shallow_water_tile_cells / 2u; stride > 0u; stride /= 2u )
    {
        if( index < stride )
        {
            gs_drain[ index ] += gs_drain[ index + stride ];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if( index == 0u )
    {
        const uint base = s.slot * 32u;
        g_status.Store( base + 0u, gs_wet );
        store_float( g_status, base + 4u, asfloat( gs_change ) / g_water.dt );
        g_status.Store( base + 12u, gs_max_depth );
        store_float( g_status, base + 16u, gs_drain[ 0 ] / g_water.dt );
    }
}

// ---- 滝の面 ----

// サンプルの水面(地面 + 水深。海は水面を保つ高さと地面の高いほう)
float falls_level( uint x, uint z )
{
    const float ground_height = ground( x, z );
    if( is_fixed( x, z ) )
    {
        return max( g_water.fixed_level, ground_height );
    }
    const uint entry = entry_at( x, z );
    return ground_height + ( entry == no_slot ? 0.0f : load_float( g_depth, cell_address( slot_of( entry ), local_of( x, z ) ) ) );
}

void append_fall( uint x, uint z, uint direction, float top, float drop, float flow )
{
    uint index;
    g_fall_count.InterlockedAdd( 0u, 1u, index );
    if( index < g_water.fall_capacity )
    {
        ne::shader::shallow_water_fall fall;
        fall.sample = x | ( z << 16u );
        fall.direction = direction;
        fall.top = top;
        fall.drop = drop;
        fall.flow = flow;
        fall.padding0 = 0u;
        fall.padding1 = 0u;
        fall.padding2 = 0u;
        g_falls.Store<ne::shader::shallow_water_fall>( index * sizeof( ne::shader::shallow_water_fall ), fall );
    }
}

// 面 a→b(流量 q は a から b が正)。高い側から流れ出て、水面の差が大きければ滝の面
void check_face( uint ax, uint az, uint bx, uint bz, float q, uint forward, uint backward )
{
    if( abs( q ) <= g_water.fall_min_flow )
    {
        return;
    }
    const float ea = falls_level( ax, az );
    const float eb = falls_level( bx, bz );
    if( q > 0.0f && ea - eb > g_water.fall_min_drop )
    {
        append_fall( ax, az, forward, ea, ea - eb, q );
    }
    else if( q < 0.0f && eb - ea > g_water.fall_min_drop )
    {
        append_fall( bx, bz, backward, eb, eb - ea, -q );
    }
}

[numthreads( 32, 32, 1 )] void shallow_water_falls_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.valid )
    {
        return;
    }
    const uint address = cell_address( s.slot, s.local );
    if( s.x + 1u < g_water.samples_x )
    {
        check_face( s.x, s.z, s.x + 1u, s.z, load_float( g_east, address ), ne::shader::shallow_water_fall_east, ne::shader::shallow_water_fall_west );
    }
    if( s.z + 1u < g_water.samples_z )
    {
        check_face( s.x, s.z, s.x, s.z + 1u, load_float( g_south, address ), ne::shader::shallow_water_fall_south, ne::shader::shallow_water_fall_north );
    }
}

[numthreads( 32, 32, 1 )] void shallow_water_wet_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.active )
    {
        return;
    }
    const float level = s.valid ? wet_level_of( s.x, s.z, s.slot ) : ne::shader::shallow_water_no_level;
    store_wet( s.slot, s.local, level, level != ne::shader::shallow_water_no_level ? wet_inset( s.x, s.z, level ) : 0.0f );
}

// 水際の値を前に作ったときと比べ、地面の見た目がどれだけ変わるか(1 で見た目に出る。shallow_water_tile_status::shore_moved)。
// 水際から shore_radius サンプルより遠い距離の違いは見た目に出ない
float shore_change( ne::shader::shallow_water_shore before, ne::shader::shallow_water_shore after )
{
    const bool had = before.level != ne::shader::shallow_water_no_level;
    const bool has = after.level != ne::shader::shallow_water_no_level;
    if( had != has )
    {
        return ne::shader::shallow_water_shore_replaced;
    }
    if( !has )
    {
        return 0.0f;
    }
    const float reach = float( g_water.shore_radius ) * g_water.spacing;
    const float level = abs( after.level - before.level ) / ne::shader::shallow_water_moved_level;
    const float distance = abs( min( after.distance, reach ) - min( before.distance, reach ) ) / ne::shader::shallow_water_moved_distance;
    return min( max( level, distance ), ne::shader::shallow_water_shore_replaced );
}

ne::shader::shallow_water_shore shore_of( tile_sample s )
{
    ne::shader::shallow_water_shore shore;
    shore.distance = ne::shader::shallow_water_no_shore;
    shore.level = ne::shader::shallow_water_no_level;
    if( !s.valid )
    {
        return shore;
    }
    const ne::shader::shallow_water_wet own = g_wet.Load<ne::shader::shallow_water_wet>( wet_address( s.slot, s.local ) );
    if( own.level != ne::shader::shallow_water_no_level )
    {
        shore.distance = -own.inset;
        shore.level = own.level;
        return shore;
    }
    // 周りの四角の中の水の中のサンプルから:
    // - 水際までの距離: 「まっすぐな距離 − そのサンプルから水際まで」の一番小さい値
    // - 水面: 一番近いサンプルのもの(同じ近さなら高いほう)。隣(周り 8 サンプル)はどれも同じ近さとみなす: 水際の外 1 サンプルの水面は、
    //   周り 8 サンプルの一番高い水面から作る(急な沢では上流の隣の水面。細い流れの水面が岸で途切れにくい)
    const int radius = int( g_water.shore_radius );
    const int2 lo = max( int2( s.x, s.z ) - radius, int2( 0, 0 ) );
    const int2 hi = min( int2( s.x, s.z ) + radius, int2( g_water.samples_x, g_water.samples_z ) - 1 );
    int best = 0x7FFFFFFF;
    for( int z = lo.y; z <= hi.y; ++z )
    {
        for( int x = lo.x; x <= hi.x; ++x )
        {
            const ne::shader::shallow_water_wet found = wet_at( uint( x ), uint( z ) );
            if( found.level == ne::shader::shallow_water_no_level )
            {
                continue;
            }
            const int2 d = int2( x, z ) - int2( s.x, s.z );
            const int squared = d.x * d.x + d.y * d.y;
            const int d2 = max( squared, 2 );   // 隣は斜めと同じ近さ
            if( d2 < best || ( d2 == best && found.level > shore.level ) )
            {
                best = d2;
                shore.level = found.level;
            }
            shore.distance = min( shore.distance, sqrt( float( squared ) ) * g_water.spacing - found.inset );
        }
    }
    // 水の外のサンプルは正の値(0 以下は水の中を表す)
    shore.distance = shore.level != ne::shader::shallow_water_no_level ? max( shore.distance, 1.0e-3f * g_water.spacing ) : ne::shader::shallow_water_no_shore;
    return shore;
}

groupshared uint gs_shore_moved;

[numthreads( 32, 32, 1 )] void shallow_water_shore_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex )
{
    const tile_sample s = sample_of( group, thread );
    if( !s.active )
    {
        return;   // グループ全体が同じ
    }
    if( index == 0u )
    {
        gs_shore_moved = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint address = ( s.slot * ne::shader::shallow_water_tile_cells + s.local ) * sizeof( ne::shader::shallow_water_shore );
    const ne::shader::shallow_water_shore shore = shore_of( s );
    InterlockedMax( gs_shore_moved, asuint( shore_change( g_shore.Load<ne::shader::shallow_water_shore>( address ), shore ) ) );
    store_shore( s.slot, s.local, shore.distance, shore.level );
    GroupMemoryBarrierWithGroupSync();
    if( index == 0u )
    {
        g_status.Store( s.slot * 32u + 20u, gs_shore_moved );
    }
}
