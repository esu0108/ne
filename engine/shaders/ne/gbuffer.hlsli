// GBuffer の仕様(書き込みと読み出しの関数)。
// GBuffer を読む側(ライティング、SSAO、ユーザーのパス)は、RT のチャンネルを直接読まず、必ず ne_decode_gbuffer() を通す。
// GBuffer を書く側は ne_encode_gbuffer() を通す。レイアウトを変えるときは、この関数とライティングを1組で差し替える。
//
// レイアウト:
//   gbuffer_a  R8G8B8A8_UNORM_SRGB  rgb: base color   a: マテリアルの AO
//   gbuffer_b  R10G10B10A2_UNORM    rg: 法線(八面体エンコード)  b: roughness  a: 予備
//   gbuffer_c  R8G8B8A8_UNORM       r: metallic  g: specular(非金属の反射率、0.5 で F0 = 0.04)  b: フラグ  a: シェーディングモデル
//   gbuffer_d  R8G8B8A8_UNORM       シェーディングモデルごとの値(default_lit・unlit は 0):
//                                     sheen       rgb: シーンの色(√ で詰める)  a: シーンの粗さ
//                                     clearcoat   r: 強さ  g: 粗さ
//                                     subsurface  rgb: 表面下の色(√ で詰める)  a: 不透明度
//                                     hair        rg: 毛の向き(八面体エンコード)  b: 散乱  a: 逆光
//   scene_color(SV_Target4)          GBuffer を書くときに自己発光とライトマップの間接光を書く。ライティングはここに加える
#ifndef NE_GBUFFER_HLSLI
#define NE_GBUFFER_HLSLI

#include "ne/interop/octahedral.h"

// フラグ(8bit)
static const uint ne_gbuffer_flag_static = 1u << 0;     // 静的なもの(建物・地形など)
static const uint ne_gbuffer_flag_lightmap = 1u << 1;   // 事前計算の間接光を持つ(GBuffer を書くときに scene_color へ加えた)
static const uint ne_gbuffer_flag_ground = 1u << 2;     // 地面として扱うもの(ne.terrain が、重ねて描くグリッドと強調をこの上にも描く)

// シェーディングモデル(material_format::shading_model と同じ番号。知らない番号は default_lit として扱う)
static const uint ne_shading_model_default_lit = 0;   // GGX のスペキュラ + Lambert のディフューズ
static const uint ne_shading_model_unlit = 1;         // 光を受けない(自己発光だけ)
static const uint ne_shading_model_sheen = 2;         // 布(Charlie のシーンを上に重ねる)
static const uint ne_shading_model_clearcoat = 3;     // 上にもう 1 枚の GGX のレイヤー(塗装・ニス)
static const uint ne_shading_model_subsurface = 4;    // 回り込むディフューズ + 薄い所の透過(葉・ろう・肌の簡易版)
static const uint ne_shading_model_hair = 5;          // 髪(Marschner の R・TT・TRT を Karis の近似で)

// 表面の値(マテリアルから取り出し、GBuffer に書くもの)
struct ne_surface
{
    float3 base_color;
    float  ao;            // マテリアルの AO(1 が遮蔽なし)
    float3 normal;        // ワールド空間、正規化済み
    float  roughness;     // 知覚的な roughness(0〜1)
    float  metallic;
    float  specular;      // 非金属の反射率(0.5 で F0 = 0.04)
    float3 emissive;      // 線形、放射輝度
    uint   flags;
    uint   shading_model;
    // シェーディングモデルごとの値(使わないモデルでは 0)
    float3 sheen_color;           // sheen: 線形
    float  sheen_roughness;       // sheen: 知覚的な粗さ
    float  clearcoat;             // clearcoat: 強さ(0〜1)
    float  clearcoat_roughness;   // clearcoat: 知覚的な粗さ
    float3 subsurface_color;      // subsurface: 線形
    float  opacity;               // subsurface: 1 で光が抜けない
    float3 hair_tangent;          // hair: 毛の向き(ワールド空間、正規化済み)
    float  hair_scatter;          // hair: 毛の間で散る光の強さ
    float  hair_backlit;          // hair: 逆光で抜ける光の強さ
};

ne_surface ne_default_surface()
{
    ne_surface s;
    s.base_color = float3( 1.0f, 1.0f, 1.0f );
    s.ao = 1.0f;
    s.normal = float3( 0.0f, 1.0f, 0.0f );
    s.roughness = 0.5f;
    s.metallic = 0.0f;
    s.specular = 0.5f;
    s.emissive = float3( 0.0f, 0.0f, 0.0f );
    s.flags = 0;
    s.shading_model = ne_shading_model_default_lit;
    s.sheen_color = float3( 0.0f, 0.0f, 0.0f );
    s.sheen_roughness = 0.0f;
    s.clearcoat = 0.0f;
    s.clearcoat_roughness = 0.0f;
    s.subsurface_color = float3( 0.0f, 0.0f, 0.0f );
    s.opacity = 1.0f;
    s.hair_tangent = float3( 1.0f, 0.0f, 0.0f );
    s.hair_scatter = 0.0f;
    s.hair_backlit = 0.0f;
    return s;
}

