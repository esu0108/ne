// 地形の見た目をためたページ(RVT)の表と枠を管理するコンピュート(ne.terrain。説明は interop/terrain_virtual_texture.h)。
// 毎フレーム、GBuffer(ne.terrain_equal)が要るページを要求した後に:
//   terrain_vt_begin_cs      数を 0 にする
//   terrain_vt_parents_cs    要求の語ごと: 要求のあるページを含む粗いレベルのページも全部要求する(粗いページをいつも置いておき、
//                            読むページが無い間の代わりにする)
//   terrain_vt_mark_cs       表の 1 つごと: 要求があり、置いてあれば枠の使ったフレームを更新、無ければレベルごとの要る並びに足す
//                            (pin_level から上のレベルは、地形の範囲のページをいつも要るとする)
//   terrain_vt_invalidate_cs 枠ごと(書き換えた所があるフレームだけ): ページが書き換えたタイルにかかれば、作り直しのフラグを付ける
//   terrain_vt_victims_cs    枠ごと: 空きか、keep フレームのあいだ使われなかった枠を使える並びに、作り直しのフラグのある枠を作り直す並びに足す。
//                            ページの要求を消す
//   terrain_vt_assign_cs     仕事ごと(budget まで): 要るページ(粗いレベルから)に使える枠を当て、残りで作り直す枠(すぐのフラグ、
//                            水際のフラグは refresh まで順に)を、同じ枠のまま作り直す。表と枠を書き、仕事を並べる
// その後、terrain_vt_bake_cs(terrain.hlsl)が仕事のページを作る。terrain_vt_clear_cs は表・枠・要求を全部 0 にする(作り直したとき)

#include "ne/bindless.hlsli"

#include "interop/terrain_virtual_texture.h"

ConstantBuffer<ne::shader::terrain_vt::update> g_update : register( b1, space0 );

RWByteAddressBuffer g_table : register( u0, space0 );
RWByteAddressBuffer g_slots : register( u1, space0 );     // terrain_vt::slot_state
RWByteAddressBuffer g_requests : register( u2, space0 );
RWByteAddressBuffer g_needs : register( u3, space0 );     // [ レベル ] の数(16 個)、64 バイトから [ レベル × table_entries + k ] の表の場所
RWByteAddressBuffer g_lists : register( u4, space0 );     // 数(使える枠、すぐ作り直す枠、水際の枠)、16 バイトから slot_count 個ずつの並び
RWByteAddressBuffer g_jobs : register( u5, space0 );      // 数、16 バイトから terrain_vt::job

static const uint needs_lists = 64u;
static const uint list_start = 16u;
static const uint slot_bytes = 32u;
static const uint list_victims = 0u;
static const uint list_now = 1u;
static const uint list_slow = 2u;

uint list_address( uint list, uint k )
{
    return list_start + ( list * g_update.slot_count + k ) * 4u;
}

void append( uint list, uint slot )
{
    uint k;
    g_lists.InterlockedAdd( list * 4u, 1u, k );
    g_lists.Store( list_address( list, k ), slot );
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_clear_cs( uint3 id : SV_DispatchThreadID )
{
    const uint i = id.x;
    if( i < g_update.levels * ne::shader::terrain_vt::table_entries )
    {
        g_table.Store( i * 4u, 0u );
    }
    if( i < g_update.slot_count )
    {
        g_slots.Store4( i * slot_bytes, uint4( 0u, 0u, 0u, 0u ) );
        g_slots.Store4( i * slot_bytes + 16u, uint4( 0u, 0u, 0u, 0u ) );
    }
    if( i < ne::shader::terrain_vt::request_words )
    {
        g_requests.Store( i * 4u, 0u );
    }
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_begin_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x < 16u )
    {
        g_needs.Store( id.x * 4u, 0u );
    }
    if( id.x < 4u )
    {
        g_lists.Store( id.x * 4u, 0u );
    }
    if( id.x == 0u )
    {
        g_jobs.Store( 0u, 0u );
    }
}

// ページの範囲(ワールドの x, z の最小 xy・最大 zw)
float4 page_bounds( uint2 page, uint level )
{
    const float size = ne::shader::terrain_vt::page_size( g_update.texel, level );
    const float2 low = ( float2( page ) - float( ne::shader::terrain_vt::page_bias ) ) * size;
    return float4( low, low + size );
}

