// ne.reflections のトレースの本体。読む前に NE_REFLECTIONS_RAYTRACING(DXR を使う)と NE_REFLECTIONS_SCREEN(画面内を探す)を決める:
//   reflections_trace.hlsl  = 両方(hybrid、cs_6_5)
//   reflections_rays.hlsl   = DXR だけ(raytrace、cs_6_5。画面内のコードを入れず、レジスタを少なく保つ)
//   reflections_screen.hlsl = 画面内だけ(screen と DXR の無い GPU、cs_6_0)
// トレースのピクセルごとに 1 本:
// - 受け持つ元のピクセル(reflections.hlsli)の面から、見える GGX の微小面の法線(ne/interop/sampling.h)で反射の向きを選ぶ。
//   乱数はピクセルごとの interleaved gradient noise を R2 列でフレームごとにずらす
// - 画面内(深度のピラミッドがあるとき): Hi-Z のマーチ(ne/interop/screen_trace.h)。当たった面は GBuffer から色を付ける:
//   scene_color(自己発光とライトマップ)+ 太陽 × 影(影のマップ、無ければ DXR の影のレイ)+ ディフューズ × ライトプローブ(ライトマップの無い面)
// - DXR: 画面内で見つからない(確からしさが screen_accept 未満)なら、始点から飛ばし直す(画面内で遮られて見えない物があるため、
//   マーチの続きからは飛ばさない)。hybrid は、前のフレームに同じ所(カメラの動きで戻した所)を DXR で求めていたら画面内を探さない
//   (当たらないマーチを省く。8x8 のタイルごとに screen_retry_frames に 1 回は探し直す)。当たった表の面: 太陽(影のレイは shadow_rays のとき。bake_ray_shading.hlsli)+ 自己発光 +
//   ディフューズ × ライトプローブ(無ければ環境光)。ライトプローブのレイのベイクと同じ色付け(light_probe_shading.hlsli)。裏から当たったら黒
// - 画面内だけ: 見つからなければ空、端・厚みの境目は確からしさで空と混ぜる
// - 当たらない: 空(環境マップか半球の色)
// 出力: u0 = 放射輝度と当たった距離、u1 = ガイド(後の段が読む面)、u2 = どこで求めたか(interop/reflections.h)
#ifndef NE_REFLECTIONS_TRACE_HLSLI
#define NE_REFLECTIONS_TRACE_HLSLI

#if !NE_REFLECTIONS_RAYTRACING && !NE_REFLECTIONS_SCREEN
#error DXR か画面内のどちらかは使う
#endif

#include "ne/interop/sampling.h"
#include "ne/interop/screen_trace.h"
#include "ne/shadow.hlsli"

#if NE_REFLECTIONS_RAYTRACING
#include "bake_ray_shading.hlsli"
#else
#include "bake_shading.hlsli"
#endif
#include "light_probe_shading.hlsli"
#include "reflections.hlsli"

ConstantBuffer<ne::shader::reflections_trace_constants> g_trace : register( b0, space0 );
ConstantBuffer<ne::shader::reflections_trace_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );
RWTexture2D<float4> g_guide : register( u1, space0 );
RWTexture2D<float> g_source : register( u2, space0 );

// ピクセル pixel の、このフレームの乱数([0, 1)²)
float2 reflection_random( uint2 pixel, uint seed )
{
    const float2 base = float2( ne_interleaved_gradient_noise( float2( pixel ) ), ne_interleaved_gradient_noise( float2( pixel.yx ) + 0.5f ) );
    return frac( base + ne::shader::sampling::r2( seed & 1023u ) );
}

// 反射の向き(粗さが小さければ鏡の向き)。面の下へ向いたら鏡の向きにする
float3 reflection_direction( reflection_surface r, float3 v, uint2 pixel )
{
    const float3 mirror = reflect( -v, r.normal );
    const float alpha = r.roughness * r.roughness;
    if( alpha <= mirror_alpha )
    {
        return mirror;
    }
    const ne::shader::sampling::tangent_basis basis = ne::shader::sampling::tangent_frame( r.normal );
    const float3 local_v = float3( dot( v, basis.t ), dot( v, basis.b ), max( dot( v, r.normal ), 1e-4f ) );
    const float3 h = ne::shader::sampling::sample_ggx_visible( normalize( local_v ), alpha, reflection_random( pixel, g_frame.frame.seed ) );
    const float3 l = reflect( -v, ne::shader::sampling::from_tangent( basis, r.normal, h ) );
    return dot( l, r.normal ) > 0.0f ? normalize( l ) : mirror;
}

