// 地形の草(ne.terrain_grass)。カメラの周りの輪ごとに、格子の点に草の株を 1 つずつ頂点シェーダーで生やして GBuffer に描き足す。
// 頂点バッファは使わない(SV_InstanceID がカリングの選んだ株、SV_VertexID が株の中の葉と葉の頂点)。
// - 輪: 内側ほど細かい格子(外へ 1 つ進むごとに間隔と範囲が 2 倍)。格子は間隔の倍数にそろえ、カメラが動いても草は動かない
// - 生やす所: マスの塗り(道・敷地)が無く、描く水面より高く、傾きが緩く、雪より低い所(雪の始まる高さへ向けて疎らに)。格子の点ごとの乱数で density の割合だけ(覆いの所は茂みの模様の中だけ。茂る割合はおよそ cover_density)
// - 株: blades 枚の葉が根元から外へ広がる。背丈と色は大きな模様でムラにし、一番外の輪の終わりへ向けて低くして消す
// - 葉 1 枚: 節 g_frame.segments の細長い弧(根元で傾き、先へ弓なりに曲がる)。いつもの風下へ寝かせ(lodging)、
//   風下へ流れる突風の模様(gust)の所はさらに倒れる。小さな揺れも足す。ところどころ枯れ葉
// - 遠くの輪(g_frame.leaf_kind が terrain_grass_leaf_bundle): 葉の束。根元から扇に開く三角形 1 つを、根元から伸びる何本かの細い葉の形に切り抜く(grass_strand())。
//   葉 1 本ずつは描けない距離でも、地面が葉で覆われ、葉の束と、その間の陰が見える
// - カリング(terrain_grass_cull_cs。gpu.grass_cull): 株ごとに 1 回だけ生やすかを判定し、画面の外の株と、先に描いた深度(デプスプリパスの
//   木と地形)に隠れた株を捨て、残った株を詰めて書く。頂点シェーダーは選んだ株(SV_InstanceID)を読んで葉を作るだけ(間接描画)
// 高さの読み方とマスの塗りは terrain_common.hlsli

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/occlusion.hlsli"
#include "ne/view.hlsli"

#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_grass_frame> g_frame : register( b1, space0 );

#define NE_TERRAIN_FRAME g_frame.terrain
#include "terrain_common.hlsli"
#include "terrain_ground.hlsli"

#define NE_GRASS g_frame.terrain.grass   // 草の見た目(ne::shader::terrain_grass_look)

struct grass_vs_output
{
    float4 position      : SV_Position;
    float3 normal        : NORMAL0;
    float3 color         : COLOR0;
    float  along         : TEXCOORD0;   // 根元 0 〜 先 1
    float3 world         : TEXCOORD1;   // ワールドの位置(グリッドと強調を重ねる)
    float  blend         : TEXCOORD2;   // 遠くで地面になじませる割合(0〜1。根元の暗さを消す)
    float  roughness     : TEXCOORD3;   // 葉ごとの粗さ(つやのある葉が日を照り返す)
    float  across        : TEXCOORD4;   // 幅の向きの位置(左 0 〜 右 1)
    nointerpolation float2 strands : TEXCOORD5;   // 葉の束: ( 切り抜く葉の数(0 なら葉の束ではない。切り抜かない), 乱数の種 )
    float4 current_clip  : MOTION0;
    float4 previous_clip : MOTION1;
};

// 覆いの所の茂み(0〜1): 大きさ patch_size の模様が、茂る割合 cover_density に合う高さを越えた所だけ 1 へ上がる(縁はぼかす)。
// 2 オクターブを格子に沿わない向きで重ね、四角い形を目立たせない
float grass_patch( float2 xz, float patch_size, float cover_density )
{
    const float2 p = xz / max( patch_size, 0.1f );
    const float n = ground_noise( p, 21u ) * 0.65f + ground_noise( float2( p.x * 0.6f - p.y * 0.8f, p.x * 0.8f + p.y * 0.6f ) * 2.3f, 22u ) * 0.35f;
    // 値ノイズは真ん中に寄るので、割合を模様の高さへ直すのに広げる(0 なら茂みなし、1 ならどこも茂る)
    const float threshold = lerp( 0.78f, 0.22f, saturate( cover_density ) );
    return smoothstep( threshold - 0.06f, threshold + 0.06f, n );
}

