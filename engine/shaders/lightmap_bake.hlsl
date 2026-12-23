// ne.lightmaps のベイク(並びは interop/lightmaps.h)。ページごとに:
//   lightmap_clear_cs   : テクセルと集計を 0 にする
//   lightmap_raster_cs  : 物の三角形をライトマップの UV でページに置き、テクセルがコピーする面の位置と法線を書く(1 スレッド 1 三角形)。
//                         中心が中のテクセル(edges = 0)の後に、かかるだけのテクセル(edges = 1。三角形の最も近い点)を、空のものだけ書く
//                         (チャートの縁のテクセルにも値を入れ、バイリニアで外の色を読まないように)
//   lightmap_relocate_cs: 物に埋まったテクセル(壁の下に入り込んだ床など)の見本の位置を、外へ出る一番近い所へずらす(ページの初めの 1 回)。
//                         面に沿う 8 つの向きに、テクセルの大きさだけレイを飛ばし、一番近くで裏面に当たればその向こうへ。
//                         捨てて周りから埋めると、壁の向こう側(日の当たる外)の値で埋まって光が漏れるため
//   lightmap_trace_cs   : パストレーシング(DXR 1.1。cs_6_5)。テクセルの法線の周りに余弦で重み付けしたレイを飛ばし、当たった面ごとに
//                         自己発光 + 太陽 × 影のレイ(次イベント推定)を足して、ディフューズ色を掛けて余弦の向きへ跳ね返る(bounces の面まで。
//                         3 つ目からはロシアンルーレット)。何にも当たらなければ空。ディフューズだけを運ぶ(当たった面のスペキュラの反射は追わない)。
//                         テクセル自身の太陽の直接光は入れない(実行時に影と一緒に足す)
//   lightmap_resolve_cs : 平均(照度 ÷ π と主な向き)。裏から当たったレイが多いテクセルは物の中として捨てる
//   lightmap_denoise_cs : À-trous(5×5 の B3 スプライン。間隔 step)。法線と位置が違うテクセルは混ぜない
//   lightmap_dilate_cs  : 値の無いテクセルを、周りの値のあるテクセルの平均で埋める(チャートの外側へ広げる)
//   lightmap_encode_cs  : 色を BC6H にする(1 スレッド 1 ブロック。ne/bc6h_encode.hlsli)
//   lightmap_pack_cs    : 向きを RGBA8 にする(BC6H の後に続けて置く。両方を読み戻す)
// 照度のボリュームのプローブ(まとまりごと):
//   irradiance_probe_clear_cs: 集計を 0 にする
//   irradiance_probe_trace_cs: プローブの位置から全方向(球に一様)に経路をたどり(ライトマップと同じ trace_path())、放射輝度を
//                              SH L1 の基底を掛けて足す。最初に裏から当たった経路を数える(物の中のプローブを見分ける)

#include "ne/bc6h_encode.hlsli"
#include "ne/environment.hlsli"
#include "ne/interop/sampling.h"
#include "ne/interop/sh.h"
#include "ne/raytracing.hlsli"

#include "bake_ray_shading.hlsli"
#include "interop/lightmaps.h"

static const uint group = ne::shader::lightmap_group_size;
static const float far_away = 1e30f;

RWByteAddressBuffer g_output : register( u0, space0 );

uint texel_count( uint page_size ) { return page_size * page_size; }

ne::shader::lightmap_texel load_texel( uint texels, uint index )
{
    return g_buffers[ texels ].Load<ne::shader::lightmap_texel>( index * sizeof( ne::shader::lightmap_texel ) );
}

ne::shader::lightmap_value load_value( uint values, uint index )
{
    return g_buffers[ values ].Load<ne::shader::lightmap_value>( index * sizeof( ne::shader::lightmap_value ) );
}

void store_value( uint index, ne::shader::lightmap_value value )
{
    g_output.Store<ne::shader::lightmap_value>( index * sizeof( ne::shader::lightmap_value ), value );
}

bool has_texel( ne::shader::lightmap_texel t ) { return t.normal.w > ne::shader::lightmap_texel_empty; }

// --------------------------------------------------------------------------------------------------------------------
// 0 にする(テクセルと集計は同じ大きさ。ルート定数の page_size だけ読む)

ConstantBuffer<ne::shader::lightmap_filter_constants> g_filter : register( b0, space0 );

