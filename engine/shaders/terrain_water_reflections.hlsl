// 水面の反射(ne.terrain_water の reflections。説明は interop/water_reflections.h、組み立ては engine/src/terrain/water_reflections.cpp)。
// - terrain_water_reflection_trace_cs: 半分の解像度の水面のピクセルごとに、平らな鏡の反射を求める。画面内 → 地形の高さ → 外れ(空)
// - terrain_water_reflection_temporal_cs: 鏡の向こうの点で前のフレームから読み、近くの値の範囲に抑えて混ぜる

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/environment.hlsli"
#include "ne/view.hlsli"

#include "ne/interop/screen_trace.h"
#include "interop/water_reflections.h"

// ---- トレース ----

ConstantBuffer<ne::shader::water_reflection_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );
RWTexture2D<float> g_out_distance : register( u1, space0 );

#define NE_TERRAIN_FRAME g_frame.terrain
#include "terrain_layer_rules.hlsli"

static const float screen_edge = 0.05f;                   // 画面の端のこの幅(UV)で、画面内の当たりを弱める
static const float screen_thickness_per_meter = 0.02f;    // 画面内で当たったとみなす厚み: 距離 1 m あたり
static const uint march_steps = 256;                      // 地形をたどる回数の上限(飛ばすノードと、高さと比べる回数の合計)

// march() が読む深度の段(level 0 = scene_depth、level k = ピラミッドの mip k − 1)
struct water_depth_levels
{
    bool give_up() { return false; }

    float load( int level, float2 cell )
    {
        if( level == 0 )
        {
            return g_textures[ g_frame.depth ].Load( int3( int2( cell ), 0 ) ).r;
        }
        return g_textures[ g_frame.pyramid ].Load( int3( int2( cell ), level - 1 ) ).r;
    }
};

// 半分の解像度の uv の水面の点。反射と時間方向の結果は、ジッターなしの画面のレイで持つ
// (ジッターありのレイで求めて、前のフレームの結果をジッターなしの行列で読むと、毎フレーム前のジッターの分ずれ、それが積み重なって像が震える)。
// 水面の深度はジッターありで描いたので、深度から戻した点の高さの水平な面と、ジッターなしのレイが交わる所にする(水面は平ら)
float3 water_reflection_origin( float2 uv, float depth )
{
    const float3 sampled = ne_view_position( uv, ne_view.near_plane / depth );
    const float3 ray = ne_unjittered_view_ray( uv );
    const float drop = sampled.y - ne_view.camera_position.y;
    if( ray.y * drop <= 0.0f )
    {
        return sampled;   // レイが水平な面へ向かわない(水面より下のカメラや、地平線)
    }
    return ne_view.camera_position + ray * ( drop / ray.y );
}

// ワールドの位置の画面の位置(u, v, reversed-Z の深度)。描いたときと同じジッターありの行列
float3 water_screen_position( float3 world )
{
    const float4 clip = mul( ne_view.view_projection, float4( world, 1.0f ) );
    return float3( ne_ndc_to_uv( clip.xy / clip.w ), clip.z / clip.w );
}

struct water_hit
{
    float  coverage;   // 当たった割合(0 なら外れ)
    float3 radiance;
    float  distance;   // 水面から当たった所まで(メートル)
};

water_hit no_hit()
{
    water_hit h;
    h.coverage = 0.0f;
    h.radiance = float3( 0.0f, 0.0f, 0.0f );
    h.distance = ne::shader::water_reflection_miss;
    return h;
}

