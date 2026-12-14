// ne.mesh_preview: メッシュのタブの 3D の確認。gpu_mesh のバッファを頂点番号で読み(インデックスを付けて描く)、サブメッシュごとに描いて
// scene_color に書く(エディタのメッシュのタブ)。
// - 頂点シェーダー: ブレンドシェイプの重み(既定の重みとの差)を足す(スキンはバインドポーズのまま)。ボーンの重みも求める
// - 見せ方(mesh_preview_frame::mode): マテリアル(material_preview.hlsl と同じ光)、法線・接線、UV の市松模様、サブメッシュ・LOD の色、
//   ボーンの重み(選んだボーンの重みの赤〜青。選んでいなければ影響するボーンの数: 1 青 2 緑 3 黄 4 赤)。マテリアル以外は簡単な光で形を見せる
// - 裏面の捨て方はパイプライン(片面は裏を捨て、両面は捨てない)。アルファで抜くマテリアルは見せ方によらず抜く

#include "ne/lighting.hlsli"
#include "ne/material.hlsli"
#include "ne/view.hlsli"

#include "ne/interop/deform.h"
#include "interop/mesh_preview.h"

ConstantBuffer<ne::shader::mesh_preview_draw> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::mesh_preview_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float3 world    : POSITION0;
    float3 normal   : NORMAL0;
    float4 tangent  : TANGENT0;
    float2 uv       : TEXCOORD0;
    float2 weights  : TEXCOORD1;   // x: 選んだボーンの重み、y: 影響するボーンの数
};

float morph_weight( uint target )
{
    return target < g_frame.morph_count ? g_frame.morph_weights[ target / 4 ][ target % 4 ] : 0.0f;
}

vs_output mesh_preview_vs( uint vertex_id : SV_VertexID )
{
    float3 p = ne_load_position( g_buffers[ g_frame.positions ], vertex_id );
    ne::shader::vertex_attributes a = ne_load_vertex_attributes( g_buffers[ g_frame.attributes ], vertex_id );
    if( g_frame.morph_count > 0 && g_frame.morph_ranges != ne::shader::invalid_index )
    {
        const uint2 range = g_buffers[ g_frame.morph_ranges ].Load2( vertex_id * 4 );
        for( uint i = range.x; i < range.y; ++i )
        {
            const ne::shader::morph_delta d = g_buffers[ g_frame.morph_deltas ].Load<ne::shader::morph_delta>( i * sizeof( ne::shader::morph_delta ) );
            const float w = morph_weight( d.target );
            p += d.position * w;
            a.normal += d.normal * w;
            a.tangent.xyz += d.tangent * w;
        }
    }

    float2 weights = float2( 0.0f, 0.0f );
    if( g_frame.skin != ne::shader::invalid_index )
    {
        const ne::shader::skin_vertex skin = g_buffers[ g_frame.skin ].Load<ne::shader::skin_vertex>( vertex_id * sizeof( ne::shader::skin_vertex ) );
        const uint joints[ 4 ] = { skin.joints.x & 0xFFFFu, skin.joints.x >> 16, skin.joints.y & 0xFFFFu, skin.joints.y >> 16 };
        const float w[ 4 ] = { float( skin.weights.x & 0xFFFFu ) / 65535.0f, float( skin.weights.x >> 16 ) / 65535.0f,
                               float( skin.weights.y & 0xFFFFu ) / 65535.0f, float( skin.weights.y >> 16 ) / 65535.0f };
        [unroll]
        for( uint j = 0; j < 4; ++j )
        {
            if( w[ j ] > 0.0f )
            {
                weights.y += 1.0f;
                if( joints[ j ] == g_frame.selected_joint )
                {
                    weights.x += w[ j ];
                }
            }
        }
    }

    vs_output output;
    output.position = mul( ne_view.view_projection, float4( p, 1.0f ) );
    output.world = p;
    output.normal = normalize( a.normal );
    output.tangent = float4( normalize( a.tangent.xyz ), a.tangent.w );
    output.uv = a.uv;
    output.weights = weights;
    return output;
}

// 番号から見分けやすい色(黄金比で色相を回す)
float3 index_color( uint index )
{
    const float hue = frac( float( index ) * 0.61803398875f + 0.13f );
    const float3 k = saturate( abs( frac( hue + float3( 0.0f, 2.0f / 3.0f, 1.0f / 3.0f ) ) * 6.0f - 3.0f ) - 1.0f );
    return lerp( float3( 1.0f, 1.0f, 1.0f ), k, 0.65f );
}