// 一番内側の輪の 2 倍より遠い株は、遠いほど低く、地面の草原の色に寄せる(疎らで太い株が点々と浮かない)。
// 描く範囲の 3/4 で寄せ終わる(草として見える距離を長く)
float grass_far_blend( float distance_3d )
{
    const float blend_start = 2.0f * NE_GRASS.near_radius;
    return smoothstep( blend_start, lerp( blend_start, g_frame.max_radius, 0.75f ), distance_3d );
}

// 葉の曲線: 根元で傾き tilt(鉛直から)、先までに curve だけ曲がる弧の、長さの割合 t の所。( 倒れる向きへの距離, 高さ ) / 長さ
float2 grass_arc( float tilt, float curve, float t )
{
    if( abs( curve ) < 1e-3f )
    {
        return float2( sin( tilt ), cos( tilt ) ) * t;
    }
    const float end = tilt + curve * t;
    return float2( cos( tilt ) - cos( end ), sin( end ) - sin( tilt ) ) / curve;
}

// 格子の点 index(この輪の)の株を判定する。生やさない点は false。株ごとに 1 回(カリングが呼ぶ)
bool grass_place( uint index, out ne::shader::terrain_grass_clump clump )
{
    clump = (ne::shader::terrain_grass_clump)0;
    // 格子の点(間隔の倍数の整数の座標。乱数の種)= 株 1 つ
    const uint2 grid_index = uint2( index % g_frame.grid_count, index / g_frame.grid_count );
    const float2 corner = g_frame.grid_origin + float2( grid_index ) * g_frame.spacing;
    const int2 cell = int2( floor( corner / g_frame.spacing + 0.5f ) );
    if( ground_hash( cell, 0u ) >= NE_GRASS.density )
    {
        return false;
    }
    const float2 jitter = float2( ground_hash( cell, 1u ), ground_hash( cell, 2u ) );
    const float2 xz = corner + jitter * g_frame.spacing;
    const float reach = length( xz - g_frame.center );
    // 輪の境目は ±terrain_grass_ring_overlap だけ重ね、内の輪の株は縮み、外の輪の株は育つ(入れ替わりがなめらか。ポッピングしない)
    const float overlap = ne::shader::terrain_grass_ring_overlap;
    const float lowest = g_frame.inner_radius * ( 1.0f - overlap );
    const float highest = g_frame.outer_radius * ( 1.0f + overlap );
    if( reach < lowest || reach >= highest || any( xz < terrain_min() ) || any( xz > terrain_max() ) )
    {
        return false;
    }
    float presence = 1.0f - smoothstep( g_frame.outer_radius * ( 1.0f - overlap ), highest, reach );   // 株の大きさの割合(0 で消える)
    if( g_frame.inner_radius > 0.0f )
    {
        presence *= smoothstep( lowest, g_frame.inner_radius * ( 1.0f + overlap ), reach );
    }
    // 輪の外側の半分で、外の端の keep_end まで株を間引く(次の輪の草の量へなだらかにつなぐ)。株ごとの乱数で、間引く株は消さずに縮める
    const float thin = saturate( ( reach - lerp( g_frame.inner_radius, g_frame.outer_radius, 0.5f ) ) / max( 0.5f * ( g_frame.outer_radius - g_frame.inner_radius ), 1e-3f ) );
    const float keep = pow( g_frame.keep_end, thin );
    presence *= saturate( ( keep * 1.2f - ground_hash( cell, 18u ) ) / 0.2f );
    if( presence <= 0.02f )
    {
        return false;
    }

    // 生やす所か
    const float ground = terrain_height( xz );
    const float d = 1.0f;
    const float2 slope = float2( terrain_height( xz + float2( d, 0.0f ) ), terrain_height( xz + float2( 0.0f, d ) ) ) - ground;   // 1 メートルあたり
    const float3 ground_normal = normalize( float3( -slope.x, 1.0f, -slope.y ) );
    const float rule_slope = terrain_rule_slope( xz );   // 地形の塗り分けと同じ傾き
    if( terrain_cell_value( xz ) != 0u || ground < terrain_ground_water( xz, ground ) + NE_GRASS.min_above_water ||
        rule_slope > NE_GRASS.max_slope || 1.0f - ground_normal.y > terrain_steep_end )
    {
        return false;
    }
    // 高い所ほど株を間引く(雪の始まる高さへ向けて疎らに。地面の草の色と同じ決まり)
    const float rule_height = terrain_rule_height( float3( xz.x, ground, xz.y ), ground_normal );
    if( ground_hash( cell, 10u ) < grass_snow_thinning( rule_height ) )
    {
        return false;
    }
    // 覆い(森の地面など)の所は、茂みの模様の中だけに生やす(一様に間引くと毛が抜けたように見える)
    const float cover = terrain_cover( xz );
    if( cover > 0.0f && ground_hash( cell, 8u ) >= lerp( 1.0f, grass_patch( xz, NE_GRASS.cover_patch_size, NE_GRASS.cover_density ), cover ) )
    {
        return false;
    }
    // 覆い 1 以降(苔・砂浜など)の所は、重みに比例して生やさない
    if( ground_hash( cell, 9u ) < terrain_grass_bare( xz ) )
    {
        return false;
    }

    // 株: 背丈と色のムラ(大きな模様)。一番外の輪の終わりへ向けて低くして消す
    // 消し方となじませ方はカメラからの距離(3D)で決める(水平な距離だと、上から見下ろしたときに真下だけ草の濃い円が見える)
    const float distance_3d = distance( float3( xz.x, ground, xz.y ), ne_view.camera_position );
    const float fade = 1.0f - smoothstep( g_frame.fade_radius, g_frame.max_radius, distance_3d );
    const float mottle = grass_mottle( xz );   // 背丈と色のムラ(0〜1)
    const float vigor = grass_vigor( xz );     // 育ち具合(水辺やくぼ地は丈が高く、尾根は低い)
    const float clump_height = NE_GRASS.height * grass_vigor_height( vigor ) * lerp( 0.75f, 1.2f, mottle ) * lerp( 0.8f, 1.2f, ground_hash( cell, 3u ) ) * fade *
                               lerp( 1.0f, 0.7f, grass_far_blend( distance_3d ) ) * presence;
    if( clump_height < 0.02f )
    {
        return false;
    }
    clump.xz = xz;
    clump.ground = ground;
    clump.height = clump_height;
    clump.slope = slope;
    clump.presence = presence;
    clump.gust = grass_gust( xz ) * NE_GRASS.gust;
    clump.mottle = mottle;
    clump.vigor = vigor;
    clump.rule_slope = rule_slope;
    clump.rule_height = rule_height;
    clump.cell = asuint( cell );
    return true;
}

