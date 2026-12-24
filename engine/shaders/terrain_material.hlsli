// 地形のマテリアル(ne/terrain/material.h): レイヤーの重みをルール(高さ・傾き・岸からの高さ)で決め、重みの大きい 2 つのレイヤーの
// テクスチャを読んで混ぜる。terrain.hlsl が読む(先に g_frame・terrain_common.hlsli を用意する)。
#ifndef NE_TERRAIN_MATERIAL_HLSLI
#define NE_TERRAIN_MATERIAL_HLSLI

#include "ne/bindless.hlsli"
#include "ne/texture_untile.hlsli"
#include "ne/triplanar.hlsli"

#include "terrain_ground.hlsli"
#include "terrain_layer_rules.hlsli"

struct terrain_surface
{
    float3 albedo;
    float3 normal;   // ワールド空間
    float roughness;
    float ao;
    float specular;   // 反射率(レイヤーの specular を混ぜる)
};

// 水辺の濡れた地面(terrain::wet_look): 水の中と、水面から wet_height までを暗く・つやに(水面の近くほど強い)
terrain_surface terrain_apply_wet( terrain_surface s, float3 world, float water, float shore_scale )
{
    if( NE_TERRAIN_FRAME.wet_height <= 0.0f )
    {
        return s;
    }
    const float above = world.y - water;
    const float wet = 1.0f - smoothstep( 0.0f, NE_TERRAIN_FRAME.wet_height * shore_scale, above );
    s.albedo *= lerp( float3( 1.0f, 1.0f, 1.0f ), NE_TERRAIN_FRAME.wet_tint, wet );
    s.roughness = lerp( s.roughness, NE_TERRAIN_FRAME.wet_roughness, wet );
    return s;
}

// 1 つの投影(uv と、その画面の x・y の向きの変化)で読む。繰り返しが目立たないよう、4 分の 1 強の大きさの模様と混ぜる(ne/triplanar.hlsli。
// 並びのある模様(terrain_layer_regular)は混ぜない)。
// どのレイヤーを読むかはピクセルごとに違う(分岐の中)ので、ミップは変化を渡して決める(SampleGrad)
void terrain_read_at( ne::shader::terrain_material_layer layer, float2 uv, float2 duv_dx, float2 duv_dy, out float3 albedo, out float2 tangent_normal,
                      out float2 rough_ao )
{
    albedo = layer.tint;
    tangent_normal = float2( 0.0f, 0.0f );
    rough_ao = float2( layer.roughness, 1.0f );
    if( layer.albedo != ne::shader::invalid_index )
    {
        const float3 near = g_textures[ NonUniformResourceIndex( layer.albedo ) ].SampleGrad( g_anisotropic_wrap, uv, duv_dx, duv_dy ).rgb;
        albedo = layer.tint * near;
        if( ( layer.flags & ne::shader::terrain_layer_regular ) == 0u )
        {
            const float3 far =
                g_textures[ NonUniformResourceIndex( layer.albedo ) ]
                    .SampleGrad( g_anisotropic_wrap, ne_triplanar_far_uv( uv ), duv_dx * ne_triplanar_far_scale, duv_dy * ne_triplanar_far_scale )
                    .rgb;
            albedo = layer.tint * lerp( near, far, ne_triplanar_far_amount );
        }
    }
    if( layer.normal != ne::shader::invalid_index )
    {
        tangent_normal =
            ( g_textures[ NonUniformResourceIndex( layer.normal ) ].SampleGrad( g_anisotropic_wrap, uv, duv_dx, duv_dy ).rg * 2.0f - 1.0f ) * layer.normal_strength;
    }
    if( layer.orm != ne::shader::invalid_index )
    {
        const float3 orm = g_textures[ NonUniformResourceIndex( layer.orm ) ].SampleGrad( g_anisotropic_wrap, uv, duv_dx, duv_dy ).rgb;
        rough_ao = float2( orm.g, orm.r );
    }
}

