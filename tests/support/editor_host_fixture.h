#pragma once

// エディタのタブ(editor_document)のテストの土台: UI のレイヤー(ui_fixture)に、エディタのテキスト・クリップボード・タブの中身(view)と
// タブに渡す document_host、選択を足す。frame() は document_manager と同じ順でタブを 1 フレーム動かす。
// タブごとのテスト(tests/editor/*_document_tests.cpp)が派生して、動かすタブを current_tab() で返す

#include "support/pointer_input.h"
#include "support/ui_fixture.h"
#include "support/ui_input.h"

#include "editor/editor_document.h"
#include "editor/editor_frame.h"
#include "ne/editor/selection.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"

#include <optional>
#include <span>
#include <string_view>

namespace ne::test
{
    struct editor_host_options
    {
        glm::vec2 viewport;
        std::optional<glm::vec2> view_size;          // タブの中身の大きさ(無ければ viewport)
        ui::interaction_settings interaction;
        bool clipboard = true;                       // false ならタブにクリップボードを渡さない
    };

    struct editor_host_fixture : ui_fixture
    {
        explicit editor_host_fixture( const editor_host_options& options );

        // 1 フレーム: UI を進め、editor_frame を作って process_tab() に渡す
        void frame( const platform::input_state& raw = at( glm::vec2( -10.0f ) ), float delta_time = 0.016f );
        // 要素を押す(1 フレーム)
        void click( ui::node n ) { frame( click_at( center( n ) ) ); }
        // 入力フィールドを押して、全部を選んでから打つ(enter なら Enter も)
        void type( ui::text_field& field, std::string_view typed, bool enter = true );

        editor::text_catalog texts;
        fake_clipboard clipboard;
        ui::node view;
        editor::document_host host;
        editor::selection selected;
        // editor_frame に入れるもの(既定は無し)
        const asset::asset_entry* dragging = nullptr;   // アセットのパネルから持ってきているもの
        std::span<const platform::gamepad_state> gamepads;
        const platform::input_state* game_input = nullptr;
        std::span<const platform::gamepad_state> game_gamepads;

    protected:
        // frame() で動かすタブ(まだ開いていなければ nullptr)
        virtual editor::editor_document* current_tab() = 0;
        // タブを動かす。既定は document_manager と同じ順: process・update・元に戻すの区切り
        virtual void process_tab( const editor::editor_frame& f );
    };
}