// 株の葉が届く範囲の球(根元の高さから背丈の分。葉は株の中に散らし、倒れて背丈ほど横へ出る)
float4 grass_clump_bounds( ne::shader::terrain_grass_clump clump )
{
    const float radius = clump.height + NE_GRASS.clump_radius * g_frame.clump_scale;
    return float4( clump.xz.x, clump.ground + 0.5f * clump.height, clump.xz.y, radius );
}

// 画面の中にあり、先に描いた深度(デプスプリパス。木と地形)に隠れていないか。
// 株の葉が届く球が画面に入り、先に描いた深度に隠れていない(ne/occlusion.hlsli)
bool grass_visible( float4 sphere )
{
    const float4x4 m = ne_view.view_projection;
    const float4 planes[ 5 ] = { m[ 3 ] + m[ 0 ], m[ 3 ] - m[ 0 ], m[ 3 ] + m[ 1 ], m[ 3 ] - m[ 1 ], m[ 3 ] - m[ 2 ] };   // 左右上下と手前
    [unroll] for( uint i = 0; i < 5; ++i )
    {
        if( dot( planes[ i ].xyz, sphere.xyz ) + planes[ i ].w < -sphere.w * length( planes[ i ].xyz ) )
        {
            return false;
        }
    }
    return !ne_occluded( sphere, g_frame.pyramid );
}

