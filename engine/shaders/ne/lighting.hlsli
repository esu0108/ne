// 平行光源・環境光・背景の計算(ne.lighting と ne.forward が共有する。どちらで描いても同じ見え方にする)。
// - ne_directional_light(): 平行光源 1 つ(カスケードシャドウ。番号が invalid_index なら影なし)
// - ne_environment_ambient(): 環境光のディフューズとスペキュラ(AO を掛ける前)。ディフューズの照度は呼ぶ側が渡す(ライトプローブと混ぜられる)。
//   表面下は裏(−法線)の照度も要る(ne_needs_back_irradiance() のときだけ求めればよい)。
//   ne_environment_ambient_traced() は、下のレイヤーのスペキュラに入ってくる光をレイの反射(ne.reflections の specular_reflection)と混ぜ、
//   AO を環境マップ・照度の分にだけ掛ける(レイの反射は遮られた結果なので掛けない)
// - ne_preview_lighting(): 影もライトプローブも無い光(マテリアル・メッシュのプレビュー)
// シェーディングモデルごとの式は ne/brdf.hlsli
#ifndef NE_LIGHTING_HLSLI
#define NE_LIGHTING_HLSLI

#include "ne/bindless.hlsli"
#include "ne/brdf.hlsli"
#include "ne/environment.hlsli"
#include "ne/shadow.hlsli"

// 平行光源。light_direction は光が進む向き(正規化済み)、view_depth はカメラの前方向の距離(カスケードを選ぶ)。
// 表面下は裏から抜ける光も足す。表面下で光に背を向けた面は、光の側へずらした点(薄い葉なら表側)の影を、回り込む反射と
// 抜ける光の両方に使う(どちらも光の当たる側から来る。別の物の影の中なら抜けない)
float3 ne_directional_light( ne_surface s, float3 v, float3 position, float view_depth, float3 light_direction, float3 illuminance,
                             uint shadow_cascades, uint shadow_map )
{
    const float3 l = -light_direction;
    const bool facing_light = dot( s.normal, l ) > 0.0f;
    const bool subsurface = s.shading_model == ne_shading_model_subsurface;
    // 光の当たる面だけ影を調べる(髪は毛の向きで受けるので、表面下は回り込みと抜ける光があるので、いつも調べる)
    const bool shadowed = facing_light || s.shading_model == ne_shading_model_hair || subsurface;
    const float3 offset_normal = subsurface && !facing_light ? -s.normal : s.normal;   // 影を調べる点を光の側へずらす
    const float shadow = shadowed ? ne_directional_shadow( shadow_cascades, shadow_map, position, offset_normal, view_depth ) : 1.0f;
    return ( ne_evaluate_light( s, v, l, illuminance ) + ne_evaluate_transmission( s, v, l, illuminance ) ) * shadow;
}

bool ne_needs_back_irradiance( ne_surface s )
{
    return s.shading_model == ne_shading_model_subsurface;
}

// 環境光のディフューズとスペキュラ(AO を掛ける前)。irradiance は法線の向き、irradiance_back は裏の向きの照度 ÷ π
// (ne_ambient_irradiance_pair() か、ライトプローブと混ぜたもの。裏は表面下だけが使う)。e は環境の定数(ne/interop/environment.h)。
// ne_environment_ambient_traced(): traced はレイで求めた、下のレイヤーのスペキュラに入ってくる放射輝度(rgb)と混ぜる重み(a。0 なら環境マップのまま)。
// ao は環境マップと照度の分にだけ掛ける(AO を掛けた後の値を返す)。髪と、クリアコートの上のレイヤーは環境マップのまま
float3 ne_environment_ambient_traced( ne_surface s, float3 v, float3 irradiance, float3 irradiance_back, ne::shader::environment_light e,
                                      float4 traced, float ao )
{
    irradiance *= ao;
    irradiance_back *= ao;
    if( s.shading_model == ne_shading_model_hair )
    {
        // 毛の向きに垂直で視線の側を向く仮の法線から光が来るものとして、髪の BSDF で受ける。スペキュラは仮の法線で映す
        const float3 t = s.hair_tangent;
        const float3 fake_normal = normalize( v - t * dot( v, t ) + 1e-5f );
        const float3 diffuse = ne_hair_bsdf( s, v, fake_normal ) * ( irradiance * ne_pi );
        const float3 specular = ne_environment_radiance( e, reflect( -v, fake_normal ), max( s.roughness, ne_min_roughness ) ) *
                                ( ne_hair_f( saturate( dot( fake_normal, v ) ) ) * s.specular * 2.0f * ao );
        return diffuse + specular;
    }
    const float roughness = max( s.roughness, ne_min_roughness );
    const float n_dot_v = max( dot( s.normal, v ), 1e-4f );
    const float3 r = reflect( -v, s.normal );
    const float2 brdf = ne_environment_brdf_lut( g_textures[ e.brdf_lut ], g_linear_clamp, roughness, n_dot_v );
    const float3 radiance = lerp( ne_environment_radiance( e, r, roughness ) * ao, traced.rgb, saturate( traced.a ) );
    // 表の y は F90 の分(反射率を下げた面は斜めの照り返しも弱める。ne_surface_f90)
    float3 color = ne_surface_diffuse( s ) * irradiance + radiance * ( ne_surface_f0( s ) * brdf.x + ne_surface_f90( s ) * brdf.y );

    if( s.shading_model == ne_shading_model_sheen )
    {
        // 布の毛羽は広く散らすので、ディフューズの照度で受ける
        const float albedo = ne_sheen_albedo( n_dot_v, s.sheen_roughness );
        color = color * ( 1.0f - ne_max3( s.sheen_color ) * albedo ) + irradiance * s.sheen_color * albedo;
    }
    else if( s.shading_model == ne_shading_model_clearcoat )
    {
        const float fc = ne_f_schlick_scalar( ne_clearcoat_f0, n_dot_v ) * s.clearcoat;
        color = color * ( 1.0f - fc ) + ne_environment_radiance( e, r, max( s.clearcoat_roughness, ne_min_roughness ) ) * ( fc * ao );
    }
    else if( s.shading_model == ne_shading_model_subsurface )
    {
        color += s.subsurface_color * ( 1.0f - s.opacity ) * irradiance_back;
    }
    return color;
}

float3 ne_environment_ambient( ne_surface s, float3 v, float3 irradiance, float3 irradiance_back, ne::shader::environment_light e )
{
    return ne_environment_ambient_traced( s, v, irradiance, irradiance_back, e, float4( 0.0f, 0.0f, 0.0f, 0.0f ), 1.0f );
}

// 影もライトプローブも無い光(マテリアル・メッシュのプレビュー): 自己発光 + 平行光源 + 環境光(AO を掛ける)。unlit は自己発光だけ。
// environment は定数バッファのもの(ここで一度だけローカルに読む)
float3 ne_preview_lighting( ne_surface s, float3 v, float3 position, float3 light_direction, float3 illuminance,
                            ne::shader::environment_light environment )
{
    float3 color = s.emissive;
    if( s.shading_model != ne_shading_model_unlit )
    {
        color += ne_directional_light( s, v, position, 0.0f, light_direction, illuminance, ne::shader::invalid_index, ne::shader::invalid_index );
        const ne::shader::environment_light e = ne_read_environment( environment );
        const ne_irradiance_pair irradiance = ne_ambient_irradiance_pair( e, s.normal, ne_needs_back_irradiance( s ) );
        color += ne_environment_ambient( s, v, irradiance.front, irradiance.back, e ) * s.ao;
    }
    return color;
}

#endif
