#pragma once

// ローカライズの表の中身(画面を持たない。strings_document が使う): 言語ごとの .ntxt の文字と、足しただけのキー。
//
//   strings_table table;
//   table.load( folder, game_languages );               // ゲームの言語、フォルダのほかの .ntxt(名前の順)。無いファイルは空
//   table.value( 1, "hud.start" );                      // その言語の訳(無ければ無し)
//   table.set_value( 1, "hud.start", "はじめる" );       // 変えた行だけ書き換える(ntxt_source)。空なら訳を消す
//   table.save();                                       // 変えたファイルを書く(無いファイル・フォルダは作る)
//
// - キーの並び: 言語の順にファイルを見て初めて出た順、その後に足しただけのキー(どのファイルにも無い。訳を書くと消える)。
//   最後の訳を消したキーも、足しただけのキーとして残す
// - 文字が変わるたびに索引(キーの並び・言語ごとのキー → 行・未訳の数・書き間違いの数)を作り直す。読むのは索引だけ
// - state() / restore(): 元に戻すの状態(言語ごとの文字と足しただけのキー)。言語の並びが同じときだけ戻す
// - 言語は言語タグとして比べる(ne/core/language.h。"ja-jp" と "ja-JP" は同じ)
// - プレースホルダー({name}。ui::placeholders_of()): 訳の名前を頼りの言語(最初の言語)の同じキーと比べ、無い・余分・書き間違いを
//   placeholder_issues() に(索引と一緒に作る)。テキストは見せる側が種類から作る

#include "ne/core/string_map.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/ui/string_table.h"

#include "ntxt_source.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::editor
{
    class strings_table final
    {
    public:
        struct placeholder_issue
        {
            enum class kind : u8
            {
                missing,   // 頼りの言語にある name が無い
                extra,     // 頼りの言語に無い name がある
                error,     // 書き間違い(error)
            };
            std::size_t language = 0;
            std::string key;
            kind what = kind::missing;
            std::string name;
            ui::placeholder_error error;
        };

        struct language_file
        {
            std::string language;         // ゲームの言語の綴り(無ければファイルの名前)
            std::filesystem::path path;   // <言語>.ntxt(無いこともある)
            std::string text;
            std::string saved;            // ファイルの文字(無ければ空)
            ntxt_source source;
            bool modified() const noexcept { return text != saved; }
        };

        void load( const std::filesystem::path& folder, std::span<const std::string> languages );   // 足しただけのキーは残す
        result<void> save();
        bool modified() const noexcept;

        std::span<const language_file> files() const noexcept { return m_files; }
        std::optional<std::size_t> find_language( std::string_view language ) const;

        std::span<const std::string> keys() const noexcept { return m_keys; }
        bool contains( std::string_view key ) const;
        bool pending( std::string_view key ) const;   // 足しただけ(どのファイルにも無い)
        std::optional<std::string_view> value( std::size_t language, std::string_view key ) const;
        std::size_t missing_count( std::size_t language ) const noexcept;
        std::size_t missing_total() const noexcept;
        bool missing_somewhere( std::string_view key ) const;
        std::size_t problem_count() const noexcept { return m_problems; }   // 書き間違い・同じキーの行
        std::span<const placeholder_issue> placeholder_issues() const noexcept { return m_issues; }
        bool has_placeholder_issue( std::size_t language, std::string_view key ) const;
        std::size_t placeholder_issue_keys( std::size_t language ) const noexcept;   // その言語で食い違いのあるキーの数
        std::size_t placeholder_issue_keys() const noexcept { return m_issue_key_total; }   // どれかの言語で食い違いのあるキーの数

        // 直す(変えたら true)
        bool set_value( std::size_t language, std::string_view key, std::string_view cell );
        bool add_key( std::string_view key );   // 足しただけのキーにする(使えない名前・もうあるなら false)
        bool rename_key( std::string_view from, std::string_view to );
        std::optional<std::string> duplicate_key( std::string_view key );   // 複製の名前(key_2 …)
        bool remove_key( std::string_view key );

        std::string state() const;
        void restore( std::string_view state_text );

    private:
        using key_lines = string_map<std::size_t>;   // キー → 番号

        void set_text( std::size_t language, std::string text );   // 索引は呼ぶ側が作り直す
        void reindex();
        void find_placeholder_issues();

        std::vector<language_file> m_files;
        std::vector<std::string> m_pending;
        std::vector<std::string> m_keys;
        key_lines m_key_index;                // キー → m_keys の番号
        std::vector<key_lines> m_lines;       // 言語ごとのキー → source.lines の番号(最後の行)
        std::vector<std::size_t> m_missing;   // 言語ごとの未訳の数
        std::size_t m_problems = 0;
        std::vector<placeholder_issue> m_issues;
        std::vector<key_lines> m_issue_keys;   // 言語ごとのプレースホルダーの合わないキー
        std::size_t m_issue_key_total = 0;
    };
}
