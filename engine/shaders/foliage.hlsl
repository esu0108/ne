// ne.foliage: カリングした木などを GBuffer に描き足す(不透明: foliage_vs / foliage_ps、葉の板: foliage_vs / foliage_mask_ps)。
// ne.foliage_shadows: カスケードに描く(不透明: foliage_shadow_vs、葉の板: foliage_shadow_mask_vs / foliage_shadow_mask_ps)。
// 頂点はメッシュのバッファから読む(vertex pulling)。1 本の変換は位置・y 軸の回転・一様な倍率だけ。
// 風: 木全体を高さの 2 乗でしならせ、葉の板(foliage_draw_masked)はさらに細かく震わせる。前のフレームの時刻でも同じ形を求めてモーションベクトルにする。
// 地形の覆い(b1 の foliage_frame): 森の中は根元ほど空の光(AO)を減らし、苔の覆いの所は幹・岩などの根元の上向きの面を苔の色にする。
// 色は 1 本ごとに少しばらつかせる(foliage_tint)。LOD の切り替え中と遠くで消える所は、ディザでピクセルを捨てる(フレームごとにずらすので TAA が混ぜる)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/material.hlsli"
#include "ne/texture_untile.hlsli"
#include "ne/triplanar.hlsli"
#include "ne/view.hlsli"

#include "interop/foliage.h"
#include "terrain_overlay.hlsli"

ConstantBuffer<ne::shader::foliage_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::foliage_frame> g_frame : register( b1, space0 );

struct foliage_vertex
{
    float3 world;
    float3 previous_world;   // 前のフレーム(風で動いた分)
    float3 normal;
    float4 tangent;
    float2 uv;
    float3 tint;  // 1 本ごとの色(基本色に掛ける)
    float3 root;  // 根元(ワールド)
    float height; // 根元からの高さ(メートル。風で動かす前)
    float top;    // 木の高さ(メートル。種類の境界球と倍率から)
    float scale;
    float fade;   // 0〜1 なら入ってくる LOD の割合、-2〜-1 なら出ていく LOD(-1 - 割合)、2 なら全部描く
};

// 0〜1 の擬似乱数(1 本の番号と、何番目の値か)
float foliage_hash( uint index, uint salt )
{
    uint n = index * 1597334677u ^ ( salt + 1u ) * 3812015801u;
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    return float( n & 0x7fffffffu ) / 2147483647.0f;
}

// 1 本ごとの色: 明るさ(暗め −25%〜明るめ +15%)と、黄みと青みの間の色合い。木ごとに違うと森が一様に見えない
float3 foliage_tint( uint index, float variation )
{
    const float brightness = lerp( 1.0f - 0.25f * variation, 1.0f + 0.15f * variation, foliage_hash( index, 0u ) );
    const float3 warm = float3( 1.10f, 1.03f, 0.80f );
    const float3 cool = float3( 0.90f, 1.0f, 1.08f );
    const float3 hue = lerp( warm, cool, foliage_hash( index, 1u ) );
    return brightness * lerp( float3( 1.0f, 1.0f, 1.0f ), hue, variation );
}

// 風で動かす量(ワールド)。offset は根元からの位置(回転と倍率の後)、phase は 1 本ごとのずれ
float3 foliage_wind( float3 offset, float3 base, float phase, bool leaf, float time )
{
    if( g_draw.wind <= 0.0f )
    {
        return float3( 0.0f, 0.0f, 0.0f );
    }
    const float h = max( offset.y, 0.0f );
    // しなり: 高さの 2 乗(根元は動かない)。ゆっくりの揺れと速い揺れを重ねる。風下へ少し傾けたまま揺らす
    const float sway = 0.6f + 0.4f * sin( time * 0.9f + phase ) + 0.25f * sin( time * 2.3f + phase * 1.7f );
    float3 moved = float3( g_draw.wind_direction.x, 0.0f, g_draw.wind_direction.y ) * ( g_draw.wind * h * h * 0.0018f * sway );
    if( leaf )
    {
        // 葉の震え: 場所ごとに位相をずらした速い小さな揺れ
        const float3 world = base + offset;
        const float flutter = sin( time * 5.3f + dot( world, float3( 1.7f, 1.1f, 1.3f ) ) ) * 0.5f + sin( time * 8.1f + dot( world, float3( -1.2f, 2.1f, 0.7f ) ) ) * 0.3f;
        moved += float3( 0.6f, 1.0f, 0.4f ) * ( g_draw.wind * 0.05f * flutter * saturate( h * 0.5f ) );
    }
    return moved;
}

