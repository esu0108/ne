// 急な所の岩(terrain.hlsl): 地形の形で変える岩の色(terrain::rock_look)と、近くの岩の板と割れ目(detail_*)。先に terrain_ground.hlsli を読む
#ifndef NE_TERRAIN_ROCK_HLSLI
#define NE_TERRAIN_ROCK_HLSLI

#include "terrain_ground.hlsli"

// --- 急な所の大きな模様 -------------------------------------------------------------------------------------------------

// 急な所(岩肌)の色を地形の形で変える(terrain::rock_look): 尾根は明るく、谷筋は暗く、高さに沿って地層の縞。n は地形の法線
// mask は効かせる割合(草の地面の所は 0)
float3 terrain_apply_rock_look( float3 color, float3 world, float3 n, float mask )
{
    const ne::shader::terrain_rock_look r = NE_TERRAIN_FRAME.rock;
    const float weight = r.amount * smoothstep( r.slope_start, r.slope_end, 1.0f - n.y ) * mask;
    if( weight <= 0.0f || ( NE_TERRAIN_FRAME.debug & ne::shader::terrain_debug_no_rock_look ) != 0u )
    {
        return color;
    }
    // くぼみ(正)・出っ張り(負): 周りの 4 点の高さの平均 − 真ん中
    const float d = r.curvature_radius;
    const float2 xz = world.xz;
    const float around = ( terrain_height( xz + float2( d, 0.0f ) ) + terrain_height( xz - float2( d, 0.0f ) ) + terrain_height( xz + float2( 0.0f, d ) ) +
                           terrain_height( xz - float2( 0.0f, d ) ) ) * 0.25f;
    const float concave = clamp( ( around - terrain_height( xz ) ) / r.curvature_depth, -1.0f, 1.0f );
    float3 tint = concave > 0.0f ? lerp( float3( 1.0f, 1.0f, 1.0f ), r.gully_tint, concave ) : lerp( float3( 1.0f, 1.0f, 1.0f ), r.ridge_tint, -concave );
    // 地層の縞: 高さの縞を大きな模様で傾けて揺らし、縞ごとに濃さを変える
    const float layer = ( world.y + ( ground_fbm( xz / 300.0f, 61u ) - 0.5f ) * r.band_height * 3.0f ) / r.band_height;
    const float strength = ground_noise( float2( floor( layer ), 7.0f ), 62u );   // 縞ごとの濃さ
    const float band = smoothstep( 0.35f, 0.5f, frac( layer ) ) * ( 1.0f - smoothstep( 0.7f, 0.85f, frac( layer ) ) ) * strength;
    tint *= lerp( float3( 1.0f, 1.0f, 1.0f ), r.band_tint, r.band_amount * band );
    return color * lerp( float3( 1.0f, 1.0f, 1.0f ), tint, weight );
}

// 3D の格子の点の乱数(0〜1)
float rock_hash( int3 c, uint salt )
{
    return ground_hash( int2( c.x, c.y * 7919 + c.z * 104729 ), salt );
}

// 3D の値ノイズ(0〜1)
float rock_noise( float3 p, uint salt )
{
    const int3 b = int3( floor( p ) );
    const float3 f = p - floor( p );
    const float3 u = f * f * ( 3.0f - 2.0f * f );
    const float x00 = lerp( rock_hash( b, salt ), rock_hash( b + int3( 1, 0, 0 ), salt ), u.x );
    const float x10 = lerp( rock_hash( b + int3( 0, 1, 0 ), salt ), rock_hash( b + int3( 1, 1, 0 ), salt ), u.x );
    const float x01 = lerp( rock_hash( b + int3( 0, 0, 1 ), salt ), rock_hash( b + int3( 1, 0, 1 ), salt ), u.x );
    const float x11 = lerp( rock_hash( b + int3( 0, 1, 1 ), salt ), rock_hash( b + int3( 1, 1, 1 ), salt ), u.x );
    return lerp( lerp( x00, x10, u.y ), lerp( x01, x11, u.y ), u.z );
}

// 格子の軸を斜めに回した値ノイズ(0〜1)。値ノイズは格子の点がうっすら並んで見えるので、2 つの大きさを別の向きに回して重ねる
// (回す行列は正規直交)
float rock_noise_turned( float3 p, uint salt )
{
    const float3x3 a = float3x3( 0.0f, 0.8f, 0.6f, -0.8f, 0.36f, -0.48f, -0.6f, -0.48f, 0.64f );
    const float3x3 b = float3x3( 0.64f, -0.48f, 0.6f, 0.6f, 0.8f, 0.0f, -0.48f, 0.36f, 0.8f );
    return rock_noise( mul( a, p ), salt ) * 0.65f + rock_noise( mul( b, p ) * 1.73f + 11.3f, salt + 1u ) * 0.35f;
}

