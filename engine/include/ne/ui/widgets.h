#pragma once

// 小さな入力のウィジェット(ドキュメント UI。エディタのインスペクタ・ゲームの設定画面)。
//
//   ui::checkbox flag( doc, input, parent, "影を落とす" );
//   ui::number_field speed( doc, input, parent, { .min = 0, .max = 100, .step = 0.1, .decimals = 2, .board = &clipboard } );
//   ui::dropdown mode( doc, input, root, parent, { "オフ", "オン" } );
//   // 毎フレーム、interaction::process() の後、document::update() の前に(入力は作るときに渡した interaction から読む)
//   flag.process();    if( flag.changed() ) …flag.checked()…
//   speed.process();   if( speed.changed() ) …speed.value()…
//   mode.process();    if( mode.changed() ) …mode.selected()…
//
// - 見た目は組み込みのスタイルシート(ウィジェットのレイヤー)。アプリのスタイルシートで上書きできる(クラスは各ウィジェットの説明)
// - changed() は人が変えたフレームだけ。set_…() で書いても changed() にならない(値をコピー直すのに使う)
// - set_enabled( false ) で止める(:disabled。薄く描き、カーソルを変えず、入力を受けない。process() は呼んだままでよい)
// - document と interaction はこれより長く生きること(ウィジェットを消すと作った要素も消える)。dropdown のメニューは ui_root のポップアップのレイヤーに出す

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // チェックボックス(.ne-checkbox > .ne-checkbox-box > .ne-checkbox-mark、.ne-checkbox-label。チェックすると .checked)。
    // 押すか、フォーカスで決定のボタンで切り替える
    class checkbox final : non_copyable
    {
    public:
        checkbox( document& doc, interaction& input, node parent, std::string_view label = {}, const layout_style& layout = {} );
        ~checkbox();

        node box() const noexcept { return m_box; }
        bool checked() const noexcept { return m_checked; }
        void set_checked( bool on );
        bool enabled() const noexcept;
        void set_enabled( bool on );
        void process();
        bool changed() const noexcept { return m_changed; }

    private:
        document& m_doc;
        interaction& m_input;
        node m_box;
        node m_mark;
        bool m_checked = false;
        bool m_changed = false;
    };

    struct number_field_options
    {
        double min = -std::numeric_limits<double>::infinity();
        double max = std::numeric_limits<double>::infinity();
        double step = 0.01;          // 左右にドラッグした 1 論理ピクセルあたりの量(Shift で 10 倍、Ctrl で 1/10)
        int decimals = 3;            // 見せる小数の桁の数(打ち込んだ値は丸めない)
        bool integer = false;        // 整数だけにする(丸める)
        std::string label;           // 左に添える短い文字(X・Y・Z など。.ne-number-label)
        clipboard* board = nullptr;  // 打ち込みのフィールドのコピー・貼り付け(nullptr ならしない。number_field より長く生かす)
    };

    // 数のフィールド(.ne-number、.ne-number-label、.ne-number-value。打ち込んでいる間は .editing)。左右にドラッグして変え(カーソルは
    // 左右の矢印)、クリックで打ち込む(Enter か外を押すと決める。Esc でやめる)。値は min〜max に収める
    class number_field final : non_copyable
    {
    public:
        number_field( document& doc, interaction& input, node parent, const number_field_options& options = {}, const layout_style& layout = {} );
        ~number_field();

        node box() const noexcept { return m_box; }
        double value() const noexcept { return m_value; }
        void set_value( double number );   // 値を書く(打ち込んでいる間は見せる文字を替えない)
        bool enabled() const noexcept;
        void set_enabled( bool on );       // 使えるかを変える(止めると打ち込みとドラッグもやめる)
        void process();
        bool changed() const noexcept { return m_changed; }
        bool editing() const noexcept { return m_editing; }    // 文字を打ち込んでいる
        bool dragging() const noexcept { return m_dragging; }  // ドラッグで値を変えている
        text_field& field() noexcept { return *m_field; }      // 調べる用

        std::string format( double number ) const;

    private:
        void begin_edit();
        void end_edit( bool commit );
        void show();
        double clamp( double number ) const noexcept;

        document& m_doc;
        interaction& m_input;
        number_field_options m_options;
        node m_box;
        node m_value_text;
        std::unique_ptr<text_field> m_field;
        double m_value = 0.0;
        double m_drag_value = 0.0;   // ドラッグ中の丸める前の値
        bool m_changed = false;
        bool m_editing = false;
        bool m_focus_seen = false;   // 打ち込みのフィールドにフォーカスが来た(外れたら決める)
        bool m_dragging = false;
    };

    // ドロップダウン(.ne-dropdown > .ne-dropdown-label、.ne-dropdown-arrow)。押すと選択肢をメニュー(context_menu)で出す
    class dropdown final : non_copyable
    {
    public:
        dropdown( document& doc, interaction& input, ui_root& root, node parent, std::vector<std::string> entries, const layout_style& layout = {} );
        ~dropdown();

        node box() const noexcept { return m_box; }
        u32 selected() const noexcept { return m_selected; }
        void set_selected( u32 index );
        void set_items( std::vector<std::string> entries );
        const std::vector<std::string>& items() const noexcept { return m_items; }
        bool enabled() const noexcept;
        void set_enabled( bool on );   // 使えるかを変える(止めると開いているメニューも閉じる)
        void process();
        bool changed() const noexcept { return m_changed; }
        context_menu& menu() noexcept { return m_menu; }   // 調べる用

    private:
        void show();

        document& m_doc;
        interaction& m_input;
        node m_box;
        node m_label;
        std::vector<std::string> m_items;
        context_menu m_menu;
        u32 m_selected = 0;
        bool m_changed = false;
    };

    // ウィジェットの組み込みの見た目(初めて使うときに 1 回だけ読む)
    const style_sheet& widgets_style();
}