// 地形の地面の高さ(サンプルを双線形で混ぜる。g_frame.heights が有効なときだけ呼ぶ)
float foliage_ground_sample( uint2 p )
{
    return asfloat( g_buffers[ g_frame.heights ].Load( ( p.y * g_frame.samples_x + p.x ) * 8u ) );
}

float foliage_ground( float2 xz )
{
    const float2 last = float2( g_frame.samples_x - 1u, g_frame.samples_z - 1u );
    const float2 p = clamp( ( xz - g_frame.height_origin ) / g_frame.spacing, 0.0f, last );
    const uint2 i = min( uint2( p ), uint2( last ) - 1u );
    const float2 f = p - float2( i );
    const float a = lerp( foliage_ground_sample( i ), foliage_ground_sample( i + uint2( 1u, 0u ) ), f.x );
    const float b = lerp( foliage_ground_sample( i + uint2( 0u, 1u ) ), foliage_ground_sample( i + uint2( 1u, 1u ) ), f.x );
    return lerp( a, b, f.y );
}

// 地面に沿わせる(ground_follow の種類): 頂点の真下の地面と根元の地面の高さの差だけ上下させる。根元の高さで全部、reach で 0。
// gradient は上下させる量の x・z の向きの変化(法線と接線を曲げる。沿わせる割合の変化は数えない)
struct foliage_follow
{
    float lift;
    float2 gradient;
};

foliage_follow foliage_follow_ground( float3 root, float3 offset, float reach )
{
    foliage_follow f;
    f.lift = 0.0f;
    f.gradient = float2( 0.0f, 0.0f );
    if( reach <= 0.0f || g_frame.heights == ne::shader::invalid_index || g_frame.samples_x < 2u || g_frame.samples_z < 2u )
    {
        return f;
    }
    // 高さのある範囲(本体の地形)の外の植物(遠景の層の木など)は沿わせない(端の高さを延ばした地面に沿ってしまう)
    const float2 extent = float2( g_frame.samples_x - 1u, g_frame.samples_z - 1u ) * g_frame.spacing;
    if( any( root.xz < g_frame.height_origin ) || any( root.xz > g_frame.height_origin + extent ) )
    {
        return f;
    }
    const float weight = saturate( 1.0f - max( offset.y, 0.0f ) / reach );
    if( weight <= 0.0f )
    {
        return f;
    }
    const float2 xz = root.xz + offset.xz;
    const float ground = foliage_ground( xz );
    const float e = 0.5f;   // 地面の傾きを測る幅(メートル)
    const float2 slope = float2( foliage_ground( xz + float2( e, 0.0f ) ) - foliage_ground( xz - float2( e, 0.0f ) ),
                                 foliage_ground( xz + float2( 0.0f, e ) ) - foliage_ground( xz - float2( 0.0f, e ) ) ) / ( 2.0f * e );
    f.lift = ( ground - foliage_ground( root.xz ) ) * weight;
    f.gradient = slope * weight;
    return f;
}

// 高さを y += lift( x, z ) で上下させた面の法線と接線(法線は逆転置、接線はそのまま変換する)
float3 foliage_follow_normal( float3 n, float2 gradient )
{
    return normalize( float3( n.x - gradient.x * n.y, n.y, n.z - gradient.y * n.y ) );
}

float3 foliage_follow_tangent( float3 t, float2 gradient )
{
    return normalize( float3( t.x, t.y + gradient.x * t.x + gradient.y * t.z, t.z ) );
}