// 単位ベクトル → 八面体の座標を [0, 1]² にしたもの(UNORM のチャンネルに入れる)
float2 ne_gbuffer_oct_encode( float3 n )
{
    return ne::shader::oct_encode( n ) * 0.5f + 0.5f;
}

// ne_gbuffer_oct_encode() の逆。ne::shader::oct_decode() と同じ写像を、z が負の半分の折り返しを分岐なしで求める
// (GBuffer はピクセルごとに読むので速さを取る。丸めが oct_decode() とわずかに違うので別にしておく)
float3 ne_gbuffer_oct_decode( float2 e )
{
    const float2 f = e * 2.0f - 1.0f;
    float3 n = float3( f.x, f.y, 1.0f - abs( f.x ) - abs( f.y ) );
    const float t = saturate( -n.z );
    n.xy += select( n.xy >= 0.0f, float2( -t, -t ), float2( t, t ) );
    return normalize( n );
}

struct ne_gbuffer_output
{
    float4 a     : SV_Target0;
    float4 b     : SV_Target1;
    float4 c     : SV_Target2;
    float4 d     : SV_Target3;
    float4 color : SV_Target4;   // scene_color(自己発光など)
};

// gbuffer_d(シェーディングモデルごとの値)。色は √ で詰めて暗い所の段差を減らす
float4 ne_encode_gbuffer_model( ne_surface s )
{
    if( s.shading_model == ne_shading_model_sheen )
    {
        return float4( sqrt( saturate( s.sheen_color ) ), saturate( s.sheen_roughness ) );
    }
    if( s.shading_model == ne_shading_model_clearcoat )
    {
        return float4( saturate( s.clearcoat ), saturate( s.clearcoat_roughness ), 0.0f, 0.0f );
    }
    if( s.shading_model == ne_shading_model_subsurface )
    {
        return float4( sqrt( saturate( s.subsurface_color ) ), saturate( s.opacity ) );
    }
    if( s.shading_model == ne_shading_model_hair )
    {
        return float4( ne_gbuffer_oct_encode( s.hair_tangent ), saturate( s.hair_scatter ), saturate( s.hair_backlit ) );
    }
    return float4( 0.0f, 0.0f, 0.0f, 0.0f );
}

void ne_decode_gbuffer_model( float4 d, inout ne_surface s )
{
    if( s.shading_model == ne_shading_model_sheen )
    {
        s.sheen_color = d.rgb * d.rgb;
        s.sheen_roughness = d.a;
    }
    else if( s.shading_model == ne_shading_model_clearcoat )
    {
        s.clearcoat = d.r;
        s.clearcoat_roughness = d.g;
    }
    else if( s.shading_model == ne_shading_model_subsurface )
    {
        s.subsurface_color = d.rgb * d.rgb;
        s.opacity = d.a;
    }
    else if( s.shading_model == ne_shading_model_hair )
    {
        s.hair_tangent = ne_gbuffer_oct_decode( d.rg );
        s.hair_scatter = d.b;
        s.hair_backlit = d.a;
    }
}

ne_gbuffer_output ne_encode_gbuffer( ne_surface s )
{
    ne_gbuffer_output o;
    o.a = float4( saturate( s.base_color ), saturate( s.ao ) );
    o.b = float4( ne_gbuffer_oct_encode( s.normal ), saturate( s.roughness ), 0.0f );
    o.c = float4( saturate( s.metallic ), saturate( s.specular ), float( s.flags & 0xFFu ) / 255.0f,
                  float( s.shading_model & 0xFFu ) / 255.0f );
    o.d = ne_encode_gbuffer_model( s );
    o.color = float4( s.emissive, 1.0f );
    return o;
}

ne_surface ne_decode_gbuffer( float4 a, float4 b, float4 c, float4 d )
{
    ne_surface s = ne_default_surface();
    s.base_color = a.rgb;
    s.ao = a.a;
    s.normal = ne_gbuffer_oct_decode( b.rg );
    s.roughness = b.b;
    s.metallic = c.r;
    s.specular = c.g;
    s.emissive = float3( 0.0f, 0.0f, 0.0f );   // scene_color に書き込み済み
    s.flags = uint( c.b * 255.0f + 0.5f );
    s.shading_model = uint( c.a * 255.0f + 0.5f );
    ne_decode_gbuffer_model( d, s );
    return s;
}

// バインドレスの番号(Texture2D)から、ピクセル単位で読む
ne_surface ne_load_gbuffer( Texture2D a, Texture2D b, Texture2D c, Texture2D d, int2 pixel )
{
    return ne_decode_gbuffer( a.Load( int3( pixel, 0 ) ), b.Load( int3( pixel, 0 ) ), c.Load( int3( pixel, 0 ) ), d.Load( int3( pixel, 0 ) ) );
}

// 法線だけを読む(gbuffer_b、ワールド空間、正規化済み)。SSAO など
float3 ne_load_gbuffer_normal( Texture2D b, int2 pixel )
{
    return ne_gbuffer_oct_decode( b.Load( int3( pixel, 0 ) ).rg );
}

#endif
