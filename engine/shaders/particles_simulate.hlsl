// GPU パーティクルの 1 フレームの更新(render::particle_system)。パスと区画の決まりは interop/particles.h。
// - particles_begin_cs    : 表の行ごと: 生きている数を 0 に、reset なら空きも 0 に
// - particles_simulate_cs : emitter の行の区画の番号ごと(加速度 + カールノイズ、深度バッファの面との衝突)
// - particles_emit_cs     : emitter の行の出すパーティクルごと
// - particles_args_cs     : 表の行ごと: 描画のコマンド
#include "ne/view.hlsli"

#include "particles_common.hlsli"

ConstantBuffer<ne::shader::particle_simulate_constants> g_simulate : register( b0, space0 );

RWByteAddressBuffer g_particles : register( u0, space0 );
RWByteAddressBuffer g_dead : register( u1, space0 );
RWByteAddressBuffer g_alive : register( u2, space0 );
RWByteAddressBuffer g_counters : register( u3, space0 );
RWByteAddressBuffer g_arguments : register( u4, space0 );

ne::shader::particle_emitter load_emitter( uint row )
{
    return load_particle_emitter( g_simulate.emitters, row );
}

ne::shader::particle load_particle( uint slot )
{
    return g_particles.Load<ne::shader::particle>( slot * sizeof( ne::shader::particle ) );
}

void store_particle( uint slot, ne::shader::particle p )
{
    g_particles.Store<ne::shader::particle>( slot * sizeof( ne::shader::particle ), p );
}

// 区画の番号 local を空きのスタックへ積む
void push_dead( ne::shader::particle_emitter e, uint local )
{
    uint top;
    g_counters.InterlockedAdd( particle_counter_address( e, particle_counter_dead ), 1u, top );
    g_dead.Store( ( e.first + top ) * 4u, local );
}

// 区画の番号 local を生きているリストへ足す
void push_alive( ne::shader::particle_emitter e, uint local )
{
    uint index;
    g_counters.InterlockedAdd( particle_counter_address( e, particle_counter_alive ), 1u, index );
    g_alive.Store( ( e.first + index ) * 4u, local );
}

// 深度バッファの pixel(深度 d)の面のワールドの位置
float3 surface_position( int2 pixel, float d, float2 size )
{
    const float2 ndc = float2( ( pixel.x + 0.5f ) / size.x * 2.0f - 1.0f, 1.0f - ( pixel.y + 0.5f ) / size.y * 2.0f );
    const float4 world = mul( ne_view.inverse_view_projection, float4( ndc, d, 1.0f ) );
    return world.xyz / world.w;
}

float3 surface_at( Texture2D depth, int2 pixel, float2 size )
{
    return surface_position( pixel, depth.Load( int3( pixel, 0 ) ).r, size );
}

// 隣の 2 つ(左右・上下)のうち、深さが近い方への差(段差をまたがない)
float3 surface_step( Texture2D depth, int2 pixel, int2 axis, float2 size, float3 center, float center_depth )
{
    const int2 last = int2( size ) - 1;
    const int2 forward = clamp( pixel + axis, int2( 0, 0 ), last );
    const int2 backward = clamp( pixel - axis, int2( 0, 0 ), last );
    const bool use_forward = abs( depth.Load( int3( forward, 0 ) ).r - center_depth ) <= abs( depth.Load( int3( backward, 0 ) ).r - center_depth );
    return use_forward ? surface_at( depth, forward, size ) - center : center - surface_at( depth, backward, size );
}

// ワールドの位置が深度バッファの面の奥(collision_thickness まで)にあれば、面の位置と外向きの法線を返す
bool find_surface( ne::shader::particle_emitter e, float3 world, out float3 surface, out float3 normal )
{
    surface = world;
    normal = float3( 0.0f, 1.0f, 0.0f );
    if( g_simulate.depth == ne::shader::invalid_index )
    {
        return false;
    }
    const float4 clip = mul( ne_view.view_projection, float4( world, 1.0f ) );
    if( clip.w <= ne_view.near_plane )
    {
        return false;
    }
    const float2 ndc = clip.xy / clip.w;
    if( any( abs( ndc ) >= 1.0f ) )
    {
        return false;   // 画面の外
    }
    const Texture2D depth = g_textures[ g_simulate.depth ];
    float2 size;
    depth.GetDimensions( size.x, size.y );
    const int2 pixel = min( int2( ( ndc * float2( 0.5f, -0.5f ) + 0.5f ) * size ), int2( size ) - 1 );
    const float d = depth.Load( int3( pixel, 0 ) ).r;
    if( d <= 0.0f )
    {
        return false;   // 空
    }
    const float behind = clip.w - ne_view.near_plane / d;
    if( behind < 0.0f || behind > e.collision_thickness )
    {
        return false;
    }
    surface = surface_position( pixel, d, size );
    const float3 n = cross( surface_step( depth, pixel, int2( 0, 1 ), size, surface, d ), surface_step( depth, pixel, int2( 1, 0 ), size, surface, d ) );
    const float length_squared = dot( n, n );
    if( length_squared < 1e-12f )
    {
        return false;
    }
    normal = n * rsqrt( length_squared );
    if( dot( normal, ne_view.camera_position - surface ) < 0.0f )
    {
        normal = -normal;   // カメラの側が外
    }
    return true;
}

