#pragma once

// ui::ui_root: 1 つのウィンドウの画面の UI をまとめる調停役。ポインタ・キーボードをどの UI に渡すか、ポップアップ
// (右クリックのメニュー、メニューバーのメニュー)を出す一番手前のレイヤー、カーソルの形、IME の位置を一か所で決める。
//
//   ui::ui_root root( text );
//   const ui::ui_layer game = root.add_layer( inventory_doc, inventory_ui, { .order = 0, .default_focus = true } );
//   const ui::ui_layer debug = root.add_layer( gui.doc(), gui.input(), { .order = 10 } );
//   // 毎フレーム
//   root.begin_frame( raw_input, gamepads, dt );           // 振り分けを決め、ポップアップの外を押したら閉じる
//   inventory_ui.process( root.input( game ), root.gamepads( game ), dt );
//   ...
//   if( root.keyboard_free() ) { ゲームの操作のキー }
//   root.end_frame( viewport, scale );                     // ポップアップのレイヤーを並べる
//   ... 各 UI の paint() の後に root.paint( list );       // ポップアップは一番手前
//
// 振り分けの規則:
// - ポインタ: 押したままの UI(interaction::capturing())があれば離すまでその UI。ポップアップが開いていればポップアップのレイヤー
//   (後ろの UI には乗らない・ホイールも効かない)。それ以外はカーソルの下に要素がある一番手前の UI(直前のレイアウトで
//   当たり判定。document のルートは「何も無い」とみなす。独自の判定は ui_layer_options::hit)。どれでもなければどの UI にも渡さない。
// - ポップアップの外を押したら、閉じて、その押した操作はその下の UI に普通に届く(ui_popup::popup_blocks_outside() なら閉じるだけ)。
// - キーボード・ゲームパッド: ポップアップが開いていればポップアップのレイヤー、capture_keyboard() した UI があればその UI、
//   それ以外は最後に押した UI(何も無い所を押したら default_focus の UI)。ほかの UI にはキーを渡さない。
//   ほかの UI を押すと capture_keyboard() は外れる。
// - キーボード・ゲームパッドの入力の無い UI にも、キーの状態(keys_down)は渡さない。
//
// スレッド: ゲームスレッドで使う。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace ne::ui
{
    using ui_layer = u32;
    inline constexpr ui_layer no_layer = ~0u;

    struct ui_layer_options
    {
        int order = 0;   // 重なりの順(大きいほど手前。同じなら後に登録した方が手前)
        // 独自の当たり判定(物理ピクセル。直前のレイアウト)。無ければ document の当たり判定(ルートでない要素かスクロールバー)
        std::function<bool( glm::vec2 )> hit;
        bool takes_focus = true;      // 押したらキーボードの所有者になる(false: タイトルバーのように押してもフォーカスを奪わない)
        bool default_focus = false;   // まだ何も押していない・何も無い所を押したときのキーボードの所有者
    };

    // ポップアップを 1 つの軸で置く(物理ピクセル): wanted に置き、[view_min, view_max] から margin の内側に入らず、反対向きの flipped なら
    // 入るならそちら(flipped = true)。それでも出るなら中へずらす(context_menu・エディタのポップアップが使う)
    struct popup_axis
    {
        float position = 0.0f;
        bool flipped = false;
    };
    popup_axis fit_popup_axis( float wanted, float flipped, float length, float view_min, float view_max, float margin ) noexcept;

    // ポップアップのレイヤーに出すウィジェット(context_menu など)が実装する。ui_root::add_popup() で登録する
    // (並べた結果で置き直すなら、ポップアップのレイヤーの document に document_component として登録する)
    class ui_popup
    {
    public:
        virtual bool popup_open() const noexcept = 0;
        virtual void popup_dismiss() = 0;            // 外を押されたので閉じる
        virtual bool popup_blocks_outside() const noexcept { return false; }   // 外を押した操作を、下のレイヤーに届けない
        virtual bool popup_animating() const noexcept { return false; }

    protected:
        ~ui_popup() = default;
    };

    class ui_root final : non_copyable
    {
    public:
        explicit ui_root( text_system& text );
        ~ui_root();
        ui_root( ui_root&& ) = delete;
        ui_root& operator=( ui_root&& ) = delete;

        void set_fonts( const font_library& fonts ) { m_popup_doc.set_fonts( fonts ); }   // ポップアップのレイヤーの字(font_library.h)

        // UI を登録する(document と interaction は呼ぶ側が持つ。外すまで生かしておく)
        ui_layer add_layer( document& doc, interaction& interactor, ui_layer_options options = {} );
        void remove_layer( ui_layer layer );
        document& document_of( ui_layer layer ) noexcept;
        interaction& interaction_of( ui_layer layer ) noexcept;

        // 1 フレームを始める(入力をレイヤーに振り分ける)
        void begin_frame( const platform::input_state& raw, std::span<const platform::gamepad_state> pads, float dt );
        // その UI に渡す入力(ポインタ・キーボードを持たなければ外したもの)。begin_frame() から次の begin_frame() まで有効
        const platform::input_state& input( ui_layer layer ) const noexcept;
        std::span<const platform::gamepad_state> gamepads( ui_layer layer ) const noexcept;
        const platform::input_state& raw_input() const noexcept { return m_raw; }   // 振り分ける前の入力(Alt などの全体のキーを見るとき)
        float delta_time() const noexcept { return m_delta_time; }
        // キー(raw_input().text_events の番号。キーボードの所有者の input() でも同じ番号)を処理済みにする。振り分ける前の入力を
        // 読むウィジェット(メニューバーの Alt+文字など)は処理済みのキーを読まない。次の begin_frame() で消える
        void handle_key( std::size_t index ) noexcept;
        bool key_handled( std::size_t index ) const noexcept { return index < m_keys_handled.size() && m_keys_handled[ index ] != 0; }
        void end_frame( glm::vec2 viewport, float scale );
        void paint( draw_list& list ) const { m_popup_doc.paint( list ); }

        // ポインタを渡したレイヤー(振り分けの結果)
        ui_layer pointer_owner() const noexcept { return m_pointer_owner; }
        ui_layer keyboard_owner() const noexcept { return m_keyboard_owner; }
        bool has_keyboard( ui_layer layer ) const noexcept { return layer != no_layer && layer == m_keyboard_owner; }
        bool pointer_free() const noexcept { return m_pointer_owner == no_layer; }   // どの UI もポインタを使っていない(ゲームが使ってよい)
        // どの UI もキーを使っていない(ゲームの操作のキーを使ってよい): ポップアップが開いていない、キーボードを取った UI が無い、
        // キーボードの所有者の UI が文字の入力フィールドにフォーカスを持っていない
        bool keyboard_free() const noexcept;
        platform::cursor_shape cursor() const noexcept;   // ポインタを渡した UI のカーソルの形
        bool animating() const noexcept;

        // キーボードを取る(メニューバーをキーで選んだ状態など)。ほかの UI を押すと外れる
        void capture_keyboard( ui_layer layer ) noexcept { m_keyboard_capture = layer; }
        void release_keyboard( ui_layer layer ) noexcept;
        bool keyboard_captured( ui_layer layer ) const noexcept { return layer != no_layer && m_keyboard_capture == layer; }

        // IME: 文字の入力フィールドにフォーカスがある UI が、このフレームのキャレットの四角(物理ピクセル)を知らせる。
        // text_input() はキーボードの所有者のもの(無ければ空。window::set_text_input() に渡す)
        void report_text_input( ui_layer layer, const rect& caret );
        std::optional<rect> text_input() const noexcept;

        // --- ポップアップのレイヤー(一番手前の document。ルートは当たり判定なし) ---
        // アプリのスタイルシートをポップアップのレイヤーにも重ねる(メニューの見た目をアプリのテーマに合わせる。ウィジェットの既定の後)
        void add_style_sheet( const style_sheet& sheet ) { m_popup_doc.add_style_sheet( sheet, style_layer::application ); }
        void remove_style_sheet( const style_sheet& sheet ) { m_popup_doc.remove_style_sheet( sheet ); }
        document& popup_document() noexcept { return m_popup_doc; }
        interaction& popup_interaction() noexcept { return m_popup_ui; }
        ui_layer popup_layer() const noexcept { return m_popup_layer; }
        void add_popup( ui_popup& popup );
        void remove_popup( ui_popup& popup ) noexcept;
        bool popup_open() const noexcept;
        void close_popups();   // 開いているポップアップをすべて閉じる(外を押したのと同じ)

    private:
        struct layer_entry
        {
            ui_layer id = no_layer;
            document* doc = nullptr;
            interaction* input = nullptr;
            ui_layer_options options;
            u64 sequence = 0;   // 同じ順なら後に登録した方が手前
            platform::input_state routed;
        };

        layer_entry* find( ui_layer layer ) noexcept;
        const layer_entry* find( ui_layer layer ) const noexcept;
        bool hits( const layer_entry& layer, glm::vec2 point ) const;
        ui_layer layer_at( glm::vec2 point ) const;   // 一番手前の当たる UI(ポップアップのレイヤーを除く)
        void sort_layers();
        // begin_frame() の段
        void drop_swallowed_releases( platform::input_state& shared );
        ui_layer captured_layer() const;
        void close_popups_on_outside_press( platform::input_state& shared, ui_layer captured );
        bool choose_pointer_owner( const platform::input_state& shared, ui_layer captured, bool popup );
        void move_focus_to_pointer_owner();
        void choose_keyboard_owner( bool popup );
        void route_input( const platform::input_state& shared );

        document m_popup_doc;
        interaction m_popup_ui;
        ui_layer m_popup_layer = no_layer;
        std::vector<layer_entry> m_layers;   // 手前から
        std::vector<ui_popup*> m_popups;
        ui_layer m_next_id = 0;
        u64 m_sequence = 0;

        platform::input_state m_raw;
        std::vector<platform::gamepad_state> m_gamepads;
        std::vector<u8> m_keys_handled;   // raw の text_events と同じ数
        float m_delta_time = 0.0f;
        ui_layer m_pointer_owner = no_layer;
        ui_layer m_keyboard_owner = no_layer;
        ui_layer m_focus = no_layer;            // 最後に押した UI
        ui_layer m_keyboard_capture = no_layer;
        u8 m_swallowed_buttons = 0;             // ポップアップの外を押して閉じるだけにしたボタン(離したイベントも届けない)
        struct text_input_report
        {
            ui_layer layer = no_layer;
            rect caret;
        };
        std::vector<text_input_report> m_text_inputs;
        static const platform::input_state s_empty;
    };
}