// カリング(gpu.grass_cull): この輪の格子の点ごとに株を判定し、画面の中で隠れていない株だけを選んだ株のバッファに詰めて書き、
// 引数バッファのこの輪のインスタンスの数を数える(頂点シェーダーは株を判定し直さない)
RWByteAddressBuffer g_clumps_out : register( u0, space0 );
RWByteAddressBuffer g_arguments : register( u1, space0 );

[numthreads( ne::shader::terrain_grass_cull_group, 1, 1 )]
void terrain_grass_cull_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_frame.grid_count * g_frame.grid_count )
    {
        return;
    }
    ne::shader::terrain_grass_clump clump;
    if( !grass_place( id.x, clump ) || !grass_visible( grass_clump_bounds( clump ) ) )
    {
        return;
    }
    uint slot;
    g_arguments.InterlockedAdd( g_frame.ring * 16u + 4u, 1u, slot );   // indirect_draw::instance_count
    const uint address = ( g_frame.first_clump + slot ) * 64u;
    g_clumps_out.Store4( address, asuint( float4( clump.xz, clump.ground, clump.height ) ) );
    g_clumps_out.Store4( address + 16u, asuint( float4( clump.slope, clump.presence, clump.gust ) ) );
    g_clumps_out.Store4( address + 32u, asuint( float4( clump.mottle, clump.vigor, clump.rule_slope, clump.rule_height ) ) );
    g_clumps_out.Store4( address + 48u, uint4( clump.cell, 0u, 0u ) );
}

ne::shader::terrain_grass_clump grass_load_clump( uint instance_id )
{
    const uint address = ( g_frame.first_clump + instance_id ) * 64u;
    const float4 a = asfloat( g_buffers[ g_frame.clumps ].Load4( address ) );
    const float4 b = asfloat( g_buffers[ g_frame.clumps ].Load4( address + 16u ) );
    const float4 c = asfloat( g_buffers[ g_frame.clumps ].Load4( address + 32u ) );
    const uint4 d = g_buffers[ g_frame.clumps ].Load4( address + 48u );
    ne::shader::terrain_grass_clump clump;
    clump.xz = a.xy;
    clump.ground = a.z;
    clump.height = a.w;
    clump.slope = b.xy;
    clump.presence = b.z;
    clump.gust = b.w;
    clump.mottle = c.x;
    clump.vigor = c.y;
    clump.rule_slope = c.z;
    clump.rule_height = c.w;
    clump.cell = d.xy;
    clump.padding = float2( 0.0f, 0.0f );
    return clump;
}

