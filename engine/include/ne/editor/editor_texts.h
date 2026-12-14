#pragma once

// エディタのテキストの表(日本語と英語。ne/editor/text_catalog.h)。キーはツールごとに app. / menu. / panel. / toolbar. / status. / inspector. / prefab.。
// ログとエラーの文(開発者が読む)は表に入れない。
//
//   text_catalog texts;
//   add_editor_texts( texts );
//   texts.set_language( effective_language( settings, platform::ui_language() ) );

#include "ne/editor/text_catalog.h"

namespace ne::editor
{
    void add_editor_texts( text_catalog& texts );
}