// 画面内: 水を描く前の深度を階層でたどり、当たった所の色(ライティング済みの scene_color)を使う
water_hit trace_screen( float3 origin, float3 direction, float view_depth )
{
    // 向きを作る 2 点目は、カメラの後ろへ出ないように(近づく向きは前方向の距離の半分まで)
    const float toward = dot( direction, ne_view.camera_forward );
    const float span = toward < 0.0f ? 0.5f * view_depth / -toward : view_depth;
    const float3 start = water_screen_position( origin );
    const float3 end = water_screen_position( origin + direction * span );
    const float2 size = float2( g_frame.full_width, g_frame.full_height );
    water_depth_levels levels;
    const ne::shader::screen_trace::march_hit marched =
        ne::shader::screen_trace::march( levels, start, end - start, size, int( g_frame.pyramid_levels ), g_frame.steps );
    if( !marched.hit )
    {
        return no_hit();
    }
    const int2 pixel = min( int2( marched.position.xy * size ), int2( g_frame.full_width, g_frame.full_height ) - 1 );
    const float depth = g_textures[ g_frame.depth ].Load( int3( pixel, 0 ) ).r;
    if( depth <= 0.0f )
    {
        return no_hit();   // 空
    }
    // 止まった所と、そのピクセルの面の距離で厚みを確かめる
    const float surface_depth = ne_view.near_plane / depth;
    const float3 surface = ne_view_position( ( float2( pixel ) + 0.5f ) / size, surface_depth );
    const float3 stopped = ne_view_position( marched.position.xy, ne_view.near_plane / max( marched.position.z, 1e-7f ) );
    const float thickness = max( g_frame.thickness, surface_depth * screen_thickness_per_meter );
    water_hit h;
    h.coverage = ne::shader::screen_trace::hit_confidence( length( stopped - surface ), thickness, marched.position.xy, screen_edge );
    h.radiance = g_textures[ g_frame.color ].Load( int3( pixel, 0 ) ).rgb;
    h.distance = length( surface - origin );
    return h;
}

// ---- 地形の高さ ----

// xz を受け持つ層(内側から、範囲の中で穴の外の最初の層)。無ければ −1
int layer_at( float2 xz )
{
    for( uint i = 0; i < g_frame.layer_count; ++i )
    {
        const ne::shader::water_reflection_layer l = g_frame.layers[ i ];
        const float2 lo = l.origin;
        const float2 hi = l.origin + float2( l.samples_x - 1u, l.samples_z - 1u ) * l.spacing;
        if( any( xz < lo ) || any( xz > hi ) )
        {
            continue;
        }
        const bool hole = all( l.hole_min < l.hole_max ) && all( xz > l.hole_min ) && all( xz < l.hole_max );
        if( !hole )
        {
            return int( i );
        }
    }
    return -1;
}

float layer_ground( ne::shader::water_reflection_layer l, int2 p )
{
    p = clamp( p, int2( 0, 0 ), int2( l.samples_x, l.samples_z ) - 1 );
    return asfloat( g_buffers[ l.heights ].Load( ( uint( p.y ) * l.samples_x + uint( p.x ) ) * 8u ) );
}

// 層の地面の高さ(サンプルの間は双線形)
float layer_height( ne::shader::water_reflection_layer l, float2 xz )
{
    const float2 s = ( xz - l.origin ) / l.spacing;
    const float2 base = floor( s );
    const float2 f = s - base;
    const int2 p = int2( base );
    return lerp( lerp( layer_ground( l, p ), layer_ground( l, p + int2( 1, 0 ) ), f.x ),
                 lerp( layer_ground( l, p + int2( 0, 1 ) ), layer_ground( l, p + int2( 1, 1 ) ), f.x ), f.y );
}

uint cell_byte( ne::shader::water_reflection_layer l, uint buffer, int2 c )
{
    if( c.x < 0 || c.y < 0 || c.x >= int( l.cells_x ) || c.y >= int( l.cells_z ) )
    {
        return 0u;
    }
    const uint pitch = ( l.cells_x + 3u ) & ~3u;   // 行は 4 バイトの倍数
    const uint offset = uint( c.y ) * pitch + uint( c.x );
    const uint word = g_buffers[ buffer ].Load( offset & ~3u );
    return ( word >> ( ( offset & 3u ) * 8u ) ) & 0xFFu;
}

