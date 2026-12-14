// ne.pick の読み出し: 1×1 の描く先(スロット + 1 と深度)を、読み戻す buffer の index 番目に書く(uint のスロット + 1、float の深度)

#include "ne/bindless.hlsli"

#include "interop/pick.h"

ConstantBuffer<ne::shader::pick_resolve_constants> g_pick : register( b0, space0 );

RWByteAddressBuffer g_results : register( u0, space0 );

[numthreads( 1, 1, 1 )]
void pick_resolve_cs()
{
    const float id = g_textures[ g_pick.id_texture ].Load( int3( 0, 0, 0 ) ).r;
    const float depth = g_textures[ g_pick.depth_texture ].Load( int3( 0, 0, 0 ) ).r;
    g_results.Store2( g_pick.index * 8, uint2( uint( id + 0.5f ), asuint( depth ) ) );
}
