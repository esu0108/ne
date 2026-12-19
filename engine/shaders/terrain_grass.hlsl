// 地形の草(ne.terrain_grass)。カメラの周りの輪ごとに、格子の点に草の株を 1 つずつ頂点シェーダーで生やして GBuffer に描き足す。
// 頂点バッファもインスタンスのバッファも使わない(SV_InstanceID が格子の点 = 株、SV_VertexID が株の中の葉と葉の頂点)。
// - 輪: 内側ほど細かい格子(外へ 1 つ進むごとに間隔と範囲が 2 倍)。格子は間隔の倍数にそろえ、カメラが動いても草は動かない
// - 生やす所: マスの塗り(道・敷地)が無く、描く水面より高く、傾きが緩く、雪より低い所。格子の点ごとの乱数で density の割合だけ(覆いの所は茂みの模様の中だけ。茂る割合はおよそ cover_density)
// - 株: blades 枚の葉が根元から外へ広がる。背丈と色は大きな模様でムラにし、一番外の輪の終わりへ向けて低くして消す
// - 葉 1 枚: 節 terrain_grass_segments の細長い弧(根元で傾き、先へ弓なりに曲がる)。いつもの風下へ寝かせ(lodging)、
//   風下へ流れる突風の模様(gust)の所はさらに倒れる。小さな揺れも足す。ところどころ枯れ葉
// - 生やさない点は、画面の外の点にして描かない(三角形の大きさが 0)
// 高さの読み方とマスの塗りは terrain_common.hlsli

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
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

