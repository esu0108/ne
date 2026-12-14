// ne.reflections の段(reflections_trace.hlsl・reflections_screen.hlsl / reflections_denoise.hlsl)が共有するもの:
// 反射を調べる面(GBuffer から読む・ガイドに書いて読む)。段ごとの定数は呼ぶ側が渡す(interop/reflections.h)
#ifndef NE_REFLECTIONS_HLSLI
#define NE_REFLECTIONS_HLSLI

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/view.hlsli"

#include "interop/reflections.h"

// ---- 調整の値(段ごと) ----
// 「反射の先の点」で戻す割合(reflections_virtual_prior())だけは、C++ のテストと共有するため interop/reflections.h に置く

// トレース
static const float mirror_alpha = 1e-3f;                 // GGX の α がこれ以下なら鏡の向きだけ(見本を選ばない)
static const float start_bias_per_meter = 0.002f;        // 始点を法線の向きへ浮かせる量(カメラの前方向の距離 1 m あたり)
static const float min_start_bias = 0.001f;              // その下限(m)
static const float self_hit_range = 16.0f;               // 浮かせた量のこの倍までの裏の当たりは、自分の面とみなして抜ける

// 画面内のレイ
static const float screen_accept = 0.5f;                 // DXR があるとき: 確からしさがこれ以上なら画面内の当たりを使う(下は DXR で飛ばし直す)
static const float screen_edge = 0.05f;                  // 画面の端からこの幅(UV)で確からしさを 0 へ
static const float screen_thickness_per_meter = 0.02f;   // 厚みの下限(当たった面のカメラの前方向の距離 1 m あたり)
static const uint screen_retry_frames = 4u;              // hybrid: 前のフレームに DXR で求めた所も、8x8 のタイルごとにこのフレーム数に 1 回は画面内を探す
static const uint screen_min_occupancy = 4u;             // DXR があるとき: wave でまだ進むレーンがこれ以下なら打ち切って DXR へ(鏡に近い面は除く)

// 時間方向
static const float history_variance_gamma_smooth = 1.0f;   // 履歴を収める幅(近くの標準偏差の倍。滑らかな面 → 粗い面)
static const float history_variance_gamma_rough = 2.0f;    // 粗い面はレイ 1 本ずつのばらつきが大きいので広く
static const float history_relative_tolerance = 0.1f;    // 履歴の近さを測る幅に足す、平均の明るさの割合
static const float min_history_weight = 0.01f;           // 読めた履歴の、戻し方の割合と近さの下限(読めた履歴は必ず混ぜる)

// 面の近さ(空間方向・拡大)
static const float plane_tolerance = 0.01f;              // 平面からの距離の許し(カメラの前方向の距離の割合)
static const float spatial_mirror_roughness = 0.02f;     // これより滑らかな面はぼかさない(レイ 1 本で決まる)
static const float spatial_normal_power_smooth = 64.0f;  // 法線の止め(滑らかな面 → 粗い面)
static const float spatial_normal_power_rough = 8.0f;
static const float spatial_roughness_stop = 10.0f;       // 粗さの差の止め
static const float upsample_normal_power = 16.0f;
static const float upsample_min_nearest = 1e-3f;         // 近い面の重みがこれ未満なら、レイの反射を使わない
static const float history_confident_frames = 4.0f;      // 粗い面は、履歴がこれだけ重なるまでレイの反射の重みを下げる

// 反射を調べる面
struct reflection_surface
{
    bool   valid;       // 何か描かれていて、光を受け、粗すぎない
    float3 position;    // ワールド
    float3 normal;
    float  roughness;
    float  weight;      // ne::shader::reflections_weight()
    float  view_depth;  // カメラの前方向の距離
};

// 粗さの広がり(0 = 鏡 〜 1 = レイの反射を使う一番粗い面)
float reflection_spread( ne::shader::reflections_frame frame, float roughness )
{
    return saturate( roughness / max( frame.max_roughness + frame.fade, 0.01f ) );
}

// トレースの大きさのピクセル pixel が受け持つ、元の大きさのピクセル
int2 reflection_source_pixel( ne::shader::reflections_frame frame, uint2 pixel )
{
    return int2( ne::shader::reflections_source_pixel( pixel, frame.scale, frame.sub_pixel, frame.full_width, frame.full_height ) );
}


// カメラの前方向の距離・法線・粗さから面を作る(view_depth が 0 なら何も無い)。光を受けない面(unlit。髪は環境のスペキュラのまま)は lit = false
reflection_surface make_reflection_surface( ne::shader::reflections_frame frame, int2 source, float view_depth, float3 normal, float roughness,
                                            bool lit )
{
    reflection_surface r;
    r.normal = normal;
    r.roughness = roughness;
    r.view_depth = view_depth;
    r.position = float3( 0.0f, 0.0f, 0.0f );
    r.weight = 0.0f;
    r.valid = false;
    if( view_depth <= 0.0f )
    {
        return r;
    }
    r.position = ne_view_position( ( float2( source ) + 0.5f ) / float2( frame.full_width, frame.full_height ), view_depth );
    r.weight = lit ? ne::shader::reflections_weight( roughness, frame.max_roughness, frame.fade ) : 0.0f;
    r.valid = r.weight > 0.0f;
    return r;
}

// GBuffer の元のピクセル source の面
reflection_surface load_reflection_surface( ne::shader::reflections_frame frame, uint gbuffer_b, uint gbuffer_c, uint depth_texture, int2 source )
{
    const float depth = g_textures[ depth_texture ].Load( int3( source, 0 ) ).r;
    const float4 b = g_textures[ gbuffer_b ].Load( int3( source, 0 ) );
    const uint model = uint( g_textures[ gbuffer_c ].Load( int3( source, 0 ) ).a * 255.0f + 0.5f );
    const bool lit = model != ne_shading_model_unlit && model != ne_shading_model_hair;
    // reversed-Z・遠方無限: カメラの前方向の距離は near_plane ÷ 深度
    const float view_depth = depth > 0.0f ? ne_view.near_plane / depth : 0.0f;
    return make_reflection_surface( frame, source, view_depth, ne_gbuffer_oct_decode( b.rg ), b.b, lit );
}

// ガイド(トレースの大きさ、RGBA16F)に書く値: カメラの前方向の距離(値の無い面は 0)、法線(八面体)、粗さ
float4 encode_reflection_guide( reflection_surface r )
{
    return float4( r.valid ? r.view_depth : 0.0f, ne_gbuffer_oct_encode( r.normal ), r.roughness );
}

// ガイドのピクセル pixel の面(値の無いピクセルは valid = false)
reflection_surface load_reflection_guide( ne::shader::reflections_frame frame, uint guide, uint2 pixel )
{
    const float4 g = g_textures[ guide ].Load( int3( pixel, 0 ) );
    return make_reflection_surface( frame, reflection_source_pixel( frame, pixel ), g.x, ne_gbuffer_oct_decode( g.yz ), g.w, true );
}

#endif
