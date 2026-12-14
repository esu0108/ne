#pragma once

// ui::virtual_slots: 仮想化した一覧の要素の表(ui::virtual_list と ui::virtual_grid が持つ)。
// スクロールする要素の最後の子に「中身の要素」を作り、その子として項目の要素を作って使い回す。
//
// - assign( first, end, focus ): 範囲 [first, end) の外の要素を手放し(display: none にして取っておく。フォーカスのある要素は残す)、
//   範囲の中で要素の無い番号に、手放した要素か新しく作った要素を割り当てる。
// - bind( place ): 割り当てた要素を place( slot& ) で置き、番号が変わったか refresh() で頼まれた要素だけ bind を呼ぶ。
// - 並べ方(1 次元の高さの違う行か、2 次元の同じ大きさのセルか)は所有者が決める。ここは見える範囲の上端と使い回しだけ。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/ui/document.h"

#include <functional>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace ne::ui
{
    inline constexpr u32 no_item = std::numeric_limits<u32>::max();

    class virtual_slots final : non_copyable
    {
    public:
        using create_function = std::function<void( document&, node item )>;
        using bind_function = std::function<void( document&, node item, u32 index )>;

        struct slot
        {
            node n;
            u32 index = no_item;
            bool dirty = false;        // 中身が古い(次の bind() で bind を呼ぶ)
            bool reassigned = false;   // 別の項目に割り当てた(トランジションしない)
            glm::dvec2 position = glm::dvec2( -1.0 );   // 置いた位置(論理ピクセル。所有者が変わったときだけ書き換える)
        };

        // 見えている範囲(中身の要素の内側の上端から。論理ピクセル。直前のレイアウトとスクロールの量から)
        struct view_span
        {
            float top = 0.0f;
            float height = 0.0f;
        };

        // scroll: 中身をスクロールする要素(overflow::scroll)。その最後の子に中身の要素(幅いっぱい)を作る
        virtual_slots( document& doc, node scroll, edges padding, std::string_view item_classes, bool focusable_items, create_function create,
                       bind_function binder );
        ~virtual_slots();   // 中身の要素を消して壊す(項目の要素も消える)
        virtual_slots( virtual_slots&& ) = delete;
        virtual_slots& operator=( virtual_slots&& ) = delete;

        node content() const noexcept { return m_content; }
        view_span view( float scale ) const noexcept;
        // 中身の要素の高さ(論理ピクセル。padding は足す。変わったときだけ書き換える)
        void set_content_height( float height );

        // 範囲 [first, end) に要素を割り当てる(focus を含む要素は範囲の外でも残す)。新しく作る要素のスタイルは item_layout
        void assign( u32 first, u32 end, node focus, const layout_style& item_layout );
        // 割り当てた要素を place( slot& ) で置き、dirty なら bind を呼ぶ
        struct bind_counts
        {
            u32 visible = 0;   // 項目を割り当てた要素の数
            u32 binds = 0;     // bind を呼んだ回数
        };
        template <class Place>
        bind_counts bind( Place&& place );

        void release( slot& s );       // 要素を手放す(display: none にして取っておく)
        void release_from( u32 count );   // 番号が count 以上の要素を手放す
        void refresh( u32 index );     // その番号の要素があれば、次の bind() で bind し直す
        void refresh_all();
        void invalidate_positions();   // 次の bind() ですべての要素を置き直す(並べ方が変わったとき)

        u32 index_of( node n ) const noexcept;   // 要素(項目か、その中の要素)の番号。無ければ no_item
        node node_of( u32 index ) const noexcept;
        std::span<slot> slots() noexcept { return m_slots; }
        std::span<const slot> slots() const noexcept { return m_slots; }

    private:
        node slot_containing( node n ) const noexcept;
        u32 take_slot( const layout_style& item_layout );

        document& m_doc;
        node m_scroll;
        node m_content;
        edges m_padding;
        std::string_view m_item_classes;
        bool m_focusable_items = false;
        create_function m_create;
        bind_function m_bind;
        std::vector<slot> m_slots;
        std::vector<u32> m_free;      // 割り当てていない要素(m_slots の番号)
        std::vector<int> m_assigned;  // assign() の作業用(範囲の中の番号 → 要素)
        float m_height = -1.0f;       // 中身の要素に書いた高さ
    };

    template <class Place>
    virtual_slots::bind_counts virtual_slots::bind( Place&& place )
    {
        bind_counts counts;
        for( slot& s : m_slots )
        {
            if( s.index == no_item )
            {
                continue;
            }
            ++counts.visible;
            place( s );
            if( s.dirty )
            {
                s.dirty = false;
                if( s.reassigned )
                {
                    s.reassigned = false;
                    m_doc.skip_transitions( s.n );   // 前の項目の見た目から動き出さないように
                }
                if( m_bind )
                {
                    m_bind( m_doc, s.n, s.index );
                }
                ++counts.binds;
            }
        }
        return counts;
    }
}