// 頂点シェーダー: インスタンス = カリングが選んだ株、頂点 = 株の中の葉と葉の頂点
grass_vs_output terrain_grass_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::terrain_grass_clump clump = grass_load_clump( instance_id );
    const float2 xz = clump.xz;
    const float ground = clump.ground;
    const float2 slope = clump.slope;
    const float3 ground_normal = normalize( float3( -slope.x, 1.0f, -slope.y ) );
    const float rule_slope = clump.rule_slope;
    const float rule_height = clump.rule_height;
    const int2 cell = asint( clump.cell );
    const float presence = clump.presence;
    const float mottle = clump.mottle;
    const float vigor = clump.vigor;
    const float clump_height = clump.height;
    const float gust = clump.gust;
    const float distance_3d = distance( float3( xz.x, ground, xz.y ), ne_view.camera_position );
    const float blend = grass_far_blend( distance_3d );

    // 株の中の葉 1 枚(乱数の種は株と葉の番号)
    const bool bundle = g_frame.leaf_kind == ne::shader::terrain_grass_leaf_bundle;   // 葉の束(根元から扇に開く三角形 1 つ)
    const uint segments = bundle ? 1u : max( g_frame.segments, 1u );
    const uint blade_vertices = ne::shader::terrain_grass::leaf_vertices( g_frame.leaf_kind, segments );
    const uint blade = vertex_id / blade_vertices;
    const int2 seed = cell * 64 + int2( int( blade ), int( blade * 7u ) );
    const float h0 = ground_hash( seed, 11u ), h1 = ground_hash( seed, 12u ), h2 = ground_hash( seed, 13u ), h3 = ground_hash( seed, 14u );
    const float h4 = ground_hash( seed, 16u ), h5 = ground_hash( seed, 17u );
    const float spread_angle = h0 * 2.0f * ne_pi;
    const float2 root_xz = xz + float2( cos( spread_angle ), sin( spread_angle ) ) * NE_GRASS.clump_radius * g_frame.clump_scale * sqrt( h1 );   // 株の中に散らす(外の輪は間隔に合わせて広く)
    const float root_y = ground + dot( slope, root_xz - xz );
    const float length_ = clump_height * lerp( 0.6f, 1.15f, h2 );
    // 倒れる向き: 葉ごとの乱数の向きを、いつもの風下へ寄せる(株から外へ広げると丸い房が並んで見える)
    const float lean_angle = h4 * 2.0f * ne_pi;
    const float2 lean = normalize( lerp( float2( cos( lean_angle ), sin( lean_angle ) ), NE_GRASS.wind_direction,
                                         saturate( NE_GRASS.lodging * 0.85f + gust * 0.5f ) ) + 1e-4f );
    const float2 across_dir = float2( -lean.y, lean.x );
    const float flutter = NE_GRASS.wind * 0.18f * sin( NE_GRASS.time * ( 2.3f + h3 ) + dot( root_xz, NE_GRASS.wind_direction ) * 0.9f + h3 * 6.0f );
    const float tilt = lerp( 0.08f, 0.5f, h5 ) + NE_GRASS.lodging * 0.35f + gust * 0.35f;       // 根元の傾き
    const float curve = NE_GRASS.curl * lerp( 0.6f, 1.4f, h3 ) + NE_GRASS.lodging * 0.8f + gust * 1.1f + flutter;   // 先までに曲がる角度

    // 頂点: 四角の列(節 j と j + 1)と先の三角形。( 節, 左右 )
    static const uint2 quad[ 6 ] = { uint2( 0, 0 ), uint2( 0, 1 ), uint2( 1, 0 ), uint2( 0, 1 ), uint2( 1, 1 ), uint2( 1, 0 ) };
    // 葉の束は、根元の点と、先の左右の 2 点
    const uint k = vertex_id % blade_vertices;
    const uint body = ( segments - 1u ) * 6u;
    uint level, right;
    bool tip_point = false;     // 幅の無い点(葉の先。葉の束では根元)
    if( bundle )
    {
        level = k == 0u ? 0u : 1u;
        right = k == 2u ? 1u : 0u;
        tip_point = k == 0u;
    }
    else if( k < body )
    {
        level = k / 6u + quad[ k % 6u ].x;
        right = quad[ k % 6u ].y;
    }
    else
    {
        level = segments - 1u + ( k - body ) / 2u;
        right = ( k - body ) & 1u;
        tip_point = k - body == 2u;
    }
    const float t = float( level ) / float( segments );
    const float2 arc = grass_arc( tilt, curve, t ) * length_;
    const float blade_width = g_frame.width * presence;
    const float half_width = tip_point ? 0.0f : 0.5f * blade_width * ( bundle ? 1.0f : ne::shader::terrain_grass::blade_width( t ) );
    const float side_sign = right == 0u ? -1.0f : 1.0f;
    const float2 offset = lean * arc.x + across_dir * half_width * side_sign;
    float3 world = float3( root_xz.x + offset.x, root_y + arc.y, root_xz.y + offset.y );
    world.y = max( world.y, terrain_height( world.xz ) + 0.02f );   // 垂れた先が地面に潜らない

    // 法線: 葉の面(曲線の接線と幅の向きに直角、カメラの側)。縁ほど幅の向きへ傾けて丸める。遠くは地面の法線へ寄せる(地面となじむ)
    const float angle = tilt + curve * t;
    const float3 tangent = float3( lean.x * sin( angle ), cos( angle ), lean.y * sin( angle ) );
    const float3 across3 = float3( across_dir.x, 0.0f, across_dir.y );
    float3 face = normalize( cross( across3, tangent ) );
    if( dot( face, ne_view.camera_position - world ) < 0.0f )
    {
        face = -face;
    }
    face = normalize( face + across3 * side_sign * 0.35f * ( tip_point ? 0.0f : 1.0f ) );

    // 色: 根元から先へ、株ごとの明るさ、大きなムラ(黄みなど)、ところどころの枯れ葉
    // 法線: 近くは葉の面、少し離れると地面の向きにそろえる(寝た葉の面が日を背にして、明るい地面の上の暗い筋に見えない)
    const float settle = grass_settle( distance_3d );   // 0 = 近く、1 = 地面になじんだ
    const float far_blend = lerp( 0.25f, 1.0f, settle );
    // 少し離れると根元の暗い色も見えなくする(暗い筋に見えない)
    float3 color = lerp( NE_GRASS.base_color, NE_GRASS.tip_color, lerp( t, 0.6f + 0.4f * t, settle ) ) * lerp( 0.82f, 1.12f, ground_hash( cell, 7u ) );
    // 葉ごとの明るさ(近くほど散らす。日の当たる明るい葉と陰の葉)。近くの根元は、周りの葉に日を遮られて暗い
    const float h6 = ground_hash( seed, 19u );
    color *= lerp( lerp( 0.7f, 1.35f, h6 ), lerp( 0.9f, 1.08f, h6 ), settle );
    color *= lerp( lerp( 0.45f, 1.0f, saturate( t * 2.0f ) ), 1.0f, settle );
    color = grass_vary( color, xz, mottle, vigor );
    color = lerp( color, NE_GRASS.patch_color * lerp( 0.7f, 1.0f, t ), NE_GRASS.patch_amount * smoothstep( 0.3f, 0.9f, mottle ) );
    if( ground_hash( seed, 15u ) < NE_GRASS.dry + NE_GRASS.vigor_dry_leaves * max( -vigor, 0.0f ) && blend < 0.5f )
    {
        color = NE_GRASS.dry_color * lerp( 0.75f, 1.1f, t );
    }

    if( blend > 0.0f )
    {
        // 遠くの葉は草原を見たときの色へ寄せる(根元は少し暗く、先は少し明るく。筋は葉には付けない)
        const terrain_meadow_look meadow =
            terrain_meadow( terrain_ground_point_at( float3( xz.x, ground, xz.y ), rule_slope, rule_height ), 1.0f - ground_normal.y, float2( 0.0f, 0.0f ), float2( 0.0f, 0.0f ) );
        color = lerp( color, meadow.canopy * lerp( 0.9f, 1.15f, t ), blend * 0.9f * saturate( meadow.weight * 4.0f ) );
    }

    grass_vs_output output;
    output.position = mul( ne_view.view_projection, float4( world, 1.0f ) );
    output.normal = normalize( lerp( face, ground_normal, far_blend ) );
    output.color = color;
    output.along = t;
    output.world = world;
    output.blend = max( blend, settle );
    output.roughness = lerp( lerp( 0.45f, 0.8f, ground_hash( seed, 20u ) ), 0.7f, settle );   // 遠くはそろえる(細かい照りがちらつく)
    output.across = tip_point ? 0.5f : float( right );
    // 葉の束に切り抜く葉の数: 葉 1 本の幅は strand_pitch。1 ピクセルの 2 倍より細い葉は描けない(ちらつく)ので、遠いほど本数を減らす
    const float pixel = ne_view.pixel_spread * distance_3d;
    output.strands = float2( bundle ? max( floor( blade_width / max( g_frame.strand_pitch, 2.0f * pixel ) + 0.5f ), 1.0f ) : 0.0f, floor( h0 * 4095.0f ) );
    output.current_clip = mul( ne_view.unjittered_view_projection, float4( world, 1.0f ) );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( world, 1.0f ) );   // 風の揺れは数えない
    return output;
}

