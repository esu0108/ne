// 画面(ビューポート)全体を覆う三角形 1 つ(頂点バッファなし。draw( 3 ) で描く)。
//   float4 my_vs( uint vertex_id : SV_VertexID ) : SV_Position { return ne_fullscreen_position( vertex_id ); }
// 深度は 0(reversed-Z の遠方)。ピクセルシェーダーは SV_Position(ターゲットのピクセルの位置)で読む所を決める
#ifndef NE_FULLSCREEN_HLSLI
#define NE_FULLSCREEN_HLSLI

float4 ne_fullscreen_position( uint vertex_id )
{
    const float2 uv = float2( ( vertex_id << 1 ) & 2, vertex_id & 2 );
    return float4( uv * float2( 2.0f, -2.0f ) + float2( -1.0f, 1.0f ), 0.0f, 1.0f );
}

#endif
