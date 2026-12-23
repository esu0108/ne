// 地形と水面と草のシェーダー(terrain.hlsl・terrain_water.hlsl・terrain_grass.hlsl)が共有する: 高さの読み方、マスの塗りと覆い、ノードの格子の
// 頂点(CDLOD)、重ねて描くもの。地面の見た目は terrain_ground.hlsli、急な所の岩は terrain_rock.hlsli。
// 読む前に g_draw(ne::shader::terrain_draw_constants)と、NE_TERRAIN_FRAME(ne::shader::terrain_frame を指す式)を用意する。
#ifndef NE_TERRAIN_COMMON_HLSLI
#define NE_TERRAIN_COMMON_HLSLI

#include "ne/bindless.hlsli"

#include "interop/shallow_water.h"
#include "interop/terrain.h"
#include "terrain_overlay.hlsli"

// 遠景の層の穴(内側の層が描く長方形)の内部か(縁は含まない。穴が無ければ false)。沈める頂点・描かない三角形・描かない水面
bool terrain_in_hole_interior( float2 xz )
{
    const float4 hole = NE_TERRAIN_FRAME.hole;
    return all( xz > hole.xy ) && all( xz < hole.zw );
}

// 穴の内部か縁か(穴が無ければ false)。内側の層の値を読む位置(terrain_reads_inner)
bool terrain_in_hole_or_edge( float2 xz )
{
    const float4 hole = NE_TERRAIN_FRAME.hole;
    return all( xz >= hole.xy ) && all( xz <= hole.zw );
}

// 内側の層のサンプルの地面の高さ(x)と描く水面(y)(範囲の外は端)
float2 terrain_inner_sample2( int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( NE_TERRAIN_FRAME.inner_samples_x, NE_TERRAIN_FRAME.inner_samples_z ) - 1 );
    return asfloat( g_buffers[ NE_TERRAIN_FRAME.inner_heights ].Load2( ( uint( p.y ) * NE_TERRAIN_FRAME.inner_samples_x + uint( p.x ) ) * 8u ) );
}

// 内側の層の地面の高さ(x)と描く水面(y)(サンプルの間は双線形。内側の層の terrain_height・terrain_water_level と同じ値)
float2 terrain_inner_level2( float2 world_xz )
{
    const float2 s = ( world_xz - NE_TERRAIN_FRAME.inner_origin ) / NE_TERRAIN_FRAME.inner_spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const int2 p = int2( base );
    return lerp( lerp( terrain_inner_sample2( p ), terrain_inner_sample2( p + int2( 1, 0 ) ), f.x ),
                 lerp( terrain_inner_sample2( p + int2( 0, 1 ) ), terrain_inner_sample2( p + int2( 1, 1 ) ), f.x ), f.y );
}

// 遠景の層で、内側の層の値を読む位置か(穴の縁と中。内側の層が無ければ false)。遠景の層は、穴の縁と中では
// - サンプル(terrain_sample2)の地面と描く水面を、その位置の内側の層の値にする。穴の縁の外の位置の補間が、縁のサンプルへ向かって内側の層の値に
//   寄る(この層は穴の中に水を持たないので、そこの水面は岸のように地面の下へ沈めてあり、縁の外の水面がそこへ下がって途切れるのを防ぐ)
// - 頂点(terrain_vertex_level)は、その位置の内側の層の値を直接読む(内側の層の頂点の間の値まで合い、境目に隙間ができない)
bool terrain_reads_inner( float2 xz )
{
    return NE_TERRAIN_FRAME.inner_heights != ne::shader::invalid_index && terrain_in_hole_or_edge( xz );
}

// サンプル (x, z) の地面の高さと描く水面の高さ(範囲の外は端)。描く水面はどこにも値があり、地面より低い所は水が無い
// (height_field::surface()。岸の外は地面の下へ沈めてある)
float2 terrain_sample2( int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
    const float2 xz = g_draw.origin + float2( p ) * g_draw.spacing;
    if( terrain_reads_inner( xz ) )
    {
        return terrain_inner_level2( xz );   // 遠景の層の穴の縁と中(terrain_reads_inner)
    }
    return asfloat( g_buffers[ g_draw.heights ].Load2( ( uint( p.y ) * g_draw.samples_x + uint( p.x ) ) * 8u ) );
}