// 層の覆い(0〜1。マスの中心の間は双線形。バッファが無ければ 0)
float layer_cover( ne::shader::water_reflection_layer l, uint buffer, float2 xz )
{
    if( buffer == ne::shader::invalid_index || l.cells_x == 0u )
    {
        return 0.0f;
    }
    const float2 p = ( xz - l.cell_origin ) / l.cell_size - 0.5f;
    const int2 c = int2( floor( p ) );
    const float2 f = p - float2( c );
    const float a = float( cell_byte( l, buffer, c ) );
    const float b = float( cell_byte( l, buffer, c + int2( 1, 0 ) ) );
    const float d = float( cell_byte( l, buffer, c + int2( 0, 1 ) ) );
    const float e = float( cell_byte( l, buffer, c + int2( 1, 1 ) ) );
    return lerp( lerp( a, b, f.x ), lerp( d, e, f.x ), f.y ) / 255.0f;
}

uint layer_cover_buffer( ne::shader::water_reflection_layer l, uint index ) { return l.covers[ index / 4u ][ index % 4u ]; }

// 地形をたどる(interop/height_trace.h)ときに読む高さ
struct water_height_field
{
    int layer_at( float2 xz ) { return ::layer_at( xz ); }

    ne::shader::height_trace::area layer( int id )
    {
        const ne::shader::water_reflection_layer l = g_frame.layers[ id ];
        ne::shader::height_trace::area a;
        a.low = l.origin;
        a.high = l.origin + float2( l.samples_x - 1u, l.samples_z - 1u ) * l.spacing;
        a.hole_min = l.hole_min;
        a.hole_max = l.hole_max;
        a.spacing = l.spacing;
        a.levels = l.levels;
        return a;
    }

    // ノードの一番高い所(森のある所を区別せず、樹冠の高さを足す)
    float top( int id, uint level, uint2 node )
    {
        const ne::shader::water_reflection_layer l = g_frame.layers[ id ];
        const uint tiles_x = ( l.samples_x - 1u + ne::shader::height_trace::tile_cells - 1u ) / ne::shader::height_trace::tile_cells;
        const uint index = l.first_tops[ level / 4u ][ level % 4u ] + node.y * ne::shader::height_trace::node_count( tiles_x, level ) + node.x;
        return asfloat( g_buffers[ l.tops ].Load( index * 4u ) ) + ( l.canopy != ne::shader::invalid_index ? g_frame.canopy_height : 0.0f );
    }

    // 当たる面の高さ: 地面 + 森の密度 × 樹冠の高さ
    float height( int id, float2 xz )
    {
        const ne::shader::water_reflection_layer l = g_frame.layers[ id ];
        float h = layer_height( l, xz );
        if( l.canopy != ne::shader::invalid_index )
        {
            h += layer_cover( l, l.canopy, xz ) * g_frame.canopy_height;
        }
        return h;
    }
};

// レイヤーの平均の色(テクスチャの一番小さい mip × tint)
float3 layer_average_albedo( ne::shader::terrain_material_layer layer )
{
    if( layer.albedo == ne::shader::invalid_index )
    {
        return layer.tint;
    }
    return layer.tint * g_textures[ NonUniformResourceIndex( layer.albedo ) ].SampleLevel( g_linear_wrap, float2( 0.5f, 0.5f ), 16.0f ).rgb;
}

