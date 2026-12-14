#pragma once

// 音の波形の見せ方と操作(音のタブ sound_document が使う)。canvas の要素 1 つに、チャンネルごとの波形(ui::waveform_summary)、
// ループの範囲の帯と 2 本のマーク、再生の位置の線を描く。
//
// - ホイール: カーソルの所を動かさずに拡大・縮小(timeline_view。単位はフレーム)。ダブルクリック: 全体
// - ループのマークの近く(6 論理ピクセル)を押してドラッグ: マークを動かす(loop_edit。離したフレームは finished)
// - ほかの所をドラッグ: 横に動かす。押して離す(クリック): そこから鳴らす(seek_requested())
// 結果は process() の後に読む(次の process() で消える)

#include "shared_style_sheet.h"
#include "timeline_view.h"

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/plot.h"
#include "ne/ui/style_sheet.h"

#include <optional>
#include <span>
#include <vector>

namespace ne::editor
{
    struct loop_edit
    {
        u64 start = 0;
        u64 end = 0;
        bool finished = false;   // ドラッグを離した(元に戻すの 1 操作にまとめる)
    };

    class sound_waveform final : non_copyable
    {
    public:
        sound_waveform( ui::document& doc, ui::interaction& input, ui::node parent );
        ~sound_waveform();

        // チャンネルを交互に並べた 16bit
        void set_samples( u32 channels, std::span<const i16> samples );
        void set_loop( u64 start, u64 end ) noexcept;
        void set_playhead( std::optional<u64> frame ) noexcept { m_playhead = frame; }

        void process( const platform::input_state& raw, float delta_time );

        std::optional<u64> seek_requested() const noexcept { return m_seek; }
        const std::optional<loop_edit>& loop_edited() const noexcept { return m_loop_edit; }
        bool dragging() const noexcept { return m_drag != drag_kind::none; }

        // 調べる・テスト用
        ui::node canvas() const noexcept { return m_canvas; }
        const timeline_view& view() const noexcept { return m_view; }
        u64 frame_count() const noexcept { return m_frames; }
        double frame_at( float x ) const noexcept;   // 物理ピクセルの x → フレーム(範囲に収めない)
        float x_of( double frame ) const noexcept;

    private:
        enum class drag_kind : u8
        {
            none,
            pan,
            loop_start,
            loop_end,
        };

        void paint( ui::draw_list& list, const ui::canvas_context& context ) const;
        u64 clamp_frame( double frame ) const noexcept;

        ui::document& m_doc;
        ui::interaction& m_input;
        shared_style_sheet m_sheet;
        ui::node m_canvas;
        std::vector<ui::waveform_summary> m_channels;
        u64 m_frames = 0;
        u64 m_loop_start = 0;
        u64 m_loop_end = 0;
        std::optional<u64> m_playhead;
        timeline_view m_view;
        drag_kind m_drag = drag_kind::none;
        glm::vec2 m_press = glm::vec2( 0.0f );
        std::optional<u64> m_seek;
        std::optional<loop_edit> m_loop_edit;
    };
}
