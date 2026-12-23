// 地面の見た目(ne.terrain の GBuffer)を、位置だけで決まる部分(terrain_ground_texel。地形・マスの塗り・覆いを変えない限り同じ。
// RVT のページにためる)と、見る向き・距離・時間で変わる部分(terrain_ground_surface())に分ける。
// 先に ne/gbuffer.hlsli・ne/view.hlsli・terrain_common.hlsli・terrain_ground.hlsli・terrain_material.hlsli・terrain_rock.hlsli を読む
#ifndef NE_TERRAIN_GROUND_TEXEL_HLSLI
#define NE_TERRAIN_GROUND_TEXEL_HLSLI

// 法線: 中心差分。差を取る幅は、サンプルの間隔と画面の 1 ピクセルの幅の大きいほう(遠くで細かい起伏がちらつかない)
float3 terrain_normal( float2 xz, float footprint )
{
    const float d = max( g_draw.spacing, footprint );
    const float dx = terrain_height( xz + float2( d, 0.0f ) ) - terrain_height( xz - float2( d, 0.0f ) );
    const float dz = terrain_height( xz + float2( 0.0f, d ) ) - terrain_height( xz - float2( 0.0f, d ) );
    return normalize( float3( -dx, 2.0f * d, -dz ) );
}

// マテリアルのレイヤーが無いときの見た目: 高さと傾きで砂・草・岩・雪の色を塗り分ける
float3 terrain_color( float3 world, float3 n )
{
    const float slope = 1.0f - n.y;
    float3 color = NE_TERRAIN_FRAME.grass_color;
    // 草の色を大きな模様で少し揺らす(一面の同じ色にならないように)
    const float variation = sin( world.x * 0.0123f + sin( world.z * 0.0071f ) * 2.0f ) * sin( world.z * 0.0157f + world.x * 0.0031f );
    color *= 1.0f + 0.18f * variation;
    // 海面の近くは砂
    const float beach = 1.0f - smoothstep( 1.0f, 4.0f, world.y - NE_TERRAIN_FRAME.sea_level );
    color = lerp( color, NE_TERRAIN_FRAME.sand_color, beach );
    // 急な所は岩
    color = lerp( color, NE_TERRAIN_FRAME.rock_color, smoothstep( NE_TERRAIN_FRAME.rock_slope - 0.05f, NE_TERRAIN_FRAME.rock_slope + 0.05f, slope ) );
    // 高くて平らな所は雪
    const float snow = smoothstep( NE_TERRAIN_FRAME.snow_height - 40.0f, NE_TERRAIN_FRAME.snow_height + 40.0f, world.y ) * ( 1.0f - smoothstep( 0.35f, 0.55f, slope ) );
    return lerp( color, NE_TERRAIN_FRAME.snow_color, snow );
}

// 位置だけで決まる地面の値。岩の色の倍率は色に掛けるだけなので、草地を混ぜる前後のどちらで掛けても同じ:
//   色 = lerp( 下の面の色, 草地の色, 草地の重み ) × 岩の倍率 = color + 草地の色 × meadow_tint
struct terrain_ground_texel
{
    float3 color;         // 草地でない所の色(マテリアル × 岩の色の倍率 × (1 − 草地の重み))
    float3 meadow_tint;   // 草地の色に掛ける倍率(岩の色の倍率 × 草地の重み)
    float3 normal;        // 法線(マテリアル・草地・岩を混ぜた後)
    float roughness;      // マテリアルの粗さ(草地は見る向きで変わるので、混ぜる前)
    float specular;       // 草地まで混ぜた後
    float ao;             // マテリアル × 岩の陰(草地の陰は距離で変わるので、掛ける前)
    terrain_meadow_place meadow;
    float cover[ ne::shader::terrain_max_covers ];   // 覆いの重み(遠くの森の色。terrain_apply_cover_far())
};