// 当たった地面の色(遠景の色): マテリアルのレイヤーの決まりで混ぜた平均の色に、覆い(レイヤーと遠くの色)を重ねる。樹冠に当たったら森の遠くの色
float3 ground_albedo( ne::shader::water_reflection_layer l, float3 world, float3 n, bool canopy )
{
    const float slope = 1.0f - n.y;
    float3 albedo = g_frame.terrain.grass_color;
    if( g_frame.terrain.layer_count > 0u )
    {
        float3 sum = float3( 0.0f, 0.0f, 0.0f );
        float weights = 0.0f;
        for( uint i = 0; i < g_frame.terrain.layer_count; ++i )
        {
            const ne::shader::terrain_material_layer layer = g_frame.terrain.layers[ i ];
            const float w = terrain_layer_weight( layer, world, world.y, slope, -1.0e30f, 1.0f, i );   // 水辺の決まりは見ない(遠景)
            if( w > 0.0f )
            {
                sum += layer_average_albedo( layer ) * w;
                weights += w;
            }
        }
        if( weights > 0.0f )
        {
            albedo = sum / weights;
        }
    }
    for( uint c = 0; c < ne::shader::terrain_max_covers; ++c )
    {
        const uint buffer = layer_cover_buffer( l, c );
        const float value = layer_cover( l, buffer, world.xz );
        if( value <= 0.0f )
        {
            continue;
        }
        uint layer = g_frame.terrain.cover_layer;   // 覆い 0・1 はフレームの値、2 からは covers(レイヤーの番号 + 1。0 なら混ぜない)
        if( c == 1u )
        {
            layer = g_frame.terrain.cover1_layer;
        }
        else if( c >= ne::shader::terrain_draw_covers )
        {
            layer = g_frame.terrain.covers[ c - ne::shader::terrain_draw_covers ].layer;
        }
        if( layer != 0u && slope < 0.38f )   // 岩肌は覆わない(ne.terrain と同じ)
        {
            albedo = lerp( albedo, layer_average_albedo( g_frame.terrain.layers[ layer - 1u ] ), value );
        }
        const ne::shader::terrain_cover_far far = g_frame.terrain.cover_far[ c ];
        albedo = lerp( albedo, far.color, value * far.amount );
    }
    if( canopy && g_frame.canopy_cover < ne::shader::terrain_max_covers )
    {
        albedo = g_frame.terrain.cover_far[ g_frame.canopy_cover ].color;
    }
    return albedo;
}

// 当たった地面が返す光(拡散: 太陽 + 空の光。影は見ない)
float3 ground_radiance( ne::shader::water_reflection_layer l, float3 world, bool canopy )
{
    const float e = l.spacing;
    const float3 n = canopy ? float3( 0.0f, 1.0f, 0.0f )
                            : normalize( float3( layer_height( l, world.xz - float2( e, 0.0f ) ) - layer_height( l, world.xz + float2( e, 0.0f ) ), 2.0f * e,
                                                 layer_height( l, world.xz - float2( 0.0f, e ) ) - layer_height( l, world.xz + float2( 0.0f, e ) ) ) );
    const float3 albedo = ground_albedo( l, world, n, canopy );
    const ne::shader::environment_light environment = ne_read_environment( g_frame.environment );
    const float3 irradiance = g_frame.sun_illuminance * saturate( dot( n, g_frame.sun_direction ) ) + ne_ambient_irradiance( environment, n );
    return albedo / ne_pi * irradiance;
}

// 地形の高さをたどる(上へ向かうレイだけ。地形と樹冠の一番高い所より上へ出たら外れ)
water_hit trace_terrain( float3 origin, float3 direction )
{
    if( g_frame.layer_count == 0u || direction.y <= 0.0f )
    {
        return no_hit();
    }
    water_height_field field;
    const ne::shader::height_trace::height_hit found =
        ne::shader::height_trace::march( field, origin, direction, g_frame.distance, g_frame.top, march_steps );
    if( !found.hit )
    {
        return no_hit();
    }
    const float3 hit = origin + direction * found.t;
    const ne::shader::water_reflection_layer l = g_frame.layers[ found.layer ];
    const bool canopy = l.canopy != ne::shader::invalid_index && hit.y > layer_height( l, hit.xz ) + 0.5f;
    water_hit h;
    h.coverage = 1.0f;
    h.radiance = ground_radiance( l, hit, canopy );
    h.distance = found.t;
    return h;
}

