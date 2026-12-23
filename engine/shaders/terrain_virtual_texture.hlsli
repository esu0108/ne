// 地形の見た目をためたページ(RVT。interop/terrain_virtual_texture.h)を、ためる値に詰める・読む(terrain.hlsl)。
// 先に terrain_ground_texel.hlsli を読む。要るページを要求するピクセルシェーダーは g_vt_requests(RWByteAddressBuffer)を用意する
#ifndef NE_TERRAIN_VIRTUAL_TEXTURE_HLSLI
#define NE_TERRAIN_VIRTUAL_TEXTURE_HLSLI

#include "interop/terrain_virtual_texture.h"

// アトラスの 5 枚に詰めた 1 テクセル(フレームの定数 terrain_vt::frame の color・tint・normal・surface・vary の順)
struct terrain_vt_texels
{
    float4 color;
    float4 tint;
    float4 normal;
    float4 surface;
    float4 vary;
};

// 上向きの半球の八面体(地形の法線は下を向かない)。0〜1。真上が真ん中で、どの向きも続いた値になる(混ぜても折り目が無い)
float2 terrain_vt_encode_normal( float3 n )
{
    n.y = max( n.y, 0.0f );
    const float3 a = n / ( abs( n.x ) + n.y + abs( n.z ) );
    return float2( a.x + a.z, a.x - a.z ) * 0.5f + 0.5f;   // 45 度回して正方形に
}

float3 terrain_vt_decode_normal( float2 e )
{
    const float2 p = e * 2.0f - 1.0f;
    const float2 a = float2( p.x + p.y, p.x - p.y ) * 0.5f;
    return normalize( float3( a.x, max( 1.0f - abs( a.x ) - abs( a.y ), 0.0f ), a.y ) );
}

// 遠くの森の色の覆いの番号(terrain_vt::frame::far_covers の k 番目。無ければ terrain_max_covers)
uint terrain_vt_far_cover( uint far_covers, uint k )
{
    const uint index = ( far_covers >> ( k * 8u ) ) & 0xFFu;
    return index < ne::shader::terrain_max_covers ? index : ne::shader::terrain_max_covers;
}

terrain_vt_texels terrain_vt_encode( terrain_ground_texel t, uint far_covers )
{
    const uint far0 = terrain_vt_far_cover( far_covers, 0u );
    const uint far1 = terrain_vt_far_cover( far_covers, 1u );
    terrain_vt_texels e;
    e.color = float4( sqrt( saturate( t.color * 0.5f ) ), t.meadow.weight );   // 暗い所の細かさを残す(√)
    e.tint = float4( saturate( t.meadow_tint * 0.5f ), t.meadow.standing );
    e.normal = float4( terrain_vt_encode_normal( t.normal ), t.roughness, 0.0f );
    e.surface = float4( t.ao, t.specular, t.meadow.patch, far0 < ne::shader::terrain_max_covers ? t.cover[ far0 ] : 0.0f );
    e.vary = float4( saturate( t.meadow.vary * 0.5f ), far1 < ne::shader::terrain_max_covers ? t.cover[ far1 ] : 0.0f );
    return e;
}

terrain_ground_texel terrain_vt_decode( terrain_vt_texels e, uint far_covers )
{
    terrain_ground_texel t;
    t.color = e.color.rgb * e.color.rgb * 2.0f;
    t.meadow_tint = e.tint.rgb * 2.0f;
    t.normal = terrain_vt_decode_normal( e.normal.rg );
    t.roughness = e.normal.b;
    t.specular = e.surface.g;
    t.ao = e.surface.r;
    t.meadow.weight = e.color.a;
    t.meadow.standing = e.tint.a;
    t.meadow.vary = e.vary.rgb * 2.0f;
    t.meadow.patch = e.surface.b;
    [unroll] for( uint i = 0u; i < ne::shader::terrain_max_covers; ++i )
    {
        t.cover[ i ] = 0.0f;
    }
    const uint far0 = terrain_vt_far_cover( far_covers, 0u );
    const uint far1 = terrain_vt_far_cover( far_covers, 1u );
    if( far0 < ne::shader::terrain_max_covers )
    {
        t.cover[ far0 ] = e.surface.a;
    }
    if( far1 < ne::shader::terrain_max_covers )
    {
        t.cover[ far1 ] = e.vary.a;
    }
    return t;
}

