// ライトプローブ(スロット light_probes / light_probe_index)を読む(DDGI)。並びは ne/interop/light_probes.h。
// ne.lighting(ピクセルごと)と ne.light_probes のキャプチャ(2 回目からのベイクの間接光)が使う。
//
// 読む位置のワールドの格子のセルから、重なるボリューム(4 つまで)を順に調べ、最初に重みのあるボリュームを使う。ボリュームの中では、読む位置を法線と
// カメラの向きへ少しずらし(normal_bias / view_bias)、近い 8 個のプローブを、次の重みで混ぜる:
//   三線形 × 面の裏のプローブを下げる重み(( cos + 1 ) / 2 の 2 乗 + 0.2)× 距離のマップによる見え方(チェビシェフ)
//   (小さな重みは 0 の方へ押しつぶす)。照度は法線の向きでオクタヘドラルのマップを双一次補間して読む(縁は折り返す)。
// プローブはブリックごとに索引の表でスロットを引く。読み込んでいないブリックの角は、粗い代わり(ブリックの 6 軸の平均。
// 見え方は使わない)を使い、読み込んだ直後はフェードの割合で粗い代わりからプローブへ移す。どちらも無い角と、
// まだベイクしていないプローブ(状態 0)・物の中のプローブ(状態 < 0)は使わず、残りで重みを付け直す。
// ボリュームの端の半セルで重みを 0 へ落とすので、ボリュームの外の環境光となめらかにつながる。
// 結果が有限でなければ使わない(NaN が TAA の履歴に残らない)。
#ifndef NE_LIGHT_PROBES_HLSLI
#define NE_LIGHT_PROBES_HLSLI

#include "ne/bindless.hlsli"
#include "ne/interop/light_probes.h"

struct ne_probe_irradiance
{
    float3 irradiance;   // 照度 ÷ π
    float  weight;       // 0 ならプローブの値は無い(環境光を使う)
};

ne::shader::light_probe_header ne_load_light_probe_header( ByteAddressBuffer volumes )
{
    return volumes.Load<ne::shader::light_probe_header>( 0 );
}

ne::shader::light_probe_volume ne_load_light_probe_volume( ByteAddressBuffer volumes, uint index )
{
    return volumes.Load<ne::shader::light_probe_volume>( sizeof( ne::shader::light_probe_header ) + index * sizeof( ne::shader::light_probe_volume ) );
}

ne::shader::light_probe_slot ne_load_light_probe_slot( ByteAddressBuffer volumes, ne::shader::light_probe_header header, uint slot )
{
    return volumes.Load<ne::shader::light_probe_slot>( header.slots_offset + slot * sizeof( ne::shader::light_probe_slot ) );
}

// プローブのずれ(xyz)と状態(w)
float4 ne_load_probe_state( ByteAddressBuffer probes, uint probe )
{
    return asfloat( probes.Load4( probe * ne::shader::light_probe_stride ) );
}

// プローブのワールドの位置(格子の点 + ずれ)
float3 ne_probe_position( ne::shader::light_probe_volume volume, uint3 cell, float3 offset )
{
    const float3 unit = ( float3( cell ) + 0.5f ) / float3( volume.counts );
    return mul( volume.unit_to_world, float4( unit, 1.0f ) ) + offset;
}

float4 ne_unpack_half4( uint2 v )
{
    return float4( f16tof32( v.x ), f16tof32( v.x >> 16 ), f16tof32( v.y ), f16tof32( v.y >> 16 ) );
}

// オクタヘドラルのマップ(一辺 size)を向き direction で双一次補間するときの 4 つのテクセルと重み
struct ne_oct_taps
{
    uint  texel[ 4 ];   // y × size + x
    float weight[ 4 ];
};

ne_oct_taps ne_oct_bilinear( float3 direction, uint size )
{
    const float2 c = ( ne::shader::oct_encode( direction ) * 0.5f + 0.5f ) * float( size ) - 0.5f;
    const float2 b = floor( c );
    const float2 f = c - b;
    ne_oct_taps taps;
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const int2 o = int2( i & 1u, i >> 1 );
        const uint2 t = ne::shader::light_probe_fold_texel( int( b.x ) + o.x, int( b.y ) + o.y, int( size ) );
        taps.texel[ i ] = t.y * size + t.x;
        taps.weight[ i ] = ( o.x != 0 ? f.x : 1.0f - f.x ) * ( o.y != 0 ? f.y : 1.0f - f.y );
    }
    return taps;
}

