#pragma once

// ローカライズの表の、その場で直す入力フィールド(strings_document が持つ)。置き場は strings_table_view::begin_editing() が空けた所。
//
// - Enter: 決める(言語の所なら続けて下の行)。Tab / Shift+Tab: 決めて右・左。Esc: やめる。外を押す: 決める(押した所のイベントは
//   呼ぶ側が続けて見る)
// - 終わると入力フィールドを壊してフォーカスを外し、結果(finished)を返す。置き場を文字に戻すのは呼ぶ側(strings_table_view::end_editing())
// - typed は書き替えたときだけ(元の文字と同じ・やめたなら無し)

#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"

#include "editor_frame.h"
#include "field_commit.h"
#include "strings_table_view.h"

#include <memory>
#include <optional>
#include <string>

namespace ne::editor
{
    class strings_cell_editor final : non_copyable
    {
    public:
        struct finished
        {
            strings_cell at;
            std::optional<std::string> typed;   // 決めて、元と違うとき
            std::optional<strings_move> then;   // 続けて直す所
            bool outside = false;               // 外を押した
        };

        strings_cell_editor( ui::document& doc, ui::interaction& input, ui::clipboard* clipboard );
        ~strings_cell_editor();
        strings_cell_editor( strings_cell_editor&& ) = delete;
        strings_cell_editor& operator=( strings_cell_editor&& ) = delete;

        void open( ui::node place, const strings_cell& at, std::string text );   // 開いていれば先に close( false )
        std::optional<finished> process( const editor_frame& frame );            // 終わったら結果
        std::optional<finished> close( bool commit );                            // 開いていなければ無し

        bool active() const noexcept { return m_field != nullptr; }
        bool focused() const noexcept { return m_field && m_field->focused(); }
        ui::text_field* field() noexcept { return m_field.get(); }

    private:
        finished end( bool commit, std::optional<strings_move> then, bool outside );

        ui::document& m_doc;
        ui::interaction& m_input;
        ui::clipboard* m_clipboard;
        std::unique_ptr<ui::text_field> m_field;
        strings_cell m_at;
        std::string m_original;
        field_commit m_commit;   // Enter・Tab・外を押すと決める
    };
}
