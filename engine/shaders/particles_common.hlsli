// GPU パーティクルのシェーダー(particles_simulate・particles_draw・particles_sort)が共有する読み方。
// 式(C++ と共有してテストするもの)は interop/particles.h。ここは HLSL だけのもの(バッファの読み方・行列でコピーする)
#ifndef NE_PARTICLES_COMMON_HLSLI
#define NE_PARTICLES_COMMON_HLSLI

#include "ne/bindless.hlsli"

#include "interop/particles.h"

static const uint particle_counter_dead = 0;    // particle_counters::dead のバイト位置
static const uint particle_counter_alive = 4;   // particle_counters::alive

// 表(bindless の番号 emitters)の行 row
ne::shader::particle_emitter load_particle_emitter( uint emitters, uint row )
{
    return g_buffers[ emitters ].Load<ne::shader::particle_emitter>( row * sizeof( ne::shader::particle_emitter ) );
}

// エミッターのカウンタの行のフィールド(particle_counter_dead / particle_counter_alive)のバイト位置
uint particle_counter_address( ne::shader::particle_emitter e, uint field )
{
    return e.counter * sizeof( ne::shader::particle_counters ) + field;
}

bool particle_is_local( ne::shader::particle_emitter e )
{
    return ( e.flags & ne::shader::particle_flag_local ) != 0u;
}

// パーティクルの空間の位置 → ワールド(local ならエミッターの world でコピーする)
float3 particle_world_position( ne::shader::particle_emitter e, float3 position )
{
    return particle_is_local( e ) ? mul( e.world, float4( position, 1.0f ) ) : position;
}

// パーティクルの空間の向き・速さ → ワールド
float3 particle_world_vector( ne::shader::particle_emitter e, float3 v )
{
    return particle_is_local( e ) ? mul( e.world, float4( v, 0.0f ) ) : v;
}

// ワールド → パーティクルの空間(local ならエミッターの inverse_world でコピーする)
float3 particle_local_position( ne::shader::particle_emitter e, float3 position )
{
    return particle_is_local( e ) ? mul( e.inverse_world, float4( position, 1.0f ) ) : position;
}

float3 particle_local_vector( ne::shader::particle_emitter e, float3 v )
{
    return particle_is_local( e ) ? mul( e.inverse_world, float4( v, 0.0f ) ) : v;
}

#endif
