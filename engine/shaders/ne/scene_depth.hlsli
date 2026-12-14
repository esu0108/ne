// scene_depth(reversed-Z・遠方無限、TAA のジッター付き)と、ジッターの無い射影で描いた物の奥行きを比べる
// (ne.debug_draw の隠れる線、ne.outline の物の陰の部分)。
#ifndef NE_SCENE_DEPTH_HLSLI
#define NE_SCENE_DEPTH_HLSLI

#include "ne/bindless.hlsli"

// 空(何も描かれていない)の奥行き。描く物はいつも手前になる
static const float ne_sky_distance = 3.0e38f;

// scene_depth のピクセルの奥行き(空 = 深度 0 は無限遠。範囲の外の Load も 0 を返すので空として扱う)
float ne_scene_distance( uint depth_texture, float near_plane, int2 pixel )
{
    const float depth = g_textures[ depth_texture ].Load( int3( pixel, 0 ) ).r;
    return depth > 0.0f ? near_plane / depth : ne_sky_distance;
}

// 奥行き distance の点が、ピクセル pixel の面より奥にあるか(隠れるか)。許し幅は面の奥行き scene に対して
//   min( scene * depth_bias_ratio + slope * jitter_slope_scale, scene * max_tolerance_ratio )
// slope は隣のピクセルとの奥行きの差(いちばん大きいもの)
bool ne_behind_scene( uint depth_texture, float near_plane, int2 pixel, float distance )
{
    // 深度の精度の誤差の分(奥行きの割合)。経験で決めた値
    const float depth_bias_ratio = 0.002f;
    // ジッターで面の奥行きが動く分。ジッターは最大半ピクセルなので、隣との差の 0.5 倍で足りるが、
    // 面の向きが隣とで変わるところ(曲面)の分も見込んで大きめにする
    const float jitter_slope_scale = 1.5f;
    // 許し幅の上限(奥行きの割合)。輪郭では隣が遠くの物で差が大きく、上限が無いと奥の物が手前に漏れて見える。経験で決めた値
    const float max_tolerance_ratio = 0.25f;

    const float scene = ne_scene_distance( depth_texture, near_plane, pixel );
    if( scene >= ne_sky_distance )
    {
        return false;
    }
    float slope = 0.0f;
    const int2 offsets[ 4 ] = { int2( 1, 0 ), int2( -1, 0 ), int2( 0, 1 ), int2( 0, -1 ) };
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const float neighbor = ne_scene_distance( depth_texture, near_plane, pixel + offsets[ i ] );
        if( neighbor < ne_sky_distance )
        {
            slope = max( slope, abs( neighbor - scene ) );
        }
    }
    const float tolerance = min( scene * depth_bias_ratio + slope * jitter_slope_scale, scene * max_tolerance_ratio );
    return distance > scene + tolerance;
}

#endif
