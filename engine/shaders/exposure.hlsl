// ne.exposure: 露出。自動なら、画面の輝度の対数のヒストグラム(256 区分)から平均を求め、時間をかけて近づける。
//   1. exposure_clear_cs:     ヒストグラムを 0 にする
//   2. exposure_histogram_cs: 輝度の対数を数える(グループの中で数えてから、まとめて足す)
//   3. exposure_adapt_cs:     暗い側と明るい側を除いて平均し、露出を決める(前のフレームの値から順応させる)
// 露出の状態(スロット exposure)は ne/interop/exposure_state.h の ne::shader::exposure_state

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "ne/interop/exposure_state.h"

#include "interop/exposure.h"

static const float exposure_min_log2 = -12.0f;   // 区分 1 の下端(区分 0 はこれより暗い・黒)
static const float exposure_log2_range = 24.0f;

ConstantBuffer<ne::shader::exposure_constants> g_exposure : register( b0, space0 );

RWByteAddressBuffer g_histogram : register( u0, space0 );
RWByteAddressBuffer g_state : register( u1, space0 );

groupshared uint g_bins[ ne::shader::exposure_bins ];

[numthreads( ne::shader::exposure_bins, 1, 1 )]
void exposure_clear_cs( uint index : SV_GroupIndex )
{
    g_histogram.Store( index * 4, 0 );
}

[numthreads( ne::shader::exposure_histogram_tile, ne::shader::exposure_histogram_tile, 1 )]
void exposure_histogram_cs( uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex )
{
    g_bins[ index ] = 0;
    GroupMemoryBarrierWithGroupSync();
    if( id.x < g_exposure.width && id.y < g_exposure.height )
    {
        const float3 color = g_textures[ g_exposure.color ].Load( int3( id.xy, 0 ) ).rgb;
        const float luminance = ne_luminance( color );
        uint bin = 0;
        if( luminance > exp2( exposure_min_log2 ) )
        {
            const float t = saturate( ( log2( luminance ) - exposure_min_log2 ) / exposure_log2_range );
            bin = uint( t * 254.0f + 1.0f );
        }
        InterlockedAdd( g_bins[ bin ], 1 );
    }
    GroupMemoryBarrierWithGroupSync();
    if( g_bins[ index ] != 0 )
    {
        g_histogram.InterlockedAdd( index * 4, g_bins[ index ] );
    }
}

[numthreads( ne::shader::exposure_bins, 1, 1 )]
void exposure_adapt_cs( uint index : SV_GroupIndex )
{
    const bool automatic = g_exposure.mode == ne::shader::exposure_automatic;
    g_bins[ index ] = automatic ? g_histogram.Load( index * 4 ) : 0;
    GroupMemoryBarrierWithGroupSync();
    if( index != 0 )
    {
        return;
    }

    const ne::shader::exposure_state previous = g_state.Load<ne::shader::exposure_state>( 0 );
    float ev100 = g_exposure.manual_ev100;
    float average = g_exposure.reset != 0 ? 0.0f : previous.average_luminance;   // reset のとき previous は未定義
    if( automatic )
    {
        float total = 0.0f;
        for( uint i = 0; i < ne::shader::exposure_bins; ++i )
        {
            total += float( g_bins[ i ] );
        }
        const float low = total * g_exposure.low_percent;
        const float high = total * g_exposure.high_percent;
        float cumulative = 0.0f;
        float sum = 0.0f;
        float weight = 0.0f;
        for( uint j = 0; j < ne::shader::exposure_bins; ++j )
        {
            const float count = float( g_bins[ j ] );
            const float inside = max( 0.0f, min( cumulative + count, high ) - max( cumulative, low ) );
            cumulative += count;
            if( inside > 0.0f )
            {
                const float log_luminance = j == 0 ? exposure_min_log2
                                                   : exposure_min_log2 + ( float( j ) - 0.5f ) / 254.0f * exposure_log2_range;
                sum += log_luminance * inside;
                weight += inside;
            }
        }
        average = exp2( weight > 0.0f ? sum / weight : 0.0f );
        // 平均の輝度から EV100 を求める(反射光式の露出計、K = 12.5)
        const float target = clamp( log2( average * 100.0f / 12.5f ) + g_exposure.compensation, g_exposure.min_ev100,
                                    g_exposure.max_ev100 );
        if( g_exposure.reset != 0 || previous.initialized == 0.0f )
        {
            ev100 = target;   // 最初のフレームとカメラを切り替えた後は順応しない
        }
        else
        {
            const float speed = target > previous.ev100 ? g_exposure.speed_up : g_exposure.speed_down;
            ev100 = previous.ev100 + ( target - previous.ev100 ) * ( 1.0f - exp( -g_exposure.delta_time * speed ) );
        }
    }
    // EV100 → 露出の倍率(飽和に基づく、レンズとセンサーの係数 1.2。Lagarde & de Rousiers 2014)
    ne::shader::exposure_state state;
    state.multiplier = 1.0f / ( 1.2f * exp2( ev100 ) );
    state.ev100 = ev100;
    state.average_luminance = average;
    state.initialized = 1.0f;
    g_state.Store( 0, state );
}