float terrain_sample( int2 p ) { return terrain_sample2( p ).x; }

// ---- 水の計算の水面(NE_TERRAIN_FRAME.water。interop の terrain_water_source) ----

bool terrain_has_simulation() { return NE_TERRAIN_FRAME.water.tiles != ne::shader::invalid_index; }

// 計算のタイルの表の値(枠の番号 | 眠っているフラグ。持っていなければ shallow_water_no_slot)。p は範囲の中
uint terrain_water_entry( int2 p )
{
    const uint tile = ne::shader::shallow_water_tile;
    return g_buffers[ NE_TERRAIN_FRAME.water.tiles ].Load( ( ( uint( p.y ) / tile ) * NE_TERRAIN_FRAME.water.tiles_x + uint( p.x ) / tile ) * 4u );
}

bool terrain_water_fixed( int2 p )
{
    if( NE_TERRAIN_FRAME.water.fixed == ne::shader::invalid_index )
    {
        return false;
    }
    const uint i = uint( p.y ) * g_draw.samples_x + uint( p.x );
    return ( ( g_buffers[ NE_TERRAIN_FRAME.water.fixed ].Load( ( i / 32u ) * 4u ) >> ( i % 32u ) ) & 1u ) != 0u;
}

// 計算の枠 entry のサンプル p の、枠ごとの並びのアドレス
uint terrain_water_address( uint entry, int2 p )
{
    const uint tile = ne::shader::shallow_water_tile;
    const uint slot = entry & ~ne::shader::shallow_water_asleep;
    return ( slot * ne::shader::shallow_water_tile_cells + ( uint( p.y ) % tile ) * tile + uint( p.x ) % tile ) * 4u;
}

// サンプル p の東(.x)と南(.y)の面の流量(範囲の外・持っていないタイルは 0)
float2 terrain_water_faces( int2 p )
{
    if( p.x < 0 || p.y < 0 || p.x >= int( g_draw.samples_x ) || p.y >= int( g_draw.samples_z ) )
    {
        return 0.0f;
    }
    const uint entry = terrain_water_entry( p );
    if( entry == ne::shader::shallow_water_no_slot )
    {
        return 0.0f;
    }
    const uint address = terrain_water_address( entry, p );
    return float2( asfloat( g_buffers[ NE_TERRAIN_FRAME.water.east ].Load( address ) ), asfloat( g_buffers[ NE_TERRAIN_FRAME.water.south ].Load( address ) ) );
}

// サンプル p の単位幅の流量(m²/s。両側の面の平均。x, z)
float2 terrain_water_flow( int2 p )
{
    const float2 here = terrain_water_faces( p );
    return 0.5f * ( here + float2( terrain_water_faces( p - int2( 1, 0 ) ).x, terrain_water_faces( p - int2( 0, 1 ) ).y ) );
}

