// ne.gtao: Ground Truth Ambient Occlusion(Jimenez et al. 2016)。実装は XeGTAO(Intel、MIT ライセンス)を参考に、
// エンジンの規約(共通のルートシグネチャ、バインドレス)で書き直したもの。compute の3段:
//   1. gtao_prefilter_cs: 深度(reversed-Z、遠方無限)→ ビュー空間の距離(R32F)と、その mip 5 段
//   2. gtao_main_cs:      AO の計算(スライス × ステップの水平線の探索)と、ノイズ除去用のエッジ
//   3. gtao_denoise_cs:   エッジを考慮した空間方向のノイズ除去(何回か繰り返す)
//
// ビュー空間は XeGTAO と同じく、x 右・y 上・z 前(正の距離)の左手系。エンジンのビュー空間(右手系、-Z が前)の
// 法線は z の符号を反転して使う。

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/view.hlsli"

#include "interop/gtao.h"

static const float ne_half_pi = 1.5707963267948966f;
static const float gtao_max_depth = 1.0e6f;   // 何も描かれていない所(reversed-Z の深度 0)

ConstantBuffer<ne::shader::gtao_constants> g_gtao : register( b0, space0 );
ConstantBuffer<ne::shader::gtao_frame> g_frame : register( b1, space0 );

// ---------------------------------------------------------------------------------------------
// 1. 深度の前処理
// ---------------------------------------------------------------------------------------------

RWTexture2D<float> g_out_depth0 : register( u0, space0 );
RWTexture2D<float> g_out_depth1 : register( u1, space0 );
RWTexture2D<float> g_out_depth2 : register( u2, space0 );
RWTexture2D<float> g_out_depth3 : register( u3, space0 );
RWTexture2D<float> g_out_depth4 : register( u4, space0 );

groupshared float g_scratch[ ne::shader::gtao_group_size ][ ne::shader::gtao_group_size ];

float gtao_view_depth( float device_depth )
{
    // perspective_reversed_z(遠方無限): device_depth = near / z
    return device_depth > 0.0f ? min( ne_view.near_plane / device_depth, gtao_max_depth ) : gtao_max_depth;
}

// 4 つの深度から、手前のもの(遮蔽物になりやすいもの)を重く見て1つにする(XeGTAO の DepthMIPFilter)
float gtao_depth_mip_filter( float d0, float d1, float d2, float d3 )
{
    const float max_depth = max( max( d0, d1 ), max( d2, d3 ) );
    const float depth_range_scale = 0.75f;
    const float radius = depth_range_scale * g_frame.effect_radius * g_frame.radius_multiplier;
    const float falloff_range = g_frame.effect_falloff_range * radius;
    const float falloff_from = radius * ( 1.0f - g_frame.effect_falloff_range );
    const float falloff_mul = -1.0f / falloff_range;
    const float falloff_add = falloff_from / falloff_range + 1.0f;
    const float w0 = saturate( ( max_depth - d0 ) * falloff_mul + falloff_add );
    const float w1 = saturate( ( max_depth - d1 ) * falloff_mul + falloff_add );
    const float w2 = saturate( ( max_depth - d2 ) * falloff_mul + falloff_add );
    const float w3 = saturate( ( max_depth - d3 ) * falloff_mul + falloff_add );
    const float sum = w0 + w1 + w2 + w3;
    return ( w0 * d0 + w1 * d1 + w2 * d2 + w3 * d3 ) / max( sum, 1e-5f );
}

