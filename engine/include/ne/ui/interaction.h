#pragma once

// ui::interaction: ui::document への入力(ポインタ、キーボード、ゲームパッド)。
//
// - process() に1フレーム分の入力を渡すと、そのフレームのイベント(ui::event)の一覧を作る。ゲーム側は一覧を読むか、
//   clicked( node ) / hovered( node ) / pressed( node ) などで問い合わせる(コールバックは登録しない。
//   ECS の system や即時型の API から扱いやすくするため)。
// - 問い合わせは、子孫で起きたものも先祖で受け取れる(バブリング。CSS の :hover と同じく、乗っている要素の先祖も hovered)。
// - 当たり判定には、直前の document::update() のレイアウト(画面に見えているもの)を使う。
//   1 フレームの順: input を読む → process() → ゲームがスタイルを変える → document::update() → paint()。
//
// ポインタ: 乗った・離れた、押す・離す、クリック(押した要素の中で離した)、
//   ドラッグ(visual_style::draggable の要素か子孫を押して、一定の距離を動かした。ドラッグになるとクリックにはならない)、
//   キャプチャ(押している間は、外へ出ても押した要素が受け取る)、ホイール(一番近いスクロールできる要素をずらす)。
//   スクロールバー: つまみをドラッグしてずらし、溝を押すと1画面分ずらす(押し続けると、つまみがカーソルに届くまで繰り返す)。乗っている・ドラッグしている間は太く描く
//   (スクロールバーを押しても、下の要素には press / click は届かない)。
// 状態: 乗っている要素と先祖に state_bit::hover、押している要素と先祖に state_bit::pressed、フォーカスの要素に state_bit::focus
//   (キーボード・ゲームパッドで移したなら state_bit::focus_visible も)、フォーカスの要素と先祖に state_bit::focus_within を付ける(スタイルシートの :hover などに使う)。
// フォーカス: visual_style::focusable の要素。Tab / Shift+Tab で要素の順に、矢印キー・十字キー・左スティックで
//   指した方向の一番近い要素に移る(押し続けると繰り返す)。Enter / Space / A で決定(クリックとして届く)、
//   Esc / B で戻る(cancelled())。移った先がスクロールの中なら見える位置までずらす。
// スクロール: 右スティックと PageUp / PageDown で、フォーカスの要素を囲むスクロールする要素をずらす(無ければ、画面で一番大きいもの。
//   選ぶ物の無い長い文章も読める)。端まで来たら、その外側のスクロールする要素をずらす。
// 右クリックのメニュー: 右ボタンで押した要素の上で離すか、Shift+F10・アプリケーションキー(フォーカスのある要素)で
//   event_type::context_menu が届く(context_requested())。メニューは ui::context_menu(ui::ui_root のポップアップのレイヤーに出す)。
// いくつもの UI の間の振り分け(どの UI にポインタ・キーボードを渡すか、ポップアップ)は ui::ui_root。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::ui
{
    enum class input_source : u8
    {
        pointer,
        keyboard,
        gamepad,
    };

    enum class event_type : u8
    {
        pointer_enter,   // ポインタが乗った(target は乗った要素。先祖には届けない)
        pointer_leave,
        press,           // ボタンを押した(左・右・中)
        release,
        click,           // 左ボタンで押して離した、または決定のボタン。target は押した要素(押した位置から遊びの距離より
                         // 動いたなら、押した要素と離した要素の共通の先祖)
        double_click,    // 同じ要素を続けて2回押した(2 回目を押したとき。Windows と同じ。press の後に届く。3 回目は新しい1回目)。
                         // 間隔と位置の差は input_state::double_click_time / double_click_distance(OS の設定)
        drag_start,
        drag,            // ドラッグ中(delta は前のフレームからの移動量。物理ピクセル)
        drag_end,
        focus,           // フォーカスが来た
        blur,            // フォーカスが外れた
        cancel,          // 戻る操作(Esc・B ボタン。target はフォーカスのある要素。無ければ空)
        adjust,          // 値を変える操作(visual_style::adjustable の要素にフォーカスがあるときの左右の方向。押し続けると繰り返す。
                         // delta.x が右なら 1、左なら -1)
        context_menu,    // 右クリックのメニューを出す(右ボタンで押して、ほとんど動かさずに離した要素、または押した要素と離した要素の
                         // 共通の先祖。Shift+F10・アプリケーションキーならフォーカスのある要素で、source が keyboard、position はその左下)
    };

    struct event
    {
        event_type type = event_type::click;
        node target;
        input_source source = input_source::pointer;
        platform::mouse_button button = platform::mouse_button::left;
        glm::vec2 position = glm::vec2( 0.0f );   // ポインタの位置(物理ピクセル)
        glm::vec2 delta = glm::vec2( 0.0f );
        u32 index = 0;   // このフレームのイベントの一覧の中の番号(interaction::handle() に渡すと処理済みにできる)
    };

    struct interaction_settings
    {
        float drag_threshold = 4.0f;        // ドラッグとみなす移動量(論理ピクセル)。これ以内で離せば、要素の外でも押した要素のクリック
        float wheel_step = 48.0f;           // ホイール 1 ノッチでずらす量(論理ピクセル)
        float smooth_scroll_time = 0.08f;   // ホイールとフォーカスの移動によるスクロールを滑らかにする時定数(秒。0 ならすぐにずらす)
        float repeat_delay = 0.35f;         // 方向やスクロールバーの溝を押し続けたときに繰り返し始めるまで(秒)
        float repeat_interval = 0.1f;       // キーを押し続けたときの繰り返しの間隔(秒)
        float stick_threshold = 0.5f;       // 左スティックを方向の入力とみなす倒し具合(0〜1)
        float stick_scroll_speed = 1000.0f; // 右スティックを倒し切ったときにずらす速さ(論理ピクセル/秒)
        bool keyboard_navigation = true;    // 矢印キー・Tab・Enter・Space・Esc・PageUp・PageDown を使う(ゲームが使うなら false)
        bool gamepad_navigation = true;
        bool context_menu_keys = true;      // Shift+F10・アプリケーションキーで右クリックのメニューを出す
    };

    namespace detail
    {
        struct interaction_parts;
    }

    // 入力を扱うクラス。中身は役割ごとの実装(ポインタ・フォーカス・スクロール・スクロールバー。engine/src/ui/interaction_parts.h)
    class interaction final : non_copyable
    {
    public:
        explicit interaction( document& doc, const interaction_settings& options = {} );
        ~interaction();

        // キーボード・ゲームパッドでフォーカスを動かすか(interaction_settings の keyboard_navigation・gamepad_navigation。
        // ゲームの画面の UI は、メニューを開いている間だけ有効にする、など)
        void set_navigation( bool keyboard, bool gamepad ) noexcept
        {
            m_settings.keyboard_navigation = keyboard;
            m_settings.gamepad_navigation = gamepad;
        }
        const interaction_settings& settings() const noexcept { return m_settings; }

        // 1 フレーム分の入力を処理する(前のフレームのイベントは消える)
        void process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time );
        // 直前の process() に渡した入力(コピー)と経過時間(秒)。この interaction を持つウィジェット(text_field など)が、文字の入力・
        // キャレットの点滅に読む
        const platform::input_state& frame_input() const noexcept { return m_frame_input; }
        float frame_delta() const noexcept { return m_frame_delta; }

        std::span<const event> events() const noexcept;
        // イベントを処理済みにする(コピーでもよい)。問い合わせ(clicked・double_clicked・context_requested)は処理済みのイベントを見ない。
        // 入れ子のウィジェットのうち先に処理した方が取る(右クリックのメニューの求めなど)。次の process() で消える
        void handle( const event& e ) noexcept;
        bool handled( const event& e ) const noexcept;

        // 問い合わせ(n か、その子孫で起きたものを含む)
        bool hovered( node n ) const noexcept;    // ポインタが乗っている
        bool pressed( node n ) const noexcept;    // 押している最中(ポインタの左ボタン、またはフォーカスで決定のボタン)
        bool clicked( node n ) const noexcept;    // このフレームでクリック(決定)された
        bool double_clicked( node n ) const noexcept;   // このフレームでダブルクリックされた
        bool dragging( node n ) const noexcept;   // n(か子孫)を押してドラッグしている(draggable の要素だけ)
        // このフレームに n(か子孫)で右クリックのメニューを求められた(そのイベント。position にメニューを出す)
        std::optional<event> context_requested( node n ) const noexcept;
        glm::vec2 drag_delta() const noexcept;   // このフレームのドラッグの移動量(物理ピクセル)
        bool cancelled() const noexcept;         // このフレームに戻る操作をした(event_type::cancel を handle() したら false)

        node hover_target() const noexcept;
        node press_target() const noexcept;
        // ポインタを押したまま、要素かスクロールバーのつまみ・溝をつかんでいる(キャプチャ)。離すまでは、
        // カーソルがほかの UI の上へ行ってもこの interaction にポインタを渡し続ける(ほかの UI には渡さない)
        bool capturing() const noexcept;

        // フォーカスのある要素
        node focus() const noexcept;
        bool focused( node n ) const noexcept { return n.valid() && n == focus(); }
        bool focus_within( node n ) const noexcept;   // n か子孫にフォーカスがある
        bool focus_visible() const noexcept;          // フォーカスをキーボード・ゲームパッドで移した(枠を見せる)
        void set_focus( node n, input_source source = input_source::pointer );
        // フォーカスを n とその子孫の中だけで動かす(閉じるまでほかを操作させない窓。ui::confirm_dialog が使う)。空なら制限を外す。
        // 制限している間は、キーボードとゲームパッドの操作を設定(interaction_settings・set_navigation())に依らず有効にし、
        // n の外や何も無い所を押してもフォーカスを外さない。n が消えたら制限も消える。ポインタは止めない(n を画面全体に広げて受け止める)
        void set_focus_scope( node n ) noexcept;
        node focus_scope() const noexcept;
        // 次の process() でフォーカスを外す(blur のイベントを出す)。ほかの UI か何も無い所を押したときに ui_root が呼ぶ
        void blur() noexcept;
        bool blur_pending() const noexcept;

        // 滑らかなスクロールの途中か(メッセージを待つツールは、true の間は描き続ける)
        bool animating() const noexcept;
        // スクロールの量を delta(論理ピクセル)だけずらす。滑らかなスクロールの途中なら行き先も同じだけずらして続ける
        // (document::set_scroll() だとゲームが動かしたとみなして止まる)。中身の上の方の高さが変わったときに、
        // 見ている所を画面の同じ位置に残すのに使う(ui::virtual_list)
        void shift_scroll( node n, glm::vec2 delta );

        // 乗っている要素(か先祖)の visual_style::cursor。window::set_cursor() に渡す
        platform::cursor_shape cursor() const noexcept;

        // app::input_focus に渡すレイヤーの形(app::input_layer)。画面の UI は frame.focus.add( interaction ) で渡す:
        //   wants_pointer(): ポインタがルートでない要素かスクロールバーの上にあるか、押したまま(capturing)。ルート(画面全体)は「何も無い所」
        //   wants_keyboard(): フォーカスが文字の入力を受ける要素(visual_style::text_input。text_field)にあるか、フォーカスの範囲を決めている(set_focus_scope)
        //   text_input_area() / committed_composition(): document に登録したウィジェット(text_field)が答える
        bool wants_pointer() const noexcept;
        bool wants_keyboard() const noexcept;
        std::optional<rect> text_input_area() const;
        bool committed_composition() const;

    private:
        void update_states();   // 要素の状態(hover / pressed / focus / focus_visible / focus_within)をスタイルシートのために付ける

        document& m_doc;
        interaction_settings m_settings;
        std::unique_ptr<detail::interaction_parts> m_parts;
        float m_time = 0.0f;
        platform::input_state m_frame_input;   // 直前の process() の入力
        float m_frame_delta = 0.0f;

        std::vector<node> m_hover_marked;     // state_bit::hover を付けた要素
        std::vector<node> m_pressed_marked;   // state_bit::pressed を付けた要素
        std::vector<node> m_focus_within_marked;   // state_bit::focus_within を付けた要素
        node m_focus_marked;
        bool m_focus_visible_marked = false;
    };
}