// 深度バッファの面に当たっていれば、跳ね返す(collision_kill なら寿命を尽きさせる)。調べるのはワールドで
ne::shader::particle collide_with_depth( ne::shader::particle_emitter e, ne::shader::particle p )
{
    float3 surface;
    float3 normal;
    if( !find_surface( e, particle_world_position( e, p.position ), surface, normal ) )
    {
        return p;
    }
    if( ( e.flags & ne::shader::particle_flag_collision_kill ) != 0u )
    {
        p.age = p.lifetime;
        return p;
    }
    const ne::shader::particles::collision_result collided =
        ne::shader::particles::collide( particle_world_vector( e, p.velocity ), surface, normal, e.bounce, e.friction );
    p.position = particle_local_position( e, collided.position );
    p.velocity = particle_local_vector( e, collided.velocity );
    return p;
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_begin_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_simulate.emitter_count )
    {
        return;
    }
    const ne::shader::particle_emitter e = load_emitter( id.x );
    g_counters.Store( particle_counter_address( e, particle_counter_alive ), 0u );
    if( ( e.flags & ne::shader::particle_flag_reset ) != 0u )
    {
        g_counters.Store( particle_counter_address( e, particle_counter_dead ), 0u );
    }
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_simulate_cs( uint3 id : SV_DispatchThreadID )
{
    const ne::shader::particle_emitter e = load_emitter( g_simulate.emitter );
    if( id.x >= e.capacity )
    {
        return;
    }
    const uint slot = e.first + id.x;
    ne::shader::particle p = load_particle( slot );
    if( ( e.flags & ne::shader::particle_flag_reset ) != 0u )
    {
        p.age = 1.0f;
        p.lifetime = 1.0f;   // 空き
        store_particle( slot, p );
        push_dead( e, id.x );
        return;
    }
    if( p.age >= p.lifetime )
    {
        return;   // 前から空き(スタックにある)
    }
    float3 acceleration = e.acceleration;
    if( e.noise_strength > 0.0f )
    {
        acceleration += ne::shader::particles::noise_acceleration( p.position, e.noise_strength, e.noise_frequency, e.noise_scroll, g_simulate.time );
    }
    p = ne::shader::particles::step( p, acceleration, e.drag, g_simulate.delta_time );
    if( ( e.flags & ne::shader::particle_flag_collide ) != 0u )
    {
        p = collide_with_depth( e, p );
    }
    if( p.age >= p.lifetime )
    {
        p.age = p.lifetime;
        store_particle( slot, p );
        push_dead( e, id.x );
        return;
    }
    store_particle( slot, p );
    push_alive( e, id.x );
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_emit_cs( uint3 id : SV_DispatchThreadID )
{
    const ne::shader::particle_emitter e = load_emitter( g_simulate.emitter );
    if( id.x >= e.spawn )
    {
        return;
    }
    // 空きを取り出す(無ければ戻す。最後の数は max( 0, 空き − 出す数 ) になる)
    const uint dead_address = particle_counter_address( e, particle_counter_dead );
    uint top;
    g_counters.InterlockedAdd( dead_address, 0xFFFFFFFFu, top );
    if( int( top ) <= 0 )
    {
        g_counters.InterlockedAdd( dead_address, 1u );
        return;
    }
    const uint local = g_dead.Load( ( e.first + top - 1u ) * 4u );

    const uint key = e.seed ^ ( id.x * 0x9E3779B9u );
    const float4 random = float4( ne::shader::particles::random01( key ), ne::shader::particles::random01( key + 1u ),
                                  ne::shader::particles::random01( key + 2u ), ne::shader::particles::random01( key + 3u ) );
    const ne::shader::particles::spawn_point spawned = ne::shader::particles::spawn( e.shape, e.radius, e.angle, e.box_size, random );
    const float speed = lerp( e.speed_min, e.speed_max, ne::shader::particles::random01( key + 4u ) );

    ne::shader::particle p;
    if( particle_is_local( e ) )
    {
        p.position = spawned.position;
        p.velocity = spawned.direction * speed;
    }
    else
    {
        p.position = mul( e.world, float4( spawned.position, 1.0f ) );
        p.velocity = normalize( mul( e.world, float4( spawned.direction, 0.0f ) ) ) * speed;
    }
    p.age = 0.0f;
    p.lifetime = max( lerp( e.lifetime_min, e.lifetime_max, ne::shader::particles::random01( key + 5u ) ), 1e-3f );
    p.rotation = lerp( e.rotation_min, e.rotation_max, ne::shader::particles::random01( key + 6u ) );
    p.spin = lerp( e.spin_min, e.spin_max, ne::shader::particles::random01( key + 7u ) );
    const uint frames = max( e.flipbook_columns * e.flipbook_rows, 1u );
    p.frame = ( e.flags & ne::shader::particle_flag_random_frame ) != 0u ? ne::shader::particles::hash( key + 8u ) % frames : 0u;
    p.padding = 0u;
    store_particle( e.first + local, p );
    push_alive( e, local );
}

[numthreads( ne::shader::particle_group_size, 1, 1 )]
void particles_args_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_simulate.emitter_count )
    {
        return;
    }
    const uint alive = g_counters.Load( particle_counter_address( load_emitter( id.x ), particle_counter_alive ) );
    const uint address = id.x * sizeof( ne::shader::particle_draw_command );
    g_arguments.Store( address, id.x );
    g_arguments.Store( address + 4u, 4u );
    g_arguments.Store( address + 8u, alive );
    g_arguments.Store( address + 12u, 0u );
    g_arguments.Store( address + 16u, 0u );
}
