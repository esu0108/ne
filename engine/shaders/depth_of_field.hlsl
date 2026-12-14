// ne.depth_of_field: 被写界深度(ボケ)。集める方式で散らす方式をまねる(Jimenez 2014 "Next Generation Post Processing
// in Call of Duty: Advanced Warfare"、Abadie 2018 "A Life of a Bokeh"(UE4 の Diaphragm DOF)の考え方)。半解像度で集める。
//
// 1. dof_setup_cs: 全解像度の 2x2 から半解像度の色と錯乱円の半径(一番手前のピクセルのもの。手前の物の輪郭を保つ)を作り、
//    16x16(全解像度で 32x32)のタイルごとに手前のぼけの最大・|半径| の最大と最小を求める(1 回の dispatch)
// 2. dof_neighbors_cs: タイルの近傍 ±2 の最大と最小(ぼけが隣のタイルから届く分)
// 3. dof_gather_cs: 近傍の最大の半径の円(か多角形)の上を輪で読み、奥のレイヤーと手前のレイヤーに分けて集める
//    - 読んだ点のぼけ(半径 r の円・多角形)が中心に届く割合 = saturate( r − 距離 + 0.5 )。重みは 1 / r²(光を面積に配る)
//    - 奥のレイヤー: 読んだ点の半径を中心の半径までに抑える(ぼけた背景が、ピントの合った物の上ににじまない)
//    - 手前のレイヤー: 半径を抑えない(ぼけた前景は、ピントの合った物の上にはみ出す)。覆う割合をアルファにする
// 4. dof_postfilter_cs: 3x3 のテントで、読む点の間の隙間をならす
// 5. dof_composite_cs: 全解像度で、くっきりした色 → 奥のレイヤー(半径 1〜3 ピクセルで切り替える)→ 手前のレイヤー(アルファ)の順に重ねる。
//    切り替えの半径は準備のパスの半解像度の半径を補間して使う(TAA の後の色はジッターが無いが、scene_depth にはある)
// 6. debug_circle_of_confusion_cs(ne.debug.circle_of_confusion): 錯乱円の大きさを色で出す

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "interop/depth_of_field.h"

ConstantBuffer<ne::shader::dof_constants> g_dof : register( b0, space0 );
ConstantBuffer<ne::shader::dof_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );
RWTexture2D<float4> g_out2 : register( u1, space0 );   // 準備のパスのタイル、集める・最終処理のパスの手前のレイヤー

static const float near_threshold = 0.5f;   // 半解像度で半径がこれより小さい手前のぼけは、奥のレイヤー(ピントの範囲)に入れる

// 錯乱円の半径(全解像度のピクセル。手前が負)
float coc_of( float depth )
{
    const float radius = ne::shader::dof_coc_radius( g_frame.coc_scale, g_frame.focus_ratio, depth );
    return clamp( radius, -g_frame.max_radius, g_frame.max_radius );
}

// ---- 1. 半解像度とタイル ----

// x = 手前のぼけの最大、y = |半径| の最大、z = |半径| の最小
groupshared float3 gs_tiles[ ne::shader::dof_tile_size * ne::shader::dof_tile_size ];

float3 merge_tiles( float3 a, float3 b )
{
    return float3( max( a.xy, b.xy ), min( a.z, b.z ) );
}

