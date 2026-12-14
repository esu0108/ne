// ne.reflections のノイズ除去と拡大(cs_6_0)。段の間のテクスチャとガイドの中身は interop/reflections.h。
// - reflections_temporal_cs: 前のフレームの履歴へ戻して混ぜる。戻し方は 2 通り(反射の先の点 = virtual position と、面そのもの)を
//   両方読み、粗さの事前の割合(reflections_virtual_prior())と、近くの値との近さで重みを付けて混ぜる。
//   履歴は近くの 3x3 の平均 ± 標準偏差に収める(動いた所の残像を消す)。混ぜる割合は 1 ÷ 履歴の長さ(history_limit まで)
// - reflections_spatial_cs: à-trous(3x3 を step おきに)。面の平面からの距離・法線・粗さで、別の面と混ぜない
// - reflections_upsample_cs: 元の大きさへ。近くの 4 つを双線形と面の近さで重み付けし、a に粗さの重み(reflections_weight())を書く

#include "reflections.hlsli"

ConstantBuffer<ne::shader::reflections_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );


// 面 c から見た、面 n の近さ(平面からの距離と法線の向き)
float geometry_weight( reflection_surface c, reflection_surface n, float distance_scale, float normal_power )
{
    if( !n.valid )
    {
        return 0.0f;
    }
    const float plane = abs( dot( c.normal, n.position - c.position ) );
    const float tolerance = max( c.view_depth, 0.01f ) * plane_tolerance * distance_scale;
    return exp( -plane / tolerance ) * pow( saturate( dot( c.normal, n.normal ) ), normal_power );
}

// 双線形の 4 つの重み(texel は左上のテクセルからの位置)
float bilinear_weight( int2 offset, float2 f )
{
    return ( offset.x != 0 ? f.x : 1.0f - f.x ) * ( offset.y != 0 ? f.y : 1.0f - f.y );
}

// ---- 時間方向 ----

ConstantBuffer<ne::shader::reflections_temporal_constants> g_temporal : register( b0, space0 );

float4 load_temporal_input( int2 pixel )
{
    const int2 size = int2( g_temporal.width, g_temporal.height );
    return g_textures[ g_temporal.input ].Load( int3( clamp( pixel, int2( 0, 0 ), size - 1 ), 0 ) );
}

// 前のフレームの履歴を uv(画面全体の 0〜1)で読む。値の無いテクセルを除いた双線形。読めなければ a = 0
float4 sample_history( float2 uv )
{
    if( any( uv < 0.0f ) || any( uv > 1.0f ) )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    const int2 size = int2( g_temporal.width, g_temporal.height );
    const float2 texel = uv * float2( size ) - 0.5f;
    const int2 base = int2( floor( texel ) );
    const float2 f = texel - float2( base );
    float4 sum = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    float total = 0.0f;
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const int2 offset = int2( i & 1u, i >> 1u );
        const int2 p = base + offset;
        if( any( p < 0 ) || any( p >= size ) )
        {
            continue;
        }
        const float4 h = g_textures[ g_temporal.history ].Load( int3( p, 0 ) );
        const float w = bilinear_weight( offset, f );
        if( ne::shader::reflections_present( h.a ) && w > 0.0f )
        {
            sum += h * w;
            total += w;
        }
    }
    return total > 1e-4f ? sum / total : float4( 0.0f, 0.0f, 0.0f, 0.0f );
}

// 前のフレームの、面そのものの位置(画面全体の uv)
float2 surface_previous_uv( reflection_surface r, int2 source )
{
    if( g_temporal.motion != ne::shader::invalid_index )
    {
        const float2 uv = ( float2( source ) + 0.5f ) / float2( g_frame.full_width, g_frame.full_height );
        return uv - g_textures[ g_temporal.motion ].Load( int3( source, 0 ) ).rg;
    }
    return ne_clip_to_uv( mul( ne_view.previous_view_projection, float4( r.position, 1.0f ) ) );
}

// 前のフレームの、反射の先の点の位置(鏡に映った物は、面の奥 hit_distance の所にあるように見える)
float2 virtual_previous_uv( reflection_surface r, float hit_distance )
{
    const float3 virtual_position = r.position + normalize( r.position - ne_view.camera_position ) * hit_distance;
    return ne_clip_to_uv( mul( ne_view.previous_view_projection, float4( virtual_position, 1.0f ) ) );
}

