// foliage.hlsl・foliage_cull.hlsl と ne.foliage・ne.foliage_shadows(engine/src/terrain/foliage_features.cpp)が共有する定義
#ifndef NE_INTEROP_FOLIAGE_H
#define NE_INTEROP_FOLIAGE_H

#include "ne/interop/types.h"

#include "interop/terrain.h"

#ifdef __HLSL_VERSION
#define NE_FOLIAGE_FN
#else
#define NE_FOLIAGE_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const uint foliage_max_lods = 8;
        static const uint foliage_max_views = 4;           // 1 回のカリングの視点(メインは 1、影はカスケードの数)
        static const uint foliage_group_size = 64;         // カリング: 1 スレッドが 1 本
        static const float foliage_scale_unit = 1.0f / 32.0f;   // 倍率の単位(8 ビット: 0〜7.97。0 は描かない)

        // 可視リストの 1 つ(u32): 下位 23 ビットがインスタンスの番号、23〜29 がディザで残す割合(0〜127)、
        // 30 が入ってくる LOD(立っていなければ出ていく LOD)、31 がディザで消す(立っていなければ全部描く)
        static const uint foliage_index_bits = 23;
        static const uint foliage_max_instances = 1u << 23;
        static const uint foliage_index_mask = ( 1u << 23 ) - 1u;
        static const uint foliage_fade_shift = 23;
        static const uint foliage_fade_in = 1u << 30;
        static const uint foliage_has_fade = 1u << 31;

        // 1 本(16 バイト)。packed: 下位 16 ビットが向き(y 軸の回転。2π / 65536 ずつ)、16〜23 が倍率(foliage_scale_unit ずつ)、24〜31 が種類
        struct foliage_instance
        {
            float3 position;   // 根元(ワールド)
            uint packed;
        };
        NE_SHADER_SIZE( foliage_instance, 16 );

        // 種類(メッシュ 1 つ)
        struct foliage_kind
        {
            float3 bounds_center;   // メッシュの境界球(メッシュ空間)
            float bounds_radius;
            uint lod_count;
            uint first_bucket;      // LOD l の可視リストの組は first_bucket + l
            float max_distance;     // これより遠くは描かない
            float fade_start;       // ここから max_distance までディザで薄くする
            uint shadows;           // 1 なら影を落とす
            float ground_follow;    // 地面に沿わせる高さ(メッシュ空間。0 なら沿わせない。foliage_kind::ground_follow)
            float triplanar;        // 1 / テクスチャを繰り返す大きさ(メートル)。正ならワールドの 3 方向の投影で読む(0 ならメッシュの UV)
            uint overlay;           // 1 なら地形の重ねて描くもの(グリッドと強調。foliage_frame::overlay)も描く
            float4 lod_distance[ 2 ];   // LOD l を使い始める距離(倍率 1 のとき。[0] は 0)
        };
        NE_SHADER_SIZE( foliage_kind, 80 );

        // 描くもの(種類・LOD・サブメッシュごと。1 つの ExecuteIndirect のコマンド)
        struct foliage_draw
        {
            uint positions;     // バインドレス番号: 頂点の位置
            uint attributes;    // バインドレス番号: 頂点の属性
            uint material;      // マテリアルの番号(materials の並び)
            uint bucket;        // 可視リストの組(種類と LOD)
            uint first_index;
            uint index_count;
            uint lod;
            uint flags;         // foliage_draw_masked など。foliage_draw_kind_shift から上は種類の番号
        };
        NE_SHADER_SIZE( foliage_draw, 32 );

        static const uint foliage_draw_masked = 1u << 0;   // マテリアルが透かし(アルファで抜く)か両面(葉の板)。裏も描き、葉は風で揺らす
        static const uint foliage_draw_kind_shift = 8;

        // 間接描画の引数(command_signature: b0 の 0 番目の値 + draw_indexed)
        struct foliage_arguments
        {
            uint draw_id;
            uint index_count;
            uint instance_count;
            uint first_index;
            int base_vertex;
            uint first_instance;
        };
        NE_SHADER_SIZE( foliage_arguments, 24 );

        // カリングのルート定数(b0)。組の表(u0)は視点 × 組ごとに u32 が 3 つ(数、可視リストの先頭、書く位置)
        struct foliage_cull_constants
        {
            uint instances;       // バインドレス番号: foliage_instance の並び
            uint instance_count;
            uint kinds;           // バインドレス番号: foliage_kind の並び
            uint kind_count;
            uint draws;           // バインドレス番号: foliage_draw の並び
            uint draw_count;
            uint bucket_count;    // 1 つの視点の組の数
            uint view_count;
            uint visible_stride;  // 1 つの視点の可視リストの大きさ(要素)
            uint padding0;
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( foliage_cull_constants, 48 );

        struct foliage_cull_view
        {
            float4 planes[ 6 ];     // 内側が dot( n, p ) + d >= 0(ne::math::extract_frustum)
            float max_distance;     // カメラからこれより遠くは描かない(0 なら種類の max_distance だけ)
            uint shadow;            // 1 なら影: ディザを使わず、近いほうの LOD を 1 つだけ。影を落とさない種類は描かない
            uint lod_offset;        // 選んだ LOD に足す(影は粗くてよい。lod_settings::shadow_offset)
            float padding;
        };
        NE_SHADER_SIZE( foliage_cull_view, 112 );

        // カリングの b1
        struct foliage_cull_frame
        {
            foliage_cull_view views[ foliage_max_views ];
            float3 lod_camera;      // LOD と距離を測る位置(メインのカメラ。影も同じ LOD にする)
            float lod_band;         // 次の LOD の距離の手前のこの割合の幅で、2 つの LOD をディザで混ぜる
            float far_grow;         // 遠くの木を大きくする割合(foliage_frame と同じ。境界の球も大きくする)
            float grow_start;
            float grow_end;
            float padding;
        };
        NE_SHADER_SIZE( foliage_cull_frame, 480 );

        // 描くときのルート定数(b0。draw_id は ExecuteIndirect がコマンドごとに書き換える)
        struct foliage_draw_constants
        {
            uint draw_id;
            uint instances;
            uint draws;
            uint buckets;
            uint visible;
            uint materials;       // バインドレス番号: shader::material の並び
            uint bucket_offset;   // この視点の組の先頭(視点 × 組の数)
            float color_variation;   // 1 本ごとの色のばらつき(0〜1。foliage_look::color_variation)
            float time;           // 風の時刻(秒)
            float previous_time;  // 前のフレームの時刻(モーションベクトル)
            float2 wind_direction;   // 風の向き(x, z。単位)
            float wind;           // 風の強さ(0〜1。0 なら揺らさない)
            uint kinds;           // バインドレス番号: foliage_kind の並び(木の高さ)
        };
        NE_SHADER_SIZE( foliage_draw_constants, 56 );

        // 描くときの b1。影のパスは view_projection、GBuffer のパスは地形の覆い(森の中の暗さと苔。覆いはマスの格子の 1 バイトずつ)
        struct foliage_frame
        {
            float4x4 view_projection;   // 影のパス: カスケードの ワールド → クリップ
            uint shade_cover;     // g_buffers の番号: 森の中の暗さに使う覆い(無ければ invalid_index)
            uint moss_cover;      // g_buffers の番号: 苔の覆い(無ければ invalid_index)
            uint cells_x;
            uint cells_z;
            float2 cell_origin;   // マス (0, 0) の角(ワールドの x, z)
            float cell_size;
            float shade;          // 覆いが 1 の所の根元で空の光(AO)を減らす割合(樹冠の上へ行くほど弱く)
            float3 moss_color;    // 苔の基本色(線形)
            float moss_height;    // 根元からこの高さ(メートル。倍率を掛ける)まで苔が付く
            // 地形の高さ(ground_follow の種類を地面に沿わせる。terrain_draw_constants と同じ並び)
            uint heights;         // g_buffers の番号(サンプルごとに float2 = 地面、水面。無ければ invalid_index)
            uint samples_x;
            uint samples_z;
            float spacing;        // サンプルの間隔(メートル)
            float2 height_origin; // サンプル (0, 0) のワールドの x, z
            float grow_start;     // カメラ(lod_camera)からの距離(メートル): ここから木を大きくし始め、
            float grow_end;       // ここで 1 + far_grow 倍(遠くの木の板どうしが重なり、間から地面が見えない)
            float3 lod_camera;    // 距離を測る位置(メインのカメラ。影も同じ大きさ)
            float far_grow;       // 遠くで大きくする割合(0 なら変えない)
            terrain_overlay overlay;   // 地形の重ねて描くもの(foliage_kind::overlay の種類に描く。GBuffer のパスだけ)
        };
        NE_SHADER_SIZE( foliage_frame, 160 + 256 );

        // 遠くの木を大きくする倍率(foliage.hlsl とカリングで同じ)
        NE_FOLIAGE_FN float foliage_far_scale( float reach, float far_grow, float grow_start, float grow_end )
        {
            if( far_grow <= 0.0f || grow_end <= grow_start )
            {
                return 1.0f;
            }
            const float raw = ( reach - grow_start ) / ( grow_end - grow_start );
            const float t = raw < 0.0f ? 0.0f : ( raw > 1.0f ? 1.0f : raw );
            return 1.0f + far_grow * t * t * ( 3.0f - 2.0f * t );
        }
    }
}

#endif
