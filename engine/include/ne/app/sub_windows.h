#pragma once

// ツールウィンドウ(サブウィンドウ。OS のウィンドウ)。メインのウィンドウとは別に開き、UI だけを描く(エディタの「描画パスの詳細」など)。
//
//   app::sub_windows& windows = rt.windows();
//   const app::window_id id = windows.open( { .title = "描画パスの詳細", .width = 1400, .height = 600 } );   // ゲームスレッド
//   // 毎フレーム(ゲームスレッド)
//   if( platform::window* w = windows.find( id ) )
//   {
//       const platform::input_state input = w->read_input();   // 入力・大きさ・DPI・閉じる要求はウィンドウから読む
//       ...
//       frame.packet.windows.push_back( { .id = id, .ui = &list, .changed = dirty } );
//   }
//   windows.close( id );
//
// - スレッド: open() / close() / find() / is_open() はゲームスレッドから(ロックを取るので、どのスレッドでもよい)。
//   ウィンドウはメインスレッドが app::run() のメッセージの処理の合間に作り・壊す。スワップチェーンと描くツールは描画スレッドが持つ
// - 作る: open() の後、メインスレッドが次に起きたときに作る(数フレーム後に find() で見つかる)。メインのウィンドウの持ち物にする
//   (メインを最小化すると隠れ、メインより手前に出る)。作れなければログに出して閉じたことにする
// - 描く: frame_packet::windows に入れたフレームのうち、changed か、大きさの変化・再描画の要求があったときだけ描く。
//   SDR・垂直同期なし(メインのスワップチェーンの待ちと重ねない)。背景色で塗り、UI を重ねる(app::ui_pipeline。
//   ne.background・ne.output・ne.ui・ne.compose を登録しておく)
// - 閉じる: close() の後、描画スレッドが GPU を待ってスワップチェーンを捨て、メインスレッドがウィンドウを壊す。
//   OS の閉じるボタンは platform::window::close_requested() を立てるだけ(閉じるかはアプリが決めて close() する)
// - find() が返すウィンドウは、そのフレームの間だけ使う(close() の後は返さない)

#include "ne/core/types.h"
#include "ne/platform/window.h"

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace ne::rhi
{
    class command_context;
    class device;
}

namespace ne::render
{
    class feature_registry;
}

namespace ne::ui
{
    class draw_list;
}

namespace ne::app
{
    using window_id = u32;
    inline constexpr window_id no_window = 0;

    // ゲームスレッドから描画スレッドへ渡す、サブウィンドウの 1 フレーム(frame_packet::windows)
    struct window_frame
    {
        window_id id = no_window;
        const ui::draw_list* ui = nullptr;   // 物理ピクセル。描き終わるまで書き換えない(frame_packet の決まりと同じ)
        std::array<float, 4> background = { 0.11f, 0.12f, 0.14f, 1.0f };
        bool changed = true;                 // false なら、大きさの変化・再描画の要求が無い限り描かない
    };

    class sub_windows final : non_copyable
    {
    public:
        sub_windows();
        ~sub_windows();

        // サブウィンドウを開くよう頼む(ゲームスレッドから呼ぶ。作るのはメインスレッドで、数フレーム後)
        window_id open( const platform::window_desc& desc );
        void close( window_id id );
        platform::window* find( window_id id ) noexcept;   // サブウィンドウ(作り終えていない・閉じたなら nullptr。そのフレームの間だけ使う)
        bool is_open( window_id id ) const noexcept;       // open() して close() していない(まだ作っていなくても)

        // --- app::run() が呼ぶ ---
        // メインスレッド: 頼まれたウィンドウを作り(main の持ち物にし、入力で main の待ちも起こす)、片付け終えたものを壊す。
        // 作る・壊すものがあれば true
        bool update_main( platform::window& main );
        // 描画スレッド(フレームの外): 閉じるものの GPU を待って片付け、描くものの準備(スワップチェーン・大きさ)。描くものがあれば true
        bool prepare( rhi::device& device, const render::feature_registry& registry, const std::filesystem::path& shaders,
                      std::span<const window_frame> frames );
        // 描画スレッド(device の begin_frame() と end_frame() の間): prepare() で決めたものを描く
        void draw( rhi::command_context& commands );
        // 描画スレッド(終わるとき。GPU は待ってある): スワップチェーンと描くツールを捨てる
        void release_rendering();
        // メインスレッドを起こす(片付け終えたものを壊すため)。app::run() が入れる
        void set_waker( std::function<void()> wake ) { m_wake = std::move( wake ); }

    private:
        struct entry;
        entry* find_entry( window_id id ) const noexcept;

        mutable std::mutex m_mutex;
        std::vector<std::unique_ptr<entry>> m_entries;
        window_id m_next = 1;
        std::vector<entry*> m_drawing;   // 描画スレッド: prepare() が決めた、このフレームに描くもの
        std::function<void()> m_wake;
    };
}
