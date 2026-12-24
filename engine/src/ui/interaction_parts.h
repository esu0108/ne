#pragma once

// ui::interaction の中身(非公開)。役割ごとに分け、interaction::process() が決まった順に呼ぶ:
//   スクロールバー(押した・離した)→ ポインタ(押す・離す・クリック・ドラッグ・右クリック)→ スクロールバー(つまみのドラッグ・
//   溝の繰り返し)→ ポインタ(乗った要素)→ スクロール(ホイール)→ フォーカス(右クリックのキー・移動・決定・戻る)→ スクロール(滑らかに進める)
// イベントは event_sink に足す(interaction の一覧)。

#include "ne/ui/interaction.h"
#include "ne/ui/repeat_timer.h"

#include <optional>
#include <vector>

namespace ne::ui::detail
{
    node common_ancestor( const document& doc, node a, node b ) noexcept;

    // 1 フレームのイベントの一覧と、処理済みのマーク
    class event_sink
    {
    public:
        void clear() noexcept
        {
            events.clear();
            handled.clear();
        }
        void emit( event_type type, node target, input_source source, glm::vec2 position = glm::vec2( 0.0f ),
                   platform::mouse_button button = platform::mouse_button::left, glm::vec2 delta = glm::vec2( 0.0f ) );

        std::vector<event> events;
        std::vector<u8> handled;   // events と同じ数
    };

    // ホイール、滑らかなスクロール、shift_scroll、見える位置までずらす
    class scroll_controller
    {
    public:
        scroll_controller( document& doc, const interaction_settings& settings ) : m_doc( doc ), m_settings( settings ) {}

        void by_wheel( node target_node, glm::vec2 notches );   // 乗っている要素から先祖へ、まだずらせる要素をずらす
        // from から先祖へ、まだずらせる要素を amount(論理ピクセル)だけずらす / 見えている大きさの 90% だけ縦にずらす
        void by_amount( node from, glm::vec2 amount );
        void by_page( node from, float direction );       // direction: +1 なら下、-1 なら上
        bool scrollable( node n ) const noexcept;         // スクロールする要素で、ずらせる中身がある
        void into_view( node n );                         // n が見えるよう、スクロールする先祖をずらす
        glm::vec2 target( node n ) const noexcept;        // 滑らかなスクロールの行き先(途中でなければ今の位置)
        void to( node n, glm::vec2 offset );              // 行き先を決める(smooth_scroll_time が 0 ならすぐに)
        void shift( node n, glm::vec2 delta );            // ずらし、途中なら行き先も同じだけずらす
        void stop( node n );                              // 滑らかなスクロールをやめる
        void step( float delta_time );
        bool animating() const noexcept { return !m_scrolls.empty(); }

    private:
        // last は前に置いた位置(ゲームが set_scroll() で動かしたら、そちらを優先して止める)
        struct animation
        {
            node target;
            glm::vec2 to = glm::vec2( 0.0f );
            glm::vec2 last = glm::vec2( 0.0f );
        };

        bool shift_target( node n, glm::vec2 amount );    // 行き先を amount だけずらす。もうずらせなければ false

        document& m_doc;
        const interaction_settings& m_settings;
        std::vector<animation> m_scrolls;
    };

    // スクロールバー: 乗った・つまみのドラッグ・溝を押し続けたとき、描き方の状態(document::set_scrollbar_state)
    class scrollbar_controller
    {
    public:
        scrollbar_controller( document& doc, const interaction_settings& settings, scroll_controller& scroll )
            : m_doc( doc ), m_settings( settings ), m_scroll( scroll )
        {
        }

        void forget_dead();
        bool press( glm::vec2 position );   // 左ボタンを押した。スクロールバーの上なら true(下の要素には届けない)
        bool release();                     // 左ボタンを離した。つまみ・溝を押していたなら true
        void track( const platform::input_state& input, float delta_time );   // つまみのドラッグ、溝の繰り返し
        // 乗っているスクロールバー(要素を押していなければ)を求め、描き方の状態を付ける
        void update_hover( const platform::input_state& input, bool pressing_element );

        bool capturing() const noexcept { return m_drag.has_value() || m_track.has_value(); }
        bool over_bar() const noexcept { return m_drag.has_value() || m_hover.target.valid(); }   // カーソルは矢印
        node hovered_target() const noexcept { return m_hover.target; }
        node drag_target() const noexcept { return m_drag ? m_drag->target : node{}; }

    private:
        // つまみのドラッグ。grab はつまみの先頭から押した位置まで(物理ピクセル)
        struct drag
        {
            node target;
            int axis = 1;
            float grab = 0.0f;
        };
        // 溝を押し続けている: repeat_delay の後 repeat_interval ごとに1画面分ずつ進め、つまみがカーソルに届いたら止める
        struct track_press
        {
            node target;
            int axis = 1;
            float direction = 1.0f;   // +1: 下・右へ、-1: 上・左へ
            repeat_timer repeat;
        };

        void step_track( const track_press& t, glm::vec2 cursor );   // 1画面分進める(つまみがカーソルに届いていれば何もしない)

        document& m_doc;
        const interaction_settings& m_settings;
        scroll_controller& m_scroll;
        std::optional<drag> m_drag;
        std::optional<track_press> m_track;
        scrollbar_hit m_hover;
        scrollbar_hit m_drawn;   // set_scrollbar_state() で太くしている要素
    };

