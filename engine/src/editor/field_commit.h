#pragma once

// 入力フィールドを「Enter かフィールドの外を押すと決める」ための仕組み(エディタの入力フィールドがフィールドごとに 1 つ持つ)。
// フィールドの process() の後に、毎フレーム 1 回 committed() か left() を呼ぶ(前のフレームのフォーカスと比べる)。
//
//   m_name->process();
//   if( m_name_commit.committed( *m_name, m_name_original ) ) { …直す… }
//
// フィールドを作り直したら reset()(作ってすぐフォーカスを置いたフィールドは reset( true ): 次に外れたら決める)

#include "ne/ui/text_field.h"

#include <string_view>

namespace ne::editor
{
    class field_commit
    {
    public:
        // このフレームでフォーカスが外れた
        bool left( const ui::text_field& field ) noexcept
        {
            const bool out = m_was_focused && !field.focused();
            m_was_focused = field.focused();
            return out;
        }
        // Enter を押したか、フォーカスが外れた
        bool committed( const ui::text_field& field ) noexcept { return left( field ) || field.submitted(); }
        // それで、文字が original と違う
        bool committed( const ui::text_field& field, std::string_view original ) noexcept { return committed( field ) && field.text() != original; }

        void reset( bool focused = false ) noexcept { m_was_focused = focused; }

    private:
        bool m_was_focused = false;
    };
}
