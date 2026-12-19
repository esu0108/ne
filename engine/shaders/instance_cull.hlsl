// GPU 駆動描画: 視錐台カリングと間接描画コマンドの生成。
// 1 回で複数の視点(点光源の 6 面、カスケードなど)を扱う。dispatch の y が視点の番号で、コマンド・可視リスト・範囲ごとの数は
// 視点ごとに並ぶ(cull_constants の group_count / visible_stride / cull_range_count 個ずつ)
//
// 1. reset_cs   : 描画グループごとに、インスタンス数 0 のコマンドを書く。範囲ごとの数(u2)を 0 にする
// 2. cull_cs    : インスタンスごと(instance_list があれば、その番号のものだけ)に LOD を選び(画面上の誤差。cull_view)、視錐台と境界球を判定し、
//                 見えるものをその LOD の各描画グループの可視リストに追加して、コマンドのインスタンス数を数える。
// 3. compact_cs : インスタンス数が 1 以上のコマンドだけを、範囲(普通の組 / フェード中の組)ごとに前へ詰めてコピー、
//                 範囲ごとの数を数える(ExecuteIndirect のカウントバッファ。空の描画コマンドを GPU に処理させない)
//
// u0: コマンド(reset が書き、cull が数え、compact が読む)
// u1: cull は可視リスト、compact は詰めたコマンド
// u2: cull はこのフレームの LOD(lod_write のときだけ)、reset・compact は範囲ごとの数(u32 × cull_range_count)

#include "ne/gpu_scene.hlsli"

#include "interop/instance_cull.h"

ConstantBuffer<ne::shader::cull_constants> g_cull : register( b0, space0 );
ConstantBuffer<ne::shader::cull_views> g_views : register( b1, space0 );

RWByteAddressBuffer g_commands : register( u0, space0 );
RWByteAddressBuffer g_output : register( u1, space0 );   // cull: 可視リスト / compact: 詰めたコマンド
RWByteAddressBuffer g_aux : register( u2, space0 );      // cull: このフレームの LOD / reset・compact: 範囲ごとの数

[numthreads( ne::shader::cull_group_size, 1, 1 )]
void reset_cs( uint3 thread : SV_DispatchThreadID )
{
    const uint id = thread.x;
    const uint view = thread.y;
    if( id < ne::shader::cull_range_count )
    {
        g_aux.Store( ( view * ne::shader::cull_range_count + id ) * 4, 0 );
    }
    if( id >= g_cull.group_count )
    {
        return;
    }
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_cull.groups ], id );
    ne::shader::draw_command command;
    command.index_buffer = group.index_buffer;
    command.draw_id = id;
    command.index_count = group.index_count;
    command.instance_count = 0;   // cull_cs が数える
    command.first_index = group.first_index;
    command.base_vertex = 0;
    command.first_instance = 0;
    g_commands.Store( ( view * g_cull.group_count + id ) * sizeof( ne::shader::draw_command ), command );
}

bool is_visible( ne::shader::cull_view frustum, float4 sphere )
{
    [unroll]
    for( uint i = 0; i < 6; ++i )
    {
        const float4 plane = frustum.planes[ i ];
        if( dot( plane.xyz, sphere.xyz ) + plane.w < -sphere.w )
        {
            return false;
        }
    }
    return true;
}

// インスタンスの倍率(行列の列の長さの最大。メッシュ空間の長さ → ワールド空間)
float instance_scale( ne::shader::instance instance )
{
    const float3x3 m = (float3x3)instance.world;
    return max( length( float3( m[ 0 ][ 0 ], m[ 1 ][ 0 ], m[ 2 ][ 0 ] ) ),
                max( length( float3( m[ 0 ][ 1 ], m[ 1 ][ 1 ], m[ 2 ][ 1 ] ) ), length( float3( m[ 0 ][ 2 ], m[ 1 ][ 2 ], m[ 2 ][ 2 ] ) ) ) );
}

// インスタンスの LOD(lod_offset を足す前)。previous は前のフレームの今の LOD(行き来しない幅に使う)
uint select_lod( ne::shader::cull_view frustum, ne::shader::instance instance, ne::shader::mesh_draws range, uint previous )
{
    if( range.lod_count <= 1 )
    {
        return 0;
    }
    if( frustum.lod_forced != ne::shader::cull_no_forced_lod )
    {
        return min( frustum.lod_forced, range.lod_count - 1 );
    }
    const float scale = instance_scale( instance );
    const float distance = max( length( instance.bounds_center - frustum.lod_camera ) - instance.bounds_radius, 1e-3f );
    const ByteAddressBuffer groups = g_buffers[ g_cull.groups ];
    uint lod = 0;
    for( uint l = 1; l < range.lod_count; ++l )
    {
        const ne::shader::draw_group group = ne_load_draw_group( groups, range.first_group + l * range.group_count );
        const float error = group.lod_error * scale * frustum.lod_factor;   // 画面上の誤差 × 距離 ÷ 許す画素数
        const float allowed = l > previous ? distance * 0.8f : distance;
        if( error > allowed )
        {
            break;   // LOD が進むほど誤差は大きい
        }
        lod = l;
    }
    return lod;
}

