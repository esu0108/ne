// reflections_trace.hlsl / reflections_denoise.hlsl と ne.reflections(features/reflections.cpp)が共有する定義。
// 見本の場所と、粗さで弱める重みは C++ でも同じ式を使う(テストで確認する)。
//
// 段の間のテクスチャ(トレースの大きさ、RGBA16F):
//   トレースの出力   rgb = 入ってくる放射輝度、a = 当たった距離(当たらなければ max_distance)
//   時間方向の出力   rgb = 混ぜた放射輝度、    a = 混ぜた履歴の長さ(フレーム)
//   空間方向の出力   入力の a をそのまま
//   どの段も、調べないピクセル(何も無い・光を受けない・粗すぎる)は a = reflections_empty(reflections_present() で見分ける)
//   ガイド(トレースが書く、RGBA16F) = 受け持つ元のピクセルのカメラの前方向の距離(0 は値が無い)、法線(八面体 2 つ)、粗さ
//   どこで求めたか(トレースが書く、R8_UNORM。デバッグ用) = reflections_source_* ÷ reflections_source_count
#ifndef NE_INTEROP_REFLECTIONS_H
#define NE_INTEROP_REFLECTIONS_H

#include "interop/bake_lighting.h"
#include "ne/interop/raytracing.h"

#ifdef __HLSL_VERSION
#define NE_REFLECTIONS_FN
#else
#define NE_REFLECTIONS_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const uint reflections_group_size = 8;   // 8x8 ピクセル

        static const float reflections_empty = -1.0f;   // 段の間のテクスチャの a: 値が無い

        // どの段も読むフレームの定数(b1 の頭)
        struct reflections_frame
        {
            uint2 sub_pixel;          // トレースのピクセルが受け持つ、元の大きさの区画の中の場所(フレームごとに回す)
            uint  scale;              // 元の大きさ ÷ トレースの大きさ(1 か 2)
            uint  seed;               // 見本をずらす番号
            float max_roughness;      // これより粗い面は重みを下げ、max_roughness + fade で 0
            float fade;
            float max_distance;       // レイの長さの上限(何にも当たらなければ空)
            uint  shadow_rays;        // 当たった面の太陽の影をレイで調べる(0 / 1)
            float history_limit;      // 混ぜる履歴の長さの上限(フレーム)
            uint  full_width;         // 元の大きさ(scene_depth)
            uint  full_height;
            uint  padding;
        };
        NE_SHADER_SIZE( reflections_frame, 48 );

        // 画面内のレイ(トレースのフレームの定数の一部)。pyramid が invalid_index なら画面内を探さない(method = raytrace)。
        // 画面内で当たった面は GBuffer から色を付ける(DXR で当たった面と同じ式。影は影のマップ、無ければ影のレイ)
        struct reflections_screen
        {
            uint  pyramid;           // 深度のピラミッド(ne/interop/screen_trace.h の level 1〜)
            uint  pyramid_levels;
            uint  gbuffer_a;         // 当たった面: 基本色・AO
            uint  gbuffer_d;         // 当たった面: シェーディングモデルごとの値
            uint  color;             // scene_color(GBuffer の段が書いた自己発光とライトマップの光)
            uint  shadow_cascades;   // 太陽の影(無ければ invalid_index)
            uint  shadow_map;
            uint  steps;             // マーチの上限
            float thickness;         // 当たりとみなす厚み(m。遠い面は reflections.hlsli の割合で広げる)
            uint  previous_source;   // hybrid: 前のフレームの reflection_source(無ければ invalid_index)。DXR で求めた所は画面内を探さない
            uint  padding1;
            uint  padding2;
        };
        NE_SHADER_SIZE( reflections_screen, 48 );

        // トレースのフレームの定数(b1)。当たった面の光と画面内のレイはトレースだけが使う
        struct reflections_trace_frame
        {
            reflections_frame  frame;
            bake_lighting      lighting;   // light_probes が invalid_index なら環境光だけ
            reflections_screen screen;
        };
        NE_SHADER_SIZE( reflections_trace_frame, 320 );

        // トレースが書く、反射をどこで求めたか(reflection_source。R8_UNORM に 値 ÷ reflections_source_count で書く)
        static const uint reflections_source_none = 0;     // 調べない(何も無い・光を受けない・粗すぎる)
        static const uint reflections_source_screen = 1;   // 画面内で当たった
        static const uint reflections_source_ray = 2;      // DXR で当たった
        static const uint reflections_source_sky = 3;      // 何にも当たらない(空)
        static const float reflections_source_count = 3.0f;

        // ルート定数(b0)。段ごとに 1 つ
        struct reflections_trace_constants
        {
            raytracing_scene scene;   // DXR のトレースだけが読む(画面内だけのトレースでは空)
            uint gbuffer_b;
            uint gbuffer_c;
            uint depth;
            uint width;    // トレースの大きさ
            uint height;
        };
        NE_SHADER_SIZE( reflections_trace_constants, 44 );

        struct reflections_temporal_constants
        {
            uint input;     // トレースの出力
            uint guide;
            uint history;   // 前のフレームの時間方向の出力(無ければ invalid_index)
            uint motion;    // motion_vectors(無ければ invalid_index)
            uint width;     // トレースの大きさ
            uint height;
        };
        NE_SHADER_SIZE( reflections_temporal_constants, 24 );

        struct reflections_spatial_constants
        {
            uint input;
            uint guide;
            uint width;     // トレースの大きさ
            uint height;
            uint step;      // 見本の間隔(1, 2, 4, ...)
        };
        NE_SHADER_SIZE( reflections_spatial_constants, 20 );

        struct reflections_upsample_constants
        {
            uint input;
            uint guide;
            uint gbuffer_b;   // 書くピクセルの面(元の大きさ)
            uint gbuffer_c;
            uint depth;
            uint width;       // 読むトレースの大きさ(書く大きさは reflections_frame の full_width / full_height)
            uint height;
            uint history_lengths;   // 入力の a が履歴の長さ(時間方向を通った)なら 1。粗い面は履歴が短いうち重みを下げる
        };
        NE_SHADER_SIZE( reflections_upsample_constants, 32 );