    // フォーカス: Tab、方向キー・十字キー・左スティック(押し続けると繰り返す)、決定・戻る、右クリックのメニューのキー、blur
    class focus_navigator
    {
    public:
        focus_navigator( document& doc, const interaction_settings& settings, event_sink& sink, scroll_controller& scroll )
            : m_doc( doc ), m_settings( settings ), m_sink( sink ), m_scroll( scroll )
        {
        }

        void forget_dead();   // 消えた要素を手放し、頼まれていれば blur する
        void set( node n, input_source source );
        void blur() noexcept { m_blur_pending = true; }
        void press_at( node target );   // ポインタで押した(フォーカスできる先祖へ移す)
        void set_scope( node n ) noexcept { m_scope = n; }
        node scope() const noexcept { return m_scope; }   // フォーカスを動かす範囲(空なら全体)
        // キーボード・ゲームパッド(hover / cursor は Shift+F10 でフォーカスが無いときの位置)
        void process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time, node hover );

        node focus() const noexcept { return m_focus; }
        bool visible() const noexcept { return m_visible; }
        bool activate_held() const noexcept { return m_activate_held; }
        bool blur_pending() const noexcept { return m_blur_pending; }

    private:
        enum class direction : u8
        {
            none,
            left,
            right,
            up,
            down,
        };

        // このフレームの入力から読み取った操作(キーボードとゲームパッドを合わせたもの)
        struct navigation_intent
        {
            direction held = direction::none;
            bool next = false;
            bool previous = false;
            bool activate_pressed = false;
            bool activate_down = false;
            bool cancel = false;
            glm::vec2 scroll = glm::vec2( 0.0f );   // 右スティックの倒し具合(右・下が正)
            int pages = 0;                          // PageDown の回数 - PageUp の回数
            input_source source = input_source::keyboard;
        };

        node focusable_ancestor( node n ) const noexcept;
        template <class F>
        void visit_displayed( F&& visit ) const;   // フォーカスを動かす範囲の、並べている要素(display: none の部分木を除く)を要素の順に
        void collect_focusable( std::vector<node>& out ) const;
        void move( direction dir, input_source source );
        void move_in_order( bool backward, input_source source );

        void open_context_menu( const platform::input_state& input, node hover );
        void read_keyboard( const platform::input_state& input, navigation_intent& intent ) const;
        void read_gamepads( std::span<const platform::gamepad_state> gamepads, navigation_intent& intent ) const;
        void step( const navigation_intent& intent, float delta_time );
        void activate( const navigation_intent& intent );
        void scroll( const navigation_intent& intent, float delta_time );
        node scroll_start() const;   // ずらし始める要素: フォーカスを囲むずらせる要素。無ければ、見えている一番大きいもの

        document& m_doc;
        const interaction_settings& m_settings;
        event_sink& m_sink;
        scroll_controller& m_scroll;
        node m_focus;
        node m_scope;
        bool m_visible = false;
        bool m_blur_pending = false;
        bool m_activate_held = false;   // フォーカスの要素で決定のボタンを押している
        direction m_held = direction::none;
        repeat_timer m_repeat;
    };

    // ポインタ: 乗った要素と先祖、押す・離す・クリック(遊び)、ドラッグ、ダブルクリック、右クリック、カーソルの形
    class pointer_tracker
    {
    public:
        pointer_tracker( document& doc, const interaction_settings& settings, event_sink& sink, focus_navigator& focus )
            : m_doc( doc ), m_settings( settings ), m_sink( sink ), m_focus( focus )
        {
        }

        void forget_dead();
        void press( const platform::pointer_event& e, const platform::input_state& input, float time );
        void release( const platform::pointer_event& e );
        void drag( const platform::input_state& input );   // 押している間(外へ出ても続く)
        void update_hover( node target, glm::vec2 position );

        node hover() const noexcept { return m_hover; }
        const std::vector<node>& hover_path() const noexcept { return m_hover_path; }
        node press_target() const noexcept { return m_press; }
        bool dragging() const noexcept { return m_dragging; }
        glm::vec2 drag_delta() const noexcept { return m_drag_delta; }
        void begin_frame() noexcept { m_drag_delta = glm::vec2( 0.0f ); }

    private:
        // ダブルクリック: 前に押した要素・時刻・位置。used なら2回目まで済んだ(次は新しい1回目)
        struct last_press
        {
            node target;
            float time = -100.0f;
            glm::vec2 position = glm::vec2( 0.0f );
            bool used = true;
        };

        document& m_doc;
        const interaction_settings& m_settings;
        event_sink& m_sink;
        focus_navigator& m_focus;
        node m_hover;
        std::vector<node> m_hover_path;   // 乗っている要素と先祖(enter / leave の差分に使う)
        node m_press;                      // 左ボタンで押した要素(キャプチャ)
        glm::vec2 m_press_position = glm::vec2( 0.0f );
        glm::vec2 m_last_cursor = glm::vec2( 0.0f );
        bool m_press_draggable = false;    // 押した要素か先祖が draggable
        bool m_dragging = false;
        glm::vec2 m_drag_delta = glm::vec2( 0.0f );
        last_press m_last_press;
        node m_right_press;                // 右ボタンで押した要素
        glm::vec2 m_right_press_position = glm::vec2( 0.0f );
    };
}
