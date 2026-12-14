#pragma once

// エディタのウィジェットのスタイルシートを、同じ ui::document に 1 度だけ登録する(エディタのパネル・タブ・フィールドが持ち物にする)。
//
//   m_sheet = shared_style_sheet( m_doc, "editor_console.nss", style );   // 色の変数を付けて読む(editor_theme.h の themed())
//
// - 同じ document で同じ名前のシートを使うウィジェット(同じ種類のタブ・幾つものフィールド)が幾つあっても、読んで登録するのは最初の 1 つ。
//   最後の所有者が壊れたときに外す(document より先に壊すこと)。名前が同じなら文字も同じであること
// - UI のスレッドだけで使う

#include "ne/ui/document.h"

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class shared_style_sheet
    {
    public:
        shared_style_sheet() = default;
        shared_style_sheet( ui::document& doc, std::string_view name, std::string_view style );

        bool registered() const noexcept { return m_entry != nullptr; }
        static std::size_t live_count() noexcept;   // 登録している数(テスト用)

    private:
        struct entry;
        static std::vector<std::weak_ptr<entry>>& registry();   // 登録しているもの(壊れたものは次に探すときに捨てる)

        std::shared_ptr<entry> m_entry;
    };
}