// 節理(岩を割る平らな割れ目の面)の向き。空間に固定するので、崖の向きで見える割れ目の向きが変わる(本物の岩と同じ)。
// a・b はほぼ縦の 2 組(崖の向きで見えやすい方を使う。崖の面では割れ目がほぼ下りの向きに走り、下りの向きに長い崖の岩のモデルとそろう)、
// c は斜めに寝た 1 組(縦の割れ目の間を横に切る)
static const float3 rock_joint_a = float3( 0.9723f, 0.1203f, 0.2005f );
static const float3 rock_joint_b = float3( -0.2005f, 0.1203f, 0.9723f );
static const float3 rock_joint_c = float3( 0.2987f, 0.8762f, 0.3783f );

// 割れ目の位置のずれ(間隔の割合。等間隔に見えないように)
float rock_joint_jitter( int k, uint salt )
{
    return 0.42f * ( ground_hash( int2( k, 0 ), salt ) - 0.5f );
}

// 1 組の節理のうち、t(間隔で割った位置)の入っている間の番号、近い方の割れ目の側(−1・+1)と距離(間隔の割合)
struct rock_joint
{
    int index;
    int side;
    float distance;
};

rock_joint rock_joint_at( float t, uint salt )
{
    int i = int( floor( t ) );
    if( t < float( i ) + rock_joint_jitter( i, salt ) )
    {
        --i;
    }
    else if( t >= float( i + 1 ) + rock_joint_jitter( i + 1, salt ) )
    {
        ++i;
    }
    const float below = t - ( float( i ) + rock_joint_jitter( i, salt ) );
    const float above = float( i + 1 ) + rock_joint_jitter( i + 1, salt ) - t;
    rock_joint j;
    j.index = i;
    j.side = below < above ? -1 : 1;
    j.distance = min( below, above );
    return j;
}

// 割れ目の縁の形。dh はこちらの岩の板の高さ − 隣(メートル)、d は割れ目までの距離(メートル)。
// 高い側は縁が丸く落ちて側面が見え(x: 面の傾き)、低い側は隣の陰になる(y: 明るさ)
float2 rock_step( float d, float dh )
{
    const float r = clamp( abs( dh ), 0.06f, 0.8f );
    const float x = saturate( d / r );
    if( dh > 0.0f )
    {
        return float2( 2.2f * ( 1.0f - x ) * ( 1.0f - x ), 1.0f );
    }
    return float2( 0.6f * ( 1.0f - x ) * ( 1.0f - x ), 0.35f + 0.65f * saturate( d / ( abs( dh ) * 2.5f + 0.05f ) ) );
}

// 節理で割れた岩の板の、点の入っている板(縦の割れ目の間 column、その中の横の割れ目の間 row)と近い割れ目
struct rock_slab_cell
{
    rock_joint column;
    int row;
    int row_side;        // 近い横の割れ目の側(−1・+1)
    bool row_joint;      // 近い横の割れ目があるか(3 割は無い)
    float row_distance;  // 近い横の割れ目までの距離(メートル。無ければ大きな値)
    float cross_t;       // 横の割れ目の位置(板ごとにずらす前)
};

// axis は縦の節理の向き(rock_joint_a か b)、spacing は縦の割れ目の間隔(メートル。横は約 2 倍)
rock_slab_cell rock_slab_cell_at( float3 world, float3 axis, float spacing, uint salt )
{
    rock_slab_cell o;
    // 縦の割れ目: 大きくゆるく曲げ、少しだけ細かく揺らす
    const float bend = ( rock_noise( world / ( spacing * 3.7f ), salt ) - 0.5f ) * 0.5f + ( rock_noise( world / ( spacing * 0.55f ), salt + 1u ) - 0.5f ) * 0.08f;
    o.column = rock_joint_at( dot( world, axis ) / spacing + bend, salt );
    // 横の割れ目: 縦の割れ目の間ごとにずらす(縦の割れ目で止まる。れんがの目地のよう)。ところどころ無い
    const float cross_spacing = spacing * 2.1f;
    o.cross_t = dot( world, rock_joint_c ) / cross_spacing + ( rock_noise( world / ( spacing * 2.5f ), salt + 2u ) - 0.5f ) * 0.3f;
    const float row_t = o.cross_t + ground_hash( int2( o.column.index, 1 ), salt + 3u );
    o.row = int( floor( row_t ) );
    const float row_f = row_t - float( o.row );
    o.row_side = row_f < 0.5f ? -1 : 1;
    o.row_joint = ground_hash( int2( o.column.index, o.row + ( o.row_side > 0 ? 1 : 0 ) ), salt + 4u ) > 0.3f;
    o.row_distance = o.row_joint ? min( row_f, 1.0f - row_f ) * cross_spacing : 1e3f;
    return o;
}

