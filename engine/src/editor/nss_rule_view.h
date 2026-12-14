#pragma once

// .nss の規則 1 つを直すウィジェット(UI レイアウトのインスペクタの「合う規則」と、.nss のタブが使う)。
//
//   view.show( rule, flags, "inventory.nss:41", &source );   // 作り直す(flags は宣言ごとの上書き・読めない。空でもよい)
//   if( auto e = view.process() ) { 文字列を書き換える(e->live なら作り直さない) }   // 入力は作るときに渡した interaction から読む
//
// - 見出し: セレクターと場所(ファイル:行)。宣言の行: 名前、値の入力フィールド(Enter か外を押すと決める)、×(消す)
// - 値の入力の助け(項目の種類は ui::find_style_property()):
//   - 長さ・数: 名前を左右にドラッグすると最初の数を増減する(Shift で 10 倍、Ctrl で 1/10)。ドラッグの間は live の頼みを出し、
//     離したら決める
//   - 決まった言葉: 値の右の ▾ で選択肢を出し、押すと決める
//   - 色: 値の左に色見本。押すと色を選ぶポップアップ(color_picker。エディタの色のフィールドと同じ。色の $変数は名前付きの色)。
//     ドラッグの間は live、離したら決める。閉じる: 外を押す、Esc、色見本をもう一度。ポップアップは所有者(.nss のタブ・
//     UI レイアウトのインスペクタ)が持ち、毎フレーム process() する。規則のフィールドを作り直しても開いたまま、新しい色見本を追う
//   - 足す行: 名前を打つと項目の候補、決まった言葉の項目なら値の候補(押すと足す)
// - 上書きされた宣言は取り消し線、読めない宣言は警告の色
// 見た目は style_text()(使う文書がスタイルシートに足す)

#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"

#include "color_picker.h"
#include "field_commit.h"
#include "nss_source.h"
#include "style_cascade.h"

#include <memory>
#include <optional>
#include <string_view>
#include <span>
#include <string>
#include <vector>

namespace ne::editor
{
    struct nss_rule_edit
    {
        enum class kind : u8
        {
            set_value,
            remove,
            add,
        };
        kind what = kind::set_value;
        u32 declaration = 0;   // set_value・remove
        std::string name;      // add
        std::string value;     // set_value・add
        bool live = false;     // ドラッグの途中(呼ぶ側は作り直さない。元に戻すは interacting() の間 1 つにまとめる)
    };

    // 値の最初の数を pixels(ドラッグした量)× step だけ増減した値。数が無ければ 0 から(長さは px を付ける)。min・max で止める
    struct scrub_rule
    {
        float step = 1.0f;
        std::optional<float> min;
        std::optional<float> max;
        std::string_view unit;   // 数が無い値に付ける単位(長さは px)
    };
    scrub_rule scrub_rule_of( std::string_view property, ui::style_value_kind kind ) noexcept;
    std::string scrub_value( std::string_view value, float pixels, const scrub_rule& rule );

    std::string format_color( ui::color c );   // .nss に書く色: #rrggbb(不透明でなければ #rrggbbaa)

    // 項目の名前の候補(前から合うものを先に、次に途中に含むもの。大文字と小文字は区別しない)。打った名前そのものは入れない
    std::vector<std::string_view> property_suggestions( std::string_view typed, std::size_t limit );

    class nss_rule_view final : non_copyable
    {
    public:
        // 作り直しても同じ入力フィールドにフォーカスを戻すためのマーク
        struct focus
        {
            enum class where : u8
            {
                none,
                value,
                new_name,
                new_value,
                choices,   // 決まった言葉の選択肢を開いている
                picker,    // カラーピッカーを開いている
            };
            where at = where::none;
            u32 declaration = 0;
        };

        nss_rule_view( ui::document& doc, ui::interaction& input, color_picker& shared_picker, ui::node parent, const text_catalog& texts, ui::clipboard* board );
        ~nss_rule_view();
        nss_rule_view( nss_rule_view&& ) = delete;
        nss_rule_view& operator=( nss_rule_view&& ) = delete;

        static std::string_view style_text() noexcept;

