// 地面の見た目(terrain.hlsl・terrain_grass.hlsl): 格子のノイズ、草・土・岩の塗り分けに使う傾き、草のムラと突風、草の地面の色、遠くの森の色。
// 先に terrain_common.hlsli を読む
#ifndef NE_TERRAIN_GROUND_HLSLI
#define NE_TERRAIN_GROUND_HLSLI

#include "terrain_common.hlsli"

// --- 塗り分けの決まり --------------------------------------------------------------------------------------------------
// 草・土・岩の塗り分け(地形のレイヤーの傾きの決まり、覆い、草の地面の色、草)に使う値。見た目の調整はここで

static const float terrain_rule_radius = 3.0f;          // 塗り分けの傾きを測る半径(メートル。角ばった急な面の角で境目が多角形にならない)
static const float terrain_jitter_scale = 23.0f;        // 傾きを揺らす模様の大きさ(メートル。3 オクターブで約 6 m まで)
static const float terrain_jitter_fine_scale = 4.0f;    // 縁をぎざぎざにする細かい模様の大きさ(メートル)
static const float terrain_jitter_fine = 0.4f;          // 細かい模様の強さ(slope_noise に対する割合)
static const float terrain_steep_start = 0.45f;         // その点の傾きがここから急になる所は草の地面と草を減らし、
static const float terrain_steep_end = 0.6f;            // ここで消す(塗り分けの傾きは周りでならすので、崖の面そのものは別に見る)
static const float terrain_steep_margin = 0.1f;         // レイヤーの傾きは max( 塗り分けの傾き, その点の傾き − これ )(崖の面は岩)
static const float terrain_meadow_reach = 1.6f;         // 草の地面の色は草の max_slope のこの倍まで薄れながら続く(下地が見えない)
static const float terrain_cover_slope_start = 0.22f;   // 覆い(森の地面など)は塗り分けの傾きがここから
static const float terrain_cover_slope_end = 0.38f;     // ここまでで消える(岩肌は覆わない)

// --- ノイズ ---------------------------------------------------------------------------------------------------------

// 0〜1 の擬似乱数(格子の点と、何番目の値か)
float ground_hash( int2 p, uint salt )
{
    uint n = asuint( p.x ) * 1597334677u ^ asuint( p.y ) * 3812015801u ^ salt * 2654435761u;
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    return float( n & 0x7fffffffu ) / 2147483647.0f;
}

// 値ノイズ(格子の点の乱数を滑らかに補間。0〜1)
float ground_noise( float2 p, uint salt )
{
    const int2 i = int2( floor( p ) );
    const float2 f = p - floor( p );
    const float2 u = f * f * ( 3.0f - 2.0f * f );
    const float a = ground_hash( i, salt );
    const float b = ground_hash( i + int2( 1, 0 ), salt );
    const float c = ground_hash( i + int2( 0, 1 ), salt );
    const float d = ground_hash( i + int2( 1, 1 ), salt );
    return lerp( lerp( a, b, u.x ), lerp( c, d, u.x ), u.y );
}

// 格子に沿わない値ノイズの重ね(0〜1 くらい)。オクターブごとに向きを変える(1 枚の値ノイズは格子に並んだ丸い斑点に見える)
float ground_fbm( float2 p, uint salt )
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    for( uint i = 0u; i < 3u; ++i )
    {
        sum += ground_noise( p, salt + i ) * amplitude;
        p = float2( p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f ) * 2.03f + 17.1f;   // 37 度回して 2 倍
        amplitude *= 0.5f;
    }
    return sum / 0.875f;
}

// 傾き(1 − 法線の y)を場所ごとに揺らす量(terrain_material::slope_noise。23 m から 6 m の模様と、縁をぎざぎざにする 4 m からの細かい模様)
float terrain_slope_jitter( float2 xz )
{
    const float amount = NE_TERRAIN_FRAME.slope_noise;
    if( amount <= 0.0f )
    {
        return 0.0f;
    }
    return ( ( ground_fbm( xz / terrain_jitter_scale, 91u ) - 0.5f ) * 2.0f +
             ( ground_fbm( xz / terrain_jitter_fine_scale, 95u ) - 0.5f ) * 2.0f * terrain_jitter_fine ) * amount;
}

// 草・土・岩の塗り分け(レイヤーの傾きの決まり・覆い・草の地面の色・草)に使う傾き: 周り(terrain_rule_radius)の高さの差の傾きに、場所ごとの揺らし。
// その点の法線を使うと、急な所を角ばらせた平らな面の角で境目が多角形になる
float terrain_rule_slope( float2 xz )
{
    const float r = terrain_rule_radius;
    const float dx = terrain_height( xz + float2( r, 0.0f ) ) - terrain_height( xz - float2( r, 0.0f ) );
    const float dz = terrain_height( xz + float2( 0.0f, r ) ) - terrain_height( xz - float2( 0.0f, r ) );
    return 1.0f - normalize( float3( -dx, 2.0f * r, -dz ) ).y + terrain_slope_jitter( xz );
}