// 0(青)〜 1(赤)
float3 heat_color( float t )
{
    t = saturate( t );
    return saturate( float3( 1.5f - abs( 4.0f * t - 3.0f ), 1.5f - abs( 4.0f * t - 2.0f ), 1.5f - abs( 4.0f * t - 1.0f ) ) );
}

float3 debug_color( vs_output input, float3 normal )
{
    switch( g_frame.mode )
    {
    case ne::shader::mesh_preview_mode_normals:
        return normal * 0.5f + 0.5f;
    case ne::shader::mesh_preview_mode_tangents:
        return normalize( input.tangent.xyz ) * 0.5f + 0.5f;
    case ne::shader::mesh_preview_mode_uv_checker:
    {
        const float2 cell = floor( input.uv * 8.0f );
        const float checker = fmod( abs( cell.x + cell.y ), 2.0f );
        const float3 tint = float3( frac( input.uv ), 0.5f );
        return lerp( 0.25f, 0.9f, checker ) * lerp( float3( 1.0f, 1.0f, 1.0f ), tint, 0.4f );
    }
    case ne::shader::mesh_preview_mode_submeshes:
        return index_color( g_draw.submesh );
    case ne::shader::mesh_preview_mode_lods:
        return index_color( g_frame.lod );
    case ne::shader::mesh_preview_mode_bone_weights:
        if( g_frame.skin == ne::shader::invalid_index )
        {
            return float3( 0.3f, 0.3f, 0.3f );
        }
        if( g_frame.selected_joint != ne::shader::invalid_index )
        {
            return input.weights.x > 0.0f ? heat_color( input.weights.x ) : float3( 0.08f, 0.08f, 0.12f );
        }
        {
            const float3 counts[ 5 ] = { float3( 0.3f, 0.3f, 0.3f ), float3( 0.15f, 0.35f, 1.0f ), float3( 0.2f, 0.85f, 0.25f ), float3( 1.0f, 0.85f, 0.15f ),
                                         float3( 1.0f, 0.2f, 0.15f ) };
            return counts[ min( uint( input.weights.y + 0.5f ), 4u ) ];
        }
    default:
        return float3( 1.0f, 1.0f, 1.0f );
    }
}

// マテリアルの無いサブメッシュ(白・粗さ 0.5)
ne::shader::material default_material()
{
    ne::shader::material m;
    m.base_color = float4( 0.8f, 0.8f, 0.8f, 1.0f );
    m.emissive = float3( 0.0f, 0.0f, 0.0f );
    m.metallic = 0.0f;
    m.roughness = 0.5f;
    m.alpha_cutoff = 0.5f;
    m.normal_scale = 1.0f;
    m.occlusion_strength = 1.0f;
    m.base_color_texture = ne::shader::invalid_index;
    m.normal_texture = ne::shader::invalid_index;
    m.orm_texture = ne::shader::invalid_index;
    m.emissive_texture = ne::shader::invalid_index;
    m.shading_model = ne_shading_model_default_lit;
    m.model_flags = 0;
    m.model_texture = ne::shader::invalid_index;
    m.model_padding = 0;
    m.model_color = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    m.model_values = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    return m;
}

float4 mesh_preview_ps( vs_output input, bool front_face : SV_IsFrontFace ) : SV_Target0
{
    ne::shader::material m = default_material();
    if( g_draw.material != ne::shader::invalid_index )
    {
        m = g_frame.materials[ g_draw.material ];
    }
    if( ( g_draw.flags & ne::shader::draw_group_flag_alpha_mask ) != 0 )
    {
        ne_material_alpha_test_of( m, input.uv );
    }
    // 裏面(両面のマテリアル)は法線と接線の向きを反転する
    const float side = front_face ? 1.0f : -1.0f;
    const float3 normal = normalize( input.normal ) * side;
    const float3 v = normalize( ne_view.camera_position - input.world );

    if( g_frame.mode != ne::shader::mesh_preview_mode_material )
    {
        const float3 color = debug_color( input, normal );
        if( g_frame.mode == ne::shader::mesh_preview_mode_normals || g_frame.mode == ne::shader::mesh_preview_mode_tangents )
        {
            return float4( color, 1.0f );
        }
        const float lambert = saturate( dot( normal, -g_frame.light_direction ) ) * 0.6f + saturate( dot( normal, v ) ) * 0.25f + 0.15f;
        return float4( color * lambert, 1.0f );
    }

    const ne_surface s = ne_material_surface_of( m, normal, float4( input.tangent.xyz * side, input.tangent.w ), input.uv, ddx( input.uv ), ddy( input.uv ) );
    return float4( ne_preview_lighting( s, v, input.world, g_frame.light_direction, g_frame.light_illuminance, g_frame.environment ), 1.0f );
}
