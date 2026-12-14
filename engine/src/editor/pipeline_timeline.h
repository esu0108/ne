#pragma once

// GPU プロファイラ(レンダーパイプラインのワークスペースの下のパネル。PIX のタイムラインのように、最後に描いたフレームのパスを
// 時間で横に並べる)。選んでいるパイプラインの対象(pipeline_document)が show() でレポートを渡し、頼み(測る・機能を選ぶ)を読む。
//
// - 上: フレームの GPU 時間・パスの数(除いた数)・Compute の並走の時間、乗っているパス、「GPU 時間を測る」ボタン
// - 真ん中: 目盛りと、キュー(Graphics・Compute)ごとの段。パスは GPU 上の開始の時刻と長さで置き、色は機能ごと。
//   測っていなければ同じ幅で順に並べて薄く出す。グラフから除いたパスは出さない(数にだけ入れる)
// - 下: 機能ごとの GPU 時間の帯と凡例、選んだパスの詳細(機能・キュー・時間・割合・読み込みと書き込みのリソース)
// - 操作: パスを押して選ぶ(feature_clicked() でその機能)、リソースを押すと使うパスを目立たせる、ホイールでカーソルの所を中心に
//   拡大・縮小、ドラッグで横に動かす、ダブルクリックで全体
// - エディタのツールの機能(editor_ で始まる id)のパスは出さない

#include "ne/app/application.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include "ne/editor/text_catalog.h"
#include "pipeline_profile.h"
#include "shared_style_sheet.h"
#include "timeline_view.h"
#include "ne/ui/style_sheet.h"

#include <span>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class pipeline_timeline final : non_copyable
    {
    public:
        pipeline_timeline( ui::document& doc, ui::interaction& input, ui::node parent, const text_catalog& texts );
        ~pipeline_timeline();
        static std::string_view style_text() noexcept;

        // report: 最後のレポート。timings: 測った GPU 時間(無ければ未計測)
        void show( const app::pipeline_report& report, const std::vector<render::rg_pass_timing>* timings );
        void clear();                              // 何も出さない(パイプラインを選んでいない)
        void set_feature( std::string_view id );   // 目立たせる機能(空なら無し)
        void set_measuring( bool measuring );
        // 押下・ホイール・ドラッグ(raw は振り分ける前の入力: ホイールとカーソル。scale は UI の大きさ)。
        // ホイールとダブルクリックの拡大・縮小は delta_time(秒)で目標の範囲へ近づける(view_span は対数で。動かない点を保つ)
        void process( const platform::input_state& raw, float scale, float delta_time );

        bool measure_requested() const noexcept { return m_measure_requested; }
        const std::optional<std::string>& feature_clicked() const noexcept { return m_feature_clicked; }   // パスを押した: その機能

        // 見え方(テスト向け)
        struct pass : profile_pass   // まとめたパスと、その要素
        {
            ui::node block;
            ui::node label;
        };
        std::span<const pass> passes() const noexcept { return m_passes; }
        bool measured() const noexcept { return m_measured; }
        std::optional<std::size_t> selected() const noexcept { return m_selected; }
        ui::node lane( render::queue_type queue ) const noexcept;
        ui::node track() const noexcept { return m_track; }
        ui::node measure_button() const noexcept { return m_measure; }
        ui::node summary() const noexcept { return m_total; }
        ui::node detail() const noexcept { return m_detail; }
        ui::node resource_chip( std::size_t index ) const noexcept { return index < m_chips.size() ? m_chips[ index ].box : ui::node{}; }
        const timeline_view& view() const noexcept { return m_view; }   // 見えている範囲とアニメーション

    private:
        struct chip
        {
            ui::node box;
            u32 resource = 0;
        };

        void rebuild();                 // パスのブロック・機能の帯・凡例を作り直す
        void place_blocks();            // 見えている範囲と幅でブロックと目盛りを置く
        void rebuild_detail();
        void refresh_note();
        void refresh_marks();           // 選択・機能・リソースのマーク
        float content_end() const noexcept;
        float track_width() const;      // 論理ピクセル(直前のレイアウト)

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        shared_style_sheet m_sheet;
        ui::node m_root;
        ui::node m_total;
        ui::node m_pass_count;
        ui::node m_overlap;
        ui::node m_hover;
        ui::node m_measure;
        ui::node m_measure_text;
        ui::node m_graphics_sum;
        ui::node m_compute_sum;
        ui::node m_track;
        ui::node m_ruler;
        ui::node m_graphics;
        ui::node m_compute;
        ui::node m_note;
        ui::node m_feature_bar;
        ui::node m_legend;
        ui::node m_detail;

        std::vector<pass> m_passes;
        struct tick
        {
            ui::node box;
            ui::node text;
        };
        pipeline_profile m_profile;   // 出しているもの
        std::vector<tick> m_ticks;    // 目盛り(使い回す)
        std::vector<chip> m_chips;
        u64 m_signature = 0;
        bool m_measured = false;
        bool m_measuring = false;
        bool m_empty = false;
        std::optional<std::size_t> m_selected;
        std::optional<u32> m_resource;
        std::string m_feature;
        timeline_view m_view;
        float m_scale = 1.0f;
        float m_placed_width = -1.0f;
        bool m_place_dirty = true;
        bool m_dragging = false;
        bool m_measure_requested = false;
        std::optional<std::string> m_feature_clicked;
    };
}