// 1グループ(8x8)が mip 0 の 16x16 を受け持つ
[numthreads( ne::shader::gtao_group_size, ne::shader::gtao_group_size, 1 )]
void gtao_prefilter_cs( uint2 group : SV_GroupID, uint2 thread : SV_GroupThreadID )
{
    Texture2D depth = g_textures[ g_gtao.depth ];
    const int2 limit = int2( g_gtao.width, g_gtao.height ) - 1;
    const int2 base = int2( group * ne::shader::gtao_prefilter_tile + thread * 2 );

    const float d0 = gtao_view_depth( depth.Load( int3( min( base + int2( 0, 0 ), limit ), 0 ) ).r );
    const float d1 = gtao_view_depth( depth.Load( int3( min( base + int2( 1, 0 ), limit ), 0 ) ).r );
    const float d2 = gtao_view_depth( depth.Load( int3( min( base + int2( 0, 1 ), limit ), 0 ) ).r );
    const float d3 = gtao_view_depth( depth.Load( int3( min( base + int2( 1, 1 ), limit ), 0 ) ).r );
    // 範囲外への書き込みは捨てられる
    g_out_depth0[ base + int2( 0, 0 ) ] = d0;
    g_out_depth0[ base + int2( 1, 0 ) ] = d1;
    g_out_depth0[ base + int2( 0, 1 ) ] = d2;
    g_out_depth0[ base + int2( 1, 1 ) ] = d3;

    const float m1 = gtao_depth_mip_filter( d0, d1, d2, d3 );
    g_out_depth1[ group * 8 + thread ] = m1;
    g_scratch[ thread.x ][ thread.y ] = m1;
    GroupMemoryBarrierWithGroupSync();

    // mip 2: 2x2 のスレッドごとに1つ(読む範囲は重ならないので、読んだ所に書き戻してよい)
    if( all( ( thread & 1 ) == 0 ) )
    {
        const float m2 = gtao_depth_mip_filter( g_scratch[ thread.x ][ thread.y ], g_scratch[ thread.x + 1 ][ thread.y ],
                                                g_scratch[ thread.x ][ thread.y + 1 ], g_scratch[ thread.x + 1 ][ thread.y + 1 ] );
        g_out_depth2[ group * 4 + thread / 2 ] = m2;
        g_scratch[ thread.x ][ thread.y ] = m2;
    }
    GroupMemoryBarrierWithGroupSync();

    if( all( ( thread & 3 ) == 0 ) )
    {
        const float m3 = gtao_depth_mip_filter( g_scratch[ thread.x ][ thread.y ], g_scratch[ thread.x + 2 ][ thread.y ],
                                                g_scratch[ thread.x ][ thread.y + 2 ], g_scratch[ thread.x + 2 ][ thread.y + 2 ] );
        g_out_depth3[ group * 2 + thread / 4 ] = m3;
        g_scratch[ thread.x ][ thread.y ] = m3;
    }
    GroupMemoryBarrierWithGroupSync();

    if( all( thread == 0 ) )
    {
        const float m4 = gtao_depth_mip_filter( g_scratch[ 0 ][ 0 ], g_scratch[ 4 ][ 0 ], g_scratch[ 0 ][ 4 ], g_scratch[ 4 ][ 4 ] );
        g_out_depth4[ group ] = m4;
    }
}

// ---------------------------------------------------------------------------------------------
// 2. AO の計算
// ---------------------------------------------------------------------------------------------

RWTexture2D<float> g_out_ao : register( u0, space0 );
RWTexture2D<float> g_out_edges : register( u1, space0 );

float gtao_fast_acos( float x )
{
    const float a = abs( x );
    float r = -0.156583f * a + ne_half_pi;
    r *= sqrt( 1.0f - a );
    return x >= 0.0f ? r : ne_pi - r;
}

float3 gtao_view_position( float2 uv, float z )
{
    return float3( ( g_frame.ndc_to_view_mul * uv + g_frame.ndc_to_view_add ) * z, z );
}

// 64x64 のヒルベルト曲線の番号(隣り合うピクセルのノイズが似ないようにする)
uint gtao_hilbert_index( uint x, uint y )
{
    uint index = 0;
    for( uint level = 32; level > 0; level /= 2 )
    {
        const uint rx = ( x & level ) > 0 ? 1 : 0;
        const uint ry = ( y & level ) > 0 ? 1 : 0;
        index += level * level * ( ( 3 * rx ) ^ ry );
        if( ry == 0 )
        {
            if( rx == 1 )
            {
                x = 63 - x;
                y = 63 - y;
            }
            const uint t = x;
            x = y;
            y = t;
        }
    }
    return index;
}

