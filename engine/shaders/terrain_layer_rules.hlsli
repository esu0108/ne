// 地形のマテリアルのレイヤーの重み(高さ・傾き・水辺の決まりと、境目の揺らし)。ほかに何も読まない(NE_TERRAIN_FRAME だけ)ので、
// 地形の描画(terrain_material.hlsli)と、水面の反射で当たった地面の色(terrain_water_reflections.hlsl)が共有する
#ifndef NE_TERRAIN_LAYER_RULES_HLSLI
#define NE_TERRAIN_LAYER_RULES_HLSLI

// 範囲 [lo, hi] の外へ blend の幅で 0 へ下がる
float terrain_window( float x, float lo, float hi, float blend )
{
    return saturate( ( x - lo ) / blend + 1.0f ) * saturate( ( hi - x ) / blend + 1.0f );
}

// 値ノイズ(境目を揺らす。−1〜1)
float terrain_hash( float2 p )
{
    return frac( sin( dot( p, float2( 127.1f, 311.7f ) ) ) * 43758.5453f );
}

float terrain_value_noise( float2 p )
{
    const float2 i = floor( p );
    const float2 f = p - i;
    const float2 u = f * f * ( 3.0f - 2.0f * f );
    const float a = terrain_hash( i );
    const float b = terrain_hash( i + float2( 1.0f, 0.0f ) );
    const float c = terrain_hash( i + float2( 0.0f, 1.0f ) );
    const float d = terrain_hash( i + float2( 1.0f, 1.0f ) );
    return lerp( lerp( a, b, u.x ), lerp( c, d, u.x ), u.y ) * 2.0f - 1.0f;
}

// 水辺のレイヤーの shore_height に掛ける倍率(1 ± shore_noise。7 m と 2.6 m の模様。どのレイヤーも同じ模様)。
// terrain_value_noise は −1〜1 なのでそのまま掛ける(shore_noise が 1 未満なら、倍率は負にならない)
float terrain_shore_scale( float2 xz )
{
    if( NE_TERRAIN_FRAME.shore_noise <= 0.0f )
    {
        return 1.0f;
    }
    const float n = terrain_value_noise( xz / 7.0f + 31.7f ) * 0.65f + terrain_value_noise( xz / 2.6f + 8.3f ) * 0.35f;
    return 1.0f + NE_TERRAIN_FRAME.shore_noise * n;
}

// レイヤーの決まり(高さ・傾き・水辺)だけの重み(0〜1)。height は塗り分けに使う高さ(terrain_rule_height)、shore_scale はその点の
// terrain_shore_scale(ピクセルごとに 1 回求めて、どのレイヤーにも渡す)
float terrain_layer_rules( ne::shader::terrain_material_layer layer, float3 world, float height, float slope, float water, float shore_scale )
{
    float w = terrain_window( height, layer.height_min, layer.height_max, layer.height_blend ) *
              terrain_window( slope, layer.slope_min, layer.slope_max, layer.slope_blend );
    if( layer.shore_height >= 0.0f )
    {
        // 描く水面からの高さが shore_height まで(水から遠い所の描く水面は地面の shore_settings::max_depth 下なので届かない)。
        // 高さは場所ごとに揺らす(terrain_shore_scale。帯の幅が不ぞろいになる)
        const float above = world.y - water;
        const float height = layer.shore_height * shore_scale;
        w *= 1.0f - smoothstep( height * 0.5f, height, above );
    }
    return w;
}

float terrain_layer_weight( ne::shader::terrain_material_layer layer, float3 world, float height, float slope, float water, float shore_scale, uint index )
{
    float w = terrain_layer_rules( layer, world, height, slope, water, shore_scale );
    // 大きな模様で揺らす(レイヤーごとに違う模様)
    const float2 p = world.xz / NE_TERRAIN_FRAME.variation_scale + float2( float( index ) * 17.3f, float( index ) * 5.9f );
    const float n = terrain_value_noise( p ) * 0.65f + terrain_value_noise( p * 2.7f ) * 0.35f;
    // まだら(patches): 9 m の模様の所だけに出す(傾きの決まりだけだと、どの丘も同じ幅の帯で取り巻く)
    if( layer.patches > 0.0f )
    {
        const float2 q = world.xz / 9.0f + float2( float( index ) * 3.1f, float( index ) * 7.7f );
        const float m = ( terrain_value_noise( q ) * 0.6f + terrain_value_noise( q * 2.3f + 5.2f ) * 0.4f ) * 0.5f + 0.5f;   // 0〜1
        w *= lerp( 1.0f, smoothstep( 0.42f, 0.58f, m ), layer.patches );
    }
    return max( w * layer.strength * ( 1.0f + NE_TERRAIN_FRAME.variation * n ), 0.0f );
}

#endif
