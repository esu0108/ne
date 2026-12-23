#pragma once

// ポップアップのレイヤーに出す枠を、もとの四角(押した色見本・「＋」など。物理ピクセル)の下に置く(入らなければ上。それでも画面から
// 出るならずらす)。color_picker・feature_picker が after_layout() で呼ぶ。
//
//   popup_placement m_place;
//   m_place.reset();                                         // 開いたとき(置くまで panel を見せない: visible = false で作る)
//   bool after_layout() override { return m_place.place( m_doc, m_layer, m_panel, anchor ); }   // 動かしたら true

#include "ne/ui/document.h"
#include "ne/ui/ui_root.h"

#include <glm/glm.hpp>

#include <algorithm>

namespace ne::editor
{
    class popup_placement
    {
    public:
        void reset() noexcept { m_placed = false; }

        // layer は大きさ 0 の absolute のコンテナ(panel の親)。gap は anchor との間(論理ピクセル)
        bool place( ui::document& doc, ui::node layer, ui::node panel, const ui::rect& anchor, float gap = 0.0f, float margin = 6.0f )
        {
            const float scale = std::max( doc.scale(), 1e-6f );
            const ui::rect view = doc.bounds( doc.root() );
            const glm::vec2 origin = doc.bounds( layer ).min;
            const glm::vec2 size = doc.bounds( panel ).size();
            const float edge = margin * scale;
            const float space = gap * scale;
            const glm::vec2 at( ui::fit_popup_axis( anchor.min.x, anchor.max.x - size.x, size.x, view.min.x, view.max.x, edge ).position,
                                ui::fit_popup_axis( anchor.max.y + space, anchor.min.y - size.y - space, size.y, view.min.y, view.max.y, edge ).position );
            const glm::vec2 inset = ( at - origin ) / scale;
            bool moved = false;
            if( !m_placed || glm::any( glm::greaterThan( glm::abs( inset - m_placed_at ), glm::vec2( 0.01f ) ) ) )
            {
                ui::layout_style& l = doc.edit_layout( panel );
                l.inset = { inset.x, inset.y, 0.0f, 0.0f };
                m_placed_at = inset;
                moved = true;
            }
            if( !m_placed )
            {
                m_placed = true;
                doc.edit_visual( panel ).visible.reset();
                moved = true;
            }
            return moved;
        }

    private:
        bool m_placed = false;
        glm::vec2 m_placed_at = glm::vec2( 0.0f );
    };
}
