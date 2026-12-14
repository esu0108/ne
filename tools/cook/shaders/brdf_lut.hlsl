// split-sum の BRDF の表(Karis 2013)。x = n·v、y = 粗さ(画素の中心)。R = F0 の係数、G = 加算(→ u0 の float2)。
// 形式と使い方は ne/asset/brdf_lut_format.h

#include "environment_bake.hlsli"

ConstantBuffer<ne::shader::brdf_lut_constants> g_lut : register( b0, space0 );
RWByteAddressBuffer g_table : register( u0, space0 );

[numthreads( bake_group_size, bake_group_size, 1 )]
void brdf_lut_cs( uint3 id : SV_DispatchThreadID )
{
    const uint size = g_lut.size;
    if( id.x >= size || id.y >= size )
    {
        return;
    }
    const float n_dot_v = ( float( id.x ) + 0.5f ) / float( size );
    const float roughness = ( float( id.y ) + 0.5f ) / float( size );
    const float alpha = roughness * roughness;
    const float3 v = float3( sqrt( 1.0f - n_dot_v * n_dot_v ), 0.0f, n_dot_v );   // 法線は +Z
    float2 sum = 0.0f;
    [loop] for( uint i = 0; i < g_lut.sample_count; ++i )
    {
        const float3 h = ne::shader::sampling::sample_ggx( ne::shader::sampling::hammersley( i, g_lut.sample_count ), alpha );
        const float v_dot_h = dot( v, h );
        const float3 l = 2.0f * v_dot_h * h - v;
        const float n_dot_l = l.z;
        if( n_dot_l <= 0.0f || v_dot_h <= 0.0f )
        {
            continue;
        }
        // ∫ f n·l dl を pdf = D n·h ÷ ( 4 v·h ) で割る: V × n·l × 4 v·h ÷ n·h(D は消える)
        const float visibility = ne_v_smith_ggx_correlated( n_dot_v, n_dot_l, alpha ) * n_dot_l * 4.0f * v_dot_h / h.z;
        const float fresnel = pow( 1.0f - v_dot_h, 5.0f );
        sum += float2( 1.0f - fresnel, fresnel ) * visibility;
    }
    g_table.Store2( ( id.y * size + id.x ) * 8, asuint( sum / float( g_lut.sample_count ) ) );
}
