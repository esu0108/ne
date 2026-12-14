#pragma once

// ツール(ランチャーとエディタ)のテキストの翻訳。テキストはキーで引き、表は言語ごとに足す。
//
//   text_catalog texts;
//   texts.add( "ja", japanese );   // text_entry の表(static に置く。文字列は catalog より長く生かす)
//   texts.add( "en", english );
//   texts.set_language( "ja-JP" );   // 表の言語のうち一番合うもの(詳しいタグから)。無ければ英語
//   texts( "nav.projects" );                     // 今の言語 → 英語 → キーそのもの
//   texts.format( "status.building", name );     // テキストを std::format の書き方として使う({} を埋める)
//
// 文書(ui::document)の文字は ui::document_localizer( doc, texts ): .nui に "@キー" と書いた文字の要素を覚え、言語が変わると書き直す
// (ゲームの UI の ui::string_table と同じ仕組み。text_catalog は ui::text_lookup)。

#include "ne/core/types.h"
#include "ne/ui/localization.h"

#include <format>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::editor
{
    struct text_entry
    {
        std::string_view key;
        std::string_view text;
    };

    class text_catalog final : public ui::text_lookup, non_copyable
    {
    public:
        static constexpr std::string_view fallback_language = "en";

        // language(BCP 47)の表に足す(同じキーは後のものが勝つ)
        void add( std::string_view language_name, std::span<const text_entry> entries );

        // 使う言語(BCP 47)。表の言語のうち一番合うもの(language_fallbacks() の詳しいタグから)。無ければ英語。変えると version() が増える
        void set_language( std::string_view language_name );
        const std::string& language() const noexcept { return m_language; }   // 今の言語(表が無ければ空)
        std::vector<std::string_view> languages() const;                      // 表のある言語(足した順)

        std::string_view text( std::string_view key ) const noexcept;   // キーのテキスト(今の言語 → 英語 → キーそのものの順に探す)
        std::string_view operator()( std::string_view key ) const noexcept { return text( key ); }
        bool contains( std::string_view tag, std::string_view key ) const noexcept;   // その言語の表にキーがある(テスト用)
        std::span<const std::string_view> keys( std::string_view tag ) const noexcept;   // その言語の表のキー(足した順)

        template <class... Args>
        std::string format( std::string_view key, const Args&... args ) const
        {
            return std::vformat( text( key ), std::make_format_args( args... ) );
        }

        // ui::text_lookup: 今の言語 → 英語 → 無し
        std::optional<std::string_view> find( std::string_view key ) const override;
        u64 version() const noexcept override { return m_version; }

    private:
        struct table
        {
            std::string language;   // 足したときの綴り
            std::string tag;        // 小文字・- の形(引くとき)
            std::unordered_map<std::string_view, std::string_view> texts;
            std::vector<std::string_view> order;
        };
        const table* find_table( std::string_view tag ) const noexcept;

        std::vector<table> m_tables;
        std::string m_requested;   // set_language() に渡されたもの
        std::string m_language;
        const table* m_current = nullptr;   // m_tables の中(add() で選び直す)
        u64 m_version = 1;
    };
}