// ページの要求(terrain_vt::mark_parents() に渡す)
struct request_marks
{
    bool mark( uint index )
    {
        const uint mask = 1u << ( index & 31u );
        uint before;
        g_requests.InterlockedOr( ( index / 32u ) * 4u, mask, before );
        return ( before & mask ) != 0u;
    }
};

// ピクセルが要求したページから親をたどる。ピクセルが粗いレベルも要求すると、画面のほとんどのピクセルが同じ数語へ
// 1 つずつ順番に書くことになり、大きい GPU ほど待った(4K の湖で 400 万回が 59 語)
[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_parents_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= ne::shader::terrain_vt::request_words )
    {
        return;
    }
    const request_marks marks;
    uint bits = g_requests.Load( id.x * 4u );
    while( bits != 0u )
    {
        const uint bit = firstbitlow( bits );
        bits &= bits - 1u;
        ne::shader::terrain_vt::mark_parents( marks, id.x * 32u + bit, g_update.levels, g_update.windows );
    }
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_mark_cs( uint3 id : SV_DispatchThreadID )
{
    const uint index = id.x;
    if( index >= g_update.levels * ne::shader::terrain_vt::table_entries )
    {
        return;
    }
    const uint level = index / ne::shader::terrain_vt::table_entries;
    const uint2 page = ne::shader::terrain_vt::page_at( index % ne::shader::terrain_vt::table_entries, ne::shader::terrain_vt::window_at( g_update.windows, level ) );
    bool wanted = ( ( g_requests.Load( ( index / 32u ) * 4u ) >> ( index & 31u ) ) & 1u ) != 0u;
    if( level >= g_update.pin_level )
    {
        // いつも置く(要求は見ない。地形の外のページは作らない)
        const float4 b = page_bounds( page, level );
        wanted = all( b.xy < g_update.terrain_max ) && all( b.zw > g_update.terrain_min );
    }
    if( !wanted )
    {
        return;
    }
    const uint slot = ne::shader::terrain_vt::entry_slot( g_table.Load( index * 4u ), page );
    if( slot != ne::shader::terrain_vt::max_slots )
    {
        g_slots.Store( slot * slot_bytes + 8u, g_update.frame );   // 使った
        return;
    }
    uint k;
    g_needs.InterlockedAdd( level * 4u, 1u, k );
    g_needs.Store( needs_lists + ( level * ne::shader::terrain_vt::table_entries + k ) * 4u, index );
}