// 板の高さ(メートル。0〜step_height)
float rock_slab_height( int column, int row, uint salt, float step_height )
{
    return ground_hash( int2( column, row ), salt + 5u ) * step_height;
}

// 大きさ spacing の板の奥行きの違いの最大(メートル)
float rock_step_height( float spacing )
{
    const ne::shader::terrain_rock_look r = NE_TERRAIN_FRAME.rock;
    return r.step_height * spacing / r.joint_spacing;
}

// 節理で割れた岩の板(1 つの大きさ)。normal に足す向き、明るさ(陰)、割れ目、板の奥行き(0: 奥〜1: 手前)
struct rock_slabs
{
    float3 slope;
    float occlusion;
    float crack;
    float depth;
};

rock_slabs rock_slabs_at( float3 world, float3 axis, float spacing, uint salt )
{
    const ne::shader::terrain_rock_look r = NE_TERRAIN_FRAME.rock;
    const float step_height = rock_step_height( spacing );
    const rock_slab_cell cell = rock_slab_cell_at( world, axis, spacing, salt );
    // 割れ目の両側の板の高さ
    const int column = cell.column.index;
    const float h = rock_slab_height( column, cell.row, salt, step_height );
    const int next_column = column + cell.column.side;
    const int next_row = int( floor( cell.cross_t + ground_hash( int2( next_column, 1 ), salt + 3u ) ) );
    const float h_column = rock_slab_height( next_column, next_row, salt, step_height );
    const float h_row = cell.row_joint ? rock_slab_height( column, cell.row + cell.row_side, salt, step_height ) : h;
    const float column_distance = cell.column.distance * spacing;
    const float2 a = rock_step( column_distance, h - h_column );
    const float2 c = rock_step( cell.row_distance, h - h_row );

    rock_slabs o;
    o.slope = a.x * float( cell.column.side ) * axis + c.x * float( cell.row_side ) * rock_joint_c;   // 割れ目へ向かって落ちる
    o.slope += ( float3( ground_hash( int2( column, cell.row ), salt + 6u ), ground_hash( int2( column, cell.row ), salt + 7u ),
                         ground_hash( int2( column, cell.row ), salt + 8u ) ) * 2.0f - 1.0f ) * r.slab_tilt;   // 板ごとの面の向き
    o.occlusion = a.y * c.y;
    o.crack = 1.0f - saturate( min( column_distance, cell.row_distance ) / ( 0.015f * spacing ) );   // 割れ目の幅は間隔の 1.5%
    o.depth = h / max( step_height, 1e-3f );
    return o;
}

// 縦の節理の 2 組のうち、崖の向きで見えやすい方(a の割合。境目は 0〜1 で両方を混ぜる)。n は地形の法線
float rock_use_a( float3 n )
{
    return smoothstep( -0.12f, 0.12f, length( cross( rock_joint_a, n ) ) - length( cross( rock_joint_b, n ) ) );
}

rock_slabs rock_slabs_on( float3 world, float3 n, float spacing, uint salt )
{
    const float use_a = rock_use_a( n );
    if( use_a >= 1.0f )
    {
        return rock_slabs_at( world, rock_joint_a, spacing, salt );
    }
    rock_slabs o = rock_slabs_at( world, rock_joint_b, spacing, salt + 20u );
    if( use_a > 0.0f )
    {
        const rock_slabs a = rock_slabs_at( world, rock_joint_a, spacing, salt );
        o.slope = lerp( o.slope, a.slope, use_a );
        o.occlusion = lerp( o.occlusion, a.occlusion, use_a );
        o.crack = lerp( o.crack, a.crack, use_a );
        o.depth = lerp( o.depth, a.depth, use_a );
    }
    return o;
}

