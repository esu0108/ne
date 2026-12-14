#pragma once

// UI のテストの土台: 文字の仕組み・ui_root と、そこに足した 1 つのレイヤー(document と interaction)。画面の大きさは viewport。
// ui_frame() は ui_root の振り分け → interaction → body(レイヤーの入力)→ 並べる、の 1 フレーム。
// エディタのタブ(editor_host_fixture)と、エディタのウィジェット(GPU プロファイラなど)のテストが使う

#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text.h"
#include "ne/ui/ui_root.h"

#include <glm/glm.hpp>

namespace ne::test
{
    struct ui_fixture
    {
        explicit ui_fixture( glm::vec2 size, const ui::interaction_settings& settings = {} );
        virtual ~ui_fixture();
        ui_fixture( const ui_fixture& ) = delete;
        ui_fixture& operator=( const ui_fixture& ) = delete;

        template <class Body>
        void ui_frame( const platform::input_state& raw, float delta_time, Body&& body )
        {
            root.begin_frame( raw, {}, delta_time );
            input.process( root.input( layer ), {}, delta_time );
            body( root.input( layer ) );
            doc.update( viewport, 1.0f, delta_time );
            root.end_frame( viewport, 1.0f );
        }

        // 要素の真ん中(d は doc のほか、メニューなどのポップアップの document)
        static glm::vec2 center( const ui::document& d, ui::node n );
        glm::vec2 center( ui::node n ) const { return center( doc, n ); }

        glm::vec2 viewport;
        ui::text_system text;
        ui::ui_root root{ text };
        ui::document doc{ text };
        ui::interaction input;
        ui::ui_layer layer = ui::no_layer;
    };
}
