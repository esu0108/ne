// 出力変換(ne.output): scene_color(線形 HDR)を final_output(バックバッファ)へ書く。
// トーンマッピング(ne.tonemap)の後の、表示用の線形な値(0〜1)を書く。HDR10 の出力はこのフィーチャーの差し替えで加える。
// バックバッファの RTV が sRGB 形式ならハードウェアが符号化する。そうでなければここで符号化する。

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/fullscreen.hlsli"

#include "interop/output.h"

ConstantBuffer<ne::shader::output_constants> g_output : register( b0, space0 );

struct vs_output
{
    float4 position : SV_Position;
};

// 画面全体を覆う三角形1つ(頂点バッファなし)
vs_output fullscreen_vs( uint vertex_id : SV_VertexID )
{
    vs_output output;
    output.position = ne_fullscreen_position( vertex_id );
    return output;
}

float4 output_ps( vs_output input ) : SV_Target0
{
    const float3 color = saturate( g_textures[ g_output.source ].Load( int3( input.position.xy, 0 ) ).rgb );
    return float4( g_output.encode_srgb != 0 ? ne_linear_to_srgb( color ) : color, 1.0f );
}
