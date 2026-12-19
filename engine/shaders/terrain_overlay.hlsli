// 重ねて描くもの(terrain::terrain_overlay: グリッドと強調)の色。地形(terrain_common.hlsli の terrain_apply_overlay)と、
// 地面として描くもの(ne.foliage の foliage_kind::terrain_overlay の崖の岩など)が使う
#ifndef NE_TERRAIN_OVERLAY_HLSLI
#define NE_TERRAIN_OVERLAY_HLSLI

#include "interop/terrain.h"

// 1 ピクセルが覆う x・z の幅(メートル)。dpdx・dpdy はワールドの位置の画面の x・y の向きの変化
float2 terrain_pixel_footprint( float3 dpdx, float3 dpdy )
{
    return max( abs( dpdx.xz ) + abs( dpdy.xz ), float2( 1e-6f, 1e-6f ) );
}

// o を color に混ぜる。world の x, z で決めるので、上に立つもの(草・岩)にも同じ線が描かれる(縦に切る面として見える)。
// pixel は 1 ピクセルが覆う x・z の幅(線の太さをピクセルで決める)。dry は水の上で 1、水の中で 0(描かない)
float3 terrain_overlay_color( ne::shader::terrain_overlay o, float3 color, float3 world, float2 pixel, float dry )
{
    if( o.grid_opacity <= 0.0f && o.highlight_count == 0u )
    {
        return color;
    }
    if( o.grid_opacity > 0.0f )
    {
        // 一番近い線までの距離(ピクセル)
        const float2 p = ( world.xz - o.grid_origin ) / o.grid_cell;
        const float2 to_line = abs( frac( p + 0.5f ) - 0.5f ) * o.grid_cell / pixel;
        const float on_line = 1.0f - saturate( min( to_line.x, to_line.y ) - o.grid_line_width * 0.5f + 0.5f );   // line は HLSL の予約語
        // マスが画面で小さく見える所(遠く)では消す(min_cell_pixels で消え、その 2 倍で元の濃さ。線が詰まって白っぽく見えない)
        const float cell_pixels = o.grid_cell / max( pixel.x, pixel.y );
        const float density = o.grid_min_cell_pixels > 0.0f ? smoothstep( o.grid_min_cell_pixels, 2.0f * o.grid_min_cell_pixels, cell_pixels ) : 1.0f;
        float reach = 1.0f;
        if( o.grid_radius > 0.0f )
        {
            const float r = length( world.xz - o.grid_focus ) / o.grid_radius;
            reach = 1.0f - smoothstep( 1.0f - o.grid_fade, 1.0f, r );
        }
        color = lerp( color, o.grid_color, on_line * o.grid_opacity * density * reach * dry );
    }

    for( uint i = 0; i < min( o.highlight_count, ne::shader::terrain_max_highlights ); ++i )
    {
        // 長方形の縁までの距離(ピクセル。中が正)
        const ne::shader::terrain_highlight h = o.highlights[ i ];
        const float2 inside = min( world.xz - h.min, h.max - world.xz ) / pixel;
        const float edge = min( inside.x, inside.y );
        const float coverage = saturate( edge + 0.5f );
        const float border = coverage * ( 1.0f - saturate( edge - h.width + 0.5f ) );
        color = lerp( color, h.color, max( coverage * h.fill, border * h.border ) * dry );
    }
    return color;
}

#endif