// 書き換えた所の表の、タイル (x, z) の値
uint dirty_at( uint x, uint z )
{
    const uint pitch = ( g_update.dirty_tiles_x + 3u ) & ~3u;
    const uint offset = z * pitch + x;
    return ( g_buffers[ g_update.dirty ].Load( offset & ~3u ) >> ( ( offset & 3u ) * 8u ) ) & 0xFFu;
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_invalidate_cs( uint3 id : SV_DispatchThreadID )
{
    const uint i = id.x;
    if( i >= g_update.slot_count || g_update.dirty == ne::shader::invalid_index )
    {
        return;
    }
    const uint4 s = g_slots.Load4( i * slot_bytes );   // entry, index, used, flags
    if( s.x == 0u )
    {
        return;
    }
    const uint4 where = g_slots.Load4( i * slot_bytes + 16u );   // page, level
    const float4 b = page_bounds( where.xy, where.z );
    // ページにかかるタイルの範囲を、書き換えたタイルを囲む範囲に切り詰める(粗いページは広いので、全部を見ない)
    const float2 low = floor( ( b.xy - g_update.dirty_origin ) / g_update.dirty_tile );
    const float2 high = floor( ( b.zw - g_update.dirty_origin ) / g_update.dirty_tile ) + 1.0f;
    const uint4 bounds = g_update.dirty_bounds;
    const uint x0 = uint( clamp( low.x, float( bounds.x ), float( bounds.z ) ) );
    const uint z0 = uint( clamp( low.y, float( bounds.y ), float( bounds.w ) ) );
    const uint x1 = uint( clamp( high.x, float( bounds.x ), float( bounds.z ) ) );
    const uint z1 = uint( clamp( high.y, float( bounds.y ), float( bounds.w ) ) );
    if( x0 >= x1 || z0 >= z1 )
    {
        return;
    }
    uint flags = 0u;
    if( ( x1 - x0 ) * ( z1 - z0 ) > 1024u )
    {
        flags = ne::shader::terrain_vt::stale_now | ne::shader::terrain_vt::stale_slow;   // 広すぎる: どちらのフラグもあるとみなす(見落とさない)
    }
    else
    {
        for( uint z = z0; z < z1; ++z )
        {
            for( uint x = x0; x < x1; ++x )
            {
                flags |= dirty_at( x, z );
            }
        }
    }
    if( flags != 0u )
    {
        g_slots.Store( i * slot_bytes + 12u, s.w | flags );
    }
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_victims_cs( uint3 id : SV_DispatchThreadID )
{
    const uint i = id.x;
    if( i < ne::shader::terrain_vt::request_words )
    {
        g_requests.Store( i * 4u, 0u );   // 次のフレームの要求のために消す(mark が読んだ後)
    }
    if( i >= g_update.slot_count )
    {
        return;
    }
    const uint4 s = g_slots.Load4( i * slot_bytes );   // entry, index, used, flags
    if( s.x == 0u || g_update.frame - s.z > g_update.keep )
    {
        append( list_victims, i );   // 使い回す枠は作り直さない(別のページになる)
    }
    else if( ( s.w & ne::shader::terrain_vt::stale_now ) != 0u )
    {
        append( list_now, i );
    }
    else if( ( s.w & ne::shader::terrain_vt::stale_slow ) != 0u )
    {
        append( list_slow, i );
    }
}

[numthreads( ne::shader::terrain_vt::list_group, 1, 1 )]
void terrain_vt_assign_cs( uint3 id : SV_DispatchThreadID )
{
    const uint levels = g_update.levels;
    uint total = 0u;
    for( uint l = 0u; l < levels; ++l )
    {
        total += g_needs.Load( l * 4u );
    }
    const uint3 lists = g_lists.Load3( 0u );   // 使える枠、すぐ作り直す枠、水際の枠
    const uint budget = g_update.budget;
    const uint fresh = min( min( total, lists.x ), budget );
    const uint now = min( lists.y, budget - fresh );
    const uint slow = min( min( lists.z, g_update.refresh ), budget - fresh - now );
    const uint k = id.x;
    if( k == 0u )
    {
        g_jobs.Store( 0u, fresh + now + slow );
    }
    if( k >= fresh + now + slow )
    {
        return;
    }
    if( k >= fresh )
    {
        // 作り直す: 同じ枠に同じページを作り直す(作るまでは前の中身を読む)。水際の枠は、フレームごとにずらして順に
        const uint slot = k < fresh + now ? g_lists.Load( list_address( list_now, k - fresh ) )
                                          : g_lists.Load( list_address( list_slow, ( k - fresh - now + g_update.frame * g_update.refresh ) % lists.z ) );
        const uint4 where = g_slots.Load4( slot * slot_bytes + 16u );
        g_slots.Store( slot * slot_bytes + 12u, 0u );
        g_jobs.Store4( list_start + k * 16u, uint4( slot, where.z, where.xy ) );
        return;
    }
    // k 番目の要るページ(粗いレベルから順に。粗いページが先にそろえば、細かいページを待つ間も代わりに描ける)
    uint rest = k;
    uint level = 0u;
    uint index = 0u;
    for( uint l = levels; l-- > 0u; )
    {
        const uint n = g_needs.Load( l * 4u );
        if( rest < n )
        {
            level = l;
            index = g_needs.Load( needs_lists + ( l * ne::shader::terrain_vt::table_entries + rest ) * 4u );
            break;
        }
        rest -= n;
    }
    const uint slot = g_lists.Load( list_address( list_victims, k ) );
    // 枠の前のページを表から外す(同じ場所に、このフレームに別のページを書いていれば、そのまま)
    const uint4 previous = g_slots.Load4( slot * slot_bytes );
    if( previous.x != 0u )
    {
        uint original;
        g_table.InterlockedCompareExchange( previous.y * 4u, previous.x, 0u, original );
    }
    const uint2 page = ne::shader::terrain_vt::page_at( index % ne::shader::terrain_vt::table_entries, ne::shader::terrain_vt::window_at( g_update.windows, level ) );
    const uint entry = ne::shader::terrain_vt::make_entry( slot, page );
    g_table.Store( index * 4u, entry );
    g_slots.Store4( slot * slot_bytes, uint4( entry, index, g_update.frame, 0u ) );
    g_slots.Store4( slot * slot_bytes + 16u, uint4( page, level, 0u ) );
    g_jobs.Store4( list_start + k * 16u, uint4( slot, level, page ) );
}
