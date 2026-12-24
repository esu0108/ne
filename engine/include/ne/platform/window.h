#pragma once

// Win32 のウィンドウ(platform::window): 作成、大きさ・最小化・閉じる要求、入力、タイトルバー。

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/platform/title_bar.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace ne::platform
{
    struct window_desc
    {
        std::string_view title = "ne";   // UTF-8
        u32 width = 1280;                // クライアント領域の幅(DPI によらない論理ピクセル)
        u32 height = 720;                // クライアント領域の高さ(DPI によらない論理ピクセル)
        bool resizable = true;
        // タイトルバーを自分で描く(標準のタイトルバーと上の枠を消し、クライアント領域を上端まで広げる。
        // 左右と下の縁、影、角の丸みは Windows のまま)。帯の当たり判定は set_title_bar_layout() で渡す
        bool custom_title_bar = false;
        // 全画面で作る(set_fullscreen()。width と height は、全画面をやめたときの大きさ)
        bool fullscreen = false;
        // 所有者のウィンドウ(HWND。native_handle())。あれば持ち物になる: 所有者より手前に出て、所有者を最小化すると一緒に隠れ、
        // タスクバーには出ない(ツールウィンドウ。app::sub_windows)
        void* owner = nullptr;
        // false なら作っても出さない(show() で出す)。最初の絵を Present してから出すと、作った直後の白い画面が見えない
        bool visible = true;
        // エクスプローラーからファイルを落とせる(input_state::file_drops。エディタ)
        bool accept_files = false;
    };

    // Win32 ウィンドウ。メインスレッドで作成・破棄し、メッセージもメインスレッドで処理する。
    // GWLP_USERDATA に自身のポインタを保持するので、コピーもムーブもできない。
    //
    // 状態の取得(サイズ、最小化、閉じる要求、リサイズ・再描画の通知)、read_input() と set_title() は、
    // どのスレッドからでもよい(ゲームスレッドや描画スレッドがメインスレッドを待たずに読めるようにする)。
    // 文字の入力の位置(クライアント領域の物理ピクセル。キャレットの四角)
    struct text_input_area
    {
        i32 x = 0;
        i32 y = 0;
        i32 width = 0;
        i32 height = 0;
        friend bool operator==( const text_input_area&, const text_input_area& ) = default;
    };

    class window final : non_copyable
    {
    public:
        static result<std::unique_ptr<window>> create( const window_desc& desc );
        ~window();

        void* native_handle() const noexcept { return m_hwnd; }   // Win32 のウィンドウのハンドル(HWND)

        // クライアント領域のサイズ(物理ピクセル)。幅と高さは同じ時点の値の組で読める
        struct size
        {
            u32 width = 0;
            u32 height = 0;
        };
        size client_size() const noexcept
        {
            const u64 packed = m_size.load( std::memory_order_acquire );
            return { static_cast<u32>( packed >> 32 ), static_cast<u32>( packed ) };
        }
        u32 width() const noexcept { return client_size().width; }
        u32 height() const noexcept { return client_size().height; }
        float dpi_scale() const noexcept { return static_cast<float>( m_dpi.load( std::memory_order_relaxed ) ) / 96.0f; }

        bool minimized() const noexcept { return m_minimized.load( std::memory_order_acquire ); }
        bool visible() const noexcept { return m_visible.load( std::memory_order_acquire ); }   // 表示している(show() したか、作ったときに出した)
        bool maximized() const noexcept { return m_maximized.load( std::memory_order_acquire ); }
        bool active() const noexcept { return m_active.load( std::memory_order_acquire ); }   // アクティブ(前面で、入力を受け取っている)
        bool close_requested() const noexcept { return m_close_requested.load( std::memory_order_acquire ); }

        // 前回の呼び出し以降にサイズが変わったら true を返し、状態をクリアする
        bool consume_resize() noexcept { return m_resized.exchange( false, std::memory_order_acq_rel ); }

        // 再描画が必要なら true を返し、状態をクリアする
        bool consume_redraw() noexcept { return m_redraw_requested.exchange( false, std::memory_order_acq_rel ); }

        // 前回の呼び出しからのキーボードとマウスの入力(ne/platform/input.h)。マウスの移動量は Raw Input の値、
        // カーソルの位置はクライアント領域の物理ピクセル。ボタンを押している間はマウスをキャプチャするので、
        // ドラッグがウィンドウの外へ出ても続く
        input_state read_input() { return m_input.read(); }
        // 前の read_input() の後に入力か、大きさの変化・閉じる要求・再描画の要求があるまで(最大 timeout)待つ。あれば true。
        // 描かないフレームが続く間(app::run())、ゲームスレッドを眠らせる
        bool wait_for_events( std::chrono::milliseconds timeout ) { return m_input.wait( timeout ); }

        // カーソルの形(クライアント領域の上にあるとき)。どのスレッドからでもよい(メインスレッドへ送って反映する)
        void set_cursor( cursor_shape shape );
        cursor_shape cursor() const noexcept { return m_cursor.load( std::memory_order_relaxed ); }

        // 文字の入力(IME)。enabled の間だけ IME を使えるようにし(既定は無効。ゲームの操作で IME のウィンドウが出ないように)、
        // 変換の候補ウィンドウを area(キャレット)の近くに出す。変換中の文字列は自分で描く(input_state::composition)。
        // どのスレッドからでもよい(変わったときだけメインスレッドへ送る)
        void set_text_input( bool enabled, const text_input_area& area = {} );
        // IME の変換中の文字列を捨てる。変換中のままフォーカスがほかの入力フィールドへ移ったときに呼ぶ
        // (text_field::committed_composition()。元のフィールドに確定済みなので、IME に残ったものを次のフィールドに入れない)。
        // 次の read_input() からは変換中の文字列が無い。どのスレッドからでもよい
        void cancel_composition();

        // 再描画を求め、メッセージを待って眠っているメインスレッドを起こす(どのスレッドからでもよい。
        // ゲームパッドの状態が変わったときなど、ウィンドウのメッセージ以外のイベントで使う)
        void wake();
        // このウィンドウの入力で other の wait_for_events() も起こす(ツールウィンドウ。other はこちらより長く生きること)
        void forward_wake_to( window& other ) noexcept { m_input.forward_wake( &other.m_input ); }

        // UTF-8。メインスレッド以外から呼んだ場合は、メインスレッドへ送って非同期に反映する
        // (SetWindowText はウィンドウのスレッドの応答を待つため、描画スレッドから直接呼ぶとデッドロックしうる)
        void set_title( std::string_view title );

        // 全画面: 枠を消して、今いるモニターいっぱいに広げる(枠の無いウィンドウ。モニターの解像度は変えず、ほかのウィンドウへすぐ移れる)。
        // やめると、前の位置と大きさ(最大化していたならその状態)に戻る。どのスレッドからでもよい。クライアント領域の大きさは
        // 少し後に変わる(consume_resize())
        void set_fullscreen( bool enabled );
        bool fullscreen() const noexcept { return m_fullscreen.load( std::memory_order_acquire ); }   // 最後に求めた状態

        // --- タイトルバーを自分で描く(platform/title_bar.h) ---
        // 実行中に切り替えてよい(クライアント領域の大きさが変わる)。どのスレッドからでもよい
        void set_custom_title_bar( bool enabled );
        bool custom_title_bar() const noexcept { return m_custom_title_bar.load( std::memory_order_acquire ); }
        // 帯の当たり判定(UI を並べた後に毎フレーム渡してよい。変わったときだけコピーする)。メインスレッドは WM_NCHITTEST で
        // コピーしたものを読む(ほかのスレッドを待たない)。まだ渡していなければ、上端の標準のタイトルバーの高さを帯とみなす
        void set_title_bar_layout( const title_bar_layout& layout );
        // 最小化する(この下のボタンの操作は、どのスレッドから呼んでもよい)
        void minimize();
        void toggle_maximize();   // 最大化と、元の大きさに戻すを切り替える
        void bring_to_front();    // 最小化していれば戻し、前面に出す
        void show();              // window_desc::visible が false で作ったものを出す(出ていれば何もしない)
        void request_close();     // close_requested() を true にする(×と同じ)
        void clear_close_request();   // close_requested() を false に戻す(app::run() が、アプリが閉じないと答えたとき)

        // ウィンドウプロシージャから呼ばれる(内部用)
        std::intptr_t handle_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );

    private:
        window();
        // handle_message() が種類ごとに振り分ける。値を返さなければ DefWindowProc に渡す
        using message_result = std::optional<std::intptr_t>;
        message_result handle_window_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        message_result handle_title_bar_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        message_result calculate_client_area( std::uintptr_t wparam, std::intptr_t lparam );
        message_result handle_maximize_button_pointer( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        message_result handle_keyboard_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        message_result handle_ime_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        message_result handle_mouse_message( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        void handle_mouse_button( u32 message, std::uintptr_t wparam, std::intptr_t lparam );
        void apply_cursor_shape();
        void handle_raw_input( std::intptr_t lparam );
        void character_typed( wchar_t unit );
        void apply_text_input();

        void update_double_click();   // OS のダブルクリックの設定を入力に入れる
        void update_client_size();
        void apply_frame_change();
        void apply_fullscreen();
        void cover_monitor();   // 今いるモニターいっぱいに広げる(メインスレッド)
        i32 top_resize_border() const noexcept;   // 上の縁の太さ(物理ピクセル。最大化中は 0)
        title_bar_hit hit_test_title_bar( i32 x, i32 y );   // クライアント領域の点(メインスレッド)
        bool cursor_in_client_or_maximize_button();

        void* m_hwnd = nullptr;
        u32 m_thread_id = 0;                    // ウィンドウを作ったスレッド
        std::atomic<u64> m_size = 0;            // 幅 << 32 | 高さ
        std::atomic<u32> m_dpi = 96;
        std::atomic<bool> m_minimized = false;
        std::atomic<bool> m_visible = false;
        std::atomic<bool> m_maximized = false;
        std::atomic<bool> m_active = false;
        std::atomic<bool> m_custom_title_bar = false;
        bool m_frame_custom = false;              // 枠に反映した状態(メインスレッドだけが使う)
        std::atomic<bool> m_fullscreen = false;   // 求められている状態
        // 全画面にする前の枠と位置(全画面の間だけある。メインスレッドだけが使う)
        struct windowed_state;
        std::unique_ptr<windowed_state> m_windowed;
        bool m_tracking_leave_nonclient = false;  // WM_NCMOUSELEAVE を待っている(メインスレッド)
        std::mutex m_title_bar_mutex;
        title_bar_layout m_title_bar;
        bool m_title_bar_set = false;
        std::atomic<bool> m_close_requested = false;
        std::atomic<bool> m_resized = false;
        std::atomic<bool> m_redraw_requested = true;   // 最初の1回は必ず描画する

        input_accumulator m_input;
        std::atomic<cursor_shape> m_cursor = cursor_shape::arrow;
        bool m_tracking_leave = false;   // WM_MOUSELEAVE を待っている(メインスレッドだけが使う)

        std::mutex m_text_input_mutex;
        bool m_text_input_enabled = false;    // 求められている状態(m_text_input_mutex)
        text_input_area m_text_input_area;
        bool m_text_input_posted = false;
        bool m_ime_enabled = false;           // 今の状態(メインスレッドだけが使う)
        u16 m_high_surrogate = 0;             // WM_CHAR のサロゲートペアの前半(メインスレッド)

        std::mutex m_title_mutex;
        std::string m_pending_title;   // 他のスレッドから送られたタイトル
    };
}
