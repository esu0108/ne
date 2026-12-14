// 出力の合成(ne.compose。HDR10 のとき): シーン(トーンマッピングの後、Rec.709 の線形、1 = 紙の白)と
// UI(ui_overlay。premultiplied の sRGB の値)を合わせ、Rec.2020 の PQ(ST 2084)に符号化して final_output に書く。
//
// UI は「UI の白 = 1」にしたシーンを sRGB の曲線(1 より上も同じ式で伸ばす)で符号化した値と混ぜて戻す。
// UI の白より暗い所では、SDR で final_output に sRGB の値のまま重ねたのと同じ見た目になる(半透明・文字の縁の濃さが変わらない)。
// 頂点シェーダーは ne.output と同じ(fullscreen_vs)。

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "interop/compose.h"

ConstantBuffer<ne::shader::compose_constants> g_compose : register( b0, space0 );

struct vs_output
{
    float4 position : SV_Position;
};

float3 rec709_to_rec2020( float3 c )
{
    // ITU-R BT.2087(行ベクトル × 行列ではなく、行 · c)
    return float3( dot( float3( 0.627403914928436f, 0.329283038616180f, 0.043313046455383f ), c ),
                   dot( float3( 0.069097289442993f, 0.919540429115295f, 0.011362281441689f ), c ),
                   dot( float3( 0.016391203552484f, 0.088013307750225f, 0.895595490932465f ), c ) );
}

// nit → PQ(ST 2084)
float3 pq_encode( float3 nits )
{
    const float m1 = 0.1593017578125f;
    const float m2 = 78.84375f;
    const float c1 = 0.8359375f;
    const float c2 = 18.8515625f;
    const float c3 = 18.6875f;
    const float3 y = pow( saturate( nits / 10000.0f ), m1 );
    return pow( ( c1 + c2 * y ) / ( 1.0f + c3 * y ), m2 );
}

float4 compose_ps( vs_output input ) : SV_Target0
{
    const float max_scene = g_compose.peak / g_compose.paper_white;
    float3 scene = 0.0f;
    if( g_compose.scene != ne::shader::invalid_index )
    {
        const float2 uv = input.position.xy / float2( g_compose.width, g_compose.height );
        scene = g_textures[ g_compose.scene ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
        scene = clamp( scene, 0.0f, max_scene );   // NaN も 0 になる
    }
    float3 nits = scene * g_compose.paper_white;
    if( g_compose.overlay != ne::shader::invalid_index )
    {
        const float4 ui = g_textures[ g_compose.overlay ].Load( int3( input.position.xy, 0 ) );
        if( ui.a > 0.0f || any( ui.rgb > 0.0f ) )
        {
            const float3 encoded = ne_linear_to_srgb( nits / g_compose.ui_white ) * ( 1.0f - ui.a ) + ui.rgb;
            nits = ne_srgb_to_linear( encoded ) * g_compose.ui_white;
        }
    }
    nits = min( nits, g_compose.peak );
    return float4( pq_encode( max( rec709_to_rec2020( nits ), 0.0f ) ), 1.0f );
}
