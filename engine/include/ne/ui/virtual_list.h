#pragma once

// ui::virtual_list: 項目ごとに高さの違う長い一覧(チャット・ログ)の仮想化。スクロールする要素(overflow::scroll)の中に
// 1 列に並べ、見えている範囲(と上下の overscan)の項目の要素だけを作る。範囲の外へ出た要素は、新しく見えた項目に使い回す。
//
//   ui::virtual_list list( doc, scroll, { .estimated_height = 40, .gap = 6, .stick_to_bottom = true },
//                          create, bind, &ui );
//   list.append( 1 );
//   // 毎フレーム: interaction::process() → list.update( ui.focus() ) → document::update()
//   //   (document::update() が並べた後に高さを測り、置き直したら同じ update() の中でもう一度並べる。document_component)
//
// - 高さ: まだ並べていない項目は estimated_height、一度並べた項目は測った高さ(after_layout() で読む)。
//   高さの和と「何ピクセル目が何番か」は Fenwick 木(double)で求める(どちらも O(log n))。
// - 測る: document::update() が並べた後に見えている項目の高さを読み、変わった分だけ後ろの項目を置き直す。置き直したら
//   最後に渡された focus で update() をやり直し、document が同じ update() の中で並べ直す(並べ直すのは置き直した項目だけ)。
//   見込みと違った項目が重なったり隙間ができたりしたまま描かれない。document は virtual_list より長く生かす。
// - 見ている所を保つ: 見えている一番上の項目より前の高さが変わったら(見込みが測った高さに替わった、remove_front など)、
//   その分だけスクロールの量をずらす。ずらすのは次の update()(中身の高さを並べた後。スクロールの範囲が新しくなってから)。
//   interaction を渡せば interaction::shift_scroll() でずらす(ホイールの滑らかなスクロールを止めない)。
// - stick_to_bottom: 一番下を見ている間に項目が増えたり高さが変わったりしたら、一番下へスクロールする。
// - 幅が変わったら(折り返しが変わる)、測った高さを見込みとして扱い、見えている項目から測り直す。
// - bind は項目の番号が変わったときと、refresh() / refresh_all() で頼まれたときだけ。中身が変わって高さが変わっても、
//   次の after_layout() で測り直す。
// - フォーカスのある項目(update() に渡した要素か、その先祖)は、範囲の外へ出ても使い回さない。
// - 要素の使い回しは ui::virtual_slots(virtual_grid と同じ)。ここは高さの和・測る・見ている所を保つ所。

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/virtual_slots.h"