[numthreads( 64, 1, 1 )]
void lightmap_clear_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x < texel_count( g_filter.page_size ) )
    {
        g_output.Store4( id.x * 32, uint4( 0, 0, 0, 0 ) );
        g_output.Store4( id.x * 32 + 16, uint4( 0, 0, 0, 0 ) );
    }
}

// --------------------------------------------------------------------------------------------------------------------
// ラスター

ConstantBuffer<ne::shader::lightmap_raster_constants> g_raster : register( b0, space0 );

float cross2( float2 a, float2 b ) { return a.x * b.y - a.y * b.x; }

// 線分 ab の上で p に最も近い点の、a からの割合
float closest_on_segment( float2 p, float2 a, float2 b )
{
    const float2 ab = b - a;
    return saturate( dot( p - a, ab ) / max( dot( ab, ab ), 1e-12f ) );
}

// 三角形(2D)の重心座標。外の点は最も近い縁の点の重心座標にし、その点までの距離を返す
float3 closest_barycentrics( float2 p, float2 p0, float2 p1, float2 p2, float area, out float distance )
{
    float3 w = float3( cross2( p1 - p, p2 - p ), cross2( p2 - p, p0 - p ), cross2( p0 - p, p1 - p ) ) / area;
    distance = 0.0f;
    if( all( w >= 0.0f ) )
    {
        return w;
    }
    const float t01 = closest_on_segment( p, p0, p1 );
    const float t12 = closest_on_segment( p, p1, p2 );
    const float t20 = closest_on_segment( p, p2, p0 );
    const float d01 = length( lerp( p0, p1, t01 ) - p );
    const float d12 = length( lerp( p1, p2, t12 ) - p );
    const float d20 = length( lerp( p2, p0, t20 ) - p );
    if( d01 <= d12 && d01 <= d20 )
    {
        distance = d01;
        return float3( 1.0f - t01, t01, 0.0f );
    }
    if( d12 <= d20 )
    {
        distance = d12;
        return float3( 0.0f, 1.0f - t12, t12 );
    }
    distance = d20;
    return float3( t20, 0.0f, 1.0f - t20 );
}

[numthreads( ne::shader::lightmap_raster_group_size, 1, 1 )]
void lightmap_raster_cs( uint3 id : SV_DispatchThreadID )
{
    const ne::shader::lightmap_target target =
        g_buffers[ g_raster.targets ].Load<ne::shader::lightmap_target>( g_raster.target * sizeof( ne::shader::lightmap_target ) );
    const uint primitive = id.x;
    if( primitive >= target.triangle_count )
    {
        return;
    }
    const uint3 index = g_buffers[ target.indices ].Load3( primitive * 12 );
    const float page = float( g_raster.page_size );
    float2 p[ 3 ];
    float3 position[ 3 ];
    float3 normal[ 3 ];
    [unroll] for( uint v = 0; v < 3; ++v )
    {
        const float2 uv = asfloat( g_buffers[ target.lightmap_uvs ].Load2( index[ v ] * 8 ) );
        p[ v ] = ( uv * target.scale_offset.xy + target.scale_offset.zw ) * page;
        position[ v ] = mul( target.world, float4( ne_load_position( g_buffers[ target.positions ], index[ v ] ), 1.0f ) );
        normal[ v ] = mul( ( float3x3 )target.normal_matrix, ne_load_vertex_attributes( g_buffers[ target.attributes ], index[ v ] ).normal );
    }
    const float area = cross2( p[ 1 ] - p[ 0 ], p[ 2 ] - p[ 0 ] );   // 符号付き(UV の向きはどちらでもよい)
    const float3 face = cross( position[ 1 ] - position[ 0 ], position[ 2 ] - position[ 0 ] );
    if( abs( area ) < 1e-6f || dot( face, face ) < 1e-20f )
    {
        return;   // つぶれた三角形
    }
    const float texel_size = sqrt( length( face ) / abs( area ) );   // ワールドの面積 ÷ テクセルの面積
    const float3 face_normal = normalize( face );

    const bool edges = g_raster.edges != 0;
    const float reach = edges ? 0.7072f : 0.0f;   // かかるテクセル: 中心から縁まで半対角線
    const int2 lo = int2( floor( min( p[ 0 ], min( p[ 1 ], p[ 2 ] ) ) - reach ) );
    const int2 hi = int2( ceil( max( p[ 0 ], max( p[ 1 ], p[ 2 ] ) ) + reach ) );
    const int2 first = max( lo, int2( 0, 0 ) );
    const int2 last = min( hi, int2( g_raster.page_size, g_raster.page_size ) - 1 );
    [loop] for( int y = first.y; y <= last.y; ++y )
    {
        [loop] for( int x = first.x; x <= last.x; ++x )
        {
            float distance;
            const float3 w = closest_barycentrics( float2( x, y ) + 0.5f, p[ 0 ], p[ 1 ], p[ 2 ], area, distance );
            if( edges ? ( distance <= 0.0f || distance > reach ) : distance > 0.0f )
            {
                continue;
            }
            const uint address = ( uint( y ) * g_raster.page_size + uint( x ) ) * sizeof( ne::shader::lightmap_texel );
            if( edges )
            {
                uint previous;
                g_output.InterlockedCompareExchange( address + 28, asuint( ne::shader::lightmap_texel_empty ), asuint( ne::shader::lightmap_texel_edge ),
                                                     previous );
                if( previous != asuint( ne::shader::lightmap_texel_empty ) )
                {
                    continue;   // 中のテクセルか、先に書いた縁
                }
            }
            const float3 n = normal[ 0 ] * w.x + normal[ 1 ] * w.y + normal[ 2 ] * w.z;
            const float3 shading = dot( n, n ) > 1e-12f ? normalize( n ) : face_normal;
            const float3 at = position[ 0 ] * w.x + position[ 1 ] * w.y + position[ 2 ] * w.z;
            g_output.Store4( address, asuint( float4( at, texel_size ) ) );
            if( edges )
            {
                g_output.Store3( address + 16, asuint( shading ) );
            }
            else
            {
                g_output.Store4( address + 16, asuint( float4( shading, ne::shader::lightmap_texel_inside ) ) );
            }
        }
    }
}