// 読めた履歴 h の重み: 戻し方の割合 share × 近くの値(平均 mean、ばらつき sigma)との近さ。
// 2 通りの戻し方を比べるのに使い、どちらにも下限 min_history_weight を足す(読めた履歴は必ず混ぜる。
// ばらつきの小さい所で履歴を捨てると、毎フレームの値がそのまま出てチラつく)
float history_weight( float4 h, float share, float3 mean, float3 sigma, float gamma )
{
    if( !ne::shader::reflections_present( h.a ) )
    {
        return 0.0f;
    }
    const float mean_luminance = ne_luminance( mean );
    const float tolerance = ne_luminance( sigma ) * gamma + mean_luminance * history_relative_tolerance + 1e-3f;
    const float closeness = exp( -abs( ne_luminance( h.rgb ) - mean_luminance ) / tolerance );
    return ( share + min_history_weight ) * ( closeness + min_history_weight );
}

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_temporal_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_temporal.width || id.y >= g_temporal.height )
    {
        return;
    }
    const float4 current = load_temporal_input( int2( id.xy ) );
    if( !ne::shader::reflections_present( current.a ) )
    {
        g_out[ id.xy ] = float4( 0.0f, 0.0f, 0.0f, ne::shader::reflections_empty );
        return;
    }

    // 近くの値の平均と標準偏差(値の無いものは除く)
    float3 m1 = float3( 0.0f, 0.0f, 0.0f );
    float3 m2 = float3( 0.0f, 0.0f, 0.0f );
    float count = 0.0f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            const float4 n = load_temporal_input( int2( id.xy ) + int2( x, y ) );
            if( ne::shader::reflections_present( n.a ) )
            {
                m1 += n.rgb;
                m2 += n.rgb * n.rgb;
                count += 1.0f;
            }
        }
    }
    m1 /= count;
    const float3 sigma = sqrt( max( m2 / count - m1 * m1, 0.0f ) );

    float4 previous = float4( current.rgb, 0.0f );
    if( g_temporal.history != ne::shader::invalid_index )
    {
        const reflection_surface r = load_reflection_guide( g_frame, g_temporal.guide, id.xy );
        const float prior = ne::shader::reflections_virtual_prior( r.roughness );
        const float gamma = lerp( history_variance_gamma_smooth, history_variance_gamma_rough, reflection_spread( g_frame, r.roughness ) );
        const float4 by_surface = sample_history( surface_previous_uv( r, reflection_source_pixel( g_frame, id.xy ) ) );
        const float4 by_virtual = prior > 0.0f ? sample_history( virtual_previous_uv( r, current.a ) ) : float4( 0.0f, 0.0f, 0.0f, 0.0f );
        const float surface_weight = history_weight( by_surface, 1.0f - prior, m1, sigma, gamma );
        const float virtual_weight = history_weight( by_virtual, prior, m1, sigma, gamma );
        const float total = surface_weight + virtual_weight;
        if( total > 0.0f )
        {
            previous = ( by_surface * surface_weight + by_virtual * virtual_weight ) / total;
            previous.rgb = clamp( previous.rgb, m1 - sigma * gamma, m1 + sigma * gamma );
        }
    }
    const float new_length = min( previous.a + 1.0f, max( g_frame.history_limit, 1.0f ) );
    g_out[ id.xy ] = float4( lerp( previous.rgb, current.rgb, 1.0f / new_length ), new_length );
}

// ---- 空間方向 ----

