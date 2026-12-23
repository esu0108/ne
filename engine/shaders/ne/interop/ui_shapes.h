// UI の図形の種類ごとの値を、共通の枠(ui_primitive)に入れる・取り出す関数。C++(ui::draw_list)が入れ、ui.hlsl が取り出す。
//
// ui_primitive はどの種類も同じ 80 バイトで、radii・extra・color2・border_color・texture・border_width・reserved の意味は種類によって違う。
// どこに何を入れるかはこのファイルだけが決め、ほかの所は名前の付いた値(ui_shadow など)で扱う。
// ここに無い種類(box・gradient・image・glyph・plot)は、ui_primitive のメンバーを名前どおりに使う(ui.h の説明)。
#ifndef NE_INTEROP_UI_SHAPES_H
#define NE_INTEROP_UI_SHAPES_H

#include "ne/interop/ui.h"

#ifdef __HLSL_VERSION
#define NE_UI_SHAPE_FN
#else
#include <bit>
#define NE_UI_SHAPE_FN inline
#endif

namespace ne
{
    namespace shader
    {
#ifndef __HLSL_VERSION
        // HLSL の組み込み関数と同じ(float のビットを uint に入れる・取り出す)
        inline uint asuint( float v ) noexcept { return std::bit_cast<uint>( v ); }
        inline float asfloat( uint v ) noexcept { return std::bit_cast<float>( v ); }
        using glm::max;
        using glm::ceil;
#endif

        // --- 図形が指す表の番号(draw_list の区間を写すときに付け直す。切り抜きと変形の番号は clip にあり、種類によらない) ---

        struct ui_table_shift
        {
            uint borders;          // 足す量(引くときは 2^32 で回る)
            uint gradient_stops;
            uint plot_columns;
        };

        NE_UI_SHAPE_FN ui_primitive ui_shift_tables( ui_primitive p, ui_table_shift shift )
        {
            const bool bordered = p.kind == ui_kind_box || p.kind == ui_kind_gradient || p.kind == ui_kind_image;
            if( bordered && p.reserved != 0u )   // 0 は辺ごとの枠線なし
            {
                p.reserved += shift.borders;
            }
            if( p.kind == ui_kind_gradient )
            {
                p.texture += shift.gradient_stops;
            }
            if( p.kind == ui_kind_plot )
            {
                p.texture += shift.plot_columns;
            }
            return p;
        }

        // --- 影(ui_kind_shadow・ui_kind_inset_shadow) ---

        struct ui_shadow
        {
            float4 box;       // 影を落とす四角(min.xy, max.xy)。外側の影はこの外だけ、内側の影はこの中だけに描く
            float4 radii;     // その角の半径
            float2 offset;
            float spread;     // 影の形を広げる量(内側の影なら、影の無い穴を縮める量)
            float sigma;      // ぼかしの σ
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_shadow( ui_primitive p, ui_shadow s )
        {
            p.rect = s.box;
            p.radii = s.radii;
            p.extra = float4( s.offset.x, s.offset.y, s.spread, s.sigma );
            return p;
        }
        NE_UI_SHAPE_FN ui_shadow ui_shadow_of( ui_primitive p )
        {
            ui_shadow s;
            s.box = p.rect;
            s.radii = p.radii;
            s.offset = float2( p.extra.x, p.extra.y );
            s.spread = p.extra.z;
            s.sigma = p.extra.w;
            return s;
        }

        // 広げた角の半径。尖った角は尖ったまま(CSS と同じ)
        NE_UI_SHAPE_FN float ui_spread_radius( float radius, float amount )
        {
            return radius > 0.0f ? max( radius + amount, 0.0f ) : 0.0f;
        }

        // ぼかす前の影の形(外側の影)か、影の無い穴(内側の影)。無くなるほど縮めたら、大きさ 0 の四角を遠くに置く(穴なら全体が影になる)
        struct ui_shadow_shape
        {
            float4 rect;    // min.xy, max.xy
            float4 radii;
        };
        NE_UI_SHAPE_FN ui_shadow_shape ui_shape_of( ui_shadow s, bool inset )
        {
            const float amount = inset ? -s.spread : s.spread;
            ui_shadow_shape shape;
            shape.rect = float4( s.box.x + s.offset.x - amount, s.box.y + s.offset.y - amount, s.box.z + s.offset.x + amount, s.box.w + s.offset.y + amount );
            if( shape.rect.z <= shape.rect.x || shape.rect.w <= shape.rect.y )
            {
                const float away = -1.0e5f;
                shape.rect = float4( s.box.x + away, s.box.y + away, s.box.x + away, s.box.y + away );
            }
            shape.radii = float4( ui_spread_radius( s.radii.x, amount ), ui_spread_radius( s.radii.y, amount ), ui_spread_radius( s.radii.z, amount ),
                                  ui_spread_radius( s.radii.w, amount ) );
            return shape;
        }

        // ぼかしが形の外へ広がる幅(3σ まで)
        NE_UI_SHAPE_FN float ui_shadow_reach( ui_shadow s )
        {
            return ceil( 3.0f * s.sigma );
        }

        // --- 線分(ui_kind_line)。端の形は ui_cap_* ---

        struct ui_line
        {
            float2 from;
            float2 to;
            float half_width;
            uint start_cap;
            uint end_cap;
            float dash;     // 点線の線の長さ(gap が 0 なら実線)
            float gap;
            float phase;    // 始点での模様の位置
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_line( ui_primitive p, ui_line l )
        {
            p.extra = float4( l.from.x, l.from.y, l.to.x, l.to.y );
            p.radii = float4( float( l.start_cap ), float( l.end_cap ), l.dash, l.gap );
            p.border_width = l.half_width;
            p.color2 = asuint( l.phase );
            return p;
        }
        NE_UI_SHAPE_FN ui_line ui_line_of( ui_primitive p )
        {
            ui_line l;
            l.from = float2( p.extra.x, p.extra.y );
            l.to = float2( p.extra.z, p.extra.w );
            l.half_width = p.border_width;
            l.start_cap = uint( p.radii.x );
            l.end_cap = uint( p.radii.y );
            l.dash = p.radii.z;
            l.gap = p.radii.w;
            l.phase = asfloat( p.color2 );
            return l;
        }

