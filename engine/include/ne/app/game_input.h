#pragma once

// app::game_input: ゲームの入力の割り当て(.ninput)を読み、毎フレーム UI が取った分を除いた入力からアクションを作る。
//
//   auto input = app::game_input::create( rt );   // ランタイム設定(runtime.nrs)の input の .ninput
//   … 毎フレーム(ゲームの update() の中。画面の UI の process() の後)…
//   m_input->update( frame );                  // frame.focus.game_input()・game_gamepads() から
//   if( m_input->pressed( "menu" ) ) { … }
//   glm::vec2 move = m_input->axis2( "move" );
//
// - 書き方と決まりは ne/platform/input_map.h(platform::input_actions)。actions() でコードから足すこともできる
//   (ファイルを読み直すと、ファイルの割り当てだけになる)
// - エディタからプレイする間は、元のファイルを保存するとすぐ読み直す(app::asset_reloader。実行ファイルでは読み直さない)。
//   書き間違いのある行はログに出して飛ばす
// ゲームスレッドで使う。

#include "ne/app/asset_reloader.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/input_map.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ne::app
{
    inline constexpr std::string_view input_asset_type = "input";   // .ninput(ne_cook の種類)

    class runtime;

    // ランタイム設定(read_runtime_settings)の input が指す .ninput の元のファイルの名前(設定・割り当てが無ければエラー)
    result<std::string> runtime_input_source( const asset::asset_database& database );
    struct frame_context;

    struct game_input_desc
    {
        const asset::asset_database& assets;
        std::string source;                   // .ninput の元のファイルの名前
        asset_reloader* reloader = nullptr;   // 監視に使う asset_reloader(runtime::reloader()。無ければ読み直さない)
    };

    class game_input final : non_copyable
    {
    public:
        static result<std::unique_ptr<game_input>> create( game_input_desc desc );
        static result<std::unique_ptr<game_input>> create( runtime& rt, std::string_view source );   // 元のファイルの名前で
        static result<std::unique_ptr<game_input>> create( runtime& rt );   // ランタイム設定の input で。設定・割り当てが無ければエラー
        game_input( game_input&& ) = delete;
        game_input& operator=( game_input&& ) = delete;

        // 読み直し(変わっていれば)→ UI が取った分を除いた入力からアクションを作る
        void update( frame_context& frame );

        platform::input_actions& actions() noexcept { return m_actions; }
        const platform::input_actions& actions() const noexcept { return m_actions; }
        bool down( std::string_view action ) const noexcept { return m_actions.down( action ); }
        bool pressed( std::string_view action ) const noexcept { return m_actions.pressed( action ); }
        bool released( std::string_view action ) const noexcept { return m_actions.released( action ); }
        float axis( std::string_view action ) const noexcept { return m_actions.axis( action ); }
        glm::vec2 axis2( std::string_view action ) const noexcept { return m_actions.axis2( action ); }
        const std::vector<std::string>& messages() const noexcept { return m_messages; }   // 割り当てのファイルの書き間違い

    private:
        game_input( game_input_desc desc, const asset::asset_entry& entry );
        bool read();   // 読めなければ false(前のまま)

        asset_reloader* m_reloader;
        std::string m_source;
        const asset::asset_entry& m_entry;
        platform::input_actions m_actions;
        std::vector<std::string> m_messages;
        asset_watch m_watch;
        bool m_dirty = false;
    };
}
