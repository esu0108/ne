#pragma once

// 小さな入力のウィジェット(ドキュメント UI。エディタのインスペクタ・ゲームの設定画面)。
//
//   ui::checkbox flag( doc, input, parent, "影を落とす" );
//   ui::number_field speed( doc, input, parent, { .min = 0, .max = 100, .step = 0.1, .decimals = 2, .board = &clipboard } );
//   ui::dropdown mode( doc, input, root, parent, { "オフ", "オン" } );
//   ui::radio_group quality( doc, input, parent, { "低い", "ふつう", "高い" } );
//   ui::tabs pages( doc, input, parent, { "画面", "音" } );   // 中身は pages.page( 0 ) の子に作る
//   ui::slider volume( doc, input, parent, { .min = 0, .max = 100, .step = 5 } );
//   ui::progress_bar loading( doc, parent );   // 見せるだけ(process() は無い): loading.set_value( 0.4f );
//   // 毎フレーム、interaction::process() の後、document::update() の前に(入力は作るときに渡した interaction から読む)
//   flag.process();    if( flag.changed() ) …flag.checked()…
//   speed.process();   if( speed.changed() ) …speed.value()…
//   mode.process();    if( mode.changed() ) …mode.selected()…
//   quality.process(); if( quality.changed() ) …quality.selected()…
//   pages.process();   if( pages.changed() ) …pages.selected()…   // ページの出し入れは tabs がする
//   volume.process();  if( volume.changed() ) …volume.value()…
//
// - 見た目は組み込みのスタイルシート(ウィジェットのレイヤー)。アプリのスタイルシートで上書きできる(クラスは各ウィジェットの説明)
// - changed() は人が変えたフレームだけ。set_…() で書いても changed() にならない(値をコピー直すのに使う)
// - set_enabled( false ) で止める(:disabled。薄く描き、カーソルを変えず、入力を受けない。process() は呼んだままでよい)
// - 確かめる窓は ne/ui/confirm_dialog.h、要素の説明は ne/ui/tooltip.h
// - document と interaction はこれより長く生きること(ウィジェットを消すと作った要素も消える)。dropdown のメニューは ui_root のポップアップのレイヤーに出す

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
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

    // ラジオボタンの組: 並んだ選択肢から 1 つだけ選ぶ(.ne-radio-group > .ne-radio > .ne-radio-circle > .ne-radio-dot、.ne-radio-label。
    // 選んでいるものは .checked)。押すか、フォーカスで決定のボタンで選ぶ。横に並べるなら .ne-radio-group に flex-direction: row を書く
    class radio_group final : non_copyable
    {
    public:
        radio_group( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} );
        radio_group( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} );
        ~radio_group();

        node box() const noexcept { return m_box; }
        node item( u32 index ) const noexcept { return index < m_items.size() ? m_items[ index ] : node{}; }
        u32 item_count() const noexcept { return static_cast<u32>( m_items.size() ); }
        u32 selected() const noexcept { return m_selected; }
        void set_selected( u32 index );   // 範囲の外なら、どれも選んでいない見た目になる
        bool enabled() const noexcept;
        void set_enabled( bool on );      // 全体を使えるか
        void set_item_enabled( u32 index, bool on );   // 選択肢ごとに使えるか(選んでいるものを止めても、選んだまま)
        void process();
        bool changed() const noexcept { return m_changed; }

    private:
        void show_enabled( std::size_t index );

        document& m_doc;
        interaction& m_input;
        node m_box;
        std::vector<node> m_items;
        std::vector<bool> m_item_enabled;
        u32 m_selected = 0;
        bool m_changed = false;
    };

    // タブ: 見出しを押すと、そのページだけを出す(.ne-tabs > .ne-tab-bar > .ne-tab > .ne-tab-label と、.ne-tab-page。選んでいる見出しと
    // ページは .selected)。中身は page( 番号 ) の子に作る(隠している間も要素は残る)。
    // 見出しは決定のボタンでも選べる。ゲームパッドの LB・RB などで順に替えるには step() を呼ぶ
    class tabs final : non_copyable
    {
    public:
        tabs( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected = 0, const layout_style& layout = {} );
        tabs( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected = 0, const layout_style& layout = {} );
        ~tabs();

        node box() const noexcept { return m_box; }
        node tab( u32 index ) const noexcept { return index < m_pages.size() ? m_pages[ index ].tab : node{}; }
        node page( u32 index ) const noexcept { return index < m_pages.size() ? m_pages[ index ].page : node{}; }
        u32 page_count() const noexcept { return static_cast<u32>( m_pages.size() ); }
        u32 selected() const noexcept { return m_selected; }
        void set_selected( u32 index );   // 範囲の外なら何もしない
        void set_label( u32 index, std::string_view label );
        bool enabled() const noexcept { return m_enabled; }
        void set_enabled( bool on );      // 見出し全体を使えるか(ページの中身はそのまま使える)
        bool tab_enabled( u32 index ) const noexcept;
        void set_tab_enabled( u32 index, bool on );   // 止めた見出しは押せず、step() も飛ばす
        void step( int direction );   // 正なら次、負なら前のページへ(端で反対の端に回る)。process() の後に呼ぶ。人の操作とみなし、changed() になる
        void process();
        bool changed() const noexcept { return m_changed; }

    private:
        struct entry
        {
            node tab;
            node label;
            node page;
            bool enabled = true;   // 見出しごとの設定(全体を止めても覚えておく)
        };
        void show_enabled( const entry& e );

        document& m_doc;
        interaction& m_input;
        node m_box;
        std::vector<entry> m_pages;
        bool m_enabled = true;
        u32 m_selected = 0;
        bool m_changed = false;
    };

    struct number_field_options
    {
        double min = -std::numeric_limits<double>::infinity();
        double max = std::numeric_limits<double>::infinity();
        double step = 0.01;          // 左右にドラッグした 1 論理ピクセルあたりの量(Shift で 10 倍、Ctrl で 1/10)
        int decimals = 3;            // 見せる小数の桁の数(打ち込んだ値は丸めない)
        double key_step = 0.0;       // キー・ゲームパッドの左右で 1 回に動く量(0 なら step と、見せる桁の 1 つ分の大きい方。Shift で 10 倍)
        bool integer = false;        // 整数だけにする(丸める)
        std::string label;           // 左に添える短い文字(X・Y・Z など。.ne-number-label)
        clipboard* board = nullptr;  // 打ち込みのフィールドのコピー・貼り付け(nullptr ならしない。number_field より長く生かす)
    };

    // 数のフィールド(.ne-number、.ne-number-label、.ne-number-value。打ち込んでいる間は .editing)。左右にドラッグして変え(カーソルは
    // 左右の矢印)、クリックで打ち込む(Enter か外を押すと決める。Esc でやめる)。フォーカスがあれば左右のキー・十字キー・スティックで変え、
    // Enter・Space で打ち込む(終えるとフォーカスは戻る。ゲームパッドの決定では打ち込みに入らない)。値は min〜max に収める。
    // 文字の色と大きさは .ne-number に書く(打ち込んでいる間の文字にも効く)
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
        void begin_edit( bool return_focus );   // return_focus: 終えたらフォーカスを枠に戻す(キーで始めたとき)
        void end_edit( bool commit );
        void change( double number );
        double key_step() const noexcept;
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
        bool m_return_focus = false;
        bool m_focus_seen = false;   // 打ち込みのフィールドにフォーカスが来た(外れたら決める)
        bool m_dragging = false;
    };

    // ドロップダウン(.ne-dropdown > .ne-dropdown-label、.ne-dropdown-arrow)。押すと選択肢をメニュー(context_menu)で出す。
    // キー・ゲームパッドで開くと、今の値を選んだ状態から始まる。root は、ゲームの画面の UI なら app::ui_screen::popups()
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

    struct slider_options
    {
        double min = 0.0;
        double max = 1.0;
        double step = 0.0;       // 値の刻み(min から数える。0 なら刻まない)
        double key_step = 0.0;   // キー・ゲームパッドの左右で 1 回に動く量(0 なら step、それも 0 なら範囲の 1/20)
    };

    // スライダー(.ne-slider > .ne-slider-track > .ne-slider-fill、.ne-slider-thumb。つかんでいる間は .dragging)。押した所の値になり、
    // 押したまま動かして変える。フォーカスがあれば左右のキー・十字キー・スティックで変える。値は min〜max に収める
    class slider final : non_copyable
    {
    public:
        slider( document& doc, interaction& input, node parent, const slider_options& options = {}, const layout_style& layout = {} );
        ~slider();

        node box() const noexcept { return m_box; }
        double value() const noexcept { return m_value; }
        void set_value( double number );   // 値を書く(つかんでいる間は人の値を優先して無視する)
        void set_range( double min, double max );   // 範囲を替える(値は収め直す。changed() にはならない)
        bool enabled() const noexcept;
        void set_enabled( bool on );       // 使えるかを変える(止めるとつかむのもやめる)
        void process();
        bool changed() const noexcept { return m_changed; }
        bool dragging() const noexcept { return m_dragging; }   // つかんで値を変えている

    private:
        double value_at( float x ) const noexcept;   // 画面の横の位置(物理ピクセル)の値
        void change( double number );
        void drag( bool on );
        void show();

        document& m_doc;
        interaction& m_input;
        slider_options m_options;
        node m_box;
        node m_track;
        node m_fill;
        node m_thumb;
        double m_value = 0.0;
        bool m_changed = false;
        bool m_dragging = false;
    };

    // 進み具合の棒(.ne-progress > .ne-progress-fill)
    class progress_bar final : non_copyable
    {
    public:
        progress_bar( document& doc, node parent, const layout_style& layout = {} );
        ~progress_bar();

        node box() const noexcept { return m_box; }
        node fill() const noexcept { return m_fill; }   // 進んだ分(幅が %)
        float value() const noexcept { return m_value; }
        void set_value( float fraction );   // 0〜1(外なら収める)

    private:
        document& m_doc;
        node m_box;
        node m_fill;
        float m_value = 0.0f;
    };

    // ウィジェットの組み込みの見た目(初めて使うときに 1 回だけ読む)
    const style_sheet& widgets_style();
}