void write_reflection( uint2 pixel, float3 radiance, float hit_distance, uint found_by )
{
    g_out[ pixel ] = float4( radiance, hit_distance );
    g_source[ pixel ] = float( found_by ) / ne::shader::reflections_source_count;
}

// ---- 画面内 ----

// march() が読む深度の段(level 0 = scene_depth、level k = ピラミッドの mip k − 1)。min_occupancy が 0 でなければ、同じ wave で
// まだ進んでいるレーンがそれ以下になったら打ち切る(残りは DXR で飛ばす)
struct reflection_depth_levels
{
    uint depth;
    uint pyramid;
    uint min_occupancy;

    bool give_up()
    {
        return min_occupancy != 0u && WaveActiveCountBits( true ) <= min_occupancy;
    }

    float load( int level, float2 cell )
    {
        if( level == 0 )
        {
            return g_textures[ depth ].Load( int3( int2( cell ), 0 ) ).r;
        }
        return g_textures[ pyramid ].Load( int3( int2( cell ), level - 1 ) ).r;
    }
};

// ワールドの位置の画面の位置(u, v, reversed-Z の深度)。描いたときと同じジッターありの行列
float3 reflection_screen_position( float3 world )
{
    const float4 clip = mul( ne_view.view_projection, float4( world, 1.0f ) );
    return float3( ne_ndc_to_uv( clip.xy / clip.w ), clip.z / clip.w );
}

// 画面内で当たった面の、太陽の光の届き方
float screen_sun_visibility( float3 position, float3 normal, float view_depth )
{
    const ne::shader::reflections_screen screen = g_frame.screen;
    if( screen.shadow_cascades != ne::shader::invalid_index )
    {
        return ne_directional_shadow( screen.shadow_cascades, screen.shadow_map, position, normal, view_depth );
    }
#if NE_REFLECTIONS_RAYTRACING
    if( g_frame.frame.shadow_rays != 0 )
    {
        RayDesc shadow;
        shadow.Origin = ne_offset_ray( position, normal );
        shadow.Direction = -g_frame.lighting.light_direction;
        shadow.TMin = 0.0f;
        shadow.TMax = 1e30f;
        return ne_trace_any( g_trace.scene, shadow, ne::shader::raytracing_mask_all ) ? 0.0f : 1.0f;
    }
#endif
    return 1.0f;
}

// 画面内で当たった元の大きさのピクセル pixel(ワールドの位置 position)が、direction の逆へ返す光
float3 screen_hit_radiance( int2 pixel, float3 position, float view_depth, float3 direction )
{
    const ne::shader::reflections_screen screen = g_frame.screen;
    const float3 base = g_textures[ screen.color ].Load( int3( pixel, 0 ) ).rgb;   // 自己発光とライトマップ
    const ne_surface s = ne_load_gbuffer( g_textures[ screen.gbuffer_a ], g_textures[ g_trace.gbuffer_b ], g_textures[ g_trace.gbuffer_c ],
                                          g_textures[ screen.gbuffer_d ], pixel );
    if( s.shading_model == ne_shading_model_unlit )
    {
        return base;
    }
    const float3 v = -direction;
    float3 radiance = base;
    const float3 sun = bake_sun_light( g_frame.lighting, s, v );
    if( any( sun > 0.0f ) )
    {
        radiance += sun * screen_sun_visibility( position, s.normal, view_depth );
    }
    if( ( s.flags & ne_gbuffer_flag_lightmap ) == 0u )
    {
        radiance += light_probe_indirect( g_frame.lighting, s, position, v );
    }
    return radiance;
}

// 画面内のレイの結果
struct screen_reflection
{
    float  confidence;   // 0 なら見つからない
    float3 radiance;
    float  travel;       // 反射する面から当たった面まで
};

