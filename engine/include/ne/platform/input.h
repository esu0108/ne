#pragma once

// キーボード・マウス・ゲームパッドの入力(OS に依存しない部分)。
//
// ウィンドウ(メインスレッド)がメッセージから input_accumulator に書き込み、ゲームスレッドがフレームの初めに
// read() で input_state として取り出す。押しているキーとボタンは取り出しても残り、押した瞬間・移動量・ホイール・
// ボタンのイベントの並びは取り出すたびに空に戻る(前回の read() からの分)。
//
// ゲームパッドは platform::gamepad_service(ne/platform/gamepad.h)が読み、gamepad_accumulator に書き込む。
//
// 文字の入力(ui::text_field が使う)は、押し続けたときの繰り返しも含めたキーと、入力した文字(IME で確定した文字列を含む)を
// 起きた順に text_events に並べる。IME で変換中の文字列は composition(今の状態)。
//
// エクスプローラーから落としたファイル(window_desc::accept_files のウィンドウだけ)は file_drops(前回の read() からの分)。

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <array>
#include <bitset>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace ne::platform
{
    // キー。値は Win32 の仮想キーコードと同じ(文字と数字は ASCII の大文字・数字)
    enum class key : u8
    {
        backspace = 0x08,
        tab = 0x09,
        enter = 0x0D,
        shift = 0x10,
        control = 0x11,
        alt = 0x12,
        escape = 0x1B,
        space = 0x20,
        page_up = 0x21,
        page_down = 0x22,
        end = 0x23,
        home = 0x24,
        left = 0x25,
        up = 0x26,
        right = 0x27,
        down = 0x28,
        delete_key = 0x2E,
        apps = 0x5D,   // アプリケーションキー(右クリックのメニュー)
        digit_0 = '0', digit_1, digit_2, digit_3, digit_4, digit_5, digit_6, digit_7, digit_8, digit_9,
        a = 'A', b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, t, u, v, w, x, y, z,
        f1 = 0x70, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12,
    };

    enum class mouse_button : u8
    {
        left,
        right,
        middle,
    };

    // マウスのカーソルの形(window::set_cursor())
    enum class cursor_shape : u8
    {
        arrow,
        hand,               // 手(押せるもの)
        text,               // I ビーム(文字の入力)
        move,
        resize_horizontal,
        resize_vertical,
        resize_diagonal,        // 斜めの両矢印: 左上と右下(ウィンドウの右下の角)
        resize_antidiagonal,    // 斜めの両矢印: 右上と左下
        not_allowed,
        hidden,
    };

    inline constexpr u32 key_count = 256;
    inline constexpr u32 mouse_button_count = 3;

    // ボタンを押した・離したイベント(起きた順。位置はそのときのカーソル)。
    // 速いクリックでも、押した位置と離した位置を取り違えないように並べて渡す
    struct pointer_event
    {
        mouse_button button = mouse_button::left;
        bool down = false;
        glm::vec2 position = glm::vec2( 0.0f );
    };

    // 文字の入力のイベント(起きた順)
    struct text_event
    {
        enum class kind : u8
        {
            text,   // 入力した文字(UTF-8。制御文字は含まない。IME で確定した文字列はまとめて1つ)
            key,    // キーを押した(押し続けたときの繰り返しも 1 回ずつ)
        };
        kind type = kind::text;
        key pressed_key = key::backspace;   // key のとき(仮想キーコード。key に名前の無いものもある)
        bool shift = false;
        bool control = false;
        bool alt = false;   // Alt を押していた(メニューバーのアクセスキーに使う)
        std::string text;
    };

    // エクスプローラーから落としたファイルとフォルダ(1 回のドロップ)
    struct file_drop
    {
        std::vector<std::filesystem::path> paths;
        glm::vec2 position = glm::vec2( 0.0f );   // 落とした所(ウィンドウの内側の物理ピクセル)
    };

    // IME で変換中の文字列(UTF-8)。位置はバイト
    struct ime_composition
    {
        std::string text;
        u32 caret = 0;          // 変換中の文字列の中のキャレットの位置(バイト)
        u32 target_begin = 0;   // 変換の対象の文節の始まり(バイト。太い下線を引く範囲)
        u32 target_end = 0;

        bool active() const noexcept { return !text.empty(); }
        friend bool operator==( const ime_composition&, const ime_composition& ) = default;
    };

    struct input_state
    {
        std::bitset<key_count> keys_down;
        std::bitset<key_count> keys_pressed;   // 前回の read() から押されたキー
        std::bitset<mouse_button_count> buttons_down;
        std::bitset<mouse_button_count> buttons_pressed;
        glm::vec2 mouse_delta = glm::vec2( 0.0f );   // マウスの移動量(Raw Input のカウント。右・下が正)
        float wheel = 0.0f;                          // 縦のホイールの回転(ノッチ。奥へ回すと正)
        float wheel_horizontal = 0.0f;               // 横のホイールの回転(ノッチ。右が正)
        glm::vec2 cursor = glm::vec2( -1.0f );       // カーソルの位置(ウィンドウの内側の物理ピクセル。左上が原点)
        bool cursor_inside = false;                  // カーソルがウィンドウの内側にあるか(押している間は外でも true)
        std::vector<pointer_event> pointer_events;   // 前回の read() からのマウスのボタンのイベント(起きた順)
        std::vector<text_event> text_events;         // 前回の read() からの文字の入力(起きた順)
        std::vector<file_drop> file_drops;           // 前回の read() からのファイルのドロップ
        ime_composition composition;                  // 今の IME の変換中の文字列(変換していなければ空)
        // ダブルクリック: 2 回目を押すまでの時間と、1 回目との位置の差(縦横それぞれ。物理ピクセル)の上限。
        // ウィンドウが OS の設定(GetDoubleClickTime、SM_CXDOUBLECLK の半分)を入れる。既定は Windows の既定と同じ
        float double_click_time = 0.5f;
        float double_click_distance = 2.0f;

        bool down( key k ) const noexcept { return keys_down[ static_cast<u8>( k ) ]; }
        bool pressed( key k ) const noexcept { return keys_pressed[ static_cast<u8>( k ) ]; }
        bool down( mouse_button b ) const noexcept { return buttons_down[ static_cast<u8>( b ) ]; }
        bool pressed( mouse_button b ) const noexcept { return buttons_pressed[ static_cast<u8>( b ) ]; }
    };

    // 入力を積み上げる。書き込み(メインスレッド)と read()(ほかのスレッド)を同時に呼んでよい
    class input_accumulator final : non_copyable
    {
    public:
        void key_changed( u8 virtual_key, bool is_down );
        void button_changed( mouse_button button, bool is_down );                          // マウスのボタンが押された・離された(位置は今のカーソル)
        void button_changed( mouse_button button, bool is_down, glm::vec2 position );
        void mouse_moved( glm::vec2 delta );
        void wheel_rotated( float notches );
        void wheel_rotated_horizontal( float notches );
        void cursor_moved( glm::vec2 position );
        void cursor_left();   // カーソルがウィンドウの外へ出た(ボタンを押していないとき)

        // 文字の入力
        void text_typed( std::string_view utf8 );                       // 入力した文字・確定した文字列
        void key_typed( u8 virtual_key, bool shift, bool control, bool alt = false );   // キーを押した(押し続けたときの繰り返しも)
        void composition_changed( const ime_composition& composition ); // IME の変換中の文字列が変わった(空なら変換が終わった)
        void set_double_click( float seconds, float distance );        // ダブルクリックとみなす時間と位置の差を設定する(OS の設定)
        void files_dropped( file_drop drop );                           // エクスプローラーからファイルを落とした

        // フォーカスを失ったとき: 押しているキーとボタンを離したことにする(離した通知が来ないため)
        void release_all();

        // マウスのキャプチャを失ったとき: ボタンだけを離したことにする
        void release_buttons();

        // 前回からの入力を取り出す
        input_state read();

        // 入力の無いイベント(大きさの変化・閉じる要求など)で、wait() している所を起こす
        void wake();
        // 前の read() の後に入力か wake() があるまで(最大 timeout)待つ。あれば true(待たずに返ることもある)
        bool wait( std::chrono::milliseconds timeout );
        // 入力か wake() があったら other も起こす(ツールウィンドウの入力で、メインのウィンドウを wait() しているゲームスレッドを起こす)。
        // other はこちらより長く生きること
        void forward_wake( input_accumulator* other ) noexcept { m_forward.store( other, std::memory_order_release ); }

    private:
        void release_buttons_locked();
        void touched();   // m_mutex を持って呼ぶ
        std::atomic<input_accumulator*> m_forward = nullptr;

        std::mutex m_mutex;
        std::condition_variable m_changed;
        u64 m_events = 0;        // 書き込みと wake() の数
        u64 m_read_events = 0;   // 前の read() のときの m_events
        input_state m_state;
    };

    // --- ゲームパッド ---

    inline constexpr u32 max_gamepads = 4;

    // ボタン(値は XInput と同じビット)
    enum class gamepad_button : u16
    {
        dpad_up = 0x0001,
        dpad_down = 0x0002,
        dpad_left = 0x0004,
        dpad_right = 0x0008,
        start = 0x0010,
        back = 0x0020,
        left_thumb = 0x0040,
        right_thumb = 0x0080,
        left_shoulder = 0x0100,
        right_shoulder = 0x0200,
        a = 0x1000,
        b = 0x2000,
        x = 0x4000,
        y = 0x8000,
    };

    // ある時点の状態(遊びを除いて 0〜1 にそろえた値)。スティックは右・上が正
    struct gamepad_reading
    {
        bool connected = false;
        u16 buttons = 0;
        glm::vec2 left_stick = glm::vec2( 0.0f );
        glm::vec2 right_stick = glm::vec2( 0.0f );
        float left_trigger = 0.0f;
        float right_trigger = 0.0f;
    };

    struct gamepad_state : gamepad_reading
    {
        u16 pressed_buttons = 0;    // 前回の read() から押されたボタンのビット
        u16 released_buttons = 0;   // 前回の read() から離されたボタンのビット

        bool down( gamepad_button b ) const noexcept { return ( buttons & static_cast<u16>( b ) ) != 0; }
        bool pressed( gamepad_button b ) const noexcept { return ( pressed_buttons & static_cast<u16>( b ) ) != 0; }
        bool released( gamepad_button b ) const noexcept { return ( released_buttons & static_cast<u16>( b ) ) != 0; }
    };

    using gamepad_states = std::array<gamepad_state, max_gamepads>;

    // ゲームパッドの状態を積み上げる。書き込み(読み取り用のスレッド)と read()(ゲームスレッド)を同時に呼んでよい
    class gamepad_accumulator final : non_copyable
    {
    public:
        void set( u32 index, const gamepad_reading& reading );
        gamepad_states read();

    private:
        std::mutex m_mutex;
        gamepad_states m_state;
    };

    // スティックの遊び: 長さが deadzone 以下なら 0、それより外は 0〜1 に引き伸ばす(向きは保つ)
    glm::vec2 apply_stick_deadzone( glm::vec2 raw, float deadzone ) noexcept;
    // トリガーの遊び: threshold 以下なら 0、それより上は 0〜1 に引き伸ばす
    float apply_trigger_threshold( float raw, float threshold ) noexcept;
}
