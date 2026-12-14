// GPU の変形: インスタンスの頂点に、ブレンドシェイプの差分を重みで足してから、スキンの行列で変形して
// スキン済みの頂点の領域に書く。描くパス(GBuffer、シャドウ)は ne_load_vertex() でこの結果を読む(パスごとに繰り返さない)。
//
// dispatch は変形するメッシュごとに1回。X が頂点、Y がそのメッシュを使うインスタンス(deform_job)。
// ブレンドシェイプは頂点ごとに差分のあるターゲットだけを持つ(疎)ので、1スレッドが自分の頂点の差分だけをたどる。
// u0: 位置(float3)、u1: 属性(vertex_attributes)。どちらもメッシュ空間

#include "ne/gpu_scene.hlsli"

#include "ne/interop/deform.h"

ConstantBuffer<ne::shader::deform_constants> g_deform : register( b0, space0 );

RWByteAddressBuffer g_out_positions : register( u0, space0 );
RWByteAddressBuffer g_out_attributes : register( u1, space0 );

ne::shader::affine_rows load_palette( uint index )
{
    return g_buffers[ g_deform.palettes ].Load<ne::shader::affine_rows>( index * sizeof( ne::shader::affine_rows ) );
}

[numthreads( ne::shader::deform_group_size, 1, 1 )]
void deform_cs( uint3 id : SV_DispatchThreadID )
{
    const uint vertex = id.x;
    if( vertex >= g_deform.vertex_count )
    {
        return;
    }
    const ne::shader::deform_job job =
        g_buffers[ g_deform.jobs ].Load<ne::shader::deform_job>( ( g_deform.first_job + id.y ) * sizeof( ne::shader::deform_job ) );

    float3 p = ne_load_position( g_buffers[ g_deform.positions ], vertex );
    ne::shader::vertex_attributes a = ne_load_vertex_attributes( g_buffers[ g_deform.attributes ], vertex );

    // ブレンドシェイプ: 位置・法線・接線に Σ 重み × 差分 を足す(重みは 既定の重み との差。頂点は既定の形)
    if( job.weights_offset != ne::shader::invalid_index && g_deform.morph_deltas != ne::shader::invalid_index )
    {
        ByteAddressBuffer ranges = g_buffers[ g_deform.morph_ranges ];
        ByteAddressBuffer deltas = g_buffers[ g_deform.morph_deltas ];
        ByteAddressBuffer weights = g_buffers[ g_deform.morph_weights ];
        const uint2 range = ranges.Load2( vertex * 4 );
        for( uint i = range.x; i < range.y; ++i )
        {
            const ne::shader::morph_delta d = deltas.Load<ne::shader::morph_delta>( i * sizeof( ne::shader::morph_delta ) );
            const float w = asfloat( weights.Load( ( job.weights_offset + d.target ) * 4 ) );
            p += d.position * w;
            a.normal += d.normal * w;
            a.tangent.xyz += d.tangent * w;
        }
    }

    // 重み付きのスキンの行列(合計は 1)。スキンしなければ単位行列
    float3x4 m = float3x4( 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f );
    if( job.palette_offset != ne::shader::invalid_index && g_deform.skin != ne::shader::invalid_index )
    {
        const ne::shader::skin_vertex skin =
            g_buffers[ g_deform.skin ].Load<ne::shader::skin_vertex>( vertex * sizeof( ne::shader::skin_vertex ) );
        const uint joints[ 4 ] = { skin.joints.x & 0xFFFFu, skin.joints.x >> 16, skin.joints.y & 0xFFFFu, skin.joints.y >> 16 };
        const float weights[ 4 ] = { float( skin.weights.x & 0xFFFFu ) / 65535.0f, float( skin.weights.x >> 16 ) / 65535.0f,
                                     float( skin.weights.y & 0xFFFFu ) / 65535.0f, float( skin.weights.y >> 16 ) / 65535.0f };
        m = ( float3x4 )0;
        [unroll]
        for( uint j = 0; j < 4; ++j )
        {
            if( weights[ j ] > 0.0f )
            {
                m += load_palette( job.palette_offset + joints[ j ] ) * weights[ j ];
            }
        }
    }
    const float3x3 basis = ( float3x3 )m;
    a.normal = normalize( mul( basis, a.normal ) );
    a.tangent.xyz = normalize( mul( basis, a.tangent.xyz ) );

    const uint out_index = job.base + vertex;
    g_out_positions.Store( out_index * sizeof( float3 ), mul( m, float4( p, 1.0f ) ) );
    g_out_attributes.Store( out_index * sizeof( ne::shader::vertex_attributes ), a );
}
