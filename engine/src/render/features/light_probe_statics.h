#pragma once

// ne.light_probes が gpu_scene から静的な物の変化を読む(ne/render/light_probes.h の light_probe_planner::scene_state の statics_*)。
// マーカー(境界球と中身のハッシュ)をエンティティごとに覚え、gpu_scene::changes() のエンティティだけを調べて差分にする。
// 初めと、変化を読めなかった(描かなかった)フレームの後はすべてを読み直す(reset)

#include "ne/asset/light_probe_format.h"
#include "ne/core/types.h"

#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ne::render
{
    class gpu_scene;
}

namespace ne::render::features
{
    class light_probe_static_tracker
    {
    public:
        using signature = asset::light_probe_format::static_signature;

        struct changes
        {
            bool reset = false;                 // added がすべて(前の一覧は捨てる)
            std::span<const signature> removed;   // 消えた・変わる前のもの
            std::span<const signature> added;     // 足された・変わった後のもの
            bool settled = false;               // 読み込み中の静的な物が無く、settle_frames の間変わっていない

            bool any() const noexcept { return reset || !removed.empty() || !added.empty(); }
        };

        // このフレームの変化(同じ revision をもう読んでいれば、変化なし)。返す span は次の update() まで使える
        changes update( const gpu_scene& gpu, u32 settle_frames );

    private:
        void read_all( const gpu_scene& gpu );
        void read_changes( const gpu_scene& gpu );
        // インスタンス slot の静的な物のマーカー(静的でない・メッシュの読み込み中・変形する物は無し)。loading: メッシュを読み込み中の静的な物
        static std::optional<signature> signature_of( const gpu_scene& gpu, u32 slot, bool& loading );

        std::optional<u64> m_revision;                      // 最後に読んだ gpu_scene::revision()
        std::unordered_map<u32, signature> m_signatures;    // エンティティ → マーカー
        std::unordered_set<u32> m_loading;                  // メッシュを読み込み中の静的な物(エンティティ)
        std::vector<signature> m_removed;
        std::vector<signature> m_added;
        bool m_reset = false;
        u32 m_quiet_frames = 0;                             // 変わらなかったフレームの数
        bool m_settled = false;
    };
}