struct grass_ps_output
{
    ne_gbuffer_output gbuffer;     // SV_Target0〜4
    float2 motion : SV_Target5;    // motion_vectors
};

// 1 ピクセルが覆う x・z の幅(その点を通る水平な面の上。地面の上の線と同じ太さになる。葉の面の ddx は向きがばらばらで使えない)
float2 grass_pixel_footprint( float3 world )
{
    const float3 ray = world - ne_view.camera_position;
    const float size = ne_view.pixel_spread * max( dot( ray, ne_view.camera_forward ), 1e-3f );
    const float3 v = normalize( ray );
    const float flat = max( abs( v.y ), 0.05f );
    // 画面の右・上へ 1 ピクセル動かしたときの、水平な面の上での動き
    const float3 dx = ( ne_view.camera_right - v * ( ne_view.camera_right.y / ( v.y >= 0.0f ? flat : -flat ) ) ) * size;
    const float3 dy = ( ne_view.camera_up - v * ( ne_view.camera_up.y / ( v.y >= 0.0f ? flat : -flat ) ) ) * size;
    return terrain_pixel_footprint( dx, dy );
}

// 葉の束の切り抜き。三角形(根元の点から先の辺へ開く)を、根元から伸びる count 本の細い葉にする。葉ごとに長さ・位置・明るさが違う。
// 返すのは葉の明るさの倍率(葉の外なら 0 以下 = 描かない)。across は幅の向きの位置、along は根元 0 〜 先 1。
// 葉の形の決まりは interop の terrain_grass::strand_cover()(葉の面積を数える grass_rings.cpp と同じ式)
float grass_strand( float across, float along, float count, float seed )
{
    // 根元の点から見た向き(0〜1)で、束を count 個の持ち分に分ける(葉は根元から放射に伸びる)
    const float direction = saturate( ( across - 0.5f ) / max( along, 1e-3f ) + 0.5f ) * count;
    const float index = min( floor( direction ), count - 1.0f );
    const int2 id = int2( int( index ), int( seed + 0.5f ) );
    const float top = lerp( ne::shader::terrain_grass_strand_top_min, 1.0f, ground_hash( id, 31u ) );
    const float center = 0.5f + ( ground_hash( id, 32u ) - 0.5f ) * ne::shader::terrain_grass_strand_wander;
    if( abs( direction - index - center ) >= 0.5f * ne::shader::terrain_grass::strand_cover( along, top ) )
    {
        return 0.0f;
    }
    return lerp( 0.75f, 1.25f, ground_hash( id, 33u ) );   // 日の当たる葉と陰の葉
}

