#pragma once

// GPU プロファイラのタイムラインの見えている範囲(ミリ秒)と、拡大・縮小のアニメーション。UI を知らない値だけのクラス。
//
//   view.set_content_end( profile.end_ms );
//   view.zoom( 0.4f, wheel );   // 幅の 40% の所(カーソル)を動かさずに、目標の幅を 0.8^wheel 倍
//   view.advance( delta_time ); // 毎フレーム。目標へ近づける
//   left_px = ( t - view.start() ) / view.span() * width;
//
// - 目標の範囲を決めると、今の範囲と目標の両方で画面の同じ位置にある時刻(動かない点)を保って、幅を対数で近づける
//   (時定数 time_constant。幅が同じなら開始を直線で近づける)。続けて頼めば目標に掛け足す
// - 開始は中身の外へ行き過ぎない(幅の半分まで)。幅は中身の長さの 0.001 〜 1.5 倍(zoom のとき)
// - set()・pan() はすぐに変え、アニメーションをやめる(ドラッグ)

#include "ne/core/types.h"

#include <optional>

namespace ne::editor
{
    class timeline_view final
    {
    public:
        static constexpr float time_constant = 0.05f;   // 秒(0.15 秒ほどで落ち着く)
        static constexpr float zoom_step = 0.8f;        // ホイール 1 ノッチの幅の倍率

        float start() const noexcept { return m_start; }
        float span() const noexcept { return m_span; }
        float target_start() const noexcept { return m_target_start; }
        float target_span() const noexcept { return m_target_span; }
        bool animating() const noexcept { return m_animating; }

        // 中身の長さ(ミリ秒)。アニメーションしていなければ、今の範囲を行き過ぎないように直す
        void set_content_end( float end ) noexcept;
        float content_end() const noexcept { return m_end; }

        void set( float from, float width ) noexcept;           // すぐに(アニメーションをやめる)
        void pan( float delta_ms ) noexcept { set( m_start + delta_ms, m_span ); }
        void animate_to( float from, float width ) noexcept;    // 目標を決める
        void fit( bool animate ) noexcept;                      // 全体(前後に少し余白)
        void zoom( float fraction, float notches ) noexcept;    // 幅の fraction(0〜1)の所を動かさずに拡大・縮小
        bool advance( float delta_time ) noexcept;              // 変わったら true

    private:
        float clamp_start( float from, float width ) const noexcept;

        float m_end = 1.0f;
        float m_start = 0.0f;
        float m_span = 1.0f;
        float m_target_start = 0.0f;
        float m_target_span = 1.0f;
        std::optional<float> m_anchor_time;   // 動かない点(無ければ開始を直線で近づける)
        float m_anchor_fraction = 0.0f;       // その点の、範囲の中の割合
        bool m_animating = false;
    };
}