// terrain_read_at を、六角形ごとに uv をずらした読み方(ne/texture_untile.hlsli)で混ぜる(繰り返しを崩す。並びのある模様はそのまま読む)
void terrain_read( ne::shader::terrain_material_layer layer, float2 uv, float2 duv_dx, float2 duv_dy, out float3 albedo, out float2 tangent_normal,
                   out float2 rough_ao )
{
    if( ( layer.flags & ne::shader::terrain_layer_regular ) != 0u )
    {
        terrain_read_at( layer, uv, duv_dx, duv_dy, albedo, tangent_normal, rough_ao );
        return;
    }
    const ne_untile_taps taps = ne_untile( uv );
    const float sum = ne_untile_used_sum( taps );
    albedo = float3( 0.0f, 0.0f, 0.0f );
    tangent_normal = float2( 0.0f, 0.0f );
    rough_ao = float2( 0.0f, 0.0f );
    for( uint i = 0u; i < 3u; ++i )
    {
        if( ne_untile_tap_used( taps, i ) )
        {
            float3 a;
            float2 t;
            float2 r;
            terrain_read_at( layer, uv + taps.offset[ i ], duv_dx, duv_dy, a, t, r );
            const float w = taps.weight[ i ] / sum;
            albedo += a * w;
            tangent_normal += t * w;
            rough_ao += r * w;
        }
    }
}

// レイヤーを読む。triplanar なら軸から投影して法線の向きで混ぜる(読むのは割合の大きい 2 方向。ne_triplanar_weights。UDN で地形の法線に足す)
terrain_surface terrain_sample_layer( ne::shader::terrain_material_layer layer, float3 world, float3 dpdx, float3 dpdy, float3 n )
{
    const float k = layer.inverse_tile;
    terrain_surface s;
    float3 albedo;
    float2 tn;
    float2 ra;
    if( ( layer.flags & ne::shader::terrain_layer_triplanar ) != 0 && n.y < 0.95f )
    {
        // 軸からの投影(ne/triplanar.hlsli。植物の triplanar と同じ。割合の小さい投影は読まない)。テクスチャの法線は投影の向きで地形の法線に足す(UDN)
        const float3 blend = ne_triplanar_weights( n );
        s.albedo = float3( 0.0f, 0.0f, 0.0f );
        float3 offset = float3( 0.0f, 0.0f, 0.0f );
        ra = float2( 0.0f, 0.0f );
        for( uint i = 0u; i < 3u; ++i )
        {
            if( blend[ i ] <= 0.0f )
            {
                continue;
            }
            const ne_triplanar_axis axis = ne_triplanar_project( i, world * k, dpdx * k, dpdy * k );
            float2 r;
            terrain_read( layer, axis.uv, axis.uv_dx, axis.uv_dy, albedo, tn, r );
            s.albedo += albedo * blend[ i ];
            offset += ( tn.x * axis.tangent + tn.y * axis.bitangent ) * blend[ i ];
            ra += r * blend[ i ];
        }
        s.normal = normalize( n + offset );
    }
    else
    {
        terrain_read( layer, world.xz * k, dpdx.xz * k, dpdy.xz * k, albedo, tn, ra );
        s.albedo = albedo;
        s.normal = normalize( n + float3( tn.x, 0.0f, tn.y ) );
    }
    s.roughness = ra.x;
    s.ao = ra.y;
    s.specular = layer.specular;
    return s;
}

terrain_surface terrain_mix_surface( terrain_surface a, terrain_surface b, float t )
{
    terrain_surface s;
    s.albedo = lerp( a.albedo, b.albedo, t );
    s.normal = normalize( lerp( a.normal, b.normal, t ) );
    s.roughness = lerp( a.roughness, b.roughness, t );
    s.ao = lerp( a.ao, b.ao, t );
    s.specular = lerp( a.specular, b.specular, t );
    return s;
}

// 覆いのレイヤーを覆いの重み amount で混ぜ、空の光(AO)を減らす(森の中の暗さ)。rules なら覆いの重みにレイヤーの決まりを掛け(水辺だけの河原など)、
// そうでなければ急な所(岩肌)を覆わない
terrain_surface terrain_apply_cover( terrain_surface s, float amount, uint layer, float occlusion, bool rules, float3 world, float3 dpdx, float3 dpdy, float3 n,
                                     float rule_slope, float rule_height, float water, float shore_scale, uint count )
{
    if( amount <= 0.0f )
    {
        return s;
    }
    if( layer > 0u && layer <= count )
    {
        const ne::shader::terrain_material_layer l = NE_TERRAIN_FRAME.layers[ layer - 1u ];
        const float limit = rules ? saturate( terrain_layer_rules( l, world, rule_height, rule_slope, water, shore_scale ) )
                                  : 1.0f - smoothstep( terrain_cover_slope_start, terrain_cover_slope_end, rule_slope );   // 岩肌は覆わない
        const float cover = smoothstep( 0.05f, 0.9f, amount ) * limit;
        if( cover > 0.0f )
        {
            s = terrain_mix_surface( s, terrain_sample_layer( l, world, dpdx, dpdy, n ), cover );
        }
    }
    s.ao *= 1.0f - occlusion * amount;
    return s;
}