// --------------------------------------------------------------------------------------------------------------------
// 埋まったテクセルをずらす

ConstantBuffer<ne::shader::lightmap_relocate_constants> g_relocate : register( b0, space0 );

static const float relocate_lift = 0.1f;            // 面に沿うレイを面から浮かせる傾き(自分の面に当てない)
static const float relocate_beyond = 0.05f;         // 裏面の向こうへ出す距離(テクセルの大きさに対する割合)
static const float relocate_min_beyond = 0.002f;    // その最小(メートル)

[numthreads( group, group, 1 )]
void lightmap_relocate_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_relocate.page_size ) )
    {
        return;
    }
    const uint address = ( id.y * g_relocate.page_size + id.x ) * sizeof( ne::shader::lightmap_texel );
    const ne::shader::lightmap_texel texel = g_output.Load<ne::shader::lightmap_texel>( address );
    if( !has_texel( texel ) )
    {
        return;
    }
    const float3 n = texel.normal.xyz;
    const float3 origin = ne_offset_ray( texel.position.xyz, n );
    const ne::shader::sampling::tangent_basis basis = ne::shader::sampling::tangent_frame( n );
    float nearest = far_away;
    float3 exit_direction = float3( 0.0f, 0.0f, 0.0f );
    [loop] for( uint i = 0; i < ne::shader::lightmap_relocate_directions; ++i )
    {
        const float angle = 6.28318530718f * float( i ) / float( ne::shader::lightmap_relocate_directions );
        RayDesc ray;
        ray.Origin = origin;
        ray.Direction = normalize( ne::shader::sampling::from_tangent( basis, n, float3( cos( angle ), sin( angle ), relocate_lift ) ) );
        ray.TMin = 0.0f;
        ray.TMax = texel.position.w;
        const ne_ray_hit hit = ne_trace_closest( g_relocate.scene, ray, ne::shader::raytracing_mask_static );
        if( hit.hit && !hit.front_face && hit.distance < nearest )
        {
            nearest = hit.distance;
            exit_direction = ray.Direction;
        }
    }
    if( nearest < far_away )
    {
        const float beyond = max( texel.position.w * relocate_beyond, relocate_min_beyond );   // 裏面の向こう(物の外)へ少し
        g_output.Store3( address, asuint( origin + exit_direction * ( nearest + beyond ) ) );
    }
}

// --------------------------------------------------------------------------------------------------------------------
// トレース

ConstantBuffer<ne::shader::lightmap_trace_constants> g_trace : register( b0, space0 );
ConstantBuffer<ne::shader::bake_lighting> g_lighting : register( b1, space0 );

