#pragma once

// app::input_focus: 1 フレームに、どの UI がポインタとキーボードを使うかを決め、残りの入力をゲームに渡す。
//
// app::run() が frame_context::focus に渡す。update() の前に空にし、late_update() の後にウィンドウへ反映する。
// アプリは入力を受ける UI を、上(手前)のものから順に add() する:
//
//   m_gui.begin_frame( frame.input, dt );
//   frame.focus.add( m_gui );                                   // 画面の UI
//   m_world.process( ..., frame.focus.pointer_free() );         // 画面の UI の上ではポインタを渡さない
//   frame.focus.add( m_world );                                 // 3D 空間の UI
//   if( frame.focus.keyboard_free() && frame.input.pressed( key::f1 ) ) { ... }   // ホットキー
//   update_fly_cameras( registry, fly_camera_input_from( frame.focus.game_input() ), dt );
//
// - ポインタとキーボード(と、レイヤーが wants_gamepad() を持てばゲームパッド)は、add() したときに欲しがっていた最初のレイヤーが取る
//   (後のレイヤーは取れない)。ゲームの操作は game_input()・game_gamepads() で読む。
// - 反映(apply): カーソルはポインタを取ったレイヤーの形(無ければ矢印)、IME はキーボードを取ったレイヤーのキャレットの近く
//   (無ければ IME を使わない)。どれかのレイヤーが変換中の文字列を確定していれば、変換中の文字列を捨てる。
//   ウィンドウには変わったときだけ送る。apply() の時点でレイヤーの値を読むので、レイヤーは end_frame() / update() まで済ませておく。
//   一度も add() しないアプリには何もしない(カーソルと IME を自分で決めてよい)。
// - レイヤーは input_layer を満たす型(ui::immediate、ui::world_ui、画面の UI の ui::interaction、editor::gizmo)。apply() まで生きていること
//   (一時オブジェクトを渡さない。add() はレイヤーの場所を覚え、apply() で読む)。

#include "ne/platform/input.h"
#include "ne/platform/window.h"
#include "ne/ui/draw_list.h"   // ui::rect

#include <concepts>
#include <optional>
#include <span>
#include <vector>

namespace ne::app
{
    // 入力を受ける UI のレイヤー
    template <class T>
    concept input_layer = requires( const T& layer ) {
        { layer.wants_pointer() } -> std::convertible_to<bool>;           // ポインタが上にあるか、押している
        { layer.wants_keyboard() } -> std::convertible_to<bool>;          // 入力フィールドにフォーカスがある(など)
        { layer.cursor() } -> std::convertible_to<platform::cursor_shape>;
        { layer.text_input_area() } -> std::convertible_to<std::optional<ui::rect>>;   // IME の候補ウィンドウを出す位置(物理ピクセル)
        { layer.committed_composition() } -> std::convertible_to<bool>;   // 変換中の文字列をフィールドに確定した
    };

    class input_focus
    {
    public:
        // app::run() が update() の前に呼ぶ(gamepads はそのフレームのゲームパッド)
        void begin_frame( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads = {} );

        // レイヤーが wants_gamepad() を持っていれば、true のときゲームパッドも取る(UI の項目を十字キーで選んでいる間など)
        template <input_layer T>
        void add( const T& layer )
        {
            bool gamepad = false;
            if constexpr( requires { { layer.wants_gamepad() } -> std::convertible_to<bool>; } )
            {
                gamepad = layer.wants_gamepad();
            }
            add( layer_ref{ &layer,
                            []( const void* p ) { return static_cast<const T*>( p )->cursor(); },
                            []( const void* p ) -> std::optional<ui::rect> { return static_cast<const T*>( p )->text_input_area(); },
                            []( const void* p ) { return static_cast<bool>( static_cast<const T*>( p )->committed_composition() ); } },
                 layer.wants_pointer(), layer.wants_keyboard(), gamepad );
        }
        // 一時オブジェクトは渡せない(apply() のときには消えている)
        template <input_layer T>
        void add( const T&& layer ) = delete;

        bool pointer_free() const noexcept { return m_pointer_owner < 0; }
        bool keyboard_free() const noexcept { return m_keyboard_owner < 0; }
        bool gamepad_free() const noexcept { return m_gamepad_owner < 0; }

        // UI が使った分を消した入力。ポインタを取られていればボタン・移動量・ホイール・ボタンのイベントを、
        // キーボードを取られていればキー・文字の入力を消す(カーソルの位置は残す)
        platform::input_state game_input() const;
        // UI が使った分を消したゲームパッド(取られていれば、つながっているかだけを残してボタン・スティック・トリガーを 0 に)
        platform::gamepad_states game_gamepads() const;

        // app::run() が late_update() の後に呼ぶ
        void apply( platform::window& window );

    private:
        struct layer_ref
        {
            const void* object = nullptr;
            platform::cursor_shape ( *cursor )( const void* ) = nullptr;
            std::optional<ui::rect> ( *text_input_area )( const void* ) = nullptr;
            bool ( *committed_composition )( const void* ) = nullptr;
        };

        void add( const layer_ref& layer, bool pointer, bool keyboard, bool gamepad );

        const platform::input_state* m_input = nullptr;
        platform::gamepad_states m_gamepads{};
        std::vector<layer_ref> m_layers;
        int m_pointer_owner = -1;    // m_layers の番号
        int m_keyboard_owner = -1;
        int m_gamepad_owner = -1;

        // ウィンドウに送った値
        std::optional<platform::cursor_shape> m_sent_cursor;
        std::optional<std::optional<platform::text_input_area>> m_sent_text_input;
    };
}
