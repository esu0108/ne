// GPU パーティクルの描画(ne.particles。transparent)。エミッターごとに 1 コマンド(interop/particles.h の particle_draw_command)で、
// 生きているパーティクルをインスタンス、カメラを向いた板を頂点 4 つ(三角形のストリップ)で描く。TAA の後なのでジッターなしの行列で描く。
// アルファを並べ替えたときは 1 コマンド(emitter = particle_sorted_emitter)で、インスタンスは並べた列(奥から)の番号。
// - 大きさと色は寿命のうちの割合でキーの間を補間する。板はパーティクルの角度で画面の上で回す。フリップブックのコマはパーティクルごとに 1 つ
// - 色: テクスチャ(無ければ丸い柔らかい点)× 色。particle_flag_lit なら板の角ごとに光を求めて色に掛ける(particle_light、b1):
//   太陽の照度 × 影(光の来る向きへずらしてカスケードを読む)× 位相(Henyey-Greenstein)+ 環境光(カメラへ向く向きとその逆の
//   照度 ÷ π の平均。プローブがあればプローブ、無ければ環境)。emission は光と関係なく足す。パーティクルは影を落とさない
// - 隠れる所: 深度テストは使わず、ピクセルシェーダーが scene_depth と比べる(後ろの面より奥なら描かない)。
//   ソフトパーティクル: 後ろの面との距離が soft_distance より近いほど薄くする
// - 加算は rgb × α を足す(α は 0 を書く)。アルファは premultiplied で混ぜる
// 描く先は透明(0)から始めたレイヤー(scene_color は TAA の履歴のことがあり、そこに描くと次のフレームの履歴に残る)。
// particles_compose_cs がレイヤーを scene_color の上に重ねて新しいテクスチャに書く(premultiplied の over は結合的なので、
// 直接 scene_color に描いたのと同じ結果)
#include "ne/environment.hlsli"
#include "ne/light_probes.hlsli"
#include "ne/shadow.hlsli"
#include "ne/view.hlsli"

#include "particles_common.hlsli"

ConstantBuffer<ne::shader::particle_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::particle_light> g_light : register( b1, space0 );

// 向き direction の照度 ÷ π(プローブがあればプローブ、無ければ環境)
float3 ambient_toward( ne::shader::environment_light environment, float3 position, float3 direction, float3 to_camera )
{
    const float3 fallback = ne_ambient_irradiance( environment, direction );
    const ne_probe_irradiance probe = ne_sample_light_probes( g_light.light_probe_index, g_light.light_probes, position, direction, to_camera );
    return lerp( fallback, probe.irradiance, probe.weight );
}

// 位置 position(ワールド)でパーティクルが散らす光(色に掛ける)
float3 particle_lighting( ne::shader::particle_emitter e, float3 position, float view_depth )
{
    const float3 to_camera = normalize( ne_view.camera_position - position );
    const float shadow = ne_directional_shadow( g_light.shadow_cascades, g_light.shadow_map, position, -g_light.light_direction, view_depth );
    const float phase = ne::shader::particles::henyey_greenstein( dot( g_light.light_direction, to_camera ), e.scattering );
    const ne::shader::environment_light environment = ne_read_environment( g_light.environment );
    const float3 ambient = 0.5f * ( ambient_toward( environment, position, to_camera, to_camera ) + ambient_toward( environment, position, -to_camera, to_camera ) );
    return g_light.light_illuminance * ( shadow * phase ) + ambient + e.emission;
}

struct vs_output
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;      // テクスチャ(フリップブックのコマ)
    float2 shape : TEXCOORD3;   // 板の上の位置(0〜1。丸い点)
    nointerpolation uint emitter : TEXCOORD1;
    float view_depth : TEXCOORD2;
};

