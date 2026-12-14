// 髪の BSDF。Marschner の R(表面のハイライト)・TT(毛を抜ける光)・TRT(中で跳ね返る色付きのハイライト)を
// Karis の近似(2016「Physically Based Hair Shading in Unreal」)で求め、毛の間で何度も散る光を回り込むディフューズで足す。
// 面の法線は使わず毛の向き(ne_surface::hair_tangent)だけで受ける。ne/brdf.hlsli が ne_pi の後で読む
#ifndef NE_HAIR_HLSLI
#define NE_HAIR_HLSLI

#include "ne/gbuffer.hlsli"

static const float ne_hair_shift = 0.035f;   // キューティクルの傾き(ラジアン)

float ne_hair_g( float b, float theta )
{
    return exp( -0.5f * theta * theta / ( b * b ) ) / ( sqrt( 2.0f * ne_pi ) * b );
}

float ne_hair_f( float cos_theta )
{
    const float f0 = 0.046f;   // 屈折率 1.55
    return f0 + ( 1.0f - f0 ) * pow( 1.0f - cos_theta, 5.0f );
}

// 髪の BSDF × cos(光 1 つ分の係数。照度を掛ける)
float3 ne_hair_bsdf( ne_surface s, float3 v, float3 l )
{
    const float3 t = s.hair_tangent;
    const float v_dot_l = dot( v, l );
    const float sin_theta_l = clamp( dot( t, l ), -1.0f, 1.0f );
    const float sin_theta_v = clamp( dot( t, v ), -1.0f, 1.0f );
    const float cos_theta_d = max( cos( 0.5f * abs( asin( sin_theta_v ) - asin( sin_theta_l ) ) ), 1e-3f );
    const float3 lp = l - sin_theta_l * t;
    const float3 vp = v - sin_theta_v * t;
    const float cos_phi = dot( lp, vp ) * rsqrt( dot( lp, lp ) * dot( vp, vp ) + 1e-4f );
    const float cos_half_phi = sqrt( saturate( 0.5f + 0.5f * cos_phi ) );

    const float n_prime = 1.19f / cos_theta_d + 0.36f * cos_theta_d;
    const float roughness = clamp( s.roughness, 1.0f / 255.0f, 1.0f );
    const float b0 = roughness * roughness;
    const float3 alpha = float3( -ne_hair_shift * 2.0f, ne_hair_shift, ne_hair_shift * 4.0f );
    const float3 b = float3( b0, b0 * 0.5f, b0 * 2.0f );

    float3 sum = float3( 0.0f, 0.0f, 0.0f );
    // R: 表面のハイライト
    {
        const float sa = sin( alpha.x );
        const float ca = cos( alpha.x );
        const float shift = 2.0f * sa * ( ca * cos_half_phi * sqrt( saturate( 1.0f - sin_theta_v * sin_theta_v ) ) + sa * sin_theta_v );
        const float mp = ne_hair_g( b.x * sqrt( 2.0f ) * cos_half_phi, sin_theta_l + sin_theta_v - shift );
        const float np = 0.25f * cos_half_phi;
        const float fp = ne_hair_f( sqrt( saturate( 0.5f + 0.5f * v_dot_l ) ) );
        sum += mp * np * fp * ( s.specular * 2.0f ) * lerp( 1.0f, s.hair_backlit, saturate( -v_dot_l ) );
    }
    // TT: 毛を抜けて後ろへ出る光
    {
        const float mp = ne_hair_g( b.y, sin_theta_l + sin_theta_v - alpha.y );
        const float a = 1.0f / n_prime;
        const float h = cos_half_phi * ( 1.0f + a * ( 0.6f - 0.8f * cos_phi ) );
        const float f = ne_hair_f( cos_theta_d * sqrt( saturate( 1.0f - h * h ) ) );
        const float fp = ( 1.0f - f ) * ( 1.0f - f );
        const float3 tp = pow( max( s.base_color, 1e-4f ), 0.5f * sqrt( saturate( 1.0f - ( h * a ) * ( h * a ) ) ) / cos_theta_d );
        const float np = exp( -3.65f * cos_phi - 3.98f );
        sum += mp * np * fp * tp * s.hair_backlit;
    }
    // TRT: 中で 1 回跳ね返る、色付きのハイライト
    {
        const float mp = ne_hair_g( b.z, sin_theta_l + sin_theta_v - alpha.z );
        const float f = ne_hair_f( cos_theta_d * 0.5f );
        const float fp = ( 1.0f - f ) * ( 1.0f - f ) * f;
        const float3 tp = pow( max( s.base_color, 1e-4f ), 0.8f / cos_theta_d );
        const float np = exp( 17.0f * cos_phi - 16.78f );
        sum += mp * np * fp * tp;
    }
    // 毛の間で何度も散る光(毛の向きに垂直で、視線の側を向く仮の法線で回り込むディフューズ)
    {
        const float3 fake_normal = normalize( v - t * sin_theta_v + 1e-5f );
        const float wrap = 1.0f;
        const float n_dot_l = saturate( ( dot( fake_normal, l ) + wrap ) / ( ( 1.0f + wrap ) * ( 1.0f + wrap ) ) );
        const float kajiya = 1.0f - abs( sin_theta_l );
        sum += sqrt( s.base_color ) * ( lerp( n_dot_l, kajiya, 0.33f ) * s.hair_scatter / ne_pi );
    }
    return sum;
}

#endif