// 重みの大きい 2 つのレイヤーを混ぜ、覆い 0・1 のレイヤーを覆いの重みで混ぜる。dpdx・dpdy はワールドの位置の画面の x・y の向きの変化(ddx・ddy を分岐の外で求めて渡す)。
// p は地面の点(terrain_ground_point_at。塗り分けの傾き・高さ、水面、マスの塗り、覆いの重み)
terrain_surface terrain_material_surface( terrain_ground_point p, float3 dpdx, float3 dpdy, float3 n )
{
    const float3 world = p.world;
    const uint count = min( NE_TERRAIN_FRAME.layer_count, ne::shader::terrain_max_material_layers );
    // マスごとに塗った所(道など)は、そのレイヤーだけ
    if( p.painted > 0u && p.painted <= count )
    {
        return terrain_sample_layer( NE_TERRAIN_FRAME.layers[ p.painted - 1u ], world, dpdx, dpdy, n );
    }
    // terrain_rule_slope(境目が多角形にならず、入り組む)。崖の面そのもの(周りでならすと緩く出る)は、その点の傾きも見る
    // (草の地面が消える terrain_steep_end くらいから岩になる)
    const float slope = max( p.rule_slope, 1.0f - n.y - terrain_steep_margin );
    const float water = p.water;
    const float height = p.rule_height;
    const float shore_scale = terrain_shore_scale( world.xz );   // 水辺のレイヤー・覆い・濡れが同じ値を使う
    uint first = 0;
    uint second = 0;
    float w_first = -1.0f;
    float w_second = -1.0f;
    for( uint i = 0; i < count; ++i )
    {
        float w = terrain_layer_weight( NE_TERRAIN_FRAME.layers[ i ], world, height, slope, water, shore_scale, i );
        if( i == 0 )
        {
            w = max( w, 1e-3f );   // 下地はどこでも少しある
        }
        if( w > w_first )
        {
            second = first;
            w_second = w_first;
            first = i;
            w_first = w;
        }
        else if( w > w_second )
        {
            second = i;
            w_second = w;
        }
    }
    const terrain_surface a = terrain_sample_layer( NE_TERRAIN_FRAME.layers[ first ], world, dpdx, dpdy, n );
    terrain_surface s = a;
    if( w_second > 0.0f && second != first )
    {
        const terrain_surface b = terrain_sample_layer( NE_TERRAIN_FRAME.layers[ second ], world, dpdx, dpdy, n );
        // 重みを鋭くして混ぜる
        const float pa = pow( w_first, NE_TERRAIN_FRAME.sharpness );
        const float pb = pow( w_second, NE_TERRAIN_FRAME.sharpness );
        s = terrain_mix_surface( a, b, pb / max( pa + pb, 1e-6f ) );
    }
    // 覆い(森の地面、その上に苔、河原、砂浜など。番号の順に重ねる)
    if( ( NE_TERRAIN_FRAME.debug & ne::shader::terrain_debug_no_covers ) != 0u )
    {
        return terrain_apply_wet( s, world, water, shore_scale );
    }
    const uint rules = NE_TERRAIN_FRAME.cover_rules;
    s = terrain_apply_cover( s, p.cover[ 0 ], NE_TERRAIN_FRAME.cover_layer, NE_TERRAIN_FRAME.cover_occlusion, ( rules & 1u ) != 0u, world, dpdx, dpdy, n, slope,
                             height, water, shore_scale, count );
    s = terrain_apply_cover( s, p.cover[ 1 ], NE_TERRAIN_FRAME.cover1_layer, NE_TERRAIN_FRAME.cover1_occlusion, ( rules & 2u ) != 0u, world, dpdx, dpdy, n, slope,
                             height, water, shore_scale, count );
    [unroll] for( uint i = 0u; i < ne::shader::terrain_max_covers - ne::shader::terrain_draw_covers; ++i )
    {
        const ne::shader::terrain_frame_cover c = NE_TERRAIN_FRAME.covers[ i ];
        const uint index = ne::shader::terrain_draw_covers + i;
        s = terrain_apply_cover( s, p.cover[ index ], c.layer, c.occlusion, ( rules & ( 1u << index ) ) != 0u, world, dpdx, dpdy, n, slope, height, water,
                                 shore_scale, count );
    }
    return terrain_apply_wet( s, world, water, shore_scale );
}

#endif