grass_ps_output terrain_grass_ps( grass_vs_output input )
{
    float3 color = input.color;
    if( input.strands.x > 0.5f )   // 葉の束(1 本でも葉の形に切り抜く。切り抜かないと三角形がそのまま見える)
    {
        const float strand = grass_strand( input.across, input.along, input.strands.x, input.strands.y );
        if( strand <= 0.0f )
        {
            discard;
        }
        color *= strand;
    }
    ne_surface s = ne_default_surface();
    s.normal = normalize( input.normal );
    s.base_color = terrain_apply_overlay( color, input.world, grass_pixel_footprint( input.world ) );
    s.ao = lerp( lerp( 0.35f, 1.0f, sqrt( input.along ) ), 1.0f, input.blend );   // 株の中の根元は暗く(遠くは地面となじませて暗くしない)
    s.roughness = input.roughness;   // 寝た葉の面がつやで光る(葉ごとに違う。どれも強いと空の灰色が乗って白っぽくくすむ)
    s.specular = 0.3f;
    s.shading_model = ne_shading_model_subsurface;   // 葉: 回り込むディフューズと薄い所の透過
    s.subsurface_color = color * 0.6f;
    s.opacity = 0.4f;
    s.flags |= ne_gbuffer_flag_static;

    grass_ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}
