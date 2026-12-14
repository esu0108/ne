// UI の描画(ui.hlsl、ne.ui、ui::draw_list)が共有する定義。
//
// 座標はピクセル(左上が原点、右・下が正)。色は RGBA8 の sRGB で、不透明度を掛けていない値
// (r が最下位バイト。ui::color::packed())。ne.ui は sRGB の値のまま混ぜる(ブラウザやデザインツールと同じ見た目)。
#ifndef NE_INTEROP_UI_H
#define NE_INTEROP_UI_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 図形の種類(ui_primitive::kind)
        static const uint ui_kind_box = 0;        // 角丸の四角(単色。枠線つきも)
        static const uint ui_kind_gradient = 1;   // 角丸の四角(2色の線形グラデーション)
        static const uint ui_kind_image = 2;      // 角丸の四角に画像を貼る(color を掛ける)
        static const uint ui_kind_shadow = 3;     // 角丸の四角をぼかした影
        static const uint ui_kind_glyph = 4;      // 字(輪郭のデータを Slug の方法で塗る。color を掛ける)
        static const uint ui_kind_line = 5;       // 線分(太さと端の形。color)
        static const uint ui_kind_glyph_effect = 7;   // 字の縁取りと光彩(輪郭からの距離の表。縁取りは color、光彩は border_color)
        static const uint ui_kind_plot = 6;       // グラフ(列ごとの最小・最大と両端の表。線は color、基準線までの塗りは border_color)
        static const uint ui_kind_bezier = 8;     // 2次のベジェ曲線(太さと端の形。始点の色 color から終点の色 border_color へ)

        // 線の端の形(ui_kind_line の radii.x = 始点、radii.y = 終点)。
        // 点線: radii.z = 線の長さ、radii.w = 隙間(0 なら実線)、color2 = 始点での模様の位置(float のビット)。
        // 点線の線・隙間の端にも同じ端の形を使う(round で線の長さ 0 なら丸い点)
        static const uint ui_cap_butt = 0;     // 端で切る
        static const uint ui_cap_round = 1;    // 半円
        static const uint ui_cap_square = 2;   // 太さの半分だけ延ばして切る
        static const uint ui_cap_joint = 3;    // ベジェ曲線の、隣の2次曲線とのつなぎ目(端の向きの平面でピクセルを分け合う)

        static const uint ui_plot_max_reach = 4;           // グラフの線を太らせるとき見る隣の列の数(線の太さは 2 × これ まで)
        static const uint ui_distance_field_spread = 12;   // ui::distance_field_spread と同じ(字の距離の表が外へ持つ点の数)

        // 図形1つ(インスタンス1つ。4頂点の三角形ストリップ)
        struct ui_primitive
        {
            float4 rect;     // min.x, min.y, max.x, max.y。影なら影の形(ずらし・広げた後)
            float4 radii;    // 角の半径: 左上、右上、右下、左下(辺の長さに収まるように縮めてある)
            float4 extra;    // image: UV の min.xy, max.xy / gradient: 始点 xy、終点 xy(ピクセル)
                             // glyph: rect の左上・右下に当たるフォントの単位の座標(x0, y_top, x1, y_bottom。y は上が正)
                             // line: 始点 xy、終点 xy(ピクセル)
                             // plot: x = 表の 0 番の列の左端(ピクセル、整数)、y = 基準線の y(ピクセル)
                             // glyph_effect: radii.x = 光彩の半径(ピクセル)、radii.y = 距離の表の 1 点のピクセル、
                             //   color2 = 表の幅 | 高さ << 16、texture = 表の位置(glyph の texel の番号)、border_width = 縁取りの太さ
                             // bezier: extra = 始点 xy・終点 xy、radii.xy = 制御点、radii.zw = 点線の線の長さと隙間、
                             //   color2 = 始点での模様の位置(float のビット)、texture = 始点の端の形 | 終点の端の形 << 8 | 点線の端の形 << 16、
                             //   reserved = 曲線の長さ(float のビット。点線の模様を t から求める)、border_width = 太さの半分
            uint color;          // 塗り(image は掛ける色、gradient は始点の色、shadow は影の色)
            uint color2;         // gradient の終点の色 / plot: 表の列の数
            uint border_color;
            uint texture;        // image: Texture2D のバインドレス番号 / glyph: 輪郭のデータの位置(glyph の texel の番号)
                                 // plot: 表の先頭(列の番号。1 列は float4 = 上端の y、下端の y、左端での y、右端での y)
            float border_width;  // 枠線の太さ(内側に描く)。shadow はぼかしの σ、line / plot は線の太さの半分
            uint clip;           // 下位 16 bit: 切り抜きの番号(ui_clip の添字。0 は切り抜きなし)。
                                 // 上位 16 bit: 変形の番号(ui_transform の添字。0 は変形なし)。0 でなければ、rect などの座標は
                                 // 変形の前の座標(自分の座標)で、頂点シェーダーが行列で移す(回転。ピクセルシェーダーは自分の座標で形を求める)
            uint kind;           // ui_kind_*
            uint reserved;       // box / gradient / image: 辺ごとの枠線(ui_border の添字。0 なら border_width と border_color の 4 辺同じ枠線)
                                 // bezier: 曲線の長さ(上の extra の説明)
        };
        NE_SHADER_SIZE( ui_primitive, 80 );

        // 辺ごとに太さか色が違う枠線(ui_primitive::reserved が添字。0 番は使わない)。内側に描き、角は外側の角と内側の角を結ぶ線で
        // 隣の辺と分ける(CSS と同じ)。太さ 0 の辺は描かない
        struct ui_border
        {
            float4 widths;   // 上、右、下、左(ピクセル)
            uint4 colors;    // 上、右、下、左
        };
        NE_SHADER_SIZE( ui_border, 32 );

        static const uint ui_clip_mask = 0xFFFFu;   // ui_primitive::clip の切り抜きの番号
        static const uint ui_transform_shift = 16;  // ui_primitive::clip の変形の番号の位置

        // 切り抜き: 角丸の四角(rect, radii)と、外側の切り抜きを重ねた矩形(bounds)の両方の内側だけを残す
        struct ui_clip
        {
            float4 rect;      // min.x, min.y, max.x, max.y(transform が 0 でなければ、その変形の前の座標)
            float4 radii;     // 左上、右上、右下、左下
            float4 bounds;    // rect(を変形して囲んだ矩形)と外側の切り抜きの矩形の重なり(draw_list の座標)
            uint transform;   // 変形の番号(ui_transform の添字。0 は変形なし。回った切り抜き)
            uint reserved0;
            uint reserved1;
            uint reserved2;
        };
        NE_SHADER_SIZE( ui_clip, 64 );

        // 変形(回転を含むアフィン変換)。draw_list の座標 = x_axis × x + y_axis × y + offset
        struct ui_transform
        {
            float4 axes;      // x_axis.xy, y_axis.xy
            float4 offsets;   // offset.xy, 逆変換の offset.xy
            float4 inverse;   // 逆変換の x_axis.xy, y_axis.xy
        };
        NE_SHADER_SIZE( ui_transform, 48 );

        // 3D 空間の板(ne.ui の "ui.world" のパス)の深度の扱い(ui_panel::depth_mode。ui::world_ui_depth と同じ値)
        static const uint ui_depth_test = 0;     // 物の陰は描かない
        static const uint ui_depth_fade = 1;     // 物の陰は occluded_opacity を掛けて薄く描く
        static const uint ui_depth_always = 2;   // 深度を比べない(いつも手前)

        static const uint ui_no_panel = 0xFFFFFFFFu;   // ui_constants::panel: 画面の UI

        // 3D 空間の板1枚。図形の座標(板のピクセル。左上が原点、右・下が正)をクリップ空間へ移す行列と、深度の扱い
        struct ui_panel
        {
            float4 to_clip_x;   // クリップ空間の x = dot( to_clip_x, float4( ピクセル, 0, 1 ) )(行列の行)
            float4 to_clip_y;
            float4 to_clip_z;
            float4 to_clip_w;
            float margin;            // 境界を滑らかにするため四角を広げる量(板のピクセル。画面の 1 ピクセルが板の何ピクセルか)
            uint depth_mode;         // ui_depth_*
            float occluded_opacity;  // ui_depth_fade で物の陰に掛ける不透明度
            uint reserved;
        };
        NE_SHADER_SIZE( ui_panel, 80 );

        // ルート定数(b0)
        struct ui_constants
        {
            uint buffer;             // 図形と切り抜きの ByteAddressBuffer(バインドレス番号)
            uint primitive_offset;   // 図形の先頭(バイト)
            uint clip_offset;        // 切り抜きの表の先頭(バイト)
            uint glyphs;             // 字の輪郭のデータの ByteAddressBuffer(バインドレス番号。8 バイトで1つの texel)
            float2 pixel_to_ndc;     // ( 2 / 幅, -2 / 高さ )(画面の UI)
            uint plot_offset;        // グラフの列の表の先頭(buffer の中のバイト)
            uint panel;              // 3D 空間の板(ui_panel)の先頭(buffer の中のバイト)。ui_no_panel なら画面の UI
            uint depth;              // scene_depth の Texture2D(バインドレス番号。板の深度を比べる。無ければ invalid_index)
            uint transform_offset;   // 変形の表(ui_transform)の先頭(buffer の中のバイト)
            uint linear_output;      // 1 なら sRGB の RTV(ハードウェアが符号化する)に書く: 出す色を線形に直す(バックバッファでない sRGB の描く先)
            uint border_offset;      // 辺ごとの枠線の表(ui_border)の先頭(buffer の中のバイト)
        };
        NE_SHADER_SIZE( ui_constants, 48 );
    }
}

#endif
