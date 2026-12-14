#pragma once

// ui::virtual_grid: 長い一覧の仮想化。スクロールする要素(overflow::scroll)の中に同じ大きさのセルを並べ、
// 見えている行(と前後の数行)のセルの要素だけを作る。スクロールして範囲の外へ出たセルは消さずに、新しく見えた番号へ使い回す。
//
//   ui::virtual_grid grid( doc, scroll, { .item_size = { 70, 88 }, .gap = { 8, 8 }, .padding = edges::all( 8 ) },
//                          []( document& d, node slot ) { /* セルの中身を作る(初めて作るとき) */ },
//                          [ & ]( document& d, node slot, u32 index ) { /* 中身を index 番の項目にする */ } );
//   grid.set_count( items.size() );
//   // 毎フレーム: interaction::process() → grid.update( ui.focus() ) → document::update()
//
// - 列の数はコンテナの幅(直前の document::update() の結果)から決める。1 列にすれば普通の一覧。
// - 全体の高さは中身の要素(content())の高さにするので、スクロールの範囲とスクロールバーはふつうの要素と同じ。
// - セルは content() の子で、position::absolute で行と列の位置に置く(大きさは item_size で固定)。
// - bind はセルの番号が変わったときと、refresh() / refresh_all() で頼まれたときだけ呼ぶ。
//   項目のデータの所有者はアプリ。並べ替え・絞り込みでデータが変わったら refresh_all() を呼ぶ。
// - フォーカスのあるセル(update() に渡した要素か、その先祖)は、範囲の外へ出ても使い回さない
//   (キーボード・ゲームパッドで選んでいる項目が、別の項目に替わらないように)。
// - 見える範囲は直前のレイアウトとスクロールの量で決める(ほかの当たり判定と同じく1フレーム前の結果)。
//
// - 要素の使い回しは ui::virtual_slots(virtual_list と同じ)。ここは列の数とセルの位置だけ。
//
// 対象外: 項目ごとに大きさの違う一覧。

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/virtual_slots.h"

#include <string_view>
#include <utility>

namespace ne::ui
{
    struct virtual_grid_options
    {
        glm::vec2 item_size = glm::vec2( 64.0f );   // セルの大きさ(論理ピクセル)
        glm::vec2 gap = glm::vec2( 0.0f );          // セルの間隔(x: 列の間、y: 行の間。論理ピクセル)
        edges padding;                               // 中身の要素の内側の余白
        u32 overscan_rows = 2;                       // 見えている行の前後に余分に作る行の数
        std::string_view item_classes;               // セルの要素に付けるクラス
        bool focusable_items = true;                 // セルをフォーカスできる要素にする
    };

    struct virtual_grid_statistics
    {
        u32 slots = 0;       // 作ったセルの要素の数(使っていないものも含む)
        u32 visible = 0;     // 項目を割り当てたセルの数
        u32 binds = 0;       // 直前の update() で bind を呼んだ回数
        u32 first = 0;       // 割り当てた項目の範囲の始まり(番号)
        u32 end = 0;
    };

    class virtual_grid final : non_copyable
    {
    public:
        using create_function = virtual_slots::create_function;   // セルの要素を作る関数(引数は document とセル)
        using bind_function = virtual_slots::bind_function;       // セルの要素に中身を入れる関数(引数は document・セル・項目の番号)

        // scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素を作る
        virtual_grid( document& doc, node scroll, const virtual_grid_options& options, create_function create, bind_function bind );
        ~virtual_grid() = default;
        virtual_grid( virtual_grid&& ) = delete;
        virtual_grid& operator=( virtual_grid&& ) = delete;

        void set_count( u32 item_count );
        u32 count() const noexcept { return m_count; }
        void refresh( u32 index );   // その番号のセルがあれば、次の update() で bind し直す
        void refresh_all();          // 割り当てたすべてのセルを bind し直す(並べ替え・絞り込みのあと)

        // 見える範囲を決めてセルを割り当て、置き直す(document::update() の前)。focus はフォーカスのある要素
        void update( node focus = {} );

        // 要素(セルか、その中の要素)の項目の番号。セルでなければ no_item
        u32 index_of( node n ) const noexcept { return m_slots.index_of( n ); }
        // 番号の項目のセル(割り当てていなければ空)
        node node_of( u32 index ) const noexcept { return m_slots.node_of( index ); }
        // 番号の項目が見えるようにスクロールする(行が上か下にはみ出していれば、その端に合わせる)
        void scroll_to( u32 index );

        u32 columns() const noexcept { return m_columns; }
        node content() const noexcept { return m_slots.content(); }
        const virtual_grid_statistics& statistics() const noexcept { return m_statistics; }

    private:
        glm::vec2 position_of( u32 index ) const noexcept;
        float row_pitch() const noexcept { return m_options.item_size.y + m_options.gap.y; }
        void place( virtual_slots::slot& s );
        void update_height();
        // update() の段
        void update_columns( float scale );
        std::pair<u32, u32> visible_range( float scale ) const;

        document& m_doc;
        node m_scroll;
        virtual_grid_options m_options;
        virtual_slots m_slots;
        u32 m_count = 0;
        u32 m_columns = 1;
        virtual_grid_statistics m_statistics;
    };
}
