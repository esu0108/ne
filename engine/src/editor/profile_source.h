#pragma once

// GPU プロファイラ(pipeline_workspace)に出すものを持つ対象(editor_document::profile() が返す。pipeline_document)。
// プロファイラは選んでいる対象のものを出し、測る・機能を選ぶの頼みを返す。対象はプロファイラを知らない。

#include "ne/app/application.h"

#include <atomic>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class profile_source
    {
    public:
        virtual const app::pipeline_report* profile_report() const noexcept = 0;   // 最後のレポート(無ければ空)
        virtual const std::vector<render::rg_pass_timing>* profile_timings() const noexcept = 0;   // 測った時間(無ければ未計測)
        // 対象を見分ける番号(作るたびに増える。消えた対象のアドレスを次の対象が使っても見分けられる)
        u64 profile_id() const noexcept { return m_profile_id; }
        // 状態か時間が変わるたびに増える番号(その対象の中で。プロファイラは番号か対象が変わったときだけ作り直す)
        virtual u64 profile_revision() const noexcept = 0;
        virtual bool profile_measuring() const noexcept = 0;
        virtual std::string_view profile_feature() const noexcept = 0;   // 選んでいる機能(空なら無し)
        virtual void request_measure() = 0;                              // 「GPU 時間の再計測」
        virtual void select_feature( std::string_view id ) = 0;          // プロファイラでパスを押した

    protected:
        profile_source() noexcept : m_profile_id( next_id() ) {}
        profile_source( const profile_source& ) = delete;
        profile_source& operator=( const profile_source& ) = delete;
        ~profile_source() = default;

    private:
        static u64 next_id() noexcept
        {
            static std::atomic<u64> next = 1;
            return next.fetch_add( 1, std::memory_order_relaxed );
        }

        u64 m_profile_id;
    };
}