// 面 r の origin(浮かせた始点)から direction へ、画面内を探す。can_give_up なら、wave の多くが終わったら打ち切る(DXR で続ける)
screen_reflection trace_screen( reflection_surface r, float3 origin, float3 direction, bool can_give_up )
{
    screen_reflection found;
    found.confidence = 0.0f;
    found.radiance = float3( 0.0f, 0.0f, 0.0f );
    found.travel = 0.0f;

    const ne::shader::reflections_frame frame = g_frame.frame;
    const ne::shader::reflections_screen screen = g_frame.screen;
    // 向きを作る 2 点目は、カメラの後ろへ出ないように(近づく向きは前方向の距離の半分まで)
    const float toward = dot( direction, ne_view.camera_forward );
    const float span = toward < 0.0f ? 0.5f * r.view_depth / -toward : r.view_depth;
    const float3 start = reflection_screen_position( origin );
    const float3 end = reflection_screen_position( origin + direction * span );
    const float2 size = float2( frame.full_width, frame.full_height );

    reflection_depth_levels levels;
    levels.depth = g_trace.depth;
    levels.pyramid = screen.pyramid;
    levels.min_occupancy = can_give_up && r.roughness * r.roughness > mirror_alpha ? screen_min_occupancy : 0u;
    const ne::shader::screen_trace::march_hit marched =
        ne::shader::screen_trace::march( levels, start, end - start, size, int( screen.pyramid_levels ), screen.steps );
    if( !marched.hit )
    {
        return found;
    }
    const int2 pixel = min( int2( marched.position.xy * size ), int2( frame.full_width, frame.full_height ) - 1 );
    const float depth = g_textures[ g_trace.depth ].Load( int3( pixel, 0 ) ).r;
    if( depth <= 0.0f )
    {
        return found;   // 空
    }
    const float3 normal = ne_gbuffer_oct_decode( g_textures[ g_trace.gbuffer_b ].Load( int3( pixel, 0 ) ).rg );
    if( dot( normal, direction ) >= 0.0f )
    {
        return found;   // 裏から当たった
    }
    // 止まった所と、そのピクセルの面の距離で厚みを確認する
    const float surface_depth = ne_view.near_plane / depth;
    const float3 surface = ne_view_position( ( float2( pixel ) + 0.5f ) / size, surface_depth );
    const float3 stopped = ne_view_position( marched.position.xy, ne_view.near_plane / max( marched.position.z, 1e-7f ) );
    const float thickness = max( screen.thickness, surface_depth * screen_thickness_per_meter );
    found.confidence = ne::shader::screen_trace::hit_confidence( length( stopped - surface ), thickness, marched.position.xy, screen_edge );
    if( found.confidence <= 0.0f )
    {
        return found;
    }
    found.travel = max( length( surface - r.position ), 1e-4f );
    found.radiance = screen_hit_radiance( pixel, surface, surface_depth, direction );
    return found;
}

// hybrid: 画面内を探すか。前のフレームに、面 r の所(カメラの動きで戻す)を DXR で求めた(画面内で見つからなかった)なら探さない。
// 同じ wave がそろって省けるよう、探し直しは 8x8 のタイル単位でフレームをずらす
bool screen_worth_trying( reflection_surface r, uint2 pixel )
{
    const uint previous = g_frame.screen.previous_source;
    if( previous == ne::shader::invalid_index ||
        ( ( pixel.x / ne::shader::reflections_group_size + pixel.y / ne::shader::reflections_group_size + g_frame.frame.seed ) % screen_retry_frames ) == 0u )
    {
        return true;
    }
    const float4 clip = mul( ne_view.previous_view_projection, float4( r.position, 1.0f ) );
    if( clip.w <= 0.0f )
    {
        return true;
    }
    const float2 uv = ne_ndc_to_uv( clip.xy / clip.w );
    if( any( uv < 0.0f ) || any( uv >= 1.0f ) )
    {
        return true;   // 前のフレームの画面の外
    }
    const uint2 size = uint2( g_trace.width, g_trace.height );
    const uint2 at = min( uint2( uv * float2( size ) ), size - 1u );
    const uint found_by = uint( g_textures[ previous ].Load( int3( at, 0 ) ).r * ne::shader::reflections_source_count + 0.5f );
    return found_by != ne::shader::reflections_source_ray && found_by != ne::shader::reflections_source_sky;
}

// ---- DXR ----

#if NE_REFLECTIONS_RAYTRACING
// 当たった表の面が返す光
float3 hit_radiance( ne_hit_point surface_hit, float3 direction )
{
    const ne::shader::bake_lighting lighting = g_frame.lighting;
    const float3 v = -direction;
    const float3 sun = g_frame.frame.shadow_rays != 0 ? bake_traced_sun_light( g_trace.scene, lighting, surface_hit, v, ne::shader::raytracing_mask_all )
                                                       : bake_sun_light( lighting, surface_hit.surface, v );
    return sun + light_probe_indirect( lighting, surface_hit.surface, surface_hit.position, v );
}

