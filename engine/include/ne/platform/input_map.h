#pragma once

// 入力の割り当て(アクション)。「menu」「move」のような名前に、キー・マウス・ゲームパッドを割り当て、ゲームは名前で聞く。
//
//   platform::input_actions actions;
//   actions.set_bindings( platform::parse_input_map( text, "game.ninput" ).bindings );   // ファイル(.ninput)から
//   actions.bind( "jump", "pad.a" );                                                     // コードから(1 行と同じ書き方)
//   actions.update( input, gamepads );    // 毎フレーム
//   if( actions.pressed( "jump" ) ) …     // 押した・離した・押している
//   glm::vec2 move = actions.axis2( "move" );
//
// ファイル(.ninput)は 1 行に 1 つの割り当て: <アクション> <入力> [<修飾> ...]。# から行の終わりはコメント。
//   入力: key.<名前>(a〜z、digit_0〜9、f1〜f12、space、enter、escape、tab、shift、control、alt、backspace、left・right・up・down、
//         page_up・page_down・home・end、delete)、mouse.left・right・middle(ボタン)、mouse.delta(移動量。右・下が正)、
//         mouse.wheel(奥が正)、pad.<ボタン>(a・b・x・y・start・back・left_shoulder・right_shoulder・left_thumb・right_thumb・
//         dpad_up・dpad_down・dpad_left・dpad_right)、pad.left_stick・pad.right_stick(右・上が正)、pad.left_trigger・pad.right_trigger(0〜1)
//   修飾: +x・-x・+y・-y(2 軸のどこに足すか。2 つの値の入力ならその成分を使う)、+・-(向き)、scale=<数>(掛ける)
//
// 決まり:
// - 押している: どれかのボタンが押されているか、軸の入力の大きさが 0.5 以上。pressed() / released() は前のフレームと比べる
//   (ボタンをこのフレームの中で押して離しても pressed() は true)
// - axis() / axis2(): 割り当てを足す。キー・ボタン・スティック・トリガーの分は -1〜1(2 軸は長さ 1 まで。斜めが速くならない)に収め、
//   マウス(移動量・ホイール)の分はそのまま足す(収めると速く動かせない)
// - 1 つの値の入力(キー・トリガー・ホイール)を axis2() で使うなら +x などを書く(書かなければ x に足す)。
//   2 つの値の入力(スティック・マウスの移動量)を axis() で使うなら +x・+y で成分を選ぶ(書かなければ x)
// - ゲームパッドは既定で全部を合わせる。set_gamepad( 番号 ) で 1 台だけにできる
// - 知らないアクションを聞いたら、押していない・0

#include "ne/core/types.h"
#include "ne/platform/input.h"

#include <glm/glm.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::platform
{
    enum class input_kind : u8
    {
        key,
        mouse_button,
        mouse_delta,
        mouse_wheel,
        pad_button,
        pad_left_stick,
        pad_right_stick,
        pad_left_trigger,
        pad_right_trigger,
    };

    struct input_binding
    {
        std::string action;
        input_kind kind = input_kind::key;
        u16 code = 0;          // key・mouse_button・gamepad_button の値
        int component = -1;    // 2 軸の値のどちらを使うか(0 は x、1 は y、-1 は書いていない)
        float sign = 1.0f;
        float scale = 1.0f;
        u32 line = 0;
    };

    struct input_map_parse_result
    {
        std::vector<input_binding> bindings;
        u32 errors = 0;
        std::vector<std::string> messages;   // 読めなかった行の「ファイル名:行: 理由」(ログにも出す)
    };

    input_map_parse_result parse_input_map( std::string_view text, std::string_view file_name = "<input>" );

    // 入力の名前("key.w"・"pad.left_stick" など。修飾は含まない)。知らないものは空
    std::string input_source_name( input_kind kind, u16 code = 0 );
    // 1 行の入力と修飾の書き方("key.w +y scale=2")。読み直すと同じ割り当てになる
    std::string format_input_binding( const input_binding& binding );
    // このフレームに押した(倒した・引いた)入力の 1 つ(エディタの「押して割り当てる」)。キー → マウスのボタン → ゲームパッドの順。
    // スティックとトリガーは 0.5 以上で。無ければ nullopt
    std::optional<input_binding> first_pressed_input( const input_state& input, std::span<const gamepad_state> gamepads );

    class input_actions
    {
    public:
        void set_bindings( std::vector<input_binding> list );   // 割り当てを置き換える(前のフレームの押している状態は、アクションの名前で引き継ぐ)
        // 1 行と同じ書き方で足す("key.w +y" など)。読めなければ false(ログに出す)
        bool bind( std::string_view action, std::string_view source );
        std::span<const input_binding> bindings() const noexcept { return m_bindings; }
        void set_gamepad( std::optional<u32> index ) noexcept { m_gamepad = index; }

        void update( const input_state& input, std::span<const gamepad_state> gamepads );

        bool down( std::string_view action ) const noexcept;
        bool pressed( std::string_view action ) const noexcept;
        bool released( std::string_view action ) const noexcept;
        float axis( std::string_view action ) const noexcept;
        glm::vec2 axis2( std::string_view action ) const noexcept;

    private:
        struct state
        {
            std::string action;
            bool down = false;
            bool was_down = false;
            bool pressed = false;
            float axis = 0.0f;
            glm::vec2 axis2 = glm::vec2( 0.0f );
        };

        const state* find( std::string_view action ) const noexcept;
        void rebuild_states();

        std::vector<input_binding> m_bindings;
        std::vector<state> m_states;
        std::optional<u32> m_gamepad;
    };
}