        // source は $変数(色見本の値を解く・ピッカーの変数の一覧。コピーして持つ)。無ければ変数は使わない
        void show( const nss_rule& rule, std::span<const matched_declaration> flags, std::string_view location, const nss_source* source = nullptr );
        // property の値の候補(▾ と足す行の候補。決まった言葉の項目より先に見る。show() の前に。例: font-family に @font-face の系統)
        void set_value_choices( std::string property, std::vector<std::string> values );
        std::optional<nss_rule_edit> process();
        bool editing() const noexcept;   // 入力フィールドにフォーカスがあるか、ドラッグしている(作り直さない)
        bool dragging() const noexcept;  // 数・色をドラッグしている(元に戻すを 1 つにまとめる。editor_document::interacting())
        focus current_focus() const noexcept;
        void restore_focus( const focus& f );
        static focus after( const nss_rule_edit& edit, const focus& now ) noexcept;   // 直した後に戻す所(足したら次の名前のフィールド)

        // 調べる・テスト用
        ui::node box() const noexcept { return m_box; }
        ui::text_field* value_field( u32 declaration ) noexcept;
        ui::node remove_button( u32 declaration ) const noexcept;
        ui::node row( u32 declaration ) const noexcept;
        ui::text_field& new_name() noexcept { return *m_new_name; }
        ui::text_field& new_value() noexcept { return *m_new_value; }
        ui::node name_label( u32 declaration ) const noexcept;    // ドラッグで数を増減する名前
        ui::node choices_button( u32 declaration ) const noexcept;   // ▾(選択肢のある項目だけ。決まった言葉か set_value_choices())
        ui::node swatch( u32 declaration ) const noexcept;        // 色見本(色の項目だけ)
        std::span<const ui::node> choice_chips() const noexcept { return m_chips; }   // 開いている選択肢・候補の並び
        std::span<const std::string> choice_values() const noexcept { return m_chip_values; }
        color_picker& picker() noexcept { return m_picker; }
        bool picker_open() const noexcept;   // この規則の色見本で開いている

    private:
        std::vector<std::string> choices_of( std::string_view property, const ui::style_property_info* info ) const;   // ▾ の選択肢

        struct line
        {
            ui::node row;
            ui::node name;
            ui::node remove;
            ui::node choices;   // ▾
            ui::node swatch;
            std::unique_ptr<ui::text_field> value;
            std::string property;
            std::string original;
            const ui::style_property_info* info = nullptr;
            field_commit commit;   // Enter か外を押すと決める
        };
        enum class chip_use : u8
        {
            none,
            keyword,      // 宣言の値にする(m_chip_line)
            new_name,     // 足す行の名前にする
            new_keyword,  // 足す行の名前と、この値で足す
        };
        enum class grab : u8
        {
            none,
            scrub,   // 名前をドラッグ
        };

        std::string expanded( std::string_view value ) const;   // $変数を解いた値
        void show_chips( ui::node after_node, std::vector<std::string> values, chip_use use, std::string_view current );
        void close_chips();
        color_picker_options picker_options( u32 index ) const;
        glm::vec4 picker_value( u32 index ) const;
        void open_picker( u32 index );   // restore_focus(): 開いていれば新しい色見本を追い、閉じていれば開く
        void close_picker();
        void refresh_suggestions();
        std::optional<nss_rule_edit> process_grab( const platform::input_state& raw );
        std::optional<nss_rule_edit> process_picker();   // 色を選んだ(ドラッグの間は live、離したら決める)
        std::optional<nss_rule_edit> set_live( u32 index, std::string value, bool live );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_board;
        ui::node m_box;
        std::vector<line> m_lines;
        std::unique_ptr<ui::text_field> m_new_name;
        std::unique_ptr<ui::text_field> m_new_value;
        ui::node m_new_row;
        nss_source m_variables;   // show() に渡された $変数のコピー(規則は持たない)
        // 選択肢・候補の並び(1 つだけ開く)
        ui::node m_chip_box;
        std::vector<ui::node> m_chips;
        std::vector<std::string> m_chip_values;
        chip_use m_chip_use = chip_use::none;
        u32 m_chip_line = 0;
        std::string m_suggested;   // 候補を出した名前(足す行)
        // 色を選ぶポップアップ(所有者のもの)
        color_picker& m_picker;
        u32 m_picker_line = 0;
        std::optional<std::string> m_picker_live;   // ドラッグで live に出してまだ決めていない値
        // ドラッグ
        grab m_grab = grab::none;
        u32 m_grab_line = 0;
        float m_grab_x = 0.0f;
        std::string m_grab_start;   // ドラッグを始めたときの値
        std::string m_grab_last;    // 最後に出した値
        std::vector<std::pair<std::string, std::vector<std::string>>> m_value_choices;
    };
}