// 面 r の origin から direction へ DXR で飛ばして書く(bias は始点を浮かせた量)
void trace_ray( uint2 pixel, reflection_surface r, float3 origin, float3 direction, float bias )
{
    const ne::shader::reflections_frame frame = g_frame.frame;
    RayDesc ray;
    ray.Origin = ne_offset_ray( origin, r.normal );
    ray.Direction = direction;
    ray.TMin = 0.0f;
    ray.TMax = frame.max_distance;

    ne_ray_hit hit = ne_trace_closest( g_trace.scene, ray, ne::shader::raytracing_mask_all );
    if( hit.hit && !hit.front_face && hit.distance < bias * self_hit_range )
    {
        // すぐそばで裏から当たった: 始点がまだ面の奥にある。その面を抜けた先から続ける
        ray.TMin = hit.distance + bias;
        hit = ne_trace_closest( g_trace.scene, ray, ne::shader::raytracing_mask_all );
    }
    if( !hit.hit )
    {
        write_reflection( pixel, ne_sky_radiance( g_frame.lighting.environment, direction ), frame.max_distance,
                          ne::shader::reflections_source_sky );
        return;
    }
    const float hit_distance = max( hit.distance, 1e-4f );
    if( !hit.front_face )
    {
        write_reflection( pixel, float3( 0.0f, 0.0f, 0.0f ), hit_distance, ne::shader::reflections_source_ray );
        return;
    }
    // テクスチャの mip(ray cone): 反射する面での幅(カメラからの距離 × ピクセルの広がり)から、ピクセルの広がりに粗さの広がりを
    // 足した角度で広がる
    const float pixel_spread = ne_view.pixel_spread * float( frame.scale );
    const float cone_width = pixel_spread * length( r.position - ne_view.camera_position );
    const float cone_spread = pixel_spread + r.roughness * r.roughness;
    const ne_hit_point surface_hit = ne_hit_surface( g_trace.scene, hit, ray, cone_width, cone_spread );
    write_reflection( pixel, hit_radiance( surface_hit, direction ), hit_distance, ne::shader::reflections_source_ray );
}
#endif

// ---- 本体 ----

void trace_reflection( uint2 pixel )
{
    if( pixel.x >= g_trace.width || pixel.y >= g_trace.height )
    {
        return;
    }
    const ne::shader::reflections_frame frame = g_frame.frame;
    const int2 source = reflection_source_pixel( frame, pixel );
    const reflection_surface r = load_reflection_surface( frame, g_trace.gbuffer_b, g_trace.gbuffer_c, g_trace.depth, source );
    g_guide[ pixel ] = encode_reflection_guide( r );
    if( !r.valid )
    {
        write_reflection( pixel, float3( 0.0f, 0.0f, 0.0f ), ne::shader::reflections_empty, ne::shader::reflections_source_none );
        return;
    }
    const float3 v = normalize( ne_view.camera_position - r.position );
    const float3 direction = reflection_direction( r, v, uint2( source ) );

    // 始点は面から距離に比例して浮かせる。描いた形(LOD の切り替え・クロスフェード中の形)と TLAS の形(LOD 0)は少し違い、
    // 深度から戻した点が TLAS の面の奥に入ることがある(そのままだと自分の裏に当たって黒くなり、フレームごとに変わる)
    const float bias = max( r.view_depth * start_bias_per_meter, min_start_bias );
    const float3 origin = r.position + r.normal * bias;

#if NE_REFLECTIONS_RAYTRACING
#if NE_REFLECTIONS_SCREEN
    if( g_frame.screen.pyramid != ne::shader::invalid_index && screen_worth_trying( r, pixel ) )
    {
        const screen_reflection screen_hit = trace_screen( r, origin, direction, true );
        if( screen_hit.confidence >= screen_accept )
        {
            write_reflection( pixel, screen_hit.radiance, screen_hit.travel, ne::shader::reflections_source_screen );
            return;
        }
    }
#endif
    trace_ray( pixel, r, origin, direction, bias );
#else
    const float3 sky = ne_sky_radiance( g_frame.lighting.environment, direction );
    const screen_reflection screen_hit = trace_screen( r, origin, direction, false );
    if( screen_hit.confidence <= 0.0f )
    {
        write_reflection( pixel, sky, frame.max_distance, ne::shader::reflections_source_sky );
        return;
    }
    write_reflection( pixel, lerp( sky, screen_hit.radiance, screen_hit.confidence ), screen_hit.travel,
                      ne::shader::reflections_source_screen );
#endif
}

#endif
