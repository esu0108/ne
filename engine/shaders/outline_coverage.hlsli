// ne.outline のマスクの読み方(outline_flood.hlsl と outline_composite.hlsl が共有する)。
// マスクは MSAA で描いて resolve したもの(見本ごとに r = 覆う、g = 覆って物の陰になっていない を 0 か 1 で書き、平均した)

#ifndef NE_OUTLINE_COVERAGE_HLSLI
#define NE_OUTLINE_COVERAGE_HLSLI

struct outline_coverage
{
    float covered;   // 見本のうち、選んだ物が覆う割合(0〜1)
    float visible;   // 覆う見本のうち、物の陰になっていない割合(覆わなければ 0)
};

outline_coverage outline_coverage_at( Texture2D mask, int2 pixel )
{
    const float2 s = mask.Load( int3( pixel, 0 ) ).rg;
    outline_coverage c;
    c.covered = saturate( s.r );
    c.visible = s.r > 0.0f ? saturate( s.g / s.r ) : 0.0f;
    return c;
}

#endif