        // --- 2次のベジェ曲線(ui_kind_bezier)。始点の色は color、終点の色は border_color ---

        struct ui_bezier
        {
            float2 from;
            float2 control;
            float2 to;
            float half_width;
            uint start_cap;
            uint end_cap;
            uint dash_cap;
            float dash;       // 点線の線の長さ(gap が 0 なら実線)
            float gap;
            float phase;      // 始点での模様の位置
            float arc;        // 曲線の長さ(点線の模様を曲線のパラメータから求める)
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_bezier( ui_primitive p, ui_bezier b )
        {
            p.extra = float4( b.from.x, b.from.y, b.to.x, b.to.y );
            p.radii = float4( b.control.x, b.control.y, b.dash, b.gap );
            p.border_width = b.half_width;
            p.texture = b.start_cap | ( b.end_cap << 8 ) | ( b.dash_cap << 16 );
            p.color2 = asuint( b.phase );
            p.reserved = asuint( b.arc );
            return p;
        }
        NE_UI_SHAPE_FN ui_bezier ui_bezier_of( ui_primitive p )
        {
            ui_bezier b;
            b.from = float2( p.extra.x, p.extra.y );
            b.control = float2( p.radii.x, p.radii.y );
            b.to = float2( p.extra.z, p.extra.w );
            b.half_width = p.border_width;
            b.start_cap = p.texture & 0xFFu;
            b.end_cap = ( p.texture >> 8 ) & 0xFFu;
            b.dash_cap = ( p.texture >> 16 ) & 0xFFu;
            b.dash = p.radii.z;
            b.gap = p.radii.w;
            b.phase = asfloat( p.color2 );
            b.arc = asfloat( p.reserved );
            return b;
        }

        // --- 画像の枠(ui_kind_nine_slice)。texture = 画像、color を掛ける ---

        struct ui_nine_slice
        {
            float4 widths;    // 枠の太さ(左・上・右・下)
            float4 source;    // それに当たる画像の幅(左・上・右・下。画像の大きさを 1 とする)
            float2 tiles;     // 間に並べる横・縦の枚数(0 なら伸ばす)
            uint fill;        // 1 なら真ん中も描く
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_nine_slice( ui_primitive p, ui_nine_slice s )
        {
            p.radii = s.widths;
            p.extra = s.source;
            p.border_color = asuint( s.tiles.x );
            p.border_width = s.tiles.y;
            p.color2 = s.fill;
            return p;
        }
        NE_UI_SHAPE_FN ui_nine_slice ui_nine_slice_of( ui_primitive p )
        {
            ui_nine_slice s;
            s.widths = p.radii;
            s.source = p.extra;
            s.tiles = float2( asfloat( p.border_color ), p.border_width );
            s.fill = p.color2;
            return s;
        }

        // --- 字の縁取りと光彩(ui_kind_glyph_effect)。縁取りの色は color、光彩の色は border_color ---

        struct ui_glyph_effect
        {
            float outline_width;
            float glow_radius;
            float texel;      // 距離の表の 1 点が何ピクセルか
            uint field;       // 距離の表の位置(glyph の texel の番号)
            uint size;        // 距離の表の幅 | 高さ << 16
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_glyph_effect( ui_primitive p, ui_glyph_effect e )
        {
            p.border_width = e.outline_width;
            p.radii = float4( e.glow_radius, e.texel, 0.0f, 0.0f );
            p.texture = e.field;
            p.color2 = e.size;
            return p;
        }
        NE_UI_SHAPE_FN ui_glyph_effect ui_glyph_effect_of( ui_primitive p )
        {
            ui_glyph_effect e;
            e.outline_width = p.border_width;
            e.glow_radius = p.radii.x;
            e.texel = p.radii.y;
            e.field = p.texture;
            e.size = p.color2;
            return e;
        }

        // --- 後ろをぼかした色(ui_kind_backdrop)。rect・radii が角丸の四角、color の不透明度を掛ける ---

        struct ui_backdrop
        {
            float sigma;         // ぼかしの σ(ピクセル)
            float brightness;    // 明るさの倍率
            float saturation;    // 彩度の倍率
            // ここから下は ne.ui が書く
            float scale;         // 1 / 縮めた割合
            uint2 origin;        // ぼかした範囲の左上(描く先のピクセル)
            uint2 texels;        // その縮めた後の大きさ(0 なら描かない)
        };

        NE_UI_SHAPE_FN ui_primitive ui_pack_backdrop( ui_primitive p, ui_backdrop b )
        {
            p.extra = float4( b.sigma, b.brightness, b.saturation, b.scale );
            p.color2 = b.origin.x | ( b.origin.y << 16 );
            p.border_color = b.texels.x | ( b.texels.y << 16 );
            return p;
        }
        NE_UI_SHAPE_FN ui_backdrop ui_backdrop_of( ui_primitive p )
        {
            ui_backdrop b;
            b.sigma = p.extra.x;
            b.brightness = p.extra.y;
            b.saturation = p.extra.z;
            b.scale = p.extra.w;
            b.origin = uint2( p.color2 & 0xFFFFu, p.color2 >> 16 );
            b.texels = uint2( p.border_color & 0xFFFFu, p.border_color >> 16 );
            return b;
        }
    }
}

#endif