uint hash( uint x )
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// i 番目の見本([0, 1)²)。R2 列をテクセルごとにずらす(Cranley-Patterson)。経路の 1 本目の向き
float2 sample_at( uint i, uint texel )
{
    const float2 shift = float2( hash( texel * 2u + 1u ), hash( texel * 2u + 2u ) ) * ( 1.0f / 4294967296.0f );
    return frac( shift + float2( 0.7548776662f, 0.5698402910f ) * float( i ) );
}

// 経路の 2 本目からの乱数(PCG。テクセルと見本の番号で始める)
uint next_random( inout uint state )
{
    state = state * 747796405u + 2891336453u;
    const uint word = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
    return ( word >> 22u ) ^ word;
}

float random01( inout uint state ) { return float( next_random( state ) >> 8 ) * ( 1.0f / 16777216.0f ); }

static const uint roulette_from = 2;   // 3 つ目の面からロシアンルーレット

// 経路を 1 本たどった放射輝度(origin から direction へ。面は bounces まで)。最初の面に裏から当たったら back(始まりは物の中かもしれない)
float3 trace_path( ne::shader::raytracing_scene scene, uint bounces, float3 origin, float3 direction, inout uint random, out bool back )
{
    const ne::shader::bake_lighting lighting = g_lighting;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0f;
    ray.TMax = far_away;
    float3 radiance = float3( 0.0f, 0.0f, 0.0f );
    float3 throughput = float3( 1.0f, 1.0f, 1.0f );
    back = false;
    [loop] for( uint bounce = 0; bounce < bounces; ++bounce )
    {
        const ne_ray_hit hit = ne_trace_closest( scene, ray, ne::shader::raytracing_mask_static );
        if( !hit.hit )
        {
            radiance += throughput * ne_sky_radiance( lighting.environment, ray.Direction );
            break;
        }
        if( !hit.front_face )
        {
            back = bounce == 0;   // 後の面の裏は光を返さない
            break;
        }
        const ne_hit_point surface_hit = ne_hit_surface( scene, hit, ray, 0.0f, 0.05f );   // テクスチャは少しぼかして読む
        const ne_surface s = surface_hit.surface;
        radiance += throughput * ( s.emissive + bake_traced_sun_light( scene, lighting, surface_hit, -ray.Direction, ne::shader::raytracing_mask_static ) );

        // ディフューズで跳ね返る(余弦の向きに選ぶので、重みはディフューズ色だけ)
        throughput *= ne_surface_diffuse( s ) * s.ao;
        if( bounce >= roulette_from )
        {
            const float survive = saturate( max( throughput.r, max( throughput.g, throughput.b ) ) );
            if( random01( random ) >= survive )
            {
                break;
            }
            throughput /= survive;
        }
        if( all( throughput <= 0.0f ) )
        {
            break;
        }
        const float3 next = ne::shader::sampling::cosine_direction( s.normal, float2( random01( random ), random01( random ) ) );
        if( dot( next, surface_hit.geometric_normal ) <= 0.0f )
        {
            break;   // 法線マップで面の下を向いた
        }
        ray.Origin = ne_offset_ray( surface_hit.position, surface_hit.geometric_normal );
        ray.Direction = next;
    }
    return radiance;
}

[numthreads( group, group, 1 )]
void lightmap_trace_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_trace.page_size ) )
    {
        return;
    }
    const uint index = id.y * g_trace.page_size + id.x;
    const ne::shader::lightmap_texel texel = load_texel( g_trace.texels, index );
    if( !has_texel( texel ) )
    {
        return;
    }
    const float3 n = texel.normal.xyz;
    const float3 origin = ne_offset_ray( texel.position.xyz, n );
    const uint address = index * sizeof( ne::shader::lightmap_accum );
    ne::shader::lightmap_accum sum = g_output.Load<ne::shader::lightmap_accum>( address );
    [loop] for( uint i = 0; i < g_trace.samples; ++i )
    {
        const uint sample_index = g_trace.first_sample + i;
        const float3 direction = ne::shader::sampling::cosine_direction( n, sample_at( sample_index, index ) );
        uint random = hash( index ^ hash( sample_index * 0x9e3779b9u + 0x632be5abu ) );
        bool back;
        const float3 radiance = trace_path( g_trace.scene, g_trace.bounces, origin, direction, random, back );
        const float weight = ne_luminance( radiance );
        sum.radiance += float4( radiance, back ? 1.0f : 0.0f );
        sum.direction += float4( direction * weight, weight );
    }
    g_output.Store<ne::shader::lightmap_accum>( address, sum );
}