// --- 草と草の地面 -----------------------------------------------------------------------------------------------------

// 背丈と色のムラ(0〜1。大きさ patch_size。草と、草の生える所の地面で同じ)
float grass_mottle( float2 xz )
{
    return ground_fbm( xz / max( NE_TERRAIN_FRAME.grass.patch_size, 0.1f ), 41u );
}

// 突風(0〜1): 風下へ gust_speed で流れる、風に直角に長い帯(大きさ gust_size)。強い所だけ 1 へ上がる(草原を波が渡る)
float grass_gust( float2 xz )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    const float2 moved = xz - g.wind_direction * g.gust_speed * g.time;
    const float along = dot( moved, g.wind_direction );                                  // 風の向き: 帯の幅
    const float across = dot( moved, float2( -g.wind_direction.y, g.wind_direction.x ) ); // 風に直角: 帯の長さ(3 倍に引き伸ばす)
    const float n = ground_fbm( float2( along, across / 3.0f ) / max( g.gust_size, 0.1f ), 31u );
    return smoothstep( 0.45f, 0.8f, n );
}

// 草の生える所の地面の色(ne.terrain: 草の下と、草が消えた先の地面を草の色にする。遠くでも草原に見え、草の輪の終わりが目立たない)。
// rgb = 草の平均の色(ムラと突風で明るくなる所も草と同じ模様)、a = 混ぜる重み(草の生えない所は 0。ne.terrain_grass と同じ決まり)。
// rule_slope は塗り分けの傾き(terrain_rule_slope)、local_slope はその点の傾き(急な面には草の地面を付けない)
float4 terrain_meadow( float3 world, float rule_slope, float local_slope )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    if( g.enabled == 0u || g.ground <= 0.0f || terrain_cell_value( world.xz ) != 0u )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    const float2 xz = world.xz;
    float weight = g.ground * g.density;
    weight *= 1.0f - smoothstep( g.max_slope, g.max_slope * terrain_meadow_reach, rule_slope );   // 草の生えない先も短い草の地面として少し続く
    weight *= 1.0f - smoothstep( terrain_steep_start, terrain_steep_end, local_slope );   // 塗り分けの傾きは周りでならすので、崖の面そのものは除く
    weight *= smoothstep( 0.0f, 0.5f, world.y - terrain_water_level( xz ) - g.min_above_water );
    weight *= 1.0f - smoothstep( g.snow_height - 5.0f, g.snow_height, world.y );
    weight *= lerp( 1.0f, g.cover_density, terrain_cover( xz ) );                                      // 森の中は茂みの所だけ
    weight *= 1.0f - saturate( terrain_cover_of( g_draw.cover1, xz ) * g.cover1_bare );                // 苔の森には無い
    if( weight <= 0.0f )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    // ne.terrain_grass と同じムラ。遠くから広く見えるので、草より控えめに(はっきりした斑点にしない)
    const float mottle = grass_mottle( xz );
    float3 color = lerp( g.base_color, g.tip_color, 0.55f ) * lerp( 0.95f, 1.04f, mottle );
    color = lerp( color, g.patch_color * 0.85f, g.patch_amount * 0.6f * smoothstep( 0.3f, 0.9f, mottle ) );
    color *= 1.0f + 0.07f * grass_gust( xz ) * g.gust;   // 突風で寝た所は葉の面が見えて少し明るい
    // 葉の間の陰も含めた平均(草より暗い。葉の間から明るい地面が見えると草が疎らに見える。カメラの位置には依らない)
    return float4( color * 0.75f, weight );
}

// --- 遠くの森 -------------------------------------------------------------------------------------------------------

// 遠くで覆いの所に見せる色を混ぜる(terrain::cover_layer の far_*。遠くの森は樹冠の色の面に見える)。distance_3d はカメラからの距離
float3 terrain_apply_cover_far( float3 color, float2 xz, float distance_3d )
{
    const uint buffers[ ne::shader::terrain_max_covers ] = { g_draw.cover, g_draw.cover1, NE_TERRAIN_FRAME.cover2 };
    for( uint i = 0u; i < ne::shader::terrain_max_covers; ++i )
    {
        const ne::shader::terrain_cover_far f = NE_TERRAIN_FRAME.cover_far[ i ];
        if( f.amount <= 0.0f || buffers[ i ] == ne::shader::invalid_index )
        {
            continue;
        }
        const float weight = f.amount * smoothstep( f.start, f.end, distance_3d ) * terrain_cover_of( buffers[ i ], xz );
        if( weight > 0.0f )
        {
            const float mottle = ground_fbm( xz / 60.0f, 51u + i * 4u );   // 林ごとの明るさのムラ(樹冠の凹凸と種類の違い)
            color = lerp( color, f.color * lerp( 0.82f, 1.12f, mottle ), weight );
        }
    }
    return color;
}

#endif
