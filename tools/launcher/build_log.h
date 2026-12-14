#pragma once

// ランチャーの出力の行(UI を使わないレイヤー)。行と色の種類、上限(古い行から捨てる)、絞り込み(全部・警告だけ・エラーだけ)、
// クリップボードに入れる文字列。
//
// - 絞り込みは、今のビルド(begin_build() から後。消した後は全部)の行だけに掛ける。件数(下の帯の「警告 3」)と同じ行が出る
// - 画面の一覧(ui::virtual_list)は見えている行を並べる。行を変えた関数は、一覧に伝える変化(list_change)を返す

#include "ne/core/types.h"

#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace launcher
{
    // 行の色(project::line_kind に、ランチャーが結果の行に付ける「成功」を足したもの)
    enum class log_kind
    {
        normal,
        note,
        warning,
        error,
        ok,
    };

    enum class log_filter
    {
        all,
        warnings,
        errors,
    };

    struct log_line
    {
        std::string text;
        log_kind kind = log_kind::normal;
    };

    // 一覧に伝える変化。reset なら数を visible_count() にして全部を bind し直す
    struct list_change
    {
        ne::u32 removed_front = 0;
        ne::u32 appended = 0;
        std::optional<ne::u32> refreshed;   // bind し直す行(見えている番号)
        bool reset = false;
    };

    class build_log
    {
    public:
        static constexpr std::size_t default_max_lines = 5000;

        explicit build_log( std::size_t max_lines = default_max_lines ) : m_max_lines( max_lines ) {}

        list_change push( std::string text, log_kind kind );
        list_change set_last_kind( log_kind kind );   // 最後の行(ビルドの結果)の色を変える
        list_change clear();
        list_change begin_build();                    // 今のビルドの始まり(絞り込みは全部に戻す)
        list_change set_filter( log_filter next );
        log_filter filter() const noexcept { return m_filter; }

        bool empty() const noexcept { return m_lines.empty(); }
        const log_line* last() const noexcept { return m_lines.empty() ? nullptr : &m_lines.back(); }
        ne::u32 visible_count() const noexcept;
        const log_line& visible( ne::u32 index ) const;
        std::string visible_text() const;   // 見えている行を CRLF でつないだもの(クリップボード)

    private:
        bool shown( std::size_t sequence, log_kind kind ) const noexcept;   // sequence: 行の通し番号
        void rebuild();

        std::size_t m_max_lines;
        std::deque<log_line> m_lines;
        std::size_t m_first = 0;           // m_lines の先頭の通し番号
        std::size_t m_build_start = 0;     // 今のビルドの最初の行の通し番号
        log_filter m_filter = log_filter::all;
        std::vector<std::size_t> m_visible;   // 絞り込み中に見える行の通し番号(all なら使わない)
    };
}