// --------------------------------------------------------------------------------------------------------------------
// 照度のボリュームのプローブ

ConstantBuffer<ne::shader::irradiance_probe_trace_constants> g_probe : register( b0, space0 );

// [0, 1)² を球の上に一様に
float3 uniform_sphere( float2 u )
{
    const float y = 1.0f - 2.0f * u.x;
    const float r = sqrt( max( 0.0f, 1.0f - y * y ) );
    const float phi = 6.28318530718f * u.y;
    return float3( r * cos( phi ), y, r * sin( phi ) );
}

[numthreads( ne::shader::irradiance_probe_group_size, 1, 1 )]
void irradiance_probe_clear_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x < g_probe.probe_count )
    {
        [unroll] for( uint i = 0; i < 4; ++i )
        {
            g_output.Store4( id.x * sizeof( ne::shader::irradiance_probe_accum ) + i * 16, uint4( 0, 0, 0, 0 ) );
        }
    }
}

[numthreads( ne::shader::irradiance_probe_group_size, 1, 1 )]
void irradiance_probe_trace_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_probe.probe_count )
    {
        return;
    }
    const float3 origin = asfloat( g_buffers[ g_probe.positions ].Load3( id.x * 16 ) );
    const uint address = id.x * sizeof( ne::shader::irradiance_probe_accum );
    ne::shader::irradiance_probe_accum sum = g_output.Load<ne::shader::irradiance_probe_accum>( address );
    [loop] for( uint i = 0; i < g_probe.samples; ++i )
    {
        const uint sample_index = g_probe.first_sample + i;
        const float3 direction = uniform_sphere( sample_at( sample_index, id.x + 0x40000000u ) );   // テクセルとは別の列のずれ
        uint random = hash( id.x ^ hash( sample_index * 0x9e3779b9u + 0x2545f491u ) );
        bool back;
        const float3 radiance = trace_path( g_probe.scene, g_probe.bounces, origin, direction, random, back );
        const float4 basis = ne::shader::sh_l1::basis_at( direction );
        sum.r += basis * radiance.x;
        sum.g += basis * radiance.y;
        sum.b += basis * radiance.z;
        sum.back.x += back ? 1.0f : 0.0f;
    }
    g_output.Store<ne::shader::irradiance_probe_accum>( address, sum );
}

// --------------------------------------------------------------------------------------------------------------------
// 平均・ノイズ除去・隙間を埋める・詰める

// 法線 n でベイクした向きの half Lambert(実行時に同じ法線なら色がそのまま出る)
float half_lambert( float3 n, float3 direction ) { return 0.5f * dot( n, direction ) + 0.5f; }

bool in_page( int2 p ) { return all( p >= 0 ) && all( p < int( g_filter.page_size ) ); }
uint index_of( int2 p ) { return uint( p.y ) * g_filter.page_size + uint( p.x ); }

[numthreads( group, group, 1 )]
void lightmap_resolve_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_filter.page_size ) )
    {
        return;
    }
    const uint index = index_of( int2( id.xy ) );
    const ne::shader::lightmap_texel texel = load_texel( g_filter.texels, index );
    const ne::shader::lightmap_accum sum =
        g_buffers[ g_filter.source ].Load<ne::shader::lightmap_accum>( index * sizeof( ne::shader::lightmap_accum ) );
    ne::shader::lightmap_value value = ( ne::shader::lightmap_value )0;
    const float count = max( g_filter.sample_count, 1.0f );
    if( has_texel( texel ) && sum.radiance.w <= g_filter.inside_ratio * count )
    {
        const float3 direction = sum.direction.xyz / max( sum.direction.w, 1e-8f );   // 長さは向きの偏り(0〜1)
        value.color = float4( sum.radiance.rgb / count, 1.0f );
        value.direction = float4( direction, half_lambert( texel.normal.xyz, direction ) );
    }
    store_value( index, value );
}

