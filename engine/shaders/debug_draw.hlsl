// デバッグ描画(ne.debug_draw): scene_color の上に線のリストを重ねる。
// 線の頂点はバッファから SV_VertexID で読む(頂点バッファなし)。1 本の線(頂点2つ)を、画面の上で太さ + 2 ピクセルの
// 四角(三角形2つ)に広げ、ピクセルシェーダーが中心からの距離で縁を薄くする(アンチエイリアス)。端は太さの半分だけ延ばす
// (円などの折れ線のつなぎ目に隙間ができないように)
//
// 隠れる線は、深度テストではなくピクセルシェーダーで scene_depth と奥行きを比べる。scene_depth は TAA のジッター付きで
// 描かれ、線はジッター無しで描くので、床のすぐ上の線は毎フレーム深度が少しずれて点滅する。そこで面の傾き(隣の
// ピクセルとの奥行きの差)に合わせた許し幅を付けて比べる

#include "ne/bindless.hlsli"
#include "ne/scene_depth.hlsli"
#include "ne/view.hlsli"

#include "interop/debug_draw.h"

ConstantBuffer<ne::shader::debug_draw_constants> g_draw : register( b0, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    noperspective float side : TEXCOORD0;   // 線の中心からの距離(物理ピクセル。画面の上で線形に補間する)
    nointerpolation float width : TEXCOORD1;
};

struct line_vertex
{
    float4 clip;
    uint color;
    float width;
};

line_vertex load_vertex( ByteAddressBuffer vertices, uint index )
{
    const uint offset = index * ne::shader::debug_vertex_size;
    line_vertex v;
    v.clip = mul( ne_view.unjittered_view_projection, float4( asfloat( vertices.Load3( offset ) ), 1.0f ) );
    v.color = vertices.Load( offset + 12 );
    v.width = asfloat( vertices.Load( offset + 16 ) );
    return v;
}

// 近い面より手前(reversed-Z: z > w)の端を、近い面まで縮める
void clip_to_near( inout float4 a, float4 b )
{
    const float da = a.w - a.z;   // 近い面の内側なら 0 以上
    const float db = b.w - b.z;
    if( da < 0.0f && db >= 0.0f )
    {
        a = lerp( a, b, da / ( da - db ) );
    }
}

// 線 first_line + vertex_id / 6 の、四角の角 vertex_id % 6(vertex_id は draw の最初の頂点を含まない)
vs_output debug_draw_vs( uint vertex_id : SV_VertexID )
{
    const ByteAddressBuffer vertices = g_buffers[ g_draw.vertices ];
    const uint line_index = g_draw.first_line + vertex_id / ne::shader::debug_vertices_per_line;
    const uint corner = vertex_id % ne::shader::debug_vertices_per_line;
    line_vertex a = load_vertex( vertices, line_index * 2 );
    line_vertex b = load_vertex( vertices, line_index * 2 + 1 );

    vs_output output;
    output.color = float4( a.color & 0xFF, ( a.color >> 8 ) & 0xFF, ( a.color >> 16 ) & 0xFF, a.color >> 24 ) / 255.0f;
    output.width = a.width;
    output.side = 0.0f;
    if( a.clip.w - a.clip.z < 0.0f && b.clip.w - b.clip.z < 0.0f )
    {
        output.position = float4( 0.0f, 0.0f, 0.0f, 0.0f );   // 両端とも近い面の手前(描かない。面積 0)
        return output;
    }
    const float4 clip_a = a.clip;
    clip_to_near( a.clip, b.clip );
    clip_to_near( b.clip, clip_a );

    // 画面の上(物理ピクセル)の向き。長さ 0 の線は横向きにする(点として描く)
    const float2 screen_a = a.clip.xy / a.clip.w * 0.5f * ne_view.viewport_size;
    const float2 screen_b = b.clip.xy / b.clip.w * 0.5f * ne_view.viewport_size;
    const float2 delta = screen_b - screen_a;
    const float length2 = dot( delta, delta );
    const float2 along = length2 > 1e-8f ? delta * rsqrt( length2 ) : float2( 1.0f, 0.0f );
    const float2 across = float2( -along.y, along.x );

    // 三角形 (a 右, b 右, b 左) と (a 右, b 左, a 左)。右と左は across の負と正
    static const uint ends[ 6 ] = { 0, 1, 1, 0, 1, 0 };
    static const float sides[ 6 ] = { -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f };
    const bool at_b = ends[ corner ] != 0;
    const float half_extent = max( a.width, 1.0f ) * 0.5f + 1.0f;   // 太さの半分 + アンチエイリアスの 1 ピクセル
    const float2 offset = across * ( sides[ corner ] * half_extent ) + along * ( at_b ? half_extent : -half_extent );

    float4 position = at_b ? b.clip : a.clip;
    position.xy += offset / ( 0.5f * ne_view.viewport_size ) * position.w;
    output.position = position;
    output.side = sides[ corner ] * half_extent;
    return output;
}

// 線が面より奥にあるか(隠れるか。許し幅は ne/scene_depth.hlsli)
bool hidden( float4 position )
{
    const float line_distance = ne_view.near_plane / max( position.z, 1.0e-7f );
    return ne_behind_scene( g_draw.depth, ne_view.near_plane, int2( position.xy ), line_distance );
}

// 不透明度を掛けた色(premultiplied_alpha で重ねる)。縁は中心からの距離で薄くし、1 ピクセルより細い線は太さの分だけ薄くする
float4 debug_draw_ps( vs_output input ) : SV_Target0
{
    if( g_draw.depth != ne::shader::invalid_index && hidden( input.position ) )
    {
        discard;
    }
    const float half_width = max( input.width, 1.0f ) * 0.5f;
    const float coverage = saturate( half_width + 0.5f - abs( input.side ) ) * saturate( input.width );
    const float alpha = input.color.a * coverage;
    return float4( input.color.rgb * alpha, alpha );
}