terrain_vt_texels terrain_vt_mix( terrain_vt_texels a, terrain_vt_texels b, float t )
{
    terrain_vt_texels m;
    m.color = lerp( a.color, b.color, t );
    m.tint = lerp( a.tint, b.tint, t );
    m.normal = lerp( a.normal, b.normal, t );
    m.surface = lerp( a.surface, b.surface, t );
    m.vary = lerp( a.vary, b.vary, t );
    return m;
}

#ifdef NE_TERRAIN_VT_REQUESTS

// level から粗い方へ、置いてあるページを探す。見つかれば slot と found(そのレベル)
bool terrain_vt_find( float2 xz, uint level, out uint slot, out uint found )
{
    const ne::shader::terrain_vt::frame vt = NE_TERRAIN_FRAME.vt;
    slot = 0u;
    found = level;
    for( uint l = level; l < vt.levels; ++l )
    {
        const uint2 page = ne::shader::terrain_vt::page_of( xz, vt.texel, l );
        if( !ne::shader::terrain_vt::in_window( page, ne::shader::terrain_vt::window_at( vt.windows, l ) ) )
        {
            continue;
        }
        const uint entry = g_buffers[ vt.table ].Load( ( l * ne::shader::terrain_vt::table_entries + ne::shader::terrain_vt::table_place( page ) ) * 4u );
        const uint s = ne::shader::terrain_vt::entry_slot( entry, page );
        if( s != ne::shader::terrain_vt::max_slots )
        {
            slot = s;
            found = l;
            return true;
        }
    }
    return false;
}

// 枠 slot(レベル level のページ)の xz を読む。dx・dy は画面の右・下へ 1 ピクセル動いたときの xz の変化
terrain_vt_texels terrain_vt_read( float2 xz, float2 dx, float2 dy, uint slot, uint level )
{
    const ne::shader::terrain_vt::frame vt = NE_TERRAIN_FRAME.vt;
    const float size = ne::shader::terrain_vt::page_size( vt.texel, level );
    const float texels = float( ne::shader::terrain_vt::page_texels );
    const float2 inside = xz / size;
    const float2 corner = float2( slot % vt.slots_x, slot / vt.slots_x ) * float( ne::shader::terrain_vt::slot_texels ) + float( ne::shader::terrain_vt::border );
    const float2 uv = ( corner + ( inside - floor( inside ) ) * texels ) * vt.atlas_inverse;
    // 異方性フィルタが縁の外(隣の枠)を読まないよう、変化を縁の内に抑える
    const float scale = texels / size * vt.atlas_inverse;
    const float limit = float( ne::shader::terrain_vt::border - 1u ) * vt.atlas_inverse;
    float2 gx = dx * scale;
    float2 gy = dy * scale;
    gx *= min( 1.0f, limit / max( length( gx ), 1e-12f ) );
    gy *= min( 1.0f, limit / max( length( gy ), 1e-12f ) );
    terrain_vt_texels e;
    e.color = g_textures[ NonUniformResourceIndex( vt.color ) ].SampleGrad( g_anisotropic_wrap, uv, gx, gy );
    e.tint = g_textures[ NonUniformResourceIndex( vt.tint ) ].SampleGrad( g_anisotropic_wrap, uv, gx, gy );
    e.normal = g_textures[ NonUniformResourceIndex( vt.normal ) ].SampleGrad( g_anisotropic_wrap, uv, gx, gy );
    e.surface = g_textures[ NonUniformResourceIndex( vt.surface ) ].SampleGrad( g_anisotropic_wrap, uv, gx, gy );
    e.vary = g_textures[ NonUniformResourceIndex( vt.vary ) ].SampleGrad( g_anisotropic_wrap, uv, gx, gy );
    return e;
}

// level から粗い方へ、窓に入る最初のページの要求の番号(表の 1 つ。ほとんどは level のページ。どのレベルの窓にも無ければ invalid_index)
uint terrain_vt_request_index( float2 xz, uint level )
{
    const ne::shader::terrain_vt::frame vt = NE_TERRAIN_FRAME.vt;
    for( uint l = level; l < vt.levels; ++l )
    {
        const uint2 page = ne::shader::terrain_vt::page_of( xz, vt.texel, l );
        if( ne::shader::terrain_vt::in_window( page, ne::shader::terrain_vt::window_at( vt.windows, l ) ) )
        {
            return l * ne::shader::terrain_vt::table_entries + ne::shader::terrain_vt::table_place( page );
        }
    }
    return ne::shader::invalid_index;
}

