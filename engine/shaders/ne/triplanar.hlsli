// ワールドの位置を x・y・z の軸から投影してテクスチャを読む(triplanar)ときの共通の決まり。地形のレイヤー(terrain_material.hlsli)と
// 植物(foliage.hlsl の foliage_kind::triplanar)が同じ読み方をするので、同じテクスチャなら境目で模様がつながる
#ifndef NE_TRIPLANAR_HLSLI
#define NE_TRIPLANAR_HLSLI

// 繰り返しを目立たなくする大きな模様: uv を far_scale 倍にずらして読んだ色を far_amount の割合で混ぜる
static const float ne_triplanar_far_scale = 0.237f;
static const float ne_triplanar_far_offset = 0.31f;
static const float ne_triplanar_far_amount = 0.3f;
// 割合がこれより小さい投影は読まない
static const float ne_triplanar_min_weight = 0.02f;

// 投影の割合(法線の向きの 4 乗から決める。足して 1)。読むのは割合の大きい 2 つだけ(biplanar。3 方向の 2/3 の読み込み):
// 一番小さい割合を 3 つから引くので、2 番目と 3 番目が入れ替わる所で 2 番目の割合が 0 になり、模様が途切れない。
// 残った割合が ne_triplanar_min_weight より小さい投影も 0(読まない)
float3 ne_triplanar_weights( float3 n )
{
    float3 w = pow( abs( n ), 4.0f );
    w -= min( w.x, min( w.y, w.z ) );
    if( w.x + w.y + w.z <= 1e-6f )
    {
        return float3( 0.0f, 1.0f, 0.0f );   // 3 つの軸から同じ角度(どれを読んでも同じ)
    }
    w /= w.x + w.y + w.z;
    w *= step( ne_triplanar_min_weight, w );
    return w / ( w.x + w.y + w.z );
}

// 1 つの軸の投影。uv は x の軸が zy、y の軸が xz、z の軸が xy。tangent・bitangent は u・v が増えるワールドの向き
// (法線マップの x・y をこの向きへ足す)
struct ne_triplanar_axis
{
    float2 uv;
    float2 uv_dx;   // 画面の x・y の向きの uv の変化(ミップ)
    float2 uv_dy;
    float3 tangent;
    float3 bitangent;
};

// p・dx・dy はテクスチャの単位にしたワールドの位置と、その画面の x・y の向きの変化
ne_triplanar_axis ne_triplanar_project( uint axis, float3 p, float3 dx, float3 dy )
{
    ne_triplanar_axis a;
    if( axis == 0u )
    {
        a.uv = p.zy;
        a.uv_dx = dx.zy;
        a.uv_dy = dy.zy;
        a.tangent = float3( 0.0f, 0.0f, 1.0f );
        a.bitangent = float3( 0.0f, 1.0f, 0.0f );
    }
    else if( axis == 1u )
    {
        a.uv = p.xz;
        a.uv_dx = dx.xz;
        a.uv_dy = dy.xz;
        a.tangent = float3( 1.0f, 0.0f, 0.0f );
        a.bitangent = float3( 0.0f, 0.0f, 1.0f );
    }
    else
    {
        a.uv = p.xy;
        a.uv_dx = dx.xy;
        a.uv_dy = dy.xy;
        a.tangent = float3( 1.0f, 0.0f, 0.0f );
        a.bitangent = float3( 0.0f, 1.0f, 0.0f );
    }
    return a;
}

// 大きな模様の uv
float2 ne_triplanar_far_uv( float2 uv )
{
    return uv * ne_triplanar_far_scale + ne_triplanar_far_offset;
}

#endif