foliage_vertex load_foliage_vertex( uint vertex_id, uint instance_id )
{
    const ne::shader::foliage_draw draw = g_buffers[ g_draw.draws ].Load<ne::shader::foliage_draw>( g_draw.draw_id * sizeof( ne::shader::foliage_draw ) );
    const uint base = g_buffers[ g_draw.buckets ].Load( ( ( g_draw.bucket_offset + draw.bucket ) * 3 + 1 ) * 4 );
    const uint entry = g_buffers[ g_draw.visible ].Load( ( base + instance_id ) * 4 );
    const uint index = entry & ne::shader::foliage_index_mask;
    const ne::shader::foliage_instance instance =
        g_buffers[ g_draw.instances ].Load<ne::shader::foliage_instance>( index * sizeof( ne::shader::foliage_instance ) );

    const float yaw = float( instance.packed & 0xFFFFu ) * ( 2.0f * ne_pi / 65536.0f );
    const float scale = float( ( instance.packed >> 16 ) & 0xFFu ) * ne::shader::foliage_scale_unit;
    float s;
    float c;
    sincos( yaw, s, c );
    // y 軸の回転(scene の回転と同じ向き: x → -z)
    const float3x3 rotation = float3x3( c, 0.0f, s, 0.0f, 1.0f, 0.0f, -s, 0.0f, c );

    const float3 p = g_buffers[ draw.positions ].Load<float3>( vertex_id * sizeof( float3 ) );
    const ne::shader::vertex_attributes v = g_buffers[ draw.attributes ].Load<ne::shader::vertex_attributes>( vertex_id * sizeof( ne::shader::vertex_attributes ) );

    const ne::shader::foliage_kind kind =
        g_buffers[ g_draw.kinds ].Load<ne::shader::foliage_kind>( ( draw.flags >> ne::shader::foliage_draw_kind_shift ) * sizeof( ne::shader::foliage_kind ) );
    // 遠くの木は少し大きく(板どうしが重なり、間から地面が見えない)
    const float grown = scale * ne::shader::foliage_far_scale( length( instance.position - g_frame.lod_camera ), g_frame.far_grow, g_frame.grow_start, g_frame.grow_end );
    const float3 model_offset = mul( rotation, p * grown );
    const foliage_follow follow = foliage_follow_ground( instance.position, model_offset, kind.ground_follow * scale );
    const float3 offset = model_offset + float3( 0.0f, follow.lift, 0.0f );
    const bool leaf = ( draw.flags & ne::shader::foliage_draw_masked ) != 0;
    const float phase = foliage_hash( index, 2u ) * 6.2831853f;

    foliage_vertex out_vertex;
    out_vertex.world = instance.position + offset + foliage_wind( model_offset, instance.position, phase, leaf, g_draw.time );
    out_vertex.previous_world = instance.position + offset + foliage_wind( model_offset, instance.position, phase, leaf, g_draw.previous_time );
    out_vertex.normal = foliage_follow_normal( mul( rotation, v.normal ), follow.gradient );
    out_vertex.tangent = float4( foliage_follow_tangent( mul( rotation, v.tangent.xyz ), follow.gradient ), v.tangent.w );
    out_vertex.uv = v.uv;
    out_vertex.tint = foliage_tint( index, g_draw.color_variation );
    out_vertex.root = instance.position;
    out_vertex.height = model_offset.y;   // 苔と森の中の暗さは、地面に沿わせる前の根元からの高さで決める
    out_vertex.top = max( ( kind.bounds_center.y + kind.bounds_radius * 0.7f ) * grown, 0.5f );
    out_vertex.scale = scale;
    out_vertex.fade = 2.0f;
    if( ( entry & ne::shader::foliage_has_fade ) != 0 )
    {
        const float amount = float( ( entry >> ne::shader::foliage_fade_shift ) & 0x7Fu ) / 127.0f;
        out_vertex.fade = ( entry & ne::shader::foliage_fade_in ) != 0 ? amount : -1.0f - amount;
    }
    return out_vertex;
}

// 地形の覆い(0〜1。マスの真ん中の値を双線形で混ぜる。覆いが無ければ 0)
float foliage_cover_byte( uint buffer, int2 c )
{
    if( c.x < 0 || c.y < 0 || c.x >= int( g_frame.cells_x ) || c.y >= int( g_frame.cells_z ) )
    {
        return 0.0f;
    }
    const uint pitch = ( g_frame.cells_x + 3u ) & ~3u;   // 行は 4 バイトの倍数
    const uint offset = uint( c.y ) * pitch + uint( c.x );
    const uint word = g_buffers[ buffer ].Load( offset & ~3u );
    return float( ( word >> ( ( offset & 3u ) * 8u ) ) & 0xFFu );
}