// 要求する。もう要求されていれば書かない: 同じ語への書き込みは 1 つずつ順番になるが、読むだけなら待たない
// (読んだ値が古くても、もう一度書くだけで結果は同じ)
void terrain_vt_mark( uint index )
{
    const uint address = ( index / 32u ) * 4u;
    const uint mask = 1u << ( index & 31u );
    if( ( g_vt_requests.Load( address ) & mask ) == 0u )
    {
        g_vt_requests.InterlockedOr( address, mask );
    }
}

// 全ピクセルが要求する。同じ wave の中で同じページの要求は 1 つにまとめる(隣のピクセルはほとんど同じページを読むので、
// 書くのは wave あたり数回)。まとめるのは mark_merge_rounds 回まで。残ったピクセルはそれぞれ書く。
// 回数を決めないと止まらないことがある: ヘルパーのピクセル(微分のために動くだけのピクセル)は wave の命令に数えられず、
// 本物のピクセルが全部抜けた後、ヘルパーだけが残ると、WaveReadLaneFirst() の値が自分と合わずに回り続けた(GPU が止まった)
static const uint mark_merge_rounds = 4u;

void terrain_vt_mark_unique( uint index )
{
    bool pending = index != ne::shader::invalid_index;
    for( uint round = 0u; round < mark_merge_rounds; ++round )
    {
        if( pending && WaveReadLaneFirst( index ) == index )
        {
            if( WaveIsFirstLane() )
            {
                terrain_vt_mark( index );
            }
            pending = false;
        }
    }
    if( pending )
    {
        terrain_vt_mark( index );
    }
}

// ためたページから地面の値を読む(置いてあるページが無ければ false)。dpdx・dpdy は画面の x・y へ 1 ピクセル動いたときの world の変化。
// shown は読んだレベル(細かい方)。
// レベルは 1 ピクセルの大きさ(2 つの向きの相乗平均)で選び、隣の 2 つのレベルを割合で混ぜる(切り替わりが見えない)。
// ページの要求: 読む 2 つのレベルは全ピクセルが毎フレーム要求する(カメラが急に動いても、要るページが次のフレームに分かる)。
// その上の粗いレベルは、GBuffer の後に terrain_vt_parents_cs が親をたどって付ける(いつも置いておき、読むレベルが無い間は
// 2〜4 倍粗いだけのページで代わりに描く。カメラを引いたときに一番粗いレベルまで落ちない。ページの数は 1 割ほど増える)
bool terrain_vt_texel( float3 world, float3 dpdx, float3 dpdy, out terrain_ground_texel texel, out uint shown )
{
    const ne::shader::terrain_vt::frame vt = NE_TERRAIN_FRAME.vt;
    const float footprint = sqrt( max( length( dpdx ) * length( dpdy ), 1e-12f ) );
    const float wanted = clamp( log2( footprint / vt.texel ), 0.0f, float( vt.levels - 1u ) );
    const uint level = uint( wanted );
    const float blend = wanted - float( level );
    terrain_vt_mark_unique( terrain_vt_request_index( world.xz, level ) );
    terrain_vt_mark_unique( terrain_vt_request_index( world.xz, level + 1u ) );
    uint slot;
    uint found;
    shown = 0xFFu;
    if( !terrain_vt_find( world.xz, level, slot, found ) )
    {
        texel = (terrain_ground_texel)0;
        return false;
    }
    shown = found;
    terrain_vt_texels e = terrain_vt_read( world.xz, dpdx.xz, dpdy.xz, slot, found );
    if( found == level && blend > 0.0f && level + 1u < vt.levels )
    {
        uint coarse_slot;
        uint coarse;
        if( terrain_vt_find( world.xz, level + 1u, coarse_slot, coarse ) )
        {
            e = terrain_vt_mix( e, terrain_vt_read( world.xz, dpdx.xz, dpdy.xz, coarse_slot, coarse ), blend );
        }
    }
    texel = terrain_vt_decode( e, vt.far_covers );
    return true;
}

#endif

#endif
