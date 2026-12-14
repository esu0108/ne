#pragma once

// ui::string_table: ゲームの UI の文字の表(.ntxt を言語ごとに)。ui::document_localizer が "@キー" を引く。
//
//   ui::string_table strings;
//   strings.load( "ja", text, "strings/ja.ntxt" );   // .ntxt の文字(同じ言語は置き換え)
//   strings.set_fallback( "en" );                    // 今の言語に無いキーはこの言語から
//   strings.set_language( "ja-JP" );                 // 表の言語のうち一番合うもの(詳しいタグから。ne/core/language.h)
//   strings.find( "menu.start" );                    // 今の言語 → 頼りの言語 → 無し
//
// .ntxt の書き方(UTF-8):
//   # コメント(行の頭の #)
//   menu.start = はじめる          キー = 文字(前後の空白は外す。キーは英数字と . _ -)
//   dialog.hello = こんにちは、{name} さん\n次の行   \n は改行、\\ は \、{name} はゲームが埋める(format_string())
// 書き間違いの行(= が無い・キーが空・同じキー)は「ファイル名:行: 理由」を返して飛ばす(同じキーは後が勝つ)

#include "ne/core/types.h"
#include "ne/ui/localization.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::ui
{
    class string_table final : public text_lookup
    {
    public:
        std::vector<std::string> load( std::string_view language_name, std::string_view text, std::string_view file_name = "<strings>" );
        void remove( std::string_view tag );
        void clear();

        void set_fallback( std::string_view tag );   // 今の言語の表に無いキーを引く言語(フォールバック)
        void set_language( std::string_view tag );
        const std::string& language() const noexcept { return m_language; }   // 今の言語(無ければフォールバックの言語、それも無ければ空)
        std::vector<std::string> languages() const;   // 表のある言語(読んだ順。読んだときの綴り)

        std::optional<std::string_view> find( std::string_view key ) const override;
        std::optional<std::string_view> find_in( std::string_view tag, std::string_view key ) const;   // その言語の表だけからキーの文を引く
        u64 version() const noexcept override { return m_version; }

    private:
        struct table
        {
            std::string language;   // 読んだときの綴り
            std::string tag;        // 小文字・- の形
            std::unordered_map<std::string, std::string> texts;
        };
        const table* find_table( std::string_view tag ) const noexcept;
        void choose();

        std::vector<table> m_tables;
        std::string m_requested;
        std::string m_fallback;
        std::string m_language;
        const table* m_current = nullptr;
        const table* m_fallback_table = nullptr;
        u64 m_version = 1;
    };

    // .ntxt を読む(キーと文字の並び。書き間違いは messages に足す)
    std::vector<std::pair<std::string, std::string>> parse_strings( std::string_view text, std::string_view file_name, std::vector<std::string>& messages );

    // プレースホルダー: 文の {name} を値に替える。{{ と }} は { と } そのもの。値の無い {name}・閉じていない { はそのまま
    // (出し忘れが画面で分かる)。名前はキーと同じ字(英数字と . _ -)
    struct string_arg
    {
        std::string_view name;
        std::string value;
    };
    std::string format_string( std::string_view text, std::span<const string_arg> args );

    struct placeholder_error
    {
        enum class kind : u8
        {
            unclosed,      // { が閉じていない
            empty,         // 名前が空({})
            bad_name,      // 名前に使えない字がある({a b} など。name に中身)
            stray_close,   // 対になる { の無い }
        };
        kind what = kind::unclosed;
        std::string name;
        friend bool operator==( const placeholder_error&, const placeholder_error& ) = default;
    };
    std::string describe( const placeholder_error& e );   // ログ用の説明(ne_cook)。エディタは種類から自分の言葉で書く

    struct placeholder_scan
    {
        std::vector<std::string> names;                // 出てくる名前(並べて、重ねない)
        std::vector<placeholder_error> errors;
    };
    placeholder_scan placeholders_of( std::string_view text );

    // .ntxt の書き方のウィジェット(エディタが書き戻すときにも使う)
    bool is_string_key( std::string_view key ) noexcept;     // 空でなく、英数字と . _ - だけ
    std::string escape_string( std::string_view text );       // .ntxt に書けるように逃がす(改行を \n に、\ を \\ にする。\r は捨てる)
    std::string unescape_string( std::string_view text );     // escape_string() の逆(ほかの \ はそのまま)
}