#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::ui
{
    class interaction;

    struct virtual_list_options
    {
        float estimated_height = 32.0f;   // 並べる前の項目の高さの見込み(論理ピクセル)
        float gap = 0.0f;                 // 項目の間隔(論理ピクセル)
        edges padding;                    // 中身の要素の内側の余白
        float overscan = 160.0f;          // 見えている範囲の上下に余分に作る長さ(論理ピクセル)
        std::string_view item_classes;    // 項目の要素に付けるクラス
        bool focusable_items = false;
        bool stick_to_bottom = false;     // 一番下を見ている間に項目が増えたら、一番下へスクロールする
    };

    struct virtual_list_statistics
    {
        u32 slots = 0;       // 作った項目の要素の数(使っていないものも含む)
        u32 visible = 0;     // 項目を割り当てた要素の数
        u32 binds = 0;       // このフレーム(update() から)に bind を呼んだ回数
        u32 measured = 0;    // このフレーム(update() から)に高さが変わった項目の数
        u32 first = 0;       // 割り当てた項目の範囲の始まり(番号)
        u32 end = 0;
        double height = 0.0; // 中身の高さ(論理ピクセル)
    };

    class virtual_list final : public document_component, non_copyable
    {
    public:
        using create_function = virtual_slots::create_function;
        using bind_function = virtual_slots::bind_function;

        // scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素を作る。ui はスクロールをずらすのに使う(無くてもよい)
        virtual_list( document& doc, node scroll, const virtual_list_options& options, create_function create, bind_function bind,
                      interaction* input = nullptr );
        ~virtual_list();
        virtual_list( virtual_list&& ) = delete;
        virtual_list& operator=( virtual_list&& ) = delete;

        // 数を合わせる(増えた分は後ろに足す、減った分は後ろから捨てる)
        void set_count( u32 item_count );
        void append( u32 item_count = 1 );
        // 前から count 個を捨てる(番号が count だけ前へずれる。上限のあるログ。見ている所は保つ)
        void remove_front( u32 item_count );
        u32 count() const noexcept { return m_count; }
        void refresh( u32 index );   // その番号の要素があれば、次の update() で bind し直す(高さは after_layout() で測り直す)
        void refresh_all();

        // 見える範囲を決めて要素を割り当て、置き直す(document::update() の前)。focus はフォーカスのある要素(覚えておき、
        // 並べ直すときにも使う)
        void update( node focus = {} );

        u32 index_of( node n ) const noexcept { return m_slots.index_of( n ); }   // 要素(項目か、その中の要素)の番号。無ければ no_item
        node node_of( u32 index ) const noexcept { return m_slots.node_of( index ); }
        enum class scroll_align : u8
        {
            nearest,   // はみ出していれば、近い方の端に合わせる
            start,     // 上端に合わせる
            end,       // 下端に合わせる
        };
        // 番号の項目が見えるようにスクロールする(見込みの高さの項目なら、測った後にずれることがある)
        void scroll_to( u32 index, scroll_align where = scroll_align::nearest );
        void scroll_to_bottom();
        bool at_bottom() const noexcept;   // 一番下を見ている(直前のレイアウトで)

        double offset_of( u32 index ) const noexcept;   // 項目の上端(中身の要素の内側の上端から。論理ピクセル)
        double height_of( u32 index ) const noexcept;   // 項目の高さ(見込みか、測ったもの。論理ピクセル)
        node content() const noexcept { return m_slots.content(); }
        const virtual_list_statistics& statistics() const noexcept { return m_statistics; }

    private:
        // document_component: 見えている項目の高さを測り、置き直したら update() をやり直して true
        bool after_layout() override;
        bool measure();
        void place_items();   // 見える範囲を決めて要素を割り当て、置き直す(m_focus を残す)

        // 高さの和(double の Fenwick 木。後ろに足す・後ろから捨てる・値を変える・和・位置から番号)
        class extent_tree
        {
        public:
            void clear() { m_tree.clear(); m_values.clear(); }
            void push_back( double v );
            void pop_back();
            void set( std::size_t i, double v );
            double value( std::size_t i ) const noexcept { return m_values[ i ]; }
            double prefix( std::size_t i ) const noexcept;   // [0, i) の和
            std::size_t find( double offset ) const noexcept;   // prefix( i ) <= offset < prefix( i + 1 ) の i(範囲の外は端)
            std::size_t size() const noexcept { return m_values.size(); }
            void rebuild( std::span<const double> values );

        private:
            std::vector<double> m_tree;     // 1 から数える
            std::vector<double> m_values;
        };

        u32 physical( u32 index ) const noexcept { return m_base + index; }
        double extent( double height ) const noexcept { return height + m_options.gap; }   // 項目と後ろの隙間
        double total_height() const noexcept;
        void place( virtual_slots::slot& s );   // position.y に置いた上端
        void update_height();
        // place_items() の段
        void apply_scroll_target();
        void update_width( float scale );
        std::pair<u32, u32> visible_range( float scale ) const;
        u32 index_at( double y ) const noexcept;   // 中身の内側の上端から y の所にある項目の番号(範囲の外は端。m_count > 0)
        void assign_and_bind( u32 first, u32 end );
        void shift_scroll( double delta );   // 次の update() でずらす
        void compact();
        float target_scroll( u32 index, scroll_align where ) const noexcept;   // その項目を見せるスクロールの量

        document& m_doc;
        interaction* m_ui;
        node m_focus;   // 最後に update() に渡されたフォーカス
        node m_scroll;
        virtual_list_options m_options;
        virtual_slots m_slots;
        extent_tree m_extents;           // 物理の番号(m_base + 番号)ごとの「高さ + 隙間」。捨てた前の分は 0
        std::vector<u8> m_measured;      // 物理の番号ごと: 測った高さか
        u32 m_base = 0;                  // 前から捨てた数(物理の番号の始まり)
        u32 m_count = 0;
        float m_width = -1.0f;           // 測ったときの中身の幅(論理ピクセル)
        double m_pending_shift = 0.0;    // 次の update() でずらすスクロールの量
        bool m_pin_bottom = false;       // 次の update() で一番下へ
        u32 m_target = no_item;          // scroll_to() の項目(高さを測り終えるまで合わせ続ける)
        u8 m_target_align = 0;
        bool m_following = false;        // 一番下を見ている(stick_to_bottom)
        virtual_list_statistics m_statistics;
    };
}
