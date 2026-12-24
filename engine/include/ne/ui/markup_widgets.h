#pragma once

// ui::markup_widgets: .nui に書いた入力のウィジェット(<slider> など。書き方は ne/ui/markup.h)を作って持ち、アプリの変数とつなぐ。
//
//   ui::markup_widgets widgets( doc, input, popups, { .board = &clipboard, .texts = &strings } );
//   ui::markup_instance view = file.instantiate( doc, parent, &widgets );
//   // 毎フレーム(ゲームの画面の UI では app::ui_screen がする)
//   input.process( … );
//   widgets.process();
//   if( widgets.edit( view.find( "volume" ), settings.volume ) ) { … }   // 人が変えていれば変数に書いて true、そうでなければ変数の値を見せる
//   doc.update( … );
//
// - edit() は毎フレーム呼ぶ。人が変えた値は edit() が読むまで残る(変えたフレームに呼ばなくても失わない)
// - 変数の型: checkbox は bool、slider・number-field・progress-bar は数(progress-bar は見せるだけ。0〜1)、text-field は std::string、
//   dropdown・radio-group・tabs は option・page の value(std::string か、value が数なら数・列挙型。value を省けば並びの番号)。
//   変数の値が選択肢に無ければ、どれも選んでいない見た目になる(tabs は前のまま)
// - 整数の変数につなぐ slider は step に整数を、number-field は integer を書く(小数の途中の値が、変数で丸められて進まなくなる)
// - 要素が無い・ウィジェットと変数の型が合わないときは、ログに 1 回だけ出して false
// - 要素を消せば(markup_instance::destroy() など)、ウィジェットも次の process() で消える
// - texts があれば、選択肢の "@キー" を訳し、表が変われば process() で書き直す(文字の要素の "@キー" は document_localizer が訳す)

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/localization.h"
#include "ne/ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace ne::ui
{
    class markup;
    struct markup_element;

    // edit() につなげる変数の型
    template <class T>
    concept widget_variable = std::same_as<T, std::string> || std::is_arithmetic_v<T> || std::is_enum_v<T>;

    // dropdown の選択肢(label は "@キー" でもよい)
    struct widget_option
    {
        std::string value;
        std::string label;
    };

    struct markup_widgets_options
    {
        clipboard* board = nullptr;             // 入力フィールドのコピー・貼り付け(nullptr ならしない)
        const text_lookup* texts = nullptr;     // 選択肢の "@キー" を訳す表(nullptr なら書いたまま)
    };

    class markup_widgets final : non_copyable
    {
    public:
        // 渡したものは、どれもこれより長く生かす
        markup_widgets( document& doc, interaction& input, ui_root& popups, const markup_widgets_options& options = {} );
        ~markup_widgets();

        void process();   // 入力を読む(interaction::process() の後)
        void clear();     // 全部消す(作った要素も消える)

        // name: ログに出す名前(id など)
        template <widget_variable T>
        bool edit( node n, T& variable, std::string_view name = {} )
        {
            if constexpr( std::same_as<T, bool> )
            {
                return edit_flag( n, variable, name );
            }
            else if constexpr( std::same_as<T, std::string> )
            {
                return edit_text( n, variable, name );
            }
            else
            {
                double number = to_number( variable );
                if( !edit_number( n, number, !std::is_floating_point_v<T>, name ) )
                {
                    return false;
                }
                const T next = from_number<T>( number );
                const bool differs = next != variable;
                variable = next;
                return differs;
            }
        }

        // 要素のウィジェット(ui::slider など。無いか、種類が違えば nullptr)
        template <class Widget>
        Widget* find( node n ) const noexcept
        {
            const entry* e = entry_of( n );
            const auto* held = e != nullptr ? std::get_if<std::unique_ptr<Widget>>( &e->widget ) : nullptr;
            return held != nullptr ? held->get() : nullptr;
        }

        void set_enabled( node n, bool on );   // 使えるか(:disabled)
        // dropdown の選択肢を替える(画面の解像度の一覧など、実行するまで決まらないもの)。.nui を読み直すと、書いてある選択肢に戻る
        void set_options( node n, std::vector<widget_option> options );

    private:
        friend class markup;

        using widget_holder = std::variant<std::unique_ptr<checkbox>, std::unique_ptr<slider>, std::unique_ptr<number_field>, std::unique_ptr<text_field>,
                                           std::unique_ptr<progress_bar>, std::unique_ptr<dropdown>, std::unique_ptr<radio_group>, std::unique_ptr<tabs>>;
        struct entry
        {
            node box;
            widget_holder widget;
            std::vector<widget_option> options;   // 選択肢・ページの value と見出し(並びの順。dropdown・radio_group・tabs)
            bool whole = false;                   // 値が必ず整数になる(整数に刻む slider、integer の number_field)
            bool changed = false;                 // 人が変えて、まだ edit() が読んでいない
        };

        template <class T>
        static double to_number( T value ) noexcept
        {
            if constexpr( std::is_enum_v<T> )
            {
                return static_cast<double>( static_cast<std::underlying_type_t<T>>( value ) );
            }
            else
            {
                return static_cast<double>( value );
            }
        }

        template <class T>
        static T from_number( double number ) noexcept
        {
            if constexpr( std::is_enum_v<T> )
            {
                return static_cast<T>( from_number<std::underlying_type_t<T>>( number ) );
            }
            else if constexpr( std::is_floating_point_v<T> )
            {
                return static_cast<T>( number );
            }
            else
            {
                const double rounded = std::round( number );
                if( rounded <= static_cast<double>( std::numeric_limits<T>::min() ) )
                {
                    return std::numeric_limits<T>::min();
                }
                return rounded >= static_cast<double>( std::numeric_limits<T>::max() ) ? std::numeric_limits<T>::max() : static_cast<T>( rounded );
            }
        }

        // e のウィジェットを parent の子に作り、一番外の要素を返す。parts は e.children と同じ並びの、選択肢・ページの要素(無ければ無効)
        node create( const markup& file, const markup_element& e, node parent, std::vector<node>& parts );
        std::vector<std::string> shown_labels( const std::vector<widget_option>& options ) const;   // 選択肢の見出し("@キー" は訳す)
        void refresh_texts();   // 表が変わっていれば、選択肢を訳し直す
        void set_first_value( entry& made, const markup_element& e );

        entry* entry_of( node n ) noexcept;
        const entry* entry_of( node n ) const noexcept;
        entry* require( node n, std::string_view name );   // n のウィジェット。無ければログに出して nullptr
        void report( node n, std::string_view name, std::string_view why );   // ログに出す(同じことは 1 回だけ)
        bool mismatch( node n, std::string_view name, std::string_view variable );   // 変数の型が合わないことをログに出す。いつも false

        bool edit_flag( node n, bool& value, std::string_view name );
        bool edit_text( node n, std::string& value, std::string_view name );
        bool edit_number( node n, double& value, bool whole, std::string_view name );

        document& m_doc;
        interaction& m_input;
        ui_root& m_popups;
        markup_widgets_options m_options;
        std::vector<entry> m_entries;
        u64 m_texts_version = 0;   // process() が選択肢を訳したときの表の番号
        std::set<std::string> m_reported;
    };
}