vs_output particles_vs( uint vertex : SV_VertexID, uint instance : SV_InstanceID )
{
    const bool sorted = g_draw.emitter == ne::shader::particle_sorted_emitter;
    uint row = g_draw.emitter;
    uint index = 0u;
    if( sorted )
    {
        const uint payload = g_buffers[ g_draw.sorted ].Load( instance * sizeof( ne::shader::particle_sort_entry ) + 4u );
        row = ne::shader::particles::sort_row( payload );
        index = ne::shader::particles::sort_index( payload );
    }
    const ne::shader::particle_emitter e = load_particle_emitter( g_draw.emitters, row );
    if( !sorted )
    {
        index = e.first + g_buffers[ g_draw.alive ].Load( ( e.first + instance ) * 4u );
    }
    const ne::shader::particle p = g_buffers[ g_draw.particles ].Load<ne::shader::particle>( index * sizeof( ne::shader::particle ) );
    const float life = ne::shader::particles::life( p );

    const float2 corner = float2( vertex & 1u, vertex >> 1u );   // (0,0) (1,0) (0,1) (1,1)。左上から
    const float half_size = 0.5f * ne::shader::particles::curve( e.size_times, e.size_values, e.size_keys, life );
    const float2 offset = float2( corner.x * 2.0f - 1.0f, 1.0f - corner.y * 2.0f );
    float s, c;
    sincos( p.rotation, s, c );
    const float2 turned = float2( c * offset.x - s * offset.y, s * offset.x + c * offset.y );
    const float3 right = ne_view.view[ 0 ].xyz;
    const float3 up = ne_view.view[ 1 ].xyz;
    const float3 world = particle_world_position( e, p.position ) + ( right * turned.x + up * turned.y ) * half_size;
    const uint frame = ne::shader::particles::flipbook_frame( e.flipbook_columns, e.flipbook_rows, ( e.flags & ne::shader::particle_flag_flipbook_fps ) != 0u,
                                                              e.flipbook_fps, life, p.age, p.frame );

    vs_output output;
    output.position = mul( ne_view.unjittered_view_projection, float4( world, 1.0f ) );
    output.color = ne::shader::particles::color_curve( e, life );
    if( ( e.flags & ne::shader::particle_flag_lit ) != 0u )
    {
        output.color.rgb *= particle_lighting( e, world, output.position.w );
    }
    output.uv = ne::shader::particles::flipbook_uv( frame, e.flipbook_columns, e.flipbook_rows, corner );
    output.shape = corner;
    output.emitter = row;
    output.view_depth = output.position.w;
    return output;
}

ConstantBuffer<ne::shader::particle_compose_constants> g_compose : register( b0, space0 );
RWTexture2D<float4> g_composed : register( u0, space0 );

[numthreads( 8, 8, 1 )]
void particles_compose_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_compose.width || id.y >= g_compose.height )
    {
        return;
    }
    const float4 scene = g_textures[ g_compose.scene ].Load( int3( id.xy, 0 ) );
    const float4 layer = g_textures[ g_compose.layer ].Load( int3( id.xy, 0 ) );
    g_composed[ id.xy ] = float4( layer.rgb + scene.rgb * ( 1.0f - layer.a ), scene.a );
}

float4 particles_ps( vs_output input ) : SV_Target0
{
    const ne::shader::particle_emitter e = load_particle_emitter( g_draw.emitters, input.emitter );
    float4 color = input.color;
    if( ( e.flags & ne::shader::particle_flag_textured ) != 0u )
    {
        color *= g_textures[ e.texture ].Sample( g_linear_clamp, input.uv );
    }
    else
    {
        const float r = length( input.shape * 2.0f - 1.0f );
        const float falloff = saturate( 1.0f - r );
        color.a *= falloff * falloff;   // 丸い柔らかい点
    }
    if( g_draw.depth != ne::shader::invalid_index )
    {
        const float depth = g_textures[ g_draw.depth ].Load( int3( input.position.xy, 0 ) ).r;
        const float behind = depth > 0.0f ? ne_view.near_plane / depth - input.view_depth : 1e30f;   // 空は無限に遠い
        color.a *= e.soft_distance > 0.0f ? saturate( behind / e.soft_distance ) : ( behind > 0.0f ? 1.0f : 0.0f );
    }
    return float4( color.rgb * color.a, ( e.flags & ne::shader::particle_flag_alpha ) != 0u ? color.a : 0.0f );
}