float foliage_cover( uint buffer, float2 xz )
{
    if( buffer == ne::shader::invalid_index )
    {
        return 0.0f;
    }
    const float2 p = ( xz - g_frame.cell_origin ) / g_frame.cell_size - 0.5f;
    const int2 c = int2( floor( p ) );
    const float2 f = p - float2( c );
    const float a = foliage_cover_byte( buffer, c );
    const float b = foliage_cover_byte( buffer, c + int2( 1, 0 ) );
    const float d = foliage_cover_byte( buffer, c + int2( 0, 1 ) );
    const float e = foliage_cover_byte( buffer, c + int2( 1, 1 ) );
    return lerp( lerp( a, b, f.x ), lerp( d, e, f.x ), f.y ) / 255.0f;
}

// 3 次元の値ノイズ(0〜1。苔のまだら)
float foliage_corner( int3 c )
{
    const uint3 u = uint3( c );
    return foliage_hash( u.x * 73856093u ^ u.y * 19349663u ^ u.z * 83492791u, 7u );
}

float foliage_noise( float3 p )
{
    const float3 i = floor( p );
    const float3 f = p - i;
    const float3 u = f * f * ( 3.0f - 2.0f * f );
    const int3 c = int3( i );
    const float x00 = lerp( foliage_corner( c ), foliage_corner( c + int3( 1, 0, 0 ) ), u.x );
    const float x10 = lerp( foliage_corner( c + int3( 0, 1, 0 ) ), foliage_corner( c + int3( 1, 1, 0 ) ), u.x );
    const float x01 = lerp( foliage_corner( c + int3( 0, 0, 1 ) ), foliage_corner( c + int3( 1, 0, 1 ) ), u.x );
    const float x11 = lerp( foliage_corner( c + int3( 0, 1, 1 ) ), foliage_corner( c + int3( 1, 1, 1 ) ), u.x );
    return lerp( lerp( x00, x10, u.y ), lerp( x01, x11, u.y ), u.z );
}

ne::shader::foliage_draw foliage_draw_of()
{
    return g_buffers[ g_draw.draws ].Load<ne::shader::foliage_draw>( g_draw.draw_id * sizeof( ne::shader::foliage_draw ) );
}

ne::shader::material foliage_material()
{
    return ne_load_material( g_buffers[ g_draw.materials ], foliage_draw_of().material );
}

// 描くものの種類
ne::shader::foliage_kind foliage_kind_of()
{
    const uint kind = foliage_draw_of().flags >> ne::shader::foliage_draw_kind_shift;
    return g_buffers[ g_draw.kinds ].Load<ne::shader::foliage_kind>( kind * sizeof( ne::shader::foliage_kind ) );
}

// 1 つの軸の uv で読む。t・v は uv の u・v が増えるワールドの向き。地形のレイヤーと同じく、大きな模様を混ぜる(ne/triplanar.hlsli)
ne_surface foliage_project_at( ne::shader::material m, float3 normal, float2 uv, float2 uv_dx, float2 uv_dy, float3 t, float3 v )
{
    const float w = dot( cross( normal, t ), v ) < 0.0f ? -1.0f : 1.0f;   // 従接線(法線 × 接線 × w)が v の向き
    ne_surface s = ne_material_surface_of( m, normal, float4( t, w ), uv, uv_dx, uv_dy );
    if( m.base_color_texture != ne::shader::invalid_index )
    {
        const float3 far = g_textures[ m.base_color_texture ]
                               .SampleGrad( g_anisotropic_wrap, ne_triplanar_far_uv( uv ), uv_dx * ne_triplanar_far_scale, uv_dy * ne_triplanar_far_scale )
                               .rgb;
        s.base_color = lerp( s.base_color, m.base_color.rgb * far, ne_triplanar_far_amount );
    }
    return s;
}

// foliage_project_at を、六角形ごとに uv をずらした読み方(ne/texture_untile.hlsli。地形と同じ)で混ぜる(繰り返しを崩す)
ne_surface foliage_project( ne::shader::material m, float3 normal, float2 uv, float2 uv_dx, float2 uv_dy, float3 t, float3 v )
{
    const ne_untile_taps taps = ne_untile( uv );
    const float sum = ne_untile_used_sum( taps );
    ne_surface s = foliage_project_at( m, normal, uv + taps.offset[ 0 ], uv_dx, uv_dy, t, v );   // シェーディングモデルなどの値
    float3 base_color = float3( 0.0f, 0.0f, 0.0f );
    float3 n = float3( 0.0f, 0.0f, 0.0f );
    float roughness = 0.0f;
    float ao = 0.0f;
    for( uint i = 0u; i < 3u; ++i )
    {
        if( ne_untile_tap_used( taps, i ) )
        {
            ne_surface r = s;   // 構造体は ? : で選べない
            if( i > 0u )
            {
                r = foliage_project_at( m, normal, uv + taps.offset[ i ], uv_dx, uv_dy, t, v );
            }
            const float w = taps.weight[ i ] / sum;
            base_color += r.base_color * w;
            n += r.normal * w;
            roughness += r.roughness * w;
            ao += r.ao * w;
        }
    }
    s.base_color = base_color;
    s.normal = normalize( n );
    s.roughness = roughness;
    s.ao = ao;
    return s;
}