grass_vs_output grass_hidden()
{
    grass_vs_output output = (grass_vs_output)0;
    output.position = float4( 2.0f, 2.0f, 2.0f, 1.0f );   // クリップの外(描かない)
    return output;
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

grass_vs_output terrain_grass_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    // 格子の点(間隔の倍数の整数の座標。乱数の種)= 株 1 つ
    const uint2 grid_index = uint2( instance_id % g_frame.grid_count, instance_id / g_frame.grid_count );
    const float2 corner = g_frame.grid_origin + float2( grid_index ) * g_frame.spacing;
    const int2 cell = int2( floor( corner / g_frame.spacing + 0.5f ) );
    if( ground_hash( cell, 0u ) >= NE_GRASS.density )
    {
        return grass_hidden();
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
        return grass_hidden();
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
        return grass_hidden();
    }

    // 生やす所か
    const float ground = terrain_height( xz );
    const float d = 1.0f;
    const float2 slope = float2( terrain_height( xz + float2( d, 0.0f ) ), terrain_height( xz + float2( 0.0f, d ) ) ) - ground;   // 1 メートルあたり
    const float3 ground_normal = normalize( float3( -slope.x, 1.0f, -slope.y ) );
    const float rule_slope = terrain_rule_slope( xz );   // 地形の塗り分けと同じ傾き
    if( terrain_cell_value( xz ) != 0u || ground < terrain_water_level( xz ) + NE_GRASS.min_above_water ||
        rule_slope > NE_GRASS.max_slope || 1.0f - ground_normal.y > terrain_steep_end || ground > NE_GRASS.snow_height )
    {
        return grass_hidden();
    }
    // 覆い(森の地面など)の所は、茂みの模様の中だけに生やす(一様に間引くと毛が抜けたように見える)
    const float cover = terrain_cover( xz );
    if( cover > 0.0f && ground_hash( cell, 8u ) >= lerp( 1.0f, grass_patch( xz, NE_GRASS.cover_patch_size, NE_GRASS.cover_density ), cover ) )
    {
        return grass_hidden();
    }
    // 覆い 1(苔など)の所は、重みに比例して生やさない
    if( NE_GRASS.cover1_bare > 0.0f && ground_hash( cell, 9u ) < terrain_cover_of( g_draw.cover1, xz ) * NE_GRASS.cover1_bare )
    {
        return grass_hidden();
    }

    // 株: 背丈と色のムラ(大きな模様)。一番外の輪の終わりへ向けて低くして消す
    // 消し方となじませ方はカメラからの距離(3D)で決める(水平な距離だと、上から見下ろしたときに真下だけ草の濃い円が見える)
    const float distance_3d = distance( float3( xz.x, ground, xz.y ), ne_view.camera_position );
    const float fade = 1.0f - smoothstep( g_frame.fade_radius, g_frame.max_radius, distance_3d );
    const float mottle = grass_mottle( xz );   // 背丈と色のムラ(0〜1)
    // 一番内側の輪の 2 倍より遠い株は、遠いほど低く、地面の草原の色に寄せる(疎らで太い株が点々と浮かない)。
    // 描く範囲の 3/4 で寄せ終わる(草として見える距離を長く)
    const float blend_start = 2.0f * NE_GRASS.near_radius;
    const float blend = smoothstep( blend_start, lerp( blend_start, g_frame.max_radius, 0.75f ), distance_3d );
    const float clump_height = NE_GRASS.height * lerp( 0.75f, 1.2f, mottle ) * lerp( 0.8f, 1.2f, ground_hash( cell, 3u ) ) * fade * lerp( 1.0f, 0.55f, blend ) * presence;
    if( clump_height < 0.02f )
    {
        return grass_hidden();
    }
    const float gust = grass_gust( xz ) * NE_GRASS.gust;

    // 株の中の葉 1 枚(乱数の種は株と葉の番号)
    const uint blade = vertex_id / ne::shader::terrain_grass_blade_vertices;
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
    const uint k = vertex_id % ne::shader::terrain_grass_blade_vertices;
    const uint body = ( ne::shader::terrain_grass_segments - 1u ) * 6u;
    uint level, right;
    bool tip_point = false;
    if( k < body )
    {
        level = k / 6u + quad[ k % 6u ].x;
        right = quad[ k % 6u ].y;
    }
    else
    {
        level = ne::shader::terrain_grass_segments - 1u + ( k - body ) / 2u;
        right = ( k - body ) & 1u;
        tip_point = k - body == 2u;
    }
    const float t = float( level ) / float( ne::shader::terrain_grass_segments );
    const float2 arc = grass_arc( tilt, curve, t ) * length_;
    const float half_width = tip_point ? 0.0f : 0.5f * g_frame.width * presence * ( 1.0f - 0.8f * t * t );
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
    const float far_blend = lerp( 0.25f, 1.0f, smoothstep( 0.5f * NE_GRASS.near_radius, 2.5f * NE_GRASS.near_radius, distance_3d ) );
    const float settle = ( far_blend - 0.25f ) / 0.75f;   // 0 = 近く、1 = 地面になじんだ
    // 少し離れると根元の暗い色も見えなくする(暗い筋に見えない)
    float3 color = lerp( NE_GRASS.base_color, NE_GRASS.tip_color, lerp( t, 0.6f + 0.4f * t, settle ) ) * lerp( 0.82f, 1.12f, ground_hash( cell, 7u ) ) * lerp( 0.9f, 1.08f, h2 );
    color = lerp( color, NE_GRASS.patch_color * lerp( 0.7f, 1.0f, t ), NE_GRASS.patch_amount * smoothstep( 0.3f, 0.9f, mottle ) );
    if( ground_hash( seed, 15u ) < NE_GRASS.dry && blend < 0.5f )
    {
        color = NE_GRASS.dry_color * lerp( 0.75f, 1.1f, t );
    }

    if( blend > 0.0f )
    {
        const float4 meadow = terrain_meadow( float3( xz.x, ground, xz.y ), rule_slope, 1.0f - ground_normal.y );
        // 地面の色は葉の間の陰を含めた平均(0.75 倍)なので、葉はそれより明るく(葉の上の面が明るく、隙間が暗い)
        color = lerp( color, meadow.rgb * lerp( 1.1f, 1.4f, t ), blend * 0.9f * saturate( meadow.a * 4.0f ) );
    }

    grass_vs_output output;
    output.position = mul( ne_view.view_projection, float4( world, 1.0f ) );
    output.normal = normalize( lerp( face, ground_normal, far_blend ) );
    output.color = color;
    output.along = t;
    output.world = world;
    output.blend = max( blend, settle );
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

grass_ps_output terrain_grass_ps( grass_vs_output input )
{
    ne_surface s = ne_default_surface();
    s.normal = normalize( input.normal );
    s.base_color = terrain_apply_overlay( input.color, input.world, grass_pixel_footprint( input.world ) );
    s.ao = lerp( lerp( 0.35f, 1.0f, sqrt( input.along ) ), 1.0f, input.blend );   // 株の中の根元は暗く(遠くは地面となじませて暗くしない)
    s.roughness = 0.7f;    // 寝た葉の面が少しつやで光る(強すぎると空の灰色が乗って白っぽくくすむ)
    s.specular = 0.3f;
    s.shading_model = ne_shading_model_subsurface;   // 葉: 回り込むディフューズと薄い所の透過
    s.subsurface_color = input.color * 0.6f;
    s.opacity = 0.4f;
    s.flags |= ne_gbuffer_flag_static;

    grass_ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}
