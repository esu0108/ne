#pragma once

// エディタの下のステータスバー(editor_shell が作る): 選んでいるもの、開いている文書の状態、
// 警告とエラーの数(0 なら隠す。押すとコンソール)、FPS、右端に進み具合(アセットの変換。文字・バーの順。無ければ隠す)。見た目は editor_shell のスタイルシート
// (status-bar・status-text・status-count・status-progress・status-hidden)

#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"

#include <optional>
#include <string_view>

namespace ne::editor
{
    class status_bar final : non_copyable
    {
    public:
        static constexpr float height = 24.0f;   // 論理ピクセル
        static constexpr float progress_track_width = 120.0f;
        static constexpr float progress_track_height = 6.0f;

        status_bar( ui::document& doc, ui::node parent, const text_catalog& texts );

        void set_selection( std::string_view selection );   // 空なら「選択なし」
        void set_fps( std::optional<float> rate );          // 無ければ隠す
        void set_document( std::string_view text );
        void set_log_counts( u64 warning_count, u64 error_count );
        // 進み具合のバー(fraction は 0〜1)と文字。fraction が無ければ隠す
        void set_progress( std::optional<float> fraction, std::string_view text );

        ui::node warnings() const noexcept { return m_warnings.box; }
        ui::node errors() const noexcept { return m_errors.box; }
        ui::node fps() const noexcept { return m_fps; }
        ui::node progress() const noexcept { return m_progress; }
        ui::node progress_fill() const noexcept { return m_progress_fill; }
        ui::node progress_text() const noexcept { return m_progress_text; }

    private:
        struct count
        {
            ui::node box;
            ui::node text;
            u64 shown = ~u64( 0 );
        };
        void show( count& c, u64 value );
        void set_text( ui::node n, std::string_view text );

        ui::document& m_doc;
        const text_catalog& m_texts;
        ui::node m_selection;
        ui::node m_document;
        ui::node m_fps;
        ui::node m_progress;        // バーと文字
        ui::node m_progress_fill;   // バーの進んだ分(幅を ％ で)
        ui::node m_progress_text;
        float m_progress_percent = 0.0f;   // バーに出している ％
        count m_warnings;
        count m_errors;
    };
}
