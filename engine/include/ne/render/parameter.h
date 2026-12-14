#pragma once

// render_feature のパラメータ(調整できる値)。
//
// 機能は parameters() で、自分のメンバー変数を名前・型・範囲と組にして並べる:
//
//     void parameters( parameter_list& list ) override
//     {
//         list.add( "strength", m_strength, 0.0f, 1.0f );
//         list.add( "mode", m_mode, mode_names );   // enum。名前の並びが値 0, 1, ... に対応する
//         list.add( "color", m_color, 0.0f, 1.0f );  // 色(線形 RGB。文字列は "r,g,b")
//     }
//
// 並べた値は、レンダーパイプラインの定義(「<フェーズ> <id> <種類> 名前=値 ...」)、render_pipeline::set_parameter()、
// エディタのパイプラインの編集から、文字列か数値で読み書きされる。parameter はメンバー変数を直接指すので、
// 機能より長く持たない。値を書き換えてよいのは描画スレッド(build() を呼ぶスレッド)だけ。

#include "ne/core/result.h"
#include "ne/core/types.h"

#include <glm/vec3.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace ne::render
{
    enum class parameter_type : u8
    {
        boolean,
        integer,
        real,
        choice,   // 名前の付いた選択肢(enum)
        color,    // 色(線形 RGB。成分ごとに範囲を持つ)
    };

    class parameter final
    {
    public:
        std::string_view name() const noexcept { return m_name; }
        parameter_type type() const noexcept;

        // integer / real / color(成分ごと)の範囲(両端を含む)。boolean は 0〜1、choice は 0〜選択肢の数 - 1
        double min() const noexcept { return m_min; }
        double max() const noexcept { return m_max; }
        std::span<const std::string_view> choices() const noexcept { return m_choices; }

        // 数値としての読み書き(boolean は 0 / 1、choice は選択肢の番号)。範囲外や整数でない値はエラー。
        // color は数値 1 つでは表せないので value() は 0、set_value() はエラー(color() / set_color() を使う)
        double value() const noexcept;
        result<void> set_value( double number );

        // color の読み書き(color でなければ値なし・エラー。範囲外の成分はエラー)
        std::optional<glm::vec3> color() const noexcept;
        result<void> set_color( const glm::vec3& rgb );

        // 文字列としての読み書き("true" / "3" / "0.25" / 選択肢の名前 / "1,0.5,0"(色))
        std::string to_text() const;
        result<void> set_text( std::string_view text );

    private:
        friend class parameter_list;

        result<void> set_text_color( std::string_view text );

        struct choice_value
        {
            void* value;
            u32 ( *get )( const void* value );
            void ( *set )( void* value, u32 index );
        };
        using storage = std::variant<bool*, i32*, u32*, float*, choice_value, glm::vec3*>;

        parameter( std::string_view label, storage target, double low, double high, std::span<const std::string_view> choice_names = {} )
            : m_name( label ), m_value( target ), m_min( low ), m_max( high ), m_choices( choice_names )
        {
        }

        std::string_view m_name;
        storage m_value;
        double m_min;
        double m_max;
        std::span<const std::string_view> m_choices;
    };

    class parameter_list final
    {
    public:
        void add( std::string_view name, bool& value );
        void add( std::string_view name, i32& value, i32 min, i32 max );
        void add( std::string_view name, u32& value, u32 min, u32 max );
        void add( std::string_view name, float& value, float min, float max );
        void add( std::string_view name, glm::vec3& value, float min, float max );   // 色のパラメータを足す(成分ごとに min〜max の範囲)

        // enum の値は 0 から順に names と対応させる(names は静的な配列にする)
        template <class E>
            requires std::is_enum_v<E>
        void add( std::string_view name, E& value, std::span<const std::string_view> names )
        {
            const parameter::choice_value choice{
                &value,
                []( const void* v ) { return static_cast<u32>( *static_cast<const E*>( v ) ); },
                []( void* v, u32 index ) { *static_cast<E*>( v ) = static_cast<E>( index ); },
            };
            m_items.push_back( parameter( name, choice, 0.0, static_cast<double>( names.size() ) - 1.0, names ) );
        }

        parameter* find( std::string_view name ) noexcept;
        std::span<parameter> items() noexcept { return m_items; }
        std::span<const parameter> items() const noexcept { return m_items; }
        bool empty() const noexcept { return m_items.empty(); }

    private:
        std::vector<parameter> m_items;
    };
}
