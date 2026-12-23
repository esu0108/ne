// 物体が、先に描いた深度に隠れているか(遮蔽カリング)。1 つずつ描くかを決める compute(ne.terrain_grass・ne.foliage)が使う。
//   #include "ne/occlusion.hlsli"
//   if( ne_occluded( float4( center, radius ), g_frame.pyramid ) ) { return; }
// ビュー(ne_view)のカメラから見て調べるので、影のカスケードには使えない。判定は ne/interop/occlusion.h
#ifndef NE_OCCLUSION_HLSLI
#define NE_OCCLUSION_HLSLI

#include "ne/bindless.hlsli"
#include "ne/view.hlsli"

#include "ne/interop/occlusion.h"

// ne_view のカメラと、バインドレスの深度のピラミッド
struct ne_view_pyramid
{
    uint index;

    float4 clip( float3 world ) { return mul( ne_view.view_projection, float4( world, 1.0f ) ); }
    float2 viewport() { return ne_view.viewport_size; }
    uint3 size( uint mip )
    {
        uint3 s;
        g_textures[ index ].GetDimensions( mip, s.x, s.y, s.z );
        return s;
    }
    float farthest( uint2 cell, uint mip ) { return g_textures[ index ].Load( int3( cell, mip ) ).r; }
};

// sphere(xyz が中心、w が半径。ワールド)が隠れているか。pyramid は一番奥の深度のピラミッド(render::depth_pyramid::keep::farthest)の
// バインドレス番号。invalid_index なら調べない(隠れていない)
bool ne_occluded( float4 sphere, uint pyramid )
{
    if( pyramid == ne::shader::invalid_index )
    {
        return false;
    }
    ne_view_pyramid p;
    p.index = pyramid;
    return ne::shader::occlusion::occluded( p, sphere );
}

#endif
