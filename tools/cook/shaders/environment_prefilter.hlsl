// 環境マップのプリフィルタ: キューブマップの 1 つの mip の全部の面の画素(→ u0 の half4)。8 × 8 × 面
// - mip 0 はぼかさない(画素の立体角に合うパノラマの mip を読む)
// - mip 1 から GGX の重要度サンプリング(N = V = R の近似。split-sum)。パノラマの mip を見本の確率密度から選ぶ
//   (filtered importance sampling。Křivánek & Colbert 2008)

#include "environment_bake.hlsli"

ConstantBuffer<ne::shader::environment_prefilter_constants> g_prefilter : register( b0, space0 );
RWByteAddressBuffer g_texels : register( u0, space0 );

// 見本の受け持つ立体角より 1 段粗い mip を読む(見本の間が空いて生じるまだらを抑える。Křivánek & Colbert の勧め)
static const float sample_lod_bias = 1.0f;

float3 prefiltered_radiance( float3 n, float roughness )
{
    const float alpha = roughness * roughness;
    const ne::shader::sampling::tangent_basis basis = ne::shader::sampling::tangent_frame( n );
    float3 sum = 0.0f;
    float weight = 0.0f;
    [loop] for( uint i = 0; i < g_prefilter.sample_count; ++i )
    {
        const float3 h_local = ne::shader::sampling::sample_ggx( ne::shader::sampling::hammersley( i, g_prefilter.sample_count ), alpha );
        const float3 h = ne::shader::sampling::from_tangent( basis, n, h_local );
        const float3 l = 2.0f * dot( n, h ) * h - n;
        const float n_dot_l = dot( n, l );
        if( n_dot_l <= 0.0f )
        {
            continue;
        }
        // pdf( l ) = D( h ) n·h ÷ ( 4 v·h ) = D( h ) ÷ 4(v = n)。1 つの見本が受け持つ立体角は 1 ÷ ( 数 × pdf )
        const float pdf = ne::shader::sampling::ggx_distribution( h_local.z, alpha ) * 0.25f;
        const float solid_angle = 1.0f / ( float( g_prefilter.sample_count ) * pdf + 1e-6f );
        sum += panorama_radiance( g_prefilter.panorama, l, solid_angle, sample_lod_bias ) * n_dot_l;
        weight += n_dot_l;
    }
    return weight > 0.0f ? sum / weight : 0.0f;
}

[numthreads( bake_group_size, bake_group_size, 1 )]
void environment_prefilter_cs( uint3 id : SV_DispatchThreadID )
{
    const uint size = g_prefilter.face_size;
    if( id.x >= size || id.y >= size )
    {
        return;
    }
    const uint face = id.z;
    const ne::shader::sampling::cube_texel texel = ne::shader::sampling::cube_texel_at( face, id.x, id.y, size );
    const float3 n = texel.direction;
    const float3 radiance = g_prefilter.mip == 0 ? panorama_radiance( g_prefilter.panorama, n, texel.solid_angle, 0.0f )
                                                 : prefiltered_radiance( n, float( g_prefilter.mip ) / float( g_prefilter.mip_count - 1 ) );

    const uint3 h = f32tof16( min( max( radiance, 0.0f ), 65504.0f ) );   // 半精度の範囲
    const uint index = g_prefilter.texel_offset + ( face * size + id.y ) * size + id.x;
    g_texels.Store2( index * 8, uint2( h.x | ( h.y << 16 ), h.z | ( 0x3c00u << 16 ) ) );   // a = 1
}
