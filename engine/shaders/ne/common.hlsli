// シェーダーの小さな共通の定数と関数(ほかの ne/*.hlsli に依らない。どのシェーダーからも読める)。
// - ne_pi
// - ne_luminance(): 線形 RGB(Rec.709 の原色)の輝度
// - ne_linear_to_srgb() / ne_srgb_to_linear(): sRGB の伝達関数(区分の式そのまま。float でも float3 でもよい。1 より上も同じ式で伸ばす)
// - ne_interleaved_gradient_noise(): ピクセルごとのディザのノイズ(0〜1。フレームでずらす版もある)
// - ne_uv_to_ndc() / ne_ndc_to_uv() / ne_clip_to_uv(): 画面の UV(0〜1、y 下向き)と NDC(−1〜1、y 上向き)の間
#ifndef NE_COMMON_HLSLI
#define NE_COMMON_HLSLI

static const float ne_pi = 3.14159265358979f;

float ne_luminance( float3 c )
{
    return dot( c, float3( 0.2126f, 0.7152f, 0.0722f ) );
}

template <typename T>
T ne_linear_to_srgb( T c )
{
    return select( c <= 0.0031308f, c * 12.92f, 1.055f * pow( c, 1.0f / 2.4f ) - 0.055f );
}

template <typename T>
T ne_srgb_to_linear( T c )
{
    return select( c <= 0.04045f, c / 12.92f, pow( ( c + 0.055f ) / 1.055f, 2.4f ) );
}

// Jimenez の interleaved gradient noise
float ne_interleaved_gradient_noise( float2 pixel )
{
    return frac( 52.9829189f * frac( dot( pixel, float2( 0.06711056f, 0.00583715f ) ) ) );
}

// フレームごとにずらしたもの(64 フレームで一巡。TAA が混ぜる)
float ne_interleaved_gradient_noise( float2 pixel, uint frame )
{
    return ne_interleaved_gradient_noise( pixel + 5.588238f * float( frame & 63u ) );
}

float2 ne_uv_to_ndc( float2 uv )
{
    return float2( uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f );
}

float2 ne_ndc_to_uv( float2 ndc )
{
    return ndc * float2( 0.5f, -0.5f ) + 0.5f;
}

// クリップ空間の位置(w で割る前)→ UV
float2 ne_clip_to_uv( float4 clip )
{
    return ne_ndc_to_uv( clip.xy / clip.w );
}

#endif
