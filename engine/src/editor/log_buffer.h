#pragma once

// エディタが集めるログ(コンソールのパネルとステータスバーが読む。editor_app.cpp が作り、ランタイムより先に作って最後に壊す)。
//
// - push() はどのスレッドからでも(log_subscription が呼ぶ)。届いたものは update() でメインスレッドの並びに移す
// - 同じ種類・同じ本文が続いたら 1 つにまとめ、count を増やす(時刻は最後のもの)
// - 上限を超えたら古いものから捨てる。項目は通し番号(serial)で指す(捨てても番号は変わらない)

#include "ne/core/log.h"
#include "ne/core/types.h"

#include <array>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct log_entry
    {
        log_level level = log_level::info;
        std::string text;
        std::string time;   // 「12:34:56」(ローカルの時刻)
        u32 count = 1;      // 続けて同じものが来た回数
    };

    // update() で変わったこと
    struct log_changes
    {
        bool cleared = false;   // clear() した(並びを作り直す)
        u64 removed = 0;        // 前から捨てた数
        u64 added = 0;          // 後ろに足した数
        bool merged = false;    // 前からあった最後の項目に、同じものをまとめた(count と時刻が変わった)
        bool any() const noexcept { return cleared || removed > 0 || added > 0 || merged; }
    };

    class log_buffer final : non_copyable
    {
    public:
        static constexpr std::size_t default_limit = 5000;

        // subscribe なら、生きている間 write_log() を受け取る(テストは false にして push() で足す)
        explicit log_buffer( std::size_t limit = default_limit, bool subscribe = true );
        ~log_buffer();
        log_buffer( log_buffer&& ) = delete;
        log_buffer& operator=( log_buffer&& ) = delete;

        void push( log_level level, std::string_view text );   // どのスレッドからでも
        log_changes update();                                     // メインスレッド: 届いたものを並びに移す
        void clear();                                             // メインスレッド: 並びを空にする(次の update() で cleared)

        const std::deque<log_entry>& entries() const noexcept { return m_entries; }
        u64 first_serial() const noexcept { return m_first; }    // entries()[ 0 ] の通し番号
        u64 end_serial() const noexcept { return m_first + m_entries.size(); }
        const log_entry* find( u64 serial ) const noexcept;
        // 並びにある分の数(まとめたものは count で数える。trace は info に入れる)
        u64 total( log_level level ) const noexcept;

        static std::string current_time();   // 「12:34:56」

    private:
        struct pending
        {
            log_level level;
            std::string text;
            std::string time;
        };
        static std::size_t slot( log_level level ) noexcept;

        std::size_t m_limit;
        std::mutex m_mutex;
        std::vector<pending> m_pending;   // m_mutex で守る
        std::deque<log_entry> m_entries;
        u64 m_first = 0;
        bool m_cleared = false;
        std::array<u64, 3> m_totals{};   // info(trace を含む)・warning・error
        std::optional<log_subscription> m_subscription;   // 最後に作り、最初に壊す
    };
}