// ワールドの 3 方向(x・y・z の軸)の投影で読み、法線の向きで混ぜる(ne/triplanar.hlsli。地形の triplanar のレイヤーと同じ)。
// world_dx・world_dy はワールドの位置の画面の x・y の向きの変化
ne_surface foliage_triplanar_surface( ne::shader::material m, float3 normal, float3 world, float3 world_dx, float3 world_dy, float k )
{
    const float3 n = normalize( normal );
    const float3 blend = ne_triplanar_weights( n );
    ne_surface s = ne_default_surface();
    float3 base_color = float3( 0.0f, 0.0f, 0.0f );
    float3 sum_normal = float3( 0.0f, 0.0f, 0.0f );
    float roughness = 0.0f;
    float ao = 0.0f;
    bool first = true;
    for( uint i = 0u; i < 3u; ++i )
    {
        if( blend[ i ] <= 0.0f )
        {
            continue;
        }
        const ne_triplanar_axis axis = ne_triplanar_project( i, world * k, world_dx * k, world_dy * k );
        const ne_surface r = foliage_project( m, n, axis.uv, axis.uv_dx, axis.uv_dy, axis.tangent, axis.bitangent );
        if( first )
        {
            s = r;   // シェーディングモデルなどの値は最初に読んだ投影のもの
            first = false;
        }
        base_color += r.base_color * blend[ i ];
        sum_normal += r.normal * blend[ i ];
        roughness += r.roughness * blend[ i ];
        ao += r.ao * blend[ i ];
    }
    s.base_color = base_color;
    s.normal = normalize( sum_normal );
    s.roughness = roughness;
    s.ao = ao;
    return s;
}

void dither( float4 position, float fade )
{
    if( fade > 1.5f )
    {
        return;
    }
    const float noise = ne_interleaved_gradient_noise( floor( position.xy ), ne_view.frame_index );
    const bool keep = fade >= 0.0f ? noise < fade : noise >= -1.0f - fade;
    if( !keep )
    {
        discard;
    }
}

struct vs_output
{
    float4 position : SV_Position;
    float3 normal   : NORMAL0;
    float4 tangent  : TANGENT0;
    float2 uv       : TEXCOORD0;
    float4 current_clip  : MOTION0;
    float4 previous_clip : MOTION1;
    nointerpolation float3 tint : TINT0;
    nointerpolation float fade : FADE0;
    float3 world : WORLD0;
    float height : HEIGHT0;                    // 根元からの高さ(メートル)
    nointerpolation float4 root : ROOT0;       // 根元(xyz)と倍率(w)
    nointerpolation float top : TOP0;          // 木の高さ(メートル)
};

vs_output foliage_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const foliage_vertex v = load_foliage_vertex( vertex_id, instance_id );
    vs_output output;
    output.position = mul( ne_view.view_projection, float4( v.world, 1.0f ) );
    output.current_clip = mul( ne_view.unjittered_view_projection, float4( v.world, 1.0f ) );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( v.previous_world, 1.0f ) );
    output.normal = v.normal;
    output.tangent = v.tangent;
    output.uv = v.uv;
    output.tint = v.tint;
    output.fade = v.fade;
    output.world = v.world;
    output.height = v.height;
    output.root = float4( v.root, v.scale );
    output.top = v.top;
    return output;
}

struct ps_output
{
    ne_gbuffer_output gbuffer;   // SV_Target0〜4
    float2 motion : SV_Target5;
};

