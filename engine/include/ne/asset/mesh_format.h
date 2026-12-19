#pragma once

// 変換済みメッシュファイル(.nmesh)の形式。ne_cook が書き出し、エンジンが読み込む。
// ファイルの構成はチャンク(ne/asset/chunk_file.h)。
//
// 頂点データとインデックスは GPU にそのままアップロードできる並びで格納する。
// 読み込み時の変換処理は行わない。リトルエンディアン。
//
// 座標系は右手系・Y 軸が上・単位はメートル。表面は反時計回り。

#include "ne/asset/chunk_file.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

#include <string_view>

namespace ne::asset::mesh_format
{
    using chunk_file::make_fourcc;
    using file_header = chunk_file::file_header;
    using chunk_entry = chunk_file::chunk_entry;

    inline constexpr std::string_view asset_type = "mesh";   // インデックスの種類(asset_entry::type)
    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'M', 'S' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );         // INFO チャンクの id(中身は mesh_info が 1 つ)
    inline constexpr u32 chunk_positions = make_fourcc( 'V', 'P', 'O', 'S' );    // VPOS チャンクの id(中身は float3 が vertex_count 個)
    inline constexpr u32 chunk_attributes = make_fourcc( 'V', 'A', 'T', 'R' );   // VATR チャンクの id(中身は vertex_attributes が vertex_count 個)
    inline constexpr u32 chunk_indices = make_fourcc( 'I', 'N', 'D', 'X' );      // INDX チャンクの id(中身は u32 が index_count 個)
    inline constexpr u32 chunk_submeshes = make_fourcc( 'S', 'U', 'B', 'M' );    // SUBM チャンクの id(中身は submesh が submesh_count 個)
    inline constexpr u32 chunk_material_slots = make_fourcc( 'M', 'S', 'L', 'T' );   // MSLT チャンクの id(中身は material_slot が material_count 個)
    inline constexpr u32 chunk_material_names = make_fourcc( 'M', 'S', 'L', 'N' );   // MSLN チャンクの id(中身はスロットの名前をつなげた文字。UTF-8、終端なし)
    inline constexpr u32 chunk_skin_info = make_fourcc( 'S', 'K', 'N', 'I' );    // SKNI チャンクの id(中身は skin_info が 1 つ。スキンのあるメッシュだけ)
    inline constexpr u32 chunk_skin = make_fourcc( 'S', 'K', 'I', 'N' );         // SKIN チャンクの id(中身は skin_vertex が vertex_count 個。スキンのあるメッシュだけ)
    inline constexpr u32 chunk_joint_bounds = make_fourcc( 'S', 'K', 'B', 'D' ); // SKBD チャンクの id(中身は joint_bounds が skin_info::joint_count 個。スキンのあるメッシュだけ)
    inline constexpr u32 chunk_lods = make_fourcc( 'L', 'O', 'D', 'S' );         // LODS チャンクの id(中身は lod が LOD の数だけ。LOD 0 は元のメッシュ。無ければ LOD 0 だけ)
    inline constexpr u32 chunk_lod_ranges = make_fourcc( 'L', 'O', 'D', 'R' );   // LODR チャンクの id(中身は lod_range が ( LOD の数 - 1 ) × submesh_count 個。LOD 1 から、LOD ごとにサブメッシュの順)
    inline constexpr u32 chunk_morph_info = make_fourcc( 'M', 'R', 'P', 'I' );      // MRPI チャンクの id(中身は morph_info が 1 つ。ブレンドシェイプのあるメッシュだけ)
    inline constexpr u32 chunk_morph_targets = make_fourcc( 'M', 'R', 'P', 'T' );   // MRPT チャンクの id(中身は morph_target が target_count 個)
    inline constexpr u32 chunk_morph_names = make_fourcc( 'M', 'R', 'P', 'N' );     // MRPN チャンクの id(中身はターゲットの名前をつなげた文字。UTF-8、終端なし)
    inline constexpr u32 chunk_morph_ranges = make_fourcc( 'M', 'R', 'P', 'V' );    // MRPV チャンクの id(中身は u32 が ( vertex_count + 1 ) 個。頂点 v の差分は [ v, v + 1 ))
    inline constexpr u32 chunk_morph_deltas = make_fourcc( 'M', 'R', 'P', 'D' );    // MRPD チャンクの id(中身は morph_delta が delta_count 個。頂点の順)
    inline constexpr u32 chunk_lightmap_info = make_fourcc( 'L', 'M', 'A', 'P' );   // LMAP チャンクの id(中身は lightmap_info が 1 つ。2 つ目の UV のあるメッシュだけ)
    inline constexpr u32 chunk_lightmap_uvs = make_fourcc( 'L', 'M', 'U', 'V' );    // LMUV チャンクの id(中身は float2 が vertex_count 個。[0, 1]。チャートは重ならない)

    // 境界(境界球と AABB)
    struct bounds
    {
        float center[ 3 ];
        float radius;
        float aabb_min[ 3 ];
        float padding0;
        float aabb_max[ 3 ];
        float padding1;
    };
    static_assert( sizeof( bounds ) == 48 );

    struct mesh_info
    {
        u32 vertex_count;
        u32 index_count;
        u32 submesh_count;
        u32 material_count;   // マテリアルのスロットの数
        bounds mesh_bounds;
    };
    static_assert( sizeof( mesh_info ) == 64 );

    // 位置以外の頂点属性(位置は深度パスやカリングで単独で使うので別ストリームにする)
    struct vertex_attributes
    {
        float normal[ 3 ];
        float tangent[ 4 ];   // 接線(w は従法線の向き。±1)
        float uv[ 2 ];
    };
    static_assert( sizeof( vertex_attributes ) == 36 );

    struct submesh
    {
        u32 index_offset;
        u32 index_count;
        u32 material_index;
        u32 padding;
        bounds submesh_bounds;
    };
    static_assert( sizeof( submesh ) == 64 );

    // マテリアルのスロット(material_count 個。サブメッシュの material_index はこの番号)。名前は MSLN の中。
    // メッシュはマテリアルの値を持たない: 描くマテリアル(.nmat)は mesh_renderer::materials がスロットごとに指し、空のフィールドは
    // material(モデルのメタファイルの material.<名前>。無効なら既定のマテリアル)
    struct material_slot
    {
        guid material;     // 既定のマテリアル(.nmat)の GUID
        u32 name_offset;   // 名前の位置(MSLN チャンクの中のバイト位置)
        u32 name_length;
    };
    static_assert( sizeof( material_slot ) == 24 );

    // スキン: 頂点を動かすジョイント(最大 4 つ)。位置・法線・接線はバインドポーズのメッシュ空間
    // (位置 = Σ 重み × skin_palette[ ジョイント ] × 頂点。skin_palette はスケルトンの skin_joints の順)
    struct skin_info
    {
        guid skeleton;     // スケルトン(.nskel)の GUID
        u32 joint_count;   // スケルトンの skin_joint_count(ジョイントの番号はこれより小さい)
        u32 padding[ 3 ];
    };
    static_assert( sizeof( skin_info ) == 32 );

    inline constexpr u32 skin_influences = 4;

    struct skin_vertex
    {
        u16 joints[ skin_influences ];
        u16 weights[ skin_influences ];   // 重み(unorm16。合計は 65535。重みの大きい順)
    };
    static_assert( sizeof( skin_vertex ) == 16 );

    // ブレンドシェイプ: 頂点ごとに、動かすターゲットの差分だけを持つ(疎)。
    // 変形した頂点 = 頂点 + Σ ( 重み − 既定の重み ) × 差分(頂点は既定の重みを焼き込んだ形。法線と接線は足してから正規化する)。
    // LOD はどれも同じ頂点を使うので、そのまま効く
    struct morph_info
    {
        u32 target_count;
        u32 delta_count;
        u32 padding[ 2 ];
    };
    static_assert( sizeof( morph_info ) == 16 );

    struct morph_target
    {
        u32 name_offset;          // 名前の位置(MRPN チャンクの中のバイト位置)
        u32 name_length;
        float default_weight;     // glTF の既定の重み(頂点に焼き込み済み)
        float max_displacement;   // 位置の差分の長さの最大(重み 1 あたり。カリングの境界を広げる)
    };
    static_assert( sizeof( morph_target ) == 16 );

    struct morph_delta
    {
        u32 target;
        float position[ 3 ];
        float normal[ 3 ];
        float tangent[ 3 ];
    };
    static_assert( sizeof( morph_delta ) == 40 );

    // LOD の 1 つ。LOD 1 からは、同じ頂点を使う減らしたインデックス(INDX の続き)を、サブメッシュごとに lod_range で持つ
    struct lod
    {
        float error;         // 元のメッシュとの形の差(メッシュ空間の距離。LOD 0 は 0)。画面上でこれが小さければこの LOD を使える
        u32 index_count;     // この LOD のインデックスの数(サブメッシュの合計)
        u32 padding[ 2 ];
    };
    static_assert( sizeof( lod ) == 16 );

    struct lod_range
    {
        u32 index_offset;
        u32 index_count;
    };
    static_assert( sizeof( lod_range ) == 8 );

    // ライトマップの UV の情報。UV はこの解像度(1 辺のテクセル数)で、チャートの間に隙間ができるように並べてある。
    // シーンのアトラスはこれ以上の解像度で割り当てる(小さくするとチャートの色がにじむ)
    struct lightmap_info
    {
        u32 resolution;
        float surface_area;   // 表面積(メッシュ空間の m²。テクセル密度から解像度を決めるのに使う)
        u32 padding[ 2 ];
    };
    static_assert( sizeof( lightmap_info ) == 16 );

    // スキンのジョイントごとの境界球(バインドポーズのメッシュ空間)。そのジョイントの重みが最も大きい頂点を囲む。
    // 実行時はスキンの行列で動かした球を合わせて、インスタンスの境界にする(カリング用)。radius < 0 は頂点が無いジョイント
    struct joint_bounds
    {
        float center[ 3 ];
        float radius;
    };
    static_assert( sizeof( joint_bounds ) == 16 );
}