// サンプル p から水際までの距離(m。水の中は負か 0)と近くの水面(p は範囲の中。ground はその地面)。
// 計算が作った値を読む。計算が持たないタイルは、水面を保つサンプル(海)だけが水の中(自分と周り 8 サンプルを調べる。距離はサンプルまで)
ne::shader::shallow_water_shore terrain_water_shore( int2 p, float ground )
{
    ne::shader::shallow_water_shore shore;
    shore.distance = ne::shader::shallow_water_no_shore;
    shore.level = ne::shader::shallow_water_no_level;
    const uint entry = terrain_water_entry( p );
    if( entry != ne::shader::shallow_water_no_slot )
    {
        const uint slot = entry & ~ne::shader::shallow_water_asleep;
        const uint local = ( uint( p.y ) % ne::shader::shallow_water_tile ) * ne::shader::shallow_water_tile + uint( p.x ) % ne::shader::shallow_water_tile;
        return g_buffers[ NE_TERRAIN_FRAME.water.shore ].Load<ne::shader::shallow_water_shore>(
            ( slot * ne::shader::shallow_water_tile_cells + local ) * sizeof( ne::shader::shallow_water_shore ) );
    }
    if( NE_TERRAIN_FRAME.water.fixed == ne::shader::invalid_index )
    {
        return shore;   // 持たないタイル: 周りのタイルにも水が無い
    }
    const float sea = NE_TERRAIN_FRAME.water.fixed_level;
    if( terrain_water_fixed( p ) && sea > ground )
    {
        shore.distance = 0.0f;
        shore.level = sea;
        return shore;
    }
    [unroll] for( int dz = -1; dz <= 1; ++dz )
    {
        [unroll] for( int dx = -1; dx <= 1; ++dx )
        {
            const int2 q = clamp( p + int2( dx, dz ), int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
            if( ( dx != 0 || dz != 0 ) && terrain_water_fixed( q ) && sea > terrain_sample2( q ).x )
            {
                shore.distance = min( shore.distance, length( float2( dx, dz ) ) * g_draw.spacing );
                shore.level = sea;
            }
        }
    }
    return shore;
}

// 水の外で、描く水面を地面より沈める深さ(m。distance は水際まで): terrain_shore_first サンプルまでは shore_min_depth、
// その先 shore_range かけて shore_max_depth まで
float terrain_shore_sink( float distance )
{
    const float beyond = distance - ne::shader::terrain_shore_first * g_draw.spacing;
    return lerp( NE_TERRAIN_FRAME.water.shore_min_depth, NE_TERRAIN_FRAME.water.shore_max_depth, saturate( beyond / max( NE_TERRAIN_FRAME.water.shore_range, 1e-3f ) ) );
}

// 計算の水から作る、サンプル p の描く水面(interop/terrain.h の terrain_water_source の決まり)
float terrain_simulated_water( int2 p, float ground )
{
    const ne::shader::shallow_water_shore shore = terrain_water_shore( p, ground );
    if( shore.distance <= 0.0f )
    {
        return shore.level;
    }
    if( shore.level == ne::shader::shallow_water_no_level )
    {
        return ground - NE_TERRAIN_FRAME.water.shore_max_depth;
    }
    return min( shore.level, ground - terrain_shore_sink( shore.distance ) );
}

// サンプル p の地面(.x)と描く水面(.y)。計算があれば水面は計算の水から
float2 terrain_sample_drawn( int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
    float2 h = terrain_sample2( p );
    if( terrain_has_simulation() )
    {
        h.y = terrain_simulated_water( p, h.x );
    }
    return h;
}

// ワールドの x, z の高さ(サンプルの間は双線形)。water なら描く水面
float terrain_layer_height( float2 world_xz, bool water )
{
    const float2 s = ( world_xz - g_draw.origin ) / g_draw.spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const int2 p = int2( base );
    if( water )
    {
        const float w00 = terrain_sample_drawn( p ).y;
        const float w10 = terrain_sample_drawn( p + int2( 1, 0 ) ).y;
        const float w01 = terrain_sample_drawn( p + int2( 0, 1 ) ).y;
        const float w11 = terrain_sample_drawn( p + int2( 1, 1 ) ).y;
        return lerp( lerp( w00, w10, f.x ), lerp( w01, w11, f.x ), f.y );
    }
    const float h00 = terrain_sample2( p ).x;
    const float h10 = terrain_sample2( p + int2( 1, 0 ) ).x;
    const float h01 = terrain_sample2( p + int2( 0, 1 ) ).x;
    const float h11 = terrain_sample2( p + int2( 1, 1 ) ).x;
    return lerp( lerp( h00, h10, f.x ), lerp( h01, h11, f.x ), f.y );
}

float terrain_height( float2 world_xz ) { return terrain_layer_height( world_xz, false ); }

// ワールドの x, z の描く水面(地面より低ければ水は無い)
float terrain_water_level( float2 world_xz ) { return terrain_layer_height( world_xz, true ); }

// 地面の側(濡れた色・水辺の帯・草)が読む水面(ground はその位置の地面の高さ)。描く水面(terrain_water_level)と同じ決まりだが、
// サンプルごとに沈めてから混ぜるのではなく、水際までの距離と近くの水面を混ぜてから沈める。沈める深さは距離が terrain_shore_first サンプルを
// 越えた所で急に増えるので、サンプルごとに沈めた値を混ぜると、その縁が格子の階段になる(距離は滑らかに変わるので、混ぜても形が崩れない)。
// 水の中(混ぜた距離が 0 以下)は混ぜた水面
float terrain_ground_water( float2 world_xz, float ground )
{
    if( ( NE_TERRAIN_FRAME.debug & ne::shader::terrain_debug_no_water ) != 0u )
    {
        return ground - 1000.0f;   // 乾いた地面(描く速さを調べるため)
    }
    if( !terrain_has_simulation() )
    {
        return terrain_water_level( world_xz );
    }
    const float2 s = ( world_xz - g_draw.origin ) / g_draw.spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const float reach = ne::shader::terrain_shore_first * g_draw.spacing + NE_TERRAIN_FRAME.water.shore_range;   // この先は沈める深さが変わらない
    float2 corners[ 4 ];   // 水際までの距離、近くの水面
    [unroll] for( int i = 0; i < 4; ++i )
    {
        const int2 p = clamp( int2( base ) + int2( i & 1, i >> 1 ), int2( 0, 0 ), int2( g_draw.samples_x, g_draw.samples_z ) - 1 );
        const float height = terrain_sample2( p ).x;
        const ne::shader::shallow_water_shore shore = terrain_water_shore( p, height );
        const bool none = shore.level == ne::shader::shallow_water_no_level;
        corners[ i ] = float2( none ? reach : min( shore.distance, reach ), none ? height - NE_TERRAIN_FRAME.water.shore_max_depth : shore.level );
    }
    const float2 mixed = lerp( lerp( corners[ 0 ], corners[ 1 ], f.x ), lerp( corners[ 2 ], corners[ 3 ], f.x ), f.y );
    return mixed.x <= 0.0f ? mixed.y : min( mixed.y, ground - terrain_shore_sink( mixed.x ) );
}

// マスの 1 バイト(buffer: cells か cover。範囲の外は 0)
uint terrain_cell_byte( uint buffer, int2 c )
{
    if( c.x < 0 || c.y < 0 || c.x >= int( g_draw.cells_x ) || c.y >= int( g_draw.cells_z ) )
    {
        return 0u;
    }
    const uint pitch = ( g_draw.cells_x + 3u ) & ~3u;   // 行は 4 バイトの倍数
    const uint offset = uint( c.y ) * pitch + uint( c.x );
    const uint word = g_buffers[ buffer ].Load( offset & ~3u );
    return ( word >> ( ( offset & 3u ) * 8u ) ) & 0xFFu;
}

// ワールドの x, z のマスの塗り(terrain::cell_paint。0 は塗らない、1 以上はレイヤーの番号 + 1。塗りが無ければ 0)
uint terrain_cell_value( float2 world_xz )
{
    if( g_draw.cells == ne::shader::invalid_index )
    {
        return 0u;
    }
    return terrain_cell_byte( g_draw.cells, int2( floor( ( world_xz - g_draw.cell_origin ) / g_draw.cell_size ) ) );
}

// ワールドの x, z の覆い(0〜1。buffer は覆いのバッファの番号。マスの真ん中の値を双線形で混ぜる。覆いが無ければ 0)。
// 格子の端のマスの外側半分は、端のマスの値のまま(外を 0 として混ぜると、格子の端に沿って覆いが薄くなる。遊ぶ範囲の端で、
// 砂浜の覆いが薄れて下地の草の線が出た)
float terrain_cover_of( uint buffer, float2 world_xz )
{
    if( buffer == ne::shader::invalid_index || g_draw.cells_x == 0u || g_draw.cells_z == 0u )
    {
        return 0.0f;
    }
    const float2 p = ( world_xz - g_draw.cell_origin ) / g_draw.cell_size - 0.5f;
    const int2 c = int2( floor( p ) );
    const float2 f = p - float2( c );
    const int2 last = int2( g_draw.cells_x, g_draw.cells_z ) - 1;
    const int2 c0 = clamp( c, int2( 0, 0 ), last );
    const int2 c1 = clamp( c + 1, int2( 0, 0 ), last );
    const float a = float( terrain_cell_byte( buffer, c0 ) );
    const float b = float( terrain_cell_byte( buffer, int2( c1.x, c0.y ) ) );
    const float d = float( terrain_cell_byte( buffer, int2( c0.x, c1.y ) ) );
    const float e = float( terrain_cell_byte( buffer, c1 ) );
    return lerp( lerp( a, b, f.x ), lerp( d, e, f.x ), f.y ) / 255.0f;
}

// 覆い 0(森の地面など。草も減らす)
float terrain_cover( float2 world_xz ) { return terrain_cover_of( g_draw.cover, world_xz ); }

// 地形の範囲(ワールドの x, z)
float2 terrain_min() { return g_draw.origin; }
float2 terrain_max() { return g_draw.origin + float2( g_draw.samples_x - 1, g_draw.samples_z - 1 ) * g_draw.spacing; }

ne::shader::terrain_node terrain_load_node( uint instance_id )
{
    return g_buffers[ g_draw.nodes ].Load<ne::shader::terrain_node>( ( g_draw.first_node + instance_id ) * sizeof( ne::shader::terrain_node ) );
}

// 頂点の地面の高さか描く水面: 遠景の層の穴の縁と中は内側の層の値(terrain_reads_inner)
float terrain_vertex_level( float2 xz, bool water )
{
    if( terrain_reads_inner( xz ) )
    {
        return terrain_inner_level2( xz )[ water ? 1u : 0u ];
    }
    return terrain_layer_height( xz, water );
}

float terrain_vertex_height( float2 xz ) { return terrain_vertex_level( xz, false ); }

// 頂点のワールドの位置(形を寄せた後。地面の高さ。遠景の層の穴の中の頂点は沈める)
float3 terrain_vertex( uint vertex_id, uint instance_id )
{
    const ne::shader::terrain_node node = terrain_load_node( instance_id );

    // 四角の角: 三角形 2 つ(上から見て反時計回り)
    static const uint2 corners[ 6 ] = { uint2( 0, 0 ), uint2( 0, 1 ), uint2( 1, 0 ), uint2( 1, 0 ), uint2( 0, 1 ), uint2( 1, 1 ) };
    const uint quad = vertex_id / 6u;
    const uint2 cell = uint2( quad % ne::shader::terrain_patch_quads, quad / ne::shader::terrain_patch_quads ) + corners[ vertex_id % 6u ];
    float2 grid = float2( cell );

    const float vertex_spacing = node.size / float( ne::shader::terrain_patch_quads );
    float2 xz = clamp( node.origin + grid * vertex_spacing, terrain_min(), terrain_max() );
    // 形を寄せる距離は地面の高さで測る(地面と水面で同じ寄せ方にし、岸で水面と地面の格子がそろう)
    const float3 unmorphed = float3( xz.x, terrain_vertex_height( xz ), xz.y );

    // LOD の範囲の終わりに近いほど、奇数番目の頂点を偶数番目へ寄せる
    const float4 morph = NE_TERRAIN_FRAME.morph[ min( node.level, ne::shader::terrain_max_levels - 1u ) ];
    const float lod_distance = length( unmorphed - NE_TERRAIN_FRAME.lod_position ) / NE_TERRAIN_FRAME.lod_scale;
    const float k = saturate( ( lod_distance - morph.x ) * morph.y );
    grid -= frac( grid * 0.5f ) * 2.0f * k;
    xz = clamp( node.origin + grid * vertex_spacing, terrain_min(), terrain_max() );
    const float sink = terrain_in_hole_interior( xz ) ? vertex_spacing * NE_TERRAIN_FRAME.skirt_slope : 0.0f;
    return float3( xz.x, terrain_vertex_height( xz ) - sink, xz.y );
}

// --- 重ねて描くもの -------------------------------------------------------------------------------------------------

// 重ねて描くもの(terrain::terrain_overlay)を色に混ぜる(terrain_overlay.hlsli)。水の中には描かない(水の深さ 0.5 m までで消える)
float3 terrain_apply_overlay( float3 color, float3 world, float2 pixel )
{
    const float dry = saturate( 1.0f - ( terrain_water_level( world.xz ) - world.y ) * 2.0f );
    return terrain_overlay_color( NE_TERRAIN_FRAME.overlay, color, world, pixel, dry );
}

#endif
