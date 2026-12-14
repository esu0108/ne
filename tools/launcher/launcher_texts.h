#pragma once

// ランチャーのテキスト(ne/editor/text_catalog.h の表。日本語と英語)。.nui には "@キー" と書き、C++ は texts( "キー" ) で引く

#include "ne/editor/text_catalog.h"

namespace launcher
{
    void add_launcher_texts( ne::editor::text_catalog& texts );
}
