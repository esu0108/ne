#pragma once

// インスペクタの項目のウィジェットの中身どうしが分け合うもの(inspector_fields.cpp と inspector_value_fields.cpp だけが使う)

#include "inspector_fields.h"

#include <memory>
#include <string_view>

namespace ne::editor::field_detail
{
    double read_number( const reflect::type_info& type, const void* value );
    void write_number( const reflect::type_info& type, void* value, double v );
    void set_text_if_changed( ui::document& doc, ui::node n, std::string_view text );

    // 色のフィールド(field_editors::color・hdr_color。inspector_value_fields.cpp)
    std::unique_ptr<field_editor> make_color_editor( const field_services& services, ui::node parent, const reflect::type_info& type, bool hdr );
    // スライダー("range:<最小>:<最大>"。読めなければ nullptr)
    std::unique_ptr<field_editor> make_range_editor( const field_services& services, ui::node parent, const reflect::type_info& type,
                                                     std::string_view editor_name );
}