// 左右上下の深度の差から、ノイズ除去で混ぜてよい度合い(1 で同じ面)を求める(XeGTAO の CalculateEdges)
float4 gtao_edges( float center, float left, float right, float top, float bottom )
{
    float4 edges = float4( left, right, top, bottom ) - center;
    const float slope_lr = ( edges.y - edges.x ) * 0.5f;
    const float slope_tb = ( edges.w - edges.z ) * 0.5f;
    const float4 adjusted = edges + float4( slope_lr, -slope_lr, slope_tb, -slope_tb );
    edges = min( abs( edges ), abs( adjusted ) );
    return saturate( 1.25f - edges / ( center * 0.011f ) );
}

float gtao_pack_edges( float4 edges )
{
    edges = round( saturate( edges ) * 2.9f );   // 各 2bit
    return dot( edges, float4( 64.0f / 255.0f, 16.0f / 255.0f, 4.0f / 255.0f, 1.0f / 255.0f ) );
}

float4 gtao_unpack_edges( float packed )
{
    const uint v = uint( packed * 255.5f );
    return float4( ( v >> 6 ) & 3, ( v >> 4 ) & 3, ( v >> 2 ) & 3, v & 3 ) / 3.0f;
}

[numthreads( ne::shader::gtao_group_size, ne::shader::gtao_group_size, 1 )]
void gtao_main_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_gtao.width || id.y >= g_gtao.height )
    {
        return;
    }
    Texture2D depths = g_textures[ g_gtao.depth ];
    const uint mip = g_gtao.base_mip;
    const int2 pixel = int2( id.xy );
    const int2 limit = int2( g_gtao.width, g_gtao.height ) - 1;

    const float z = depths.Load( int3( pixel, mip ) ).r;
    const float zl = depths.Load( int3( clamp( pixel + int2( -1, 0 ), 0, limit ), mip ) ).r;
    const float zr = depths.Load( int3( clamp( pixel + int2( 1, 0 ), 0, limit ), mip ) ).r;
    const float zt = depths.Load( int3( clamp( pixel + int2( 0, -1 ), 0, limit ), mip ) ).r;
    const float zb = depths.Load( int3( clamp( pixel + int2( 0, 1 ), 0, limit ), mip ) ).r;
    g_out_edges[ pixel ] = gtao_pack_edges( gtao_edges( z, zl, zr, zt, zb ) );

    if( z >= gtao_max_depth * 0.5f )
    {
        g_out_ao[ pixel ] = 1.0f;
        return;
    }

    const float2 uv = ( float2( pixel ) + 0.5f ) * g_frame.viewport_pixel_size;
    const float3 center = gtao_view_position( uv, z );
    const float3 view_vec = normalize( -center );

    // 法線: ワールド → エンジンのビュー空間 → XeGTAO のビュー空間(z を反転)
    const int2 gbuffer_pixel = pixel << mip;
    const float3 world_normal = ne_load_gbuffer_normal( g_textures[ g_gtao.gbuffer_b ], gbuffer_pixel );
    float3 normal = mul( ( float3x3 )ne_view.view, world_normal );
    normal.z = -normal.z;

    const float effect_radius = g_frame.effect_radius * g_frame.radius_multiplier;
    const float falloff_range = g_frame.effect_falloff_range * effect_radius;
    const float falloff_from = effect_radius * ( 1.0f - g_frame.effect_falloff_range );
    const float falloff_mul = -1.0f / falloff_range;
    const float falloff_add = falloff_from / falloff_range + 1.0f;

    const float2 pixel_size_at_center = z * g_frame.ndc_to_view_mul_x_pixel_size;
    const float screen_radius = effect_radius / pixel_size_at_center.x;   // ピクセル単位
    const float pixel_too_close = 1.3f;
    if( screen_radius < pixel_too_close )
    {
        g_out_ao[ pixel ] = 1.0f;   // 遠くて半径が1ピクセルに満たない
        return;
    }
    float visibility = saturate( ( 10.0f - screen_radius ) / 100.0f ) * 0.5f;   // 小さな半径はなだらかに消す
    const float min_s = pixel_too_close / screen_radius;

    // ヒルベルト曲線の番号 × R2 系列。時間方向に積み上げるときは、フレームごとに 288 ずつずらす(XeGTAO と同じ)
    const uint noise_index = gtao_hilbert_index( id.x % 64, id.y % 64 ) + 288 * g_frame.noise_index;
    const float2 noise = frac( 0.5f + float( noise_index ) * float2( 0.75487766624669276005f, 0.5698402909980532659114f ) );
    const uint slice_count = g_frame.slice_count;
    const uint step_count = g_frame.steps_per_slice;

    [loop] for( uint slice = 0; slice < slice_count; ++slice )
    {
        const float phi = ( float( slice ) + noise.x ) / float( slice_count ) * ne_pi;
        const float cos_phi = cos( phi );
        const float sin_phi = sin( phi );
        const float2 omega = float2( cos_phi, -sin_phi ) * screen_radius;   // 画面(y 下向き)のピクセル

        const float3 direction = float3( cos_phi, sin_phi, 0.0f );
        const float3 ortho_direction = direction - dot( direction, view_vec ) * view_vec;
        const float3 axis = normalize( cross( ortho_direction, view_vec ) );
        const float3 projected_normal = normal - axis * dot( normal, axis );
        const float sign_norm = sign( dot( ortho_direction, projected_normal ) );
        float projected_length = length( projected_normal );
        const float cos_norm = saturate( dot( projected_normal, view_vec ) / max( projected_length, 1e-5f ) );
        const float n = sign_norm * gtao_fast_acos( cos_norm );

        const float low_cos0 = cos( n + ne_half_pi );
        const float low_cos1 = cos( n - ne_half_pi );
        float horizon_cos0 = low_cos0;
        float horizon_cos1 = low_cos1;

        [loop] for( uint step = 0; step < step_count; ++step )
        {
            const float step_base_noise = float( slice + step * step_count ) * 0.6180339887498948482f;
            const float step_noise = frac( noise.y + step_base_noise );
            float s = ( float( step ) + step_noise ) / float( step_count );
            s = pow( s, g_frame.sample_distribution_power );
            s += min_s;

            float2 offset = s * omega;
            const float offset_length = length( offset );
            const float sample_mip = clamp( log2( offset_length ) - g_frame.depth_mip_sampling_offset, 0.0f,
                                            float( ne::shader::gtao_depth_mip_count - 1 ) );
            const float level = min( sample_mip + float( mip ), float( ne::shader::gtao_depth_mip_count - 1 ) );
            offset = round( offset ) * g_frame.viewport_pixel_size;

            const float2 uv0 = uv + offset;
            const float2 uv1 = uv - offset;
            const float3 p0 = gtao_view_position( uv0, depths.SampleLevel( g_point_clamp, uv0, level ).r );
            const float3 p1 = gtao_view_position( uv1, depths.SampleLevel( g_point_clamp, uv1, level ).r );
            const float3 delta0 = p0 - center;
            const float3 delta1 = p1 - center;
            const float dist0 = length( delta0 );
            const float dist1 = length( delta1 );
            const float3 horizon0 = delta0 / dist0;
            const float3 horizon1 = delta1 / dist1;

            // 薄い遮蔽物の補正: 奥行き方向の差を大きく見て、遠くの扱いにする
            const float falloff0 = length( float3( delta0.xy, delta0.z * ( 1.0f + g_frame.thin_occluder_compensation ) ) );
            const float falloff1 = length( float3( delta1.xy, delta1.z * ( 1.0f + g_frame.thin_occluder_compensation ) ) );
            const float weight0 = saturate( falloff0 * falloff_mul + falloff_add );
            const float weight1 = saturate( falloff1 * falloff_mul + falloff_add );

            const float shc0 = lerp( low_cos0, dot( horizon0, view_vec ), weight0 );
            const float shc1 = lerp( low_cos1, dot( horizon1, view_vec ), weight1 );
            horizon_cos0 = max( horizon_cos0, shc0 );
            horizon_cos1 = max( horizon_cos1, shc1 );
        }

        projected_length = lerp( projected_length, 1.0f, 0.05f );   // XeGTAO と同じ補正
        float h0 = -gtao_fast_acos( horizon_cos1 );
        float h1 = gtao_fast_acos( horizon_cos0 );
        h0 = n + clamp( h0 - n, -ne_half_pi, ne_half_pi );
        h1 = n + clamp( h1 - n, -ne_half_pi, ne_half_pi );
        const float sin_n = sin( n );
        const float arc0 = ( cos_norm + 2.0f * h0 * sin_n - cos( 2.0f * h0 - n ) ) / 4.0f;
        const float arc1 = ( cos_norm + 2.0f * h1 * sin_n - cos( 2.0f * h1 - n ) ) / 4.0f;
        visibility += projected_length * ( arc0 + arc1 );
    }
    visibility /= float( slice_count );
    visibility = pow( saturate( visibility ), g_frame.final_value_power );
    g_out_ao[ pixel ] = max( visibility, 0.03f );
}

