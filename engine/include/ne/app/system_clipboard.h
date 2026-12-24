#pragma once

// app::system_clipboard: OS のクリップボードを、入力フィールド(ui::text_field_options::board など)に渡す形にしたもの。

#include "ne/platform/clipboard.h"
#include "ne/ui/text_field.h"

#include <string>
#include <string_view>

namespace ne::app
{
    class system_clipboard final : public ui::clipboard
    {
    public:
        std::string text() override { return platform::clipboard_text(); }
        void set_text( std::string_view utf8 ) override { (void)platform::set_clipboard_text( utf8 ); }
    };
}
