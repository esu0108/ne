#pragma once

// CPU の画像(RGBA)と、大きさの変更・mip・色の空間の変換。アセットの変換(ne_cook)とツール(アイコン)が使う。
//
// - rgba8: 8bit の RGBA。色が sRGB か線形かは使う側が決める(encoding)。不透明度は掛けていない
// - rgba32f: 浮動小数の RGBA。補間と平均はこちらでする(色は線形、不透明度を掛けてから。color_* の関数がそうする)
// - resize: 分けて横と縦にかけるテントのフィルター。広げるときは双線形と同じ、縮めるときは幅を倍率に合わせて広げる
//   (双線形のまま大きく縮めると、間の画素を飛ばしてちらつく)

#include "ne/core/types.h"

#include <cstddef>
#include <vector>

namespace ne::image
{
    struct rgba8
    {
        u32 width = 0;
        u32 height = 0;
        std::vector<u8> pixels;   // 画素の値(width × height × 4。上の行から順に RGBA)

        bool empty() const noexcept { return width == 0 || height == 0; }
        u8* at( u32 x, u32 y ) noexcept { return &pixels[ ( static_cast<std::size_t>( y ) * width + x ) * 4 ]; }
        const u8* at( u32 x, u32 y ) const noexcept { return &pixels[ ( static_cast<std::size_t>( y ) * width + x ) * 4 ]; }
    };

    struct rgba32f
    {
        u32 width = 0;
        u32 height = 0;
        std::vector<float> pixels;   // 画素の値(width × height × 4。上の行から順に RGBA)

        bool empty() const noexcept { return width == 0 || height == 0; }
        float* at( u32 x, u32 y ) noexcept { return &pixels[ ( static_cast<std::size_t>( y ) * width + x ) * 4 ]; }
        const float* at( u32 x, u32 y ) const noexcept { return &pixels[ ( static_cast<std::size_t>( y ) * width + x ) * 4 ]; }
    };

    // 8bit の RGB の値の意味(不透明度はいつも線形)
    enum class encoding
    {
        srgb,     // 色(sRGB の伝達関数。浮動小数では線形にする)
        linear,   // データ(粗さ・金属・法線など。そのまま 0〜1)
    };

    float srgb_to_linear( float value ) noexcept;
    float linear_to_srgb( float value ) noexcept;   // 線形の値を sRGB の値にする(0〜1 に収める)

    rgba32f to_float( const rgba8& pixels, encoding rgb );
    rgba8 to_rgba8( const rgba32f& pixels, encoding rgb );   // 浮動小数の画像を 8bit の画像にする(0〜1 に収めて丸める。rgb は RGB の値の意味)

    void premultiply( rgba32f& pixels ) noexcept;
    void unpremultiply( rgba32f& pixels ) noexcept;   // RGB を不透明度で割り、掛ける前の色に戻す(不透明度が 0 の画素の色は 0)

    // 大きさを変える(4 つの値を別々に補間する。色なら先に premultiply する)。どちらかが 0 なら空
    rgba32f resize( const rgba32f& pixels, u32 width, u32 height );
    // 次の mip(幅と高さを半分、1 より小さくしない。2×2 の平均。奇数の辺は端を繰り返す)
    rgba32f half_size( const rgba32f& pixels );

    // 透明の余白を足して正方形にする(絵は真ん中)
    rgba8 pad_to_square( const rgba8& pixels );

    // 色の画像(sRGB、不透明度あり)の大きさを変える。線形の空間で、不透明度を掛けて補間する
    rgba8 color_resize( const rgba8& pixels, u32 width, u32 height );
    // 色の画像の mip を 1x1 まで作る(先頭は image そのもの)。同じく線形の空間で、不透明度を掛けて平均する
    std::vector<rgba8> color_mips( const rgba8& pixels );
}