// 照度 ÷ π(向き direction)
float3 ne_probe_irradiance_at( ByteAddressBuffer probes, uint probe, float3 direction )
{
    const ne_oct_taps taps = ne_oct_bilinear( direction, ne::shader::light_probe_irradiance_size );
    const uint base = probe * ne::shader::light_probe_stride + ne::shader::light_probe_irradiance_offset;
    float3 sum = float3( 0.0f, 0.0f, 0.0f );
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        sum += ne_unpack_half4( probes.Load2( base + taps.texel[ i ] * 8 ) ).rgb * taps.weight[ i ];
    }
    return sum;
}

// 距離の平均と 2 乗の平均(プローブから向き direction)
float2 ne_probe_distance_at( ByteAddressBuffer probes, uint probe, float3 direction )
{
    const ne_oct_taps taps = ne_oct_bilinear( direction, ne::shader::light_probe_distance_size );
    const uint base = probe * ne::shader::light_probe_stride + ne::shader::light_probe_distance_offset;
    float2 sum = float2( 0.0f, 0.0f );
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const uint v = probes.Load( base + taps.texel[ i ] * 4 );
        sum += float2( f16tof32( v ), f16tof32( v >> 16 ) ) * taps.weight[ i ];
    }
    return sum;
}

// 粗い代わり(6 軸の照度 ÷ π)を法線の向きで混ぜる(アンビエントキューブ)
float3 ne_probe_ambient_at( ByteAddressBuffer volumes, uint address, float3 normal )
{
    const float3 n2 = normal * normal;
    const uint3 axis = uint3( normal.x >= 0.0f ? 0u : 1u, normal.y >= 0.0f ? 2u : 3u, normal.z >= 0.0f ? 4u : 5u );
    return ne_unpack_half4( volumes.Load2( address + axis.x * 8 ) ).rgb * n2.x + ne_unpack_half4( volumes.Load2( address + axis.y * 8 ) ).rgb * n2.y +
           ne_unpack_half4( volumes.Load2( address + axis.z * 8 ) ).rgb * n2.z;
}

// 面の裏のプローブを下げる重み
float ne_probe_wrap_weight( float3 probe_position, float3 position, float3 normal )
{
    const float3 to_probe = normalize( probe_position - position );
    const float wrap = ( dot( to_probe, normal ) + 1.0f ) * 0.5f;
    return wrap * wrap + 0.2f;
}

