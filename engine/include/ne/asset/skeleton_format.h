#pragma once

// 変換済みのスケルトンファイル(.nskel)の形式。ne_cook が glTF のスキンから書き出し、エンジン(ne::anim)が読み込む。
// ファイルの構成はチャンク(ne/asset/chunk_file.h)。
//
// - ジョイントは glTF のノードのうち、スキンのジョイントとその先祖(シーンのルートまで)。親は必ず子より前に並ぶ
//   (先頭から順に、親の行列 × 自分の行列 を求めればモデル空間になる)
// - スキンのジョイント(skin_joints)はメッシュの頂点が指す番号の並び。バインドポーズの逆行列もこの並び
// - 変換時の拡大(メタファイルの scale)は、移動の成分(初期のポーズ、アニメーション、バインドポーズの逆行列)と
//   メッシュの頂点に焼き込んである(一様な拡大は親子の行列の外へ出せるので、ルートに行列を掛けなくてよい)

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::asset::skeleton_format
{
    using chunk_file::make_fourcc;

    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'S', 'K' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );            // INFO チャンクの id(中身は skeleton_info が 1 つ)
    inline constexpr u32 chunk_joints = make_fourcc( 'J', 'O', 'I', 'N' );          // JOIN チャンクの id(中身は joint が joint_count 個)
    inline constexpr u32 chunk_names = make_fourcc( 'N', 'A', 'M', 'E' );           // NAME チャンクの id(中身は joint_name が joint_count 個)
    inline constexpr u32 chunk_skin_joints = make_fourcc( 'S', 'K', 'J', 'T' );     // SKJT チャンクの id(中身はスキンのジョイントの番号。u32 が skin_joint_count 個)
    inline constexpr u32 chunk_inverse_bind = make_fourcc( 'I', 'B', 'N', 'D' );    // IBND チャンクの id(中身は matrix が skin_joint_count 個)

    inline constexpr i32 no_parent = -1;

    struct matrix
    {
        float m[ 16 ];   // 要素(列優先。GLM と同じ)
    };
    static_assert( sizeof( matrix ) == 64 );

    struct skeleton_info
    {
        u32 joint_count;
        u32 skin_joint_count;
        u32 padding[ 2 ];
    };
    static_assert( sizeof( skeleton_info ) == 16 );

    // ジョイントと初期のポーズ(アニメーションが動かさないジョイントはこのポーズのまま)
    struct joint
    {
        i32 parent;            // 親のジョイントの番号(no_parent か、自分より前の番号)
        u32 padding0[ 3 ];
        float translation[ 3 ];
        float padding1;
        float rotation[ 4 ];   // 回転(クォータニオン。xyzw)
        float scale[ 3 ];
        float padding2;
    };
    static_assert( sizeof( joint ) == 64 );

    struct joint_name
    {
        char text[ 64 ];   // 名前(UTF-8、NUL 終端)
    };
    static_assert( sizeof( joint_name ) == 64 );
}