// 岩の面と割れ目(terrain::rock_look の detail_*)。急な所の法線・色・AO を変える。n は地形の法線、footprint は 1 ピクセルの幅(メートル)。
// 花崗岩の崖のように、空間に固定した節理の面で岩を細長い板に割る: 板ごとに奥行きと向きが違い、高い板の縁は丸く落ち、低い板は陰になる。
// 大きな板(間隔の 3 倍)と小さな板の 2 つの大きさ。面の上はゆるい凹凸(細かいざらつきはテクスチャ)、
// 色は縦の雨の筋だけ(板ごとに色は変えない)
// mask は効かせる割合(草の地面の所は 0)
void terrain_apply_rock_detail( inout float3 normal, inout float3 color, inout float ao, float3 world, float3 n, float footprint, float mask )
{
    const ne::shader::terrain_rock_look r = NE_TERRAIN_FRAME.rock;
    const float weight = r.detail_amount * smoothstep( r.slope_start, r.slope_end, 1.0f - n.y ) * mask;
    if( weight <= 0.0f )
    {
        return;
    }
    // 画面で細かすぎる模様は消す(ちらつかない)
    const float big_spacing = r.joint_spacing * 3.0f;
    const float big = weight * ( 1.0f - smoothstep( big_spacing * 0.03f, big_spacing * 0.1f, footprint ) );
    if( big <= 0.0f )
    {
        return;
    }
    const float small = weight * ( 1.0f - smoothstep( r.joint_spacing * 0.03f, r.joint_spacing * 0.1f, footprint ) );

    const uint debug = NE_TERRAIN_FRAME.debug;   // 描く速さを調べるために一部を切る(terrain_debug_no_rock_*)
    float3 slope = float3( 0.0f, 0.0f, 0.0f );
    float occlusion = 1.0f;
    float crack = 0.0f;
    if( ( debug & ne::shader::terrain_debug_no_rock_big ) == 0u )
    {
        const rock_slabs b = rock_slabs_on( world, n, big_spacing, 100u );
        slope = b.slope * big;
        occlusion = lerp( 1.0f, b.occlusion * ( 0.55f + 0.45f * b.depth ), big );   // 奥の板は暗い
        crack = b.crack * big;
    }
    if( small > 0.0f )
    {
        if( ( debug & ne::shader::terrain_debug_no_rock_small ) == 0u )
        {
            const rock_slabs s = rock_slabs_on( world, n, r.joint_spacing, 200u );
            slope += s.slope * small * 0.7f;
            occlusion *= lerp( 1.0f, s.occlusion * ( 0.8f + 0.2f * s.depth ), small );
            crack = max( crack, s.crack * small * 0.8f );
        }
        if( ( debug & ne::shader::terrain_debug_no_rock_surface ) == 0u )
        {
            // 面のゆるい凹凸(細かいざらつきはテクスチャの法線。崖の岩のモデルと同じ)
            const float3 q = world / 1.4f;
            slope += ( float3( rock_noise_turned( q, 61u ), rock_noise_turned( q, 63u ), rock_noise_turned( q, 65u ) ) - 0.5f ) * 0.35f * small;
        }
    }
    slope -= n * dot( slope, n );   // 面に沿った向きだけ
    normal = normalize( normal + slope * r.detail_amount );
    // 縦の雨の筋(崖を流れた水のしみ)
    // 縦に伸ばした値ノイズを、水平に別の向きへ回して 2 つ重ねる(格子が等間隔の縦の縞に見えないように)
    const float2 h1 = float2( world.x * 0.8f + world.z * 0.6f, world.z * 0.8f - world.x * 0.6f );
    const float2 h2 = float2( world.x * 0.28f - world.z * 0.96f, world.z * 0.28f + world.x * 0.96f );
    const float streak = ( debug & ne::shader::terrain_debug_no_rock_surface ) != 0u
                             ? 0.5f
                             : rock_noise( float3( h1.x / 0.8f, world.y / 7.0f, h1.y / 0.8f ), 51u ) * 0.6f +
                                   rock_noise( float3( h2.x / 0.47f, world.y / 4.3f, h2.y / 0.47f ) + 7.7f, 52u ) * 0.4f;
    color *= lerp( 1.0f, ( 0.85f + 0.3f * streak ) * ( 1.0f - 0.5f * crack ), weight );
    ao *= occlusion * ( 1.0f - 0.7f * crack );
}

#endif
