// 常駐描画シーン(GPU Scene)と GPU 駆動描画の読み出し。
// バッファの並びは ne/interop/gpu_scene.h、描画のルート定数は ne/interop/draw.h(どちらも C++ と共有する)。
#ifndef NE_GPU_SCENE_HLSLI
#define NE_GPU_SCENE_HLSLI

#include "ne/bindless.hlsli"
#include "ne/interop/draw.h"
#include "ne/interop/gpu_scene.h"
#include "ne/interop/mesh.h"

ne::shader::instance ne_load_instance( ByteAddressBuffer instances, uint index )
{
    return instances.Load<ne::shader::instance>( index * sizeof( ne::shader::instance ) );
}

ne::shader::draw_group ne_load_draw_group( ByteAddressBuffer groups, uint index )
{
    return groups.Load<ne::shader::draw_group>( index * sizeof( ne::shader::draw_group ) );
}

ne::shader::mesh_draws ne_load_mesh_draws( ByteAddressBuffer mesh_draws, uint mesh )
{
    return mesh_draws.Load<ne::shader::mesh_draws>( mesh * sizeof( ne::shader::mesh_draws ) );
}

float3 ne_load_position( ByteAddressBuffer positions, uint vertex )
{
    return positions.Load<float3>( vertex * sizeof( float3 ) );
}

ne::shader::vertex_attributes ne_load_vertex_attributes( ByteAddressBuffer attributes, uint vertex )
{
    return attributes.Load<ne::shader::vertex_attributes>( vertex * sizeof( ne::shader::vertex_attributes ) );
}

float3 ne_transform_point( ne::shader::instance instance, float3 p )
{
    return mul( instance.world, float4( p, 1.0f ) );
}

// 一様スケールを前提に、上 3x3 で方向を変換する
float3 ne_transform_direction( ne::shader::instance instance, float3 v )
{
    return mul( ( float3x3 )instance.world, v );
}

uint ne_instance_mesh( uint info ) { return info & ( ( 1u << ne::shader::instance_mesh_bits ) - 1u ); }
uint ne_instance_flags( uint info ) { return info >> ne::shader::instance_mesh_bits; }

// 前のフレームのワールド空間の位置(draw.previous_worlds が無ければ今のフレームと同じ = 動いていない)
float3 ne_previous_world_position( ne::shader::draw_constants draw, uint instance_index, ne::shader::instance instance, float3 p )
{
    if( draw.previous_worlds == ne::shader::invalid_index )
    {
        return ne_transform_point( instance, p );
    }
    const ne::shader::affine_rows previous =
        g_buffers[ draw.previous_worlds ].Load<ne::shader::affine_rows>( instance_index * sizeof( ne::shader::affine_rows ) );
    return mul( previous, float4( p, 1.0f ) );
}

// インスタンスの変形済みの頂点の場所(draw.instance_deforms が無ければ、変形なし)
ne::shader::instance_deform ne_load_instance_deform( ne::shader::draw_constants draw, uint instance_index )
{
    ne::shader::instance_deform deform;
    deform.base = ne::shader::invalid_index;
    deform.positions = ne::shader::invalid_index;
    deform.previous_positions = ne::shader::invalid_index;
    deform.attributes = ne::shader::invalid_index;
    if( draw.instance_deforms != ne::shader::invalid_index )
    {
        deform = g_buffers[ draw.instance_deforms ].Load<ne::shader::instance_deform>( instance_index * sizeof( ne::shader::instance_deform ) );
    }
    return deform;
}

// 頂点(メッシュ空間)。変形するインスタンスは、変形の compute shader が書いた頂点を読む
struct ne_vertex
{
    float3 position;
    float3 previous_position;   // 前のフレーム(変形しなければ position と同じ)
    ne::shader::vertex_attributes attributes;
};

ne_vertex ne_load_vertex( ne::shader::draw_group group, ne::shader::instance_deform deform, uint vertex_id )
{
    ne_vertex v;
    if( deform.base == ne::shader::invalid_index )
    {
        v.position = ne_load_position( g_buffers[ group.positions ], vertex_id );
        v.previous_position = v.position;
        v.attributes = ne_load_vertex_attributes( g_buffers[ group.attributes ], vertex_id );
    }
    else
    {
        const uint index = deform.base + vertex_id;
        v.position = ne_load_position( g_buffers[ deform.positions ], index );
        v.previous_position = ne_load_position( g_buffers[ deform.previous_positions ], index );
        v.attributes = ne_load_vertex_attributes( g_buffers[ deform.attributes ], index );
    }
    return v;
}

// 位置だけ(深度だけを描くパス)
float3 ne_load_vertex_position( ne::shader::draw_group group, ne::shader::instance_deform deform, uint vertex_id )
{
    if( deform.base == ne::shader::invalid_index )
    {
        return ne_load_position( g_buffers[ group.positions ], vertex_id );
    }
    return ne_load_position( g_buffers[ deform.positions ], deform.base + vertex_id );
}

// 描画グループと SV_InstanceID からインスタンス番号を求める
uint ne_resolve_instance( ne::shader::draw_constants draw, ne::shader::draw_group group, uint instance_id )
{
    return g_buffers[ draw.visible ].Load( ( draw.visible_offset + group.visible_base + instance_id ) * 4 ) & ne::shader::visible_instance_mask;
}

// フェード中の組の、ディザで残す割合(0〜1)と向き。入ってくる LOD は「ノイズ < 割合」、出ていく LOD は残りのピクセルを描く
// (普通の組は 1 と入ってくる向き)
float ne_resolve_fade( ne::shader::draw_constants draw, ne::shader::draw_group group, uint instance_id, out bool fade_in )
{
    fade_in = true;
    if( ( group.flags & ne::shader::draw_group_flag_fade ) == 0 )
    {
        return 1.0f;
    }
    const uint entry = g_buffers[ draw.visible ].Load( ( draw.visible_offset + group.visible_base + instance_id ) * 4 );
    fade_in = ( entry & ne::shader::visible_fade_in ) != 0;
    return float( ( entry >> ne::shader::visible_fade_shift ) & 0x7Fu ) / 127.0f;
}

#endif