[numthreads( group, group, 1 )]
void lightmap_denoise_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_filter.page_size ) )
    {
        return;
    }
    const int2 center = int2( id.xy );
    const uint index = index_of( center );
    const ne::shader::lightmap_value value = load_value( g_filter.source, index );
    const ne::shader::lightmap_texel texel = load_texel( g_filter.texels, index );
    if( value.color.w <= 0.0f )
    {
        store_value( index, value );
        return;
    }
    static const float kernel[ 5 ] = { 1.0f / 16.0f, 1.0f / 4.0f, 3.0f / 8.0f, 1.0f / 4.0f, 1.0f / 16.0f };
    const float3 n = texel.normal.xyz;
    const float3 p = texel.position.xyz;
    const float sigma = texel.position.w * float( g_filter.step ) * 2.0f;   // 混ぜるワールドの距離
    float4 color = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    float3 direction = float3( 0.0f, 0.0f, 0.0f );
    [unroll] for( int y = -2; y <= 2; ++y )
    {
        [unroll] for( int x = -2; x <= 2; ++x )
        {
            const int2 q = center + int2( x, y ) * int( g_filter.step );
            if( !in_page( q ) )
            {
                continue;
            }
            const uint qi = index_of( q );
            const ne::shader::lightmap_value other = load_value( g_filter.source, qi );
            if( other.color.w <= 0.0f )
            {
                continue;
            }
            const ne::shader::lightmap_texel t = load_texel( g_filter.texels, qi );
            const float3 d = t.position.xyz - p;
            const float plane = abs( dot( d, n ) );
            const float weight = kernel[ x + 2 ] * kernel[ y + 2 ] * pow( saturate( dot( n, t.normal.xyz ) ), 32.0f ) *
                                 exp( -dot( d, d ) / max( 2.0f * sigma * sigma, 1e-12f ) - plane / max( texel.position.w, 1e-6f ) );
            color += float4( other.color.rgb, 1.0f ) * weight;
            direction += other.direction.xyz * weight;
        }
    }
    ne::shader::lightmap_value filtered = value;
    if( color.w > 1e-8f )
    {
        filtered.color.rgb = color.rgb / color.w;
        const float3 averaged = direction / color.w;
        filtered.direction = float4( averaged, half_lambert( n, averaged ) );
    }
    store_value( index, filtered );
}

[numthreads( group, group, 1 )]
void lightmap_dilate_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_filter.page_size ) )
    {
        return;
    }
    const int2 center = int2( id.xy );
    const uint index = index_of( center );
    const ne::shader::lightmap_value value = load_value( g_filter.source, index );
    if( value.color.w > 0.0f )
    {
        store_value( index, value );
        return;
    }
    ne::shader::lightmap_value sum = ( ne::shader::lightmap_value )0;
    float count = 0.0f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            const int2 q = center + int2( x, y );
            if( ( x == 0 && y == 0 ) || !in_page( q ) )
            {
                continue;
            }
            const ne::shader::lightmap_value other = load_value( g_filter.source, index_of( q ) );
            if( other.color.w > 0.0f )
            {
                sum.color += other.color;
                sum.direction += other.direction;
                count += 1.0f;
            }
        }
    }
    if( count > 0.0f )
    {
        sum.color /= count;
        sum.direction /= count;
        sum.color.w = 1.0f;
    }
    store_value( index, sum );
}

[numthreads( group, group, 1 )]
void lightmap_pack_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_filter.page_size ) )
    {
        return;
    }
    const uint index = index_of( int2( id.xy ) );
    const ne::shader::lightmap_value value = load_value( g_filter.source, index );
    const float4 direction = saturate( float4( value.direction.xyz * 0.5f + 0.5f, value.direction.w ) );
    const uint4 bytes = uint4( round( direction * 255.0f ) );
    g_output.Store( ne::shader::lightmap_color_bytes( g_filter.page_size ) + index * 4, bytes.x | ( bytes.y << 8 ) | ( bytes.z << 16 ) | ( bytes.w << 24 ) );
}

[numthreads( group, group, 1 )]
void lightmap_encode_cs( uint3 id : SV_DispatchThreadID )
{
    const uint blocks = g_filter.page_size / 4;
    if( any( id.xy >= blocks ) )
    {
        return;
    }
    float3 texels[ 16 ];
    [unroll] for( uint i = 0; i < 16; ++i )
    {
        const int2 p = int2( id.xy * 4 + uint2( i % 4, i / 4 ) );
        texels[ i ] = load_value( g_filter.source, index_of( p ) ).color.rgb;   // 範囲は bc6h_encode_block() が収める
    }
    g_output.Store4( ( id.y * blocks + id.x ) * 16, bc6h_encode_block( texels, true ) );
}