// 1 つのボリュームから読む。ボリュームの外なら weight = 0。view は読む位置からカメラへの向き(正規化)
ne_probe_irradiance ne_sample_light_probe_volume( ByteAddressBuffer volumes, ByteAddressBuffer probes, ne::shader::light_probe_header header,
                                                  ne::shader::light_probe_volume volume, float3 position, float3 normal, float3 view )
{
    ne_probe_irradiance result;
    result.irradiance = float3( 0.0f, 0.0f, 0.0f );
    result.weight = 0.0f;
    const float3 p = position + normal * volume.normal_bias + view * volume.view_bias;
    const float3 u = mul( volume.world_to_unit, float4( p, 1.0f ) );
    if( !all( and( u >= 0.0f, u <= 1.0f ) ) )   // ボリュームの外(NaN もここで外す)
    {
        return result;
    }
    const float3 counts = float3( volume.counts );
    const float3 edge = min( u, 1.0f - u ) * counts;   // ボリュームの面までの距離(セルの単位)
    const float fade = saturate( 2.0f * min( edge.x, min( edge.y, edge.z ) ) );
    const float3 g = clamp( u * counts - 0.5f, 0.0f, counts - 1.0f );
    const uint3 base = uint3( g );
    const float3 f = g - float3( base );

    float3 sum = float3( 0.0f, 0.0f, 0.0f );
    float total = 0.0f;
    float valid = 0.0f;
    [loop] for( uint corner = 0; corner < 8; ++corner )
    {
        const uint3 offset = uint3( corner & 1u, ( corner >> 1 ) & 1u, ( corner >> 2 ) & 1u );
        const uint3 cell = min( base + offset, volume.counts - 1u );
        const float3 t = lerp( 1.0f - f, f, float3( offset ) );
        const float trilinear = t.x * t.y * t.z;
        const uint brick = ne::shader::light_probe_brick_of( cell, volume.counts );
        const uint entry = volumes.Load( volume.table_offset + brick * 4 );
        const uint slot = entry & ne::shader::light_probe_no_slot;
        const bool has_ambient = ( entry & ne::shader::light_probe_ambient_bit ) != 0u;
        const uint ambient_address = volume.ambient_offset + brick * sizeof( ne::shader::light_probe_ambient );
        if( slot == ne::shader::light_probe_no_slot )
        {
            // 読み込んでいない: 粗い代わり(見え方は分からないので、面の裏を下げるだけ)
            const float w = ne_probe_wrap_weight( ne_probe_position( volume, cell, float3( 0.0f, 0.0f, 0.0f ) ), position, normal ) * trilinear;
            total += w;
            if( has_ambient )
            {
                sum += ne_probe_ambient_at( volumes, ambient_address, normal ) * w;
                valid += w;
            }
            continue;
        }
        const uint probe = slot * ne::shader::light_probe_brick_probes + ne::shader::light_probe_local_of( cell );
        const float4 state = ne_load_probe_state( probes, probe );
        const float3 probe_position = ne_probe_position( volume, cell, state.xyz );

        float w = ne_probe_wrap_weight( probe_position, position, normal );
        // プローブから読む位置が見えているか
        const float3 from_probe = p - probe_position;
        const float distance = length( from_probe );
        const float2 moments = ne_probe_distance_at( probes, probe, from_probe / max( distance, 1e-4f ) );
        w *= max( 0.05f, ne::shader::light_probe_visibility( distance, moments.x, moments.y ) );
        w = max( w, 1e-6f );
        const float crush = 0.2f;   // 小さな重みは 0 の方へ
        if( w < crush )
        {
            w *= w * w / ( crush * crush );
        }
        w *= trilinear;
        total += w;
        const float blend = ne_load_light_probe_slot( volumes, header, slot ).fade;   // 読み込んだ直後は粗い代わりから移る
        if( state.w > 0.0f )
        {
            sum += ne_probe_irradiance_at( probes, probe, normal ) * ( w * blend );
            valid += w * blend;
        }
        if( has_ambient && blend < 1.0f )
        {
            sum += ne_probe_ambient_at( volumes, ambient_address, normal ) * ( w * ( 1.0f - blend ) );
            valid += w * ( 1.0f - blend );
        }
    }
    if( valid <= 1e-8f )
    {
        return result;
    }
    const float3 irradiance = sum / valid;
    if( any( !isfinite( irradiance ) ) )
    {
        return result;
    }
    result.irradiance = irradiance;
    result.weight = fade * saturate( valid / max( total, 1e-8f ) );
    return result;
}

// 格子のセルに重なるボリュームから、最初に重みのあるボリュームを読む(invalid_index ならプローブなし)
ne_probe_irradiance ne_sample_light_probes( uint volumes_index, uint probes_index, float3 position, float3 normal, float3 view )
{
    ne_probe_irradiance result;
    result.irradiance = float3( 0.0f, 0.0f, 0.0f );
    result.weight = 0.0f;
    if( volumes_index == ne::shader::invalid_index || probes_index == ne::shader::invalid_index )
    {
        return result;
    }
    ByteAddressBuffer volumes = g_buffers[ volumes_index ];
    ByteAddressBuffer probes = g_buffers[ probes_index ];
    const ne::shader::light_probe_header header = ne_load_light_probe_header( volumes );
    if( header.volume_count == 0 )
    {
        return result;
    }
    const float3 c = floor( ( position - header.grid_origin ) * header.grid_inverse_cell );
    if( !all( and( c >= 0.0f, c < float3( header.grid_counts ) ) ) )   // 格子の外(NaN もここで外す)
    {
        return result;
    }
    const uint3 cell = uint3( c );
    const uint packed = volumes.Load( header.grid_offset + ( cell.x + header.grid_counts.x * ( cell.y + header.grid_counts.y * cell.z ) ) * 4 );
    [loop] for( uint k = 0; k < ne::shader::light_probe_grid_entries; ++k )
    {
        const uint v = ( packed >> ( 8 * k ) ) & 0xFFu;
        if( v >= header.volume_count )
        {
            break;
        }
        result = ne_sample_light_probe_volume( volumes, probes, header, ne_load_light_probe_volume( volumes, v ), position, normal, view );
        if( result.weight > 0.0f )
        {
            break;
        }
    }
    return result;
}

#endif
