#pragma once

// 見出しを押すと中身を畳む段(メッシュのタブの右の列)。見た目のクラスは作る側のスタイルシート:
//   heading_class(見出し。矢印のアイコンと文字)、body_class(中身)、hidden_class(畳んだ中身)

#include "ne/ui/document.h"
#include "ne/ui/icons.h"
#include "ne/ui/interaction.h"

#include "panel_helpers.h"

#include <string_view>

namespace ne::editor
{
    struct foldable_section_style
    {
        std::string_view heading_class;
        std::string_view icon_class;
        std::string_view body_class;
        std::string_view hidden_class;
    };

    class foldable_section final
    {
    public:
        foldable_section() = default;
        foldable_section( ui::document& doc, ui::node parent, std::string_view title, const foldable_section_style& style, bool on )
            : m_doc( &doc ), m_style( style ), m_collapsed( on )
        {
            m_heading = doc.create( parent, style.heading_class, row_layout() );
            m_icon = doc.create_icon( m_heading, on ? "chevron-right" : "chevron-down" );
            doc.add_class( m_icon, style.icon_class );
            doc.create_text( m_heading, title );
            m_body = doc.create( parent, style.body_class, column_layout() );
            doc.toggle_class( m_body, style.hidden_class, on );
        }

        ui::node heading() const noexcept { return m_heading; }
        ui::node body() const noexcept { return m_body; }
        bool valid() const noexcept { return m_heading.valid(); }
        bool collapsed() const noexcept { return m_collapsed; }

        void set_collapsed( bool on )
        {
            if( m_doc == nullptr || on == m_collapsed )
            {
                return;
            }
            m_collapsed = on;
            m_doc->toggle_class( m_body, m_style.hidden_class, on );
            m_doc->set_canvas( m_icon, ui::icon_painter( on ? "chevron-right" : "chevron-down" ) );
        }

        // 見出しを押したら畳む・開く(押したら true)
        bool process( const ui::interaction& input )
        {
            if( m_doc == nullptr || !input.clicked( m_heading ) )
            {
                return false;
            }
            set_collapsed( !m_collapsed );
            return true;
        }

    private:
        ui::document* m_doc = nullptr;
        foldable_section_style m_style;
        ui::node m_heading;
        ui::node m_icon;
        ui::node m_body;
        bool m_collapsed = false;
    };
}
