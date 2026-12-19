// テクスチャの繰り返し(同じ模様が等間隔に並んで見える)を崩す: 六角形のタイル(Mikkelsen の hex-tiling と同じ形)ごとに uv を乱数でずらし、
// その点を囲む 3 つの六角形の読み方を、六角形の真ん中ほど強く混ぜる。ずらすだけなので法線マップの向きはそのまま、
// 画面の向きの変化(ミップ)も同じ。割合の小さい読み方は読まなくてよい(ne_untile_tap_used)。
// uv は繰り返しの単位(1 で 1 回)
#ifndef NE_TEXTURE_UNTILE_HLSLI
#define NE_TEXTURE_UNTILE_HLSLI

// 六角形の大きさ(繰り返しの単位。1 回の繰り返しの中に 1〜2 個の六角形)
static const float ne_untile_cell = 0.7f;

struct ne_untile_taps
{
    float2 offset[ 3 ];
    float weight[ 3 ];   // 足して 1
};

float2 ne_untile_hash2( int2 p )
{
    uint n = asuint( p.x ) * 1597334677u ^ asuint( p.y ) * 3812015801u;
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    const uint m = n * 2654435761u + 40503u;
    return float2( float( n & 0xffffu ), float( m >> 16 ) ) / 65535.0f;
}

ne_untile_taps ne_untile( float2 uv )
{
    // 三角形の格子(六角形の真ん中が頂点)。点を囲む三角形の 3 つの頂点と重心の重み
    const float2 p = uv / ne_untile_cell * 3.4641016f;   // 2√3
    const float2 skewed = float2( p.x - 0.57735027f * p.y, 1.15470054f * p.y );
    const int2 base = int2( floor( skewed ) );
    const float2 f = skewed - floor( skewed );
    const float z = 1.0f - f.x - f.y;
    const float s = z < 0.0f ? 1.0f : 0.0f;
    const float s2 = 2.0f * s - 1.0f;
    float3 w = float3( -z * s2, s - f.y * s2, s - f.x * s2 );
    const int2 v1 = base + int2( int( s ), int( s ) );
    const int2 v2 = base + int2( int( s ), 1 - int( s ) );
    const int2 v3 = base + int2( 1 - int( s ), int( s ) );
    // 真ん中ほど強く(境目の混ざる幅を狭くして、模様がぼやけないように)
    w = w * w * w;
    w /= w.x + w.y + w.z;
    ne_untile_taps t;
    t.offset[ 0 ] = ne_untile_hash2( v1 );
    t.offset[ 1 ] = ne_untile_hash2( v2 );
    t.offset[ 2 ] = ne_untile_hash2( v3 );
    t.weight[ 0 ] = w.x;
    t.weight[ 1 ] = w.y;
    t.weight[ 2 ] = w.z;
    return t;
}

// この読み方を読むか(割合が小さければ読まない。読まない分は残りの割合で足して 1 にする: ne_untile_used_sum)
bool ne_untile_tap_used( ne_untile_taps t, uint i )
{
    return t.weight[ i ] > 0.02f;
}

float ne_untile_used_sum( ne_untile_taps t )
{
    float sum = 0.0f;
    for( uint i = 0u; i < 3u; ++i )
    {
        sum += ne_untile_tap_used( t, i ) ? t.weight[ i ] : 0.0f;
    }
    return max( sum, 1e-4f );
}

#endif