// 地形の覆い: 森の中の暗さ(根元ほど空の光を減らす)と、幹・岩などの苔(根元から moss_height まで、上向きの面ほど。まだらにする)
void apply_ground( inout ne_surface s, vs_output input, bool leaf )
{
    const float shade = foliage_cover( g_frame.shade_cover, input.root.xz );
    if( shade > 0.0f )
    {
        s.ao *= 1.0f - g_frame.shade * shade * ( 1.0f - smoothstep( 0.3f, 1.0f, input.height / input.top ) );
    }
    if( leaf )
    {
        return;
    }
    const float cover = foliage_cover( g_frame.moss_cover, input.root.xz );
    if( cover <= 0.0f )
    {
        return;
    }
    const float reach = max( g_frame.moss_height * input.root.w, 0.01f );
    const float up = saturate( s.normal.y * 0.9f + 0.45f );   // 上向きの面は一面に、横向きの面はまだらに、下向きの面には付かない
    const float patches = foliage_noise( input.world * 1.3f ) * 0.65f + foliage_noise( input.world * 4.1f ) * 0.35f;
    float moss = cover * up * ( 1.0f - smoothstep( 0.3f * reach, reach, input.height ) );
    moss = smoothstep( 0.25f, 0.6f, moss * ( 0.3f + 1.2f * patches ) );
    // 苔の色: 暗い所と、少し黄みのある所のまだら
    const float3 tone = g_frame.moss_color * ( 0.7f + 0.6f * patches ) * float3( 0.9f + 0.2f * patches, 1.0f, 1.0f - 0.15f * patches );
    s.base_color = lerp( s.base_color, tone, moss );
    s.roughness = lerp( s.roughness, 0.95f, moss );
    s.specular = lerp( s.specular, 0.2f, moss );   // 苔はほとんど光らない(斜めの照り返しも弱まる。ne_surface_f90)
}

ps_output shade( vs_output input, bool front_face, ne::shader::material m, bool leaf )
{
    const float side = front_face ? 1.0f : -1.0f;
    const ne::shader::foliage_kind kind = foliage_kind_of();
    const float triplanar = leaf ? 0.0f : kind.triplanar;
    // 画面の向きの変化は分岐の外で求める(分岐の中の ddx は使わない)
    const float3 world_dx = ddx( input.world );
    const float3 world_dy = ddy( input.world );
    const float2 uv_dx = ddx( input.uv );
    const float2 uv_dy = ddy( input.uv );
    ne_surface s;   // 構造体は ? : で選べない(HLSL)
    if( triplanar > 0.0f )
    {
        s = foliage_triplanar_surface( m, input.normal * side, input.world, world_dx, world_dy, triplanar );
    }
    else
    {
        s = ne_material_surface_of( m, input.normal * side, float4( input.tangent.xyz * side, input.tangent.w ), input.uv, uv_dx, uv_dy );
    }
    s.base_color *= input.tint;
    s.subsurface_color *= input.tint;
    apply_ground( s, input, leaf );
    if( kind.overlay != 0u )
    {
        s.base_color = terrain_overlay_color( g_frame.overlay, s.base_color, input.world, terrain_pixel_footprint( world_dx, world_dy ), 1.0f );   // グリッドと強調
    }
    s.flags |= ne_gbuffer_flag_static;
    ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}

ps_output foliage_ps( vs_output input, bool front_face : SV_IsFrontFace )
{
    dither( input.position, input.fade );
    return shade( input, front_face, foliage_material(), false );
}

// 葉の板: ベースカラーのアルファで抜く(裏も描く。法線は板の向きでなく、モデルが樹冠の外向きに寄せたもの)
ps_output foliage_mask_ps( vs_output input, bool front_face : SV_IsFrontFace )
{
    dither( input.position, input.fade );
    const ne::shader::material m = foliage_material();
    ne_material_alpha_test_of( m, input.uv );
    return shade( input, true, m, true );   // 葉は裏から見ても表の法線(樹冠の外向き)で光らせる
}

// 影(深度だけ。ピクセルシェーダー無し)
float4 foliage_shadow_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID ) : SV_Position
{
    const foliage_vertex v = load_foliage_vertex( vertex_id, instance_id );
    return mul( g_frame.view_projection, float4( v.world, 1.0f ) );
}

struct shadow_mask_output
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

shadow_mask_output foliage_shadow_mask_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const foliage_vertex v = load_foliage_vertex( vertex_id, instance_id );
    shadow_mask_output output;
    output.position = mul( g_frame.view_projection, float4( v.world, 1.0f ) );
    output.uv = v.uv;
    return output;
}

void foliage_shadow_mask_ps( shadow_mask_output input )
{
    ne_material_alpha_test_of( foliage_material(), input.uv );
}
