#pragma once

// 変換済みのアニメーションのクリップ(.nanim)の形式。ne_cook が glTF のアニメーションから書き出し、
// エンジン(ne::anim)が読み込む。ファイルの構成はチャンク(ne/asset/chunk_file.h)。
//
// - 等間隔のサンプル: frame_count 個のフレームを 0 から duration まで等間隔に置く(最後のフレームは duration ちょうど)。
//   変換時に glTF の補間(STEP / LINEAR / CUBICSPLINE)でサンプルし直すので、再生時はキーフレームを探さずに
//   前後2つのフレームを線形補間(回転は nlerp)するだけでよい
// - フレームを順に並べる(1 フレーム = frame_stride 個の float)。同じ時刻の全トラックが並ぶので、1 回のサンプルで
//   読むのは連続した 2 フレーム分
// - 値が変わらないトラックはフレームに入れず、constants に 1 つだけ置く
// - トラックはスケルトン(skeleton)のジョイントの番号で指す(同じ glTF から変換したスケルトン)。ブレンドシェイプの重み(morph_weight)は
//   メッシュのターゲットの番号で指す(同じ glTF から変換したメッシュ)。スケルトンの無いクリップ(skeleton が無効)は重みだけを持つ

#include "ne/asset/chunk_file.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

namespace ne::asset::animation_format
{
    using chunk_file::make_fourcc;

    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'A', 'N' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );        // INFO チャンクの id(中身は clip_info が 1 つ)
    inline constexpr u32 chunk_tracks = make_fourcc( 'T', 'R', 'C', 'K' );      // TRCK チャンクの id(中身は track が track_count 個)
    inline constexpr u32 chunk_frames = make_fourcc( 'F', 'R', 'M', 'S' );      // FRMS チャンクの id(中身は float が frame_count × frame_stride 個)
    inline constexpr u32 chunk_constants = make_fourcc( 'C', 'N', 'S', 'T' );   // CNST チャンクの id(中身は float が constant_count 個)

    struct clip_info
    {
        guid skeleton;
        float duration;      // 長さ(秒)
        u32 frame_count;     // 2 以上(長さ 0 のクリップは同じフレームを 2 つ置く)
        u32 frame_stride;    // 1 フレームの float の数
        u32 track_count;
        u32 constant_count;  // 動かないトラックの値の数(float の数)
        u32 padding[ 3 ];
    };
    static_assert( sizeof( clip_info ) == 48 );

    enum class property : u8
    {
        translation = 0,   // 移動(float が 3 つ)
        rotation = 1,      // float × 4(xyzw。隣のフレームとは同じ半球。読み込み側で正規化する)
        scale = 2,         // 拡大(float が 3 つ)
        morph_weight = 3,  // float × 1(track::joint はブレンドシェイプのターゲットの番号)
    };

    inline constexpr u8 track_flag_constant = 1u << 0;   // offset は constants の中(値が変わらない)

    struct track
    {
        u16 joint;    // ジョイントの番号(morph_weight ならターゲットの番号)
        property target;
        u8 flags;
        u32 offset;   // フレームの中(か constants の中)の位置(float の数)
    };
    static_assert( sizeof( track ) == 8 );

    constexpr u32 component_count( property p ) noexcept
    {
        return p == property::rotation ? 4u : ( p == property::morph_weight ? 1u : 3u );
    }
}
