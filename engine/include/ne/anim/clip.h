#pragma once

// アニメーションのクリップ(.nanim を読み込んだもの)。等間隔のフレームを持ち、sample() は前後2つのフレームを
// 線形補間(回転は nlerp)する(キーフレームを探さない。形式は asset/animation_format.h)。

#include "ne/anim/skeleton.h"
#include "ne/asset/animation_format.h"
#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::anim
{
    struct clip
    {
        guid id;
        guid skeleton_id;       // このクリップが動かすスケルトン
        float duration = 0.0f;  // クリップの長さ(秒)
        u32 frame_count = 0;    // 等間隔に置いたフレームの数(2 以上。長さ 0 のクリップも同じフレームを 2 つ置く)
        u32 frame_stride = 0;   // 1 フレームが持つ float の数(frames の中で、あるフレームから次のフレームまでの間隔)
        std::vector<asset::animation_format::track> tracks;
        std::vector<float> frames;
        std::vector<float> constants;
        u32 morph_count = 0;    // ブレンドシェイプの重みのトラックが動かすターゲットの数(指すターゲットの番号の最大 + 1。無ければ 0)

        // time(0〜duration に切り詰める)のポーズを、トラックのある成分だけ pose に書く(他はそのまま)。
        // pose はスケルトンのジョイントの数(範囲外のジョイントのトラックは無視する)。ブレンドシェイプの重みのトラックは morph_weights に書く
        // (ターゲットの番号の順。トラックのあるターゲットだけに値が入る。範囲外は無視する)
        void sample( float time, std::span<joint_transform> pose, std::span<std::optional<float>> morph_weights = {} ) const noexcept;

        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "animation";
        static constexpr std::string_view label = "アニメーション";
        static result<clip> load( std::vector<std::byte> file, const guid& asset_id );
    };

    using clip_asset = asset::asset<clip>;
    using clip_assets = asset::file_assets<clip>;
}
