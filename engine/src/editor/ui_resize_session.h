#pragma once

// 1 回の引っぱり(UI レイアウトのプレビューのつまみ。ui_layout_document が持つ)。
// 始めるときに引く前の .nui と .nss の文字と、項目ごとの書く先を覚え、毎フレーム引く前の文字から作り直す
// (規則・宣言・要素の番号は引く前のもの。宣言を足しても規則と要素の番号は変わらない)。
//
//   ui_resize_session session( start, element, { markup, sheets }, targets );   // targets は ui_resize_handles::properties( start ) の並び
//   if( session.started( pointer, threshold ) ) { preview に session.at( pointer, snap ) を渡す }
//   … 離したら決める(元に戻すを足す)。Esc なら original() に戻す

#include "ui_resize_handles.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    // 書く先: .nss の規則(sheet の番号と、その nss_source::rules の番号)か、要素の style 属性
    struct resize_target
    {
        std::optional<u32> sheet;   // 無ければ style 属性
        u32 rule = 0;
    };

    class ui_resize_session
    {
    public:
        struct texts
        {
            std::string markup;                // .nui
            std::vector<std::string> sheets;   // <stylesheet> の .nss(ui_preview::sheets() の並び)
            friend bool operator==( const texts&, const texts& ) = default;
        };

        ui_resize_session( const resize_start& origin, u32 element_index, texts before, std::vector<resize_target> targets );

        const resize_start& start() const noexcept { return m_start; }
        u32 element() const noexcept { return m_element; }
        const texts& original() const noexcept { return m_original; }

        // 引き始めたか: 動かす(枠の中)のは threshold(エディタのピクセル)より動いてから。ほかは押したときから
        bool started( glm::vec2 pointer, float threshold );
        // pointer の所まで引いた文字(snap: 8px ごと)
        texts at( glm::vec2 pointer, bool snap ) const;

    private:
        resize_start m_start;
        u32 m_element = 0;
        texts m_original;
        std::vector<resize_target> m_targets;
        bool m_started = false;
    };
}
