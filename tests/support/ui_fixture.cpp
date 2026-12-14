#include "support/ui_fixture.h"

#include <doctest/doctest.h>

#include <format>

namespace ne::test
{
    ui_fixture::ui_fixture( glm::vec2 size, const ui::interaction_settings& settings ) : viewport( size ), input( doc, settings )
    {
        layer = root.add_layer( doc, input, { .order = 0, .default_focus = true } );
        // C++ のスタイルとクラスの規則の食い違いをログに出す(エディタのデバッグのビルドと同じ)
        doc.set_report_style_conflicts( true );
        root.popup_document().set_report_style_conflicts( true );
    }

    ui_fixture::~ui_fixture()
    {
        // C++ のスタイルとクラスの規則が同じ項目を別の値で決めていたら失敗(どちらか一方で決める。document::set_report_style_conflicts)
        for( const ui::document* d : { &doc, &root.popup_document() } )
        {
            for( const ui::document::style_conflict& c : d->style_conflicts() )
            {
                FAIL_CHECK( std::format( "規則 {} @ {} が C++ の {} を上書きしています", c.selector, c.origin, ui::style_property_name( c.property ) ) );
            }
        }
        root.remove_layer( layer );
    }

    glm::vec2 ui_fixture::center( const ui::document& d, ui::node n )
    {
        const ui::rect r = d.bounds( n );
        return ( r.min + r.max ) * 0.5f;
    }
}