[numthreads( ne::shader::water_reflection_group, ne::shader::water_reflection_group, 1 )]
void terrain_water_reflection_trace_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_frame.width || id.y >= g_frame.height )
    {
        return;
    }
    const float depth = g_textures[ g_frame.guide ].Load( int3( id.xy, 0 ) ).r;
    if( depth <= 0.0f )
    {
        g_out[ id.xy ] = float4( 0.0f, 0.0f, 0.0f, 0.0f );   // 水面が無い
        g_out_distance[ id.xy ] = ne::shader::water_reflection_miss;
        return;
    }
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_frame.width, g_frame.height );
    const float3 origin = water_reflection_origin( uv, depth );
    const float view_depth = dot( origin - ne_view.camera_position, ne_view.camera_forward );
    const float3 v = normalize( ne_view.camera_position - origin );
    float3 direction = reflect( -v, float3( 0.0f, 1.0f, 0.0f ) );
    direction.y = max( direction.y, 0.02f );   // 地平線より下を向いた反射は地平線へ寄せる(水面のシェーダーと同じ)
    direction = normalize( direction );

    const water_hit screen = trace_screen( origin + float3( 0.0f, 0.05f, 0.0f ), direction, view_depth );
    float3 radiance = screen.radiance * screen.coverage;
    float coverage = screen.coverage;
    float distance = screen.coverage > 0.0f ? screen.distance : ne::shader::water_reflection_miss;
    if( screen.coverage < 1.0f )
    {
        const water_hit terrain = trace_terrain( origin, direction );
        const float rest = ( 1.0f - screen.coverage ) * terrain.coverage;
        radiance += terrain.radiance * rest;
        coverage += rest;
        distance = screen.coverage >= 0.5f || terrain.coverage <= 0.0f ? distance : terrain.distance;
    }
    g_out[ id.xy ] = float4( radiance, coverage );
    g_out_distance[ id.xy ] = distance;
}

// ---- 時間方向 ----

ConstantBuffer<ne::shader::water_reflection_temporal_constants> g_temporal : register( b0, space0 );

[numthreads( ne::shader::water_reflection_group, ne::shader::water_reflection_group, 1 )]
void terrain_water_reflection_temporal_cs( uint3 id : SV_DispatchThreadID )
{
    const uint2 size = uint2( g_temporal.width, g_temporal.height );
    if( any( id.xy >= size ) )
    {
        return;
    }
    const float4 current = g_textures[ g_temporal.current ].Load( int3( id.xy, 0 ) );
    const float depth = g_textures[ g_temporal.guide ].Load( int3( id.xy, 0 ) ).r;
    if( g_temporal.history == ne::shader::invalid_index || depth <= 0.0f )
    {
        g_out[ id.xy ] = current;
        return;
    }
    // 鏡の向こうの点(水面の点から、視線の先へ当たった距離だけ)の、前のフレームの画面の位置
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( size );
    const float3 origin = water_reflection_origin( uv, depth );   // ジッターなし(前のフレームの行列もジッターなし)
    const float distance = min( g_textures[ g_temporal.distance ].Load( int3( id.xy, 0 ) ).r, ne::shader::water_reflection_miss );
    const float3 beyond = origin + normalize( origin - ne_view.camera_position ) * distance;
    const float4 clip = mul( ne_view.previous_view_projection, float4( beyond, 1.0f ) );
    const float2 previous = ne_ndc_to_uv( clip.xy / clip.w );
    if( clip.w <= 0.0f || any( previous < 0.0f ) || any( previous > 1.0f ) )
    {
        g_out[ id.xy ] = current;
        return;
    }
    // 近くの値の範囲(3x3)に抑えてから混ぜる(残像を消す)
    float4 low = current;
    float4 high = current;
    [unroll] for( int dz = -1; dz <= 1; ++dz )
    {
        [unroll] for( int dx = -1; dx <= 1; ++dx )
        {
            const int2 p = clamp( int2( id.xy ) + int2( dx, dz ), int2( 0, 0 ), int2( size ) - 1 );
            const float4 near = g_textures[ g_temporal.current ].Load( int3( p, 0 ) );
            low = min( low, near );
            high = max( high, near );
        }
    }
    const float4 history = clamp( g_textures[ g_temporal.history ].SampleLevel( g_linear_clamp, previous, 0.0f ), low, high );
    g_out[ id.xy ] = lerp( history, current, g_temporal.blend );
}