ConstantBuffer<ne::shader::reflections_spatial_constants> g_spatial : register( b0, space0 );

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_spatial_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_spatial.width, g_spatial.height );
    if( any( int2( id.xy ) >= size ) )
    {
        return;
    }
    const float4 center = g_textures[ g_spatial.input ].Load( int3( id.xy, 0 ) );
    if( !ne::shader::reflections_present( center.a ) )
    {
        g_out[ id.xy ] = center;
        return;
    }
    const reflection_surface c = load_reflection_guide( g_frame, g_spatial.guide, id.xy );
    if( c.roughness < spatial_mirror_roughness )
    {
        g_out[ id.xy ] = center;   // 鏡はレイ 1 本で決まる(ぼかすと映った物がぼける)
        return;
    }
    const float spread = reflection_spread( g_frame, c.roughness );
    const float normal_power = lerp( spatial_normal_power_smooth, spatial_normal_power_rough, spread );
    const float kernel[ 3 ] = { 0.25f, 0.5f, 0.25f };

    float3 sum = center.rgb * 0.25f;   // 真ん中(0.5 × 0.5)
    float total = 0.25f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            const int2 p = int2( id.xy ) + int2( x, y ) * int( g_spatial.step );
            if( ( x == 0 && y == 0 ) || any( p < 0 ) || any( p >= size ) )
            {
                continue;
            }
            const float4 n = g_textures[ g_spatial.input ].Load( int3( p, 0 ) );
            if( !ne::shader::reflections_present( n.a ) )
            {
                continue;
            }
            const reflection_surface s = load_reflection_guide( g_frame, g_spatial.guide, uint2( p ) );
            const float w = kernel[ x + 1 ] * kernel[ y + 1 ] * geometry_weight( c, s, float( g_spatial.step ), normal_power ) *
                            exp( -abs( s.roughness - c.roughness ) * spatial_roughness_stop );
            sum += n.rgb * w;
            total += w;
        }
    }
    g_out[ id.xy ] = float4( sum / total, center.a );
}

// ---- 元の大きさへ ----

ConstantBuffer<ne::shader::reflections_upsample_constants> g_upsample : register( b0, space0 );

// 粗い面は、履歴が重なるまで環境マップに寄せる(見えるようになった直後のノイズを出さない)。a は入力の a
float upsample_confidence( reflection_surface c, float a )
{
    return g_upsample.history_lengths != 0
               ? ne::shader::reflections_history_confidence( a, reflection_spread( g_frame, c.roughness ), history_confident_frames )
               : 1.0f;
}

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_upsample_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_frame.full_width || id.y >= g_frame.full_height )
    {
        return;
    }
    const reflection_surface c = load_reflection_surface( g_frame, g_upsample.gbuffer_b, g_upsample.gbuffer_c, g_upsample.depth, int2( id.xy ) );
    if( !c.valid )
    {
        g_out[ id.xy ] = float4( 0.0f, 0.0f, 0.0f, 0.0f );
        return;
    }
    if( g_frame.scale == 1u )
    {
        // 元の大きさでトレースした: 自分のピクセルだけ(双線形の重みは自分に 1、ほかに 0)
        const float4 own = g_textures[ g_upsample.input ].Load( int3( id.xy, 0 ) );
        if( !ne::shader::reflections_present( own.a ) )
        {
            g_out[ id.xy ] = float4( 0.0f, 0.0f, 0.0f, 0.0f );
            return;
        }
        g_out[ id.xy ] = float4( own.rgb, c.weight * upsample_confidence( c, own.a ) );
        return;
    }
    const int2 size = int2( g_upsample.width, g_upsample.height );
    const float2 texel = ( float2( id.xy ) - float2( g_frame.sub_pixel ) ) / float( g_frame.scale );
    const int2 base = int2( floor( texel ) );
    const float2 f = texel - float2( base );

    float4 sum = float4( 0.0f, 0.0f, 0.0f, 0.0f );   // a: 履歴の長さ(history_lengths のとき)
    float total = 0.0f;
    float4 nearest = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    float nearest_weight = 0.0f;
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const int2 offset = int2( i & 1u, i >> 1u );
        const int2 p = clamp( base + offset, int2( 0, 0 ), size - 1 );
        const float4 n = g_textures[ g_upsample.input ].Load( int3( p, 0 ) );
        if( !ne::shader::reflections_present( n.a ) )
        {
            continue;
        }
        const float g = geometry_weight( c, load_reflection_guide( g_frame, g_upsample.guide, uint2( p ) ), 1.0f, upsample_normal_power );
        const float w = g * bilinear_weight( offset, f );
        sum += n * w;
        total += w;
        if( g > nearest_weight )
        {
            nearest = n;
            nearest_weight = g;
        }
    }
    float4 v;
    if( total > 1e-4f )
    {
        v = sum / total;
    }
    else if( nearest_weight > upsample_min_nearest )
    {
        v = nearest;   // 双線形の重みが 0 の所だけ近い面に寄っている
    }
    else
    {
        g_out[ id.xy ] = float4( 0.0f, 0.0f, 0.0f, 0.0f );   // 近くに同じ面が無い: 環境のスペキュラのまま
        return;
    }
    g_out[ id.xy ] = float4( v.rgb, c.weight * upsample_confidence( c, v.a ) );
}