[numthreads( ne::shader::cull_group_size, 1, 1 )]
void cull_cs( uint3 thread : SV_DispatchThreadID )
{
    const uint view = thread.y;
    if( thread.x >= g_cull.instance_count )
    {
        return;
    }
    // 絞ったカリングは、送られた番号のインスタンスだけ
    const uint id = g_cull.instance_list != ne::shader::invalid_index ? g_buffers[ g_cull.instance_list ].Load( thread.x * 4 ) : thread.x;
    const ne::shader::cull_view frustum = g_views.views[ view ];   // 1 つのグループは1つの視点(定数の読み出しは一様)

    const uint info = g_buffers[ g_cull.instance_meshes ].Load( id * 4 );
    const uint flags = ne_instance_flags( info );
    if( ( flags & frustum.required_flags ) != frustum.required_flags || ( flags & frustum.excluded_flags ) != 0 )
    {
        return;
    }

    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_cull.instances ], id );
    const ne::shader::mesh_draws range = ne_load_mesh_draws( g_buffers[ g_cull.mesh_draws ], ne_instance_mesh( info ) );

    // 前のフレームの状態(今の LOD、切り替える前の LOD、進み具合)
    const uint state = g_cull.lod_states != ne::shader::invalid_index ? g_buffers[ g_cull.lod_states ].Load( id * 4 )
                                                                         : ne::shader::lod_state_progress_max << ne::shader::lod_state_progress_shift;
    const uint previous_lod = state & 0xFFu;
    // LOD は見えないインスタンスでも選んで残す(次のフレームに見えたとき・影のパスで同じ LOD にするため)
    const uint lod = select_lod( frustum, instance, range, previous_lod );
    uint from = lod;
    uint progress = ne::shader::lod_state_progress_max;
    if( frustum.lod_write != 0 )
    {
        // 切り替えのフェード(メインのパスだけ): LOD が変わったら前の LOD から始め、毎フレーム進める
        if( frustum.lod_fade_step > 0.0f && frustum.lod_forced == ne::shader::cull_no_forced_lod )
        {
            if( state == 0 )
            {
                // 状態が無い(作ったばかりのバッファ・新しいインスタンス。0 は書かない値): 混ぜずに今の LOD から
            }
            else if( lod != previous_lod )
            {
                // 切り替えの途中で前の LOD へ戻るときは、今の混ざり具合から逆向きに進める(途中から 0 に戻すと飛ぶ)
                const uint old_from = ( state >> 8 ) & 0xFFu;
                const uint old_progress = state >> ne::shader::lod_state_progress_shift;
                from = previous_lod;
                progress = old_from == lod && old_progress < ne::shader::lod_state_progress_max
                               ? ne::shader::lod_state_progress_max - old_progress
                               : 0;
            }
            else
            {
                from = ( state >> 8 ) & 0xFFu;
                const uint step = uint( frustum.lod_fade_step * float( ne::shader::lod_state_progress_max ) + 0.5f );
                progress = min( ( state >> ne::shader::lod_state_progress_shift ) + max( step, 1u ), ne::shader::lod_state_progress_max );
            }
        }
        g_aux.Store( id * 4, lod | ( from << 8 ) | ( progress << ne::shader::lod_state_progress_shift ) );
    }
    if( !is_visible( frustum, float4( instance.bounds_center, instance.bounds_radius ) ) )
    {
        return;
    }

    const uint last = max( range.lod_count, 1u ) - 1;
    const bool fading = from != lod && progress < ne::shader::lod_state_progress_max;
    const uint fade = min( progress >> 9, 127u ) << ne::shader::visible_fade_shift;   // 0〜127
    // 普通: 今の LOD の組 / フェード中: 今の LOD と前の LOD の、フェード中の組の両方(向きと進み具合を可視リストの項目に入れる)
    for( uint pass = 0; pass < ( fading ? 2u : 1u ); ++pass )
    {
        const uint level = pass == 0 ? min( lod + frustum.lod_offset, last ) : min( from, last );
        const uint entry = fading ? ( id | fade | ( pass == 0 ? ne::shader::visible_fade_in : 0u ) ) : id;
        for( uint i = 0; i < range.group_count; ++i )
        {
            uint group_index = range.first_group + level * range.group_count + i;
            if( fading )
            {
                group_index = ne_load_draw_group( g_buffers[ g_cull.groups ], group_index ).fade_group;
            }
            uint slot;
            g_commands.InterlockedAdd( ( view * g_cull.group_count + group_index ) * sizeof( ne::shader::draw_command ) +
                                           ne::shader::draw_command_instance_count_offset,
                                       1, slot );
            const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_cull.groups ], group_index );
            g_output.Store( ( view * g_cull.visible_stride + group.visible_base + slot ) * 4, entry );
        }
    }
}

[numthreads( ne::shader::cull_group_size, 1, 1 )]
void compact_cs( uint3 thread : SV_DispatchThreadID )
{
    const uint id = thread.x;
    const uint view = thread.y;
    if( id >= g_cull.group_count )
    {
        return;
    }
    const uint first = view * g_cull.group_count;
    const uint source = ( first + id ) * sizeof( ne::shader::draw_command );
    if( g_commands.Load( source + ne::shader::draw_command_instance_count_offset ) == 0 )
    {
        return;
    }
    const uint material_class = ne::shader::material_class_of( ne_load_draw_group( g_buffers[ g_cull.groups ], id ).flags );
    const uint range = ne::shader::cull_range_of( id >= g_cull.normal_group_count, material_class );
    uint slot;
    g_aux.InterlockedAdd( ( view * ne::shader::cull_range_count + range ) * 4, 1, slot );
    const uint range_first =
        ne::shader::cull_range_first( range, g_cull.normal_group_count, g_cull.class_first );
    const uint destination = ( first + range_first + slot ) * sizeof( ne::shader::draw_command );
    g_output.Store4( destination, g_commands.Load4( source ) );
    g_output.Store4( destination + 16, g_commands.Load4( source + 16 ) );
    g_output.Store2( destination + 32, g_commands.Load2( source + 32 ) );
}
