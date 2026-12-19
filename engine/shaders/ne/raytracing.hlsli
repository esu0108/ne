// レイトレーシング(DXR 1.1 のインライン)。RayQuery を使うので、シェーダーモデル 6.5 以上(cs_6_5 / ps_6_5 など)で
// コンパイルするシェーダーだけが読む。TLAS は device::bindless_index() の番号で引く(ne::rhi のルートシグネチャの t0 space5)。
//
// シーン(スロット scene_tlas と常駐描画シーン。ne::shader::raytracing_scene)にレイを飛ばし、当たった面を読む:
//   ne_trace_closest() → ne_ray_hit(インスタンス・サブメッシュ・三角形・重心座標・距離・表か)
//   ne_hit_surface()   → 当たった所の位置と、GBuffer と同じ表面の値(ne_material_surface_grad())
//   ne_trace_any()     → 何かに当たるか(影のレイ。始点は ne_offset_ray() でずらす)
// アルファで抜くマテリアルのサブメッシュだけ不透明でないジオメトリ(render::scene_raytracing)。その三角形が候補に来たら、
// ベースカラーのアルファ(mip 0)が alpha_cutoff 以上のときだけ当たりにする(ラスタの ne_material_alpha_test() と同じ値)。
// InstanceID() は常駐描画シーンのインスタンスの番号、GeometryIndex() は LOD 0 のサブメッシュの番号
#ifndef NE_RAYTRACING_HLSLI
#define NE_RAYTRACING_HLSLI

#include "ne/interop/raytracing.h"
#include "ne/material.hlsli"

RaytracingAccelerationStructure g_acceleration_structures[] : register( t0, space5 );

#define NE_ACCELERATION_STRUCTURE( index ) g_acceleration_structures[ NonUniformResourceIndex( index ) ]

static const uint ne_ray_flags = RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES;

struct ne_ray_hit
{
    bool   hit;
    float  distance;       // レイの向きの長さを 1 とした距離(RayT)
    uint   instance;       // 常駐描画シーンのインスタンスの番号
    uint   submesh;        // LOD 0 のサブメッシュの番号
    uint   primitive;      // サブメッシュの中の三角形の番号
    float2 barycentrics;   // 頂点 1 と 2 の重み(頂点 0 は 1 − x − y)
    bool   front_face;     // 表から当たった
};

// 当たった三角形の頂点の読み方(インスタンス・サブメッシュ・三角形の番号から)
struct ne_hit_triangle
{
    ne::shader::draw_group group;
    uint3 index;        // 頂点の番号(変形するなら変形済みの頂点の領域の番号)
    uint  positions;    // 頂点の位置のバッファ
    uint  attributes;   // 頂点の属性のバッファ
};

ne_hit_triangle ne_load_hit_triangle( ne::shader::raytracing_scene scene, uint instance, uint submesh, uint primitive )
{
    const uint mesh = ne_instance_mesh( g_buffers[ scene.instance_meshes ].Load( instance * 4 ) );
    const ne::shader::mesh_draws draws = ne_load_mesh_draws( g_buffers[ scene.mesh_draws ], mesh );
    const ne::shader::instance_deform deform =
        g_buffers[ scene.instance_deforms ].Load<ne::shader::instance_deform>( instance * sizeof( ne::shader::instance_deform ) );
    // 変形するインスタンス(スキン・ブレンドシェイプ)は、変形の compute shader が書いた頂点(BLAS もそれから作る)
    const bool deformed = deform.base != ne::shader::invalid_index;
    ne_hit_triangle t;
    t.group = ne_load_draw_group( g_buffers[ scene.groups ], draws.first_group + submesh );
    t.index = g_buffers[ t.group.index_data ].Load3( ( t.group.first_index + primitive * 3 ) * 4 ) + ( deformed ? deform.base : 0u );
    t.positions = deformed ? deform.positions : t.group.positions;
    t.attributes = deformed ? deform.attributes : t.group.attributes;
    return t;
}

// 不透明でない三角形の候補(アルファで抜くサブメッシュ)を当たりにするか: 重心座標の UV でアルファを読み、alpha_cutoff 以上なら当たり
bool ne_candidate_hits( ne::shader::raytracing_scene scene, uint instance, uint submesh, uint primitive, float2 barycentrics )
{
    const ne_hit_triangle t = ne_load_hit_triangle( scene, instance, submesh, primitive );
    const float2 uv0 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.x ).uv;
    const float2 uv1 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.y ).uv;
    const float2 uv2 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.z ).uv;
    const float2 uv = uv0 * ( 1.0f - barycentrics.x - barycentrics.y ) + uv1 * barycentrics.x + uv2 * barycentrics.y;
    return ne_material_alpha_passes( ne_load_material( g_buffers[ t.group.materials ], t.group.material_index ), uv, 0.0f );
}

// 候補を調べながら進める(アルファで抜く三角形は、アルファが足りるときだけ当たりにする)
template <uint Flags>
void ne_proceed_with_alpha( inout RayQuery<Flags> query, ne::shader::raytracing_scene scene )
{
    while( query.Proceed() )
    {
        if( query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
            ne_candidate_hits( scene, query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(),
                                 query.CandidateTriangleBarycentrics() ) )
        {
            query.CommitNonOpaqueTriangleHit();
        }
    }
}