// ---------------------------------------------------------------------------------------------
// 3. ノイズ除去
// ---------------------------------------------------------------------------------------------

RWTexture2D<float> g_out_denoised : register( u0, space0 );

float4 gtao_load_edges( Texture2D edges, int2 pixel, int2 limit )
{
    if( any( pixel < 0 ) || any( pixel > limit ) )
    {
        return 0.0f;
    }
    return gtao_unpack_edges( edges.Load( int3( pixel, 0 ) ).r );
}

[numthreads( ne::shader::gtao_group_size, ne::shader::gtao_group_size, 1 )]
void gtao_denoise_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_gtao.width || id.y >= g_gtao.height )
    {
        return;
    }
    Texture2D ao = g_textures[ g_gtao.ao_in ];
    Texture2D edges = g_textures[ g_gtao.edges ];
    const int2 p = int2( id.xy );
    const int2 limit = int2( g_gtao.width, g_gtao.height ) - 1;

    // 左右上下(LRTB)。隣のピクセルの側の値とも合わせて対称にする
    const float4 c = gtao_load_edges( edges, p, limit );
    const float4 l = gtao_load_edges( edges, p + int2( -1, 0 ), limit );
    const float4 r = gtao_load_edges( edges, p + int2( 1, 0 ), limit );
    const float4 t = gtao_load_edges( edges, p + int2( 0, -1 ), limit );
    const float4 b = gtao_load_edges( edges, p + int2( 0, 1 ), limit );
    const float4 e = min( c, float4( l.y, r.x, t.w, b.z ) );

    // 斜めは、2通りの経路(横→縦、縦→横)の平均
    const float diagonal = 0.425f;
    const float w_tl = diagonal * ( e.x * l.z + e.z * t.x ) * 0.5f;
    const float w_tr = diagonal * ( e.y * r.z + e.z * t.y ) * 0.5f;
    const float w_bl = diagonal * ( e.x * l.w + e.w * b.x ) * 0.5f;
    const float w_br = diagonal * ( e.y * r.w + e.w * b.y ) * 0.5f;

    // 途中の回は中央を軽くして強くぼかし、最後の回は中央を重くする(XeGTAO と同じ)
    const float center_weight = g_gtao.final_pass ? g_frame.denoise_blur_beta : g_frame.denoise_blur_beta / 5.0f;

    float sum = ao.Load( int3( p, 0 ) ).r * center_weight;
    float weight = center_weight;
    #define GTAO_ADD( offset, w ) { const float ww = ( w ); sum += ao.Load( int3( clamp( p + ( offset ), 0, limit ), 0 ) ).r * ww; weight += ww; }
    GTAO_ADD( int2( -1, 0 ), e.x )
    GTAO_ADD( int2( 1, 0 ), e.y )
    GTAO_ADD( int2( 0, -1 ), e.z )
    GTAO_ADD( int2( 0, 1 ), e.w )
    GTAO_ADD( int2( -1, -1 ), w_tl )
    GTAO_ADD( int2( 1, -1 ), w_tr )
    GTAO_ADD( int2( -1, 1 ), w_bl )
    GTAO_ADD( int2( 1, 1 ), w_br )
    #undef GTAO_ADD
    g_out_denoised[ p ] = sum / weight;
}
