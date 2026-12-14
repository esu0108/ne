#pragma once

// 区画を横か縦に並べ、間の線をドラッグして大きさを変えるウィジェット(エディタのタブの中の列など。ドッキングの中の線とは別の、どこでも使えるウィジェット)。
//
//   ui::split_view view( doc, input, parent, { .panes = { { .size = 220.0f, .min = 140.0f }, { .grow = true }, { .size = 280.0f } } } );
//   doc.create( view.pane( 0 ), … );   // 区画の中身
//   // 毎フレーム(interaction::process() の後。線のドラッグは作るときに渡した interaction から読む)
//   view.process();   if( view.changed() ) …
//
// - 大きさは論理ピクセル(document の scale を掛けて並ぶ)。grow の区画は残りを分ける(大きさは持たない)
// - 線をドラッグすると隣り合う 2 つの区画の間で大きさを移す(どちらも min より小さくしない)。grow の区画は残りに合わせて変わる
// - 外の大きさが変わったら grow の区画が伸び縮みし、足りなければ大きさのある区画も min まで縮む
// - 線の見た目はクラス ne-split-bar(:hover / :pressed)
// - set_direction() で並ぶ向きを替えられる(狭くなったら縦に積む、など)。区画の大きさの値はそのまま新しい向きに使う

#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include <vector>

namespace ne::ui
{
    struct split_pane
    {
        float size = 200.0f;   // 初めの大きさ(論理ピクセル。grow なら使わない)
        float min = 60.0f;     // 最小の大きさ(論理ピクセル)
        bool grow = false;     // 残りの大きさを分けてもらう
    };

    struct split_view_options
    {
        flex_direction direction = flex_direction::row;   // 並べる向き(row なら横に並べ、線は縦)
        std::vector<split_pane> panes;
        float bar = 4.0f;   // 区画の間の線の太さ(論理ピクセル)
    };

    class split_view final : non_copyable
    {
    public:
        split_view( document& doc, interaction& input, node parent, split_view_options options, const layout_style& layout = {} );
        ~split_view();
        split_view( split_view&& ) = delete;
        split_view& operator=( split_view&& ) = delete;

        node box() const noexcept { return m_box; }
        std::size_t count() const noexcept { return m_panes.size(); }
        node pane( std::size_t index ) const noexcept { return index < m_panes.size() ? m_panes[ index ].box : node{}; }
        node bar( std::size_t index ) const noexcept { return index < m_bars.size() ? m_bars[ index ] : node{}; }   // index と index + 1 の区画の間の線の要素
        float size( std::size_t index ) const noexcept { return index < m_panes.size() ? m_panes[ index ].options.size : 0.0f; }
        void set_size( std::size_t index, float logical );
        bool row() const noexcept { return m_row; }
        void set_direction( flex_direction direction );   // 並べる向きを変える(row か column。_reverse は同じ向きとして扱う)

        void process();   // 線のドラッグを処理する
        bool changed() const noexcept { return m_changed; }   // このフレームに、線のドラッグで大きさを変えた

    private:
        struct pane_entry
        {
            node box;
            split_pane options;
        };

        void apply( std::size_t index );
        void apply_bar( node line );
        float extent( node n ) const;   // 並ぶ向きの大きさ(論理ピクセル)

        document& m_doc;
        interaction& m_input;
        bool m_row;
        bool m_changed = false;
        float m_bar;
        node m_box;
        std::vector<pane_entry> m_panes;
        std::vector<node> m_bars;
    };
}