#ifndef __HLSL_VERSION
        using glm::min;
#endif


        // フレーム frame の、scale × scale の区画の中のトレースする場所(scale 2 なら 4 フレームで区画を一巡する)
        NE_REFLECTIONS_FN uint2 reflections_sub_pixel( uint frame, uint scale )
        {
            if( scale < 2u )
            {
                return uint2( 0u, 0u );
            }
            const uint i = frame % 4u;
            const uint x = ( i == 1u || i == 2u ) ? 1u : 0u;
            const uint y = ( i == 1u || i == 3u ) ? 1u : 0u;
            return uint2( x, y );
        }

        // トレースのピクセル pixel が受け持つ元の大きさのピクセル(端は内側へ寄せる)
        NE_REFLECTIONS_FN uint2 reflections_source_pixel( uint2 pixel, uint scale, uint2 sub_pixel, uint full_width, uint full_height )
        {
            return uint2( min( pixel.x * scale + sub_pixel.x, full_width - 1u ), min( pixel.y * scale + sub_pixel.y, full_height - 1u ) );
        }

        // 粗さ roughness の面が、レイの反射を使う重み(max_roughness まで 1、max_roughness + fade で 0。間は smoothstep)
        NE_REFLECTIONS_FN float reflections_weight( float roughness, float max_roughness, float fade )
        {
            if( fade <= 0.0f )
            {
                return roughness <= max_roughness ? 1.0f : 0.0f;
            }
            const float raw = ( max_roughness + fade - roughness ) / fade;
            const float t = raw < 0.0f ? 0.0f : ( raw > 1.0f ? 1.0f : raw );
            return t * t * ( 3.0f - 2.0f * t );
        }

        // 履歴の長さ history_length の、レイの反射の確からしさ(0〜1)。鏡に近い面(spread 0)はレイ 1 本で決まるので 1、
        // 粗い面(spread 1)は confident_frames 重なるまで下げる。spread = 粗さ ÷ (max_roughness + fade)
        NE_REFLECTIONS_FN float reflections_history_confidence( float history_length, float spread, float confident_frames )
        {
            const float filled = history_length / confident_frames;
            const float c = filled < 0.0f ? 0.0f : ( filled > 1.0f ? 1.0f : filled );
            const float s = spread < 0.0f ? 0.0f : ( spread > 1.0f ? 1.0f : spread );
            return 1.0f - s * ( 1.0f - c );
        }

        // 段の間のテクスチャの a(reflections_empty でなければ値がある)
        NE_REFLECTIONS_FN bool reflections_present( float a )
        {
            return a > 0.0f;
        }

        // 反射の先の点(virtual position)で戻す割合(滑らかなほど 1。0.5 より粗ければ面の動きだけ)
        NE_REFLECTIONS_FN float reflections_virtual_prior( float roughness )
        {
            const float t = 1.0f - roughness / 0.5f;
            return t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
        }
    }
}

#undef NE_REFLECTIONS_FN

#endif
