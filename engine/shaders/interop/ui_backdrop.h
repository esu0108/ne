// ui_backdrop.hlsl と ne.ui(src/ui/ui_backdrop.cpp)が共有する定義: 後ろをぼかす(CSS の backdrop-filter)ための縮小とぼかし
#ifndef NE_INTEROP_UI_BACKDROP_H
#define NE_INTEROP_UI_BACKDROP_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_BACKDROP_FN
#else
#define NE_BACKDROP_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const uint ui_backdrop_group_size = 8;   // 8x8 ピクセル

        // 読む値を、UI を混ぜる値(sRGB の値)に直す方法(ui_backdrop_down_constants::encoding)
        static const uint ui_backdrop_encoded = 0;   // そのまま(sRGB の変換をしないビュー、前の縮小の結果)
        static const uint ui_backdrop_linear = 1;    // 線形(sRGB の形式のテクスチャ)
        static const uint ui_backdrop_hdr = 2;       // scene_color(線形、1 = 紙の白)に ui_overlay を重ねた色(HDR10。ne.compose と同じ混ぜ方)

        // 縮小(ルート定数 b0)
        struct ui_backdrop_down_constants
        {
            uint source;        // 読むテクスチャ。invalid_index なら黒
            uint overlay;       // ui_overlay(ui_backdrop_hdr のとき)
            uint encoding;      // ui_backdrop_*
            uint factor;        // 1 辺を何分の 1 にするか(1 / 2 / 4)
            float2 origin;      // 読む範囲の左上(ピクセル)
            float2 size;        // 読む範囲の大きさ(ピクセル)。外は読まない
            uint2 texels;       // 書く大きさ(ピクセル)
            float2 texel_size;  // 1 / 読むテクスチャの大きさ
            float scale;        // ui_backdrop_hdr: 紙の白 / UI の白
            float maximum;      // ui_backdrop_hdr: 出せる一番明るい値(1 = 紙の白)
        };
        NE_SHADER_SIZE( ui_backdrop_down_constants, 56 );

        // 縦か横のガウスぼかし(ルート定数 b0)
        struct ui_backdrop_blur_constants
        {
            uint source;
            uint vertical;      // 1 なら縦
            uint2 texels;       // 範囲の大きさ(ピクセル。テクスチャはこれより大きいことがある)
            float2 texel_size;  // 1 / 読むテクスチャの大きさ
            float sigma;        // ぼかしの σ(ピクセル)
            uint reserved;
        };
        NE_SHADER_SIZE( ui_backdrop_blur_constants, 32 );

        // 0〜size の外の位置を、端で折り返して中へ戻す(要素の外の色を混ぜない。CSS と同じ)
        NE_BACKDROP_FN float ui_backdrop_mirror( float x, float size )
        {
#ifndef __HLSL_VERSION
            using glm::abs;
            using glm::clamp;
            using glm::floor;
#endif
            const float period = 2.0f * size;
            const float wrapped = x - floor( x / period ) * period;
            const float inside = size - abs( wrapped - size );
            return clamp( inside, 0.5f, size - 0.5f );   // 端のピクセルの中心より外は読まない
        }
    }
}

#endif