// world は地面の点、dpdx・dpdy は画面の x・y へ 1 ピクセル動いたときの world の変化(テクスチャの mip、法線の差の幅、細かすぎる模様を消す)。
// debug は terrain_frame::debug(描く速さを調べるために一部を切る)
terrain_ground_texel terrain_ground_texel_at( float3 world, float3 dpdx, float3 dpdy, uint debug )
{
    const float footprint = length( abs( dpdx.xz ) + abs( dpdy.xz ) );   // fwidth( world.xz ) の長さ
    const float3 n = terrain_normal( world.xz, footprint );
    // 塗り分けの値(傾き・高さ・水面・マスの塗り・覆い)は 1 回だけ読み、マテリアル・草の地面・遠くの森が共有する
    const terrain_ground_point ground = terrain_ground_point_at( world, terrain_rule_slope( world.xz ), terrain_rule_height( world, n ) );

    terrain_surface m;
    if( NE_TERRAIN_FRAME.layer_count > 0 && ( debug & ne::shader::terrain_debug_no_material ) == 0u )
    {
        m = terrain_material_surface( ground, dpdx, dpdy, n );
    }
    else
    {
        m.normal = n;
        m.albedo = terrain_color( world, n );
        m.roughness = 0.9f;
        m.ao = 1.0f;
        m.specular = 0.5f;
    }
    // 草の生える所は草の色(草の下の隙間と、草が消えた先がなじむ)。下のレイヤー(岩など)のテクスチャの凹凸は消す
    terrain_ground_texel t;
    if( ( debug & ne::shader::terrain_debug_no_meadow ) == 0u )
    {
        t.meadow = terrain_meadow_place_at( ground, 1.0f - n.y );
    }
    else
    {
        t.meadow = terrain_meadow_place_none();
    }
    const float w = t.meadow.weight;
    t.normal = normalize( lerp( m.normal, n, w ) );
    t.roughness = m.roughness;
    t.specular = lerp( m.specular, 0.3f, w );
    t.ao = m.ao;
    // 岩の色の倍率(草地の所は効かない)。法線と陰はそのまま変える
    float3 rock = float3( 1.0f, 1.0f, 1.0f );
    if( ( debug & ne::shader::terrain_debug_no_rock ) == 0u )
    {
        rock = terrain_apply_rock_look( rock, world, n, 1.0f - w );
        terrain_apply_rock_detail( t.normal, rock, t.ao, world, n, length( abs( dpdx ) + abs( dpdy ) ), 1.0f - w );   // 急な面は高さの向きの変化も数える
    }
    t.color = m.albedo * rock * ( 1.0f - w );
    t.meadow_tint = rock * w;
    const bool covers = ( debug & ne::shader::terrain_debug_no_covers ) == 0u;
    [unroll] for( uint i = 0u; i < ne::shader::terrain_max_covers; ++i )
    {
        t.cover[ i ] = covers ? ground.cover[ i ] : 0.0f;
    }
    return t;
}

// 見る向き・距離・時間で変わる部分(草原の見え方・突風・地面の絵・遠くの森の色)を足して、GBuffer の面にする。world は地面の点、
// dpdx・dpdy は terrain_ground_texel_at() と同じ
ne_surface terrain_ground_surface( terrain_ground_texel t, float3 world, float3 dpdx, float3 dpdy )
{
    const terrain_meadow_look meadow = terrain_meadow_look_of( t.meadow, world, dpdx.xz, dpdy.xz );
    const float w = t.meadow.weight;
    ne_surface s = ne_default_surface();
    s.base_color = t.color + meadow.color * t.meadow_tint;
    s.normal = t.normal;
    s.roughness = lerp( t.roughness, meadow.roughness, w );
    s.specular = t.specular;
    s.ao = t.ao * ( 1.0f - meadow.occlusion * w );
    s.base_color = terrain_apply_cover_far( s.base_color, world.xz, t.cover, distance( world, ne_view.camera_position ) );
    return s;
}

#endif
