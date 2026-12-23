// ne.lighting: GBuffer と深度から、平行光源1つ(カスケードシャドウ付き、任意)、点光源・スポットライト(クラスタと影、任意)と
// 環境光(環境マップの IBL、無ければ半球の一定の色。ディフューズは DDGI と照度のボリュームがあれば混ぜる。スペキュラはレイの反射があれば混ぜる。× AO)の
// ライティングを compute で求める。
// 何も描かれていない所は入力の色のまま(背景は後の機能)。平行光源・環境光の計算は ne/lighting.hlsli(ne.forward と共有)。
// 入力の scene_color(自己発光など)に加えたものを、新しい scene_color に書く(読み書きを分けるので、
// 型付き UAV の読み取りに対応していない GPU でも動く)。

#include "ne/light_clusters.hlsli"
#include "ne/ddgi.hlsli"
#include "ne/irradiance_volume.hlsli"
#include "ne/lighting.hlsli"
#include "ne/local_shadows.hlsli"
#include "ne/view.hlsli"

#include "interop/lighting.h"

ConstantBuffer<ne::shader::lighting_constants> g_lighting : register( b0, space0 );
ConstantBuffer<ne::shader::lighting_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_color_out : register( u0, space0 );

// ピクセルのクラスタの点光源・スポットライト(光が届く面だけ影を調べる)
float3 local_lights( ne_surface s, float3 position, float3 v, uint2 pixel, float depth )
{
    float3 sum = float3( 0.0f, 0.0f, 0.0f );
    const ne_light_list list = ne_find_light_list( g_lighting.light_clusters, pixel, g_lighting.width, g_lighting.height, depth );
    for( uint i = 0; i < list.count; ++i )
    {
        const uint index = ne_light_list_index( list, i );
        const ne::shader::local_light light = ne_light_list_light( list, index );
        float3 c = ne_evaluate_local_light( s, position, v, light );
        if( any( c > 0.0f ) )
        {
            c *= ne_local_shadow( g_lighting.local_shadows, g_lighting.local_shadow_atlas, index, light.position, position, s.normal );
        }
        sum += c;
    }
    return sum;
}

// 環境光(AO を掛けた後)。ディフューズは DDGI があればそれと混ぜ、照度のボリュームの中ならさらにそれと混ぜる(ボリュームが先)。
// スペキュラはレイの反射(specular_reflection)があれば混ぜる(レイの反射の分には AO を掛けない)
float3 ambient_light( ne_surface s, float3 position, float3 v, int2 pixel, float ao )
{
    const ne::shader::environment_light e = ne_read_environment( g_frame.environment );
    const float4 traced = g_frame.specular_reflection != ne::shader::invalid_index
                              ? g_textures[ g_frame.specular_reflection ].Load( int3( pixel, 0 ) )
                              : float4( 0.0f, 0.0f, 0.0f, 0.0f );
    if( s.flags & ne_gbuffer_flag_lightmap )
    {
        // ディフューズはライトマップ(GBuffer を書くときに scene_color へ足した)。スペキュラだけ
        return ne_environment_ambient_traced( s, v, float3( 0.0f, 0.0f, 0.0f ), float3( 0.0f, 0.0f, 0.0f ), e, traced, ao );
    }
    const bool back = ne_needs_back_irradiance( s );
    ne_irradiance_pair irradiance = ne_ambient_irradiance_pair( e, s.normal, back );
    // 照度のボリュームが先(重みが 1 なら DDGI は読まない)。ボリュームの外と端では DDGI → 環境光へ戻す
    const ne_irradiance_volume_sample volume = ne_sample_irradiance_volume( g_frame.irradiance_volumes, position, s.normal, v );
    if( volume.weight < 1.0f )
    {
        const ne_probe_irradiance front_probe = ne_sample_ddgi( g_lighting.ddgi_index, g_lighting.ddgi, position, s.normal, v );
        irradiance.front = lerp( irradiance.front, front_probe.irradiance, front_probe.weight );
        if( back )
        {
            const ne_probe_irradiance back_probe = ne_sample_ddgi( g_lighting.ddgi_index, g_lighting.ddgi, position, -s.normal, v );
            irradiance.back = lerp( irradiance.back, back_probe.irradiance, back_probe.weight );
        }
    }
    if( volume.weight > 0.0f )
    {
        irradiance.front = lerp( irradiance.front, ne::shader::sh_l1::irradiance( volume.sh, s.normal ), volume.weight );
        if( back )
        {
            irradiance.back = lerp( irradiance.back, ne::shader::sh_l1::irradiance( volume.sh, -s.normal ), volume.weight );
        }
    }
    return ne_environment_ambient_traced( s, v, irradiance.front, irradiance.back, e, traced, ao );
}

[numthreads( ne::shader::lighting_group_size, ne::shader::lighting_group_size, 1 )]
void lighting_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_lighting.width || id.y >= g_lighting.height )
    {
        return;
    }
    const int2 pixel = int2( id.xy );
    const float4 base = g_textures[ g_lighting.color_in ].Load( int3( pixel, 0 ) );
    const float depth = g_textures[ g_lighting.depth ].Load( int3( pixel, 0 ) ).r;
    if( depth <= 0.0f )
    {
        g_color_out[ pixel ] = base;   // 何も描かれていない(reversed-Z の遠方)
        return;
    }

    const ne_surface s = ne_load_gbuffer( g_textures[ g_lighting.gbuffer_a ], g_textures[ g_lighting.gbuffer_b ],
                                          g_textures[ g_lighting.gbuffer_c ], g_textures[ g_lighting.gbuffer_d ], pixel );
    if( s.shading_model == ne_shading_model_unlit )
    {
        g_color_out[ pixel ] = base;
        return;
    }

    // 深度からワールド空間の位置を求める
    const float2 uv = ( float2( pixel ) + 0.5f ) / float2( g_lighting.width, g_lighting.height );
    const float4 clip = float4( ne_uv_to_ndc( uv ), depth, 1.0f );
    const float4 world = mul( ne_view.inverse_view_projection, clip );
    const float3 position = world.xyz / world.w;
    const float3 v = normalize( ne_view.camera_position - position );

    float3 color = base.rgb;
    const float view_depth = dot( position - ne_view.camera_position, ne_view.camera_forward );
    color += ne_directional_light( s, v, position, view_depth, g_frame.light_direction, g_frame.light_illuminance, g_lighting.shadow_cascades,
                                   g_lighting.shadow_map );
    color += local_lights( s, position, v, id.xy, depth );

    // 環境光。AO は間接光にだけ掛ける(ambient_occlusion の解像度は問わない。半分の解像度や、既定値の 1x1 でもよい)
    const float ao = s.ao * g_textures[ g_lighting.ambient_occlusion ].SampleLevel( g_linear_clamp, uv, 0.0f ).r;
    color += ambient_light( s, position, v, pixel, ao );

    g_color_out[ pixel ] = float4( color, base.a );
}