// 一番近い当たり。mask は当てるインスタンス(ne::shader::raytracing_mask_*)
ne_ray_hit ne_trace_closest( ne::shader::raytracing_scene scene, RayDesc ray, uint mask )
{
    RayQuery<ne_ray_flags> query;
    query.TraceRayInline( NE_ACCELERATION_STRUCTURE( scene.tlas ), RAY_FLAG_NONE, mask, ray );
    ne_proceed_with_alpha( query, scene );
    ne_ray_hit hit = ( ne_ray_hit )0;
    hit.hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if( hit.hit )
    {
        hit.distance = query.CommittedRayT();
        hit.instance = query.CommittedInstanceID();
        hit.submesh = query.CommittedGeometryIndex();
        hit.primitive = query.CommittedPrimitiveIndex();
        hit.barycentrics = query.CommittedTriangleBarycentrics();
        hit.front_face = query.CommittedTriangleFrontFace();
    }
    return hit;
}

// 何かに当たるか(最初の当たりで止める)。mask は ne_trace_closest() と同じ
bool ne_trace_any( ne::shader::raytracing_scene scene, RayDesc ray, uint mask )
{
    RayQuery<ne_ray_flags | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
    query.TraceRayInline( NE_ACCELERATION_STRUCTURE( scene.tlas ), RAY_FLAG_NONE, mask, ray );
    ne_proceed_with_alpha( query, scene );
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// 当たった所から次のレイを飛ばす始点(面の法線 n の側へ、浮動小数の精度に合わせてずらす。
// Wächter & Binder, "A Fast and Robust Method for Avoiding Self-Intersection", Ray Tracing Gems 2019)
float3 ne_offset_ray( float3 p, float3 n )
{
    const float origin = 1.0f / 32.0f;
    const float float_scale = 1.0f / 65536.0f;
    const float int_scale = 256.0f;
    const int3 offset = int3( int_scale * n );
    const float3 moved = asfloat( asint( p ) + select( p < 0.0f, -offset, offset ) );
    return select( abs( p ) < origin, p + float_scale * n, moved );
}

struct ne_hit_point
{
    float3     position;           // ワールド
    float3     geometric_normal;   // 三角形の面の法線(ワールド、正規化。レイの来た側に向ける)
    ne_surface surface;            // 法線はシェーディングの法線(法線マップ込み。裏から当たったら裏返す)
};

// 当たった三角形の頂点を補間して、表面の値を読む。ray cone(始点での幅 cone_width と、距離 1 あたりに広がる幅 cone_spread)で
// テクスチャの mip を決める(どちらも 0 なら mip 0。カメラや点から飛ばすレイは cone_width = 0)
ne_hit_point ne_hit_surface( ne::shader::raytracing_scene scene, ne_ray_hit hit, RayDesc ray, float cone_width, float cone_spread )
{
    const ne_hit_triangle t = ne_load_hit_triangle( scene, hit.instance, hit.submesh, hit.primitive );
    const ne::shader::draw_group group = t.group;
    const ne::shader::instance instance = ne_load_instance( g_buffers[ scene.instances ], hit.instance );
    const float3 p0 = ne_load_position( g_buffers[ t.positions ], t.index.x );
    const float3 p1 = ne_load_position( g_buffers[ t.positions ], t.index.y );
    const float3 p2 = ne_load_position( g_buffers[ t.positions ], t.index.z );
    const ne::shader::vertex_attributes a0 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.x );
    const ne::shader::vertex_attributes a1 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.y );
    const ne::shader::vertex_attributes a2 = ne_load_vertex_attributes( g_buffers[ t.attributes ], t.index.z );
    const float3 w = float3( 1.0f - hit.barycentrics.x - hit.barycentrics.y, hit.barycentrics.x, hit.barycentrics.y );

    const float2 uv = a0.uv * w.x + a1.uv * w.y + a2.uv * w.z;
    const float4 tangent_local = a0.tangent * w.x + a1.tangent * w.y + a2.tangent * w.z;
    const float4 tangent = float4( ne_transform_direction( instance, tangent_local.xyz ), tangent_local.w );

    // 面の法線。裏から当たったら、面とシェーディングの法線をレイの来た側に向ける(両面の物)
    const float3 face = cross( ne_transform_direction( instance, p1 - p0 ), ne_transform_direction( instance, p2 - p0 ) );
    const float world_area = max( length( face ), 1e-12f );
    const float3 direction = normalize( ray.Direction );
    const float3 geometric = face / world_area;
    const float facing = dot( geometric, direction );
    const float side = facing > 0.0f ? -1.0f : 1.0f;
    const float3 normal = ne_transform_direction( instance, a0.normal * w.x + a1.normal * w.y + a2.normal * w.z ) * side;

    // ray cone: 当たった所のレイの幅(斜めに当たるほど広い)を、三角形の UV とワールドの面積の比で UV の幅にする(等方の勾配)
    const float2 t1 = a1.uv - a0.uv;
    const float2 t2 = a2.uv - a0.uv;
    const float uv_area = abs( t1.x * t2.y - t1.y * t2.x );
    const float travelled = hit.distance * length( ray.Direction );
    const float width = ( cone_width + cone_spread * travelled ) / max( abs( facing ), 0.05f );
    const float gradient = width * sqrt( uv_area / world_area );

    ne_hit_point result;
    result.position = ray.Origin + ray.Direction * hit.distance;
    result.geometric_normal = geometric * side;
    result.surface = ne_material_surface_grad( group, normal, tangent, uv, float2( gradient, 0.0f ), float2( 0.0f, gradient ) );
    return result;
}

#endif