[numthreads( ne::shader::dof_tile_size, ne::shader::dof_tile_size, 1 )]
void dof_setup_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex )
{
    const int2 hp = int2( group.xy * ne::shader::dof_tile_size + thread.xy );
    float3 tile = float3( 0.0f, 0.0f, 1e30f );
    if( all( hp < int2( g_dof.half_width, g_dof.half_height ) ) )
    {
        Texture2D color = g_textures[ g_dof.color ];
        Texture2D depth = g_textures[ g_dof.depth ];
        const int2 last = int2( g_dof.width, g_dof.height ) - 1;
        float3 sum = 0.0f;
        float nearest = -1.0f;   // reversed-Z: 大きいほど手前
        [unroll]
        for( int y = 0; y < 2; ++y )
        {
            [unroll]
            for( int x = 0; x < 2; ++x )
            {
                const int2 p = min( hp * 2 + int2( x, y ), last );
                sum += color.Load( int3( p, 0 ) ).rgb;
                nearest = max( nearest, depth.Load( int3( p, 0 ) ).r );
            }
        }
        float3 average = sum * 0.25f;
        if( any( isnan( average ) ) || any( isinf( average ) ) )
        {
            average = 0.0f;
        }
        const float coc = coc_of( nearest ) * 0.5f;   // 半解像度のピクセル
        g_out[ hp ] = float4( average, coc );
        tile = float3( max( -coc, 0.0f ), abs( coc ), abs( coc ) );
    }

    gs_tiles[ index ] = tile;
    GroupMemoryBarrierWithGroupSync();
    [unroll]
    for( uint stride = ne::shader::dof_tile_size * ne::shader::dof_tile_size / 2; stride > 0; stride >>= 1 )
    {
        if( index < stride )
        {
            gs_tiles[ index ] = merge_tiles( gs_tiles[ index ], gs_tiles[ index + stride ] );
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if( index == 0 )
    {
        g_out2[ group.xy ] = float4( gs_tiles[ 0 ], 0.0f );
    }
}

// ---- 2. 近傍のタイル ----

[numthreads( ne::shader::dof_group_size, ne::shader::dof_group_size, 1 )]
void dof_neighbors_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 count = int2( g_dof.tiles_x, g_dof.tiles_y );
    const int2 t = int2( id.xy );
    if( any( t >= count ) )
    {
        return;
    }
    Texture2D tiles = g_textures[ g_dof.tiles ];
    const int reach = int( ne::shader::dof_neighbor_reach );
    float3 result = float3( 0.0f, 0.0f, 1e30f );
    for( int y = -reach; y <= reach; ++y )
    {
        for( int x = -reach; x <= reach; ++x )
        {
            result = merge_tiles( result, tiles.Load( int3( clamp( t + int2( x, y ), 0, count - 1 ), 0 ) ).xyz );
        }
    }
    g_out[ t ] = float4( result, 0.0f );
}

// ---- 3. 集める ----

// 絞りの形: 向き angle で、外接円の半径を 1 とした多角形の縁までの長さ(羽根が 3 枚未満なら円で 1)
float aperture_radius( float angle )
{
    if( g_frame.blades < 3 )
    {
        return 1.0f;
    }
    const float segment = 2.0f * ne_pi / float( g_frame.blades );
    const float a = angle - g_frame.blade_rotation;
    const float t = a - segment * floor( a / segment ) - segment * 0.5f;
    return cos( segment * 0.5f ) / cos( t );
}

struct dof_accumulator
{
    float3 far_sum;
    float  far_weight;
    float3 near_sum;
    float  near_weight;
    float  near_cover;   // 手前のレイヤーが中心を覆う割合の和(読む点 1 つあたり)
};

// 読んだ点 s(rgb、a = 半径)を、中心から(絞りの形で測った)距離 distance の所にあるものとして足す
void accumulate( inout dof_accumulator acc, float4 s, float distance, float center_coc, float radius )
{
    if( s.a < -near_threshold )
    {
        const float r = -s.a;
        const float cover = saturate( r - distance + 0.5f );
        const float weight = cover / ( r * r );
        acc.near_sum += s.rgb * weight;
        acc.near_weight += weight;
        acc.near_cover += cover * ( radius * radius ) / ( r * r );   // 半径 r のぼけが覆う面積で割り戻す
    }
    else
    {
        // ピントの合った中心と、奥がぼけた中心: 奥のぼけは中心の半径までしか届かない
        const float r = center_coc >= -near_threshold ? min( abs( s.a ), max( center_coc, 0.0f ) ) : abs( s.a );
        const float cover = saturate( r - distance + 0.5f );
        const float weight = cover / max( r * r, 0.25f );
        acc.far_sum += s.rgb * weight;
        acc.far_weight += weight;
    }
}

[numthreads( ne::shader::dof_group_size, ne::shader::dof_group_size, 1 )]
void dof_gather_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_dof.half_width, g_dof.half_height );
    const int2 hp = int2( id.xy );
    if( any( hp >= size ) )
    {
        return;
    }
    Texture2D half_texture = g_textures[ g_dof.half_color ];
    const float4 center = half_texture.Load( int3( hp, 0 ) );
    const float radius = g_textures[ g_dof.neighbors ].Load( int3( hp / int( ne::shader::dof_tile_size ), 0 ) ).y;
    if( radius < 0.5f )
    {
        g_out[ hp ] = float4( center.rgb, 1.0f );   // 近くにぼけが無い
        g_out2[ hp ] = 0.0f;
        return;
    }

    dof_accumulator acc = (dof_accumulator)0;
    accumulate( acc, center, 0.0f, center.a, radius );
    const uint rings = g_frame.rings;
    const float2 origin = float2( hp ) + 0.5f;
    for( uint k = 1; k <= rings; ++k )
    {
        const uint count = 8 * k;
        const float distance = radius * float( k ) / float( rings );
        const float offset = ( k & 1 ) ? 0.5f : 0.0f;   // 隣の輪と角度をずらす
        for( uint j = 0; j < count; ++j )
        {
            const float angle = ( float( j ) + offset ) * ( 2.0f * ne_pi / float( count ) );
            float2 direction;
            sincos( angle, direction.y, direction.x );
            const float2 position = origin + direction * ( distance * aperture_radius( angle ) );
            const int2 q = clamp( int2( floor( position ) ), 0, size - 1 );
            accumulate( acc, half_texture.Load( int3( q, 0 ) ), distance, center.a, radius );
        }
    }

    const float samples = 1.0f + 4.0f * float( rings ) * float( rings + 1 );
    const float3 far_color = acc.far_weight > 0.0f ? acc.far_sum / acc.far_weight : center.rgb;
    const float alpha = saturate( acc.near_cover / samples );
    const float3 near_color = acc.near_weight > 0.0f ? acc.near_sum / acc.near_weight : 0.0f;
    g_out[ hp ] = float4( far_color, 1.0f );
    g_out2[ hp ] = float4( near_color * alpha, alpha );
}

