// スロット local_shadows のバッファ(点光源・スポットライトの影の、アトラスの中の場所と行列)。
// C++ は ne.local_shadows(features/local_shadows.cpp)が作り、シェーダーは ne/local_shadows.hlsli で読む。
// アトラスはスロット local_shadow_atlas(D32F の 2D テクスチャ。reversed-Z で光に近いほど 1)。
//
// バッファの並び(バイト):
//   [ 0, 16 )                               local_shadow_header
//   [ local_shadow_lights_offset, … )       uint × max_local_lights(光の番号 = light_clusters の光の番号ごと)。
//                                           invalid_index なら影なし。それ以外は最初の面の番号で、local_shadow_cube が立っていれば
//                                           6 面(+X, −X, +Y, −Y, +Z, −Z の順)
//   [ local_shadow_faces_offset, … )        local_shadow_face × max_local_shadow_faces
#ifndef NE_INTEROP_LOCAL_SHADOWS_H
#define NE_INTEROP_LOCAL_SHADOWS_H

#include "ne/interop/light_clusters.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint max_local_shadow_faces = 192;     // 1 フレームに使う面(点光源 1 つで 6 面)
        static const uint local_shadow_cube = 1u << 31;     // 光の項目: 6 面のキューブ

        struct local_shadow_header
        {
            uint  face_count;
            float normal_offset;   // 法線方向にずらす量(テクセル単位)
            float atlas_texel;     // アトラスの 1 テクセル(UV)
            uint  padding;
        };
        NE_SHADER_SIZE( local_shadow_header, 16 );

        struct local_shadow_face
        {
            float4x4 view_projection;   // ワールド → 面のクリップ空間(reversed-Z、遠い面は光の range)
            float4   rect;              // アトラスの中の場所(UV): xy が左上、zw が大きさ
            float    texel_size;        // 光から距離 1 の所での 1 テクセルの大きさ(メートル)
            uint     ready;             // 0 ならまだ描いていない(影なしとして扱う)
            float    padding0;
            float    padding1;
        };
        NE_SHADER_SIZE( local_shadow_face, 96 );

        static const uint local_shadow_lights_offset = 16;
        static const uint local_shadow_faces_offset = local_shadow_lights_offset + max_local_lights * 4;
        static const uint local_shadows_size = local_shadow_faces_offset + max_local_shadow_faces * 96;
    }
}

#endif