// ---- 4. 最終処理 ----

[numthreads( ne::shader::dof_group_size, ne::shader::dof_group_size, 1 )]
void dof_postfilter_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_dof.half_width, g_dof.half_height );
    const int2 hp = int2( id.xy );
    if( any( hp >= size ) )
    {
        return;
    }
    Texture2D far_layer = g_textures[ g_dof.far_layer ];
    Texture2D near_layer = g_textures[ g_dof.near_layer ];
    const float radius = g_textures[ g_dof.neighbors ].Load( int3( hp / int( ne::shader::dof_tile_size ), 0 ) ).y;
    if( radius < 0.5f )
    {
        g_out[ hp ] = far_layer.Load( int3( hp, 0 ) );
        g_out2[ hp ] = near_layer.Load( int3( hp, 0 ) );
        return;
    }
    float4 far_sum = 0.0f;
    float4 near_sum = 0.0f;
    [unroll]
    for( int y = -1; y <= 1; ++y )
    {
        [unroll]
        for( int x = -1; x <= 1; ++x )
        {
            const float weight = float( ( 2 - abs( x ) ) * ( 2 - abs( y ) ) );   // テント(1 2 1)
            const int3 q = int3( clamp( hp + int2( x, y ), 0, size - 1 ), 0 );
            far_sum += far_layer.Load( q ) * weight;
            near_sum += near_layer.Load( q ) * weight;
        }
    }
    g_out[ hp ] = far_sum / 16.0f;
    g_out2[ hp ] = near_sum / 16.0f;
}

// ---- 5. 重ねる ----

[numthreads( ne::shader::dof_group_size, ne::shader::dof_group_size, 1 )]
void dof_composite_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 p = int2( id.xy );
    if( any( p >= int2( g_dof.width, g_dof.height ) ) )
    {
        return;
    }
    const float3 sharp = g_textures[ g_dof.color ].Load( int3( p, 0 ) ).rgb;
    const float radius = g_textures[ g_dof.neighbors ].Load( int3( ( p / 2 ) / int( ne::shader::dof_tile_size ), 0 ) ).y;
    if( radius < 0.5f )
    {
        g_out[ p ] = float4( sharp, 1.0f );
        return;
    }
    const float2 uv = ( float2( p ) + 0.5f ) * 0.5f / float2( g_dof.half_width, g_dof.half_height );
    const float coc = g_textures[ g_dof.half_color ].SampleLevel( g_linear_clamp, uv, 0.0f ).a * 2.0f;   // 全解像度のピクセル
    const float3 far_color = g_textures[ g_dof.far_layer ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
    const float4 near_color = g_textures[ g_dof.near_layer ].SampleLevel( g_linear_clamp, uv, 0.0f );
    const float3 base = lerp( sharp, far_color, saturate( ( coc - 1.0f ) * 0.5f ) );   // 奥のぼけが 1〜3 ピクセルで半解像度へ
    g_out[ p ] = float4( base * ( 1.0f - near_color.a ) + near_color.rgb, 1.0f );
}

// ---- デバッグ表示(ne.debug.circle_of_confusion)----

// 錯乱円の大きさを色で出す: 手前は青、ピントの範囲(半径 1 ピクセル未満)は緑、奥は橙。濃さは max_radius で一番濃い。
// 形が分かるように、元の色の明るさを薄く足す
[numthreads( ne::shader::dof_group_size, ne::shader::dof_group_size, 1 )]
void debug_circle_of_confusion_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 p = int2( id.xy );
    if( any( p >= int2( g_dof.width, g_dof.height ) ) )
    {
        return;
    }
    const float3 color = g_textures[ g_dof.color ].Load( int3( p, 0 ) ).rgb;
    const float coc = coc_of( g_textures[ g_dof.depth ].Load( int3( p, 0 ) ).r );
    const float luminance = ne_luminance( color );
    const float amount = max( saturate( abs( coc ) / g_frame.max_radius ), 0.3f );
    const float3 tint = abs( coc ) < 1.0f ? float3( 0.1f, 0.8f, 0.1f ) : ( coc < 0.0f ? float3( 0.1f, 0.4f, 1.0f ) : float3( 1.0f, 0.5f, 0.1f ) );
    g_out[ p ] = float4( tint * amount + luminance * 0.15f, 1.0f );
}
